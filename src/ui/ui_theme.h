// ui_theme.h — the dark, industrial look shared by every presentation file:
// the palette, the Dear ImGui / ImPlot style and embedded UI fonts
// (ApplyTheme), and a handful of styled widgets built on top of them.
//
// Every color the UI draws comes from here, so re-theming the app is an edit
// to this file alone.
#pragma once

#include "imgui.h"

namespace ui::theme {

// 0-255 channels -> ImVec4, usable in constant expressions.
constexpr ImVec4 Rgb(int r, int g, int b, int a = 255) {
    return ImVec4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
                  static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f);
}

// ImVec4 -> packed ImU32 for draw-list calls, with an optional alpha multiplier.
constexpr ImU32 U32(ImVec4 c, float alpha = 1.0f) {
    auto channel = [](float v) { return static_cast<ImU32>(v * 255.0f + 0.5f); };
    return IM_COL32(channel(c.x), channel(c.y), channel(c.z), channel(c.w * alpha));
}

// ---------------------------------------------------------------------------
// Palette: gunmetal plates, pale text, hazard amber.
// ---------------------------------------------------------------------------

constexpr ImVec4 kBackdrop    = Rgb(18, 20, 23);     // behind everything (the GL clear color), the grid
constexpr ImVec4 kPanel       = Rgb(31, 35, 40);     // window and panel plates
constexpr ImVec4 kInset       = Rgb(22, 25, 29);     // inputs, plot areas, popups: sunk into the plate
constexpr ImVec4 kFrame       = Rgb(43, 48, 55);     // frames, buttons, icon tiles
constexpr ImVec4 kFrameHover  = Rgb(54, 60, 69);     // hovered frames, rules
constexpr ImVec4 kFrameActive = Rgb(67, 74, 85);     // pressed frames, scrollbar grabs
constexpr ImVec4 kBevelLight  = Rgb(74, 82, 94);     // the lit top / left edge of a plate
constexpr ImVec4 kBevelDark   = Rgb(11, 12, 14);     // the shaded bottom / right edge, borders
constexpr ImVec4 kText        = Rgb(216, 219, 224);  // text, icons
constexpr ImVec4 kTextDim     = Rgb(138, 145, 155);  // secondary text, inactive icons
constexpr ImVec4 kShadow      = Rgb(0, 0, 0);        // drop shadows (used at low alpha)

constexpr ImVec4 kAccent       = Rgb(242, 163, 43);  // hazard amber: primary accent, selection
constexpr ImVec4 kAccentHover  = Rgb(255, 184, 74);
constexpr ImVec4 kAccentActive = Rgb(201, 133, 22);
constexpr ImVec4 kAccentText   = Rgb(20, 18, 14);    // text on amber
constexpr ImVec4 kSteel        = Rgb(91, 120, 150);  // secondary accent: progress, links, counts
constexpr ImVec4 kSteelHover   = Rgb(112, 145, 178);

constexpr ImVec4 kGood       = Rgb(95, 174, 110);   // good outcomes, what comes out of a recipe
constexpr ImVec4 kBad        = Rgb(224, 69, 44);    // errors, warnings that matter
constexpr ImVec4 kBadHover   = Rgb(240, 92, 66);
constexpr ImVec4 kBadActive  = Rgb(184, 52, 32);
constexpr ImVec4 kWarn       = Rgb(242, 193, 46);   // nearly full, piling up
constexpr ImVec4 kWarnText   = kWarn;               // readable as is on the dark plates
constexpr ImVec4 kTeal       = Rgb(72, 168, 178);
constexpr ImVec4 kPlum       = Rgb(160, 108, 150);

// Ship build grid (the game screen).
constexpr ImVec4 kGridLine           = Rgb(44, 49, 56);    // faint rings and lines
constexpr ImVec4 kTileHull           = Rgb(90, 97, 107);   // steel deck plating
constexpr ImVec4 kTileBridge         = kAccentActive;
constexpr ImVec4 kTileCollector      = Rgb(150, 92, 58);   // oxidized copper
constexpr ImVec4 kTileBelt           = Rgb(64, 70, 79);
constexpr ImVec4 kTileExpressBelt    = Rgb(150, 112, 40);
constexpr ImVec4 kTileTunnelMouth    = kBevelDark;
constexpr ImVec4 kTileStorage        = Rgb(112, 98, 72);   // cargo holds
constexpr ImVec4 kTileMachine        = Rgb(70, 92, 116);   // blue-grey
constexpr ImVec4 kTileSystem         = Rgb(150, 62, 48);   // oxide red
constexpr ImVec4 kTileGlyph          = Rgb(236, 238, 241); // letters and arrows on tiles
// The player's drone (its sprites are in assets/sprites/player/), its beams
// building and removing, and the ring of how far it reaches.
constexpr ImVec4 kPlayerDrone        = Rgb(255, 234, 150);  // the drone's stand-in, if its sprite is missing
constexpr ImVec4 kBeamBuild          = Rgb(70, 160, 255);   // the drone's beams building
constexpr ImVec4 kBeamRemove         = Rgb(255, 70, 56);    // and taking apart
constexpr ImVec4 kPlayerReach        = kSteelHover;
// Ghosts (planned buildings) and removal marks.
constexpr ImVec4 kGhost              = Rgb(96, 168, 255);
constexpr ImVec4 kGhostLacking       = kAccent;
constexpr ImVec4 kRemovalMark        = kBad;

