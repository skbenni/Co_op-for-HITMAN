// Everything HITMAN Co-op draws: the overlay over the game (name tag, marks, radar, compass, HUD,
// notifications, countdown, mission summary) and the CO-OP window. Render thread; what it shows of
// the game thread's state is copied under m_StatusMutex.
#include "HitmanCoop.h"
#include "MenuLayout.h"
#include "BlackBox.h"
#include "CrashTrace.h"
#include "CrashGuards.h"
#include "GameTweaks.h"
#include "PoseHook.h"
#include "SceneClearHook.h"
#include "WorldScript.h"
#include "CoopText.h"
#include "CrashGuards.h"
#include "GamePause.h"
#include "Log.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

#include "IconsMaterialDesign.h"
#include "OnlineWatch.h"
#include "SteamLink.h"
#include "UiKit.h"

namespace {
    using Kit::c_Gold;
    using Kit::c_Red;

    // Good and bad news: green and red, or blue and orange for colour-blind players.
    struct Palette {
        ImVec4 good, bad;
        ImU32 danger;
    };

    Palette Colours(bool p_ColourBlind) {
        if (p_ColourBlind)
            return { ImVec4(0.35f, 0.65f, 1.f, 1.f), ImVec4(1.f, 0.55f, 0.1f, 1.f), IM_COL32(255, 140, 20, 255) };

        return { ImVec4(0.35f, 0.85f, 0.45f, 1.f), c_Red, IM_COL32(255, 70, 60, 255) };
    }

    ImU32 WithAlpha(ImU32 p_Colour, int p_Alpha) { return (p_Colour & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(p_Alpha, 0, 255)) << IM_COL32_A_SHIFT); }

    ImU32 FromRgb(uint32_t p_Rgb, int p_Alpha) { return IM_COL32((p_Rgb >> 16) & 0xFF, (p_Rgb >> 8) & 0xFF, p_Rgb & 0xFF, std::clamp(p_Alpha, 0, 255)); }

    // Where a world point is on screen. Off screen (or behind the camera, found by the point
    // mirrored through the camera, which projects the opposite way) it still gives the direction.
    bool PlaceOnScreen(const coop::Vec3& p_At, const coop::Vec3& p_Camera, ImVec2& p_Out, bool& p_OnScreen) {
        const ImGuiViewport* s_View = ImGui::GetMainViewport();
        const ImVec2 s_Centre(s_View->Pos.x + s_View->Size.x * 0.5f, s_View->Pos.y + s_View->Size.y * 0.5f);
        SVector2 s_Screen;

        if (SDK()->WorldToScreen(SVector3(p_At.x, p_At.y, p_At.z), s_Screen)) {
            p_Out = ImVec2(s_View->Pos.x + s_Screen.x, s_View->Pos.y + s_Screen.y);
            p_OnScreen = p_Out.x > s_View->Pos.x + 24.f && p_Out.x < s_View->Pos.x + s_View->Size.x - 24.f &&
                p_Out.y > s_View->Pos.y + 24.f && p_Out.y < s_View->Pos.y + s_View->Size.y - 24.f;
            return true;
        }

        const coop::Vec3 s_Mirror = p_Camera + (p_Camera - p_At);

        if (!SDK()->WorldToScreen(SVector3(s_Mirror.x, s_Mirror.y, s_Mirror.z), s_Screen))
            return false;

        p_Out = ImVec2(s_Centre.x - (s_View->Pos.x + s_Screen.x - s_Centre.x), s_Centre.y - (s_View->Pos.y + s_Screen.y - s_Centre.y));
        p_OnScreen = false;
        return true;
    }

    // The partner's silhouette while our Instinct is held: every limb of their stand-in in soft
    // purple light, over everything (through walls, as a target shows in Instinct), sized by how
    // far it is and never thinner than a couple of pixels, so it shows from across the map too.
    void DrawSilhouette(ImDrawList* p_List, const SdkWorld::Overlay& p_Overlay, float p_Alpha) {
        const auto& s_Bones = p_Overlay.partnerBones;
        const auto& s_Parents = p_Overlay.partnerParents;
        const ImVec2 s_Origin = ImGui::GetMainViewport()->Pos;
        std::vector<ImVec2> s_Screen(s_Bones.size());
        std::vector<char> s_Ok(s_Bones.size(), 0);

        for (size_t i = 0; i < s_Bones.size(); ++i) {
            SVector2 s_P;
            if (SDK()->WorldToScreen(SVector3(s_Bones[i].x, s_Bones[i].y, s_Bones[i].z), s_P)) {
                s_Screen[i] = ImVec2(s_Origin.x + s_P.x, s_Origin.y + s_P.y);
                s_Ok[i] = 1;
            }
        }

        // Pixels per metre at the partner's distance: half a metre straight up from their pelvis.
        const coop::Vec3 s_Mid = s_Bones[std::min<size_t>(1, s_Bones.size() - 1)];
        const coop::Vec3 s_Up { s_Mid.x, s_Mid.y, s_Mid.z + 0.5f };
        SVector2 s_A, s_B;
        float s_Ppm = 40.f;

        if (SDK()->WorldToScreen(SVector3(s_Mid.x, s_Mid.y, s_Mid.z), s_A) && SDK()->WorldToScreen(SVector3(s_Up.x, s_Up.y, s_Up.z), s_B))
            s_Ppm = std::sqrt((s_B.x - s_A.x) * (s_B.x - s_A.x) + (s_B.y - s_A.y) * (s_B.y - s_A.y)) * 2.f;

        // Only the body: the rig's helper bones (an aim point 1.4 m off, say) and the line from the
        // ground origin up to the pelvis aren't drawn.
        const coop::Vec3 s_Feet = p_Overlay.partnerFeet;
        std::vector<char> s_Body(s_Bones.size(), 0);

        for (size_t i = 0; i < s_Bones.size(); ++i) {
            const float s_Dx = s_Bones[i].x - s_Mid.x, s_Dy = s_Bones[i].y - s_Mid.y, s_Dz = s_Bones[i].z - s_Feet.z;
            s_Body[i] = s_Dx * s_Dx + s_Dy * s_Dy < 0.9f * 0.9f && s_Dz > -0.2f && s_Dz < 2.1f;
        }

        const float s_Core = std::clamp(0.036f * s_Ppm, 1.5f, 12.f);
        struct Pass {
            float radius;
            ImVec4 colour;
        };
        const Pass s_Passes[] = {
            { std::max(s_Core * 2.2f, 4.f), ImVec4(0.60f, 0.30f, 1.f, 0.12f) },
            { std::max(s_Core * 1.45f, 2.5f), ImVec4(0.68f, 0.42f, 1.f, 0.30f) },
            { s_Core, ImVec4(0.84f, 0.68f, 1.f, 0.85f) },
        };

        for (const Pass& s_Pass : s_Passes) {
            const ImU32 s_Col = Kit::Col(s_Pass.colour, p_Alpha);

            for (size_t i = 0; i < s_Bones.size() && i < s_Parents.size(); ++i) {
                const int32_t s_P = s_Parents[i];

                if (s_P <= 0 || !s_Ok[i] || !s_Ok[s_P] || !s_Body[i] || !s_Body[s_P])
                    continue;

                const float s_Len = coop::Distance(s_Bones[i], s_Bones[s_P]);

                if (s_Len < 0.03f || s_Len > 0.65f)
                    continue;

                p_List->AddLine(s_Screen[s_P], s_Screen[i], s_Col, s_Pass.radius * 2.f);
                p_List->AddCircleFilled(s_Screen[i], s_Pass.radius, s_Col, 12);
            }

        }
    }

    // A figure from the partner's head to their feet in the silhouette's light, for when their
    // skeleton can't be read: a head, and a body tapering to the feet.
    void DrawFigure(ImDrawList* p_List, const SdkWorld::Overlay& p_Overlay, float p_Alpha) {
        const ImVec2 s_Origin = ImGui::GetMainViewport()->Pos;
        const coop::Vec3 s_Neck { p_Overlay.partnerHead.x, p_Overlay.partnerHead.y, p_Overlay.partnerHead.z - 0.18f };
        const coop::Vec3 s_Hips { p_Overlay.partnerFeet.x, p_Overlay.partnerFeet.y, p_Overlay.partnerFeet.z + 0.95f };
        SVector2 s_H, s_N, s_P, s_F;

        if (!SDK()->WorldToScreen(SVector3(p_Overlay.partnerHead.x, p_Overlay.partnerHead.y, p_Overlay.partnerHead.z), s_H) ||
            !SDK()->WorldToScreen(SVector3(s_Neck.x, s_Neck.y, s_Neck.z), s_N) || !SDK()->WorldToScreen(SVector3(s_Hips.x, s_Hips.y, s_Hips.z), s_P) ||
            !SDK()->WorldToScreen(SVector3(p_Overlay.partnerFeet.x, p_Overlay.partnerFeet.y, p_Overlay.partnerFeet.z), s_F))
            return;

        const float s_Ppm = std::max(1.f, std::fabs(s_F.y - s_H.y) / std::max(0.5f, p_Overlay.partnerHead.z - p_Overlay.partnerFeet.z));
        const ImVec2 h(s_Origin.x + s_H.x, s_Origin.y + s_H.y), n(s_Origin.x + s_N.x, s_Origin.y + s_N.y), pl(s_Origin.x + s_P.x, s_Origin.y + s_P.y),
            f(s_Origin.x + s_F.x, s_Origin.y + s_F.y);
        const float s_Core = std::clamp(0.07f * s_Ppm, 1.5f, 16.f);
        const ImVec4 s_Cols[] = { ImVec4(0.60f, 0.30f, 1.f, 0.12f), ImVec4(0.68f, 0.42f, 1.f, 0.30f), ImVec4(0.84f, 0.68f, 1.f, 0.85f) };
        const float s_Grow[] = { 2.2f, 1.45f, 1.f };

        for (int i = 0; i < 3; ++i) {
            const ImU32 c = Kit::Col(s_Cols[i], p_Alpha);
            const float r = s_Core * s_Grow[i];
            p_List->AddLine(n, pl, c, r * 2.6f);
            p_List->AddLine(pl, f, c, r * 1.8f);
            p_List->AddCircleFilled(h, std::max(r * 1.5f, 0.11f * s_Ppm * s_Grow[i]), c, 24);
        }
    }

    // Text centred above a point, with a shadow, at a size (1: the UI's).
    void TextShadowed(ImDrawList* p_List, ImVec2 p_At, ImU32 p_Colour, const std::string& p_Text, float p_Scale = 1.f) {
        ImFont* s_Font = ImGui::GetFont();
        const float s_Size = ImGui::GetFontSize() * p_Scale;
        const ImVec2 s_Extent = s_Font->CalcTextSizeA(s_Size, FLT_MAX, 0.f, p_Text.c_str());
        const ImVec2 s_Pos(p_At.x - s_Extent.x * 0.5f, p_At.y - s_Extent.y);
        p_List->AddText(s_Font, s_Size, ImVec2(s_Pos.x + 1.f, s_Pos.y + 1.f), IM_COL32(0, 0, 0, (p_Colour >> IM_COL32_A_SHIFT) & 0xFF), p_Text.c_str());
        p_List->AddText(s_Font, s_Size, s_Pos, p_Colour, p_Text.c_str());
    }

    // An arrow on the screen's edge, pointing the way to something off screen. Kept off the top 120
    // px, where the game lists the objectives (and the HUD starts).
    void EdgeArrow(ImDrawList* p_List, ImVec2 p_Towards, ImU32 p_Colour, const std::string& p_Text, float p_Scale) {
        // A slim chevron on the screen's edge pointing the way, breathing gently, with a small
        // label inside it. Kept off the top 120 px, where the game lists the objectives.
        const ImGuiViewport* s_View = ImGui::GetMainViewport();
        const ImVec2 s_Centre(s_View->Pos.x + s_View->Size.x * 0.5f, s_View->Pos.y + s_View->Size.y * 0.5f);
        ImVec2 s_Dir(p_Towards.x - s_Centre.x, p_Towards.y - s_Centre.y);
        const float s_Len = std::sqrt(s_Dir.x * s_Dir.x + s_Dir.y * s_Dir.y);
        s_Dir = s_Len < 1.f ? ImVec2(0.f, 1.f) : ImVec2(s_Dir.x / s_Len, s_Dir.y / s_Len);
        const float s_HalfW = s_View->Size.x * 0.5f - 46.f;
        const float s_HalfH = s_Dir.y < 0.f ? s_View->Size.y * 0.5f - 120.f : s_View->Size.y * 0.5f - 46.f;
        const float s_T = std::min(s_HalfW / std::max(std::fabs(s_Dir.x), 1e-3f), s_HalfH / std::max(std::fabs(s_Dir.y), 1e-3f));
        const float s_Breath = 1.f + 0.12f * std::sin(static_cast<float>(ImGui::GetTime()) * 2.4f);
        const ImVec2 s_At(s_Centre.x + s_Dir.x * s_T, s_Centre.y + s_Dir.y * s_T);
        const ImVec2 s_Side(-s_Dir.y, s_Dir.x);
        const float s_Size = 9.f * p_Scale * s_Breath;
        const ImVec2 s_Tip(s_At.x + s_Dir.x * s_Size, s_At.y + s_Dir.y * s_Size);
        const ImVec2 s_A(s_At.x - s_Dir.x * s_Size * 0.2f + s_Side.x * s_Size, s_At.y - s_Dir.y * s_Size * 0.2f + s_Side.y * s_Size);
        const ImVec2 s_B(s_At.x - s_Dir.x * s_Size * 0.2f - s_Side.x * s_Size, s_At.y - s_Dir.y * s_Size * 0.2f - s_Side.y * s_Size);
        const ImU32 s_Shadow = IM_COL32(0, 0, 0, ((p_Colour >> IM_COL32_A_SHIFT) & 0xFF) / 2);
        p_List->AddLine(ImVec2(s_A.x + 1.f, s_A.y + 1.f), ImVec2(s_Tip.x + 1.f, s_Tip.y + 1.f), s_Shadow, 2.f * p_Scale);
        p_List->AddLine(ImVec2(s_Tip.x + 1.f, s_Tip.y + 1.f), ImVec2(s_B.x + 1.f, s_B.y + 1.f), s_Shadow, 2.f * p_Scale);
        p_List->AddLine(s_A, s_Tip, p_Colour, 2.f * p_Scale);
        p_List->AddLine(s_Tip, s_B, p_Colour, 2.f * p_Scale);
        p_List->AddCircleFilled(ImVec2(s_At.x - s_Dir.x * s_Size * 0.9f, s_At.y - s_Dir.y * s_Size * 0.9f), 1.7f * p_Scale, p_Colour, 12);
        // The label clear of the chevron, whichever way it points: further in by half its own size.
        const ImVec2 s_Label = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * p_Scale * 0.7f, FLT_MAX, 0.f, p_Text.c_str());
        const float s_In = 18.f * p_Scale + std::fabs(s_Dir.x) * s_Label.x * 0.5f + std::fabs(s_Dir.y) * s_Label.y * 0.5f;
        TextShadowed(p_List, ImVec2(s_At.x - s_Dir.x * s_In, s_At.y - s_Dir.y * s_In + s_Label.y * 0.5f), p_Colour, p_Text, p_Scale * 0.7f);
    }

    // The partner's colour: theirs (or gold) while calm, orange when NPCs are wary of them, red when it's serious.
    ImU32 PartnerColour(const coop::SessionStatus& p_Status, int p_Alpha) {
        const int s_Threat = p_Status.peerStateKnown ? p_Status.peerState.threat : 0;

        if (s_Threat >= coop::Threat_Hunted)
            return IM_COL32(255, 80, 70, p_Alpha);

        if (s_Threat >= coop::Threat_AlertedLow)
            return IM_COL32(255, 150, 50, p_Alpha);

        const uint32_t s_Picked = p_Status.peerStateKnown ? p_Status.peerState.colour : 0;
        return s_Picked ? FromRgb(s_Picked, p_Alpha) : WithAlpha(Kit::Col(Kit::c_Partner), p_Alpha); // purple, as their Instinct glow
    }

    // The game menu named by a player's status (EGameUIMenu + 1), or "".
    const char* MenuName(int p_Menu) {
        return p_Menu > 0 && p_Menu <= static_cast<int>(std::size(c_MenuNames)) ? c_MenuNames[p_Menu - 1] : "";
    }

    // Signal icons, over the partner's head.
    constexpr const char* c_SignalIcons[Signal_Count] = { ICON_MD_THUMB_UP, ICON_MD_PAN_TOOL, ICON_MD_SOS, ICON_MD_VISIBILITY };

    void HelpMarker(const char* p_Text) {
        Kit::SameLineIfFits(ImGui::CalcTextSize(ICON_MD_HELP_OUTLINE).x);
        ImGui::TextDisabled(ICON_MD_HELP_OUTLINE);

        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", p_Text);
    }

    // A hotkey as it is written on the keyboard: "Num 0" for NUMPAD0, "Num +" for ADD.
    std::string KeyLabel(Hotkeys::Action p_Action) {
        std::string s_Name = Hotkeys::Name(Hotkeys::Get(p_Action));
        static constexpr std::pair<const char*, const char*> c_Labels[] = { { "NUMPAD", "Num " }, { "DECIMAL", "Num ," }, { "ADD", "Num +" },
            { "SUBTRACT", "Num -" }, { "MULTIPLY", "Num *" }, { "DIVIDE", "Num /" }, { "MIDDLE", "Middle mouse" } };

        for (const auto& [s_From, s_To] : c_Labels)
            if (const size_t s_At = s_Name.find(s_From); s_At != std::string::npos)
                return s_Name.replace(s_At, std::strlen(s_From), s_To);

        return s_Name;
    }

    // How we are connected, for the line between the two names.
    Kit::Link LinkOf(const coop::SessionStatus& p_Status) {
        switch (p_Status.state) {
            case coop::SessionState::Listening:
            case coop::SessionState::Connecting: return Kit::Link::Waiting;
            case coop::SessionState::Connected: return p_Status.synced ? Kit::Link::Together : Kit::Link::Apart;
            default: return Kit::Link::None;
        }
    }

    // One of the overlay's own small windows (HUD, summary, what's new): the kit's panel, never in
    // the way of the mouse. End with EndPanel.
    bool BeginPanel(const char* p_Id, float p_Alpha) {
        Kit::PushTheme();
        // The mod loader fades every window while its own menu is closed: these are read exactly then.
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.f);
        ImGui::SetNextWindowBgAlpha(p_Alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 10.f));
        const bool s_Open = ImGui::Begin(p_Id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar();
        return s_Open;
    }

    void EndPanel() {
        ImGui::End();
        ImGui::PopStyleVar();
        Kit::PopTheme();
    }
}

