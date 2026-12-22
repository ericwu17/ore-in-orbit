// ui.cpp — the game screen (DrawPlaying): the top bar across it, then the
// bridge panel, the grid or the star map, and the fleet panel side by side,
// the hint bar under the grid; banners and toasts
// over the grid, the tutorial's checklist panel, the windows over it all
// (the inspector, the keys), and the pause menu. Its parts are in the other ui_*.cpp files (see ui_internal.h).
#include "ui/ui.h"
#include "ui/ui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace ui {

namespace {

// The banner over the grid when a delivery is completed: the fleet
// progress it follows, the deliveries it last saw complete, the one it
// announces, and until when (ImGui::GetTime()) it shows.
struct DeliveryBanner {
    const Progress* progress = nullptr;
    std::vector<bool> seen;
    std::size_t shown = 0;
    double until = 0.0;
};
DeliveryBanner g_banner;

// A banner plate centered across the grid (`grid_min`, `grid_size`): a band
// along its top in `band` (hazard stripes when `hazard`), `title` in mono
// in `color`, and `subtitle` under it (none when it's empty). At the top of the grid, or with
// `bottom`, at its bottom; `offset` pixels further in (under another
// banner). Returns its height.
float DrawBanner(const char* title, const char* subtitle, ImVec4 color, ImVec4 band, bool hazard, ImVec2 grid_min,
                 ImVec2 grid_size, bool bottom, float offset = 0.0f) {
    const float fh = ImGui::GetFrameHeight();
    const float pad = fh * 0.45f;
    const float band_h = std::max(4.0f, fh * 0.28f);
    theme::PushMono(theme::kFontTitle);
    const ImVec2 ts = ImGui::CalcTextSize(title);
    theme::PopMono();
    const ImVec2 ss = *subtitle ? ImGui::CalcTextSize(subtitle) : ImVec2(0.0f, 0.0f);
    const float w = std::max(ts.x, ss.x) + pad * 2.0f;
    const float h = band_h + ts.y + ss.y + pad * 2.0f;
    const float y = bottom ? grid_min.y + grid_size.y - h - fh * 0.6f - offset : grid_min.y + fh * 0.6f + offset;
    const ImVec2 min(grid_min.x + std::floor((grid_size.x - w) * 0.5f), y);
    const ImVec2 max(min.x + w, min.y + h);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    theme::DrawPlatePanel(draw, min, max);
    const ImVec2 band_max(max.x - 2.0f, min.y + band_h);
    if (hazard) {
        draw->AddRectFilled(ImVec2(min.x + 1.0f, min.y + 1.0f), band_max, theme::U32(theme::kBevelDark));
        theme::DrawHazardStripes(draw, ImVec2(min.x + 1.0f, min.y + 1.0f), band_max, band);
    } else {
        draw->AddRectFilled(ImVec2(min.x + 1.0f, min.y + 1.0f), band_max, theme::U32(band));
    }
    theme::PushMono(theme::kFontTitle);
    draw->AddText(ImVec2(min.x + (w - ts.x) * 0.5f, min.y + band_h + pad * 0.8f), theme::U32(color), title);
    theme::PopMono();
    if (*subtitle)
        draw->AddText(ImVec2(min.x + (w - ss.x) * 0.5f, max.y - pad - ss.y), theme::U32(theme::kTextDim), subtitle);
    return h;
}

// Announces a delivery just completed, for a few seconds, at the top of
// the grid (`grid_min`, `grid_size`); not over the star map (`over_map`),
// where it would cover the sector panel, but once the map is closed. Returns its height (0 when there's
// none).
float DrawDeliveryBanner(const Progress& progress, ImVec2 grid_min, ImVec2 grid_size, bool over_map) {
    const std::size_t count = progress.delivery_count();
    std::vector<bool> done(count);
    for (std::size_t d = 0; d < count; ++d)
        done[d] = progress.done(d);
    DeliveryBanner& banner = g_banner;
    if (banner.progress != &progress)
        banner = {&progress, done, 0, 0.0};  // a new or loaded game: nothing to announce
    for (std::size_t d = 0; d < count; ++d)
        if (done[d] && !(d < banner.seen.size() && banner.seen[d])) {
            banner.shown = d;
            banner.until = ImGui::GetTime() + 5.0;
        }
    banner.seen = done;
    if (ImGui::GetTime() >= banner.until || banner.shown >= count)
        return 0.0f;
    if (over_map) {
        // Held back till the map closes, then shown in full.
        banner.until = ImGui::GetTime() + 5.0;
        return 0.0f;
    }

    const Delivery& made = progress.delivery(banner.shown);
    const std::string title = (made.quota() ? "QUOTA MET: " : "REQUISITION MET: ") + made.name;
    // Where the currency goes: the Shop, while it has a tech left to sell.
    bool to_spend = progress.bought_count() < all_techs().size();
    for (int r = 0; r < kResearchCount; ++r)
        to_spend = to_spend || progress.research_open(static_cast<Research>(r));
    const std::string subtitle = "+" + std::to_string(made.points) + " " + kPointsName +
                                 (to_spend ? ", to spend in the Shop" : "") +
                                 (made.quota() ? ". The next quota is in" : "");
    return DrawBanner(title.c_str(), subtitle.c_str(), theme::kGood, theme::kAccent, false, grid_min, grid_size, false);
}

// The shown ship's last jump: which ship, to where, and when
// (ImGui::GetTime()) it went. Drawn over the grid by DrawJumpTransition.
struct JumpTransition {
    int ship = 0;  // 0: none yet
    int sector = -1;
    double at = -100.0;
};
JumpTransition g_jump;

// How the jump plays out, in seconds after it: the star streaks build up
// to the flash at kJumpFlash, the flash fades by kJumpEnd, and the banner
// naming where the ship came out stays up until kJumpBannerEnd.
constexpr double kJumpFlash = 0.45;
constexpr double kJumpEnd = 0.95;
constexpr double kJumpBannerEnd = 3.2;

// Starts the jump transition when the ship shown (`shown`) has just
// come out of a jump, and closes the star map so the player sees it.
void StartJumpTransition(const std::vector<Event>& events, int shown) {
    for (const Event& e : events) {
        if (e.kind != EventKind::Arrived || e.ship != shown)
            continue;
        g_jump = {e.ship, e.sector, ImGui::GetTime()};
        if (g_map.shown)
            ShowStarMap(false);
    }
}

// The jump, over the grid (`grid_min`, `grid_size`), while the ship shown
// (`shown`) is the one that jumped: teal star streaks racing past, faster
// and denser until a white flash, which fades to show the new sector.
void DrawJumpTransition(int shown, ImVec2 grid_min, ImVec2 grid_size) {
    const double age = ImGui::GetTime() - g_jump.at;
    if (g_jump.ship != shown || age < 0.0 || age >= kJumpEnd || grid_size.x <= 0.0f || grid_size.y <= 0.0f)
        return;
    const ImVec2 grid_max(grid_min.x + grid_size.x, grid_min.y + grid_size.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(grid_min, grid_max, true);
    const float t = static_cast<float>(age);
    const float flash = static_cast<float>(kJumpFlash);
    // 0 to 1 up to the flash, then back down to 0 at the end.
    const float build = std::min(1.0f, t / flash);
    const float fade = t < flash ? 1.0f : 1.0f - (t - flash) / static_cast<float>(kJumpEnd - kJumpFlash);
    // Space darkens behind the streaks as the drive spins up.
    draw->AddRectFilled(grid_min, grid_max, theme::U32(theme::kBackdrop, 0.75f * build * fade));
    // The streaks: each runs along its own row, from the right edge to the
    // left, longer and quicker as the jump builds; more of them join in.
    constexpr int kStreaks = 90;
    const int shown_streaks = static_cast<int>(kStreaks * (0.25f + 0.75f * build));
    const float h = std::max(1.0f, ImGui::GetFrameHeight() * 0.08f);
    for (int i = 0; i < shown_streaks; ++i) {
        const std::uint32_t n = static_cast<std::uint32_t>(i);
        const float y = grid_min.y + Hash01(n, 1) * grid_size.y;
        const float speed = (0.8f + 1.6f * Hash01(n, 2)) * (0.5f + 2.5f * build * build);
        const float len = grid_size.x * (0.04f + 0.30f * Hash01(n, 3)) * (0.3f + 1.7f * build);
        const float span = grid_size.x + len;
        const float head = grid_max.x - std::fmod(Hash01(n, 4) * span + t * speed * grid_size.x, span);
        const bool white = Hash01(n, 5) < 0.25f;
        const float a = (0.35f + 0.65f * Hash01(n, 6)) * fade;
        const ImU32 bright = theme::U32(white ? theme::kText : theme::kTeal, a);
        const ImU32 clear = theme::U32(white ? theme::kText : theme::kTeal, 0.0f);
        draw->AddRectFilledMultiColor(ImVec2(head, y), ImVec2(head + len, y + h), bright, clear, clear, bright);
    }
    // The flash: up fast just before kJumpFlash, then fading out.
    const float flash_in = std::clamp((t - flash * 0.7f) / (flash * 0.3f), 0.0f, 1.0f);
    const float flash_a = t < flash ? flash_in : fade * fade;
    if (flash_a > 0.0f)
        draw->AddRectFilled(grid_min, grid_max, theme::U32(theme::kText, 0.9f * flash_a));
    draw->PopClipRect();
}

// After the flash, while the ship shown (`shown`) is the one that jumped,
// a banner at the top of the grid naming where it came out, `offset` under
// any other banner there.
void DrawJumpBanner(const World& world, int shown, ImVec2 grid_min, ImVec2 grid_size, float offset) {
    const double age = ImGui::GetTime() - g_jump.at;
    if (g_jump.ship != shown || age < kJumpFlash || age >= kJumpBannerEnd || g_jump.sector < 0 ||
        g_jump.sector >= world.get_map().size())
        return;
    const Sector& sector = world.get_map().at(g_jump.sector);
    const std::string title = "ARRIVED: " + sector.name;
    // What there is to gather there.
    std::vector<std::string> here;
    for (const ItemKind r : kRawResources)
        if (sector.left(r) > 0)
            here.push_back(LowerItemName(r));
    std::string subtitle = here.empty() ? "Nothing left to gather here" : "Here: ";
    for (std::size_t i = 0; i < here.size(); ++i)
        subtitle += (i == 0 ? "" : i + 1 == here.size() ? " and " : ", ") + here[i];
    DrawBanner(title.c_str(), subtitle.c_str(), theme::kTeal, theme::kTeal, false, grid_min, grid_size, false,
               offset > 0.0f ? offset + ImGui::GetFrameHeight() * 0.3f : 0.0f);
}

// While the ship shown is in transit, a banner at the top of the grid:
// where it's bound and how long till it arrives, in one line, `offset` under any other
// banner there. Returns its height (0 when it's not in transit).
float DrawTransitBanner(const World& world, const FleetShip& ship, ImVec2 grid_min, ImVec2 grid_size, float offset) {
    if (!ship.transit)
        return 0.0f;
    const Sector& to = world.get_map().at(ship.transit->to);
    const Tick now = world.get_tick();
    const Tick left = ship.transit->arrives > now ? ship.transit->arrives - now : 0;
    const std::string title = "IN TRANSIT: " + to.name + ", arrives in " +
                              std::to_string((left + kTicksPerSecond - 1) / kTicksPerSecond) + "s";
    return DrawBanner(title.c_str(), "", theme::kTeal, theme::kTeal, false, grid_min, grid_size, false,
                      offset > 0.0f ? offset + ImGui::GetFrameHeight() * 0.3f : 0.0f);
}

// The last message (SetMessage), for a few seconds after it's set: a toast
// centered over the bottom of the grid, fading out at the end.
void DrawToast(ImVec2 grid_min, ImVec2 grid_size) {
    const BuildUiState& build = g_build;
    const double age = ImGui::GetTime() - build.message_time;
    if (build.message.empty() || age >= kMessageSeconds)
        return;
    const float alpha = static_cast<float>(std::min(1.0, (kMessageSeconds - age) / 0.5));
    const float fh = ImGui::GetFrameHeight();
    const float pad = fh * 0.4f;
    const float wrap = std::min(grid_size.x * 0.8f, fh * 24.0f);
    const ImVec2 ts = ImGui::CalcTextSize(build.message.c_str(), nullptr, false, wrap);
    const float stripe = std::max(3.0f, fh * 0.15f);
    const float w = ts.x + pad * 2.0f + stripe;
    const float h = ts.y + pad * 2.0f;
    const ImVec2 min(grid_min.x + std::floor((grid_size.x - w) * 0.5f),
                     grid_min.y + grid_size.y - h - fh * 0.6f);
    const ImVec2 max(min.x + w, min.y + h);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(min.x + 3.0f, min.y + 3.0f), ImVec2(max.x + 3.0f, max.y + 3.0f),
                        theme::U32(theme::kShadow, 0.35f * alpha));
    draw->AddRectFilled(min, max, theme::U32(theme::kPanel, alpha));
    draw->AddRect(min, max, theme::U32(theme::kBevelLight, alpha));
    draw->AddRectFilled(min, ImVec2(min.x + stripe, max.y), theme::U32(build.message_color, alpha));
    draw->AddText(nullptr, 0.0f, ImVec2(min.x + stripe + pad, min.y + pad), theme::U32(build.message_color, alpha),
                  build.message.c_str(), nullptr, wrap);
}

// Back to the main menu from a game: the game screen's state is the next
// game's to start over with.
void LeaveGame(Screen& screen) {
    screen = Screen::MainMenu;
    g_camera = {};  // the next game starts centered on its bridge
    g_fleet = {};
    g_map = {};
    g_banner = {};
    g_story = {};
    g_jump = {};
    g_build.inspected.reset();
    g_build.inspected_building = nullptr;
    LeaveBlueprintTool();  // the clipboard stays, to paste into another game
    g_blueprints.show_library = false;
    g_build.show_keys = false;
    g_settings = {};
    g_undo.clear();
    ResetTutorialUi();
}

// "R / Shift+R": the turn key, and with Shift to turn back.
std::string TurnKeys() {
    const std::string key = KeyName(Action::Rotate);
    return key + " / Shift+" + key;
}

// "1-9": the build palette's keys, first to last.
std::string BuildKeys() {
    return std::string(KeyName(Action::Build1)) + "-" + KeyName(Action::Build9);
}

// "WASD": the pan keys, up, left, down, right; with "/" between them if
// any was rebound to more than one character ("Up/Left/Down/Right").
std::string PanKeys() {
    const Action order[] = {Action::PanUp, Action::PanLeft, Action::PanDown, Action::PanRight};
    bool short_names = true;
    for (const Action a : order)
        short_names &= std::string_view(KeyName(a)).size() == 1;
    std::string keys;
    for (const Action a : order) {
        if (!keys.empty() && !short_names)
            keys += "/";
        keys += KeyName(a);
    }
    return keys;
}

// One hint in the bar under the grid: a key cap, then what it does.
void Hint(const char* key, const char* does) {
    theme::KeyCap(key);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::TextColored(theme::kTextDim, "%s", does);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
}

// The bar under the grid (`min`, `width` across): the keys that do
// something now, for the tool in hand. (The top bar's Keys button opens
// the overlay of all of them.)
void DrawHintBar(ImVec2 min, float width) {
    const float fh = ImGui::GetFrameHeight();
    const BlueprintUiState& bp = g_blueprints;
    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("##hints", ImVec2(width, fh), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    TutorialAnchorRect({.kind = AnchorId::Kind::HintBar}, min, ImVec2(min.x + width, min.y + fh));
    ImGui::PushClipRect(min, ImVec2(min.x + width, min.y + fh), true);
    ImGui::SetCursorPosY((fh - ImGui::GetTextLineHeight()) * 0.5f);
    if (g_fleet.placing && !g_map.shown) {
        Hint("LMB", "launch it on the docking port nearest the mouse");
        Hint(TurnKeys().c_str(), "turn it");
        Hint("RMB", "cancel");
        Hint(KeyName(Action::Pause), "cancel");
    } else if (g_map.shown) {
        Hint("LMB", "sector details, or switch to a ship");
        Hint("Drag", "pan");
        Hint(PanKeys().c_str(), "pan");
        Hint("Wheel", "zoom");
        Hint(KeyName(Action::StarMap), "back to the ship");
    } else if (g_dock.ship) {
        Hint("LMB", "a port in the picker: dock to it");
        Hint("RMB", "let go of the port");
        Hint(KeyName(Action::Pause), "let go");
    } else if (bp.tool == Tool::Copy) {
        Hint("Drag", "box over what to copy");
        Hint("RMB", "stop");
        Hint(KeyName(Action::Pause), "stop");
    } else if (bp.tool == Tool::Paste) {
        Hint("LMB", bp.held && bp.held->at ? "paste onto the ship under the mouse, where it was" : "paste");
        if (!bp.held || !bp.held->at)
            Hint(KeyName(Action::Rotate), "turn");
        Hint("RMB", "stop");
        if (!bp.paste_status.empty())
            ImGui::TextColored(theme::kBad, "%s", bp.paste_status.c_str());
    } else if (ImGui::GetIO().KeyShift) {
        Hint("Shift+RMB", "copy a building's settings");
        Hint("Shift+LMB", "paste them (drag for several)");
        if (g_settings.copied)
            if (const char* name = SettingsName(*g_settings.copied))
                ImGui::TextColored(theme::kAccent, "Holding: %s", name);
    } else if (g_build.selected) {
        Hint("LMB", g_fleet.remote ? "plan a ghost" : "build (out of reach: a ghost)");
        Hint("RMB", g_fleet.remote ? "mark for removal" : "remove (out of reach: mark)");
        Hint(PanKeys().c_str(), g_fleet.remote ? "pan" : "walk");
        if (is_rotatable(*g_build.selected)) {
            std::string facing = std::string("turn (now ") + DirectionName(g_build.facing) + ")";
            Hint(TurnKeys().c_str(), facing.c_str());
        }
        Hint(KeyName(Action::Pick), "pick / build nothing");
        Hint("Shift", "settings");
    } else {
        Hint("LMB", "inspect (a free docking port: dock)");
        Hint("RMB", "remove");
        Hint((std::string(KeyName(Action::TurnViewLeft)) + " " + KeyName(Action::TurnViewRight)).c_str(),
             "turn the view");
        Hint(KeyName(Action::Pick), "pick the building under the mouse");
        Hint(BuildKeys().c_str(), "build");
        Hint(PanKeys().c_str(), g_fleet.remote ? "pan" : "walk");
        Hint(KeyName(Action::RemoteView), g_fleet.remote ? "back to you" : "remote view");
        if (g_fleet.remote)
            Hint("Drag", "pan");
        Hint("Shift", "settings");
    }
    ImGui::PopClipRect();
    ImGui::EndChild();
}

// A button of the top bar: `label`, then its key in dim text, selected
// (steel) while what it opens is open. Returns true when clicked.
bool TopBarButton(theme::PixelIcon icon, const char* label, Action key, bool open, const char* tip) {
    const std::string text = std::string(label) + "  " + KeyName(key);
    const bool pressed = theme::IconButton(icon, (text + "##" + label).c_str(), ImVec2(0.0f, 0.0f),
                                           open ? theme::ButtonKind::Selected : theme::ButtonKind::Normal);
    ImGui::SetItemTooltip("%s (%s)", tip, KeyName(key));
    ImGui::SameLine();
    return pressed;
}

// Out of remote view, the grid shows the player's group: when it isn't the
// one shown (their ship undocked or left on its route, or remote view was
// just left), it switches to it.
void FollowPlayer(World& world) {
    Fleet& fleet = world.get_fleet();
    if (g_fleet.remote)
        return;
    const int player_ship = world.get_player().ship;
    const std::vector<int> group = fleet.group(CurrentShip(fleet).id);
    if (fleet.find(player_ship) && std::find(group.begin(), group.end(), player_ship) == group.end())
        SwitchToShip(player_ship, false);
}

// The bar across the top of the game screen (`width` across): the pause
// menu, the windows and views (the star map, the Shop, the encyclopedia,
// the war effort's deliveries, the blueprint library), and on the right
// the currency to spend and the keys overlay.
void DrawTopBar(World& world, bool& paused, float width) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const float fh = ImGui::GetFrameHeight();
    const ImGuiStyle& style = ImGui::GetStyle();
    if (theme::IconButton(theme::PixelIcon::Menu, "Menu")) {
        paused = true;
        PlayUi(audio::Sound::UiPanelOpen);
    }
    ImGui::SetItemTooltip("Pause: settings, the main menu (%s)", KeyName(Action::Pause));
    ImGui::SameLine(0.0f, style.ItemSpacing.x * 3.0f);
    const bool map = TopBarButton(theme::PixelIcon::Map, "Map", Action::StarMap, g_map.shown,
                                  "The star map: sectors, and jumping between them");
    TutorialAnchor({.kind = AnchorId::Kind::TopBarMap});
    if (map)
        ShowStarMap(!g_map.shown);
    FleetUiState& f = g_fleet;
    {
        const Progress& progress = world.get_fleet().get_progress();
        const std::string shop = "Shop (" + std::to_string(progress.points()) + " " + kPointsShort + ")##shop";
        if (theme::IconButton(theme::PixelIcon::Shop, shop.c_str(), ImVec2(0.0f, 0.0f),
                              f.show_shop ? theme::ButtonKind::Selected : theme::ButtonKind::Normal)) {
            OpenShop();
        }
        TutorialAnchor({.kind = AnchorId::Kind::TopBarShop});
        ImGui::SetItemTooltip("Spend %s on new technology (the deliveries earn them): the tech tree", kPointsName);
        ImGui::SameLine();
    }
    if (TopBarButton(theme::PixelIcon::Crate, "Inventory", Action::Inventory, g_build.show_inventory,
                     "What you carry, in slots, and hand-crafting"))
        ToggleInventory();
    TutorialAnchor({.kind = AnchorId::Kind::TopBarInventory});
    if (TopBarButton(theme::PixelIcon::Encyclopedia, "Encyclopedia", Action::Encyclopedia, g_encyclopedia.shown,
                     "Look up any item, building, tech or ship, and its supply chain"))
        ToggleEncyclopedia();
    DrawWarButton(world, CurrentShip(world.get_fleet()));
    ImGui::SameLine();
    BlueprintUiState& bp = g_blueprints;
    if (TopBarButton(theme::PixelIcon::Blueprints, "Blueprints", Action::Blueprints, bp.show_library,
                     "The blueprint library: saved blueprints, the clipboard, import and export.\n"
                     "On the grid, copy an area and paste it with the keys")) {
        bp.show_library = !bp.show_library;
        PlayUi(bp.show_library ? audio::Sound::UiPanelOpen : audio::Sound::UiPanelClose);
    }
    // On the right: the keys overlay, and before it the currency.
    const std::string keys_label = std::string("Keys  ") + KeyName(Action::KeysList) + "##keys";
    const float keys_w = ImGui::CalcTextSize(keys_label.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f +
                         16.0f * theme::IconScale() + style.ItemInnerSpacing.x;
    const Progress& progress = world.get_fleet().get_progress();
    const std::string points = std::to_string(progress.points()) + " " + kPointsName + " to spend";
    const float points_w = ImGui::CalcTextSize(points.c_str()).x;
    const float right = min.x + width;
    const float points_x = right - keys_w - style.ItemSpacing.x * 2.0f - points_w;
    if (points_x > ImGui::GetCursorScreenPos().x) {
        ImGui::SetCursorScreenPos(ImVec2(points_x, min.y));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(progress.points() > 0 ? theme::kAccent : theme::kTextDim, "%s", points.c_str());
        ImGui::SameLine();
    }
    ImGui::SetCursorScreenPos(ImVec2(right - keys_w, min.y));
    if (theme::IconButton(theme::PixelIcon::Keys, keys_label.c_str(), ImVec2(keys_w, fh),
                          g_build.show_keys ? theme::ButtonKind::Selected : theme::ButtonKind::Normal))
        g_build.show_keys = !g_build.show_keys;
    ImGui::SetItemTooltip("Every key and mouse control (%s)", KeyName(Action::KeysList));
    ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + fh));
}

