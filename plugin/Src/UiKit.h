#pragma once

// HITMAN Co-op's look, as HM Co-op changed it: dark slate panels, plain sentence-case type, and
// colours that mean one thing each. Blue is you (and what you can do), purple is your partner,
// gold is waiting, red is trouble. Everything the window and the overlay draw goes through these.
#include <imgui.h>

#include <string>
#include <vector>

namespace Kit {
    struct ScaleRange;
    class MenuScaleEdit;
    // ---- Colours -------------------------------------------------------------------------------
    inline const ImVec4 c_Night(0.075f, 0.098f, 0.137f, 1.f);  // #131923, the window
    inline const ImVec4 c_Slate(0.118f, 0.153f, 0.212f, 1.f);  // #1E2736, panels on it
    inline const ImVec4 c_Raised(0.188f, 0.243f, 0.333f, 1.f); // #303E55, controls
    inline const ImVec4 c_Paper(0.945f, 0.957f, 0.973f, 1.f);  // #F1F4F8, type
    inline const ImVec4 c_Muted(0.682f, 0.729f, 0.796f, 1.f);  // #AEBACB, secondary type
    inline const ImVec4 c_Faint(0.420f, 0.478f, 0.565f, 1.f);  // #6B7A90, empty things (not for text)
    inline const ImVec4 c_You(0.431f, 0.784f, 1.f, 1.f);       // #6EC8FF, you: as your own marks
    inline const ImVec4 c_Partner(0.76f, 0.58f, 1.f, 1.f);     // #C294FF, the partner: as their Instinct glow
    inline const ImVec4 c_Gold(1.f, 0.78f, 0.25f, 1.f);        // codes, waiting
    inline const ImVec4 c_Good(0.35f, 0.85f, 0.45f, 1.f);
    inline const ImVec4 c_Warn(1.f, 0.62f, 0.15f, 1.f);
    inline const ImVec4 c_Red(1.f, 0.37f, 0.37f, 1.f);         // #FF5E5E, trouble, and leaving

    ImU32 Col(const ImVec4& p_Colour, float p_Alpha = 1.f);

    // ---- Scale and fonts -----------------------------------------------------------------------
    // Outside a menu scope use ImGui's current font and unscaled geometry.
    float FontPixels();
    float S(float p_Pixels); // p_Pixels at this scale

    enum class Weight { Light, Regular, Medium, Bold, Black };
    ImFont* Font(Weight p_Weight);
    // Pushes a font at a size relative to the UI's base size (1 = body text).
    void PushFont(Weight p_Weight, float p_Size = 1.f);
    void PopFont();

    // ---- The window's theme --------------------------------------------------------------------
    // Pushed around everything the mod draws in windows (and popped after it).
    void PushTheme();
    void PopTheme();

    // ---- Type ----------------------------------------------------------------------------------
    // The text, shortened with "..." until it is no wider than p_Width.
    std::string Fit(ImFont* p_Font, float p_Size, const std::string& p_Text, float p_Width);
    // The text in lines of at most p_Width, broken between words and at line ends.
    std::vector<std::string> WrapWords(ImFont* p_Font, float p_Size, const std::string& p_Text, float p_Width);
    // A section heading.
    void Heading(const char* p_Text);
    // Keep at least three lines visible and let the surrounding page scroll.
    float LogHeight(float p_ReservedBelow = 0.f);
    float ControlsTableHeight();
    // Coloured status text, wrapped.
    void StatusText(const ImVec4& p_Colour, const char* p_Format, ...) IM_FMTARGS(2);
    // Muted text, wrapped.
    void Caption(const char* p_Format, ...) IM_FMTARGS(1);
    // Body text, wrapped.
    void Body(const char* p_Format, ...) IM_FMTARGS(1);

    // ---- Controls ------------------------------------------------------------------------------
    bool ScaleSlider(const char* p_Label, const ScaleRange& p_Range, MenuScaleEdit& p_Edit, float& p_Saved);
    void SameLineIfFits(float p_Width, float p_Gap = -1.f);
    float StandardButtonWidth(const char* p_Label);
    // Set the next field width and move its label above it when needed.
    std::string FieldLabel(const char* p_Label, float p_Width);
    bool WrappedSmallButton(const char* p_Label);
    bool WrappedCheckbox(const char* p_Label, bool* p_Value);

    enum class Style {
        Primary,   // filled blue: the one thing to do here
        Secondary, // a quiet filled button
        Ghost,     // text only
        Danger,    // red outline
    };
    // Width 0: fits its label; -1: the rest of the line. "##id" works as in ImGui. p_Key: the hotkey
    // that does the same, shown at the right end when there is room for it.
    float ButtonWidth(const char* p_Label);
    bool Button(const char* p_Label, Style p_Style = Style::Secondary, float p_Width = 0.f, float p_Height = 0.f, bool p_Enabled = true,
        const char* p_Key = nullptr);
    // A page of the window, in the row along its top: underlined when selected. A badge (unread
    // count) if > 0.
    bool Tab(const char* p_Label, bool p_Selected, float p_Height, int p_Badge = 0);
    // An entry in a list of sections at the side of a page.
    float SideItemWidth(const char* p_Label);
    bool SideItem(const char* p_Label, bool p_Selected);

    // A dot as wide as the text is high at most, in line with it.
    void Dot(const ImVec4& p_Colour, float p_Radius);

    // ---- You and your partner ------------------------------------------------------------------
    // The mark of the mod: two dots with their names and the line between them, which shows how you
    // are connected. No partner: a ring. Waiting: moving dashes. Apart (connected, not in the same
    // mission): a thin line. Together: a thick line from one colour into the other.
    enum class Link { None, Waiting, Apart, Together };
    // Drawn at p_At within p_Width (names are shortened to fit); returns the width it took. Pass no
    // list to only measure.
    float Pair(ImDrawList* p_List, ImVec2 p_At, float p_FontSize, float p_Width, Link p_Link, const std::string& p_You, const std::string& p_Partner,
        float p_Alpha = 1.f);

    // A panel. Its width: 0 for the rest of the line. p_Border shows what it is about. EndCard after.
    void BeginCard(const char* p_Id, const ImVec4& p_Border, float p_Width = 0.f, float p_MinHeight = 0.f);
    void EndCard();
    // Space between blocks.
    void Gap(float p_Pixels = 10.f);
}
