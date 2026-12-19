// ui_theme.cpp — see ui_theme.h.
#include "ui/ui_theme.h"

#include "imgui_internal.h"
#include "implot.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

// Generated from assets/fonts/ChakraPetch-Medium.ttf and
// Silkscreen-Regular.ttf by the makefiles: define kChakraPetchTtf[] and
// kSilkscreenTtf[].
#include "chakra_petch_ttf.h"
#include "silkscreen_ttf.h"

#include <array>
#include <vector>

namespace ui::theme {

namespace {

ImFont* g_mono = nullptr;
float g_dpi_scale = 1.0f;
float g_ui_scale = 1.0f;          // asked for
float g_applied_ui_scale = 1.0f;  // the style is sized for

void LoadFonts() {
    ImFontConfig config;
    // The arrays are static data in the executable: the atlas must not free them.
    config.FontDataOwnedByAtlas = false;
    ImFontAtlas* fonts = ImGui::GetIO().Fonts;
    fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kChakraPetchTtf),
                                static_cast<int>(sizeof(kChakraPetchTtf)), kFontBody, &config);
    // The pixel font: no oversampling, and snapped to whole pixels, so its
    // square pixels stay square.
    ImFontConfig pixel = config;
    pixel.OversampleH = 1;
    pixel.OversampleV = 1;
    pixel.PixelSnapH = true;
    g_mono = fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kSilkscreenTtf),
                                         static_cast<int>(sizeof(kSilkscreenTtf)), kFontBody, &pixel);
}

// Builds the style from ImGui's defaults, so it can be built again for a
// new scale (ScaleAllSizes multiplies what's there).
void ApplyImGuiStyle(float scale) {
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);  // fills the few colors not set below

    style.FontSizeBase = kFontBody;
    style.WindowPadding = ImVec2(12.0f, 10.0f);
    style.FramePadding = ImVec2(8.0f, 4.0f);
    style.CellPadding = ImVec2(6.0f, 4.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    style.IndentSpacing = 16.0f;
    style.ScrollbarSize = 8.0f;
    style.GrabMinSize = 10.0f;
    // Machined: square corners, hard edges.
    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 0.0f;
    style.PopupRounding = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.GrabRounding = 0.0f;
    style.TabRounding = 0.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;
    style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    style.SeparatorTextBorderSize = 1.0f;
    style.SeparatorTextPadding = ImVec2(10.0f, 4.0f);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                  = kText;
    c[ImGuiCol_TextDisabled]          = kTextDim;
    c[ImGuiCol_WindowBg]              = kPanel;
    c[ImGuiCol_ChildBg]               = Rgb(0, 0, 0, 0);
    c[ImGuiCol_PopupBg]               = kInset;
    c[ImGuiCol_Border]                = kFrameHover;
    c[ImGuiCol_BorderShadow]          = Rgb(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]               = kInset;
    c[ImGuiCol_FrameBgHovered]        = kFrame;
    c[ImGuiCol_FrameBgActive]         = kFrameHover;
    c[ImGuiCol_TitleBg]               = kFrame;
    c[ImGuiCol_TitleBgActive]         = kFrameHover;
    c[ImGuiCol_TitleBgCollapsed]      = kFrame;
    c[ImGuiCol_MenuBarBg]             = kFrame;
    c[ImGuiCol_ScrollbarBg]           = Rgb(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]         = kFrameActive;
    c[ImGuiCol_ScrollbarGrabHovered]  = kSteel;
    c[ImGuiCol_ScrollbarGrabActive]   = kAccent;
    c[ImGuiCol_CheckMark]             = kAccent;
    c[ImGuiCol_CheckboxSelectedBg]    = kInset;
    c[ImGuiCol_SliderGrab]            = kSteel;
    c[ImGuiCol_SliderGrabActive]      = kAccent;
    c[ImGuiCol_Button]                = kFrame;
    c[ImGuiCol_ButtonHovered]         = kFrameHover;
    c[ImGuiCol_ButtonActive]          = kFrameActive;
    c[ImGuiCol_Header]                = kFrame;
    c[ImGuiCol_HeaderHovered]         = kFrameHover;
    c[ImGuiCol_HeaderActive]          = kFrameActive;
    c[ImGuiCol_Separator]             = kFrameHover;
    c[ImGuiCol_SeparatorHovered]      = kAccentHover;
    c[ImGuiCol_SeparatorActive]       = kAccent;
    c[ImGuiCol_ResizeGrip]            = Rgb(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered]     = kFrameActive;
    c[ImGuiCol_ResizeGripActive]      = kAccent;
    c[ImGuiCol_InputTextCursor]       = kAccent;
    c[ImGuiCol_Tab]                   = kFrame;
    c[ImGuiCol_TabHovered]            = kFrameHover;
    c[ImGuiCol_TabSelected]           = kPanel;
    c[ImGuiCol_TabSelectedOverline]   = kAccent;
    c[ImGuiCol_TabDimmed]             = kFrame;
    c[ImGuiCol_TabDimmedSelected]     = kPanel;
    c[ImGuiCol_TabDimmedSelectedOverline] = kFrameActive;
    c[ImGuiCol_PlotLines]             = kSteelHover;
    c[ImGuiCol_PlotLinesHovered]      = kAccent;
    c[ImGuiCol_PlotHistogram]         = kSteel;
    c[ImGuiCol_PlotHistogramHovered]  = kAccent;
    c[ImGuiCol_TableHeaderBg]         = kFrame;
    c[ImGuiCol_TableBorderStrong]     = kBevelDark;
    c[ImGuiCol_TableBorderLight]      = kFrameHover;
    c[ImGuiCol_TableRowBg]            = Rgb(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]         = Rgb(255, 255, 255, 8);
    c[ImGuiCol_TextLink]              = kSteelHover;
    c[ImGuiCol_TextSelectedBg]        = Rgb(242, 163, 43, 70);
    c[ImGuiCol_TreeLines]             = kFrameHover;
    c[ImGuiCol_DragDropTarget]        = kAccent;
    c[ImGuiCol_NavCursor]             = kAccent;
    c[ImGuiCol_NavWindowingHighlight] = kAccent;
    c[ImGuiCol_NavWindowingDimBg]     = Rgb(0, 0, 0, 90);
    c[ImGuiCol_ModalWindowDimBg]      = Rgb(0, 0, 0, 140);

    // Sizes above are in unscaled pixels; scale them (and the fonts) once.
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui::GetStyle() = style;
}

