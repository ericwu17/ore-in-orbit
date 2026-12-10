// ui.cpp — the game screen (DrawPlaying): the build palette, the grid or
// the star map, and the craft panel side by side, the fleet's tabs over
// them and the hint bar under them, banners and toasts over the grid, the
// windows over it all (the inspector, the keys), the pause menu and the
// fleet-lost screen. Its parts are in
// the other ui_*.cpp files (see ui_internal.h).
#include "ui/ui.h"
#include "ui/ui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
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
// in `color`, and `subtitle` under it. At the top of the grid, or with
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
    const ImVec2 ss = ImGui::CalcTextSize(subtitle);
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

// The banner over the grid when dispatches come in from Home (see
// sim/war.h): the game it follows (its progress), how many it last saw,
// what it announces, and until when (ImGui::GetTime()) it shows.
struct DispatchBanner {
    const Progress* progress = nullptr;
    std::size_t seen = 0;
    std::string title;
    std::string subtitle;
    double until = 0.0;
};
DispatchBanner g_dispatch_banner;

// Announces new dispatches in the War log, as DrawDeliveryBanner does a
// delivery, `offset` under it: an act done (and the next one's orders), or
// a new game's first orders. Returns its height (0 when there's none).
float DrawDispatchBanner(const Progress& progress, ImVec2 grid_min, ImVec2 grid_size, bool over_map, float offset) {
    const std::vector<Dispatch> log = war_log(progress);
    DispatchBanner& banner = g_dispatch_banner;
    if (banner.progress != &progress) {
        // A new or loaded game: nothing to announce, but a new game's orders.
        banner = {&progress, progress.done_count() == 0 ? 0 : log.size(), "", "", 0.0};
    }
    if (log.size() > banner.seen) {
        const Dispatch& last = log.back();
        bool report = false;
        int done_act = -1;
        for (std::size_t i = banner.seen; i < log.size(); ++i)
            if (log[i].report) {
                report = true;
                done_act = log[i].act;
            }
        const std::string see = std::string("Read it in the War log (") + KeyName(Action::WarLog) + ")";
        if (report) {
            banner.title = std::string("ACT COMPLETE: ") + war_acts()[static_cast<std::size_t>(done_act)].name;
            banner.subtitle = last.report ? "The war goes on through the quotas. " + see
                                          : std::string("New orders from Home: ") + last.title() + ". " + see;
        } else {
            banner.title = std::string("ORDERS FROM HOME: ") + last.title();
            banner.subtitle = see;
        }
        banner.until = ImGui::GetTime() + 7.0;
    }
    banner.seen = log.size();
    if (ImGui::GetTime() >= banner.until)
        return 0.0f;
    if (over_map) {
        banner.until = ImGui::GetTime() + 7.0;
        return 0.0f;
    }
    return DrawBanner(banner.title.c_str(), banner.subtitle.c_str(), theme::kTeal, theme::kTeal, false, grid_min,
                      grid_size, false, offset);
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

// A number in [0, 1) from `i` and `salt`, the same every frame: where a
// streak runs, how long and how fast it is.
float Hash01(std::uint32_t i, std::uint32_t salt) {
    std::uint32_t x = i * 0x9E3779B1u ^ salt * 0x85EBCA77u;
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 12;
    x *= 0x297A2D39u;
    x ^= x >> 15;
    return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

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
    const char* subtitle = sector.hostile()  ? "Hostile contact!"
                           : sector.cleared() ? "Cleared of hostiles"
                                              : "No hostiles here";
    DrawBanner(title.c_str(), subtitle, sector.hostile() ? theme::kBad : theme::kTeal,
               sector.hostile() ? theme::kBad : theme::kTeal, false, grid_min, grid_size, false,
               offset > 0.0f ? offset + ImGui::GetFrameHeight() * 0.3f : 0.0f);
}

// While the ship shown is in transit, a banner at the top of the grid:
// where it's bound and how long till it arrives, `offset` under any other
// banner there. Returns its height (0 when it's not in transit).
float DrawTransitBanner(const World& world, const FleetShip& ship, ImVec2 grid_min, ImVec2 grid_size, float offset) {
    if (!ship.transit)
        return 0.0f;
    const Sector& to = world.get_map().at(ship.transit->to);
    const Tick now = world.get_tick();
    const Tick left = ship.transit->arrives > now ? ship.transit->arrives - now : 0;
    const std::string title = "IN TRANSIT: " + to.name;
    const std::string subtitle =
        "Arrives in " + std::to_string((left + kTicksPerSecond - 1) / kTicksPerSecond) +
        " s. Nothing to gather and no trade on the way; the machines run on what's aboard.";
    return DrawBanner(title.c_str(), subtitle.c_str(), theme::kTeal, theme::kTeal, false, grid_min, grid_size, false,
                      offset > 0.0f ? offset + ImGui::GetFrameHeight() * 0.3f : 0.0f);
}

// The fight, along the bottom of the grid: the enemy the ship shown is
// fighting, and what its weapons go after. Returns its height (0 when
// there's none).
float DrawBattleBanner(const World& world, const FleetShip& ship, ImVec2 grid_min, ImVec2 grid_size) {
    const Engagement* fight = world.fight_of(ship);
    if (!fight)
        return 0.0f;
    const EnemyDesign& design = fight->design();
    const std::string title = std::string("UNDER FIRE: ") + design.name;
    static constexpr const char* kGroups[] = {"weapons", "shields", "engines", "bridge", "industry"};
    std::string subtitle = "It aims for your ";
    for (std::size_t i = 0; i < design.priorities.size(); ++i)
        subtitle += std::string(i == 0 ? "" : i + 1 == design.priorities.size() ? ", then " : ", ") +
                    kGroups[static_cast<std::size_t>(design.priorities[i])];
    subtitle += ".";
    return DrawBanner(title.c_str(), subtitle.c_str(), theme::kBad, theme::kBad, true, grid_min, grid_size, true);
}

// What beaten enemies left, waiting for the player to acknowledge it,
// oldest first.
std::deque<Salvage> g_salvage;

// Takes what beaten enemies left from `world` and shows the oldest not yet
// acknowledged: a window centered over the grid listing what was taken
// aboard, which stays up until the player clicks Take it.
void DrawSalvageWindow(World& world, ImVec2 grid_min, ImVec2 grid_size) {
    for (Salvage& s : world.take_salvage())
        g_salvage.push_back(std::move(s));
    if (g_salvage.empty())
        return;
    const Salvage& s = g_salvage.front();
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetNextWindowPos(ImVec2(grid_min.x + grid_size.x * 0.5f, grid_min.y + grid_size.y * 0.4f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(fh * 14.0f, 0.0f), ImVec2(std::max(fh * 14.0f, grid_size.x * 0.9f),
                                                                       std::max(fh * 8.0f, grid_size.y * 0.9f)));
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                                       ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##salvage", nullptr, flags)) {
        const std::string title = std::string("ENEMY DESTROYED: ") + enemy_design(s.enemy).name;
        ImGui::TextColored(theme::kGood, "%s", title.c_str());
        const FleetShip* to = world.get_fleet().find(s.ship);
        ImGui::TextColored(theme::kTextDim, "Salvage taken aboard%s%s:", to ? " " : "", to ? to->name.c_str() : "");
        ImGui::Separator();
        for (const ItemKind w : s.found)
            ImGui::TextColored(theme::kWarnText, "New weapon found: %s (its ammunition can now be made)",
                               item_name(w));
        for (const ItemStack& item : s.items) {
            const bool found = std::find(s.found.begin(), s.found.end(), item.kind) != s.found.end();
            AmountLine(ItemIcon(item.kind), std::to_string(item.count), found ? theme::kWarnText : theme::kText,
                       true);
        }
        ImGui::Separator();
        if (g_salvage.size() > 1)
            ImGui::TextColored(theme::kTextDim, "%zu more salvaged after this", g_salvage.size() - 1);
        if (theme::PrimaryButton("Take it", ImVec2(fh * 6.0f, 0.0f))) {
            PlayUi(s.found.empty() ? audio::Sound::CombatSalvage : audio::Sound::CombatWeaponFound);
            g_salvage.pop_front();
        }
    }
    ImGui::End();
}

// The last message (SetMessage), for a few seconds after it's set: a toast
// centered over the bottom of the grid, `above` pixels higher (over the
// battle banner), fading out at the end.
void DrawToast(ImVec2 grid_min, ImVec2 grid_size, float above) {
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
                     grid_min.y + grid_size.y - h - fh * 0.6f - (above > 0.0f ? above + fh * 0.4f : 0.0f));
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
    g_dispatch_banner = {};
    g_war = {};
    g_jump = {};
    g_salvage.clear();
    g_build.craft_in_fight = false;  // the next game's first fight opens on the enemy
    g_build.inspected.reset();
    g_build.inspected_building = nullptr;
    LeaveBlueprintTool();  // the clipboard stays, to paste into another game
    g_blueprints.show_library = false;
    g_build.show_keys = false;
    g_settings = {};
    g_undo.clear();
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
// something now, for the tool in hand, and the "Keys" button that opens
// the overlay of all of them.
void DrawHintBar(ImVec2 min, float width) {
    const float fh = ImGui::GetFrameHeight();
    const BlueprintUiState& bp = g_blueprints;
    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("##hints", ImVec2(width, fh), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const std::string keys_label = std::string(KeyName(Action::KeysList)) + " Keys";
    const float keys_w = ImGui::CalcTextSize(keys_label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::PushClipRect(min, ImVec2(min.x + width - keys_w - ImGui::GetStyle().ItemSpacing.x, min.y + fh), true);
    ImGui::SetCursorPosY((fh - ImGui::GetTextLineHeight()) * 0.5f);
    if (g_map.shown) {
        Hint("LMB", "sector details");
        Hint("Drag", "pan");
        Hint(PanKeys().c_str(), "pan");
        Hint("Wheel", "zoom");
        Hint(KeyName(Action::StarMap), "back to the ship");
    } else if (bp.tool == Tool::Copy) {
        Hint("Drag", "box over what to copy");
        Hint("RMB", "stop");
        Hint(KeyName(Action::Pause), "stop");
    } else if (bp.tool == Tool::Paste) {
        Hint("LMB", "paste");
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
        Hint("LMB", "build");
        Hint("RMB", "remove");
        if (is_rotatable(*g_build.selected)) {
            std::string facing = std::string("turn (now ") + DirectionName(g_build.facing) + ")";
            Hint(TurnKeys().c_str(), facing.c_str());
        }
        Hint(KeyName(Action::Pick), "pick / build nothing");
        Hint("Shift", "settings");
    } else {
        Hint("LMB", "inspect");
        Hint("RMB", "remove");
        Hint(KeyName(Action::Pick), "pick the building under the mouse");
        Hint(BuildKeys().c_str(), "build");
        Hint(("Drag, " + PanKeys()).c_str(), "pan");
        Hint("Shift", "settings");
    }
    ImGui::PopClipRect();
    ImGui::SetCursorPos(ImVec2(width - keys_w, 0.0f));
    if (theme::SegmentedButton(keys_label.c_str(), g_build.show_keys, ImVec2(keys_w, fh)))
        g_build.show_keys = !g_build.show_keys;
    ImGui::SetItemTooltip("Every key and mouse control (%s)", KeyName(Action::KeysList));
    ImGui::EndChild();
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
    const std::string build = BuildKeys();
    const std::string turn = TurnKeys();
    const std::string pan = PanKeys() + ", MMB drag";
    const std::string ships = std::string(KeyName(Action::PreviousShip)) + " / " + KeyName(Action::NextShip);
    const struct {
        const char* key;
        const char* does;
    } rows[] = {
        {"LMB / drag", "Build the selected item; belts face the way you drag"},
        {"LMB a building", "Inspect it: a machine's recipe, a collector's target, a sorter's filter"},
        {"RMB / drag", "Remove buildings (refunded)"},
        {"Shift+RMB", "Copy a building's settings"},
        {"Shift+LMB / drag", "Paste them onto buildings that can take them"},
        {"Wheel", "Zoom"},
        {pan.c_str(), "Pan (on the ship and the star map)"},
        {"LMB drag", "Pan, with nothing selected to build (on the star map: always)"},
        {build.c_str(), "Pick the item to build (again: build nothing)"},
        {"RMB a palette icon", "Hand-craft one (Shift: 5)"},
        {turn.c_str(), "Turn what you're building, or the blueprint"},
        {KeyName(Action::Pick), "Pick the building under the mouse, or build nothing"},
        {KeyName(Action::Copy), "Copy an area (drag a box)"},
        {KeyName(Action::Paste), "Pick the last copy up to paste"},
        {KeyName(Action::Undo), "Undo the last build: placing, removing, a paste or a settings change"},
        {KeyName(Action::Blueprints), "Blueprint library"},
        {KeyName(Action::Encyclopedia), "Encyclopedia (over a building: look it up)"},
        {KeyName(Action::WarLog), "War log: the war effort's briefings and reports"},
        {KeyName(Action::StarMap), "Star map"},
        {ships.c_str(), "Previous / next ship"},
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
                       "The pause menu's Settings change the keys.");
    ImGui::PopTextWrapPos();
    ImGui::End();
}

// The end of a game whose fleet is lost: the news, and the way out.
void DrawFleetLost(Screen& screen) {
    BeginFullscreenPage("##fleet_lost");
    DrawPageStarfield();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetCursorPosY(viewport->WorkSize.y * 0.35f);
    // A band of red hazard stripes right across the screen, behind the news.
    const ImVec2 band_min(viewport->WorkPos.x, ImGui::GetCursorScreenPos().y - fh * 0.5f);
    theme::DrawHazardStripes(ImGui::GetWindowDrawList(), band_min,
                             ImVec2(band_min.x + viewport->WorkSize.x, band_min.y + fh * 0.4f), theme::kBad, 0.8f);
    ImGui::Dummy(ImVec2(0.0f, fh * 0.2f));
    theme::PushMono(theme::kFontHuge);
    CenteredText("FLEET LOST", theme::kBad);
    theme::PopMono();
    CenteredText("Every ship's bridge has been destroyed.", theme::kText);
    CenteredText("Load the last save (from a minute ago, at most) to try again.", theme::kTextDim);
    ImGui::Dummy(ImVec2(0.0f, fh));
    const ImVec2 button(fh * 8.0f, fh * 1.6f);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - button.x) * 0.5f);
    if (theme::PrimaryButton("Main menu", button) || ShortcutPressed(ImGuiKey_Escape))
        LeaveGame(screen);
    ImGui::End();
}

}  // namespace

}  // namespace ui