// Items on belts, by material family.
constexpr ImVec4 kItemIron      = Rgb(150, 160, 174);
constexpr ImVec4 kItemCopper    = Rgb(212, 124, 62);
constexpr ImVec4 kItemSilica    = Rgb(228, 204, 150);
constexpr ImVec4 kItemCarbon    = Rgb(52, 48, 46);
constexpr ImVec4 kItemExotic    = kPlum;
constexpr ImVec4 kItemChemical  = kGood;       // plastic
constexpr ImVec4 kItemComponent = kSteelHover;
constexpr ImVec4 kItemPlaceable = kAccent;
constexpr ImVec4 kItemOutline   = kBevelDark;

// Unscaled font sizes, as passed to ImGui::PushFont(nullptr, size); the DPI
// scale times the UI scale is applied on top by style.FontScaleDpi. The pixel font (PushMono)
// snaps them to a whole multiple of its 8 px design size (see PushMono).
constexpr float kFontSmall = 12.5f;
constexpr float kFontBody  = 16.0f;
constexpr float kFontTitle = 20.0f;
constexpr float kFontHuge  = 30.0f;

// Loads the embedded UI fonts and installs the ImGui and ImPlot styles,
// sized for the display's `dpi_scale` times the player's `ui_scale`. Call
// once, after both contexts exist and before the first frame.
void ApplyTheme(float dpi_scale, float ui_scale);
// The player's UI scale (the Settings menu's), on top of the DPI scale: the
// one asked for last, even if not applied yet.
float UiScale();
// Asks for a new UI scale. It takes effect at ApplyPendingUiScale(), so no
// window sees the style change partway through a frame.
void SetUiScale(float ui_scale);
// Rebuilds the ImGui style for the UI scale asked for, if it changed. Call
// between frames, before ImGui::NewFrame().
void ApplyPendingUiScale();

// The pixel font, Silkscreen (headings, numbers, key caps), near `size`:
// at the multiple of its 8 px design size nearest it (12.5 and 16 are 16, 20
// is 24, 30 is 32), so its pixels land on screen pixels. Pair with
// PopMono().
void PushMono(float size = kFontBody);
void PopMono();

// ---------------------------------------------------------------------------
// Pixel art: frames and icons drawn as blocks of "art pixels", each
// PixelScale() screen pixels across, so their edges stay crisp at any size.
// Frames have chamfered corners, an outline, and a bevel lit from the top
// left, like the sprites (tools/pixelart/STYLE.md).
// ---------------------------------------------------------------------------

// Screen pixels per art pixel: 2 at the default size, more on high-DPI
// screens (from the frame height).
float PixelScale();

enum class Frame {
    Button,
    ButtonHover,
    ButtonDown,
    Selected,  // a picked option: steel, with an amber strip along the bottom
    SelectedHover,
    Primary,  // amber
    PrimaryHover,
    PrimaryDown,
    Danger,  // red
    DangerHover,
    DangerDown,
    Disabled,
    Panel,  // a riveted plate: the side panels, windows
    Inset,  // sunk into the plate: icon tiles, bars
    Card,   // a row in a list
    CardHover,
    CardSelected,  // outlined amber
    Header,        // a window's title strip
};
// `frame` filling `min`..`max` (snapped to whole pixels), faded by `alpha`.
void DrawFrame(ImDrawList* draw, ImVec2 min, ImVec2 max, Frame frame, float alpha = 1.0f);

// 16 x 16 art pixel icons, for buttons.
enum class PixelIcon {
    Map,
    Shop,
    Encyclopedia,
    Blueprints,
    Keys,
    Menu,
    Ship,
    Plus,
    Coin,
    Crate,
};
// The icon's top-left at `min`, each art pixel `scale` screen pixels.
void DrawPixelIcon(ImDrawList* draw, ImVec2 min, PixelIcon icon, float scale, float alpha = 1.0f);
// How big icons are drawn on buttons: screen pixels per art pixel.
float IconScale();

// ---------------------------------------------------------------------------
// Styled widgets. Game code uses these, not ImGui's own, so every one of
// them has the pixel frames.
// ---------------------------------------------------------------------------