void ApplyImPlotStyle() {
    ImPlotStyle& style = ImPlot::GetStyle();
    ImPlot::StyleColorsDark(&style);
    style.PlotPadding = ImVec2(8.0f, 8.0f);
    style.LegendPadding = ImVec2(8.0f, 6.0f);
    style.MinorAlpha = 0.4f;

    ImVec4* c = style.Colors;
    c[ImPlotCol_FrameBg]      = Rgb(0, 0, 0, 0);
    c[ImPlotCol_PlotBg]       = kInset;
    c[ImPlotCol_PlotBorder]   = kBevelDark;
    c[ImPlotCol_LegendBg]     = Rgb(22, 25, 29, 230);
    c[ImPlotCol_LegendBorder] = kFrameHover;
    c[ImPlotCol_LegendText]   = kText;
    c[ImPlotCol_TitleText]    = kText;
    c[ImPlotCol_InlayText]    = kText;
    c[ImPlotCol_AxisText]     = kTextDim;
    c[ImPlotCol_AxisGrid]     = Rgb(54, 60, 69, 200);
    c[ImPlotCol_AxisTick]     = kFrameHover;
    c[ImPlotCol_Selection]    = kAccent;
    c[ImPlotCol_Crosshairs]   = kTextDim;

    // Series without a semantic color cycle through the palette's accents.
    static const ImVec4 kIndustrialColormap[] = {kAccent, kSteelHover, kGood, kWarn, kTeal, kPlum, kTextDim};
    style.Colormap = ImPlot::AddColormap("Industrial", kIndustrialColormap,
                                         static_cast<int>(sizeof(kIndustrialColormap) / sizeof(kIndustrialColormap[0])));
}

// What a label shows: the text before any "##" (which, as in ImGui, only
// goes into its ID).
std::string Shown(const char* text) {
    return std::string(text, ImGui::FindRenderedTextEnd(text));
}

// `text` in capitals, for the stencilled headings.
std::string Upper(const char* text) {
    std::string s(text);
    for (char& ch : s)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}

// The heading's look, over the item just laid out at `min`..`max` (`width`
// across): the amber block, the capitals, and the ticked rule; `chevron` 0
// for none, else +1 open / -1 closed.
void DrawHeading(ImVec2 min, float width, float text_h, const std::string& text, int chevron, bool hovered) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float block_w = std::max(3.0f, text_h * 0.22f);
    draw->AddRectFilled(ImVec2(min.x, min.y + 1.0f), ImVec2(min.x + block_w, min.y + text_h - 1.0f), U32(kAccent));
    float x = min.x + block_w + text_h * 0.4f;
    if (chevron != 0) {
        const float s = text_h * 0.22f;
        const ImVec2 c(x + s, min.y + text_h * 0.5f);
        const ImU32 color = U32(hovered ? kAccent : kTextDim);
        if (chevron > 0)
            draw->AddTriangleFilled(ImVec2(c.x - s, c.y - s * 0.6f), ImVec2(c.x + s, c.y - s * 0.6f),
                                    ImVec2(c.x, c.y + s * 0.8f), color);
        else
            draw->AddTriangleFilled(ImVec2(c.x - s * 0.6f, c.y - s), ImVec2(c.x + s * 0.8f, c.y),
                                    ImVec2(c.x - s * 0.6f, c.y + s), color);
        x += s * 2.0f + text_h * 0.3f;
    }
    PushMono(kFontTitle * 0.8f);
    const float th = ImGui::GetTextLineHeight();
    draw->AddText(ImVec2(x, min.y + (text_h - th) * 0.5f), U32(hovered ? kAccentHover : kText), text.c_str());
    PopMono();
    // The rule, with a tick every so often.
    const float y = min.y + text_h + 3.0f;
    const ImU32 rule = U32(kFrameHover);
    draw->AddLine(ImVec2(min.x, y), ImVec2(min.x + width, y), rule, 1.0f);
    const float step = text_h * 0.6f;
    for (float t = min.x + width; t > min.x + width * 0.55f; t -= step)
        draw->AddLine(ImVec2(t, y), ImVec2(t, y + 3.0f), rule, 1.0f);
    draw->AddLine(ImVec2(min.x, y), ImVec2(min.x + std::min(text_h * 2.5f, width), y), U32(kAccent), 2.0f);
}

}  // namespace

void ApplyTheme(float dpi_scale, float ui_scale) {
    g_dpi_scale = dpi_scale;
    g_ui_scale = g_applied_ui_scale = ui_scale;
    LoadFonts();
    ApplyImGuiStyle(dpi_scale * ui_scale);
    ApplyImPlotStyle();
}

float UiScale() {
    return g_ui_scale;
}

void SetUiScale(float ui_scale) {
    g_ui_scale = ui_scale;
}

void ApplyPendingUiScale() {
    if (g_ui_scale == g_applied_ui_scale)
        return;
    g_applied_ui_scale = g_ui_scale;
    ApplyImGuiStyle(g_dpi_scale * g_ui_scale);
}

void PushMono(float size) {
    // The nearest multiple of 8 px, Silkscreen's design size (at least 8).
    const float snapped = std::max(8.0f, std::round(size / 8.0f) * 8.0f);
    ImGui::PushFont(g_mono, size < 13.0f && size > 12.0f ? 16.0f : snapped);
}

void PopMono() {
    ImGui::PopFont();
}

// ---------------------------------------------------------------------------
// Styled widgets
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Pixel art
// ---------------------------------------------------------------------------

float PixelScale() {
    return std::max(1.0f, std::round(ImGui::GetFrameHeight() / 12.0f));
}

