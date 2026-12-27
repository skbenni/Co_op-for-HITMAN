// The HITMAN Co-op look, as HM Co-op changed it (see UiKit.h).
#include "UiKit.h"
#include "MenuLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace Kit {
namespace {
    ImGuiStyle g_Saved;
    bool g_Pushed = false;

    // The part of an ImGui label that is shown (before "##").
    std::string Visible(const char* p_Label) {
        const char* s_Hash = std::strstr(p_Label, "##");
        return s_Hash ? std::string(p_Label, s_Hash) : std::string(p_Label);
    }

    ImVec4 White(float p_Alpha) { return ImVec4(1.f, 1.f, 1.f, p_Alpha); }

    ImVec4 Mix(const ImVec4& p_A, const ImVec4& p_B, float p_T) {
        return ImVec4(p_A.x + (p_B.x - p_A.x) * p_T, p_A.y + (p_B.y - p_A.y) * p_T, p_A.z + (p_B.z - p_A.z) * p_T, p_A.w + (p_B.w - p_A.w) * p_T);
    }

    // The keyboard's focus, around the item just made (these are drawn by hand, so ImGui doesn't).
    void FocusRing() {
        if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), Col(c_Paper), S(6.f), 0, S(2.f));
    }

    // Type on a blue button.
    const ImVec4 c_OnBlue(0.03f, 0.08f, 0.14f, 1.f);
}

ImU32 Col(const ImVec4& p_Colour, float p_Alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(p_Colour.x, p_Colour.y, p_Colour.z, p_Colour.w * std::clamp(p_Alpha, 0.f, 1.f)));
}

float FontPixels() {
    const auto* s_Layout = ScopedMenuLayout::Current();
    return s_Layout ? s_Layout->fontPixels : ImGui::GetFontSize();
}

float S(float p_Pixels) {
    const auto* s_Layout = ScopedMenuLayout::Current();
    return s_Layout ? p_Pixels * s_Layout->scale : p_Pixels;
}

void PushFont(Weight p_Weight, float p_Size) {
    // PushFont applies ImGui's global factors, while draw-list text takes pixels directly.
    const auto& s_Style = ImGui::GetStyle();
    ImFont* s_Font = Font(p_Weight);
    float s_Factor = s_Style.FontScaleMain * s_Style.FontScaleDpi;
#ifndef IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    // Both bundled SDKs also apply the legacy factors, including on the first frame.
    s_Factor *= ImGui::GetIO().FontGlobalScale * (s_Font ? s_Font : ImGui::GetFont())->Scale;
#endif
    ImGui::PushFont(s_Font, FontPixels() * p_Size / s_Factor);
}

void PopFont() { ImGui::PopFont(); }

void PushTheme() {
    // Set on the style itself and put back after (PushStyleVar checks each value's type against a
    // table that this ImGui build's header doesn't match for every entry: one push was refused and
    // the pops then ran past the end).
    ImGuiStyle& s_Style = ImGui::GetStyle();
    g_Saved = s_Style;
    g_Pushed = true;
    s_Style.WindowRounding = s_Style.PopupRounding = S(10.f);
    s_Style.ChildRounding = S(8.f);
    s_Style.FrameRounding = s_Style.GrabRounding = s_Style.ScrollbarRounding = s_Style.TabRounding = S(6.f);
    s_Style.WindowBorderSize = s_Style.ChildBorderSize = s_Style.FrameBorderSize = 0.f;
    s_Style.PopupBorderSize = 1.f;
    s_Style.FramePadding = ImVec2(S(10.f), S(7.f));
    s_Style.ItemSpacing = ImVec2(S(10.f), S(8.f));
    s_Style.ItemInnerSpacing = ImVec2(S(8.f), S(6.f));
    s_Style.CellPadding = ImVec2(S(8.f), S(5.f));
    s_Style.ScrollbarSize = S(8.f);
    s_Style.GrabMinSize = S(10.f);

    ImVec4* c = s_Style.Colors;
    c[ImGuiCol_Text] = c_Paper;
    c[ImGuiCol_TextDisabled] = c_Muted;
    c[ImGuiCol_WindowBg] = ImVec4(c_Night.x, c_Night.y, c_Night.z, 0.97f);
    c[ImGuiCol_ChildBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_PopupBg] = c_Slate;
    c[ImGuiCol_Border] = White(0.14f);
    c[ImGuiCol_FrameBg] = c_Raised;
    c[ImGuiCol_FrameBgHovered] = Mix(c_Raised, White(1.f), 0.08f);
    c[ImGuiCol_FrameBgActive] = Mix(c_Raised, White(1.f), 0.14f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_TitleBgCollapsed] = c_Night;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_ScrollbarGrab] = White(0.20f);
    c[ImGuiCol_ScrollbarGrabHovered] = White(0.34f);
    c[ImGuiCol_ScrollbarGrabActive] = White(0.48f);
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c_You;
#if IMGUI_VERSION_NUM >= 19270
    c[ImGuiCol_CheckboxSelectedBg] = c_Raised;