// The keys overlay (? or the Keys button): every control, in a table.
void DrawKeysWindow() {
    if (!g_build.show_keys)
        return;
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetNextWindowSize(ImVec2(fh * 22.0f, 0.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Keys", &g_build.show_keys, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    theme::DecorateWindow();
    const std::string build = BuildKeys();
    const std::string turn = TurnKeys();
    const std::string pan = PanKeys() + ", MMB drag";
    const std::string ships = std::string(KeyName(Action::PreviousShip)) + " / " + KeyName(Action::NextShip);
    const struct {
        const char* key;
        const char* does;
    } rows[] = {
        {"LMB / drag", "Build the selected item, within the player's reach; belts face the way you drag"},
        {"LMB a building", "Inspect it: a machine's recipe, a collector's target, a sorter's filter"},
        {"RMB / drag", "Remove buildings within reach (refunded)"},
        {"Shift+RMB", "Copy a building's settings"},
        {"Shift+LMB / drag", "Paste them onto buildings that can take them"},
        {"Wheel", "Zoom"},
        {pan.c_str(), "Walk the player (on the star map, or in remote view: pan)"},
        {KeyName(Action::RemoteView), "Remote view: look around freely, building plans ghosts (again: back to you)"},
        {"LMB drag", "Pan in remote view, with nothing selected to build (on the star map: always)"},
        {build.c_str(), "Pick the item to build (again: build nothing)"},
        {"RMB a palette icon", "Hand-craft one (Shift: 5)"},
        {turn.c_str(), "Turn what you're building, or the blueprint"},
        {KeyName(Action::Pick), "Pick the building under the mouse, or build nothing"},
        {KeyName(Action::Copy), "Copy an area (drag a box)"},
        {KeyName(Action::Paste), "Pick the last copy up to paste"},
        {KeyName(Action::Undo), "Undo the last build: placing, removing, a paste or a settings change"},
        {KeyName(Action::Blueprints), "Blueprint library"},
        {KeyName(Action::Inventory), "Your inventory and hand-crafting"},
        {KeyName(Action::Encyclopedia), "Encyclopedia (over a building: look it up)"},
        {KeyName(Action::StarMap), "Star map"},
        {ships.c_str(), "Previous / next ship, in remote view"},
        {KeyName(Action::KeysList), "This list"},
        {KeyName(Action::Pause), "Put the tool away, close what's open, then pause"},
    };
    if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (const auto& row : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            theme::KeyCap(row.key);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.does);
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(fh * 20.0f);
    ImGui::TextColored(theme::kTextDim,
                       "New machines, collectors and sorters start with the settings last picked for their kind. "
                       "Buildings go on the ship's hull, which its layout fixes, with its bridge and engines. "
                       "The keys change in the pause menu: Settings, then Keyboard controls.");
    ImGui::PopTextWrapPos();
    ImGui::End();
}

}  // namespace

}  // namespace ui

