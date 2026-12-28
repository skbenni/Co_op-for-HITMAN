// HITMAN Co-op by Jordan Rodrigues, changed version "HM Co-op". GPL-3.0 with additional terms, see LICENSE.
#include "TestFramework.h"
#include "coop/CoopSave.h"

using namespace coop;

static CoopSave Sample() {
    CoopSave s;
    s.scene = "assembly:/_pro/scenes/missions/paris/_scene_paris.entity";
    s.host.pos = { 10.f, 20.f, 3.f };
    s.hostOutfit = "suit";
    s.dead = 2;
    s.savedAt = 100;
    s.partner = PlayerKit { { "waiter", 1, 2 }, {}, { { "coin", 3 }, { "key", 1 } } };
    s.partner->xf.pos = { 1.f, 2.f, 3.f };
    s.world.items = { { 5, ItemFlag_Taken, {}, "" } };
    s.world.bodies = { { { 64, BodyPhase::Released, {}, true }, {} } };
    s.world.events = { { "Coop_QuestItem", "key" }, { "Coop_Story", "3" } };
    return s;
}

TEST(CoopSave_ComesBackAsItWas) {
    const auto s_Back = CoopSave::Read(Sample().Write());
    REQUIRE(s_Back.has_value());
    CHECK(s_Back->scene == Sample().scene);
    CHECK(s_Back->dead == 2 && s_Back->savedAt == 100 && s_Back->hostOutfit == "suit");
    REQUIRE(s_Back->partner.has_value());
    CHECK(s_Back->partner->outfit == Sample().partner->outfit);
    CHECK(s_Back->partner->items == Sample().partner->items);
    CHECK(Distance(s_Back->partner->xf.pos, Vec3 { 1.f, 2.f, 3.f }) < 0.01f);
    CHECK(s_Back->world.items.size() == 1 && s_Back->world.items[0].Taken());
    CHECK(s_Back->world.bodies.size() == 1 && s_Back->world.bodies[0].change.dead);
    CHECK(s_Back->world.events.size() == 2 && s_Back->world.events[1].json == "3");
}

TEST(CoopSave_ADamagedFileIsRefused) {
    const auto s_Data = Sample().Write();

    for (size_t i = 0; i < s_Data.size(); ++i)
        CHECK(!CoopSave::Read({ s_Data.begin(), s_Data.begin() + static_cast<std::ptrdiff_t>(i) }));

    auto s_Longer = s_Data;
    s_Longer.push_back(0);
    CHECK(!CoopSave::Read(s_Longer));
}

TEST(CoopSave_TheRightSaveIsFound) {
    std::vector<CoopSave> s_Saves(4, Sample());
    s_Saves[1].host.pos.x += 40.f; // elsewhere
    s_Saves[2].savedAt = 200;      // the same spot, later
    s_Saves[3].dead = 6;           // the same spot, later still, with more dead
    s_Saves[3].savedAt = 300;
    Transform s_At = Sample().host;
    s_At.pos.x += 0.2f;
    CHECK(FindSave(s_Saves, Sample().scene, s_At, "suit", 2) == 2);
    CHECK(FindSave(s_Saves, Sample().scene, s_At, "suit", 6) == 3);
    CHECK(FindSave(s_Saves, Sample().scene, s_Saves[1].host, "suit", 2) == 1);
    CHECK(FindSave(s_Saves, "another", s_At, "suit", 2) == -1);
    s_At.pos.x += 10.f;
    CHECK(FindSave(s_Saves, Sample().scene, s_At, "suit", 2) == -1);
}

TEST(CoopSave_WhatHappenedLaterCounts) {
    WorldSnapshot s_World = Sample().world;
    s_World.items[0].repositoryId = "coin";
    WorldSnapshot s_Later;
    s_Later.items = { { 5, 0, {}, "" }, { 6, 0, {}, "gun" } };
    s_Later.bodies = { { { 64, BodyPhase::Hidden, {}, true, 9 }, {} } };
    s_Later.events = { { "Coop_QuestItem", "key" }, { "Coop_Story", "4" }, { "Coop_Pin", "a" } };
    s_World.Merge(s_Later);
    CHECK(s_World.items.size() == 2 && !s_World.items[0].Taken() && s_World.items[0].repositoryId == "coin");
    CHECK(s_World.bodies.size() == 1 && s_World.bodies[0].change.container == 9);
    CHECK(s_World.events.size() == 3 && s_World.events[1].json == "4");
}

// Measured in Marrakesh: 47 in a closet and in a crate, and where the game lets him out.
TEST(CoopSave_HiddenPartnerComesBackInFrontOfTheHideout) {
    const Transform s_Closet { { 146.67f, -41.37f, -0.80f }, { 0.f, 0.f, 1.f, 0.f } };
    auto s_Out = OutOfHideout({ { 146.637f, -41.4546f, -0.7126f }, {} }, s_Closet, false);
    CHECK(s_Out && Distance(s_Out->pos, { 146.661f, -40.3067f, -0.7689f }) < 0.1f);
    CHECK(!OutOfHideout(*s_Out, s_Closet, false));

    const Transform s_Crate { { 151.15f, 2.41f, -1.21f }, { 0.f, 0.f, 0.8995f, 0.4369f } };
    s_Out = OutOfHideout({ { 151.650f, 3.300f, -0.792f }, {} }, s_Crate, true);
    CHECK(s_Out && Distance(s_Out->pos, { 151.400f, 2.429f, -0.800f }) < 0.1f);
    CHECK(!OutOfHideout(*s_Out, s_Crate, true));
}
