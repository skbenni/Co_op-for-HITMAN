#include "TestFramework.h"
#include "coop/MissionShare.h"

#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>

using namespace coop;
namespace fs = std::filesystem;

namespace {
struct Resource {
    uint64_t rid;
    std::string type;
    std::vector<uint8_t> stored;
    uint32_t packed = 0; // 0: stored as is
    uint32_t size = 0;
};

void Put(std::vector<uint8_t>& p_Out, const void* p_Data, size_t p_Size) {
    const auto* s = static_cast<const uint8_t*>(p_Data);
    p_Out.insert(p_Out.end(), s, s + p_Size);
}

template <class T>
void Put(std::vector<uint8_t>& p_Out, T p_Value) { Put(p_Out, &p_Value, sizeof(T)); }

void Save(const fs::path& p_File, const std::vector<uint8_t>& p_Data) {
    std::ofstream(p_File, std::ios::binary).write(reinterpret_cast<const char*>(p_Data.data()), static_cast<std::streamsize>(p_Data.size()));
}

std::vector<uint8_t> Load(const fs::path& p_File) {
    std::ifstream s(p_File, std::ios::binary);
    return { std::istreambuf_iterator<char>(s), {} };
}

void Package(const fs::path& p_File, const std::vector<Resource>& p_Resources) {
    const bool s_Patch = p_File.string().find("patch") != std::string::npos;
    std::vector<uint8_t> s_Offsets, s_Info, s_Data, s_Out;
    const size_t s_Start = (s_Patch ? 29 : 25) + p_Resources.size() * (20 + 24 + 9);

    for (const auto& r : p_Resources) {
        Put<uint64_t>(s_Offsets, r.rid);
        Put<uint64_t>(s_Offsets, s_Start + s_Data.size());
        Put<uint32_t>(s_Offsets, r.packed);
        s_Info.insert(s_Info.end(), r.type.rbegin(), r.type.rend());
        Put<uint32_t>(s_Info, 9); // one reference
        Put<uint32_t>(s_Info, 0);
        Put<uint32_t>(s_Info, r.size ? r.size : static_cast<uint32_t>(r.stored.size()));
        Put<uint64_t>(s_Info, 0);
        s_Info.insert(s_Info.end(), 9, uint8_t(r.rid));
        Put(s_Data, r.stored.data(), r.stored.size());
    }

    Put(s_Out, "2KPR\1\0\0\0\0\0\0xx", 13);
    Put<uint32_t>(s_Out, static_cast<uint32_t>(p_Resources.size()));
    Put<uint32_t>(s_Out, static_cast<uint32_t>(s_Offsets.size()));
    Put<uint32_t>(s_Out, static_cast<uint32_t>(s_Info.size()));

    if (s_Patch)
        Put<uint32_t>(s_Out, 0);

    for (const auto* s : { &s_Offsets, &s_Info, &s_Data })
        s_Out.insert(s_Out.end(), s->begin(), s->end());

    Save(p_File, s_Out);
}

std::vector<uint8_t> Bytes(size_t p_Size, uint32_t p_Seed) {
    std::mt19937 s_Rng(p_Seed);
    std::vector<uint8_t> s(p_Size);

    for (auto& b : s)
        b = static_cast<uint8_t>(s_Rng());

    return s;
}

struct Folders {
    fs::path root = fs::temp_directory_path() / ("hm-share-test-" + std::to_string(std::random_device{}()));
    fs::path host = root / "host", guest = root / "guest", out = root / "out", file = root / "mission.part";