std::string HitmanCoop::Hide(const std::string& p_Secret) const {
    return m_Streamer && !p_Secret.empty() ? std::string("(hidden)") : p_Secret;
}

// ---- Over the game ------------------------------------------------------------------------------

void HitmanCoop::DrawOverlay(const SdkWorld::Overlay& p_Overlay, const coop::SessionStatus& p_Status) {
    if (!p_Overlay.inMission || p_Overlay.hidden || !p_Status.synced)
        return;

    ImDrawList* s_List = ImGui::GetBackgroundDrawList();
    const float s_Scale = m_OverlayScale;
    const Palette s_Palette = Colours(m_ColourBlind);
    const auto Dist = [&](float p_Metres) {
        char s_Text[24];
        std::snprintf(s_Text, sizeof(s_Text), m_Feet ? "%.0f ft" : "%.0f m", m_Feet ? p_Metres * 3.28084f : p_Metres);
        return std::string(s_Text);
    };

    // Their silhouette while our Instinct is on, fading in over a quarter second and breathing:
    // their whole skeleton, or (until it is known) a figure from their head to their feet.
    // Not drawn when the game's own Instinct glow shows them (it outlines their real body).
    if (p_Overlay.instinct && p_Overlay.partnerShown && m_ShowSilhouette && !p_Overlay.gameGlow) {
        if (m_InstinctSince < 0.0)
            m_InstinctSince = Now();

        const float s_In = static_cast<float>(std::clamp((Now() - m_InstinctSince) / 0.25, 0.0, 1.0));
        const float s_Alpha = s_In * (0.9f + 0.1f * std::sin(static_cast<float>(Now()) * 3.f));

        if (p_Overlay.partnerBones.size() > 2)
            DrawSilhouette(s_List, p_Overlay, s_Alpha);
        else
            DrawFigure(s_List, p_Overlay, s_Alpha);
    }
    else
        m_InstinctSince = -1.0;

    // The partner: their name over their head, or an arrow to them when they are off screen. Shown
    // even with name tags off while one of us looks for the other.
    if ((m_ShowNameTag || p_Overlay.pulse) && p_Overlay.partnerShown) {
        ImVec2 s_At;
        bool s_OnScreen = false;

        if (PlaceOnScreen(p_Overlay.partnerHead, p_Overlay.camera, s_At, s_OnScreen)) {
            std::string s_Text = p_Status.peerName + "  " + Dist(p_Overlay.partnerDistance);

            // A floor or more apart: which way.
            if (p_Overlay.partnerHeight > 2.5f)
                s_Text += "  " + Dist(p_Overlay.partnerHeight) + " up";
            else if (p_Overlay.partnerHeight < -2.5f)
                s_Text += "  " + Dist(-p_Overlay.partnerHeight) + " down";

            if (p_Status.peerStateKnown && (p_Status.peerState.flags & coop::PlayerFlag_Trespassing))
                s_Text += "  (trespassing)";

            if (p_Status.peerStateKnown && (p_Status.peerState.flags & coop::PlayerFlag_Away))
                s_Text += "  (away)";

            const float s_Pulse = p_Overlay.pulse ? 0.5f + 0.5f * std::sin(static_cast<float>(Now()) * 8.f) : 0.f;

            if (s_OnScreen) {
                // Faint up close, where the partner is plain to see.
                const int s_Alpha = p_Overlay.partnerDistance < 2.5f && !p_Overlay.pulse ? 110 : 235;
                const ImU32 s_Colour = PartnerColour(p_Status, s_Alpha);
                const float s_A = static_cast<float>(s_Alpha) / 255.f;
                const float s_Size = (3.5f + 5.f * s_Pulse) * s_Scale;

                // A slim chevron over their head that breathes, a dot with a soft ring that opens
                // out every few seconds, and above it their name with how
                // far they are (and a floor up or down) under it.
                const float s_T = static_cast<float>(Now());
                const float s_Bob = std::sin(s_T * 2.2f) * 1.6f * s_Scale;
                const float s_W = (5.5f + 4.f * s_Pulse) * s_Scale;
                const ImVec2 s_Tip(s_At.x, s_At.y - 8.f * s_Scale + s_Bob);
                const ImU32 s_Shadow = IM_COL32(0, 0, 0, s_Alpha / 2);

                for (int s_Pass = 0; s_Pass < 2; ++s_Pass) {
                    const float o = s_Pass == 0 ? 1.f : 0.f;
                    const ImU32 c = s_Pass == 0 ? s_Shadow : s_Colour;
                    s_List->AddLine(ImVec2(s_Tip.x - s_W + o, s_Tip.y - s_W * 0.85f + o), ImVec2(s_Tip.x + o, s_Tip.y + o), c, 1.8f * s_Scale);
                    s_List->AddLine(ImVec2(s_Tip.x + o, s_Tip.y + o), ImVec2(s_Tip.x + s_W + o, s_Tip.y - s_W * 0.85f + o), c, 1.8f * s_Scale);
                }

                const ImVec2 s_Dot(s_Tip.x, s_Tip.y - s_W * 1.7f);
                const float s_Ring = std::fmod(s_T, 2.6f) / 2.6f;
                s_List->AddCircleFilled(s_Dot, 1.7f * s_Scale, s_Colour, 12);
                s_List->AddCircle(s_Dot, (2.f + 10.f * s_Ring) * s_Scale, PartnerColour(p_Status, static_cast<int>(static_cast<float>(s_Alpha) * 0.55f * (1.f - s_Ring))), 24, 1.f);

                const float s_Base = ImGui::GetStyle().FontSizeBase * s_Scale;
                const std::string& s_Name = p_Status.peerName;
                std::string s_Info = Dist(p_Overlay.partnerDistance);

                if (p_Overlay.partnerHeight > 2.5f)
                    s_Info += "  " ICON_MD_ARROW_UPWARD " " + Dist(p_Overlay.partnerHeight);
                else if (p_Overlay.partnerHeight < -2.5f)
                    s_Info += "  " ICON_MD_ARROW_DOWNWARD " " + Dist(-p_Overlay.partnerHeight);

                if (p_Status.peerStateKnown && (p_Status.peerState.flags & coop::PlayerFlag_Trespassing))
                    s_Info += "  trespassing";

                if (p_Status.peerStateKnown && (p_Status.peerState.flags & coop::PlayerFlag_Away))
                    s_Info += "  away";

                ImFont* s_NameFont = Kit::Font(Kit::Weight::Bold);
                ImFont* s_InfoFont = Kit::Font(Kit::Weight::Medium);
                const float s_NameSize = s_Base * 0.8f;
                const float s_InfoSize = s_Base * 0.68f;
                const float s_NameW = s_NameFont->CalcTextSizeA(s_NameSize, FLT_MAX, 0.f, s_Name.c_str()).x;
                const float s_InfoW = s_InfoFont->CalcTextSizeA(s_InfoSize, FLT_MAX, 0.f, s_Info.c_str()).x;
                const float s_InfoY = s_Dot.y - 9.f * s_Scale - s_InfoSize;
                const float s_NameY = s_InfoY - 2.f * s_Scale - s_NameSize;
                s_List->AddText(s_NameFont, s_NameSize, ImVec2(s_At.x - s_NameW * 0.5f + 1.f, s_NameY + 1.f), s_Shadow, s_Name.c_str());
                s_List->AddText(s_NameFont, s_NameSize, ImVec2(s_At.x - s_NameW * 0.5f, s_NameY), s_Colour, s_Name.c_str());
                s_List->AddText(s_InfoFont, s_InfoSize, ImVec2(s_At.x - s_InfoW * 0.5f + 1.f, s_InfoY + 1.f), s_Shadow, s_Info.c_str());
                s_List->AddText(s_InfoFont, s_InfoSize, ImVec2(s_At.x - s_InfoW * 0.5f, s_InfoY), Kit::Col(Kit::c_Paper, s_A * 0.8f), s_Info.c_str());
                float s_Above = s_NameY - 3.f * s_Scale;

                if (!p_Overlay.partnerDisguise.empty() && p_Overlay.partnerDisguise != "their suit" && p_Overlay.partnerDistance > 2.5f) {
                    TextShadowed(s_List, ImVec2(s_At.x, s_Above), IM_COL32(220, 220, 220, s_Alpha * 2 / 3), "as " + p_Overlay.partnerDisguise, s_Scale * 0.72f);
                    s_Above -= ImGui::GetFontSize() * s_Scale * 0.8f;
                }

                // Their signal, a big icon that rises and fades.
                if (p_Overlay.signal >= 0 && p_Overlay.signal < Signal_Count) {
                    const int s_SignalAlpha = static_cast<int>(255.f * std::clamp(4.f - p_Overlay.signalAge, 0.f, 1.f));
                    const ImU32 s_SignalColour = p_Overlay.signal == Signal_Help ? WithAlpha(s_Palette.danger, s_SignalAlpha) :
                        PartnerColour(p_Status, s_SignalAlpha);
                    TextShadowed(s_List, ImVec2(s_At.x, s_Above - 6.f - p_Overlay.signalAge * 6.f), s_SignalColour,
                        std::string(c_SignalIcons[p_Overlay.signal]) + " " + c_SignalWords[p_Overlay.signal], s_Scale * 1.6f);
                }

                if (p_Overlay.pulse)
                    s_List->AddCircle(s_At, (18.f + 30.f * s_Pulse) * s_Scale, PartnerColour(p_Status, static_cast<int>(200 * (1.f - s_Pulse))), 32, 3.f);
            }
            else
                EdgeArrow(s_List, s_At, PartnerColour(p_Status, 235), s_Text, s_Scale);
        }
    }

    if (!m_ShowMarks)
        return;

    const uint32_t s_Ours = m_ColourSetting;

    for (const auto& s_Mark : p_Overlay.marks) {
        ImVec2 s_At;
        bool s_OnScreen = false;

        if (!PlaceOnScreen(s_Mark.pos, p_Overlay.camera, s_At, s_OnScreen))
            continue;

        // Fades over its last 3 s; pulses as it appears (a danger mark keeps pulsing).
        const float s_Left = p_Overlay.markSeconds - s_Mark.age;
        const int s_Alpha = static_cast<int>(255.f * std::clamp(s_Left / 3.f, 0.f, 1.f));
        const ImU32 s_Colour = s_Mark.danger ? WithAlpha(s_Palette.danger, s_Alpha) : s_Mark.ours ? FromRgb(s_Ours ? s_Ours : 0x6EC8FF, s_Alpha) :
            PartnerColour(p_Status, s_Alpha);
        const std::string s_Text = std::string(s_Mark.danger ? "Danger: " : s_Mark.target ? "Target: " : "") + s_Mark.label + "  " + Dist(s_Mark.distance);

        if (!s_OnScreen) {
            EdgeArrow(s_List, s_At, s_Colour, s_Text, s_Scale);
            continue;
        }

        const float s_Beat = s_Mark.danger ? 4.f * std::fabs(std::sin(s_Mark.age * 6.f)) : 0.f;
        const float s_Size = (9.f + s_Beat + (s_Mark.age < 1.f ? 8.f * (1.f - s_Mark.age) : 0.f)) * s_Scale;
        s_List->AddQuadFilled(ImVec2(s_At.x, s_At.y - s_Size), ImVec2(s_At.x + s_Size, s_At.y), ImVec2(s_At.x, s_At.y + s_Size),
            ImVec2(s_At.x - s_Size, s_At.y), s_Colour);
        s_List->AddQuad(ImVec2(s_At.x, s_At.y - s_Size - 3.f), ImVec2(s_At.x + s_Size + 3.f, s_At.y), ImVec2(s_At.x, s_At.y + s_Size + 3.f),
            ImVec2(s_At.x - s_Size - 3.f, s_At.y), IM_COL32(0, 0, 0, s_Alpha / 2), 2.f);

        if (s_Mark.target)
            s_List->AddCircle(s_At, s_Size + 7.f, s_Colour, 24, 2.f);

        TextShadowed(s_List, ImVec2(s_At.x, s_At.y - s_Size - 4.f), s_Colour, s_Text, s_Scale);
    }
}

// A small radar by the HUD: the partner, marks (and targets, if asked) around our 47, turned with the camera.
void HitmanCoop::DrawRadar(const SdkWorld::Overlay& p_Overlay, const coop::SessionStatus& p_Status, float p_Top) {
    if (!m_ShowRadar || !p_Overlay.inMission || p_Overlay.hidden || !p_Status.synced)
        return;

    // Flat directions: forward (up on the radar) and the screen's right.
    coop::Vec3 s_Fwd { p_Overlay.cameraForward.x, p_Overlay.cameraForward.y, 0.f };
    coop::Vec3 s_Right { p_Overlay.cameraRight.x, p_Overlay.cameraRight.y, 0.f };
    const float s_FwdLen = coop::Length(s_Fwd), s_RightLen = coop::Length(s_Right);

    if (s_FwdLen < 1e-3f || s_RightLen < 1e-4f)
        return;

    s_Fwd = s_Fwd * (1.f / s_FwdLen);
    s_Right = s_Right * (1.f / s_RightLen);

    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const float s_Radius = 50.f * m_HudScale * m_RadarSize;
    const bool s_Left = m_HudCorner == 1 || m_HudCorner == 3;
    const bool s_Bottom = m_HudCorner >= 2;
    const ImVec2 s_Centre(s_Left ? s_View->Pos.x + 20.f + s_Radius : s_View->Pos.x + s_View->Size.x - 20.f - s_Radius,
        s_Bottom ? p_Top - 12.f - s_Radius : p_Top + 12.f + s_Radius);
    static constexpr float c_Ranges[] = { 25.f, 50.f, 100.f };
    const float s_Range = c_Ranges[std::clamp(m_RadarRange, 0, 2)];
    const Palette s_Palette = Colours(m_ColourBlind);

    ImDrawList* s_List = ImGui::GetBackgroundDrawList();
    const int s_Bg = static_cast<int>(255.f * std::clamp(m_HudOpacity + 0.1f, 0.f, 1.f));
    // A quiet disc: slate glass, a hairline rim, a faint half-range ring, and a small tick ahead.
    s_List->AddCircleFilled(s_Centre, s_Radius, WithAlpha(Kit::Col(Kit::c_Night), s_Bg * 4 / 5), 64);
    s_List->AddCircle(s_Centre, s_Radius, IM_COL32(255, 255, 255, 55), 64, 1.f);
    s_List->AddCircle(s_Centre, s_Radius * 0.5f, IM_COL32(255, 255, 255, 22), 48, 1.f);
    s_List->AddLine(ImVec2(s_Centre.x, s_Centre.y - s_Radius), ImVec2(s_Centre.x, s_Centre.y - s_Radius + 5.f * m_HudScale), IM_COL32(255, 255, 255, 200), 2.f);
    // Our 47: a small chevron pointing the way we look.
    const float s_Me = 3.5f * m_HudScale;
    s_List->AddTriangleFilled(ImVec2(s_Centre.x, s_Centre.y - s_Me * 1.4f), ImVec2(s_Centre.x - s_Me, s_Centre.y + s_Me),
        ImVec2(s_Centre.x + s_Me, s_Centre.y + s_Me), Kit::Col(Kit::c_You));

    char s_RangeText[24];
    std::snprintf(s_RangeText, sizeof(s_RangeText), m_Feet ? "%.0f ft" : "%.0f m", m_Feet ? s_Range * 3.28084f : s_Range);
    {
        const float s_Fs = ImGui::GetStyle().FontSizeBase * m_HudScale * 0.62f;
        ImFont* s_Font = Kit::Font(Kit::Weight::Medium);
        const float s_W = s_Font->CalcTextSizeA(s_Fs, FLT_MAX, 0.f, s_RangeText).x;
        s_List->AddText(s_Font, s_Fs, ImVec2(s_Centre.x - s_W * 0.5f, s_Centre.y + s_Radius - s_Fs - 4.f), IM_COL32(255, 255, 255, 150), s_RangeText);
    }

    const auto Plot = [&](const coop::Vec3& p_At, ImU32 p_Colour, float p_Size, int p_Shape) {
        const coop::Vec3 s_D { p_At.x - p_Overlay.local.x, p_At.y - p_Overlay.local.y, 0.f };
        float s_X = coop::Dot(s_D, s_Right) / s_Range, s_Y = coop::Dot(s_D, s_Fwd) / s_Range;
        const float s_Len = std::sqrt(s_X * s_X + s_Y * s_Y);

        // Out of range: held on the rim, smaller.
        if (s_Len > 0.92f) {
            s_X *= 0.92f / s_Len;
            s_Y *= 0.92f / s_Len;
            p_Size *= 0.7f;
        }

        const ImVec2 s_P(s_Centre.x + s_X * s_Radius, s_Centre.y - s_Y * s_Radius);

        if (p_Shape == 1)
            s_List->AddQuadFilled(ImVec2(s_P.x, s_P.y - p_Size), ImVec2(s_P.x + p_Size, s_P.y), ImVec2(s_P.x, s_P.y + p_Size),
                ImVec2(s_P.x - p_Size, s_P.y), p_Colour);
        else if (p_Shape == 2)
            s_List->AddCircle(s_P, p_Size, p_Colour, 16, 2.f);
        else
            s_List->AddCircleFilled(s_P, p_Size, p_Colour, 16);

        return s_P;
    };

    for (const auto& s_Target : p_Overlay.targets)
        Plot(s_Target, IM_COL32(230, 30, 40, 200), 3.5f * m_HudScale, 2);

    const uint32_t s_Ours = m_ColourSetting;

    for (const auto& s_Mark : p_Overlay.marks)
        Plot(s_Mark.ground, s_Mark.danger ? s_Palette.danger : s_Mark.ours ? FromRgb(s_Ours ? s_Ours : 0x6EC8FF, 220) : PartnerColour(p_Status, 220), 3.2f * m_HudScale, 1);

    if (p_Overlay.partnerShown) {
        const ImVec2 s_P = Plot(p_Overlay.partnerFeet, PartnerColour(p_Status, 240), 3.5f * m_HudScale, 0);
        s_List->AddCircle(s_P, 6.f * m_HudScale, PartnerColour(p_Status, 90), 20, 1.f);

        // Above or below us: a tick that says which.
        if (p_Overlay.partnerHeight > 2.5f)
            s_List->AddTriangleFilled(ImVec2(s_P.x, s_P.y - 12.f), ImVec2(s_P.x - 4.f, s_P.y - 7.f), ImVec2(s_P.x + 4.f, s_P.y - 7.f),
                IM_COL32(255, 255, 255, 220));
        else if (p_Overlay.partnerHeight < -2.5f)
            s_List->AddTriangleFilled(ImVec2(s_P.x, s_P.y + 12.f), ImVec2(s_P.x - 4.f, s_P.y + 7.f), ImVec2(s_P.x + 4.f, s_P.y + 7.f),
                IM_COL32(255, 255, 255, 220));
    }
}