// ui.h's screens are global; the helpers they use are in namespace ui.
using namespace ui;

// The game page's contents, but for the Shop: the top bar, the bridge panel
// (left), the grid or the star map with the hint bar under it, and the
// fleet panel (right).
static void DrawGamePage(World& world, bool& paused) {
    const float fh = ImGui::GetFrameHeight();
    const float gap = ImGui::GetStyle().WindowPadding.x * 2.0f;
    const float panel_w = fh * 11.0f;
    const float fleet_w = fh * 12.0f;
    DrawTopBar(world, paused, ImGui::GetContentRegionAvail().x);
    ImGui::SetCursorScreenPos(
        ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + ImGui::GetStyle().ItemSpacing.y));
    const ImVec2 row_min = ImGui::GetCursorScreenPos();
    const ImVec2 row_avail = ImGui::GetContentRegionAvail();
    // The fleet panel first: it may switch ships, or rename this one.
    ImGui::SetCursorScreenPos(ImVec2(row_min.x + row_avail.x - fleet_w, row_min.y));
    DrawFleetPanel(world, fleet_w);
    FollowPlayer(world);
    FleetShip& shown = CurrentShip(world.get_fleet());
    ImGui::SetCursorScreenPos(row_min);
    DrawBridgePanel(world.get_fleet(), shown.ship, panel_w);
    const ImVec2 grid_min(row_min.x + panel_w + gap, row_min.y);
    const float strip_h = fh + ImGui::GetStyle().ItemSpacing.y;
    const ImVec2 grid_avail(std::max(0.0f, row_avail.x - panel_w - fleet_w - gap * 2.0f),
                            std::max(0.0f, row_avail.y - strip_h));
    ImGui::SetCursorScreenPos(grid_min);
    if (g_map.shown) {
        world.set_walk(0, 0);  // the pan keys pan the map
        g_build.hover_cell.reset();
        DrawStarMap(world, shown, grid_avail);
    } else {
        DrawShipGrid(world, shown.id, grid_avail);
    }
    float delivery_h = DrawDeliveryBanner(world.get_fleet().get_progress(), grid_min, grid_avail, g_map.shown);
    DrawToast(grid_min, grid_avail);
    // The jump over all of that, then where the ship came out.
    if (!g_map.shown) {
        delivery_h += DrawTransitBanner(world, shown, grid_min, grid_avail, delivery_h);
        DrawJumpTransition(shown.id, grid_min, grid_avail);
        DrawJumpBanner(world, shown.id, grid_min, grid_avail, delivery_h);
    }
    // The tutorial's checklist, under the banners.
    DrawTutorialPanel(world, grid_min, delivery_h);
    DrawHintBar(ImVec2(grid_min.x, grid_min.y + grid_avail.y + ImGui::GetStyle().ItemSpacing.y), grid_avail.x);
}