float IconScale() {
    return std::max(1.0f, std::round(ImGui::GetFrameHeight() / 24.0f));
}

namespace {

// How a frame looks: its fill, the lit top / left bevel and the shaded
// bottom / right one, how many art pixels its corners are cut by, and an
// accent strip along its bottom or rivets in its corners.
struct FrameLook {
    ImVec4 fill;
    ImVec4 light;
    ImVec4 dark;
    int chamfer = 1;
    bool accent = false;
    bool rivets = false;
};

FrameLook LookOf(Frame frame) {
    switch (frame) {
    case Frame::Button:        return {kFrame, kBevelLight, Rgb(30, 34, 39)};
    case Frame::ButtonHover:   return {kFrameHover, Rgb(98, 108, 122), Rgb(34, 38, 44)};
    case Frame::ButtonDown:    return {Rgb(35, 39, 45), Rgb(24, 27, 31), kBevelLight};
    case Frame::Selected:      return {Rgb(58, 70, 84), Rgb(110, 140, 170), Rgb(40, 50, 62), 1, true};
    case Frame::SelectedHover: return {Rgb(68, 82, 98), Rgb(130, 160, 190), Rgb(40, 50, 62), 1, true};
    case Frame::Primary:       return {kAccent, kAccentHover, Rgb(150, 96, 14)};
    case Frame::PrimaryHover:  return {kAccentHover, Rgb(255, 214, 140), kAccentActive};
    case Frame::PrimaryDown:   return {kAccentActive, Rgb(150, 96, 14), kAccent};
    case Frame::Danger:        return {kBad, Rgb(250, 120, 96), Rgb(150, 40, 24)};
    case Frame::DangerHover:   return {kBadHover, Rgb(255, 150, 128), kBadActive};
    case Frame::DangerDown:    return {kBadActive, Rgb(150, 40, 24), kBad};
    case Frame::Disabled:      return {Rgb(34, 38, 43), Rgb(40, 44, 50), Rgb(28, 31, 35)};
    case Frame::Panel:         return {kPanel, kBevelLight, Rgb(20, 22, 26), 2, false, true};
    case Frame::Inset:         return {kInset, Rgb(14, 16, 19), Rgb(40, 45, 52)};
    case Frame::Card:          return {Rgb(36, 40, 46), kBevelLight, Rgb(24, 27, 31)};
    case Frame::CardHover:     return {Rgb(44, 50, 58), Rgb(98, 108, 122), Rgb(24, 27, 31)};
    case Frame::CardSelected:  return {Rgb(44, 50, 58), kAccentHover, kAccentActive};
    case Frame::Header:        return {kFrame, kBevelLight, Rgb(24, 27, 31), 0};
    }
    return {kFrame, kBevelLight, kBevelDark};
}

// `min`..`max` with its corners cut `chamfer` art pixels (`s` screen
// pixels each) in, filled with `color`.
void ChamferedRect(ImDrawList* draw, ImVec2 min, ImVec2 max, int chamfer, float s, ImU32 color) {
    if (max.x <= min.x || max.y <= min.y)
        return;
    for (int i = 0; i <= chamfer; ++i) {
        const float in = static_cast<float>(chamfer - i) * s;
        const float down = static_cast<float>(i) * s;
        draw->AddRectFilled(ImVec2(min.x + in, min.y + down), ImVec2(max.x - in, max.y - down), color);
    }
}

}  // namespace

void DrawFrame(ImDrawList* draw, ImVec2 min, ImVec2 max, Frame frame, float alpha) {
    const FrameLook look = LookOf(frame);
    const float s = PixelScale();
    const ImVec2 a(std::floor(min.x), std::floor(min.y));
    const ImVec2 b(std::floor(max.x), std::floor(max.y));
    const int c = look.chamfer;
    // The outline, the shaded bevel showing at the bottom and right, the lit
    // one at the top and left, then the fill.
    ChamferedRect(draw, a, b, c, s, U32(kBevelDark, alpha));
    ChamferedRect(draw, ImVec2(a.x + s, a.y + s), ImVec2(b.x - s, b.y - s), c, s, U32(look.dark, alpha));
    ChamferedRect(draw, ImVec2(a.x + s, a.y + s), ImVec2(b.x - s * 2.0f, b.y - s * 2.0f), c, s,
                  U32(look.light, alpha));
    ChamferedRect(draw, ImVec2(a.x + s * 2.0f, a.y + s * 2.0f), ImVec2(b.x - s * 2.0f, b.y - s * 2.0f), c, s,
                  U32(look.fill, alpha));
    if (look.accent)
        draw->AddRectFilled(ImVec2(a.x + s * 2.0f, b.y - s * 3.0f), ImVec2(b.x - s * 2.0f, b.y - s * 2.0f),
                            U32(kAccent, alpha));
    if (look.rivets && b.x - a.x > s * 12.0f && b.y - a.y > s * 12.0f)
        for (const ImVec2 p : {ImVec2(a.x + s * 3.0f, a.y + s * 3.0f), ImVec2(b.x - s * 5.0f, a.y + s * 3.0f),
                               ImVec2(a.x + s * 3.0f, b.y - s * 5.0f), ImVec2(b.x - s * 5.0f, b.y - s * 5.0f)}) {
            draw->AddRectFilled(p, ImVec2(p.x + s, p.y + s), U32(Rgb(98, 108, 122), alpha));
            draw->AddRectFilled(ImVec2(p.x + s, p.y + s), ImVec2(p.x + s * 2.0f, p.y + s * 2.0f), U32(kBevelDark, alpha));
        }
}