    Folders() {
        for (const auto& s : { host, guest, out })
            fs::create_directories(s);

        // 10 bytes of LZ4: "abcd" and then 16 bytes repeating it; the same content plain in the mission.
        const std::vector<uint8_t> s_Lz4 { 0x4C, 'a', 'b', 'c', 'd', 4, 0, 0x00 };
        std::vector<uint8_t> s_Plain;

        for (int i = 0; i < 20; ++i)
            s_Plain.push_back("abcd"[i % 4]);

        // The game's copy is scrambled too.
        std::vector<uint8_t> s_Scrambled = s_Lz4;
        const uint8_t c_Key[] = { 0xdc, 0x45, 0xa6, 0x9c, 0xd3, 0x72, 0x4c, 0xab };

        for (size_t i = 0; i < s_Scrambled.size(); ++i)
            s_Scrambled[i] ^= c_Key[i & 7];

        for (const auto& s : { host, guest }) {
            Package(s / "chunk0.rpkg", { { 1, "TEMP", Bytes(5000, 1) }, { 2, "TEXD", Bytes(90000, 2) } });
            Package(s / "chunk3patch2.rpkg", { { 3, "PRIM", s_Scrambled, 0x80000000u | 8u, 20 } });
            Save(s / "packagedefinition.txt", Bytes(300, 9));
        }

        const std::string s_Contract = R"({"Data":{"Objectives":[{"Id":"00000000-0000-0000-0000-000000000000"}]},"Metadata":{"Id":"124B6964-b3bb-4457-b085-08f9a7dc7fb7","ScenePath":"x"}})";
        // 1 changed, 2 and 3 as in the game, 4 and 5 new.
        Package(host / "chunk0patch100.rpkg", { { 1, "TEMP", Bytes(6000, 4) }, { 2, "TEXD", Bytes(90000, 2) },
            { 5, "JSON", { s_Contract.begin(), s_Contract.end() } } });
        Package(host / "chunk31.rpkg", { { 4, "BOXC", Bytes(70000, 5) }, { 3, "PRIM", s_Plain } });
        Package(host / "chunk30.rpkg", {});
        Save(host / "packagedefinition.txt", Bytes(400, 10));
        Save(host / "evil.dll", Bytes(10, 11));
    }

    ~Folders() {
        std::error_code s_Ec;
        fs::remove_all(root, s_Ec);
    }
};

// Everything asked for arrives `p_Delay` later, a part of it never.
double Download(SharePack& p_Pack, const fs::path& p_File, double p_Loss, double p_Delay, double p_Stop = 1e9) {
    ShareReceiver s_In(p_File, p_Pack.Info().download);
    std::deque<std::pair<double, uint32_t>> s_Wire;
    std::mt19937 s_Rng(7);
    ShareReceiver::Wanted s_Wanted;
    double t = 0.0;

    for (; !s_In.Done() && t < p_Stop && t < 600.0; t += 1.0 / 60) {
        s_In.Request(t, s_Wanted);

        for (const auto& [s_First, s_Count] : s_Wanted)
            for (uint32_t i = 0; i < s_Count; ++i)
                if (std::uniform_real_distribution<>(0, 1)(s_Rng) >= p_Loss)
                    s_Wire.push_back({ t + p_Delay, s_First + i });

        while (!s_Wire.empty() && s_Wire.front().first <= t) {
            const auto s_Data = p_Pack.Chunk(s_Wire.front().second);
            s_In.Take(s_Wire.front().second, s_Data.data(), s_Data.size(), t);

            if (s_Wire.front().second % 5 == 0) // some come twice
                s_In.Take(s_Wire.front().second, s_Data.data(), s_Data.size(), t);

            s_Wire.pop_front();
        }
    }

    return t;
}
}

TEST(ShareFileNames) {
    for (const char* s : { "chunk0patch100.rpkg", "chunk31.rpkg", "packagedefinition.txt" })
        CHECK(IsShareFile(s) && !IsGamePackage(s));

    for (const char* s : { "chunk0.rpkg", "chunk24patch4.rpkg" })
        CHECK(IsGamePackage(s) && !IsShareFile(s));

    for (const char* s : { "", "..\\chunk0patch100.rpkg", "chunk0patch100.rpkg.exe", "chunk.rpkg", "chunk0patch.rpkg", "chunk0patch100.dll", "chunk99999.rpkg",
             "Chunk31.rpkg", "../packagedefinition.txt", "thumbs.dat" })
        CHECK_MSG(!IsShareFile(s) && !IsGamePackage(s), "%s", s);
}

