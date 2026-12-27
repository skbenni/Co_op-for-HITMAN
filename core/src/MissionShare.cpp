#include "coop/MissionShare.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <functional>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

#include "coop/Bytes.h"

namespace fs = std::filesystem;

namespace coop {

namespace {
    constexpr char c_Magic[] = "HMSHARE1";
    constexpr uint64_t c_MaxInstall = 32ull << 30;
    constexpr uint32_t c_MaxRecipe = 256u << 20;
    constexpr size_t c_Block = 1 << 20;
    // shortcut: the game itself ends at chunk29; look again when an update of it adds chunk30.
    constexpr int c_FirstNewChunk = 30;
    constexpr int c_FirstModPatch = 100;

    class Sha256 {
    public:
        Sha256() {
            if (BCryptOpenAlgorithmProvider(&m_Alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
                m_Ok = BCryptCreateHash(m_Alg, &m_Hash, nullptr, 0, nullptr, 0, 0) == 0;
        }

        ~Sha256() {
            if (m_Hash)
                BCryptDestroyHash(m_Hash);

            if (m_Alg)
                BCryptCloseAlgorithmProvider(m_Alg, 0);
        }

        Sha256(const Sha256&) = delete;
        Sha256& operator=(const Sha256&) = delete;

        void Add(const void* p_Data, size_t p_Size) {
            m_Ok = m_Ok && BCryptHashData(m_Hash, static_cast<PUCHAR>(const_cast<void*>(p_Data)), static_cast<ULONG>(p_Size), 0) == 0;
        }

        // Empty if hashing failed: never equal to a real one.
        std::string Hex() {
            std::array<uint8_t, 32> s_Out {};

            if (!m_Ok || BCryptFinishHash(m_Hash, s_Out.data(), static_cast<ULONG>(s_Out.size()), 0) != 0)
                return {};

            std::string s_Hex;

            for (const uint8_t b : s_Out) {
                s_Hex += "0123456789abcdef"[b >> 4];
                s_Hex += "0123456789abcdef"[b & 15];
            }

            return s_Hex;
        }

    private:
        BCRYPT_ALG_HANDLE m_Alg = nullptr;
        BCRYPT_HASH_HANDLE m_Hash = nullptr;
        bool m_Ok = false;
    };

    // chunk<n>[patch<m>].rpkg; the patch is 0 without one.
    bool ParsePackage(const std::string& p_Name, int& p_Chunk, int& p_Patch) {
        const auto s_Number = [&](size_t& p_At, int& p_Out) {
            const size_t s_From = p_At;
            p_Out = 0;

            while (p_At < p_Name.size() && p_Name[p_At] >= '0' && p_Name[p_At] <= '9' && p_At - s_From < 4)
                p_Out = p_Out * 10 + (p_Name[p_At++] - '0');

            return p_At > s_From;
        };
        size_t s_At = 5;
        p_Patch = 0;

        if (p_Name.compare(0, 5, "chunk") != 0 || !s_Number(s_At, p_Chunk))
            return false;

        if (p_Name.compare(s_At, 5, "patch") == 0) {
            s_At += 5;

            if (!s_Number(s_At, p_Patch) || p_Patch == 0)
                return false;
        }

        return p_Name.compare(s_At, std::string::npos, ".rpkg") == 0;
    }

    struct Entry {
        uint64_t rid = 0, offset = 0;
        uint32_t packed = 0; // compressed size (0: stored as is); top bit: scrambled
        uint32_t size = 0;   // unpacked
        uint32_t type = 0;
        size_t at = 0; // of the entry, in the package's tables

        uint32_t Stored() const { return packed & 0x7FFFFFFF ? packed & 0x7FFFFFFF : size; }
    };

    template <class T>
    T Get(const std::vector<uint8_t>& p_Data, size_t p_At) {
        T s_Value;
        std::memcpy(&s_Value, p_Data.data() + p_At, sizeof(T));
        return s_Value;
    }

    bool ReadAt(std::ifstream& p_File, uint64_t p_Offset, void* p_Out, size_t p_Size) {
        p_File.clear();
        p_File.seekg(static_cast<std::streamoff>(p_Offset));
        p_File.read(static_cast<char*>(p_Out), static_cast<std::streamsize>(p_Size));
        return p_File.good() && static_cast<size_t>(p_File.gcount()) == p_Size;
    }

    // The tables at the start of a package (everything before its data).
    bool ReadTables(std::ifstream& p_File, uint64_t p_FileSize, bool p_Patch, std::vector<uint8_t>& p_Tables, std::vector<Entry>& p_Out) {
        std::vector<uint8_t> s_Head(p_Patch ? 29 : 25);

        if (!ReadAt(p_File, 0, s_Head.data(), s_Head.size()) || std::memcmp(s_Head.data(), "2KPR", 4) != 0)
            return false;

        const uint32_t s_Count = Get<uint32_t>(s_Head, 13), s_OffsetBytes = Get<uint32_t>(s_Head, 17), s_InfoBytes = Get<uint32_t>(s_Head, 21);
        const uint64_t s_Offsets = p_Patch ? 29 + 8ull * Get<uint32_t>(s_Head, 25) : 25;
        const uint64_t s_Total = s_Offsets + s_OffsetBytes + s_InfoBytes;

        if (s_Total > p_FileSize || s_OffsetBytes != 20ull * s_Count)
            return false;

        p_Tables.resize(static_cast<size_t>(s_Total));

        if (!ReadAt(p_File, 0, p_Tables.data(), p_Tables.size()))
            return false;

        p_Out.resize(s_Count);
        size_t s_Info = static_cast<size_t>(s_Offsets) + s_OffsetBytes;

        for (uint32_t i = 0; i < s_Count; ++i) {
            Entry& e = p_Out[i];
            e.at = static_cast<size_t>(s_Offsets) + 20ull * i;

            if (s_Info + 24 > p_Tables.size())
                return false;

            e.rid = Get<uint64_t>(p_Tables, e.at);
            e.offset = Get<uint64_t>(p_Tables, e.at + 8);
            e.packed = Get<uint32_t>(p_Tables, e.at + 16);
            e.type = Get<uint32_t>(p_Tables, s_Info);
            e.size = Get<uint32_t>(p_Tables, s_Info + 12);
            s_Info += 24ull + Get<uint32_t>(p_Tables, s_Info + 4);

            if (e.offset > p_FileSize || e.Stored() > p_FileSize - e.offset)
                return false;
        }

        return true;
    }

    // One LZ4 block. False if it isn't exactly p_Out.size() bytes.
    bool Lz4(const std::vector<uint8_t>& p_In, std::vector<uint8_t>& p_Out) {
        size_t i = 0, o = 0;
        const auto s_Length = [&](size_t p_Base, size_t& p_Length) {
            p_Length = p_Base;

            if (p_Base == 15) {
                uint8_t b;

                do {
                    if (i >= p_In.size())
                        return false;

                    b = p_In[i++];
                    p_Length += b;
                } while (b == 255);
            }

            return true;
        };

        while (i < p_In.size()) {
            const uint8_t s_Token = p_In[i++];
            size_t s_Literals, s_Match;

            if (!s_Length(s_Token >> 4, s_Literals) || s_Literals > p_In.size() - i || s_Literals > p_Out.size() - o)
                return false;

            std::memcpy(p_Out.data() + o, p_In.data() + i, s_Literals);
            i += s_Literals;
            o += s_Literals;

            if (i == p_In.size())
                break;

            if (p_In.size() - i < 2)
                return false;

            const size_t s_Back = p_In[i] | (p_In[i + 1] << 8);
            i += 2;

            if (!s_Length(s_Token & 15, s_Match) || s_Back == 0 || s_Back > o || (s_Match += 4) > p_Out.size() - o)
                return false;

            for (; s_Match; --s_Match, ++o)
                p_Out[o] = p_Out[o - s_Back];
        }

        return o == p_Out.size();
    }

    bool Unpacked(std::ifstream& p_File, const Entry& p_Entry, std::vector<uint8_t>& p_Out) {
        static constexpr uint8_t c_Key[] = { 0xdc, 0x45, 0xa6, 0x9c, 0xd3, 0x72, 0x4c, 0xab };
        std::vector<uint8_t> s_Raw(p_Entry.Stored());

        if (!ReadAt(p_File, p_Entry.offset, s_Raw.data(), s_Raw.size()))
            return false;

        if (p_Entry.packed & 0x80000000)
            for (size_t i = 0; i < s_Raw.size(); ++i)
                s_Raw[i] ^= c_Key[i & 7];

        if (s_Raw.size() == p_Entry.size) { // not compressed
            p_Out = std::move(s_Raw);
            return true;
        }

        p_Out.resize(p_Entry.size);
        return Lz4(s_Raw, p_Out);
    }

    // The mission's id in a contract file: "Metadata":{... "Id":"<guid>".
    std::string ContractId(const std::vector<uint8_t>& p_Json) {
        const std::string s_Text(p_Json.begin(), p_Json.end());
        const size_t s_Meta = s_Text.find("\"Metadata\"");
        size_t s_At = s_Meta == std::string::npos ? s_Meta : s_Text.find("\"Id\"", s_Meta);

        if (s_At == std::string::npos || s_Text.find("\"ScenePath\"", s_Meta) == std::string::npos)
            return {};

        s_At = s_Text.find('"', s_At + 4);

        if (s_At == std::string::npos || s_At + 37 >= s_Text.size() || s_Text[s_At + 37] != '"')
            return {};

        std::string s_Id = s_Text.substr(s_At + 1, 36);
        std::transform(s_Id.begin(), s_Id.end(), s_Id.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        return s_Id;
    }

    // A piece of a package: from the download (game 0), or from the partner's own game file.
    struct Segment {
        uint16_t game = 0;
        uint64_t offset = 0;
        uint64_t size = 0;
    };

    bool Stop(const std::atomic<bool>* p_Cancel, std::string& p_Error) {
        if (!p_Cancel || !*p_Cancel)
            return false;

        p_Error = "stopped";
        return true;
    }
}

bool IsShareFile(const std::string& p_Name) {
    int s_Chunk, s_Patch;
    return p_Name == "packagedefinition.txt" ||
        (ParsePackage(p_Name, s_Chunk, s_Patch) && (s_Patch >= c_FirstModPatch || (s_Patch == 0 && s_Chunk >= c_FirstNewChunk)));
}

bool IsGamePackage(const std::string& p_Name) {
    int s_Chunk, s_Patch;
    return ParsePackage(p_Name, s_Chunk, s_Patch) && s_Chunk < c_FirstNewChunk && s_Patch < c_FirstModPatch;
}

std::string Sha256File(const fs::path& p_File) {
    std::ifstream s_In(p_File, std::ios::binary);
    std::vector<char> s_Block(c_Block);
    Sha256 s_Hash;

    if (!s_In)
        return {};

    while (s_In.read(s_Block.data(), static_cast<std::streamsize>(s_Block.size())) || s_In.gcount() > 0)
        s_Hash.Add(s_Block.data(), static_cast<size_t>(s_In.gcount()));

    return s_In.bad() ? std::string() : s_Hash.Hex();
}

void SharePack::Add(int p_File, uint64_t p_Offset, uint64_t p_Size) {
    if (!p_Size)
        return;

    if (!m_Ranges.empty() && m_Ranges.back().file == p_File && m_Ranges.back().offset + m_Ranges.back().size == p_Offset)
        m_Ranges.back().size += p_Size;
    else
        m_Ranges.push_back({ m_Info.download, p_Size, p_File, p_Offset });

    m_Info.download += p_Size;
}

std::shared_ptr<SharePack> SharePack::Build(const fs::path& p_Runtime, const std::string& p_Name, std::string& p_Error, const std::atomic<bool>* p_Cancel) {
    p_Error.clear();
    std::vector<std::string> s_Mine, s_Game;
    std::error_code s_Ec;

    for (const auto& s_File : fs::directory_iterator(p_Runtime, s_Ec)) {
        const std::string s_Name = s_File.path().filename().string();

        if (IsGamePackage(s_Name))
            s_Game.push_back(s_Name);
        else if (IsShareFile(s_Name))
            s_Mine.push_back(s_Name);
    }

    std::sort(s_Mine.begin(), s_Mine.end());
    std::sort(s_Game.begin(), s_Game.end());

    if (s_Ec || std::count_if(s_Mine.begin(), s_Mine.end(), [](const std::string& s) { return s != "packagedefinition.txt"; }) == 0)
        return nullptr;

    struct Package {
        std::string name;
        uint64_t size = 0;
        std::vector<uint8_t> tables;
        std::vector<Entry> entries;
        std::vector<Segment> segments;
        std::string sha256;
    };
    auto s_Pack = std::make_shared<SharePack>();
    std::vector<Package> s_Packages;
    std::unordered_set<uint64_t> s_Ours;

    for (const auto& s_Name : s_Mine) {
        Package& s_Package = s_Packages.emplace_back();
        s_Package.name = s_Name;
        s_Package.size = fs::file_size(p_Runtime / s_Name, s_Ec);
        s_Pack->m_Files.emplace_back(p_Runtime / s_Name, std::ios::binary);

        if (s_Name == "packagedefinition.txt")
            continue;

        if (!ReadTables(s_Pack->m_Files.back(), s_Package.size, s_Name.find("patch") != std::string::npos, s_Package.tables, s_Package.entries)) {
            p_Error = "can't read " + s_Name;
            return nullptr;
        }

        for (const Entry& e : s_Package.entries)
            s_Ours.insert(e.rid);
    }

    // Where the original game has the same resources.
    std::unordered_multimap<uint64_t, std::pair<uint16_t, Entry>> s_Theirs;
    std::unordered_set<uint64_t> s_Known;
    std::vector<std::ifstream> s_GameFiles;

    for (size_t i = 0; i < s_Game.size(); ++i) {
        if (Stop(p_Cancel, p_Error))
            return nullptr;

        std::vector<uint8_t> s_Tables;
        std::vector<Entry> s_Entries;
        s_GameFiles.emplace_back(p_Runtime / s_Game[i], std::ios::binary);

        if (!ReadTables(s_GameFiles.back(), fs::file_size(p_Runtime / s_Game[i], s_Ec), s_Game[i].find("patch") != std::string::npos, s_Tables, s_Entries)) {
            p_Error = "can't read " + s_Game[i];
            return nullptr;
        }

        for (const Entry& e : s_Entries)
            if (s_Ours.contains(e.rid)) {
                s_Theirs.emplace(e.rid, std::pair { static_cast<uint16_t>(i), e });
                s_Known.insert(e.rid);
            }
    }

    // Each package, built again so that whatever the game has is taken from there.
    std::vector<uint8_t> s_A, s_B;

    for (size_t p = 0; p < s_Packages.size(); ++p) {
        Package& s_Package = s_Packages[p];
        std::ifstream& s_File = s_Pack->m_Files[p];

        if (s_Package.entries.empty()) { // the list, or a package without content
            s_Package.segments.push_back({ 0, 0, s_Package.size });
            continue;
        }

        std::vector<Entry*> s_Order;

        for (Entry& e : s_Package.entries)
            s_Order.push_back(&e);

        std::stable_sort(s_Order.begin(), s_Order.end(), [](const Entry* a, const Entry* b) { return a->offset < b->offset; });
        uint64_t s_At = s_Package.tables.size();

        const auto s_Append = [&](Segment p_Segment) {
            auto& s_Last = s_Package.segments;

            if (!s_Last.empty() && s_Last.back().game == p_Segment.game && s_Last.back().offset + s_Last.back().size == p_Segment.offset)
                s_Last.back().size += p_Segment.size;
            else
                s_Last.push_back(p_Segment);
        };

        for (Entry* e : s_Order) {
            if (Stop(p_Cancel, p_Error))
                return nullptr;

            const bool s_New = !s_Known.contains(e->rid);
            const std::pair<uint16_t, Entry>* s_Same = nullptr;
            bool s_HaveOurs = false;

            for (auto [it, s_End] = s_Theirs.equal_range(e->rid); it != s_End && !s_Same; ++it) {
                if (it->second.second.size != e->size)
                    continue;

                if (!s_HaveOurs && !Unpacked(s_File, *e, s_A)) {
                    p_Error = "can't read a resource in " + s_Package.name;
                    return nullptr;
                }

                s_HaveOurs = true;

                if (Unpacked(s_GameFiles[it->second.first], it->second.second, s_B) && s_A == s_B)
                    s_Same = &it->second;
            }

            if (s_New && s_Package.name.starts_with("chunk0patch") && s_Pack->m_Info.probes.size() < 16)
                s_Pack->m_Info.probes.push_back(e->rid);

            if (s_New && e->type == 'JSON' && Unpacked(s_File, *e, s_A))
                if (std::string s_Id = ContractId(s_A); !s_Id.empty())
                    s_Pack->m_Contracts.push_back(std::move(s_Id));

            const uint32_t s_Packed = s_Same ? s_Same->second.packed : e->packed;
            std::memcpy(s_Package.tables.data() + e->at + 8, &s_At, sizeof(s_At));
            std::memcpy(s_Package.tables.data() + e->at + 16, &s_Packed, sizeof(s_Packed));

            if (s_Same)
                s_Append({ static_cast<uint16_t>(s_Same->first + 1), s_Same->second.offset, s_Same->second.Stored() });
            else
                s_Append({ 0, e->offset, e->Stored() });

            s_At += s_Same ? s_Same->second.Stored() : e->Stored();
        }

        s_Package.size = s_At;
    }

    // What the partner must end up with, byte for byte.
    std::vector<uint8_t> s_Block(c_Block);

    for (size_t p = 0; p < s_Packages.size(); ++p) {
        Package& s_Package = s_Packages[p];
        Sha256 s_Hash;

        if (!s_Package.entries.empty())
            s_Hash.Add(s_Package.tables.data(), s_Package.tables.size());

        for (const Segment& s : s_Package.segments)
            for (uint64_t s_Done = 0; s_Done < s.size;) {
                const size_t s_Size = static_cast<size_t>(std::min<uint64_t>(s_Block.size(), s.size - s_Done));

                if (Stop(p_Cancel, p_Error))
                    return nullptr;

                if (!ReadAt(s.game ? s_GameFiles[s.game - 1] : s_Pack->m_Files[p], s.offset + s_Done, s_Block.data(), s_Size)) {
                    p_Error = "can't read " + s_Package.name;
                    return nullptr;
                }

                s_Hash.Add(s_Block.data(), s_Size);
                s_Done += s_Size;
            }

        s_Package.sha256 = s_Hash.Hex();
        s_Pack->m_Info.install += s_Package.size;
    }

    ByteWriter w;
    w.Raw(c_Magic, 8);
    w.U32(0); // the recipe's size, below
    w.U16(static_cast<uint16_t>(s_Game.size()));

    for (const auto& s_Name : s_Game)
        w.Str(s_Name);

    w.U16(static_cast<uint16_t>(s_Packages.size()));

    for (const Package& s_Package : s_Packages) {
        const bool s_Tables = !s_Package.entries.empty();
        w.Str(s_Package.name);
        w.U64(s_Package.size);
        w.Str(s_Package.sha256);
        w.U32(static_cast<uint32_t>(s_Package.segments.size() + (s_Tables ? 1 : 0)));

        if (s_Tables) {
            w.U16(0);
            w.U64(s_Package.tables.size());
        }

        for (const Segment& s : s_Package.segments) {
            w.U16(s.game);

            if (s.game)
                w.U64(s.offset);

            w.U64(s.size);
        }
    }

    s_Pack->m_Memory = std::move(w.Data());
    const uint32_t s_RecipeSize = static_cast<uint32_t>(s_Pack->m_Memory.size());
    std::memcpy(s_Pack->m_Memory.data() + 8, &s_RecipeSize, sizeof(s_RecipeSize));
    s_Pack->Add(-1, 0, s_RecipeSize);

    for (size_t p = 0; p < s_Packages.size(); ++p) {
        if (!s_Packages[p].entries.empty()) {
            const uint64_t s_From = s_Pack->m_Memory.size();
            s_Pack->m_Memory.insert(s_Pack->m_Memory.end(), s_Packages[p].tables.begin(), s_Packages[p].tables.end());
            s_Pack->Add(-1, s_From, s_Packages[p].tables.size());
        }

        for (const Segment& s : s_Packages[p].segments)
            if (!s.game)
                s_Pack->Add(static_cast<int>(p), s.offset, s.size);
    }

    Sha256 s_Id;

    for (uint64_t s_At = 0; s_At < s_Pack->m_Info.download;) {
        const size_t s_Size = static_cast<size_t>(std::min<uint64_t>(s_Block.size(), s_Pack->m_Info.download - s_At));

        if (Stop(p_Cancel, p_Error))
            return nullptr;

        if (!s_Pack->Read(s_At, s_Block.data(), s_Size)) {
            p_Error = "can't read the mission's files";
            return nullptr;
        }

        s_Id.Add(s_Block.data(), s_Size);
        s_At += s_Size;
    }

    s_Pack->m_Info.id = s_Id.Hex();
    s_Pack->m_Info.name = p_Name;

    if (s_Pack->m_Info.id.empty()) {
        p_Error = "can't check the mission's files";
        return nullptr;
    }

    return s_Pack;
}

bool SharePack::Read(uint64_t p_At, uint8_t* p_Out, size_t p_Size) {
    if (p_At > m_Info.download || p_Size > m_Info.download - p_At)
        return false;

    auto s_Range = std::upper_bound(m_Ranges.begin(), m_Ranges.end(), p_At, [](uint64_t a, const Range& r) { return a < r.at; });

    for (--s_Range; p_Size; ++s_Range) {
        const uint64_t s_Skip = p_At - s_Range->at;
        const size_t s_Size = static_cast<size_t>(std::min<uint64_t>(p_Size, s_Range->size - s_Skip));

        if (s_Range->file < 0)
            std::memcpy(p_Out, m_Memory.data() + s_Range->offset + s_Skip, s_Size);
        else if (!ReadAt(m_Files[static_cast<size_t>(s_Range->file)], s_Range->offset + s_Skip, p_Out, s_Size))
            return false;

        p_At += s_Size;
        p_Out += s_Size;
        p_Size -= s_Size;
    }

    return true;
}

std::vector<uint8_t> SharePack::Chunk(uint32_t p_Index) {
    if (p_Index >= Chunks())
        return {};

    const uint64_t s_At = uint64_t(p_Index) * kShareChunk;
    std::vector<uint8_t> s_Out(static_cast<size_t>(std::min<uint64_t>(kShareChunk, m_Info.download - s_At)));
    return Read(s_At, s_Out.data(), s_Out.size()) ? s_Out : std::vector<uint8_t>();
}

bool UnpackShare(const fs::path& p_Download, const ShareInfo& p_Info, const fs::path& p_Runtime, const fs::path& p_Out,
    std::vector<std::string>& p_Files, std::string& p_Error, std::atomic<int>* p_Percent, const std::atomic<bool>* p_Cancel) {
    p_Files.clear();

    if (p_Info.id.empty() || Sha256File(p_Download) != p_Info.id) {
        p_Error = "the download is damaged";
        return false;
    }

    p_Error = "the download isn't a mission this version can install";
    std::error_code s_Ec;
    const uint64_t s_DownloadSize = fs::file_size(p_Download, s_Ec);
    std::ifstream s_In(p_Download, std::ios::binary);
    std::vector<uint8_t> s_Recipe(12);

    if (!ReadAt(s_In, 0, s_Recipe.data(), 12) || std::memcmp(s_Recipe.data(), c_Magic, 8) != 0)
        return false;

    const uint32_t s_RecipeSize = Get<uint32_t>(s_Recipe, 8);

    if (s_RecipeSize < 12 || s_RecipeSize > c_MaxRecipe || s_RecipeSize > s_DownloadSize)
        return false;

    s_Recipe.resize(s_RecipeSize);

    if (!ReadAt(s_In, 0, s_Recipe.data(), s_Recipe.size()))
        return false;

    ByteReader r(s_Recipe.data() + 12, s_Recipe.size() - 12);
    uint16_t s_GameCount = 0, s_Count = 0;
    std::vector<std::string> s_Game;

    if (!r.U16(s_GameCount))
        return false;

    for (uint16_t i = 0; i < s_GameCount; ++i)
        if (!r.Str(s_Game.emplace_back(), 64) || !IsGamePackage(s_Game.back()))
            return false;

    if (!r.U16(s_Count) || !s_Count)
        return false;

    std::map<uint16_t, std::ifstream> s_GameFiles;
    std::vector<uint8_t> s_Block(c_Block);
    uint64_t s_From = s_RecipeSize, s_Total = 0;

    for (uint16_t i = 0; i < s_Count; ++i) {
        std::string s_Name, s_Sha;
        uint64_t s_Size = 0, s_Done = 0;
        uint32_t s_Segments = 0;

        if (!r.Str(s_Name, 64) || !IsShareFile(s_Name) || std::find(p_Files.begin(), p_Files.end(), s_Name) != p_Files.end() ||
            !r.U64(s_Size) || !r.Str(s_Sha, 64) || !r.U32(s_Segments) || s_Size > c_MaxInstall || (s_Total += s_Size) > p_Info.install)
            return false;

        p_Files.push_back(s_Name);
        std::ofstream s_Out(p_Out / s_Name, std::ios::binary | std::ios::trunc);
        Sha256 s_Hash;

        for (uint32_t n = 0; n < s_Segments; ++n) {
            Segment s;

            if (!r.U16(s.game) || s.game > s_Game.size() || (s.game && !r.U64(s.offset)) || !r.U64(s.size) || s.size > s_Size - s_Done)
                return false;

            std::ifstream* s_Source = &s_In;

            if (s.game) {
                const auto [it, s_New] = s_GameFiles.try_emplace(s.game);

                if (s_New)
                    it->second.open(p_Runtime / s_Game[s.game - 1], std::ios::binary);

                s_Source = &it->second;
            }
            else {
                s.offset = s_From;
                s_From += s.size;
            }

            for (uint64_t s_At = 0; s_At < s.size;) {
                const size_t s_Part = static_cast<size_t>(std::min<uint64_t>(s_Block.size(), s.size - s_At));

                if (Stop(p_Cancel, p_Error))
                    return false;

                if (!ReadAt(*s_Source, s.offset + s_At, s_Block.data(), s_Part)) {
                    p_Error = s.game ? "your game files differ from the host's (" + s_Game[s.game - 1] + "). Update the game on both PCs." : "the download is damaged";
                    return false;
                }

                s_Hash.Add(s_Block.data(), s_Part);
                s_Out.write(reinterpret_cast<const char*>(s_Block.data()), static_cast<std::streamsize>(s_Part));
                s_At += s_Part;
            }

            s_Done += s.size;

            if (p_Percent)
                *p_Percent = static_cast<int>((s_Total - s_Size + s_Done) * 100 / std::max<uint64_t>(1, p_Info.install));
        }

        s_Out.close();

        if (!s_Out) {
            p_Error = "can't write the mission's files. Is the disk full?";
            return false;
        }

        if (s_Done != s_Size)
            return false;

        if (s_Hash.Hex() != s_Sha) {
            p_Error = "your game files differ from the host's (" + s_Name + "). Update the game on both PCs.";
            return false;
        }
    }

    p_Error.clear();
    return true;
}

ShareReceiver::ShareReceiver(const fs::path& p_File, uint64_t p_Size) :
    m_Size(p_Size), m_Chunks(static_cast<uint32_t>((p_Size + kShareChunk - 1) / kShareChunk)) {
    std::error_code s_Ec;
    const uint64_t s_Have = fs::file_size(p_File, s_Ec);

    if (!s_Ec) {
        m_Next = s_Have >= p_Size ? (s_Have == p_Size ? m_Chunks : 0) : static_cast<uint32_t>(s_Have / kShareChunk);
        fs::resize_file(p_File, Have(), s_Ec);
    }

    m_Asked = m_Next;
    m_File.open(p_File, std::ios::binary | std::ios::app);
    m_Failed = !m_File;
}

size_t ShareReceiver::SizeOf(uint32_t p_Index) const {
    return static_cast<size_t>(std::min<uint64_t>(kShareChunk, m_Size - uint64_t(p_Index) * kShareChunk));
}

void ShareReceiver::Slower(double p_Now, double p_Factor) {
    m_Starting = false;

    // Once a round trip: one full buffer loses or delays many at a time.
    if (p_Now - m_SlowedAt > m_Rtt) {
        m_SlowedAt = p_Now;
        m_Window = std::max(16.0, m_Window * p_Factor);
    }
}

void ShareReceiver::Request(double p_Now, Wanted& p_Out) {
    constexpr uint32_t c_Ahead = 8192; // chunks kept in memory while an earlier one is missing
    const double s_Patience = std::max(0.4, m_Rtt * 2.5);
    p_Out.clear();

    if (m_RateFrom < 0.0)
        m_RateFrom = p_Now;
    else if (p_Now - m_RateFrom >= 1.0) {
        const double s_Rate = static_cast<double>(m_RateBytes) / (p_Now - m_RateFrom);
        m_Rate = m_Rate > 0.0 ? m_Rate * 0.7 + s_Rate * 0.3 : s_Rate;
        m_RateBytes = 0;
        m_RateFrom = p_Now;
    }

    std::erase_if(m_Flying, [&](const auto& f) {
        if (p_Now - f.second < s_Patience)
            return false;

        m_Lost.push_back(f.first);
        return true;
    });

    // A few lost are the link's own; many at once are ours, sent faster than it carries.
    if (m_Lost.size() > m_Window * 0.05)
        Slower(p_Now, 0.7);

    const auto s_Ask = [&](uint32_t p_Index) {
        m_Flying[p_Index] = p_Now;

        if (!p_Out.empty() && p_Out.back().first + p_Out.back().second == p_Index && p_Out.back().second < 1024)
            ++p_Out.back().second;
        else
            p_Out.push_back({ p_Index, uint16_t(1) });
    };

    std::sort(m_Lost.begin(), m_Lost.end(), std::greater<>());

    while (!m_Lost.empty() && m_Flying.size() < m_Window && p_Out.size() < kShareRanges) {
        s_Ask(m_Lost.back());
        m_Lost.pop_back();
    }

    while (p_Out.size() < kShareRanges && m_Asked < m_Chunks && m_Asked - m_Next < c_Ahead && m_Flying.size() < m_Window)
        s_Ask(m_Asked++);
}

void ShareReceiver::Take(uint32_t p_Index, const uint8_t* p_Data, size_t p_Size, double p_Now) {
    if (m_Failed || p_Index < m_Next || p_Index >= m_Asked || p_Size != SizeOf(p_Index) || m_Early.contains(p_Index))
        return;

    if (const auto it = m_Flying.find(p_Index); it != m_Flying.end()) {
        const double s_Rtt = p_Now - it->second;
        m_Flying.erase(it);
        m_BestRtt = std::min(m_BestRtt, s_Rtt);
        m_Rtt = m_Rtt * 0.95 + s_Rtt * 0.05;

        // A queue building up somewhere shows as answers taking longer: ease off before it spills.
        if (s_Rtt > m_BestRtt + 0.25)
            Slower(p_Now, 0.85);
        else
            m_Window = std::min(4096.0, m_Window + (m_Starting ? 1.0 : 8.0 / m_Window));
    }
    else
        std::erase(m_Lost, p_Index); // slower than our patience, but here

    m_RateBytes += p_Size;
    m_Early.emplace(p_Index, std::vector<uint8_t>(p_Data, p_Data + p_Size));

    for (auto it = m_Early.begin(); it != m_Early.end() && it->first == m_Next; it = m_Early.erase(it), ++m_Next)
        m_File.write(reinterpret_cast<const char*>(it->second.data()), static_cast<std::streamsize>(it->second.size()));

    if (Done())
        m_File.flush();

    m_Failed = !m_File;
}

namespace {
    constexpr const char* c_List = "packagedefinition.txt";

    bool Move(const fs::path& p_From, const fs::path& p_To) {
        return MoveFileExW(p_From.c_str(), p_To.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }
}

bool ShareFolder::Load(const fs::path& p_File, Record& p_Out) {
    std::ifstream s_In(p_File);
    p_Out = {};

    if (!std::getline(s_In, p_Out.list) || !std::getline(s_In, p_Out.name))
        return false;

    // Our own file, but it names files that get replaced and deleted.
    for (std::string s_File; std::getline(s_In, s_File);)
        if (IsShareFile(s_File))
            p_Out.files.push_back(s_File);

    return !p_Out.files.empty();
}

bool ShareFolder::Save(const fs::path& p_File, const Record& p_Record) {
    fs::path s_New = p_File;
    s_New += ".tmp";
    {
        std::ofstream s_Out(s_New, std::ios::trunc);
        s_Out << p_Record.list << '\n' << p_Record.name << '\n';

        for (const auto& s_File : p_Record.files)
            s_Out << s_File << '\n';

        s_Out.close();

        if (!s_Out)
            return false;
    }

    return Move(s_New, p_File);
}

std::string ShareFolder::Blocked(const ShareInfo& p_Info) const {
    std::error_code s_Ec;
    Record s_Ours;
    Load(m_Folder / "installed.txt", s_Ours);

    for (const auto& s_File : fs::directory_iterator(m_Runtime, s_Ec)) {
        const std::string s_Name = s_File.path().filename().string();

        if (s_Name != c_List && IsShareFile(s_Name) && std::find(s_Ours.files.begin(), s_Ours.files.end(), s_Name) == s_Ours.files.end())
            return "Your game already has other mods (" + s_Name + "), which this would replace. Install the mission with the tool you used for them.";
    }

    if (s_Ec)
        return "Can't open the game's Runtime folder.";

    // The download, and next to it what it becomes.
    if (const auto s_Space = fs::space(m_Runtime, s_Ec); !s_Ec && s_Space.available < p_Info.download + p_Info.install + (1ull << 30))
        return "Not enough free disk space: " + std::to_string((p_Info.download + p_Info.install + (1ull << 30)) / 1000000000 + 1) + " GB are needed.";

    return {};
}

bool ShareFolder::Stage(const ShareInfo& p_Info, const std::vector<std::string>& p_Files) {
    Record s_Record { {}, p_Info.name, p_Files };
    std::replace_if(s_Record.name.begin(), s_Record.name.end(), [](char c) { return static_cast<unsigned char>(c) < 32; }, ' ');
    s_Record.list = Sha256File(Unpacked() / c_List);
    std::error_code s_Ec;
    fs::remove(m_Folder / "remove", s_Ec);
    return !s_Record.list.empty() && Save(Unpacked() / "ready.txt", s_Record);
}

bool ShareFolder::RemoveNext() {
    std::error_code s_Ec;
    fs::remove_all(Unpacked(), s_Ec);
    return !!(std::ofstream(m_Folder / "remove") << "1");
}

bool ShareFolder::Pending() const {
    std::error_code s_Ec;
    return fs::exists(Unpacked() / "ready.txt", s_Ec) || fs::exists(m_Folder / "remove", s_Ec);
}

std::string ShareFolder::Installed() const {
    Record s_Record;
    return Load(m_Folder / "installed.txt", s_Record) ? (s_Record.name.empty() ? "Custom missions" : s_Record.name) : std::string();
}

std::string ShareFolder::Remove() {
    std::error_code s_Ec;
    Record s_Record;

    if (Load(m_Folder / "installed.txt", s_Record)) {
        // The list first: without it the game doesn't look at the packages. One we didn't write
        // (Steam repaired or updated the game) stays.
        if (Sha256File(m_Runtime / c_List) == s_Record.list && (!fs::copy_file(m_Folder / c_List, m_Runtime / "packagedefinition.tmp",
            fs::copy_options::overwrite_existing, s_Ec) || !Move(m_Runtime / "packagedefinition.tmp", m_Runtime / c_List)))
            return "could not put the game's own package list back: let Steam check the game's files";

        for (const auto& s_File : s_Record.files)
            if (s_File != c_List)
                fs::remove(m_Runtime / s_File, s_Ec);

        fs::remove(m_Folder / "installed.txt", s_Ec);
    }

    fs::remove(m_Folder / "remove", s_Ec);
    return "removed " + s_Record.name;
}

std::string ShareFolder::Apply() {
    std::error_code s_Ec;
    Record s_New, s_Old;

    if (fs::exists(m_Folder / "remove", s_Ec))
        return Remove();

    if (!Load(Unpacked() / "ready.txt", s_New))
        return {};

    // The game's own list, to put back one day. Not when it is ours from last time.
    const bool s_Had = Load(m_Folder / "installed.txt", s_Old);
    const std::string s_Now = Sha256File(m_Runtime / c_List);

    if (!(s_Had && s_Now == s_Old.list) && s_Now != s_New.list && !fs::copy_file(m_Runtime / c_List, m_Folder / c_List, fs::copy_options::overwrite_existing, s_Ec))
        return "could not keep the game's package list; nothing was changed";

    // Written before anything moves, so that whatever happens we still know which files are ours.
    Record s_Both = s_New;

    for (const auto& s_File : s_Old.files)
        if (std::find(s_Both.files.begin(), s_Both.files.end(), s_File) == s_Both.files.end())
            s_Both.files.push_back(s_File);

    s_Both.list = s_Had && s_Now == s_Old.list ? s_Old.list : s_New.list;

    if (!Save(m_Folder / "installed.txt", s_Both))
        return "could not write to the mod's folder; nothing was changed";

    // The list last: until then the game doesn't look at the new packages. One already moved (the
    // start before was cut short) isn't here any more.
    std::stable_partition(s_New.files.begin(), s_New.files.end(), [](const std::string& s) { return s != c_List; });

    for (const auto& s_File : s_New.files)
        if (fs::exists(Unpacked() / s_File, s_Ec) && !Move(Unpacked() / s_File, m_Runtime / s_File))
            return "could not put " + s_File + " into the game (error " + std::to_string(GetLastError()) + "); trying again at the next start";

    for (const auto& s_File : s_Old.files)
        if (s_File != c_List && std::find(s_New.files.begin(), s_New.files.end(), s_File) == s_New.files.end())
            fs::remove(m_Runtime / s_File, s_Ec);

    Save(m_Folder / "installed.txt", s_New);
    fs::remove_all(Unpacked(), s_Ec);
    return "installed " + s_New.name;
}

} // namespace coop