namespace {

// The icons, one character per art pixel (see PaletteColor).
constexpr std::array<std::array<const char*, 16>, 10> kIcons = {{
    // Map: stars joined, the one here amber.
    {{"................", "..........kk....", ".........kTTk...", ".........kTtk...", "..kk......kk....",
      ".kTTk....k......", ".kttk...k.......", "..kk.k.k........", "......kkk.......", "......kAak......",
      ".....kAaadk.....", "......kaak..kk..", ".......kk..kTTk.", "...........kttk.", "............kk..",
      "................"}},
    // Shop: a coin.
    {{"................", ".....kkkkkk.....", "....kAAAAaak....", "...kAAkkkkadk...", "..kAAk.aa.kadk..",
      "..kAak.aa..kdk..", "..kAak.aa..kdk..", "..kaak.aa..kdk..", "..kaak.aa..kdk..", "..kaak.aa..kdk..",
      "..kaadk...kddk..", "...kaddkkkkdk...", "....kaddddddk...", ".....kkkkkk.....", "................",
      "................"}},
    // Encyclopedia: a book.
    {{"................", "..kkkkkkkkkkk...", "..kssssssssSk...", "..kskwwwwwksk...", "..kskkkkkkksk...",
      "..kskwwwwksSk...", "..kskkkkkkksk...", "..ksssssssssk...", "..ksssaaassSk...", "..ksssaaasssk...",
      "..kssssssssSk...", "..kkkkkkkkkkkk..", "..kwwwwwwwwwwk..", "...kkkkkkkkkkk..", "................",
      "................"}},
    // Blueprints: a blue sheet with a plan on it.
    {{"................", ".kkkkkkkkkkkk...", ".kbbbbbbbbbBkk..", ".kbBBBBBbbbbBkk.", ".kbBbbbBbbbbbbk.",
      ".kbBbbbBBBBBbbk.", ".kbBbbbbbbbBbbk.", ".kbBBBBBbbbBbbk.", ".kbbbbbBbbbBbbk.", ".kbbbbbBBBBBbbk.",
      ".kbbbbbbbbbbbbk.", ".kbbwwbbbbbbbbk.", ".kbbbbbbbbbbbbk.", ".kkkkkkkkkkkkkk.", "................",
      "................"}},
    // Keys: a keyboard.
    {{"................", "................", ".kkkkkkkkkkkkkk.", ".khhhhhhhhhhhhk.", ".khkkhkkhkkhkhk.",
      ".khhhhhhhhhhhhk.", ".khkkhkkhkkhkhk.", ".khhhhhhhhhhhhk.", ".khhkkkkkkkhhhk.", ".khhhhhhhhhhhhk.",
      ".kkkkkkkkkkkkkk.", ".kaaaaaaaaaaaak.", "..kkkkkkkkkkkk..", "................", "................",
      "................"}},
    // Menu: three bars.
    {{"................", "................", "................", "..kkkkkkkkkkkk..", "..kwwwwwwwwwwk..",
      "..kkkkkkkkkkkk..", "................", "..kkkkkkkkkkkk..", "..kwwwwwwwwwwk..", "..kkkkkkkkkkkk..",
      "................", "..kkkkkkkkkkkk..", "..kwwwwwwwwwwk..", "..kkkkkkkkkkkk..", "................",
      "................"}},
    // Ship: a hull seen from above, an engine glowing at the stern.
    {{"................", "................", ".......kk.......", "......kwwk......", ".....kwssgk.....",
      ".....kwtTgk.....", "....kwsttsgk....", "...kwssssssgk...", "..kwsskkkkssgk..", "..kgsk....ksgk..",
      "..kkk.kaak.kkk..", "......kaAk......", ".......kk.......", "................", "................",
      "................"}},
    // Plus: green.
    {{"................", "................", "......kkkk......", "......kGGk......", "......kGGk......",
      "......kGGk......", "..kkkkkGGkkkkk..", "..kGGGGGGGGGGk..", "..kGGGGGGGGGGk..", "..kkkkkGGkkkkk..",
      "......kGGk......", "......kGGk......", "......kGGk......", "......kkkk......", "................",
      "................"}},
    // Coin: the currency.
    {{"................", "......kkkk......", "....kkAAAakk....", "...kAAaaaaadk...", "...kAakkkkadk...",
      "..kAak.ww.kadk..", "..kAak.wa.kadk..", "..kaak.wa.kadk..", "..kaak.aa.kddk..", "...kadkkkkddk...",
      "...kaddddddk....", "....kkddddkk....", "......kkkk......", "................", "................",
      "................"}},
    // Crate: deliveries, a braced crate.
    {{"................", "................", "..kkkkkkkkkkkk..", "..kAAAAAAAAAAk..", "..kAkkkkkkkkdk..",
      "..kAkaaaakAkdk..", "..kAkaaakAkkdk..", "..kAkaakAkakdk..", "..kAkakAkaakdk..", "..kAkkAkaaakdk..",
      "..kAkAkaaaakdk..", "..kAkkkkkkkkdk..", "..kAdddddddddk..", "..kkkkkkkkkkkk..", "................",
      "................"}},
}};

// What an icon's character paints; false for none ('.').
bool PaletteColor(char ch, ImVec4& out) {
    switch (ch) {
    case 'k': out = kBevelDark; return true;
    case 'a': out = kAccent; return true;
    case 'A': out = kAccentHover; return true;
    case 'd': out = kAccentActive; return true;
    case 's': out = kSteel; return true;
    case 'S': out = Rgb(140, 170, 200); return true;
    case 't': out = kTeal; return true;
    case 'T': out = Rgb(140, 220, 228); return true;
    case 'w': out = kText; return true;
    case 'g': out = kTextDim; return true;
    case 'G': out = kGood; return true;
    case 'r': out = kBad; return true;
    case 'h': out = kFrameActive; return true;
    case 'b': out = Rgb(60, 110, 170); return true;
    case 'B': out = Rgb(110, 160, 220); return true;
    default:  return false;
    }
}

}  // namespace