TEST(ShareSendsOnlyWhatTheGameLacks) {
    Folders f;
    std::string s_Error;
    const auto s_Pack = SharePack::Build(f.host, "Test mission", s_Error);
    REQUIRE(s_Pack);
    CHECK(s_Error.empty());
    CHECK(s_Pack->Info().download < 80000);  // not the 90000 of resource 2
    CHECK(s_Pack->Info().install > 166000);
    CHECK(s_Pack->Info().probes == std::vector<uint64_t> { 5 });
    CHECK(s_Pack->Contracts() == std::vector<std::string> { "124b6964-b3bb-4457-b085-08f9a7dc7fb7" });

    // A lossy link, stopped on the way and taken up again.
    Download(*s_Pack, f.file, 0.2, 0.08, 0.2);
    const auto s_Part = fs::file_size(f.file);
    CHECK(s_Part > 0 && s_Part < s_Pack->Info().download);
    Download(*s_Pack, f.file, 0.2, 0.08);

    std::vector<std::string> s_Files;
    CHECK_MSG(UnpackShare(f.file, s_Pack->Info(), f.guest, f.out, s_Files, s_Error), "%s", s_Error.c_str());
    CHECK((s_Files == std::vector<std::string> { "chunk0patch100.rpkg", "chunk30.rpkg", "chunk31.rpkg", "packagedefinition.txt" }));
    CHECK(Load(f.out / "packagedefinition.txt") == Load(f.host / "packagedefinition.txt"));
    // Resource 3 arrives as the game stores it, so this one isn't the host's file byte for byte.
    CHECK(Load(f.out / "chunk0patch100.rpkg") == Load(f.host / "chunk0patch100.rpkg"));

    // The rebuilt packages carry the same missions: a pack made of them needs the same resources.
    for (const auto& s : s_Files)
        fs::copy_file(f.out / s, f.guest / s, fs::copy_options::overwrite_existing);

    const auto s_Again = SharePack::Build(f.guest, "", s_Error);
    REQUIRE(s_Again);
    CHECK(s_Again->Info().probes == s_Pack->Info().probes && s_Again->Info().install == s_Pack->Info().install);
}

TEST(ShareRefusesDamageAndStrangers) {
    Folders f;
    std::string s_Error;
    std::vector<std::string> s_Files;
    const auto s_Pack = SharePack::Build(f.host, "", s_Error);
    REQUIRE(s_Pack);
    Download(*s_Pack, f.file, 0.0, 0.02);
    const auto s_Good = Load(f.file);

    auto s_Bad = s_Good;
    s_Bad[s_Bad.size() / 2] ^= 1;
    Save(f.file, s_Bad);
    CHECK(!UnpackShare(f.file, s_Pack->Info(), f.guest, f.out, s_Files, s_Error));

    // A host that asks for a file it has no business with, however well it is signed.
    for (const char* s_Name : { "chunk0patch100.dll\0", "..\\..\\..\\a.rpkg" }) {
        s_Bad = s_Good;
        const std::string s_Was = "chunk0patch100.rpkg";
        const auto it = std::search(s_Bad.begin(), s_Bad.end(), s_Was.begin(), s_Was.end());
        REQUIRE(it != s_Bad.end());
        std::memcpy(&*it, s_Name, std::strlen(s_Name));
        Save(f.file, s_Bad);
        ShareInfo s_Info = s_Pack->Info();
        s_Info.id = Sha256File(f.file);
        CHECK(!UnpackShare(f.file, s_Info, f.guest, f.out, s_Files, s_Error));
    }

    // Cut short anywhere, and noise: refused, never a crash.
    for (uint32_t i = 0; i < 300; ++i) {
        s_Bad = s_Good;

        if (i % 2)
            s_Bad.resize(i * s_Bad.size() / 300);
        else
            for (int n = 0; n < 3; ++n)
                s_Bad[(i * 7919u + n * 31u) % 1200] = static_cast<uint8_t>(i + n);

        Save(f.file, s_Bad);
        ShareInfo s_Info = s_Pack->Info();
        s_Info.id = Sha256File(f.file);

        if (s_Bad != s_Good)
            CHECK(!UnpackShare(f.file, s_Info, f.guest, f.out, s_Files, s_Error) || s_Bad.size() == s_Good.size());
    }

    // The partner's game is another version: the parts taken from it don't fit.
    Save(f.file, s_Good);
    Package(f.guest / "chunk0.rpkg", { { 1, "TEMP", Bytes(5000, 1) }, { 2, "TEXD", Bytes(90000, 3) } });
    CHECK(!UnpackShare(f.file, s_Pack->Info(), f.guest, f.out, s_Files, s_Error));
    CHECK(s_Error.find("differ") != std::string::npos);
}