// A compass strip at the top of the screen: which way the partner and the marks are.
void HitmanCoop::DrawCompass(const SdkWorld::Overlay& p_Overlay, const coop::SessionStatus& p_Status) {
    if (!m_ShowCompass || !p_Overlay.inMission || p_Overlay.hidden || !p_Status.synced)
        return;

    coop::Vec3 s_Fwd { p_Overlay.cameraForward.x, p_Overlay.cameraForward.y, 0.f };
    coop::Vec3 s_Right { p_Overlay.cameraRight.x, p_Overlay.cameraRight.y, 0.f };

    if (coop::Length(s_Fwd) < 1e-3f || coop::Length(s_Right) < 1e-4f)
        return;

    s_Fwd = s_Fwd * (1.f / coop::Length(s_Fwd));
    s_Right = s_Right * (1.f / coop::Length(s_Right));

    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const float s_Width = 420.f * m_HudScale, s_Height = 22.f * m_HudScale;
    const ImVec2 s_Min(s_View->Pos.x + (s_View->Size.x - s_Width) * 0.5f, s_View->Pos.y + 14.f);
    const ImVec2 s_Max(s_Min.x + s_Width, s_Min.y + s_Height);
    ImDrawList* s_List = ImGui::GetBackgroundDrawList();
    s_List->AddRectFilled(s_Min, s_Max, WithAlpha(Kit::Col(Kit::c_Night), static_cast<int>(255.f * m_HudOpacity)), s_Height * 0.5f);
    s_List->AddLine(ImVec2((s_Min.x + s_Max.x) * 0.5f, s_Min.y), ImVec2((s_Min.x + s_Max.x) * 0.5f, s_Max.y), IM_COL32(255, 255, 255, 120), 1.f);

    // Bearing, -90 to 90 degrees across the strip; behind us held at its ends.
    const auto Place = [&](const coop::Vec3& p_At, ImU32 p_Colour, const char* p_Label) {
        const coop::Vec3 s_D { p_At.x - p_Overlay.local.x, p_At.y - p_Overlay.local.y, 0.f };
        const float s_Angle = std::atan2(coop::Dot(s_D, s_Right), coop::Dot(s_D, s_Fwd));
        const float s_T = std::clamp(s_Angle / 3.14159265f * 2.f, -1.f, 1.f);
        const ImVec2 s_P((s_Min.x + s_Max.x) * 0.5f + s_T * (s_Width * 0.5f - 10.f), (s_Min.y + s_Max.y) * 0.5f);
        s_List->AddCircleFilled(s_P, 5.f * m_HudScale, p_Colour, 16);

        if (p_Label)
            TextShadowed(s_List, ImVec2(s_P.x, s_Max.y + ImGui::GetFontSize() + 2.f), p_Colour, p_Label);
    };

    for (const auto& s_Mark : p_Overlay.marks)
        Place(s_Mark.ground, s_Mark.danger ? Colours(m_ColourBlind).danger : s_Mark.ours ? FromRgb(m_ColourSetting ? m_ColourSetting.load() : 0x6EC8FF, 230) :
            PartnerColour(p_Status, 230), nullptr);

    if (p_Overlay.partnerShown)
        Place(p_Overlay.partnerFeet, PartnerColour(p_Status, 255), p_Status.peerName.c_str());
}

// The 3-2-1 countdown, big in the middle of the screen, then GO.
void HitmanCoop::DrawCountdown() {
    double s_End;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_End = m_OverlayCountdownEnd;
    }

    const double s_Left = s_End - Now();

    if (s_End < 0.0 || s_Left < -1.2 || s_Left > 10.0)
        return;

    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const bool s_Go = s_Left <= 0.0;
    const std::string s_Text = s_Go ? "GO!" : std::to_string(static_cast<int>(std::ceil(s_Left)));
    const float s_Phase = static_cast<float>(s_Go ? -s_Left : std::ceil(s_Left) - s_Left); // 0 as each number appears
    const int s_Alpha = static_cast<int>(255.f * std::clamp(s_Go ? 1.2f - s_Phase : 1.f, 0.f, 1.f));
    TextShadowed(ImGui::GetForegroundDrawList(), ImVec2(s_View->Pos.x + s_View->Size.x * 0.5f, s_View->Pos.y + s_View->Size.y * 0.38f),
        s_Go ? IM_COL32(120, 255, 140, s_Alpha) : IM_COL32(255, 210, 80, s_Alpha), s_Text, 5.f - 1.5f * s_Phase);
}

// ---- The pause screen ---------------------------------------------------------------------------
// While the partner's menu holds our game (or the mission waits for them to load in): the game
// dimmed, the two names with the line between them, and what is being waited for. It fades in and
// out, so the stop isn't a bare freeze.
void HitmanCoop::DrawPauseScreen(const coop::SessionStatus& p_Status) {
    bool s_Held, s_Waiting, s_OwnMenu;
    double s_For, s_Left, s_WaitLeft;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Held = m_OverlayPartnerHold;
        s_Waiting = m_OverlayWaiting;
        s_OwnMenu = m_OverlayOwnMenu;
        s_For = m_OverlayPauseFor;
        s_Left = m_OverlayPauseLeft;
        s_WaitLeft = m_OverlayWaitLeft;
    }

    ShareView s_Share;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Share = m_ShareView;
    }

    const double s_Now = Now();
    const bool s_Preview = s_Now < m_PausePreviewUntil;

    if (s_Preview) {
        s_Held = true;
        s_Waiting = false;
        s_OwnMenu = false;
        s_For = s_Now - (m_PausePreviewUntil - 6.0);
        s_Left = 120.0 - s_For;
    }

    // Our own pause menu is on screen over it: the game's own then.
    const bool s_Want = s_Share.held || ((s_Held || s_Waiting) && !s_OwnMenu && (s_Preview || p_Status.state == coop::SessionState::Connected));
    const float s_Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);

    // What it says, kept while it fades out.
    if (s_Want) {
        const int s_Menu = p_Status.peerStateKnown ? p_Status.peerState.menu : 0;
        const std::string s_Name = s_Preview || p_Status.peerName.empty() ? std::string("Your partner") : p_Status.peerName;
        m_PausePartner = s_Name;
        m_PauseWaiting = !s_Held && s_Waiting;

        if (s_Share.held) {
            m_PausePartner = s_Share.peerName;
            m_PauseWaiting = true;
            m_PauseTitle = "Waiting for " + s_Share.peerName;
            m_PauseLine = ShareLine();

            if (m_PauseLine.empty())
                m_PauseLine = "They don't have " + s_Share.packName + " yet";

            m_PauseFoot = "The mission starts for both of you once they have it. " + WindowKey() + " to start without them";
        }
        else if (m_PauseWaiting) {
            m_PauseTitle = "Waiting to start";
            m_PauseLine = s_Name + " is still loading";
            m_PauseFoot = "Starts without them in " + Clock(std::max(0.0, s_WaitLeft));
        }
        else {
            m_PauseTitle = "Game paused";
            m_PauseLine = s_Name + " is in " + (s_Menu > 0 ? MenuName(s_Menu) : "the pause menu");
            m_PauseFoot = "Paused for " + Clock(std::max(0.0, s_For)) + ". It goes on when they close it" +
                (s_Left < 60.0 ? ", or in " + Clock(std::max(0.0, s_Left)) : std::string());
        }
    }

    // In over a third of a second, out over a quarter.
    m_PauseFx = std::clamp(m_PauseFx + (s_Want ? s_Dt / 0.35f : -s_Dt / 0.25f), 0.f, 1.f);

    if (m_PauseFx <= 0.f)
        return;

    const float s_Fx = 1.f - std::pow(1.f - m_PauseFx, 3.f);
    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const ImVec2 s_Min = s_View->Pos;
    const ImVec2 s_Max(s_View->Pos.x + s_View->Size.x, s_View->Pos.y + s_View->Size.y);
    // Sized by the height, and never wider than a narrow window has room for.
    const float s_Scale = std::max(0.6f, std::min(s_View->Size.y / 1080.f, s_View->Size.x / 1000.f));
    const float s_Room = s_View->Size.x - 80.f;
    ImDrawList* s_List = ImGui::GetBackgroundDrawList();
    s_List->AddRectFilled(s_Min, s_Max, Kit::Col(Kit::c_Night, 0.55f * s_Fx));

    float s_Y = s_Min.y + s_View->Size.y * 0.36f + (1.f - s_Fx) * 14.f * s_Scale;
    const auto Line = [&](Kit::Weight p_Weight, float p_Size, const ImVec4& p_Colour, const std::string& p_Text) {
        ImFont* s_Font = Kit::Font(p_Weight);
        const std::string s_Shown = Kit::Fit(s_Font, p_Size, p_Text, s_Room);
        const float s_Width = s_Font->CalcTextSizeA(p_Size, FLT_MAX, 0.f, s_Shown.c_str()).x;
        s_List->AddText(s_Font, p_Size, ImVec2(s_Min.x + (s_View->Size.x - s_Width) * 0.5f, s_Y), Kit::Col(p_Colour, s_Fx), s_Shown.c_str());
    };

    const float s_PairSize = 24.f * s_Scale;
    const Kit::Link s_Link = m_PauseWaiting ? Kit::Link::Waiting : Kit::Link::Together;
    const float s_PairWidth = Kit::Pair(nullptr, {}, s_PairSize, s_Room, s_Link, "You", m_PausePartner);
    Kit::Pair(s_List, ImVec2(s_Min.x + (s_View->Size.x - s_PairWidth) * 0.5f, s_Y), s_PairSize, s_Room, s_Link, "You", m_PausePartner, s_Fx);
    s_Y += 54.f * s_Scale;
    Line(Kit::Weight::Bold, 60.f * s_Scale, Kit::c_Paper, m_PauseTitle);
    s_Y += 78.f * s_Scale;
    Line(Kit::Weight::Medium, 27.f * s_Scale, Kit::c_Paper, m_PauseLine);
    s_Y += 42.f * s_Scale;
    Line(Kit::Weight::Regular, 20.f * s_Scale, Kit::c_Muted, m_PauseFoot);
}

// The mission's end: both players side by side, for half a minute.
// What's new in the version the mod just updated itself to: for a while on its first start.
void HitmanCoop::DrawWhatsNew() {
    std::string s_Notes;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Notes = m_WhatsNew;
    }

    if (s_Notes.empty() || m_HideOverlay)
        return;

    if (m_WhatsNewAt < 0.0)
        m_WhatsNewAt = Now();

    if (Now() - m_WhatsNewAt > 45.0)
        return;

    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(s_View->Pos.x + s_View->Size.x * 0.5f, s_View->Pos.y + 60.f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.f, 0.f), ImVec2(std::min(640.f * m_HudScale, s_View->Size.x - 40.f), s_View->Size.y * 0.6f));

    if (BeginPanel("##HitmanCoopWhatsNew", 0.92f)) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * m_HudScale);
        ImGui::TextColored(Kit::c_You, ICON_MD_SYSTEM_UPDATE " HM Co-op updated to %s", c_ModVersion);
        ImGui::PushTextWrapPos(std::min(620.f * m_HudScale, s_View->Size.x - 60.f));
        ImGui::TextUnformatted(s_Notes.c_str());
        ImGui::PopTextWrapPos();
        ImGui::TextDisabled("Also in HM Co-op, on the About page.");
        ImGui::PopFont();
    }

    EndPanel();
}

void HitmanCoop::DrawSummary() {
    Summary s_Summary;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Summary = m_Summary;
    }

    if (Now() - s_Summary.at > 30.0 || m_HideOverlay)
        return;

    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(s_View->Pos.x + s_View->Size.x * 0.5f, s_View->Pos.y + 60.f), ImGuiCond_Always, ImVec2(0.5f, 0.f));

    if (BeginPanel("##HitmanCoopSummary", 0.92f)) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * m_HudScale);
        ImGui::PushFont(Kit::Font(Kit::Weight::Bold), ImGui::GetStyle().FontSizeBase * 1.2f);
        ImGui::TextUnformatted("Mission complete");
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled("in %s", Clock(s_Summary.seconds).c_str());

        if (ImGui::BeginTable("##HitmanCoopSummaryTable", s_Summary.theirsKnown ? 3 : 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("");
            ImGui::TableSetupColumn("You");

            if (s_Summary.theirsKnown)
                ImGui::TableSetupColumn(s_Summary.partner.c_str());

            ImGui::TableHeadersRow();

            const auto Row = [&](const char* p_Name, uint16_t coop::PlayerStats::*p_Field) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(p_Name);
                ImGui::TableNextColumn();
                ImGui::Text("%u", s_Summary.ours.stats.*p_Field);

                if (s_Summary.theirsKnown) {
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", s_Summary.theirs.stats.*p_Field);
                }
            };

            Row("Targets", &coop::PlayerStats::targets);
            Row("Other kills", &coop::PlayerStats::nonTargetKills);
            Row("Knocked out", &coop::PlayerStats::knockouts);
            Row("Spotted", &coop::PlayerStats::spotted);
            Row("Bodies found", &coop::PlayerStats::bodiesFound);
            Row("Challenges", &coop::PlayerStats::challenges);
            ImGui::EndTable();
        }

        const Palette s_Palette = Colours(m_ColourBlind);

        if (s_Summary.silentAssassin.empty())
            ImGui::TextColored(s_Palette.good, ICON_MD_STAR " Team Silent Assassin, as far as co-op can tell");
        else
            ImGui::TextColored(c_Gold, ICON_MD_STAR_BORDER " No Silent Assassin: %s", s_Summary.silentAssassin.c_str());

        ImGui::PopFont();
    }

    EndPanel();
}