void DrawPixelIcon(ImDrawList* draw, ImVec2 min, PixelIcon icon, float scale, float alpha) {
    const auto& rows = kIcons[static_cast<std::size_t>(icon)];
    const ImVec2 o(std::floor(min.x), std::floor(min.y));
    for (int y = 0; y < 16; ++y) {
        const char* row = rows[static_cast<std::size_t>(y)];
        // One rectangle per run of the same character.
        for (int x = 0; x < 16;) {
            int end = x + 1;
            while (end < 16 && row[end] == row[x])
                ++end;
            ImVec4 color;
            if (PaletteColor(row[x], color))
                draw->AddRectFilled(ImVec2(o.x + static_cast<float>(x) * scale, o.y + static_cast<float>(y) * scale),
                                    ImVec2(o.x + static_cast<float>(end) * scale,
                                           o.y + static_cast<float>(y + 1) * scale),
                                    U32(color, alpha));
            x = end;
        }
    }
}

// ---------------------------------------------------------------------------
// Styled widgets
// ---------------------------------------------------------------------------

namespace {

// The frame for a button of `kind` as it stands.
Frame ButtonFrame(ButtonKind kind, bool disabled, bool hovered, bool held) {
    if (disabled)
        return Frame::Disabled;
    switch (kind) {
    case ButtonKind::Normal:   return held ? Frame::ButtonDown : hovered ? Frame::ButtonHover : Frame::Button;
    case ButtonKind::Selected: return held ? Frame::ButtonDown : hovered ? Frame::SelectedHover : Frame::Selected;
    case ButtonKind::Primary:  return held ? Frame::PrimaryDown : hovered ? Frame::PrimaryHover : Frame::Primary;
    case ButtonKind::Danger:   return held ? Frame::DangerDown : hovered ? Frame::DangerHover : Frame::Danger;
    }
    return Frame::Button;
}

ImVec4 ButtonText(ButtonKind kind, bool disabled) {
    if (disabled)
        return Rgb(110, 117, 127);
    switch (kind) {
    case ButtonKind::Normal:   return kText;
    case ButtonKind::Selected: return kTileGlyph;
    case ButtonKind::Primary:
    case ButtonKind::Danger:   return kAccentText;
    }
    return kText;
}

// A button: `label` (and `icon` before it, if any) in a pixel frame. With
// ImGui::ButtonEx's layout, so it lines up with text beside it. With
// `align_baseline` (ImGuiButtonFlags_AlignTextBaseLine), a button shorter
// than a frame moves down to the line's text baseline, as ImGui::SmallButton
// does, so it sits centered in a table row of framed text.
bool FramedButton(const char* label, ImVec2 size_arg, ButtonKind kind, const PixelIcon* icon,
                  std::optional<ImGuiDir> arrow = std::nullopt, bool clickable = true,
                  bool align_baseline = false) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems)
        return false;
    const ImGuiContext& g = *GImGui;
    const ImGuiStyle& style = g.Style;
    const ImGuiID id = window->GetID(label);
    const char* label_end = ImGui::FindRenderedTextEnd(label);
    const ImVec2 text = ImGui::CalcTextSize(label, label_end, false);
    const float icon_scale = IconScale();
    const float icon_w = icon ? 16.0f * icon_scale : 0.0f;
    const float gap = icon && text.x > 0.0f ? style.ItemInnerSpacing.x : 0.0f;
    const float content_w = arrow ? g.FontSize : icon_w + gap + text.x;
    const float content_h = std::max(icon ? 16.0f * icon_scale : 0.0f, text.y);
    ImVec2 pos = window->DC.CursorPos;
    if (align_baseline && style.FramePadding.y < window->DC.CurrLineTextBaseOffset)
        pos.y += window->DC.CurrLineTextBaseOffset - style.FramePadding.y;
    const ImVec2 size = ImGui::CalcItemSize(size_arg, content_w + style.FramePadding.x * 2.0f,
                                            std::max(content_h, text.y) + style.FramePadding.y * 2.0f);
    const ImRect bb(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    ImGui::ItemSize(size, style.FramePadding.y);
    if (!ImGui::ItemAdd(bb, id))
        return false;
    bool hovered = false;
    bool held = false;
    bool pressed = false;
    if (clickable)
        pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
    else
        hovered = ImGui::ItemHoverable(bb, id, g.CurrentItemFlags);
    const bool disabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    // The disabled frame and text already look disabled: undo ImGui's
    // fading of them on top.
    const float alpha = disabled && style.DisabledAlpha > 0.0f ? std::min(1.0f, style.Alpha / style.DisabledAlpha)
                                                               : style.Alpha;
    ImDrawList* draw = window->DrawList;
    DrawFrame(draw, bb.Min, bb.Max, ButtonFrame(kind, disabled, hovered, held && hovered), alpha);
    ImGui::RenderNavCursor(bb, id);
    // Pressed, the label sinks a pixel.
    const float sink = held && hovered ? std::floor(PixelScale() * 0.5f) : 0.0f;
    const ImU32 ink = U32(ButtonText(kind, disabled), alpha);
    const float cx = std::floor(bb.Min.x + (size.x - content_w) * 0.5f);
    const float cy = bb.Min.y + size.y * 0.5f + sink;
    if (arrow) {
        ImGui::RenderArrow(draw, ImVec2(cx, std::floor(cy - g.FontSize * 0.5f)), ink, *arrow, 1.0f);
        return pressed;
    }
    float x = std::max(bb.Min.x + style.FramePadding.x, cx);
    if (icon) {
        DrawPixelIcon(draw, ImVec2(x, std::floor(cy - 8.0f * icon_scale)), *icon, icon_scale,
                      disabled ? alpha * 0.5f : alpha);
        x += icon_w + gap;
    }
    if (text.x > 0.0f) {
        const ImVec2 tmin(x, std::floor(cy - text.y * 0.5f));
        const ImRect clip(bb.Min.x + PixelScale() * 2.0f, bb.Min.y, bb.Max.x - PixelScale() * 2.0f, bb.Max.y);
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        ImGui::RenderTextClipped(tmin, ImVec2(clip.Max.x, tmin.y + text.y), label, label_end, &text, ImVec2(0.0f, 0.0f),
                                 &clip);
        ImGui::PopStyleColor();
    }
    return pressed;
}

}  // namespace

bool Button(const char* label, ImVec2 size, ButtonKind kind) {
    return FramedButton(label, size, kind, nullptr);
}