// Sectors' raw resources that ran low, or out (`happened`, this frame's
// events): said over the grid, one sentence for each sector and kind, the
// ores of each named together. The map's amber counts show the same, for
// those who look.
static void ReportReserves(const World& world, const std::vector<Event>& happened) {
    std::string said;
    for (const EventKind kind : {EventKind::ReservesGone, EventKind::ReservesLow})
        for (int i = 0; i < world.get_map().size(); ++i) {
            std::vector<ItemKind> ores;
            for (const Event& e : happened)
                if (e.kind == kind && e.sector == i)
                    ores.push_back(e.item);
            if (ores.empty())
                continue;
            const Sector& sector = world.get_map().at(i);
            std::string list;
            for (std::size_t o = 0; o < ores.size(); ++o)
                list += (o == 0 ? "" : o + 1 == ores.size() ? " and " : ", ") + LowerItemName(ores[o]);
            const std::string where = i == kHomeSector ? "Home" : sector.name;
            said += (said.empty() ? "" : ". ") + where +
                    (kind == EventKind::ReservesGone ? " has run out of " + list
                     : ores.size() == 1 ? " is running low on " + list + ": " + Thousands(sector.left(ores[0])) + " left"
                                        : " is running low on " + list);
        }
    if (said.empty())
        return;
    if (said.find("run out") != std::string::npos)
        said += ". The star map (M) shows where there's more";
    SetMessage(said, theme::kWarnText);
}

