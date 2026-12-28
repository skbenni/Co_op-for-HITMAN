// HITMAN Co-op by Jordan Rodrigues, changed version "HM Co-op". GPL-3.0 with additional terms, see LICENSE.
#include "coop/CoopSave.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace coop {

namespace {
constexpr uint32_t c_Magic = 0x56534B53; // "SKSV"
constexpr uint32_t c_Version = 1;
constexpr uint32_t c_MaxEntries = 8192;

template <class T, class Id>
void MergeById(std::vector<T>& p_Into, const std::vector<T>& p_Later, Id&& p_Id) {
    std::unordered_map<uint64_t, size_t> s_At;

    for (size_t i = 0; i < p_Into.size(); ++i)
        s_At[p_Id(p_Into[i])] = i;

    for (const auto& s_Entry : p_Later) {
        const auto [s_It, s_New] = s_At.try_emplace(p_Id(s_Entry), p_Into.size());

        if (s_New)
            p_Into.push_back(s_Entry);
        else
            p_Into[s_It->second] = s_Entry;
    }
}

template <class Msg, class T, class Take>
bool ReadList(ByteReader& r, std::vector<T>& p_Out, Take&& p_Take) {
    uint32_t s_Count;

    if (!r.U32(s_Count) || s_Count > c_MaxEntries)
        return r.Fail();

    for (uint32_t i = 0; i < s_Count; ++i) {
        Msg s_Msg;

        if (!s_Msg.Read(r))
            return false;

        p_Out.push_back(p_Take(s_Msg));
    }

    return true;
}
}

void WorldSnapshot::Merge(const WorldSnapshot& p_Later) {
    // An item from a loadout is told what it is once, when it is put down.
    std::unordered_map<uint64_t, std::string> s_Kinds;

    for (const auto& s_Item : items)
        if (!s_Item.repositoryId.empty())
            s_Kinds[s_Item.id] = s_Item.repositoryId;

    MergeById(items, p_Later.items, [](const ItemChange& p_Item) { return p_Item.id; });
    MergeById(bodies, p_Later.bodies, [](const BodyFrame& p_Body) { return p_Body.change.id; });

    for (auto& s_Item : items)
        if (const auto s_Kind = s_Kinds.find(s_Item.id); s_Item.repositoryId.empty() && s_Kind != s_Kinds.end())
            s_Item.repositoryId = s_Kind->second;

    for (const auto& s_Event : p_Later.events) {
        // One story is selected at a time; the rest are things that happened.
        std::erase_if(events, [&](const MsgMissionEvent& p_Event) {
            return p_Event.name == s_Event.name && (s_Event.name == "Coop_Story" || p_Event.json == s_Event.json);
        });
        events.push_back(s_Event);
    }
}

std::vector<uint8_t> CoopSave::Write() const {
    ByteWriter w;
    w.U32(c_Magic);
    w.U32(c_Version);
    w.Str(scene);
    WriteTransform(w, host);
    w.Str(hostOutfit);
    w.U32(dead);
    w.U64(savedAt);
    w.Bool(partner.has_value());

    if (partner)
        MsgPlayerKit { 0, 0, *partner }.Write(w);

    w.U32(static_cast<uint32_t>(world.items.size()));
    for (const auto& s_Item : world.items)
        MsgItem { 0, s_Item }.Write(w);

    w.U32(static_cast<uint32_t>(world.bodies.size()));
    for (const auto& s_Body : world.bodies)
        MsgBody { 0, 0, s_Body.change, 0, MsgBody::Snapshot, s_Body.pose }.Write(w);

    w.U32(static_cast<uint32_t>(world.events.size()));
    for (const auto& s_Event : world.events)
        s_Event.Write(w);

    return std::move(w.Data());
}

std::optional<CoopSave> CoopSave::Read(const std::vector<uint8_t>& p_Data) {
    ByteReader r(p_Data);
    CoopSave s;
    uint32_t s_Magic, s_Version;
    uint8_t s_HasKit;

    if (!r.U32(s_Magic) || s_Magic != c_Magic || !r.U32(s_Version) || s_Version != c_Version || !r.Str(s.scene, 256) ||
        !ReadTransform(r, s.host) || !r.Str(s.hostOutfit, 64) || !r.U32(s.dead) || !r.U64(s.savedAt) || !r.U8(s_HasKit) || s_HasKit > 1)
        return std::nullopt;

    if (s_HasKit) {
        MsgPlayerKit s_Kit;

        if (!s_Kit.Read(r))
            return std::nullopt;

        s.partner = std::move(s_Kit.kit);
    }

    if (!ReadList<MsgItem>(r, s.world.items, [](MsgItem& p_Msg) { return std::move(p_Msg.change); }) ||
        !ReadList<MsgBody>(r, s.world.bodies, [](MsgBody& p_Msg) { return BodyFrame { std::move(p_Msg.change), std::move(p_Msg.pose) }; }) ||
        !ReadList<MsgMissionEvent>(r, s.world.events, [](MsgMissionEvent& p_Msg) { return std::move(p_Msg); }) || !r.AtEnd())
        return std::nullopt;

    return s;
}

std::optional<float> CoopSave::Match(const std::string& p_Scene, const Transform& p_Host, const std::string& p_Outfit, uint32_t p_Dead) const {
    // 47 comes back where he was saved, to within a step.
    const float s_Away = Distance(host.pos, p_Host.pos);

    if (scene != p_Scene || s_Away > 1.5f)
        return std::nullopt;

    const float s_Dead = static_cast<float>(dead > p_Dead ? dead - p_Dead : p_Dead - dead);
    return s_Away + (hostOutfit == p_Outfit ? 0.f : 5.f) + 0.5f * s_Dead;
}

int FindSave(const std::vector<CoopSave>& p_Saves, const std::string& p_Scene, const Transform& p_Host, const std::string& p_Outfit, uint32_t p_Dead) {
    int s_Best = -1;
    float s_BestOff = 0.f;

    for (size_t i = 0; i < p_Saves.size(); ++i) {
        const auto s_Off = p_Saves[i].Match(p_Scene, p_Host, p_Outfit, p_Dead);

        if (!s_Off)
            continue;

        const bool s_Close = s_Best >= 0 && std::fabs(*s_Off - s_BestOff) < 0.1f;

        if (s_Best < 0 || (s_Close ? p_Saves[i].savedAt > p_Saves[static_cast<size_t>(s_Best)].savedAt : *s_Off < s_BestOff)) {
            s_Best = static_cast<int>(i);
            s_BestOff = *s_Off;
        }
    }

    return s_Best;
}

std::optional<Transform> OutOfHideout(const Transform& p_Place, const Transform& p_Hideout, bool p_Crate) {
    // Measured in Marrakesh, in the hideout's own space, the same for each of a kind: a closet's
    // place is the one inside, a crate's is where 47 climbs in.
    const Vec3 s_Inside = p_Crate ? Vec3 { 0.53f, -1.14f, 0.42f } : Vec3 {};
    const Vec3 s_Outside = p_Crate ? Vec3 { -0.14f, -0.20f, 0.41f } : Vec3 { 0.f, -1.06f, 0.f };

    // He shifts a little in there as he peeks; outside is over a metre away.
    if (Distance(p_Place.pos, p_Hideout.pos + Rotate(p_Hideout.rot, s_Inside)) > 0.7f)
        return std::nullopt;

    return Transform { p_Hideout.pos + Rotate(p_Hideout.rot, s_Outside), p_Hideout.rot };
}

} // namespace coop
