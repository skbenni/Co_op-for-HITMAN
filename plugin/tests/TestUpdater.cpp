#include "TestFramework.h"
#include "Updater.h"

TEST(Updater_ThisVersionsOwnNumberCounts) {
    CHECK(Updater::CompareVersions("0.15.0-hm10", "0.15.0-hm9") == 1);
    CHECK(Updater::CompareVersions("0.15.0-hm4", "0.15.0-hm5") == -1);
    CHECK(Updater::CompareVersions("0.15.0-hm5", "0.15.0-hm5") == 0);
    CHECK(Updater::CompareVersions("0.16.0-hm1", "0.15.0-hm9") == 1);
    CHECK(Updater::CompareVersions("0.12.2", "0.13.0") == -1);
}

// Signed with tools/update-key.ps1: fails when UpdateKey.h isn't the release key's public half.
TEST(Updater_OnlyTheReleaseKeysSignatureCounts) {
    const char* s_Signature = "5ORefJJ/BETGcHAG9Mgc8//95x03h2bSN1me/9lH0q3XNXHrIWR8kQYRF08JSW9hne7RMwzZIMZPWkaA/4piUg==";
    CHECK(Updater::VerifySignature("HM Co-op update", s_Signature));
    CHECK(!Updater::VerifySignature("HM Co-op updatE", s_Signature));
    CHECK(!Updater::VerifySignature("HM Co-op update", ""));
}

TEST(Updater_ReadsTheManifestAndStaysInTheGameFolder) {
    const std::string s_Hash(64, 'a');
    Updater::Manifest m;
    CHECK(Updater::Parse("version 0.15.0-hm6\nbase https://x/\nfile mods/HitmanCoop.dll 5 " + s_Hash + "\nnotes\nHello\n", m));
    CHECK(m.version == "0.15.0-hm6" && m.files.size() == 1 && m.notes == "Hello");
    CHECK(!Updater::Parse("version 1\nbase https://x/\nfile ../evil.dll 5 " + s_Hash + "\n", m));
}