#endif
    c[ImGuiCol_SliderGrabActive] = c_Paper;
    c[ImGuiCol_Button] = c_Raised;
    c[ImGuiCol_ButtonHovered] = Mix(c_Raised, White(1.f), 0.16f);
    c[ImGuiCol_ButtonActive] = Mix(c_Raised, White(1.f), 0.26f);
    c[ImGuiCol_Header] = c_Slate;
    c[ImGuiCol_HeaderHovered] = c_Raised;
    c[ImGuiCol_HeaderActive] = Mix(c_Raised, White(1.f), 0.10f);
    c[ImGuiCol_Separator] = White(0.12f);
    c[ImGuiCol_SeparatorHovered] = c[ImGuiCol_SeparatorActive] = c_You;
    c[ImGuiCol_ResizeGrip] = White(0.12f);
    c[ImGuiCol_ResizeGripHovered] = c[ImGuiCol_ResizeGripActive] = c_You;
    c[ImGuiCol_TableHeaderBg] = c_Slate;
    c[ImGuiCol_TableBorderStrong] = White(0.12f);
    c[ImGuiCol_TableBorderLight] = White(0.07f);
    c[ImGuiCol_TableRowBgAlt] = White(0.025f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(c_You.x, c_You.y, c_You.z, 0.35f);
    c[ImGuiCol_PlotLines] = c[ImGuiCol_PlotHistogram] = c_You;
    c[ImGuiCol_NavCursor] = c_Paper;
}

void PopTheme() {
    if (g_Pushed)
        ImGui::GetStyle() = g_Saved;

    g_Pushed = false;
}

std::string Fit(ImFont* p_Font, float p_Size, const std::string& p_Text, float p_Width) {
    const auto Width = [&](const std::string& p_What) { return p_Font->CalcTextSizeA(p_Size, FLT_MAX, 0.f, p_What.c_str()).x; };

    if (Width(p_Text) <= p_Width)
        return p_Text;

    std::string s_Short = p_Text;

    while (!s_Short.empty() && Width(s_Short + "...") > p_Width) {
        // A whole UTF-8 character at a time.
        while (s_Short.size() > 1 && (static_cast<unsigned char>(s_Short.back()) & 0xC0) == 0x80)
            s_Short.pop_back();

        s_Short.pop_back();
    }

    return s_Short + "...";
}

void Heading(const char* p_Text) {
    Gap(10.f);
    PushFont(Weight::Bold, 1.05f);
    ImGui::TextUnformatted(p_Text);
    PopFont();
}