void HitmanCoop::DrawHud(const coop::SessionStatus& p_Status, bool p_InMission, const SdkWorld::Overlay& p_Overlay, bool p_Reconnecting) {
    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const bool s_Left = m_HudCorner == 1 || m_HudCorner == 3;
    const bool s_Bottom = m_HudCorner >= 2;
    // Below the corner (where arrows to marks off the top of the screen go), or above the bottom one.
    m_HudBottom = s_Bottom ? s_View->Pos.y + s_View->Size.y - 140.f : s_View->Pos.y + 96.f;

    if (!m_ShowHud || m_HideOverlay || (p_Status.role == coop::SessionRole::None && !p_Reconnecting))
        return;

    coop::MsgPlayerState s_Ours;
    bool s_Waiting;
    double s_WaitLeft, s_Still;
    int s_Ready;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Ours = m_OverlayOurs;
        s_Waiting = m_OverlayWaiting;
        s_WaitLeft = m_OverlayWaitLeft;
        s_Ready = m_OverlayReady;
        s_Still = m_OverlayPartnerStill;
    }

    const Palette s_Palette = Colours(m_ColourBlind);
    ImGui::SetNextWindowPos(ImVec2(s_Left ? s_View->Pos.x + 20.f : s_View->Pos.x + s_View->Size.x - 20.f, m_HudBottom), ImGuiCond_Always,
        ImVec2(s_Left ? 0.f : 1.f, s_Bottom ? 1.f : 0.f));

    // One line for the partner; more only while there is something to say.
    if (BeginPanel("##HitmanCoopHud", m_HudOpacity)) {
        ImGui::PushFont(Kit::Font(Kit::Weight::Medium), ImGui::GetStyle().FontSizeBase * m_HudScale * 0.86f);
        const bool s_Connected = p_Status.state == coop::SessionState::Connected;

        if (s_Connected) {
            const double s_Ping = p_Status.stats.pingMs;
            const double s_Loss = p_Status.stats.lossPercent;
            // Connection quality: ping and loss together.
            const int s_Bars = s_Ping <= 0.0 ? 0 : s_Ping < 80.0 && s_Loss < 2.0 ? 3 : s_Ping < 160.0 && s_Loss < 8.0 ? 2 : 1;
            const ImVec4 s_PingColour = s_Bars == 3 ? s_Palette.good : s_Bars == 2 ? c_Gold : s_Palette.bad;
            Kit::Dot(ImGui::ColorConvertU32ToFloat4(PartnerColour(p_Status, 255)), 5.f * m_HudScale);
            ImGui::SameLine();
            ImGui::PushFont(Kit::Font(Kit::Weight::Bold), 0.f);
            ImGui::TextUnformatted(p_Status.peerName.c_str());
            ImGui::PopFont();

            if (p_Status.synced && p_Overlay.partnerShown) {
                ImGui::SameLine();
                ImGui::TextUnformatted(m_World.Distance(p_Overlay.partnerDistance).c_str());
            }

            ImGui::SameLine();

            if (s_Ping <= 0.0)
                ImGui::TextDisabled(ICON_MD_SIGNAL_CELLULAR_ALT " ...");
            else if (s_Loss >= 2.0)
                ImGui::TextColored(s_PingColour, ICON_MD_SIGNAL_CELLULAR_ALT " %.0f ms, %.0f%% lost", s_Ping, s_Loss);
            else
                ImGui::TextColored(s_PingColour, ICON_MD_SIGNAL_CELLULAR_ALT " %.0f ms", s_Ping);

            // The team's Silent Assassin: a star while it holds, its own line once it's lost.
            if (p_Status.synced && p_Status.peerStateKnown && coop::GameEvents::SilentAssassinBroken(s_Ours, p_Status.peerState).empty()) {
                ImGui::SameLine();
                ImGui::TextColored(s_Palette.good, ICON_MD_STAR);
            }

            if (const size_t s_Unread = m_World.PartnerChatCount() - std::min(m_ChatSeen, m_World.PartnerChatCount()); s_Unread > 0) {
                ImGui::SameLine();
                ImGui::TextColored(Kit::c_Partner, ICON_MD_CHAT " %zu", s_Unread);
            }
        }
        else if (p_Reconnecting)
            ImGui::TextColored(c_Gold, ICON_MD_REFRESH " Reconnecting...");
        else if (p_Status.state == coop::SessionState::Listening)
            ImGui::TextColored(c_Gold, ICON_MD_HOURGLASS_EMPTY " Waiting for your partner");
        else
            ImGui::TextDisabled("%s", coop::SessionStateName(p_Status.state));

        if (const std::string s_Share = ShareLine(); !s_Share.empty())
            ImGui::TextColored(c_Gold, ICON_MD_FILE_DOWNLOAD " %s", s_Share.c_str());

        // What the partner is up to.
        if (s_Connected) {
            const auto& s_Theirs = p_Status.peerState;
            const int s_Menu = p_Status.peerStateKnown ? s_Theirs.menu : 0;

            if (s_Waiting)
                ImGui::TextColored(c_Gold, ICON_MD_HOURGLASS_EMPTY " Waiting for %s to load in (%s)...", p_Status.peerName.c_str(),
                    Clock(s_WaitLeft).c_str());

            if (s_Ready == 2)
                ImGui::TextColored(c_Gold, ICON_MD_HOW_TO_REG " %s asks: ready? (%s)", p_Status.peerName.c_str(),
                    KeyLabel(Hotkeys::Action::ReadyCheck).c_str());
            else if (s_Ready == 1)
                ImGui::TextDisabled(ICON_MD_HOW_TO_REG " Waiting for %s to be ready...", p_Status.peerName.c_str());

            if (p_Status.peerSilence > 2.5 && !p_Status.peerBusy)
                ImGui::TextColored(s_Palette.bad, ICON_MD_WARNING " No word from %s for %.0f s...", p_Status.peerName.c_str(), p_Status.peerSilence);
            else if (p_Status.peerBusy)
                ImGui::TextColored(c_Gold, ICON_MD_HOURGLASS_EMPTY " %s is %s...", p_Status.peerName.c_str(), coop::LoadStageName(p_Status.peerBusyStage));
            else if (p_Status.peerPaused || s_Menu > 0)
                ImGui::TextColored(c_Gold, ICON_MD_PAUSE " %s is in %s%s", p_Status.peerName.c_str(), s_Menu > 0 ? MenuName(s_Menu) : "the pause menu",
                    p_Status.peerPaused && !m_PauseTogether ? " (yours keeps running)" : "");
            else if (p_Status.peerStateKnown && (s_Theirs.flags & coop::PlayerFlag_Away))
                ImGui::TextColored(c_Gold, ICON_MD_DESKTOP_WINDOWS " %s tabbed out of the game", p_Status.peerName.c_str());
            else if (p_Status.synced && s_Still > 120.0)
                ImGui::TextDisabled(ICON_MD_ACCESSIBILITY " %s hasn't moved for %s", p_Status.peerName.c_str(), Clock(s_Still).c_str());
            else if (!p_Status.synced && p_InMission)
                ImGui::TextDisabled("Not in the same mission yet");
            else if (!p_Status.synced)
                ImGui::TextDisabled("In the menus");

            if (p_Status.synced && p_Status.peerStateKnown) {
                const bool s_Trespassing = (s_Theirs.flags & coop::PlayerFlag_Trespassing) != 0;
                const int s_Threat = std::min<int>(s_Theirs.threat, coop::Threat_Count - 1);

                if (s_Threat > 0 || s_Trespassing)
                    ImGui::TextColored(s_Threat >= coop::Threat_Hunted ? s_Palette.bad : c_Gold, ICON_MD_VISIBILITY " %s: %s%s", p_Status.peerName.c_str(),
                        c_ThreatNames[s_Threat], s_Trespassing ? ", trespassing" : "");

                if (!p_Overlay.partnerDisguise.empty() && p_Overlay.partnerDisguise != "their suit")
                    ImGui::TextDisabled("%s is disguised: %s", p_Status.peerName.c_str(), p_Overlay.partnerDisguise.c_str());

                if (const std::string s_Broken = coop::GameEvents::SilentAssassinBroken(s_Ours, s_Theirs); !s_Broken.empty())
                    ImGui::TextDisabled(ICON_MD_STAR_BORDER " Silent Assassin lost: %s", s_Broken.c_str());
            }

            if (p_Status.congested)
                ImGui::TextColored(s_Palette.bad, ICON_MD_WARNING " Connection struggling");
        }

        ImGui::PopFont();
        m_HudBottom = s_Bottom ? ImGui::GetWindowPos().y : ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    }

    EndPanel();
}

void HitmanCoop::DrawToasts() {
    if (!m_ShowToasts || m_HideOverlay)
        return;

    const auto s_Toasts = m_World.CopyToasts();
    const double s_Now = Now();
    const double s_Seconds = m_ToastSeconds;
    bool s_Any = false;

    // Longer messages stay longer (a second for every 40 letters, up to 6 more).
    const auto Life = [&](const SdkWorld::Toast& t) { return s_Seconds + std::min(6.0, static_cast<double>(t.text.size()) / 40.0); };
    std::vector<size_t> s_Alive;

    for (size_t i = 0; i < s_Toasts.size(); ++i)
        if (s_Now - s_Toasts[i].time < Life(s_Toasts[i]))
            s_Alive.push_back(i);

    // At most four at once, the newest: a burst (a few kills, a restart) doesn't fill the screen.
    if (s_Alive.size() > 4)
        s_Alive.erase(s_Alive.begin(), s_Alive.end() - 4);

    s_Any = !s_Alive.empty();

    if (!s_Any)
        return;

    // Cards under the game's objectives list (top left), or top right when the HUD is there: a
    // slate panel with an icon that says who it is from, sliding in and fading out.
    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const bool s_Right = m_HudCorner == 1;
    const float s_Scale = m_HudScale;
    const float s_Base = ImGui::GetStyle().FontSizeBase * s_Scale;
    const float s_Width = std::min(std::max(s_View->Size.x * 0.26f, 300.f * s_Scale), 340.f * s_Scale);
    const float s_Pad = 10.f * s_Scale;
    const Palette s_Palette = Colours(m_ColourBlind);
    ImDrawList* s_List = ImGui::GetBackgroundDrawList(); // over the game, behind the mod's window
    ImFont* s_TextFont = Kit::Font(Kit::Weight::Medium);
    float s_Y = s_View->Pos.y + 160.f;

    for (const size_t s_Index : s_Alive) {
        const auto& s_Toast = s_Toasts[s_Index];
        const double s_Age = s_Now - s_Toast.time;
        const double s_Left = Life(s_Toast) - s_Age;

        const ImVec4 s_Accent = s_Toast.kind == SdkWorld::ToastKind::Warning ? s_Palette.bad : s_Toast.kind == SdkWorld::ToastKind::Partner ? Kit::c_Partner :
            s_Toast.kind == SdkWorld::ToastKind::Chat ? Kit::c_Partner : Kit::c_You;
        const char* s_Icon = s_Toast.kind == SdkWorld::ToastKind::Warning ? ICON_MD_WARNING : s_Toast.kind == SdkWorld::ToastKind::Partner ?
            ICON_MD_PERSON : s_Toast.kind == SdkWorld::ToastKind::Chat ? ICON_MD_CHAT : ICON_MD_INFO;
        std::string s_Text = s_Toast.text;

        if (s_Toast.count > 1)
            s_Text += "  x" + std::to_string(s_Toast.count);

        // In over 0.2 s, out over the last second.
        const float s_In = static_cast<float>(std::clamp(s_Age / 0.2, 0.0, 1.0));
        const float s_Alpha = static_cast<float>(std::clamp(s_Left, 0.0, 1.0)) * s_In;
        const float s_Slide = (1.f - s_In) * (1.f - s_In) * 40.f * s_Scale * (s_Right ? 1.f : -1.f);
        const float s_TextSize = s_Base * 0.74f;
        const float s_TextX = s_Pad * 2.f + s_TextSize;
        const std::vector<std::string> s_Lines = Kit::WrapWords(s_TextFont, s_TextSize, s_Text, s_Width - s_TextX - s_Pad);
        const float s_LineH = s_TextSize * 1.25f;
        const float s_H = s_Pad * 2.f + s_LineH * static_cast<float>(s_Lines.size());
        const float s_X = (s_Right ? s_View->Pos.x + s_View->Size.x - 20.f - s_Width : s_View->Pos.x + 20.f) + s_Slide;
        const ImVec2 s_Min(s_X, s_Y);
        s_List->AddRectFilled(s_Min, ImVec2(s_X + s_Width, s_Y + s_H), Kit::Col(Kit::c_Night, 0.88f * s_Alpha), 8.f * s_Scale);
        s_List->AddText(s_TextFont, s_TextSize, ImVec2(s_X + s_Pad, s_Y + s_Pad), Kit::Col(s_Accent, s_Alpha), s_Icon);

        for (size_t l = 0; l < s_Lines.size(); ++l)
            s_List->AddText(s_TextFont, s_TextSize, ImVec2(s_X + s_TextX, s_Y + s_Pad + s_LineH * static_cast<float>(l)), Kit::Col(Kit::c_Paper, s_Alpha),
                s_Lines[l].c_str());

        s_Y += s_H + 4.f * s_Scale;

        if (s_Y > s_View->Pos.y + s_View->Size.y * 0.75f)
            break;
    }
}

// ---- The CO-OP window ---------------------------------------------------------------------------

void HitmanCoop::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_PEOPLE " HM Co-op"))
        m_ShowWindow = !m_ShowWindow;
}

// Warnings that belong at the top of every page: a version mismatch, co-op being off.
void HitmanCoop::DrawHeader(const coop::SessionStatus& p_Status) {
    if (!m_Unsupported.empty()) {
        Kit::BeginCard("##HitmanCoopOff", Kit::c_Red);
        if (!m_WrongGame.empty())
            Kit::Body("%s", m_WrongGame.c_str());
        else
            Kit::Body("This game version (%s) isn't compatible with HM Co-op %s: the mod loader couldn't find %s in it. "
                "Co-op stays off so nothing can break. Update the game, then get the HM Co-op build made for it.",
                m_GameVersion.c_str(), c_ModVersion, m_Unsupported.c_str());

        Kit::EndCard();
        Kit::Gap(6.f);
    }

    if (p_Status.state == coop::SessionState::Connected && !p_Status.peerModVersion.empty() && p_Status.peerModVersion != c_ModVersion) {
        Kit::BeginCard("##HitmanCoopVersions", Kit::c_Warn);
        Kit::Body(ICON_MD_INFO " %s has HM Co-op %s, you have %s. Both of you need the same version.", p_Status.peerName.c_str(),
            p_Status.peerModVersion.c_str(), c_ModVersion);
        Kit::EndCard();
        Kit::Gap(6.f);
    }

    if (p_Status.state == coop::SessionState::Connected && !p_Status.peerGameVersion.empty() && p_Status.peerGameVersion != m_GameVersion) {
        Kit::BeginCard("##HitmanCoopGames", Kit::c_Warn);
        Kit::Body(ICON_MD_INFO " Different game versions (%s here, %s there): update both games so every NPC stays in step.",
            m_GameVersion.c_str(), p_Status.peerGameVersion.c_str());
        Kit::EndCard();
        Kit::Gap(6.f);
    }
}