TEST(ShareDownloadFillsTheLinkWithoutFloodingIt) {
    struct Link { double rate, delay, loss; };

    for (const Link& l : { Link { 1e6, 0.03, 0.0 }, Link { 4e6, 0.12, 0.01 }, Link { 0.3e6, 0.05, 0.02 } }) {
        Folders f;
        const uint64_t s_Size = static_cast<uint64_t>(l.rate * 40);
        ShareReceiver s_In(f.file, s_Size);
        std::deque<std::pair<double, uint32_t>> s_Wire;
        std::mt19937 s_Rng(3);
        ShareReceiver::Wanted s_Wanted;
        const std::vector<uint8_t> s_Data(kShareChunk, 7);
        double t = 0.0, s_Free = 0.0;
        uint64_t s_Sent = 0;

        for (; !s_In.Done() && t < 400.0; t += 1.0 / 60) {
            s_In.Request(t, s_Wanted);

            for (const auto& [s_First, s_Count] : s_Wanted)
                for (uint32_t i = 0; i < s_Count; ++i) {
                    ++s_Sent;
                    s_Free = std::max(s_Free, t);

                    // The router's queue holds half a second.
                    if (s_Free - t > 0.5 || std::uniform_real_distribution<>(0, 1)(s_Rng) < l.loss)
                        continue;

                    s_Free += kShareChunk / l.rate;
                    s_Wire.push_back({ s_Free + l.delay, s_First + i });
                }

            for (; !s_Wire.empty() && s_Wire.front().first <= t; s_Wire.pop_front()) {
                const uint64_t s_At = uint64_t(s_Wire.front().second) * kShareChunk;
                s_In.Take(s_Wire.front().second, s_Data.data(), static_cast<size_t>(std::min<uint64_t>(kShareChunk, s_Size - s_At)), t);
            }
        }

        CHECK_MSG(t < 60.0, "%.1f MB/s link: %.0f s instead of 40", l.rate / 1e6, t);
        CHECK_MSG(s_Sent * kShareChunk < s_Size * 1.25, "%.1f MB/s link: sent %.2f times", l.rate / 1e6, double(s_Sent) * kShareChunk / double(s_Size));
    }
}

