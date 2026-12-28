// HITMAN Co-op by Jordan Rodrigues, changed version "HM Co-op". GPL-3.0 with additional terms, see LICENSE.
#pragma once

#include "coop/Protocol.h"

#include <optional>
#include <string>
#include <vector>

namespace coop {

struct WorldSnapshot {
    std::vector<ItemChange> items;
    std::vector<BodyFrame> bodies;
    std::vector<MsgMissionEvent> events;

    // p_Later's state over ours: an item or a body is where it was last, an event counts once.
    void Merge(const WorldSnapshot& p_Later);
};

// What the game's own save doesn't hold, written by the host beside each of theirs: the partner's
// 47 and the mission's state that only the mod tells the partner's game.
struct CoopSave {
    std::string scene;
    Transform host;             // where the host's 47 stood: the save is found again by it
    std::string hostOutfit;
    uint32_t dead = 0;          // NPCs dead by then, the same
    uint64_t savedAt = 0;       // seconds since 1970
    std::optional<PlayerKit> partner;
    WorldSnapshot world;

    std::vector<uint8_t> Write() const;
    static std::optional<CoopSave> Read(const std::vector<uint8_t>& p_Data);

    // How far a loaded game is from this save (0: the same), nothing if it is another one.
    std::optional<float> Match(const std::string& p_Scene, const Transform& p_Host, const std::string& p_Outfit, uint32_t p_Dead) const;
};

// The save a loaded game belongs to: the closest, the newest of those as close. -1 for none.
int FindSave(const std::vector<CoopSave>& p_Saves, const std::string& p_Scene, const Transform& p_Host, const std::string& p_Outfit, uint32_t p_Dead);

// Where 47 steps out of the closet, or the crate or bin (p_Crate), that p_Place is inside of.
// p_Hideout is the game's own m_rClosetTransform. Nothing if he isn't in this one.
std::optional<Transform> OutOfHideout(const Transform& p_Place, const Transform& p_Hideout, bool p_Crate);

} // namespace coop