void HitmanCoop::DrawSteamFriends(bool p_Hosting) {
    if (!SteamLink::Available()) {
        Kit::Caption(ICON_MD_INFO " Steam invites need the Steam version of HITMAN, signed in to Steam (%s).", SteamLink::Describe().c_str());
        return;
    }

    const std::vector<SteamLink::Friend> s_Friends = SteamLink::Friends();

    if (s_Friends.empty()) {
        Kit::Caption("None of your Steam friends are online right now.");
        return;
    }

    const float s_NameHeight = std::round(Kit::FontPixels());
    const float s_RowH = std::max(Kit::S(40.f), s_NameHeight + std::round(Kit::FontPixels() * 0.8f) + Kit::S(11.f));
    const float s_BtnW = std::max(Kit::S(96.f), Kit::ButtonWidth(ICON_MD_SEND " Invite"));
    const int s_Shown = static_cast<int>(std::min<size_t>(s_Friends.size(), 40));
    const float s_ListH = std::min(static_cast<float>(s_Shown) * (s_RowH + Kit::S(4.f)), Kit::S(230.f));
    ImGui::BeginChild("##HitmanCoopFriends", ImVec2(0.f, s_ListH), ImGuiChildFlags_None);

    for (int i = 0; i < s_Shown; ++i) {
        const SteamLink::Friend& s_Friend = s_Friends[i];
        ImGui::PushID(static_cast<int>(s_Friend.id & 0x7FFFFFFF));
        const ImVec2 s_Row = ImGui::GetCursorScreenPos();
        const float s_W = ImGui::GetContentRegionAvail().x;
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        s_List->AddRectFilled(s_Row, ImVec2(s_Row.x + s_W, s_Row.y + s_RowH), Kit::Col(Kit::c_Slate), Kit::S(6.f));
        const ImVec4 s_DotCol = s_Friend.hosting ? Kit::c_Partner : s_Friend.inHitman ? Kit::c_Good : Kit::c_Faint;
        s_List->AddCircleFilled(ImVec2(s_Row.x + Kit::S(14.f), s_Row.y + s_RowH * 0.5f), Kit::S(4.f), Kit::Col(s_DotCol));
        s_List->PushClipRect(s_Row, ImVec2(s_Row.x + s_W - s_BtnW - Kit::S(12.f), s_Row.y + s_RowH), true);
        Kit::PushFont(Kit::Weight::Medium, 1.f);
        s_List->AddText(ImVec2(s_Row.x + Kit::S(28.f), s_Row.y + Kit::S(5.f)), Kit::Col(Kit::c_Paper), s_Friend.name.c_str());
        Kit::PopFont();
        const char* s_What = s_Friend.hosting ? "Hosting a game you can join" : s_Friend.inHitman ? (s_Friend.played ? "Playing HITMAN, you have played together" : "Playing HITMAN") :
            s_Friend.played ? "Online, you have played together" : "Online";
        Kit::PushFont(Kit::Weight::Regular, 0.8f);
        s_List->AddText(ImVec2(s_Row.x + Kit::S(28.f), s_Row.y + Kit::S(6.f) + s_NameHeight), Kit::Col(s_Friend.hosting ? Kit::c_Partner : Kit::c_Muted), s_What);
        Kit::PopFont();
        s_List->PopClipRect();
        ImGui::SetCursorScreenPos(ImVec2(s_Row.x + s_W - s_BtnW - Kit::S(6.f), s_Row.y + Kit::S(5.f)));

        if (s_Friend.hosting && !p_Hosting) {
            if (Kit::Button(ICON_MD_LOGIN " Join", Kit::Style::Primary, s_BtnW, s_RowH - Kit::S(10.f))) {
                SaveSettings();
                PushCommand({ Command::Kind::Join, SteamLink::Address(s_Friend.id), 0, m_NameBuffer, m_RelayBuffer });
            }
        }
        else if (Kit::Button(ICON_MD_SEND " Invite", s_Friend.inHitman ? Kit::Style::Primary : Kit::Style::Secondary, s_BtnW, s_RowH - Kit::S(10.f))) {
            if (p_Hosting)
                SteamLink::Invite(s_Friend.id);
            else {
                // Host first; the invite goes out once hosting (see DrawPlayTab).
                m_PendingInvite = s_Friend.id;
                SaveSettings();
                PushCommand({ Command::Kind::Host, {}, static_cast<uint16_t>(m_Port), m_NameBuffer, m_RelayBuffer });
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(s_Row.x, s_Row.y + s_RowH + Kit::S(4.f)));
        ImGui::Dummy(ImVec2(0.f, 0.f));
        ImGui::PopID();
    }

    ImGui::EndChild();

    if (SteamLink::OverlayEnabled()) {
        if (Kit::Button(ICON_MD_GROUP_ADD " Open Steam's invite window", Kit::Style::Ghost)) {
            if (p_Hosting)
                SteamLink::OpenInviteWindow();
            else {
                m_PendingOverlayInvite = true;
                SaveSettings();
                PushCommand({ Command::Kind::Host, {}, static_cast<uint16_t>(m_Port), m_NameBuffer, m_RelayBuffer });
            }
        }
    }
}

void HitmanCoop::DrawJoinBox() {
    const float s_JoinWidth = Kit::ButtonWidth("Join");
    ImGui::SetNextItemWidth(std::max(Kit::S(80.f), ImGui::GetContentRegionAvail().x - s_JoinWidth - Kit::S(44.f) - 2.f * ImGui::GetStyle().ItemSpacing.x));
    const bool s_Enter = ImGui::InputTextWithHint("##HitmanCoopAddress", "Code or address", m_AddressBuffer, sizeof(m_AddressBuffer),
        ImGuiInputTextFlags_EnterReturnsTrue | (m_Streamer ? ImGuiInputTextFlags_Password : 0));
    ImGui::SameLine();

    if (Kit::Button(ICON_MD_CONTENT_PASTE "##paste", Kit::Style::Secondary, Kit::S(44.f), ImGui::GetFrameHeight())) {
        // The code from a chat message, without its spaces.
        if (const char* s_Clip = ImGui::GetClipboardText()) {
            std::string s_Clean;

            for (const char* c = s_Clip; *c && s_Clean.size() + 1 < sizeof(m_AddressBuffer); ++c)
                if (static_cast<unsigned char>(*c) > 0x20)
                    s_Clean += *c;

            strncpy_s(m_AddressBuffer, s_Clean.c_str(), _TRUNCATE);
        }
    }

    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Paste");

    ImGui::SameLine();

    if ((Kit::Button("Join", Kit::Style::Primary, s_JoinWidth, ImGui::GetFrameHeight(), m_AddressBuffer[0] != '\0') || s_Enter) &&
        m_AddressBuffer[0] != '\0') {
        RememberJoin(m_AddressBuffer);
        SaveSettings();
        PushCommand({ Command::Kind::Join, m_AddressBuffer, 0, m_NameBuffer, m_RelayBuffer });
    }

}

void HitmanCoop::DrawPlayTab(const coop::SessionStatus& p_Status, bool p_InMission, const std::optional<coop::RelayState>& p_Relay) {
    const bool s_Active = p_Status.role != coop::SessionRole::None;
    const Palette s_Palette = Colours(m_ColourBlind);
    const bool s_Hosting = p_Status.role == coop::SessionRole::Host;

    // An invite asked for before hosting: sent now that we host.
    if (s_Hosting && SteamLink::Available()) {
        if (m_PendingInvite) {
            SteamLink::Invite(m_PendingInvite);
            m_PendingInvite = 0;
        }

        if (m_PendingOverlayInvite) {
            SteamLink::OpenInviteWindow();
            m_PendingOverlayInvite = false;
        }
    }

    DrawShareCard(p_Status.peerName);

    if (!s_Active) {
        if (p_Status.state == coop::SessionState::Failed && !p_Status.message.empty()) {
            Kit::BeginCard("##HitmanCoopFailed", s_Palette.bad);
            Kit::PushFont(Kit::Weight::Bold, 1.05f);
            ImGui::TextUnformatted("The session ended");
            Kit::PopFont();
            Kit::Body("%s", p_Status.message.c_str());
            bool s_CanReconnect;
            {
                std::lock_guard s_Lock(m_StatusMutex);
                s_CanReconnect = m_OverlayCanReconnect;
            }

            if (s_CanReconnect && Kit::Button(ICON_MD_REFRESH " Reconnect", Kit::Style::Primary))
                PushCommand({ Command::Kind::Reconnect });

            Kit::EndCard();
            Kit::Gap(8.f);
        }

        // The two ways in, side by side where there is room for both.
        const float s_Least = Kit::S(270.f) * std::max(1.f, Kit::FontPixels() / Kit::S(20.f));
        const Kit::MenuTiles s_Tiles(ImGui::GetContentRegionAvail().x, ImGui::GetStyle().ItemSpacing.x, s_Least, s_Least);
        const float s_Height = Kit::S(96.f) + Kit::FontPixels() * 4.2f;
        const auto Way = [&](const char* p_Id, const ImVec4& p_Colour, const char* p_Title, const char* p_Text) {
            Kit::BeginCard(p_Id, p_Colour, s_Tiles.width, s_Height);
            Kit::PushFont(Kit::Weight::Bold, 1.25f);
            ImGui::TextUnformatted(p_Title);
            Kit::PopFont();
            Kit::Caption("%s", p_Text);
            // The controls along the bottom, level in both.
            const float s_Down = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight();

            if (s_Down > 0.f)
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + s_Down);
        };

        Way("##HitmanCoopHost", Kit::c_You, "Host a game", "You get a code for your partner. They play in your mission, and your saves count for both.");

        if (Kit::Button("Host", Kit::Style::Primary, -1.f, ImGui::GetFrameHeight(), m_Unsupported.empty())) {
            SaveSettings();
            PushCommand({ Command::Kind::Host, {}, static_cast<uint16_t>(m_Port), m_NameBuffer, m_RelayBuffer });
        }

        Kit::EndCard();

        if (s_Tiles.sideBySide)
            ImGui::SameLine();

        Way("##HitmanCoopJoin", Kit::c_Partner, "Join a game", "Enter the code your partner gives you.");
        ImGui::BeginDisabled(!m_Unsupported.empty());
        DrawJoinBox();
        ImGui::EndDisabled();
        Kit::EndCard();

        if (!m_RecentJoins.empty()) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Joined before:");

            for (size_t i = 0; i < m_RecentJoins.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                const std::string s_Label = m_Streamer ? "#" + std::to_string(i + 1) : SteamLink::ParseAddress(m_RecentJoins[i], m_ScratchId) ?
                    SteamLink::NameOf(m_ScratchId) : m_RecentJoins[i];
                Kit::SameLineIfFits(Kit::StandardButtonWidth(s_Label.c_str()));

                if (Kit::WrappedSmallButton(s_Label.c_str()))
                    strncpy_s(m_AddressBuffer, m_RecentJoins[i].c_str(), _TRUNCATE);

                ImGui::PopID();
            }
        }

        Kit::Heading("Steam friends");
        DrawSteamFriends(false);

        Kit::Heading("You");

        if (ImGui::InputText(Kit::FieldLabel("Name your partner sees", Kit::S(260.f)).c_str(), m_NameBuffer, sizeof(m_NameBuffer)))
            SaveSettings();

        std::string s_Tailscale;
        {
            std::lock_guard s_Lock(m_StatusMutex);
            s_Tailscale = m_TailscaleAddress;
        }

        if (!m_LanAddress.empty() || !s_Tailscale.empty()) {
            Kit::PushFont(Kit::Weight::Regular, 0.85f);

            if (!m_LanAddress.empty())
                ImGui::TextDisabled("This PC on your network: %s", Hide(m_LanAddress).c_str());

            if (!s_Tailscale.empty()) {
                ImGui::TextDisabled("Tailscale: %s", Hide(s_Tailscale).c_str());
                Kit::SameLineIfFits(Kit::StandardButtonWidth(ICON_MD_CONTENT_COPY));

                if (ImGui::SmallButton(ICON_MD_CONTENT_COPY "##HitmanCoopCopyTailscale")) {
                    ImGui::SetClipboardText(s_Tailscale.c_str());
                    m_TailscaleCopied = true;
                }
            }

            Kit::PopFont();
        }

        Kit::Gap(4.f);
        Kit::Caption("Both of you need HM Co-op %s and a location you both own. It works from the menus and in a mission.", c_ModVersion);
        return;
    }

    // Hosting, nobody in yet: the ways for the partner to come in.
    if (s_Hosting && p_Status.state != coop::SessionState::Connected) {
        Kit::BeginCard("##HitmanCoopWaiting", Kit::c_Gold);
        Kit::PushFont(Kit::Weight::Bold, 1.25f);
        ImGui::TextUnformatted("Give your partner this code");
        Kit::PopFont();
        Kit::Caption("They open HM Co-op, type it under \"Join a game\" and are taken into your mission. Or invite a Steam friend below.");

        if (p_Relay) {
            Kit::Gap(6.f);

            if (p_Relay->phase == coop::RelayState::Phase::Ready) {
                if (m_AutoCopyCode && m_CopiedCode != p_Relay->code) {
                    m_CopiedCode = p_Relay->code;
                    ImGui::SetClipboardText(p_Relay->code.c_str());
                    m_CodeCopied = true;
                }

                const std::string s_Code = m_Streamer ? "------" : p_Relay->code;
                ImFont* s_Font = Kit::Font(Kit::Weight::Black);
                const float s_Size = Kit::FontPixels() * 2.6f;
                const ImVec2 s_At = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddText(s_Font, s_Size, s_At, Kit::Col(Kit::c_Gold), s_Code.c_str());
                ImGui::Dummy(ImVec2(s_Font->CalcTextSizeA(s_Size, FLT_MAX, 0.f, s_Code.c_str()).x, s_Size));
                Kit::SameLineIfFits(Kit::ButtonWidth(ICON_MD_CONTENT_COPY " Copy code"), Kit::S(24.f));

                if (Kit::Button(ICON_MD_CONTENT_COPY " Copy code", Kit::Style::Secondary, 0.f, s_Size * 0.9f))
                    ImGui::SetClipboardText(p_Relay->code.c_str());

                Kit::SameLineIfFits(Kit::ButtonWidth(ICON_MD_SHARE " Copy as message"));

                if (Kit::Button(ICON_MD_SHARE " Copy as message", Kit::Style::Ghost, 0.f, s_Size * 0.9f)) {
                    const std::string s_Invite = "Join me in HM Co-op " + std::string(c_ModVersion) + ": press F2 in HITMAN and type the code " + p_Relay->code + ".";
                    ImGui::SetClipboardText(s_Invite.c_str());
                }
            }
            else if (p_Relay->phase == coop::RelayState::Phase::Connecting)
                Kit::Caption("Getting a join code from the co-op server...");
            else
                Kit::StatusText(s_Palette.bad, "Co-op server: %s", p_Relay->error.c_str());
        }

        Kit::EndCard();
        Kit::Heading("Invite a Steam friend");
        DrawSteamFriends(true);
        Kit::Gap(10.f);

        if (Kit::Button(ICON_MD_CLOSE " Stop hosting", Kit::Style::Secondary))
            PushCommand({ Command::Kind::Leave });

        return;
    }

    if (p_Status.state == coop::SessionState::Connecting) {
        Kit::BeginCard("##HitmanCoopConnecting", Kit::c_Gold);
        Kit::PushFont(Kit::Weight::Bold, 1.25f);
        ImGui::TextUnformatted("Connecting");
        Kit::PopFont();
        uint64_t s_Friend = 0;

        if (m_LastJoin && SteamLink::ParseAddress(m_LastJoin->address, s_Friend))
            Kit::Caption("To %s, through Steam.", SteamLink::NameOf(s_Friend).c_str());
        else
            Kit::Caption("To %s.", m_Streamer ? "your partner" : (m_LastJoin ? m_LastJoin->address.c_str() : "your partner"));

        Kit::EndCard();
        Kit::Gap(10.f);

        if (Kit::Button(ICON_MD_CLOSE " Cancel", Kit::Style::Secondary))
            PushCommand({ Command::Kind::Leave });

        return;
    }

    // Together.
    if (p_Status.state == coop::SessionState::Connected) {
        const std::string& s_Address = p_Status.peerAddress;
        const char* s_Via = s_Address.rfind("steam:", 0) == 0 ? "Steam" : s_Address.rfind("relay", 0) == 0 ? "the co-op server" : "a direct connection";
        double s_Together;
        {
            std::lock_guard s_Lock(m_StatusMutex);
            s_Together = m_OverlayTogether;
        }

        Kit::BeginCard("##HitmanCoopPartner", p_Status.synced ? s_Palette.good : Kit::c_Gold);
        Kit::PushFont(Kit::Weight::Bold, 1.25f);
        ImGui::PushTextWrapPos();

        if (p_Status.synced)
            ImGui::TextUnformatted("You are in the mission together");
        else
            ImGui::Text("%s is connected, but not in the same mission yet", p_Status.peerName.c_str());

        ImGui::PopTextWrapPos();
        Kit::PopFont();
        const ImVec4 s_PingCol = p_Status.stats.pingMs < 90.f ? s_Palette.good : p_Status.stats.pingMs < 180.f ? Kit::c_Gold : s_Palette.bad;
        ImGui::TextColored(s_PingCol, ICON_MD_SIGNAL_CELLULAR_ALT " %.0f ms", p_Status.stats.pingMs);
        std::string s_Facts = std::string("over ") + s_Via;

        if (s_Together >= 0.0)
            s_Facts += ", together for " + Clock(s_Together);

        Kit::SameLineIfFits(ImGui::CalcTextSize(s_Facts.c_str()).x);
        Kit::Caption("%s", s_Facts.c_str());

        if (p_Status.role == coop::SessionRole::Client && !p_Status.hostScene.Empty() && !p_Status.synced)
            Kit::Body("%s is in %s. %s", p_Status.peerName.c_str(), coop::LocationDisplayName(p_Status.hostScene.Location()).c_str(),
                m_FollowHost ? "Start any mission there and you are taken into theirs." : "Start the same mission to join them.");

        if (p_Status.role == coop::SessionRole::Host && !p_Status.peerScene.Empty() && !p_Status.synced)
            Kit::Body("%s is in %s. Play a location you both own.", p_Status.peerName.c_str(), coop::LocationDisplayName(p_Status.peerScene.Location()).c_str());

        // How in step the two games are, from the last check (every 10 s, see Session::FinishNpcCheck).
        if (p_Status.synced && p_Status.npcCheck.at > 0.0 && p_Status.npcCheck.compared > 0) {
            const auto& c = p_Status.npcCheck;
            const float s_Share = static_cast<float>(c.same + c.fewMetres) / static_cast<float>(c.compared);
            const ImVec4 s_Colour = c.outOfPlace == 0 ? s_Palette.good : s_Share > 0.9f ? Kit::c_Gold : s_Palette.bad;
            Kit::StatusText(s_Colour, ICON_MD_SYNC " NPCs the same in both games: %.0f%% (%zu of %zu)", s_Share * 100.f, c.same + c.fewMetres, c.compared);

            if (ImGui::IsItemHovered() && !c.worst.empty())
                ImGui::SetTooltip("Furthest apart: %s", c.worst.c_str());
        }

        Kit::EndCard();

        bool s_Waiting;
        int s_Ready;
        {
            std::lock_guard s_Lock(m_StatusMutex);
            s_Waiting = m_OverlayWaiting;
            s_Ready = m_OverlayReady;
        }

        if (s_Waiting) {
            Kit::Gap(6.f);

            if (Kit::Button(ICON_MD_PLAY_ARROW " Start without them", Kit::Style::Primary))
                m_SkipWait = true;
        }

        // What you can do together, each with its key.
        const auto Key = KeyLabel;
        const bool s_Synced = p_Status.synced;
        const float s_CellWidth = Kit::ButtonWidth(ICON_MD_MY_LOCATION " Where are you?") + ImGui::GetStyle().ItemSpacing.x;
        const float s_Row = ImGui::GetContentRegionAvail().x + ImGui::GetStyle().ItemSpacing.x;
        const int s_Columns = std::clamp(static_cast<int>(s_Row / s_CellWidth), 1, 3);
        const float s_Width = std::floor(s_Row / static_cast<float>(s_Columns)) - ImGui::GetStyle().ItemSpacing.x;
        int s_Cell = 0;
        const auto Cell = [&](const char* p_Icon, const std::string& p_Label, const std::string& p_Key, bool p_Enabled, const char* p_Tip, Command p_Command) {
            if (s_Cell++ % s_Columns != 0)
                ImGui::SameLine();

            const std::string s_Label = std::string(p_Icon) + "  " + p_Label + "##" + p_Label;

            if (Kit::Button(s_Label.c_str(), Kit::Style::Secondary, s_Width, 0.f, p_Enabled, p_Key.c_str()))
                PushCommand(p_Command);

            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s%s", p_Tip, p_Key.empty() ? "" : ("\nKey: " + p_Key).c_str());
        };

        Kit::Heading("Find each other");
        Cell(ICON_MD_NEAR_ME, "Regroup", Key(Hotkeys::Action::Regroup), s_Synced, "Puts your 47 right behind your partner's (every 10 s at most).",
            { Command::Kind::Regroup });
        Cell(ICON_MD_MY_LOCATION, "Where are you?", Key(Hotkeys::Action::WhereAreYou), s_Synced, "Both name tags pulse for a few seconds.",
            { Command::Kind::Ping });
        Cell(ICON_MD_CALL_RECEIVED, "Come to me", Key(Hotkeys::Action::ComeHere), s_Synced, "Asks your partner to come to you.", { Command::Kind::ComeHere });

        Kit::Heading("Act at the same moment");
        s_Cell = 0;
        Cell(ICON_MD_HOW_TO_REG, s_Ready == 2 ? "I'm ready!" : "Ready check", Key(Hotkeys::Action::ReadyCheck), true,
            "Asks your partner if they're ready; or, when they asked, answers yes.", { Command::Kind::ReadyCheck });
        Cell(ICON_MD_TIMER, "Countdown 3-2-1", Key(Hotkeys::Action::Countdown), true,
            "A countdown on both screens that reaches GO at the same moment: for a double hit.", { Command::Kind::Countdown });

        Kit::Heading("Signals over your head");
        s_Cell = 0;

        for (int i = 0; i < Signal_Count; ++i) {
            Command s_Signal { Command::Kind::Signal };
            s_Signal.value = i;
            Cell(c_SignalIcons[i], c_SignalWords[i], Key(static_cast<Hotkeys::Action>(static_cast<int>(Hotkeys::Action::SignalOk) + i)), s_Synced,
                "Shows over your head on your partner's screen.", s_Signal);
        }

        Kit::Gap(4.f);

        if (ImGui::CollapsingHeader("Connection details")) {
            Kit::Body("%s has HM Co-op %s, game %s. Loss %.1f%%, jitter %.0f ms", p_Status.peerName.c_str(),
                p_Status.peerModVersion.empty() ? "?" : p_Status.peerModVersion.c_str(), p_Status.peerGameVersion.empty() ? "?" : p_Status.peerGameVersion.c_str(),
                p_Status.stats.lossPercent, p_Status.stats.jitterMs);
            Kit::Body("Partner address: %s", Hide(p_Status.peerAddress).c_str());
            Kit::Body("Scene epoch %u, NPCs tracked %zu, puppets %zu, run by the client %zu", p_Status.epoch, p_Status.npcsTracked,
                p_Status.npcsPuppeted, p_Status.npcsOwnedByClient);
            Kit::Body("Sent %llu packets (%.1f KB), received %llu (%.1f KB), resends %llu", p_Status.stats.packetsSent,
                p_Status.stats.bytesSent / 1024.0, p_Status.stats.packetsReceived, p_Status.stats.bytesReceived / 1024.0, p_Status.stats.resends);
            Kit::Body("Sending %.0f kbit/s, playback delay %.0f ms, mod cost %.2f ms a frame%s", p_Status.sendKbps, p_Status.playbackDelayMs,
                static_cast<double>(m_ModCostMs.load()), m_SlowMode ? " (slow frames: less NPC work)" : "");

            if (!m_PingHistory.empty()) {
                std::vector<float> s_Values(m_PingHistory.begin(), m_PingHistory.end());
                ImGui::PlotLines("##HitmanCoopPing", s_Values.data(), static_cast<int>(s_Values.size()), 0, "ping, last minute", 0.f,
                    std::max(100.f, *std::max_element(s_Values.begin(), s_Values.end()) * 1.2f), ImVec2(-FLT_MIN, Kit::S(60.f)));
            }
        }
    }

    Kit::Gap(10.f);

    if (p_Status.role == coop::SessionRole::Host && p_Status.state == coop::SessionState::Connected) {
        if (Kit::Button(ICON_MD_PERSON_REMOVE " Remove partner", Kit::Style::Secondary))
            ImGui::OpenPopup("##HitmanCoopKick");

        if (ImGui::BeginPopup("##HitmanCoopKick")) {
            ImGui::Text("Send %s out of your session?", p_Status.peerName.c_str());

            if (Kit::Button("Yes, remove them", Kit::Style::Danger)) {
                PushCommand({ Command::Kind::Kick });
                ImGui::CloseCurrentPopup();
            }

            ImGui::SameLine();

            if (Kit::Button("Cancel", Kit::Style::Secondary))
                ImGui::CloseCurrentPopup();

            ImGui::EndPopup();
        }

        Kit::SameLineIfFits(Kit::ButtonWidth(ICON_MD_LOGOUT " Leave session"));
    }

    if (Kit::Button(ICON_MD_LOGOUT " Leave session", Kit::Style::Danger))
        PushCommand({ Command::Kind::Leave });
}