// Use step indices for both keyboard and pointer input. Applying changes during
// a drag would move the control under the pointer.
bool ScaleSlider(const char* p_Label, const ScaleRange& p_Range, MenuScaleEdit& p_Edit, float& p_Saved) {
    constexpr int s_Step = ScaleRange::c_Step;
    const int s_Percent = p_Edit.Percent(p_Range, p_Saved);
    int s_Index = p_Range.Snap(s_Percent) / s_Step;
    const std::string s_Label = std::to_string(s_Percent) + "%%";
    ImGui::SetNextItemWidth(S(240.f));
    const bool s_Edited = ImGui::SliderInt(p_Label, &s_Index, p_Range.minPercent / s_Step, p_Range.maxPercent / s_Step,
        s_Label.c_str(), ImGuiSliderFlags_NoInput);
    // A click can confirm an exact step hidden by rounding. Keyboard focus alone
    // must not snap an existing preference to the nearest step.
    const bool s_ConfirmedStep = ImGui::IsItemActivated() && ImGui::IsItemClicked();
    if (s_Edited || s_ConfirmedStep)
        p_Edit.Preview(s_Index * s_Step);
    if (ImGui::GetIO().AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape))
        p_Edit.Cancel();
    else if (ImGui::IsItemDeactivated())
        return p_Edit.Commit(p_Range, p_Saved);
    else if (!ImGui::IsItemActive())
        p_Edit.Cancel();
    return false;
}

float ControlsTableHeight() {
    // Frozen header, group label and a compact binding with three stacked small buttons.
    const float s_Row = ImGui::GetTextLineHeight() + 2.f * ImGui::GetStyle().CellPadding.y;
    const float s_Minimum = 3.f * s_Row + 2.f * ImGui::GetTextLineHeightWithSpacing();
    const float s_Footer = 2.f * ImGui::GetFrameHeightWithSpacing();
    return std::max(s_Minimum, ImGui::GetContentRegionAvail().y - s_Footer);
}

float LogHeight(float p_ReservedBelow) {
    const float s_Minimum = 3.f * ImGui::GetTextLineHeightWithSpacing() + 2.f * ImGui::GetStyle().WindowPadding.y;
    return std::max(s_Minimum, ImGui::GetContentRegionAvail().y - p_ReservedBelow);
}

// Lines of at most p_Width, broken between words (a word longer than a line is broken between
// letters). ImGui's own wrapping (1.92) splits words.
static std::vector<std::string> WrapLine(ImFont* p_Font, float p_Size, const std::string& p_Text, float p_Width) {
    std::vector<std::string> s_Lines;
    std::string s_Line;
    size_t i = 0;
    const auto Width = [&](const std::string& t) { return p_Font->CalcTextSizeA(p_Size, FLT_MAX, 0.f, t.c_str()).x; };

    while (i < p_Text.size()) {
        const size_t s_End = std::min(p_Text.find(' ', i), p_Text.size());
        std::string s_Word = p_Text.substr(i, s_End - i);
        i = s_End + 1;
        const std::string s_Try = s_Line.empty() ? s_Word : s_Line + " " + s_Word;

        if (Width(s_Try) <= p_Width) {
            s_Line = s_Try;
            continue;
        }

        if (!s_Line.empty())
            s_Lines.push_back(s_Line);

        // A word wider than a whole line: as much of it as fits, then the rest.
        while (Width(s_Word) > p_Width && s_Word.size() > 1) {
            size_t n = s_Word.size() - 1;
            while (n > 1 && Width(s_Word.substr(0, n)) > p_Width)
                --n;
            s_Lines.push_back(s_Word.substr(0, n));
            s_Word = s_Word.substr(n);
        }

        s_Line = s_Word;
    }

    if (!s_Line.empty())
        s_Lines.push_back(s_Line);

    return s_Lines;
}

std::vector<std::string> WrapWords(ImFont* p_Font, float p_Size, const std::string& p_Text, float p_Width) {
    std::vector<std::string> s_All;

    for (size_t i = 0; i <= p_Text.size();) {
        const size_t s_End = std::min(p_Text.find('\n', i), p_Text.size());
        std::vector<std::string> s_Lines = WrapLine(p_Font, p_Size, p_Text.substr(i, s_End - i), p_Width);

        if (s_Lines.empty() && s_End < p_Text.size())
            s_Lines.emplace_back(); // an empty line between two others

        s_All.insert(s_All.end(), s_Lines.begin(), s_Lines.end());
        i = s_End + 1;
    }

    return s_All;
}