TEST(ShareGoesInAtTheNextStartAndOutAgain) {
    Folders f;
    std::string s_Error;
    std::vector<std::string> s_Files;
    const auto s_Pack = SharePack::Build(f.host, "Test mission", s_Error);
    REQUIRE(s_Pack);
    ShareFolder s_Folder(f.root / "share", f.guest);
    fs::create_directories(s_Folder.Unpacked());
    const auto s_Original = Load(f.guest / "packagedefinition.txt");
    const auto s_Get = [&] {
        fs::create_directories(s_Folder.Unpacked());
        Download(*s_Pack, s_Folder.Download(s_Pack->Info()), 0.0, 0.02);
        CHECK(UnpackShare(s_Folder.Download(s_Pack->Info()), s_Pack->Info(), f.guest, s_Folder.Unpacked(), s_Files, s_Error));
        CHECK(s_Folder.Stage(s_Pack->Info(), s_Files));
    };

    CHECK(s_Folder.Blocked(s_Pack->Info()).empty());
    CHECK(s_Folder.Apply().empty() && !s_Folder.Pending());

    s_Get();
    CHECK(s_Folder.Pending() && s_Folder.Installed().empty());
    CHECK(!fs::exists(f.guest / "chunk31.rpkg") && Load(f.guest / "packagedefinition.txt") == s_Original); // not before the start
    CHECK(s_Folder.Apply() == "installed Test mission");
    CHECK(!s_Folder.Pending() && s_Folder.Installed() == "Test mission");
    CHECK(Load(f.guest / "chunk0patch100.rpkg") == Load(f.host / "chunk0patch100.rpkg"));
    CHECK(Load(f.guest / "packagedefinition.txt") == Load(f.host / "packagedefinition.txt"));
    CHECK(s_Folder.Blocked(s_Pack->Info()).empty()); // ours don't count as other mods

    // Another time over it (an update of the mission), cut short after the first file.
    s_Get();
    fs::rename(s_Folder.Unpacked() / "chunk31.rpkg", f.guest / "chunk31.rpkg");
    CHECK(s_Folder.Apply() == "installed Test mission");

    CHECK(s_Folder.RemoveNext() && s_Folder.Pending());
    CHECK(s_Folder.Apply() == "removed Test mission");
    CHECK(Load(f.guest / "packagedefinition.txt") == s_Original);
    CHECK(!fs::exists(f.guest / "chunk0patch100.rpkg") && !fs::exists(f.guest / "chunk31.rpkg") && fs::exists(f.guest / "chunk0.rpkg"));
    CHECK(s_Folder.Installed().empty() && s_Folder.Apply().empty());

    // Steam updated the game meanwhile: its new list isn't replaced by the old one.
    s_Get();
    s_Folder.Apply();
    Save(f.guest / "packagedefinition.txt", Bytes(500, 77));
    s_Folder.RemoveNext();
    s_Folder.Apply();
    CHECK(Load(f.guest / "packagedefinition.txt") == Bytes(500, 77));

    // Someone else's mods are left alone.
    Package(f.guest / "chunk5patch100.rpkg", {});
    CHECK(s_Folder.Blocked(s_Pack->Info()).find("chunk5patch100.rpkg") != std::string::npos);
}

TEST(ShareNothingInstalled) {
    Folders f;
    std::string s_Error = "x";
    CHECK(!SharePack::Build(f.guest, "", s_Error) && s_Error.empty());
}

// Against a real game folder: HM_SHARE_RUNTIME=<Runtime with the mission> HM_SHARE_OUT=<empty folder>.
TEST(ShareRealGame) {
    size_t n = 0;
    char s_From[512], s_To[512];

    if (getenv_s(&n, s_From, "HM_SHARE_RUNTIME") || !n || getenv_s(&n, s_To, "HM_SHARE_OUT") || !n)
        return;

    std::string s_Error;
    const auto s_Pack = SharePack::Build(s_From, "Real", s_Error);
    CHECK_MSG(s_Pack != nullptr, "%s", s_Error.c_str());

    if (!s_Pack)
        return;

    std::printf("    %.1f MB to send, %.1f MB installed, %zu contracts, id %s\n", s_Pack->Info().download / 1e6, s_Pack->Info().install / 1e6,
        s_Pack->Contracts().size(), s_Pack->Info().id.c_str());
    std::printf("    %.0f s of game time\n", Download(*s_Pack, fs::path(s_To) / "real.part", 0.01, 0.05));
    std::vector<std::string> s_Files;
    CHECK_MSG(UnpackShare(fs::path(s_To) / "real.part", s_Pack->Info(), s_From, s_To, s_Files, s_Error), "%s", s_Error.c_str());
}