void HitmanCoop::DrawChatTab(const coop::SessionStatus& p_Status) {
    const auto s_Lines = m_World.CopyChat();
    m_ChatSeen = m_World.PartnerChatCount(); // read now
    const double s_Now = Now();
    const float s_InputHeight = ImGui::GetFrameHeightWithSpacing() * 4.2f;
    const bool s_Connected = p_Status.state == coop::SessionState::Connected;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Kit::c_Slate);

    if (ImGui::BeginChild("##HitmanCoopChatLog", ImVec2(0.f, Kit::LogHeight(s_InputHeight)), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (s_Lines.empty())
            Kit::Caption("Say hello. Your partner sees your messages on their screen, and quick messages work with keys too (Controls).");

        for (const auto& s_Line : s_Lines) {
            Kit::PushFont(Kit::Weight::Regular, 0.78f);
            ImGui::TextDisabled("%s", Clock(s_Now - s_Line.time).c_str());
            Kit::PopFont();
            ImGui::SameLine();
            ImGui::PushTextWrapPos();
            Kit::PushFont(Kit::Weight::Bold, 0.9f);
            ImGui::TextColored(s_Line.ours ? Kit::c_You : Kit::c_Partner, "%s", s_Line.ours ? "You" : p_Status.peerName.c_str());
            Kit::PopFont();
            Kit::SameLineIfFits(Kit::S(100.f));

            Kit::StatusText(s_Line.quick ? Kit::c_Gold : Kit::c_Paper, "%s", s_Line.text.c_str());
            ImGui::PopTextWrapPos();
        }

        // A new line (by when it was written: the log keeps its last lines only, so its length
        // stops changing once full and new messages didn't scroll into view).
        const double s_Last = s_Lines.empty() ? 0.0 : s_Lines.back().time;

        if (s_Last != m_ChatLastShown)
            ImGui::SetScrollHereY(1.f);

        m_ChatLastShown = s_Last;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    Kit::Gap(4.f);

    ImGui::BeginDisabled(!s_Connected);
    const float s_SendWidth = std::max(Kit::S(96.f), Kit::ButtonWidth(ICON_MD_SEND " Send"));
    const float s_ClearWidth = Kit::S(40.f);
    const float s_Actions = s_SendWidth + s_ClearWidth + 2.f * ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(std::max(1.f, ImGui::GetContentRegionAvail().x - s_Actions));

    if (ImGui::InputTextWithHint("##HitmanCoopChat", s_Connected ? "Type a message, Enter to send" : "Chat opens when your partner is connected", m_ChatBuffer,
            sizeof(m_ChatBuffer), ImGuiInputTextFlags_EnterReturnsTrue) && m_ChatBuffer[0]) {
        PushCommand({ Command::Kind::Chat, m_ChatBuffer });
        m_ChatBuffer[0] = '\0';
        ImGui::SetKeyboardFocusHere(-1);
    }

    ImGui::SameLine();

    if (Kit::Button(ICON_MD_SEND " Send", Kit::Style::Primary, s_SendWidth, ImGui::GetFrameHeight(), s_Connected && m_ChatBuffer[0]) && m_ChatBuffer[0]) {
        PushCommand({ Command::Kind::Chat, m_ChatBuffer });
        m_ChatBuffer[0] = '\0';
    }

    ImGui::EndDisabled();
    ImGui::SameLine();

    if (Kit::Button(ICON_MD_DELETE_SWEEP "##clearchat", Kit::Style::Ghost, s_ClearWidth, ImGui::GetFrameHeight()))
        m_World.ClearChat();

    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Clear the chat log");

    // Quick messages, as chips wrapped to the page (yours, as written under Settings).
    Kit::Gap(2.f);
    ImGui::BeginDisabled(!s_Connected);

    for (int i = 0; i < 8; ++i) {
        const std::string s_Text = m_QuickBuffers[i][0] ? m_QuickBuffers[i] : c_DefaultQuickMessages[i];
        ImGui::PushID(i);

        if (i > 0)
            Kit::SameLineIfFits(Kit::StandardButtonWidth(s_Text.c_str()));

        if (Kit::WrappedSmallButton(s_Text.c_str()))
            PushCommand({ Command::Kind::QuickChat, s_Text });

        ImGui::PopID();
    }

    ImGui::EndDisabled();
}

void HitmanCoop::DrawMissionTab(const coop::SessionStatus& p_Status) {
    coop::MsgPlayerState s_Ours;
    Record s_Record;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Ours = m_OverlayOurs;
        s_Record = m_Record;
    }

    const bool s_Theirs = p_Status.peerStateKnown;
    const Palette s_Palette = Colours(m_ColourBlind);
    Kit::Heading("This mission");

    if (ImGui::BeginTable("##HitmanCoopStats", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("");
        ImGui::TableSetupColumn("You");
        ImGui::TableSetupColumn(s_Theirs ? p_Status.peerName.c_str() : "Partner");
        ImGui::TableHeadersRow();

        const auto Row = [&](const char* p_Name, uint16_t coop::PlayerStats::*p_Field) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            Kit::Body("%s", p_Name);
            ImGui::TableNextColumn();
            ImGui::Text("%u", s_Ours.stats.*p_Field);
            ImGui::TableNextColumn();

            if (s_Theirs)
                ImGui::Text("%u", p_Status.peerState.stats.*p_Field);
            else
                ImGui::TextDisabled("-");
        };

        Row("Targets", &coop::PlayerStats::targets);
        Row("Other kills", &coop::PlayerStats::nonTargetKills);
        Row("Knocked out", &coop::PlayerStats::knockouts);
        Row("Spotted", &coop::PlayerStats::spotted);
        Row("Bodies found", &coop::PlayerStats::bodiesFound);
        Row("Caught on camera", &coop::PlayerStats::recorded);
        Row("Challenges", &coop::PlayerStats::challenges);
        ImGui::EndTable();
    }

    const std::string s_Broken = coop::GameEvents::SilentAssassinBroken(s_Ours, s_Theirs ? p_Status.peerState : coop::MsgPlayerState {});

    if (s_Broken.empty())
        Kit::StatusText(s_Palette.good, ICON_MD_STAR " Team Silent Assassin: on track");
    else
        Kit::StatusText(c_Gold, ICON_MD_STAR_BORDER " Team Silent Assassin lost: %s", s_Broken.c_str());

    Kit::Caption("Worked out from both games' events the way the game scores it; the game's own score is final.");

    Kit::Heading("Your co-op record");
    Kit::Body("%d missions together (%d as a Silent Assassin team), %s played together", s_Record.missions, s_Record.silentAssassins,
        Clock(s_Record.seconds).c_str());
    Kit::Body("Your part: %d kills (%d targets), %d knock-outs", s_Record.kills, s_Record.targets, s_Record.knockouts);

    Kit::Heading("What happened");
    DrawHistory();
}

void HitmanCoop::DrawHistory() {
    const auto s_History = m_World.CopyHistory();
    const double s_Now = Now();
    const Palette s_Palette = Colours(m_ColourBlind);

    if (ImGui::BeginChild("##HitmanCoopHistory", ImVec2(0.f, Kit::LogHeight()), ImGuiChildFlags_Borders)) {
        if (s_History.empty())
            ImGui::TextDisabled("Nothing yet.");

        for (auto s_It = s_History.rbegin(); s_It != s_History.rend(); ++s_It) {
            ImGui::TextDisabled("%s ago", Clock(s_Now - s_It->time).c_str());
            ImGui::SameLine();
            const ImVec4 s_Colour = s_It->kind == SdkWorld::ToastKind::Warning ? s_Palette.bad : s_It->kind == SdkWorld::ToastKind::Partner ||
                s_It->kind == SdkWorld::ToastKind::Chat ? Kit::c_Partner : Kit::c_Paper;
            ImGui::PushStyleColor(ImGuiCol_Text, s_Colour);
            Kit::Body(s_It->count > 1 ? "%s  x%d" : "%s", s_It->text.c_str(), s_It->count);
            ImGui::PopStyleColor();
        }
    }

    ImGui::EndChild();
}

bool HitmanCoop::DrawMenuAppearance() {
    const auto& s_Zoom = Kit::MenuScalePolicy::c_Menu;
    const auto& s_Text = Kit::MenuScalePolicy::c_Text;
    const auto* s_View = ImGui::GetMainViewport();
    bool s_Changed = false;
    bool s_First = true;
    for (const auto& s_Preset : Kit::MenuScalePolicy::c_Presets) {
        if (s_Preset.percent < s_Zoom.minPercent || s_Preset.percent > s_Zoom.maxPercent)
            continue;
        if (!s_First)
            Kit::SameLineIfFits(Kit::StandardButtonWidth(s_Preset.label));
        s_First = false;
        const bool s_Selected = m_WindowScale == s_Zoom.Value(s_Preset.percent);
        if (s_Selected)
            ImGui::PushStyleColor(ImGuiCol_Text, Kit::c_You);
        if (ImGui::Button(s_Preset.label))
            s_Changed |= s_Zoom.Select(s_Preset.percent, m_WindowScale);
        if (s_Selected)
            ImGui::PopStyleColor();
    }

    s_Changed |= Kit::ScaleSlider("Menu scale", s_Zoom, m_MenuZoomEdit, m_WindowScale);
    s_Changed |= Kit::ScaleSlider("Text size", s_Text, m_MenuTextEdit, m_MenuTextScale);

    const Kit::MenuLayout s_Preview(s_View->Size.x, s_View->Size.y, m_MenuZoomEdit.Value(s_Zoom, m_WindowScale),
        m_MenuTextEdit.Value(s_Text, m_MenuTextScale));
    Kit::Caption("Text %.0f px, window %.0f x %.0f", s_Preview.fontPixels, s_Preview.initialWidth, s_Preview.initialHeight);
    if (s_Preview.fontPixels < Kit::MenuScalePolicy::c_ReadablePixels)
        Kit::StatusText(Kit::c_Gold, "Text may be hard to read at this size.");

    if (ImGui::Button("Reset scales")) {
        s_Changed |= s_Zoom.Select(100, m_WindowScale);
        s_Changed |= s_Text.Select(100, m_MenuTextScale);
    }
    Kit::SameLineIfFits(Kit::StandardButtonWidth("Reset window size"));
    if (ImGui::Button("Reset window size"))
        m_MenuWindow.ResetSize();
    return s_Changed;
}