bool IconButton(PixelIcon icon, const char* label, ImVec2 size, ButtonKind kind) {
    return FramedButton(label, size, kind, &icon);
}

void IconHoverButton(PixelIcon icon, const char* label, ButtonKind kind) {
    FramedButton(label, ImVec2(0.0f, 0.0f), kind, &icon, std::nullopt, false);
}

bool SmallButton(const char* label) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0.0f));
    const bool pressed = FramedButton(label, ImVec2(0.0f, 0.0f), ButtonKind::Normal, nullptr, std::nullopt, true,
                                      /*align_baseline=*/true);
    ImGui::PopStyleVar();
    return pressed;
}

bool ArrowButton(const char* str_id, ImGuiDir dir) {
    const float h = ImGui::GetFrameHeight();
    return FramedButton(str_id, ImVec2(h, h), ButtonKind::Normal, nullptr, dir);
}

bool PrimaryButton(const char* label, ImVec2 size) {
    return FramedButton(label, size, ButtonKind::Primary, nullptr);
}

bool DangerButton(const char* label, ImVec2 size) {
    const bool pressed = FramedButton(label, size, ButtonKind::Danger, nullptr);
    if (ImGui::IsItemHovered()) {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const float s = PixelScale();
        DrawHazardStripes(ImGui::GetWindowDrawList(), ImVec2(min.x + s * 2.0f, max.y - s * 4.0f),
                          ImVec2(max.x - s * 2.0f, max.y - s * 2.0f), kAccentText, 0.6f);
    }
    return pressed;
}

bool DangerSmallButton(const char* label) {
    ImGui::PushStyleColor(ImGuiCol_Button, Rgb(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Rgb(224, 69, 44, 50));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Rgb(224, 69, 44, 90));
    ImGui::PushStyleColor(ImGuiCol_Border, Rgb(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, kBad);
    const bool pressed = ImGui::SmallButton(label);
    ImGui::PopStyleColor(5);
    return pressed;
}

bool SegmentedButton(const char* label, bool selected, ImVec2 size) {
    return FramedButton(label, size, selected ? ButtonKind::Selected : ButtonKind::Normal, nullptr);
}

void ProgressBar(float fraction, ImVec2 size_arg, const char* overlay) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems)
        return;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 pos = window->DC.CursorPos;
    const ImVec2 size = ImGui::CalcItemSize(size_arg, ImGui::CalcItemWidth(), ImGui::GetFrameHeight());
    const ImRect bb(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    ImGui::ItemSize(size, style.FramePadding.y);
    if (!ImGui::ItemAdd(bb, 0))
        return;
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    const float alpha = style.Alpha;
    ImDrawList* draw = window->DrawList;
    DrawFrame(draw, bb.Min, bb.Max, Frame::Inset, alpha);
    // Segments: each 4 art pixels wide with one between, as many as fit.
    const float s = PixelScale();
    const float x0 = std::floor(bb.Min.x) + s * 3.0f;
    const float x1 = std::floor(bb.Max.x) - s * 3.0f;
    const float y0 = std::floor(bb.Min.y) + s * 3.0f;
    const float y1 = std::floor(bb.Max.y) - s * 3.0f;
    const int count = std::max(1, static_cast<int>((x1 - x0 + s) / (s * 5.0f)));
    const float step = (x1 - x0 + s) / static_cast<float>(count);
    const bool full = fraction >= 1.0f;
    const ImVec4 on = full ? kGood : kSteel;
    const ImVec4 on_top = full ? Rgb(140, 210, 150) : kSteelHover;
    for (int i = 0; i < count; ++i) {
        const float a = std::floor(x0 + step * static_cast<float>(i));
        const float b = std::floor(x0 + step * static_cast<float>(i + 1)) - s;
        // How much of this segment is filled: whole, part, or none.
        const float lit = std::clamp(fraction * static_cast<float>(count) - static_cast<float>(i), 0.0f, 1.0f);
        draw->AddRectFilled(ImVec2(a, y0), ImVec2(b, y1), U32(Rgb(30, 34, 39), alpha));
        if (lit > 0.0f) {
            const float e = lit >= 1.0f ? b : std::floor(a + (b - a) * lit);
            draw->AddRectFilled(ImVec2(a, y0), ImVec2(e, y1), U32(on, alpha));
            draw->AddRectFilled(ImVec2(a, y0), ImVec2(e, y0 + s), U32(on_top, alpha));
        }
    }
    char percent[16];
    if (!overlay) {
        std::snprintf(percent, sizeof percent, "%d%%", static_cast<int>(fraction * 100.0f + 0.01f));
        overlay = percent;
    }
    const ImVec2 ts = ImGui::CalcTextSize(overlay);
    DrawHaloText(draw, ImVec2(std::floor(bb.Max.x - ts.x - s * 5.0f), std::floor(bb.Min.y + (size.y - ts.y) * 0.5f)),
                 U32(kText, alpha), U32(kBevelDark, alpha), overlay);
}

void SubHeading(const char* text) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems)
        return;
    const ImGuiStyle& style = ImGui::GetStyle();
    const char* end = ImGui::FindRenderedTextEnd(text);
    const ImVec2 ts = ImGui::CalcTextSize(text, end);
    const float s = PixelScale();
    const ImVec2 pos = window->DC.CursorPos;
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = ts.y + style.SeparatorTextPadding.y * 2.0f;
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* draw = window->DrawList;
    const float alpha = style.Alpha;
    const float cy = std::floor(pos.y + h * 0.5f);
    draw->AddRectFilled(ImVec2(pos.x, cy - s), ImVec2(pos.x + s * 2.0f, cy + s), U32(kAccent, alpha));
    const float tx = pos.x + s * 2.0f + style.ItemInnerSpacing.x;
    draw->AddText(ImVec2(tx, std::floor(pos.y + style.SeparatorTextPadding.y)), U32(kText, alpha), text, end);
    // The dashed rule.
    const float rule_x = tx + ts.x + style.ItemInnerSpacing.x;
    for (float x = rule_x; x < pos.x + w; x += s * 4.0f)
        draw->AddRectFilled(ImVec2(std::floor(x), cy), ImVec2(std::min(pos.x + w, std::floor(x) + s * 3.0f), cy + s),
                            U32(kFrameHover, alpha));
}