// Printf-style text in the current font, wrapped to the rest of the line.
static void Paragraph(const char* p_Format, va_list p_Args) {
    va_list s_Again;
    va_copy(s_Again, p_Args);
    std::string s_Text(static_cast<size_t>(std::max(0, vsnprintf(nullptr, 0, p_Format, s_Again))), '\0');
    va_end(s_Again);
    vsnprintf(s_Text.data(), s_Text.size() + 1, p_Format, p_Args);
    std::string s_Wrapped;

    for (const std::string& s_Line : WrapWords(ImGui::GetFont(), ImGui::GetFontSize(), s_Text, ImGui::GetContentRegionAvail().x))
        s_Wrapped += (s_Wrapped.empty() ? "" : "\n") + s_Line;

    ImGui::TextUnformatted(s_Wrapped.c_str());
}

void StatusText(const ImVec4& p_Colour, const char* p_Format, ...) {
    va_list s_Args;
    va_start(s_Args, p_Format);
    ImGui::PushStyleColor(ImGuiCol_Text, p_Colour);
    Paragraph(p_Format, s_Args);
    ImGui::PopStyleColor();
    va_end(s_Args);
}

void Caption(const char* p_Format, ...) {
    va_list s_Args;
    va_start(s_Args, p_Format);
    ImGui::PushStyleColor(ImGuiCol_Text, c_Muted);
    Paragraph(p_Format, s_Args);
    ImGui::PopStyleColor();
    va_end(s_Args);
}

void Body(const char* p_Format, ...) {
    va_list s_Args;
    va_start(s_Args, p_Format);
    Paragraph(p_Format, s_Args);
    va_end(s_Args);
}

void SameLineIfFits(float p_Width, float p_Gap) {
    const float s_Gap = p_Gap < 0.f ? ImGui::GetStyle().ItemSpacing.x : p_Gap;
    const float s_Right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + s_Gap + p_Width <= s_Right)
        ImGui::SameLine(0.f, s_Gap);
}

float StandardButtonWidth(const char* p_Label) {
    return ImGui::CalcTextSize(p_Label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.f;
}

// Widget labels ignore PushTextWrapPos. Break them explicitly, keeping the whole
// label clickable and its ImGui ID independent of where the breaks fall.
static std::string WrappedLabel(const char* p_Label, float p_Width) {
    const float s_Width = std::max(1.f, std::floor(p_Width));
    std::string s_Label;
    const char* s_End = p_Label + std::strlen(p_Label);
    for (const char* s_Start = p_Label; s_Start < s_End;) {
        const char* s_Next = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), s_Start, s_End, s_Width);
        if (s_Next <= s_Start)
            s_Next = s_End;
        if (!s_Label.empty())
            s_Label += '\n';
        s_Label.append(s_Start, s_Next);
        s_Start = s_Next;
        while (s_Start < s_End && *s_Start == ' ')
            ++s_Start;
    }
    return s_Label + "###" + p_Label;
}

std::string FieldLabel(const char* p_Label, float p_Width) {
    const float s_Available = ImGui::GetContentRegionAvail().x;
    const bool s_Stack = p_Width + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(p_Label).x > s_Available;
    if (s_Stack)
        ImGui::TextWrapped("%s", p_Label);
    ImGui::SetNextItemWidth(std::min(p_Width, s_Available));
    // Keep the widget ID stable when the user resizes the window.
    return std::string(s_Stack ? "" : p_Label) + "###" + p_Label;
}

bool WrappedSmallButton(const char* p_Label) {
    const float s_Width = ImGui::GetContentRegionAvail().x - 2.f * ImGui::GetStyle().FramePadding.x;
    return ImGui::SmallButton(WrappedLabel(p_Label, s_Width).c_str());
}

bool WrappedCheckbox(const char* p_Label, bool* p_Value) {
    const float s_Width = ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x;
    return ImGui::Checkbox(WrappedLabel(p_Label, s_Width).c_str(), p_Value);
}

float ButtonWidth(const char* p_Label) {
    return Font(Weight::Medium)->CalcTextSizeA(FontPixels(), FLT_MAX, 0.f, Visible(p_Label).c_str()).x + S(32.f);
}