enum class ButtonKind {
    Normal,
    Selected,  // a picked option of a segmented control or tab row
    Primary,   // the main action of a panel
    Danger,    // a destructive action
};

// ImGui::Button's contract (sizes, "##" ids, BeginDisabled, tooltips after
// it), drawn in a pixel frame for `kind`, with `icon` before the label if
// given. Returns true when clicked.
bool Button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), ButtonKind kind = ButtonKind::Normal);
bool IconButton(PixelIcon icon, const char* label, ImVec2 size = ImVec2(0.0f, 0.0f),
                ButtonKind kind = ButtonKind::Normal);
// IconButton() that can't be clicked: it only lights up while hovered (see
// ImGui::IsItemHovered() after it), for a button that opens a dropdown on
// hover.
void IconHoverButton(PixelIcon icon, const char* label, ButtonKind kind = ButtonKind::Normal);
// ImGui::SmallButton: a button one text line tall, to sit in a line of
// text.
bool SmallButton(const char* label);
// ImGui::ArrowButton: a square button with an arrow pointing `dir`.
bool ArrowButton(const char* str_id, ImGuiDir dir);

// The main action of a panel: amber fill, dark text.
bool PrimaryButton(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f));

// A destructive action (confirming a delete): red fill, hazard stripes
// along its bottom edge while hovered.
bool DangerButton(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f));

// A small, borderless button in the "bad" color, for removing things.
bool DangerSmallButton(const char* label);

// One option of a segmented control (lay several out with SameLine): the
// selected one is filled steel, with an amber strip. Returns true when
// clicked.
bool SegmentedButton(const char* label, bool selected, ImVec2 size = ImVec2(0.0f, 0.0f));

// ImGui::ProgressBar's contract: a sunk bar of segments, steel as it fills
// and green once full, with `overlay` (or the percentage) over it.
void ProgressBar(float fraction, ImVec2 size = ImVec2(-1.0f, 0.0f), const char* overlay = nullptr);

// ImGui::SeparatorText's contract: `text`, after a small amber block and
// before a dashed rule across the rest of the line.
void SubHeading(const char* text);

// Call right after an ImGui::Begin() or BeginPopupModal() that returned
// true: draws the window as a riveted plate, its title bar as a pixel
// header strip with the title in the pixel font, and its close button (if
// it has one) as a pixel cross. ImGui still moves and closes the window.
void DecorateWindow();

// A child window drawn on a pixel `frame` rather than ImGui's background
// and border: same contract as ImGui::BeginChild (EndFramedChild() always).
bool BeginFramedChild(const char* id, ImVec2 size, ImGuiChildFlags child_flags = 0,
                      ImGuiWindowFlags window_flags = 0, Frame frame = Frame::Panel);
void EndFramedChild();

// A key cap ("R", "LMB"): a small bevelled plate around mono text, laid
// out like a text item.
void KeyCap(const char* key);

// A small square button with a drawn cross, one text line tall, for closing
// a section. Returns true when clicked.
bool CloseButton(const char* str_id);

// A dimmed "(?)" that shows `text` in a wrapped tooltip on hover.
void HelpMarker(const char* text);

// A heading: a short amber block, the title in capitals (monospace), and a
// thin rule with tick marks under it.
void SectionHeading(const char* text);

// SectionHeading() that folds what's under it away when clicked, with a
// chevron saying which way it is; returns whether it's open. Its state is
// kept by ImGui per label (in the current ID scope).
bool CollapsingSection(const char* text, bool default_open = true);

// A gunmetal plate with bevelled edges and a rivet in each corner, drawn
// straight into a draw list.
void DrawPlatePanel(ImDrawList* draw, ImVec2 min, ImVec2 max);

// Diagonal hazard stripes in `color` over `min`..`max` (clipped to it).
void DrawHazardStripes(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec4 color, float alpha = 1.0f);

// Text with a one-pixel halo all around, so labels drawn over busy
// backgrounds stay readable.
void DrawHaloText(ImDrawList* draw, ImVec2 pos, ImU32 color, ImU32 halo, const char* text);

// A field of stars over `min`..`max` (clipped to it), in three layers, far
// to near: dimmer and smaller far away. With `animate`, they drift slowly
// left, the near ones fastest, and twinkle; without, they hold still.
// `pan` (a view's offset, in pixels) moves them too, each layer by less
// than the view moves, so a panned view has depth. `angle` (radians,
// clockwise on screen) turns the whole sky about the area's middle; `pan`
// is then in the sky's own frame, before it's turned.
void DrawStarfield(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec2 pan = ImVec2(0.0f, 0.0f), float alpha = 1.0f,
                   bool animate = true, float angle = 0.0f);

}  // namespace ui::theme