void DecorateWindow() {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImGuiContext& g = *GImGui;
    const ImGuiStyle& style = g.Style;
    ImDrawList* draw = window->DrawList;
    const ImRect rect = window->Rect();
    draw->PushClipRect(rect.Min, rect.Max, false);
    DrawFrame(draw, rect.Min, rect.Max, Frame::Panel, style.Alpha);
    if (!(window->Flags & ImGuiWindowFlags_NoTitleBar)) {
        const ImRect title = window->TitleBarRect();
        const float s = PixelScale();
        const ImVec2 hmin(rect.Min.x + s * 2.0f, rect.Min.y + s * 2.0f);
        const ImVec2 hmax(rect.Max.x - s * 2.0f, title.Max.y);
        DrawFrame(draw, hmin, hmax, Frame::Header, style.Alpha);
        draw->AddRectFilled(ImVec2(hmin.x + s * 2.0f, hmin.y + s * 3.0f), ImVec2(hmin.x + s * 4.0f, hmax.y - s * 3.0f),
                            U32(kAccent, style.Alpha));
        // The title, in the pixel font, in capitals.
        const char* name_start = window->Name;
        std::string name(name_start, ImGui::FindRenderedTextEnd(name_start));
        for (char& ch : name)
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        PushMono(kFontBody);
        const ImVec2 ts = ImGui::CalcTextSize(name.c_str());
        draw->AddText(ImVec2(std::floor(hmin.x + s * 4.0f + style.ItemInnerSpacing.x * 1.5f),
                             std::floor((hmin.y + hmax.y - ts.y) * 0.5f)),
                      U32(kText, style.Alpha), name.c_str());
        PopMono();
        // ImGui's close button is under here, and still takes the click:
        // a pixel cross over it.
        if (window->HasCloseButton) {
            const float sz = g.FontSize;
            const ImVec2 bmin(title.Max.x - style.FramePadding.x - sz, title.Min.y + style.FramePadding.y);
            const ImVec2 bmax(bmin.x + sz, bmin.y + sz);
            const bool hovered = ImGui::IsMouseHoveringRect(bmin, bmax) && g.HoveredWindow == window;
            if (hovered)
                DrawFrame(draw, ImVec2(bmin.x - s, bmin.y - s), ImVec2(bmax.x + s, bmax.y + s), Frame::ButtonHover,
                          style.Alpha);
            const ImU32 ink = U32(hovered ? kAccent : kTextDim, style.Alpha);
            // An X of art pixels, 5 across, centered.
            const ImVec2 c(std::floor((bmin.x + bmax.x) * 0.5f), std::floor((bmin.y + bmax.y) * 0.5f));
            for (int i = -2; i <= 2; ++i) {
                const float d = static_cast<float>(i) * s;
                draw->AddRectFilled(ImVec2(c.x + d - s * 0.5f, c.y + d - s * 0.5f),
                                    ImVec2(c.x + d + s * 0.5f, c.y + d + s * 0.5f), ink);
                draw->AddRectFilled(ImVec2(c.x + d - s * 0.5f, c.y - d - s * 0.5f),
                                    ImVec2(c.x + d + s * 0.5f, c.y - d + s * 0.5f), ink);
            }
        }
    }
    draw->PopClipRect();
}

namespace {

// The frames of the framed children open now, innermost last.
std::vector<Frame> g_framed_children;

}  // namespace

bool BeginFramedChild(const char* id, ImVec2 size, ImGuiChildFlags child_flags, ImGuiWindowFlags window_flags,
                      Frame frame) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(0, 0, 0, 0));
    const bool visible =
        ImGui::BeginChild(id, size, child_flags & ~ImGuiChildFlags_Borders, window_flags);
    ImGui::PopStyleColor();
    // Its contents go in front of the frame, drawn once its size is known.
    ImGui::GetWindowDrawList()->ChannelsSplit(2);
    ImGui::GetWindowDrawList()->ChannelsSetCurrent(1);
    g_framed_children.push_back(frame);
    return visible;
}

void EndFramedChild() {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->ChannelsSetCurrent(0);
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    draw->PushClipRect(min, ImVec2(min.x + size.x, min.y + size.y), false);
    DrawFrame(draw, min, ImVec2(min.x + size.x, min.y + size.y), g_framed_children.back(), ImGui::GetStyle().Alpha);
    draw->PopClipRect();
    draw->ChannelsMerge();
    g_framed_children.pop_back();
    ImGui::EndChild();
}

void KeyCap(const char* key) {
    PushMono(kFontSmall);
    const ImVec2 ts = ImGui::CalcTextSize(key);
    PopMono();
    const float h = ImGui::GetTextLineHeight();
    const float pad_x = h * 0.3f;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + std::max(ts.x + 2.0f * pad_x, h), min.y + h);
    ImGui::Dummy(ImVec2(max.x - min.x, h));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, U32(kFrame));
    draw->AddLine(min, ImVec2(max.x, min.y), U32(kBevelLight));
    draw->AddLine(ImVec2(min.x, max.y - 1.0f), ImVec2(max.x, max.y - 1.0f), U32(kAccent), 1.0f);
    PushMono(kFontSmall);
    draw->AddText(ImVec2((min.x + max.x - ts.x) * 0.5f, min.y + (h - ts.y) * 0.5f), U32(kAccent), key);
    PopMono();
}

bool CloseButton(const char* str_id) {
    const float s = ImGui::GetTextLineHeight();
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(str_id, ImVec2(s, s));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (hovered)
        draw->AddRectFilled(min, ImVec2(min.x + s, min.y + s), U32(ImGui::IsItemActive() ? kFrameActive : kFrameHover));
    const ImU32 color = U32(hovered ? kAccent : kTextDim);
    const float a = s * 0.28f;
    const float b = s * 0.72f;
    draw->AddLine(ImVec2(min.x + a, min.y + a), ImVec2(min.x + b, min.y + b), color, 2.0f);
    draw->AddLine(ImVec2(min.x + b, min.y + a), ImVec2(min.x + a, min.y + b), color, 2.0f);
    return pressed;
}