bool Button(const char* p_Label, Style p_Style, float p_Width, float p_Height, bool p_Enabled, const char* p_Key) {
    const std::string s_Text = Visible(p_Label);
    ImFont* s_Font = Font(Weight::Medium);
    const float s_Size = FontPixels();
    const float s_TextWidth = s_Font->CalcTextSizeA(s_Size, FLT_MAX, 0.f, s_Text.c_str()).x;
    const float s_H = p_Height > 0.f ? p_Height : std::max(S(36.f), s_Size + S(16.f));
    const float s_W = p_Width > 0.f ? p_Width : p_Width < 0.f ? std::max(S(40.f), ImGui::GetContentRegionAvail().x) : s_TextWidth + S(32.f);

    ImGui::PushID(p_Label);
    const bool s_Clicked = ImGui::InvisibleButton("##kit", ImVec2(s_W, s_H)) && p_Enabled;
    const bool s_Hovered = p_Enabled && ImGui::IsItemHovered();
    const bool s_Held = p_Enabled && ImGui::IsItemActive();
    ImGui::PopID();

    if (s_Hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    const ImVec2 s_Min = ImGui::GetItemRectMin();
    const ImVec2 s_Max = ImGui::GetItemRectMax();
    const float s_Alpha = p_Enabled ? 1.f : 0.45f;
    const float s_Lift = s_Held ? 0.26f : s_Hovered ? 0.16f : 0.f;
    ImDrawList* s_List = ImGui::GetWindowDrawList();
    ImVec4 s_Ink = c_Paper;

    switch (p_Style) {
        case Style::Primary:
            s_List->AddRectFilled(s_Min, s_Max, Col(Mix(c_You, White(1.f), s_Lift * 2.f), s_Alpha), S(6.f));
            s_Ink = c_OnBlue;
            break;
        case Style::Secondary:
            s_List->AddRectFilled(s_Min, s_Max, Col(Mix(c_Raised, White(1.f), s_Lift), s_Alpha), S(6.f));
            break;
        case Style::Ghost:
            if (s_Lift > 0.f)
                s_List->AddRectFilled(s_Min, s_Max, Col(c_Raised, s_Alpha), S(6.f));
            s_Ink = s_Hovered ? c_Paper : c_Muted;
            break;
        case Style::Danger:
            s_List->AddRectFilled(s_Min, s_Max, Col(ImVec4(c_Red.x, c_Red.y, c_Red.z, 0.10f + s_Lift), s_Alpha), S(6.f));
            s_List->AddRect(s_Min, s_Max, Col(c_Red, s_Alpha), S(6.f));
            break;
    }

    FocusRing();
    const float s_Y = s_Min.y + (s_H - s_Size) * 0.5f;
    float s_X = s_Min.x + std::max(0.f, (s_W - s_TextWidth) * 0.5f);

    // One of a grid of actions: the label at the left, the hotkey at the right when both fit.
    if (p_Key) {
        s_X = s_Min.x + S(12.f);
        const float s_KeySize = s_Size * 0.8f;
        const float s_KeyWidth = Font(Weight::Regular)->CalcTextSizeA(s_KeySize, FLT_MAX, 0.f, p_Key).x;

        if (s_TextWidth + s_KeyWidth + S(36.f) <= s_W)
            s_List->AddText(Font(Weight::Regular), s_KeySize, ImVec2(s_Max.x - S(12.f) - s_KeyWidth, s_Min.y + (s_H - s_KeySize) * 0.5f),
                Col(c_Muted, s_Alpha), p_Key);
    }

    s_List->PushClipRect(s_Min, s_Max, true);
    s_List->AddText(s_Font, s_Size, ImVec2(s_X, s_Y), Col(s_Ink, s_Alpha), s_Text.c_str());
    s_List->PopClipRect();
    return s_Clicked;
}

bool Tab(const char* p_Label, bool p_Selected, float p_Height, int p_Badge) {
    ImFont* s_Font = Font(Weight::Medium);
    const float s_Size = FontPixels();
    const std::string s_Count = p_Badge <= 0 ? "" : p_Badge > 99 ? "99+" : std::to_string(p_Badge);
    const float s_TextWidth = s_Font->CalcTextSizeA(s_Size, FLT_MAX, 0.f, p_Label).x;
    const float s_CountWidth = s_Count.empty() ? 0.f : s_Font->CalcTextSizeA(s_Size * 0.8f, FLT_MAX, 0.f, s_Count.c_str()).x + S(12.f);
    const bool s_Clicked = ImGui::InvisibleButton(p_Label, ImVec2(s_TextWidth + S(24.f) + (s_CountWidth > 0.f ? s_CountWidth + S(6.f) : 0.f), p_Height));
    const bool s_Hovered = ImGui::IsItemHovered();
    const ImVec2 s_Min = ImGui::GetItemRectMin();
    const ImVec2 s_Max = ImGui::GetItemRectMax();
    ImDrawList* s_List = ImGui::GetWindowDrawList();

    if (s_Hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    FocusRing();
    const float s_Y = s_Min.y + (p_Height - s_Size) * 0.5f;
    s_List->AddText(s_Font, s_Size, ImVec2(s_Min.x + S(12.f), s_Y), Col(p_Selected || s_Hovered ? c_Paper : c_Muted), p_Label);

    if (p_Selected)
        s_List->AddRectFilled(ImVec2(s_Min.x + S(12.f), s_Max.y - S(3.f)), ImVec2(s_Min.x + S(12.f) + s_TextWidth, s_Max.y), Col(c_You), S(1.5f));

    if (!s_Count.empty()) {
        const ImVec2 s_At(s_Min.x + S(18.f) + s_TextWidth, s_Y);
        s_List->AddRectFilled(s_At, ImVec2(s_At.x + s_CountWidth, s_At.y + s_Size), Col(c_Partner), s_Size * 0.5f);
        s_List->AddText(s_Font, s_Size * 0.8f, ImVec2(s_At.x + S(6.f), s_At.y + s_Size * 0.1f), Col(c_OnBlue), s_Count.c_str());
    }

    return s_Clicked;
}

float SideItemWidth(const char* p_Label) {
    return Font(Weight::Medium)->CalcTextSizeA(FontPixels(), FLT_MAX, 0.f, p_Label).x + S(24.f);
}

bool SideItem(const char* p_Label, bool p_Selected) {
    const float s_Size = FontPixels();
    const bool s_Clicked = ImGui::InvisibleButton(p_Label, ImVec2(std::max(1.f, ImGui::GetContentRegionAvail().x), s_Size + S(16.f)));
    const bool s_Hovered = ImGui::IsItemHovered();
    const ImVec2 s_Min = ImGui::GetItemRectMin();
    ImDrawList* s_List = ImGui::GetWindowDrawList();

    if (s_Hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    if (p_Selected || s_Hovered)
        s_List->AddRectFilled(s_Min, ImGui::GetItemRectMax(), Col(p_Selected ? c_Raised : c_Slate), S(6.f));

    FocusRing();
    s_List->AddText(Font(Weight::Medium), s_Size, ImVec2(s_Min.x + S(12.f), s_Min.y + S(8.f)), Col(p_Selected || s_Hovered ? c_Paper : c_Muted), p_Label);
    return s_Clicked;
}

float Pair(ImDrawList* p_List, ImVec2 p_At, float p_FontSize, float p_Width, Link p_Link, const std::string& p_You, const std::string& p_Partner,
    float p_Alpha) {
    ImFont* s_Font = Font(Weight::Bold);
    const float s_R = p_FontSize * 0.32f;       // a dot
    const float s_Gap = p_FontSize * 0.45f;     // between a name and its dot
    const float s_Line = p_FontSize * 3.2f;     // between the dots
    const float s_Fixed = s_Line + 4.f * s_R + 2.f * s_Gap;
    const float s_Half = std::max(0.f, (p_Width - s_Fixed) * 0.5f);
    const auto Width = [&](const std::string& p_Text) { return s_Font->CalcTextSizeA(p_FontSize, FLT_MAX, 0.f, p_Text.c_str()).x; };
    // What one name leaves free, the other may take.
    const std::string s_You = Fit(s_Font, p_FontSize, p_You, std::max(s_Half, p_Width - s_Fixed - Width(p_Partner)));
    const std::string s_Partner = Fit(s_Font, p_FontSize, p_Partner, std::max(s_Half, p_Width - s_Fixed - Width(s_You)));
    const float s_YouWidth = Width(s_You), s_PartnerWidth = Width(s_Partner);
    const float s_Total = s_Fixed + s_YouWidth + s_PartnerWidth;

    if (!p_List)
        return s_Total;

    const float s_Y = p_At.y + p_FontSize * 0.52f;
    const ImVec2 s_A(p_At.x + s_YouWidth + s_Gap + s_R, s_Y);
    const ImVec2 s_B(s_A.x + 2.f * s_R + s_Line, s_Y);
    const float s_From = s_A.x + s_R, s_To = s_B.x - s_R;
    const float s_Thin = std::max(1.f, p_FontSize * 0.09f), s_Thick = std::max(2.f, p_FontSize * 0.2f);
    p_List->AddText(s_Font, p_FontSize, p_At, Col(c_You, p_Alpha), s_You.c_str());
    p_List->AddCircleFilled(s_A, s_R, Col(c_You, p_Alpha));

    if (p_Link == Link::Together)
        p_List->AddRectFilledMultiColor(ImVec2(s_From - s_R * 0.5f, s_Y - s_Thick * 0.5f), ImVec2(s_To + s_R * 0.5f, s_Y + s_Thick * 0.5f), Col(c_You, p_Alpha),
            Col(c_Partner, p_Alpha), Col(c_Partner, p_Alpha), Col(c_You, p_Alpha));
    else if (p_Link == Link::Waiting) {
        const float s_Step = p_FontSize * 0.8f;
        const float s_Shift = static_cast<float>(std::fmod(ImGui::GetTime() * 0.9, 1.0)) * s_Step;

        for (float x = s_From + s_Shift - s_Step; x < s_To; x += s_Step) {
            const float s_X0 = std::max(s_From, x), s_X1 = std::min(s_To, x + s_Step * 0.5f);

            if (s_X1 > s_X0)
                p_List->AddLine(ImVec2(s_X0, s_Y), ImVec2(s_X1, s_Y), Col(c_Gold, p_Alpha), s_Thin * 1.4f);
        }
    }
    else
        p_List->AddLine(ImVec2(s_From, s_Y), ImVec2(s_To, s_Y), Col(p_Link == Link::Apart ? c_Muted : c_Faint, p_Alpha), s_Thin);

    const bool s_There = p_Link == Link::Apart || p_Link == Link::Together;

    if (s_There)
        p_List->AddCircleFilled(s_B, s_R, Col(c_Partner, p_Alpha));
    else
        p_List->AddCircle(s_B, s_R * 0.9f, Col(p_Link == Link::Waiting ? c_Gold : c_Faint, p_Alpha), 0, s_Thin * 1.4f);

    p_List->AddText(s_Font, p_FontSize, ImVec2(s_B.x + s_R + s_Gap, p_At.y), Col(s_There ? c_Partner : c_Muted, p_Alpha), s_Partner.c_str());
    return s_Total;
}

void Dot(const ImVec4& p_Colour, float p_Radius) {
    const ImVec2 s_At = ImGui::GetCursorScreenPos();
    const float s_H = ImGui::GetTextLineHeight();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(s_At.x + p_Radius, s_At.y + s_H * 0.5f), p_Radius, Col(p_Colour));
    ImGui::Dummy(ImVec2(p_Radius * 2.f, s_H));
}

void BeginCard(const char* p_Id, const ImVec4& p_Border, float p_Width, float p_MinHeight) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c_Slate);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(p_Border.x, p_Border.y, p_Border.z, p_Border.w * 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(16.f), S(14.f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, std::max(1.f, S(1.5f)));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.f, p_MinHeight), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::BeginChild(p_Id, ImVec2(p_Width, 0.f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
}

void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void Gap(float p_Pixels) { ImGui::Dummy(ImVec2(0.f, S(p_Pixels))); }
}