void DrawPlaying(Screen& screen, World& world, bool& paused, const std::filesystem::path& blueprints_dir) {
    const std::vector<Event> events = world.take_events();
    PlayEventSounds(world, events);
    for (const Event& e : events)
        if (e.kind == EventKind::GhostBuilt || e.kind == EventKind::MarkRemoved)
            AddBuildBeam(e.ship, {e.x, e.y}, {e.w, e.h}, e.kind == EventKind::MarkRemoved);
    ReportReserves(world, events);
    BeginTutorialFrame(world);
    // The pause key (Escape, unless rebound) opens the pause menu, or closes
    // it again (or, there, the keyboard controls, then the settings); in the Shop, it closes the
    // encyclopedia looked up from there, then the Shop; first, though, it lets go of
    // the docking port armed, or puts the copy / paste tool away, or the
    // building picked to place, then
    // closes what's open, one at a time:
    // the Build a new ship window, the encyclopedia, the inventory, the
    // inspector, the keys overlay, the star map, the Blueprints window. Not when it closed a dropdown or tooltip popup:
    // ImGui already did that before we got here, so look at whether one was
    // open last frame.
    static bool popup_was_open = false;
    BlueprintUiState& bp = g_blueprints;
    static bool show_settings = false;  // the pause menu shows the settings
    static SettingsPage settings_page = SettingsPage::Main;
    if (!paused) {
        show_settings = false;
        settings_page = SettingsPage::Main;
    }
    if (ActionPressed(Action::Pause) && (paused || !popup_was_open)) {
        if (paused && CapturingKey()) {
            // The key list is waiting for a key: this is it.
        } else if (paused && show_settings && settings_page == SettingsPage::Keys) {
            settings_page = SettingsPage::Main;
        } else if (paused && show_settings) {
            show_settings = false;
        } else if (paused) {
            paused = false;
            PlayUi(audio::Sound::UiPanelClose);
        } else if (g_fleet.show_shop && g_encyclopedia.shown)
            ToggleEncyclopedia();  // looked up from the Shop: back to it
        else if (g_fleet.show_shop)
            CloseShop();
        else if (g_fleet.placing)
            g_fleet.placing.reset();
        else if (g_dock.ship)
            g_dock = {};
        else if (bp.tool != Tool::Build)
            LeaveBlueprintTool();
        else if (g_build.selected)
            g_build.selected.reset();
        else if (g_fleet.show_build)
            g_fleet.show_build = false;
        else if (g_encyclopedia.shown)
            ToggleEncyclopedia();
        else if (g_build.show_inventory)
            ToggleInventory();
        else if (g_build.inspected) {
            g_build.inspected.reset();
            g_build.inspected_building = nullptr;
        } else if (g_build.show_keys)
            g_build.show_keys = false;
        else if (g_map.shown)
            ShowStarMap(false);
        else if (bp.show_library)
            bp.show_library = false;
        else if (g_fleet.remote)
            LeaveRemoteView();
        else {
            paused = true;
            PlayUi(audio::Sound::UiPanelOpen);
        }
    }

    FleetShip& current = CurrentShip(world.get_fleet());
    // The ship under the mouse: the one shown, or one docked with it.
    FleetShip* hovered_ship = world.get_fleet().find(g_build.hover_ship);
    const std::vector<int> group = world.get_fleet().group(current.id);
    if (!hovered_ship || std::find(group.begin(), group.end(), hovered_ship->id) == group.end())
        hovered_ship = &current;
    Ship& hovered = hovered_ship->ship;
    StartJumpTransition(events, current.id);
    FollowActs(world.get_fleet().get_progress());
    if (!paused && !StoryScreenShowing() && !g_fleet.show_shop) {
        if (ActionPressed(Action::PreviousShip))
            CycleShip(world.get_fleet(), -1);
        if (ActionPressed(Action::NextShip))
            CycleShip(world.get_fleet(), 1);
        if (ActionPressed(Action::StarMap))
            ShowStarMap(!g_map.shown);
        if (ActionPressed(Action::RemoteView)) {
            if (g_fleet.remote)
                LeaveRemoteView();
            else
                ViewRemotely(current.id);
            ShowStarMap(false);
        }
        const std::vector<ItemKind> list = BuildList(world.get_fleet().get_pack());
        for (std::size_t i = 0; i < std::min<std::size_t>(list.size(), 9); ++i)
            if (ActionPressed(static_cast<Action>(static_cast<int>(Action::Build1) + static_cast<int>(i))))
                ToggleSelected(list[i]);
        if (ActionPressed(Action::Pick)) {
            // Over a building: pick it, as it faces and with its settings for
            // new ones. Anywhere else: build nothing.
            LeaveBlueprintTool();
            const Building* b =
                g_build.hover_cell && !g_map.shown ? hovered.building_at(*g_build.hover_cell) : nullptr;
            const std::optional<ItemKind> kind = b ? b->item_kind() : std::nullopt;
            if (kind && is_placeable(*kind)) {
                g_build.selected = kind;
                if (is_rotatable(*kind))
                    g_build.facing = turn_direction(b->facing(), g_build.hover_turns);  // as seen
                if (const std::optional<BuildingSettings> settings = SettingsOf(*b))
                    RememberSettings(*settings);
            } else {
                g_build.selected.reset();
            }
        }
        if (ActionPressed(Action::KeysList))
            g_build.show_keys = !g_build.show_keys;
        if (ActionPressed(Action::TurnViewLeft) && !g_map.shown)
            g_camera.turn_request -= 1;
        if (ActionPressed(Action::TurnViewRight) && !g_map.shown)
            g_camera.turn_request += 1;
        if (ActionPressed(Action::Rotate)) {
            // Shift turns it back the other way: three quarter turns, for a
            // blueprint.
            const bool back = ImGui::GetIO().KeyShift;
            bool turned = true;
            if (g_fleet.placing) {
                g_fleet.placing_turn += back ? -1 : 1;
            } else if (bp.tool != Tool::Paste || !bp.held) {
                g_build.facing = back ? rotated_ccw(g_build.facing) : rotated_cw(g_build.facing);
            } else if (bp.held->at) {
                SetMessage("A whole ship's copy goes where it was on its ship: it doesn't turn");
                turned = false;
            } else {
                for (int turns = back ? 3 : 1; turns > 0; --turns)
                    bp.held = rotated_cw(*bp.held);
            }
            if (turned)
                PlayUi(audio::Sound::BuildRotate);
        }
        if (ActionPressed(Action::Copy)) {
            LeaveBlueprintTool();
            bp.tool = Tool::Copy;
        }
        if (ActionPressed(Action::Paste)) {
            if (bp.clipboard)
                HoldBlueprint(*bp.clipboard);
            else
                SetMessage(std::string("Nothing copied yet: ") + KeyName(Action::Copy) + " copies an area");
        }
        if (ActionPressed(Action::Blueprints))
            bp.show_library = !bp.show_library;
        // While something is inspected, the inventory key closes the
        // inspector instead.
        if (ActionPressed(Action::Inventory)) {
            if (g_build.inspected) {
                g_build.inspected.reset();
                g_build.inspected_building = nullptr;
                PlayUi(audio::Sound::UiPanelClose);
            } else {
                ToggleInventory();
            }
        }
        if (ActionPressed(Action::Encyclopedia))
            LookUpOrToggleEncyclopedia(hovered);
        if (ActionPressed(Action::Undo) && !g_map.shown)
            UndoBuildAction(world, hovered_ship->id);
    }

    // The mouse wheel zooms the grid; it never scrolls the page. The Shop
    // takes the whole page while it's open (and the game is paused).
    BeginFullscreenPage("##playing", ImGuiWindowFlags_NoScrollWithMouse);
    if (g_fleet.show_shop) {
        g_build.hover_cell.reset();
        DrawShopScreen(world);
    } else {
        DrawGamePage(world, paused);
    }
    FleetShip& shown = CurrentShip(world.get_fleet());
    if (!paused) {
        if (!g_fleet.show_shop) {
            DrawBlueprintLibrary(blueprints_dir);
            DrawBuildShipWindow(world, shown);
            DrawInspectorWindow(world, shown);
            DrawInventoryWindow(world);
        }
        DrawEncyclopediaWindow(world, shown);
        DrawKeysWindow();
    }
    const float fh = ImGui::GetFrameHeight();
    // An act just done (or the tutorial's intro or outro): its story, over
    // everything. The tutorial's outro can leave for the main menu.
    if (DrawStoryScreen()) {
        paused = false;
        LeaveGame(screen);
    }
    popup_was_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    // Close the undo actions made this frame, unless something is still
    // held down (a drag on the grid, a field being typed in): that goes on
    // as the same action.
    if (!ImGui::IsAnyItemActive())
        CommitBuildActions(world.get_fleet());

    // The pause menu: a modal over the game, which dims it and takes the
    // mouse while it is open.
    constexpr const char* kPausePopup = "Paused";
    if (paused && !ImGui::IsPopupOpen(kPausePopup))
        ImGui::OpenPopup(kPausePopup);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(kPausePopup, nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        theme::DecorateWindow();
        const ImVec2 button_size = {fh * 8.0f, fh * 1.6f};
        if (show_settings) {
            theme::SectionHeading(SettingsHeading(settings_page));
            DrawSettingsPage(settings_page, button_size, std::min(fh * 16.0f, viewport->WorkSize.y * 0.6f));
            ImGui::Spacing();
            if (theme::Button("Back", button_size)) {
                if (settings_page == SettingsPage::Keys)
                    settings_page = SettingsPage::Main;
                else
                    show_settings = false;
            }
        } else {
            if (theme::PrimaryButton("Resume", button_size)) {
                paused = false;
                PlayUi(audio::Sound::UiPanelClose);
            }
            if (theme::Button("Settings", button_size))
                show_settings = true;
            if (theme::Button("Main menu", button_size)) {
                paused = false;
                LeaveGame(screen);
            }
        }
        if (!paused)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    // What the player did for the tutorial, and its arrow, over it all.
    EndTutorialFrame(world, !paused && !StoryScreenShowing());
    ImGui::End();
}