void HelpMarker(const char* text) {
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void SectionHeading(const char* text) {
    ImGui::Spacing();
    const float width = ImGui::GetContentRegionAvail().x;
    const float h = ImGui::GetFrameHeight();
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, h));
    DrawHeading(min, width, h, Upper(Shown(text).c_str()), 0, false);
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
}

bool CollapsingSection(const char* text, bool default_open) {
    // The ID is the whole label, "##" part included; the heading shows
    // only what comes before it.
    ImGui::Spacing();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetID(text);
    bool open = storage->GetBool(id, default_open);
    const float width = ImGui::GetContentRegionAvail().x;
    const float h = ImGui::GetFrameHeight();
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::PushID(text);
    if (ImGui::InvisibleButton("##section", ImVec2(width, h))) {
        open = !open;
        storage->SetBool(id, open);
    }
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    DrawHeading(min, width, h, Upper(Shown(text).c_str()), open ? 1 : -1, hovered);
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    return open;
}

void DrawPlatePanel(ImDrawList* draw, ImVec2 min, ImVec2 max) {
    DrawFrame(draw, min, max, Frame::Panel, ImGui::GetStyle().Alpha);
}

void DrawHazardStripes(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec4 color, float alpha) {
    const float h = max.y - min.y;
    const float w = std::max(4.0f, h * 0.9f);  // one stripe's width along x
    const ImU32 fill = U32(color, alpha);
    draw->PushClipRect(min, max, true);
    for (float x = min.x - h; x < max.x; x += w * 2.0f)
        draw->AddQuadFilled(ImVec2(x, max.y), ImVec2(x + h, min.y), ImVec2(x + h + w, min.y), ImVec2(x + w, max.y),
                            fill);
    draw->PopClipRect();
}

void DrawHaloText(ImDrawList* draw, ImVec2 pos, ImU32 color, ImU32 halo, const char* text) {
    constexpr float kOffsets[][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    for (const auto& o : kOffsets)
        draw->AddText(ImVec2(pos.x + o[0], pos.y + o[1]), halo, text);
    draw->AddText(pos, color, text);
}

namespace {

// A number in [0, 1) from `i` and `salt`, the same every frame: where a
// star is and how it twinkles.
float StarHash(std::uint32_t i, std::uint32_t salt) {
    std::uint32_t x = i * 0x9E3779B1u ^ salt * 0x85EBCA77u;
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 12;
    x *= 0x297A2D39u;
    x ^= x >> 15;
    return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

}  // namespace

void DrawStarfield(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec2 pan, float alpha, bool animate, float angle) {
    const float w = max.x - min.x;
    const float h = max.y - min.y;
    if (w <= 0.0f || h <= 0.0f || alpha <= 0.0f)
        return;
    struct Layer {
        float per_star;  // square pixels of sky per star
        float drift;     // pixels per second, leftward
        float parallax;  // how much of `pan` it follows
        float radius;
        float brightness;
    };
    static constexpr Layer kLayers[] = {
        {2600.0f, 1.5f, 0.15f, 0.6f, 0.35f},
        {6500.0f, 4.0f, 0.35f, 0.9f, 0.6f},
        {16000.0f, 9.0f, 0.6f, 1.3f, 0.9f},
    };
    const float scale = ImGui::GetFrameHeight() / 20.0f;  // follows DPI scaling
    const float time = animate ? static_cast<float>(ImGui::GetTime()) : 0.0f;
    // The sky is a square tile the area's diagonal across, centered on it,
    // so it covers the area whichever way it's turned (and is the same sky
    // at every angle).
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float span = std::hypot(w, h);
    const float cover = span * span / (w * h);  // how much more sky than area
    const float cos_a = std::cos(angle), sin_a = std::sin(angle);
    draw->PushClipRect(min, max, true);
    for (std::uint32_t layer = 0; layer < 3; ++layer) {
        const Layer& l = kLayers[layer];
        const int count = std::min(static_cast<int>(600.0f * cover),
                                   static_cast<int>(span * span / (l.per_star * scale * scale)));
        const float shift_x = pan.x * l.parallax - time * l.drift * scale;
        const float shift_y = pan.y * l.parallax;
        const float radius = std::max(0.5f, l.radius * scale);
        for (int i = 0; i < count; ++i) {
            const std::uint32_t n = static_cast<std::uint32_t>(i) + layer * 1000u;
            // Each star's place in the sky, wrapped round so the field
            // tiles, from the middle; then turned with the sky.
            float x = std::fmod(StarHash(n, 1) * span + shift_x, span);
            float y = std::fmod(StarHash(n, 2) * span + shift_y, span);
            x = (x < 0.0f ? x + span : x) - span * 0.5f;
            y = (y < 0.0f ? y + span : y) - span * 0.5f;
            const ImVec2 p(center.x + x * cos_a - y * sin_a, center.y + x * sin_a + y * cos_a);
            if (p.x < min.x - radius || p.x > max.x + radius || p.y < min.y - radius || p.y > max.y + radius)
                continue;
            // A slow twinkle, each star at its own rate.
            const float twinkle = !animate ? 0.85f : 0.75f + 0.25f * std::sin(time * (0.5f + 1.5f * StarHash(n, 3)) + 6.28f * StarHash(n, 4));
            const float a = l.brightness * twinkle * (0.6f + 0.4f * StarHash(n, 5)) * alpha;
            // A few have a tint: cold blue or warm amber.
            const float tint = StarHash(n, 6);
            const ImVec4 color = tint < 0.12f ? kSteelHover : tint < 0.2f ? kAccentHover : kText;
            draw->AddCircleFilled(p, radius, U32(color, a), 6);
        }
    }
    draw->PopClipRect();
}

}  // namespace ui::theme