void HitmanCoop::DrawSettingsTab() {
    bool s_Changed = false;
    const float s_Field = Kit::S(200.f);
    // The sections at the left, the one picked at the right.
    static constexpr const char* c_Sections[] = { "Playing together", "Overlay", "Marks", "Notifications", "Quick messages", "Connection", "This window",
        "Log" };
    static int s_Section = 0;
    float s_ListWidth = 0.f;

    for (const char* s_Name : c_Sections)
        s_ListWidth = std::max(s_ListWidth, Kit::SideItemWidth(s_Name));

    ImGui::BeginChild("##HitmanCoopSections", ImVec2(s_ListWidth, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, Kit::S(2.f)));

    for (int i = 0; i < static_cast<int>(std::size(c_Sections)); ++i)
        if (Kit::SideItem(c_Sections[i], s_Section == i))
            s_Section = i;

    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::SameLine(0.f, Kit::S(24.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::BeginChild("##HitmanCoopSection", ImVec2(0.f, 0.f));
    ImGui::PopStyleVar();

    if (s_Section == 0) {
        s_Changed |= Kit::WrappedCheckbox("Follow the host's mission when I start one at the same location", &m_FollowHost);
        s_Changed |= Kit::WrappedCheckbox("Pause my game too while my partner is in a menu", &m_PauseTogether);
        ImGui::BeginDisabled(!m_PauseTogether);
        s_Changed |= Kit::WrappedCheckbox("But not when they only look at their map, notebook or phone", &m_MapNoPause);
        Kit::SameLineIfFits(Kit::StandardButtonWidth(ICON_MD_VISIBILITY " Preview the pause screen"));

        if (ImGui::SmallButton(ICON_MD_VISIBILITY " Preview the pause screen"))
            m_PausePreviewUntil = Now() + 6.0;
        ImGui::EndDisabled();
        s_Changed |= Kit::WrappedCheckbox("Start together (hold my mission until my partner has loaded in, up to 90 s)", &m_WaitForPartner);
        s_Changed |= Kit::WrappedCheckbox("Reconnect by myself when the connection drops", &m_AutoReconnect);
        s_Changed |= Kit::WrappedCheckbox("Sounds for my partner's messages, marks and warnings", &m_Sounds);
        DrawShareSettings();
    }

    if (s_Section == 1) {
        s_Changed |= Kit::WrappedCheckbox("Show the line about my partner (name, distance, ping)", &m_ShowHud);
        static constexpr const char* c_Corners[] = { "Top right", "Top left", "Bottom right", "Bottom left" };
        s_Changed |= ImGui::Combo(Kit::FieldLabel("Where on the screen", s_Field).c_str(), &m_HudCorner, c_Corners, 4);
        s_Changed |= ImGui::SliderFloat(Kit::FieldLabel("Size", s_Field).c_str(), &m_HudScale, 0.75f, 1.75f, "%.2fx");
        s_Changed |= ImGui::SliderFloat(Kit::FieldLabel("Background", s_Field).c_str(), &m_HudOpacity, 0.f, 1.f, "%.2f");
        s_Changed |= Kit::WrappedCheckbox("Show my partner's name over their head", &m_ShowNameTag);
        s_Changed |= Kit::WrappedCheckbox("Show my partner in Instinct (purple, like the game shows its targets)", &m_ShowSilhouette);
        s_Changed |= Kit::WrappedCheckbox("Instinct is set to toggle in my game options (not hold)", &m_World.m_InstinctToggle);
        s_Changed |= Kit::WrappedCheckbox("Show our marks", &m_ShowMarks);
        s_Changed |= ImGui::SliderFloat(Kit::FieldLabel("Name tag and mark size", s_Field).c_str(), &m_OverlayScale, 0.75f, 2.f, "%.2fx");
        s_Changed |= Kit::WrappedCheckbox("Show the radar", &m_ShowRadar);
        Kit::SameLineIfFits(Kit::S(120.f));
        ImGui::SetNextItemWidth(Kit::S(120.f));
        static constexpr const char* c_Ranges[] = { "25 m", "50 m", "100 m" };
        s_Changed |= ImGui::Combo("##HitmanCoopRadarRange", &m_RadarRange, c_Ranges, 3);
        Kit::SameLineIfFits(Kit::S(120.f));
        ImGui::SetNextItemWidth(Kit::S(120.f));
        s_Changed |= ImGui::SliderFloat("##HitmanCoopRadarSize", &m_RadarSize, 0.6f, 2.f, "size %.1fx");
        s_Changed |= Kit::WrappedCheckbox("Show the compass strip (top of the screen)", &m_ShowCompass);
        s_Changed |= Kit::WrappedCheckbox("Target assist: show the mission's targets on the radar", &m_TargetAssist);
        HelpMarker("An easier game: red rings on the radar where the targets are. Off by default.");
        ImGui::SetNextItemWidth(s_Field);
        s_Changed |= ImGui::ColorEdit3("My colour", m_Colour, ImGuiColorEditFlags_NoInputs);
        HelpMarker("Your partner sees your name tag, marks and radar dot in this colour.");
        s_Changed |= Kit::WrappedCheckbox("Colour-blind friendly colours (blue and orange)", &m_ColourBlind);
        s_Changed |= Kit::WrappedCheckbox("Distances in feet", &m_Feet);
    }

    if (s_Section == 2) {
        s_Changed |= ImGui::SliderInt(Kit::FieldLabel("Marks I can have at once", s_Field).c_str(), &m_MaxMarks, 1, 3);
        s_Changed |= ImGui::SliderInt(Kit::FieldLabel("Marks last (seconds)", s_Field).c_str(), &m_MarkSeconds, 10, 120);
        Kit::Caption("Mark with the mark key (see Controls). Twice quickly: danger. Again later: take it back.");
    }

    if (s_Section == 3) {
        s_Changed |= Kit::WrappedCheckbox("Show notifications", &m_ShowToasts);
        s_Changed |= ImGui::SliderFloat(Kit::FieldLabel("On screen for (seconds)", s_Field).c_str(), &m_ToastSeconds, 3.f, 20.f, "%.0f");
        s_Changed |= Kit::WrappedCheckbox("My partner's kills and knock-outs", &m_ToastKillFeed);
        s_Changed |= Kit::WrappedCheckbox("My partner's challenges", &m_ToastChallenges);
        s_Changed |= Kit::WrappedCheckbox("My partner's alerts (spotted, hunted, ...)", &m_ToastAlerts);
        s_Changed |= Kit::WrappedCheckbox("Chat messages", &m_ToastChat);
    }

    if (s_Section == 4) {
        for (int i = 0; i < 8; ++i) {
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(-FLT_MIN);
            s_Changed |= ImGui::InputTextWithHint("##HitmanCoopQuick", c_DefaultQuickMessages[i], m_QuickBuffers[i], sizeof(m_QuickBuffers[i]));
            ImGui::PopID();
        }

        if (ImGui::Button("Back to the standard messages")) {
            for (int i = 0; i < 8; ++i)
                strncpy_s(m_QuickBuffers[i], c_DefaultQuickMessages[i], _TRUNCATE);

            s_Changed = true;
        }
    }

    if (s_Section == 5) {
        s_Changed |= ImGui::InputText(Kit::FieldLabel("Co-op server", s_Field * 1.5f).c_str(), m_RelayBuffer, sizeof(m_RelayBuffer), m_Streamer ? ImGuiInputTextFlags_Password : 0);
        HelpMarker("The relay server that hands out join codes (host[:port]). Empty: direct IP connections only.");
        s_Changed |= ImGui::InputInt(Kit::FieldLabel("Direct UDP port", s_Field).c_str(), &m_Port);
        m_Port = std::clamp(m_Port, 1024, 65535);
        static constexpr const char* c_Quality[] = { "Low (slow connections)", "Normal", "High (fast connections, LAN)" };
        s_Changed |= ImGui::Combo(Kit::FieldLabel("NPC sync detail", s_Field * 1.5f).c_str(), &m_SyncQuality, c_Quality, 3);
        HelpMarker("How often NPCs, and how many NPCs' animations, go to your partner.");
        s_Changed |= Kit::WrappedCheckbox("Streamer mode (hide join codes and IP addresses)", &m_Streamer);
        s_Changed |= Kit::WrappedCheckbox("Copy my join code to the clipboard when it arrives", &m_AutoCopyCode);
    }

    if (s_Section == 6)
        s_Changed |= DrawMenuAppearance();
    else {
        m_MenuZoomEdit.Cancel();
        m_MenuTextEdit.Cancel();
    }

    if (s_Section == 7) {
        static constexpr const char* c_Levels[] = { "Errors only", "Warnings", "Normal", "Verbose (for bug hunting)", "Everything (very large)" };
        if (ImGui::Combo(Kit::FieldLabel("Log detail", s_Field * 1.5f).c_str(), &m_LogLevel, c_Levels, 5)) {
            CoopLog::SetLevel(static_cast<coop::LogLevel>(m_LogLevel));
            CoopLog::Fmt(coop::LogLevel::Info, "log", "log level now %s", coop::LogLevelName(static_cast<coop::LogLevel>(m_LogLevel)));
            s_Changed = true;
        }

        HelpMarker("Normal: what happened, plus a health line every 10 s while you play together. Verbose adds why (who runs which "
            "NPC, every NPC handed over). Everything adds each NPC on its own: only for chasing one bug.");

        if (Kit::WrappedCheckbox("Show IP addresses in the log", &m_LogAddresses)) {
            CoopLog::SetShowAddresses(m_LogAddresses);
            s_Changed = true;
        }

        HelpMarker("Off: addresses are written as 203.0.x.x, so the log is safe to post publicly.");
        Kit::Caption("mods\\HitmanCoop.log (the previous session's: HitmanCoop-previous.log)");
    }

    ImGui::EndChild();

    if (s_Changed) {
        ApplySettings();
        SaveSettings();
    }
}

void HitmanCoop::DrawHotkeysTab() {
    bool s_Changed = ImGui::Checkbox("Hotkeys on", &m_Hotkeys);
    Kit::SameLineIfFits(ImGui::CalcTextSize("(number pad keys need Num Lock on)").x);
    ImGui::TextDisabled("(number pad keys need Num Lock on)");

    // Waiting for a key for one of them.
    if (m_Capturing >= 0) {
        Hotkeys::Bind s_Bind;
        bool s_Cancelled = false;

        if (Hotkeys::Capture(s_Bind, s_Cancelled)) {
            if (!s_Cancelled)
                Hotkeys::Set(static_cast<Hotkeys::Action>(m_Capturing), s_Bind);

            m_Capturing = -1;
            s_Changed = true;
        }
    }

    // The same key for two actions: both are shown in red.
    std::array<bool, Hotkeys::c_Count> s_Clash {};

    for (int i = 0; i < Hotkeys::c_Count; ++i)
        for (int j = i + 1; j < Hotkeys::c_Count; ++j)
            if (const auto s_A = Hotkeys::Get(static_cast<Hotkeys::Action>(i)); s_A.vk != 0 && s_A == Hotkeys::Get(static_cast<Hotkeys::Action>(j)))
                s_Clash[i] = s_Clash[j] = true;

    if (ImGui::BeginTable("##HitmanCoopKeys", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
            ImVec2(0.f, Kit::ControlsTableHeight()))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        // Stack the buttons and share the remaining width when the labels need to wrap.
        const ImGuiStyle& s_Style = ImGui::GetStyle();
        const float s_KeyWidth = ImGui::CalcTextSize("Press a key... (Esc: cancel)").x + s_Style.CellPadding.x * 2.f;
        const float s_ChangeWidth = std::max(Kit::StandardButtonWidth("Waiting"), Kit::StandardButtonWidth("Change"));
        const float s_DefaultWidth = Kit::StandardButtonWidth("Default");
        const float s_ButtonsWidth = s_ChangeWidth + Kit::StandardButtonWidth("Clear") + s_DefaultWidth + s_Style.ItemSpacing.x * 2.f + s_Style.CellPadding.x * 2.f;
        const bool s_Compact = ImGui::GetContentRegionAvail().x < s_KeyWidth + s_ButtonsWidth + Kit::S(150.f);
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Key", s_Compact ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed, s_Compact ? 1.f : s_KeyWidth);
        const float s_CompactWidth = std::max(s_ChangeWidth, s_DefaultWidth) + s_Style.CellPadding.x * 2.f;
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, s_Compact ? s_CompactWidth : s_ButtonsWidth);
        ImGui::TableHeadersRow();
        ImGui::PushTextWrapPos();
        const char* s_Group = "";

        for (int i = 0; i < Hotkeys::c_Count; ++i) {
            const auto s_Action = static_cast<Hotkeys::Action>(i);
            const auto& s_Info = Hotkeys::Describe(s_Action);

            if (std::strcmp(s_Group, s_Info.group) != 0) {
                s_Group = s_Info.group;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextColored(c_Gold, "%s", s_Group);
            }

            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();

            // A quick message's row shows its words.
            if (s_Action >= Hotkeys::Action::Quick1 && s_Action <= Hotkeys::Action::Quick8) {
                const int s_Index = i - static_cast<int>(Hotkeys::Action::Quick1);
                ImGui::Text("\"%s\"", m_QuickBuffers[s_Index][0] ? m_QuickBuffers[s_Index] : c_DefaultQuickMessages[s_Index]);
            }
            else
                ImGui::TextUnformatted(s_Info.name);

            ImGui::TableNextColumn();
            const std::string s_Name = KeyLabel(s_Action);

            if (m_Capturing == i)
                ImGui::TextColored(c_Gold, "Press a key... (Esc: cancel)");
            else if (s_Name.empty())
                ImGui::TextDisabled("none");
            else if (s_Clash[i])
                ImGui::TextColored(c_Red, "%s (used twice)", s_Name.c_str());
            else
                ImGui::TextUnformatted(s_Name.c_str());

            ImGui::TableNextColumn();
            ImGui::PushID(i);

            if (ImGui::SmallButton(m_Capturing == i ? "Waiting" : "Change")) {
                m_Capturing = i;
                Hotkeys::BeginCapture();
            }

            Kit::SameLineIfFits(Kit::StandardButtonWidth("Clear"));

            if (ImGui::SmallButton("Clear")) {
                Hotkeys::Set(s_Action, {});
                s_Changed = true;
            }

            Kit::SameLineIfFits(Kit::StandardButtonWidth("Default"));

            if (ImGui::SmallButton("Default")) {
                Hotkeys::Bind s_Bind;
                Hotkeys::Parse(s_Info.fallback, s_Bind);
                Hotkeys::Set(s_Action, s_Bind);
                s_Changed = true;
            }

            ImGui::PopID();
        }

        ImGui::PopTextWrapPos();
        ImGui::EndTable();
    }

    if (ImGui::Button(ICON_MD_RESTART_ALT " Reset all to defaults")) {
        Hotkeys::ResetAll();
        m_Capturing = -1;
        s_Changed = true;
    }

    const char* s_Hint = "Hold Ctrl, Shift or Alt while pressing to bind a combination.";
    Kit::SameLineIfFits(ImGui::CalcTextSize(s_Hint).x);
    Kit::Caption("%s", s_Hint);

    if (s_Changed) {
        ApplySettings();
        SaveSettings();
    }
}

void HitmanCoop::DrawAboutTab(const coop::SessionStatus& p_Status) {
    Kit::PushFont(Kit::Weight::Black, 1.6f);
    ImGui::TextUnformatted("HM Co-op");
    Kit::PopFont();
    ImGui::Text("Version %s, based on HITMAN Co-op by %s", c_ModVersion, c_Author);
    Kit::StatusText(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "Protocol %u, game %s, build for game %s.x",
        coop::kProtocolVersion, m_GameVersion.c_str(), c_GameTarget);
    ImGui::Spacing();
    Kit::Body("A fan-made mod for playing HITMAN World of Assassination with two players. IO Interactive hasn't made, endorsed or "
                       "supported it. Use it at your own risk.");
    Kit::Body("This is a changed version, not the official HITMAN Co-op, and it isn't made, supported or endorsed by %s. "
                       "The original: https://github.com/JordanRodrigues021/hitman-coop", c_Author);

    Kit::Heading("How to play");
    Kit::Body("1. Both players start a mission at the same location (one you both own).");
    Kit::Body("2. One of you opens this window (F2) and clicks Host. They get a code.");
    Kit::Body("3. The other enters the code under \"Join a game\" and clicks Join. They are taken into the host's mission.");
    Kit::Body("4. Mark with the middle mouse button, chat on the Chat page, use the number pad for quick messages. All keys are under Controls.");

    Kit::Heading("Updates");

    if (ImGui::Checkbox("Switch back to the original mod's releases", &m_AutoUpdate))
        SaveSettings();

    HelpMarker("This is a changed build, not the official HITMAN Co-op. Ticked, the next newer official release replaces it. "
        "It starts the next time you start the game. Nothing else is sent anywhere.");
    {
        const Updater::Status s_Update = m_Updater.Get();
        const char* s_Text = s_Update.state == Updater::State::Checking ? "Checking for a new version..." :
            s_Update.state == Updater::State::UpToDate ? "You have the latest version." :
            s_Update.state == Updater::State::Staged ? "A new version is downloaded: it starts the next time you start the game." :
            s_Update.state == Updater::State::Failed ? "Couldn't check for a new version this time." :
            m_AutoUpdate ? "Checks when the game starts." : "Off: this changed build stays installed.";
        Kit::Caption("%s%s%s", s_Text, s_Update.state == Updater::State::Staged ? " Version " : "",
            s_Update.state == Updater::State::Staged ? s_Update.version.c_str() : "");
    }

    {
        std::string s_Notes;

        {
            std::lock_guard s_Lock(m_StatusMutex);
            s_Notes = m_WhatsNew;
        }

        if (!s_Notes.empty()) {
            ImGui::Text("What's new in %s:", c_ModVersion);
            Kit::Body("%s", s_Notes.c_str());
        }
    }

    Kit::Heading("If something goes wrong");

    if (ImGui::Button(ICON_MD_BUG_REPORT " Copy diagnostics"))
        ImGui::SetClipboardText(Diagnostics(p_Status).c_str());

    HelpMarker("Versions, connection details and recent notifications, to paste into a bug report. No IP addresses.");
    Kit::SameLineIfFits(Kit::StandardButtonWidth(ICON_MD_ARCHIVE " Save bug report"));

    if (ImGui::Button(ICON_MD_ARCHIVE " Save bug report"))
        SaveBugReport(Diagnostics(p_Status));

    HelpMarker("Puts the logs of this and the last session, any crash report, your settings and the diagnostics into one zip "
        "(Retail\\mods\\HitmanCoop-reports) and shows it. Send that zip with your bug report, from both players' PCs.");

    if (const std::string s_Report = BugReportResult(); !s_Report.empty())
        Kit::Body("%s", s_Report.c_str());
    Kit::Caption("Game patches: %s", CrashGuards::Report().c_str());
}

// Everything a bug report needs, for the clipboard (no addresses: it may be posted publicly).
std::string HitmanCoop::Diagnostics(const coop::SessionStatus& p_Status) {
    std::ostringstream s_Out;
    s_Out << "HM Co-op " << c_ModVersion << " (protocol " << coop::kProtocolVersion << "), game " << m_GameVersion << ", build for game " << c_GameTarget << ".x\n";
    s_Out << "Game patches: " << CrashGuards::Report() << "\n";
    s_Out << "Scene clear hook: " << (SceneClearHook::Installed() ? "on" : "off (no stand-in)") << "\n";
    s_Out << "Pause control: " << (GamePause::Available() ? "found" : "not found") << "\n";
    s_Out << "Online: " << OnlineWatch::Describe() << "\n";
    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Out << "Tailscale: " << (m_TailscaleAddress.empty() ? "not connected" : "connected") << "\n";
    }
    s_Out << "Session: " << coop::SessionStateName(p_Status.state) << (p_Status.role == coop::SessionRole::Host ? " (host)" :
        p_Status.role == coop::SessionRole::Client ? " (client)" : "") << ", synced " << (p_Status.synced ? "yes" : "no") << "\n";
    s_Out << "Partner: mod " << p_Status.peerModVersion << ", game " << p_Status.peerGameVersion << "\n";

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Out << "Partner's 47: " << (m_StandInText.empty() ? "-" : m_StandInText) << "\n";
        s_Out << "Items: " << (m_ItemText.empty() ? "-" : m_ItemText) << "\n";
    }

    char s_Line[256];
    std::snprintf(s_Line, sizeof(s_Line), "Link: ping %.0f ms, jitter %.0f ms, loss %.1f%%, sending %.0f kbit/s, playback delay %.0f ms, resends %llu%s\n",
        p_Status.stats.rttMs, p_Status.stats.jitterMs, p_Status.stats.lossPercent, p_Status.sendKbps, p_Status.playbackDelayMs,
        static_cast<unsigned long long>(p_Status.stats.resends), p_Status.congested ? ", congested" : "");
    s_Out << s_Line;
    std::snprintf(s_Line, sizeof(s_Line), "NPCs: %zu tracked, %zu puppets, %zu run by the client; mod cost %.2f ms a frame%s\n", p_Status.npcsTracked,
        p_Status.npcsPuppeted, p_Status.npcsOwnedByClient, static_cast<double>(m_ModCostMs.load()), m_SlowMode ? " (slow frames: less NPC work)" : "");
    s_Out << s_Line;

    if (p_Status.npcCheck.at > 0.0) {
        const auto& c = p_Status.npcCheck;
        std::snprintf(s_Line, sizeof(s_Line), "Sync check: %zu NPCs in both games, %zu same place, %zu 1-5 m, %zu over 5 m, %zu only theirs, %zu only ours, %zu alive/down differ\n",
            c.compared, c.same, c.fewMetres, c.outOfPlace, c.onlyTheirs, c.onlyOurs, c.lifeDiffers);
        s_Out << s_Line;

        if (!c.worst.empty())
            s_Out << "  worst: " << c.worst << "\n";
    }

    {
        // The newer machinery, each in a line: what it found in this mission and what it did.
        const PoseHook::PinStats s_Pins = PoseHook::TakePinStats();
        char s_Line[320];
        std::snprintf(s_Line, sizeof(s_Line), "Pose pins: %s, %u NPCs pinned, world matrix %s, %u poses put right since the last look (up to %.0f deg), %u unusable\n",
            PoseHook::PinsOn() ? "on" : "off", s_Pins.pinned, s_Pins.layout == 1 ? "4x4" : s_Pins.layout == 2 ? "4x3" : "not seen yet", s_Pins.corrected,
            s_Pins.maxAngle, s_Pins.unusable);
        s_Out << s_Line;
        s_Out << "Script sync: " << WorldScript::Describe() << "\n";
        s_Out << "NPC ids: " << m_World.DescribeNpcIds() << "\n";
        s_Out << "Game files: " << GameTweaks::State() << "\n";
        std::snprintf(s_Line, sizeof(s_Line), "Flight recorder: %zu entries over %.0f s; crash reports name %zu of the mod's functions, %d faults caught, restart guard 4 stepped in %u times, retired stand-ins kept from activating %u times\n",
            BlackBox::Count(), BlackBox::Span(), CrashTrace::SymbolCount(), CrashTrace::CaughtFaults(), CrashGuards::EmptySlots(), CrashGuards::BlockedActivates());
        s_Out << s_Line;
    }

    s_Out << "Log level: " << coop::LogLevelName(CoopLog::Level()) << "\n";
    s_Out << "Recent notifications:\n";

    const auto s_History = m_World.CopyHistory();

    for (size_t i = s_History.size() > 20 ? s_History.size() - 20 : 0; i < s_History.size(); ++i)
        s_Out << "  " << s_History[i].text << "\n";

    return s_Out.str();
}

