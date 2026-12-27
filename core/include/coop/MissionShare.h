#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Giving the partner the custom missions the host has installed. Only what isn't in the original
// game is sent: the rest of each package is copied from the partner's own game files. What arrives
// are data packages and their list, never a program, and nothing is used before its SHA-256 fits.
namespace coop {

constexpr size_t kShareChunk = 1100; // payload bytes in one ShareData message
constexpr size_t kShareRanges = 80;  // runs of chunks in one request

struct ShareInfo {
    std::string id; // SHA-256 of the download, hex
    std::string name;
    uint64_t download = 0; // bytes sent
    uint64_t install = 0;  // bytes on disk afterwards
    std::vector<uint64_t> probes; // resources only a game with these missions has
};

// "chunk0patch100.rpkg", "chunk31.rpkg" or "packagedefinition.txt": what a mission installs.
bool IsShareFile(const std::string& p_Name);
// "chunk0.rpkg", "chunk0patch4.rpkg": what the original game comes with.
bool IsGamePackage(const std::string& p_Name);
std::string Sha256File(const std::filesystem::path& p_File);

// The host's side: which bytes the partner needs. They are read from the installed packages.
class SharePack {
public:
    // Null with an empty p_Error: no custom missions are installed. Takes seconds: use a thread.
    static std::shared_ptr<SharePack> Build(const std::filesystem::path& p_Runtime, const std::string& p_Name, std::string& p_Error,
        const std::atomic<bool>* p_Cancel = nullptr);

    const ShareInfo& Info() const { return m_Info; }
    // The ids of the missions (contracts) in it, lowercase.
    const std::vector<std::string>& Contracts() const { return m_Contracts; }
    bool Read(uint64_t p_At, uint8_t* p_Out, size_t p_Size);
    uint32_t Chunks() const { return static_cast<uint32_t>((m_Info.download + kShareChunk - 1) / kShareChunk); }
    // The bytes of one chunk (empty: no such chunk, or the file can't be read any more).
    std::vector<uint8_t> Chunk(uint32_t p_Index);

private:
    struct Range {
        uint64_t at = 0; // in the download
        uint64_t size = 0;
        int file = -1; // in m_Files; -1: m_Memory
        uint64_t offset = 0;
    };

    void Add(int p_File, uint64_t p_Offset, uint64_t p_Size);

    ShareInfo m_Info;
    std::vector<std::string> m_Contracts;
    std::vector<uint8_t> m_Memory;
    std::vector<Range> m_Ranges;
    std::vector<std::ifstream> m_Files;
};

// The partner's side, once downloaded: checks it and builds the packages into p_Out.
bool UnpackShare(const std::filesystem::path& p_Download, const ShareInfo& p_Info, const std::filesystem::path& p_Runtime,
    const std::filesystem::path& p_Out, std::vector<std::string>& p_Files, std::string& p_Error, std::atomic<int>* p_Percent = nullptr,
    const std::atomic<bool>* p_Cancel = nullptr);

// The partner's side of the download: asks for as many chunks at a time as the link carries, asks
// again for lost ones, and writes them in order, so the file's size is how far it got (resumable).
class ShareReceiver {
public:
    using Wanted = std::vector<std::pair<uint32_t, uint16_t>>; // first chunk, how many

    ShareReceiver(const std::filesystem::path& p_File, uint64_t p_Size);

    void Request(double p_Now, Wanted& p_Out);
    void Take(uint32_t p_Index, const uint8_t* p_Data, size_t p_Size, double p_Now);

    uint64_t Have() const { return std::min<uint64_t>(m_Size, uint64_t(m_Next) * kShareChunk); }
    bool Done() const { return m_Next == m_Chunks; }
    bool Failed() const { return m_Failed; } // couldn't write (disk full)
    double BytesPerSecond() const { return m_Rate; }
    void Close() { m_File.close(); }

private:
    size_t SizeOf(uint32_t p_Index) const;
    void Slower(double p_Now, double p_Factor);

    std::ofstream m_File;
    uint64_t m_Size;
    uint32_t m_Chunks;
    uint32_t m_Next = 0;  // everything before it is written
    uint32_t m_Asked = 0; // everything before it was asked for
    std::map<uint32_t, std::vector<uint8_t>> m_Early; // arrived before an earlier one
    std::map<uint32_t, double> m_Flying;              // asked for, and when
    std::vector<uint32_t> m_Lost;
    double m_Window = 64.0;
    bool m_Starting = true; // doubling until the link's limit shows
    double m_Rtt = 0.25, m_BestRtt = 10.0;
    double m_SlowedAt = -10.0;
    double m_RateFrom = -1.0, m_Rate = 0.0;
    uint64_t m_RateBytes = 0;
    bool m_Failed = false;
};

// The partner's disk. The game has its packages open while it runs, so what was downloaded waits
// here and goes into the game at its next start, before the game opens them.
class ShareFolder {
public:
    ShareFolder(std::filesystem::path p_Folder, std::filesystem::path p_Runtime) : m_Folder(std::move(p_Folder)), m_Runtime(std::move(p_Runtime)) {}

    std::filesystem::path Download(const ShareInfo& p_Info) const { return m_Folder / (p_Info.id.substr(0, 16) + ".part"); }
    std::filesystem::path Unpacked() const { return m_Folder / "new"; }
    // Why nothing can be put into this game; empty if it can.
    std::string Blocked(const ShareInfo& p_Info) const;
    // What was unpacked is complete: it goes in at the next start.
    bool Stage(const ShareInfo& p_Info, const std::vector<std::string>& p_Files);
    // The missions go out again, and the game's own list back in, at the next start.
    bool RemoveNext();
    bool Pending() const;
    // The name of what is installed by us; empty: nothing.
    std::string Installed() const;

    // At the game's start. What was done or went wrong, for the log; empty: nothing to do.
    std::string Apply();

private:
    struct Record {
        std::string list; // SHA-256 of the package list that came with it
        std::string name;
        std::vector<std::string> files;
    };

    static bool Load(const std::filesystem::path& p_File, Record& p_Out);
    static bool Save(const std::filesystem::path& p_File, const Record& p_Record);
    std::string Remove();

    std::filesystem::path m_Folder, m_Runtime;
};

} // namespace coop