// ui.h's screens are global; the helpers they use are in namespace ui.
using namespace ui;

void DrawPlaying(Screen& screen, World& world, bool& paused, const std::filesystem::path& blueprints_dir) {
    const std::vector<Event> events = world.take_events();
    PlayEventSounds(world, events);
    // Resources running out where the fleet is, said over the grid (all
    // of them at once, if more than one did).
    std::string run_out;
    for (const Event& e : events)
        if (e.kind == EventKind::ResourceRunOut)
            run_out += (run_out.empty() ? "" : "; ") + world.get_map().at(e.sector).name + " has run out of " +
                       LowerItemName(e.item);
    // A fight starting somewhere the player isn't looking (another ship's
    // sector, or anywhere while the star map is up): say so, not just the
    // ship's tab turning red. Over the run-out message, if both happened.
    std::string attacked;
    {
        Fleet& fleet = world.get_fleet();
        const FleetShip* viewed = fleet.find(g_fleet.current);
        for (const Event& e : events) {
            if (e.kind != EventKind::EnemyEngaged)
                continue;
            if (!g_map.shown && viewed && viewed->sector == e.sector)
                continue;
            const FleetShip* s = fleet.find(e.ship);
            if (!s)
                continue;
            attacked += (attacked.empty() ? "" : "; ") + s->name + " is under attack in " +
                        world.get_map().at(e.sector).name + "!";
        }
    }
    if (!run_out.empty())
        SetMessage(run_out + ": find more in another sector", theme::kWarnText);
    if (!attacked.empty())
        SetMessage(attacked + " Click its tab to see the fight", theme::kBad);
    if (world.fleet_lost()) {
        paused = false;
        DrawFleetLost(screen);
        return;
    }
    // The pause key (Escape, unless rebound) opens the pause menu, or closes
    // it again (or, there, the settings); first, though, it puts
    // the copy / paste tool away, or the building picked to place, then
    // closes what's open, one at a time:
    // the Send cargo window, the Build a new ship window, the Shop, the
    // encyclopedia, the inspector, the keys overlay, the star map, the
    // Blueprints window. Not when it closed a dropdown or tooltip popup:
    // ImGui already did that before we got here, so look at whether one was
    // open last frame.
    static bool popup_was_open = false;
    BlueprintUiState& bp = g_blueprints;
    static bool show_settings = false;  // the pause menu shows the settings
    if (!paused)
        show_settings = false;
    if (ActionPressed(Action::Pause) && (paused || !popup_was_open)) {
        if (paused && CapturingKey()) {
            // The key list is waiting for a key: this is it.
        } else if (paused && show_settings) {
            show_settings = false;
        } else if (paused) {
            paused = false;
            PlayUi(audio::Sound::UiPanelClose);
        } else if (bp.tool != Tool::Build)
            LeaveBlueprintTool();
        else if (g_build.selected)
            g_build.selected.reset();
        else if (g_fleet.show_send)
            g_fleet.show_send = false;
        else if (g_fleet.show_route)
            g_fleet.show_route = false;
        else if (g_fleet.show_build)
            g_fleet.show_build = false;
        else if (g_fleet.show_shop)
            g_fleet.show_shop = false;
        else if (g_encyclopedia.shown)
            ToggleEncyclopedia();
        else if (g_war.shown)
            ToggleWarLog();
        else if (g_build.inspected) {
            g_build.inspected.reset();
            g_build.inspected_building = nullptr;
        } else if (g_build.show_keys)
            g_build.show_keys = false;
        else if (g_map.shown)
            ShowStarMap(false);
        else if (bp.show_library)
            bp.show_library = false;
        else {
            paused = true;
            PlayUi(audio::Sound::UiPanelOpen);
        }
    }

    FleetShip& current = CurrentShip(world.get_fleet());
    Ship& ship = current.ship;
    StartJumpTransition(events, current.id);
    if (!paused) {
        if (ActionPressed(Action::PreviousShip))
            CycleShip(world.get_fleet(), -1);
        if (ActionPressed(Action::NextShip))
            CycleShip(world.get_fleet(), 1);
        if (ActionPressed(Action::StarMap))
            ShowStarMap(!g_map.shown);
        const std::vector<ItemKind> list = BuildList(ship);
        for (std::size_t i = 0; i < std::min<std::size_t>(list.size(), 9); ++i)
            if (ActionPressed(static_cast<Action>(static_cast<int>(Action::Build1) + static_cast<int>(i))))
                ToggleSelected(list[i]);
        if (ActionPressed(Action::Pick)) {
            // Over a building: pick it, as it faces and with its settings for
            // new ones. Anywhere else: build nothing.
            LeaveBlueprintTool();
            const Building* b =
                g_build.hover_cell && !g_map.shown ? ship.building_at(*g_build.hover_cell) : nullptr;
            const std::optional<ItemKind> kind = b ? b->item_kind() : std::nullopt;
            if (kind && is_placeable(*kind)) {
                g_build.selected = kind;
                if (is_rotatable(*kind))
                    g_build.facing = b->facing();
                if (const std::optional<BuildingSettings> settings = SettingsOf(*b))
                    RememberSettings(*settings);
            } else {
                g_build.selected.reset();
            }
        }
        if (ActionPressed(Action::KeysList))
            g_build.show_keys = !g_build.show_keys;
        if (ActionPressed(Action::Rotate)) {
            // Shift turns it back the other way: three quarter turns, for a
            // blueprint.
            const bool back = ImGui::GetIO().KeyShift;
            if (bp.tool != Tool::Paste || !bp.held) {
                g_build.facing = back ? rotated_ccw(g_build.facing) : rotated_cw(g_build.facing);
            } else {
                for (int turns = back ? 3 : 1; turns > 0; --turns)
                    bp.held = rotated_cw(*bp.held);
            }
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
        if (ActionPressed(Action::Encyclopedia))
            LookUpOrToggleEncyclopedia(ship);
        if (ActionPressed(Action::WarLog))
            ToggleWarLog();
        if (ActionPressed(Action::Undo) && !g_map.shown)
            UndoBuildAction(ship, current.id);
    }

    // The mouse wheel zooms the grid; it never scrolls the page.
    BeginFullscreenPage("##playing", ImGuiWindowFlags_NoScrollWithMouse);
    const float fh = ImGui::GetFrameHeight();
    const float gap = ImGui::GetStyle().WindowPadding.x * 2.0f;
    const float palette_w = fh * 11.0f;
    // In a fight the right-hand column widens to hold the enemy's ship.
    const bool in_fight = world.fight_of(current) != nullptr;
    const float craft_w = fh * (in_fight ? 20.0f : 12.0f);
    DrawBuildPalette(ship, palette_w);
    ImGui::SameLine(0.0f, gap);
    const ImVec2 column_min = ImGui::GetCursorScreenPos();
    ImVec2 column_avail = ImGui::GetContentRegionAvail();
    column_avail.x = std::max(0.0f, column_avail.x - craft_w - gap);
    // The middle column: the fleet's tabs, the grid under them, and the
    // hint bar under that.
    DrawFleetStrip(world);
    const float strip_h = fh + ImGui::GetStyle().ItemSpacing.y;
    const ImVec2 grid_min(column_min.x, column_min.y + strip_h);
    const ImVec2 grid_avail(column_avail.x, std::max(0.0f, column_avail.y - strip_h * 2.0f));
    ImGui::SetCursorScreenPos(grid_min);
    // The strip may have switched ships, or renamed this one.
    FleetShip& shown = CurrentShip(world.get_fleet());
    // In a fight (the shown ship's), the enemy's panel in the right-hand
    // column. Only when the column was laid out for one, so a frame where
    // the strip switches ships doesn't squeeze it into the narrow width.
    const Engagement* fight = in_fight ? world.fight_of(shown) : nullptr;
    if (g_map.shown) {
        g_build.hover_cell.reset();
        DrawStarMap(world, shown, grid_avail);
    } else {
        DrawShipGrid(shown.ship, shown.id, fight, world.get_tick(), grid_avail);
    }
    float delivery_h = DrawDeliveryBanner(world.get_fleet().get_progress(), grid_min, grid_avail, g_map.shown);
    delivery_h += DrawDispatchBanner(world.get_fleet().get_progress(), grid_min, grid_avail, g_map.shown, delivery_h);
    const float battle_h = g_map.shown ? 0.0f : DrawBattleBanner(world, shown, grid_min, grid_avail);
    DrawToast(grid_min, grid_avail, battle_h);
    // The jump over all of that, then where the ship came out.
    if (!g_map.shown) {
        delivery_h += DrawTransitBanner(world, shown, grid_min, grid_avail, delivery_h);
        DrawJumpTransition(shown.id, grid_min, grid_avail);
        DrawJumpBanner(world, shown.id, grid_min, grid_avail, delivery_h);
    }
    DrawSalvageWindow(world, grid_min, grid_avail);
    DrawHintBar(ImVec2(grid_min.x, grid_min.y + grid_avail.y + ImGui::GetStyle().ItemSpacing.y), grid_avail.x);
    ImGui::SetCursorScreenPos(ImVec2(column_min.x + column_avail.x + gap, column_min.y));
    if (fight) {
        // The right-hand column: the enemy, or (picked) the craft panel.
        const float half = (craft_w - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (theme::SegmentedButton("Enemy", !g_build.craft_in_fight, ImVec2(half, 0.0f))) {
            g_build.craft_in_fight = false;
            PlayUi(audio::Sound::UiTabSwitch);
        }
        ImGui::SameLine();
        if (theme::SegmentedButton("Ship", g_build.craft_in_fight, ImVec2(half, 0.0f))) {
            g_build.craft_in_fight = true;
            PlayUi(audio::Sound::UiTabSwitch);
        }
        ImGui::SetItemTooltip("The deliveries, fleet, craft queue and hand-crafting");
        ImGui::SetCursorScreenPos(ImVec2(column_min.x + column_avail.x + gap, column_min.y + strip_h));
        if (g_build.craft_in_fight)
            DrawCraftPanel(world, shown, craft_w);
        else
            DrawEnemyPanel(world, shown, ImVec2(craft_w, ImGui::GetContentRegionAvail().y));
    } else {
        DrawCraftPanel(world, shown, craft_w);
    }
    if (!paused) {
        DrawBlueprintLibrary(blueprints_dir);
        DrawSendCargoWindow(world, shown);
        DrawRouteWindow(world, shown);
        DrawBuildShipWindow(world, shown);
        DrawShopWindow(world);
        DrawEncyclopediaWindow(world, shown);
        DrawWarLogWindow(world);
        DrawInspectorWindow(world.get_fleet(), shown);
        DrawKeysWindow();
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
        const ImVec2 button_size = {fh * 8.0f, fh * 1.6f};
        if (show_settings) {
            theme::SectionHeading("Keys");
            DrawKeyBindings(std::min(fh * 16.0f, viewport->WorkSize.y * 0.6f));
            ImGui::Spacing();
            if (ImGui::Button("Back", button_size))
                show_settings = false;
        } else {
            if (theme::PrimaryButton("Resume", button_size)) {
                paused = false;
                PlayUi(audio::Sound::UiPanelClose);
            }
            if (ImGui::Button("Settings", button_size))
                show_settings = true;
            if (ImGui::Button("Main menu", button_size)) {
                paused = false;
                LeaveGame(screen);
            }
            ImGui::Spacing();
            ImGui::TextColored(theme::kTextDim, "Volume");
            VolumeSliders(button_size.x - ImGui::CalcTextSize("Effects").x - ImGui::GetStyle().ItemInnerSpacing.x);
        }
        if (!paused)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::End();
}