void HitmanCoop::DrawWindow(const coop::SessionStatus& p_Status, bool p_InMission, const std::optional<coop::RelayState>& p_Relay) {
    const ImGuiViewport* s_View = ImGui::GetMainViewport();
    const Kit::MenuLayout s_Layout(s_View->Size.x, s_View->Size.y, m_WindowScale, m_MenuTextScale);
    if (s_Layout.maxWidth <= 0.f || s_Layout.maxHeight <= 0.f)
        return;

    const Kit::ScopedMenuLayout s_LayoutScope(s_Layout);

    const Kit::MenuRect s_Viewport{ s_View->Pos.x, s_View->Pos.y, s_View->Size.x, s_View->Size.y };
    if (const auto s_Next = m_MenuWindow.Next(s_Viewport, s_Layout)) {
        ImGui::SetNextWindowSize(ImVec2(s_Next->width, s_Next->height));
        ImGui::SetNextWindowPos(ImVec2(s_Next->x, s_Next->y));
    }
    else {
        ImGui::SetNextWindowSize(ImVec2(s_Layout.initialWidth, s_Layout.initialHeight), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(s_View->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(s_Layout.minWidth, s_Layout.minHeight),
        ImVec2(s_Layout.maxWidth, s_Layout.maxHeight));
    Kit::PushTheme();
    Kit::PushFont(Kit::Weight::Regular, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    const bool s_Open = ImGui::Begin("HM Co-op###HitmanCoopWindow", &m_ShowWindow, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    if (s_Open) {
        // Back on screen if it was moved (or saved) off it.
        ImVec2 s_Pos = ImGui::GetWindowPos();
        const ImVec2 s_Size = ImGui::GetWindowSize();
        const ImVec2 s_Clamped(std::clamp(s_Pos.x, s_View->Pos.x, std::max(s_View->Pos.x, s_View->Pos.x + s_View->Size.x - s_Size.x)),
            std::clamp(s_Pos.y, s_View->Pos.y, std::max(s_View->Pos.y, s_View->Pos.y + s_View->Size.y - s_Size.y)));

        if (s_Clamped.x != s_Pos.x || s_Clamped.y != s_Pos.y) {
            ImGui::SetWindowPos(s_Clamped);
            s_Pos = ImGui::GetWindowPos();
        }
        m_MenuWindow.Observe(s_Viewport, s_Layout, { s_Pos.x, s_Pos.y, s_Size.x, s_Size.y });

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Base = Kit::FontPixels();
        const float s_Pad = Kit::S(24.f);
        const float s_TitleH = std::max(Kit::S(58.f), s_Base * 2.6f);
        const float s_TabH = std::max(Kit::S(40.f), s_Base * 2.f);
        const float s_FootH = s_Base * 0.75f + Kit::S(16.f);

        // ---- The top: the name, the two of you and how you are connected, close.
        const float s_NameSize = s_Base * 1.5f;
        ImFont* s_NameFont = Kit::Font(Kit::Weight::Black);
        s_List->AddRectFilled(s_Pos, ImVec2(s_Pos.x + s_Size.x, s_Pos.y + s_TitleH + s_TabH), Kit::Col(Kit::c_Slate), Kit::S(10.f), ImDrawFlags_RoundCornersTop);
        s_List->AddText(s_NameFont, s_NameSize, ImVec2(s_Pos.x + s_Pad, s_Pos.y + (s_TitleH - s_NameSize) * 0.5f), Kit::Col(Kit::c_Paper), "HM Co-op");
        {
            const Kit::Link s_Link = LinkOf(p_Status);
            const std::string s_You = m_NameBuffer[0] ? m_NameBuffer : "You";
            const std::string s_Partner = s_Link == Kit::Link::None ? "Nobody yet" : s_Link == Kit::Link::Waiting || p_Status.peerName.empty() ?
                (p_Status.state == coop::SessionState::Connecting ? "Connecting" : "Waiting") : p_Status.peerName;
            const float s_From = s_Pos.x + s_Pad + s_NameFont->CalcTextSizeA(s_NameSize, FLT_MAX, 0.f, "HM Co-op").x + Kit::S(24.f);
            const float s_To = s_Pos.x + s_Size.x - Kit::S(68.f);
            const float s_Width = Kit::Pair(nullptr, {}, s_Base * 1.05f, s_To - s_From, s_Link, s_You, s_Partner);
            Kit::Pair(s_List, ImVec2(s_To - s_Width, s_Pos.y + (s_TitleH - s_Base * 1.05f) * 0.5f), s_Base * 1.05f, s_To - s_From, s_Link, s_You, s_Partner);
            ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + s_Size.x - Kit::S(54.f), s_Pos.y + (s_TitleH - Kit::S(36.f)) * 0.5f));

            if (Kit::Button(ICON_MD_CLOSE "##HitmanCoopClose", Kit::Style::Ghost, Kit::S(40.f), Kit::S(36.f)))
                m_ShowWindow = false;
        }

        // ---- The pages.
        {
            static constexpr const char* c_Pages[] = { "Play", "Chat", "Mission", "Settings", "Controls", "About" };
            const size_t s_Unread = m_World.PartnerChatCount() - std::min(m_ChatSeen, m_World.PartnerChatCount());
            ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + s_Pad - Kit::S(12.f), s_Pos.y + s_TitleH));

            for (int i = 0; i < static_cast<int>(std::size(c_Pages)); ++i) {
                if (i > 0)
                    ImGui::SameLine(0.f, Kit::S(4.f));

                if (Kit::Tab(c_Pages[i], m_Page == i, s_TabH, i == 1 ? static_cast<int>(s_Unread) : 0) && m_Page != i) {
                    m_Page = i;
                    SaveSettings(); // the window reopens on this page
                }
            }
        }

        // ---- The foot: whose work this is based on, always in view.
        {
            const float s_Fs = s_Base * 0.75f;
            const float s_Y = s_Pos.y + s_Size.y - s_FootH + Kit::S(6.f);
            ImFont* s_Font = Kit::Font(Kit::Weight::Regular);
            const std::string s_Version = c_ModVersion;
            const float s_VersionWidth = s_Font->CalcTextSizeA(s_Fs, FLT_MAX, 0.f, s_Version.c_str()).x;
            const float s_Room = s_Size.x - 2.f * s_Pad - s_VersionWidth - Kit::S(16.f);
            const std::string s_Credit = "Unofficial, based on HITMAN Co-op by " + std::string(c_Author);
            s_List->AddText(s_Font, s_Fs, ImVec2(s_Pos.x + s_Pad, s_Y), Kit::Col(Kit::c_Muted), Kit::Fit(s_Font, s_Fs, s_Credit, s_Room).c_str());
            s_List->AddText(s_Font, s_Fs, ImVec2(s_Pos.x + s_Size.x - s_Pad - s_VersionWidth, s_Y), Kit::Col(Kit::c_Muted), s_Version.c_str());
        }

        // ---- The page.
        ImGui::SetCursorScreenPos(ImVec2(s_Pos.x, s_Pos.y + s_TitleH + s_TabH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Pad, Kit::S(18.f)));
        ImGui::BeginChild("##HitmanCoopPage", ImVec2(0.f, std::max(1.f, s_Size.y - s_TitleH - s_TabH - s_FootH)), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();

        const float s_FontSize = ImGui::GetFontSize();
        if (s_Layout.fontPixels != m_LastMenuFontTarget || s_FontSize != m_LastMenuFontSize) {
            CoopLog::Fmt(coop::LogLevel::Info, "menu", "viewport %.0fx%.0f, menu %.2fx, text %.2fx, requested %.2f px, ImGui %.2f px, sample width %.0f px",
                s_View->Size.x, s_View->Size.y, s_Layout.scale, m_MenuTextScale, s_Layout.fontPixels, s_FontSize, ImGui::CalcTextSize("Menu").x);
            m_LastMenuFontTarget = s_Layout.fontPixels;
            m_LastMenuFontSize = s_FontSize;
        }

        DrawHeader(p_Status);

        switch (m_Page) {
            case 1: DrawChatTab(p_Status); break;
            case 2: DrawMissionTab(p_Status); break;
            case 3: DrawSettingsTab(); break;
            case 4: DrawHotkeysTab(); break;
            case 5: DrawAboutTab(p_Status); break;
            default: DrawPlayTab(p_Status, p_InMission, p_Relay); break;
        }

        ImGui::EndChild();
    }

    ImGui::End();
    Kit::PopFont();
    Kit::PopTheme();
}

void HitmanCoop::OnDrawUI(bool p_HasFocus) {
    if (!m_UiTraced) {
        m_UiTraced = true;
        m_Test.Trace("first UI frame");
    }

    m_ViewWidth = ImGui::GetMainViewport()->Size.x;
    m_ViewHeight = ImGui::GetMainViewport()->Size.y;
    m_WantText = ImGui::GetIO().WantTextInput;
    m_OverlayOpen = p_HasFocus;

    // The game thread's asks: display toggles from hotkeys, and a save of the co-op record.
    if (m_ToggleHudAsked.exchange(false)) {
        m_ShowHud = !m_ShowHud;
        SaveSettings();
    }

    if (m_ToggleRadarAsked.exchange(false)) {
        m_ShowRadar = !m_ShowRadar;
        SaveSettings();
    }

    if (m_SaveRequested.exchange(false))
        SaveSettings();

    // The window's own key: opens it with the mouse free (the mod loader's UI focus), closes it and
    // hands the game its input back. Closing it any other way gives the focus back too.
    if (m_OpenWindowAsked.exchange(false)) {
        const bool s_Showing = m_ShowWindow && p_HasFocus;
        m_ShowWindow = !s_Showing;

        if (m_ShowWindow && !p_HasFocus) {
            SDK()->RequestUIFocus();
            m_WindowTookFocus = true;
        }
    }

    // A mission offered while in the menus: the question comes up by itself.
    if (m_ShareOpenWindow.exchange(false)) {
        m_ShowWindow = true;
        m_Page = 0;

        if (!p_HasFocus) {
            SDK()->RequestUIFocus();
            m_WindowTookFocus = true;
        }
    }

    if (m_WindowTookFocus && !m_ShowWindow) {
        SDK()->ReleaseUIFocus();
        m_WindowTookFocus = false;
    }

    // A key being bound stops waiting once the window is closed.
    if (!p_HasFocus || !m_ShowWindow)
        m_Capturing = -1;

    coop::SessionStatus s_Status;
    bool s_InMission;
    std::optional<coop::RelayState> s_Relay;
    SdkWorld::Overlay s_Overlay;
    bool s_Reconnecting;

    {
        std::lock_guard s_Lock(m_StatusMutex);
        s_Status = m_Status;
        s_InMission = m_InMission;
        s_Relay = m_RelayStatus;
        s_Overlay = m_Overlay;
        s_Reconnecting = m_OverlayReconnecting;
    }

    DrawOverlay(s_Overlay, s_Status);
    DrawCompass(s_Overlay, s_Status);
    DrawHud(s_Status, s_InMission, s_Overlay, s_Reconnecting);
    DrawRadar(s_Overlay, s_Status, m_HudBottom);
    DrawPauseScreen(s_Status);
    DrawCountdown();
    DrawSummary();
    DrawWhatsNew();
    DrawToasts();

    // The ping, twice a second, for the graph in Connection details.
    if (const double s_Now = Now(); s_Status.state == coop::SessionState::Connected && s_Now - m_PingSampleAt > 0.5) {
        m_PingSampleAt = s_Now;
        m_PingHistory.push_back(static_cast<float>(s_Status.stats.pingMs));

        if (m_PingHistory.size() > 120)
            m_PingHistory.pop_front();
    }

    if (p_HasFocus && m_ShowWindow)
        DrawWindow(s_Status, s_InMission, s_Relay);
    if (!p_HasFocus || !m_ShowWindow || m_Page != 3) {
        m_MenuZoomEdit.Cancel();
        m_MenuTextEdit.Cancel();
    }

    // Persist only completed moves and resizes, including when F2 closes mid-drag.
    if (m_MenuWindow.NeedsSave() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const auto s_Geometry = m_MenuWindow.Geometry();
        SetSettingDouble("window", "center_x", s_Geometry.centerX);
        SetSettingDouble("window", "center_y", s_Geometry.centerY);
        SetSettingDouble("window", "design_width", s_Geometry.width);
        SetSettingDouble("window", "design_height", s_Geometry.height);
        m_MenuWindow.Saved();
    }
}
