// ui_tutorial.cpp — the tutorial on screen (see sim/tutorial.h): the
// checklist panel over the grid's top-left corner, and the pulsing outline
// and arrow pointing at what the task under way is done with.
//
// Widgets that a task can point at report where they are each frame
// (TutorialAnchor), but only the ones the task wants (TutorialWants): the
// task's list of anchors, best first, is worked out at the start of the
// frame (AnchorsFor), and the first of them reported is pointed at, at its
// end. What only the UI sees the player do (zoom, open the Shop...) is
// queued as it happens and sent to the World at the end of the frame.
#include "ui/ui.h"
#include "ui/ui_internal.h"

#include "sim/deliveries.h"
#include "sim/war.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ui {

namespace {

using Kind = AnchorId::Kind;

struct Anchor {
    AnchorId id;
    ImVec2 min;
    ImVec2 max;
};

struct TutorialUiState {
    // The tutorial followed (null in a normal game), and whether it was
    // finished when last seen: the outro shows when it becomes so.
    const Tutorial* followed = nullptr;
    bool was_finished = false;
    // What the task under way points at, best first; and where those of
    // them reported this frame are.
    std::vector<AnchorId> wanted;
    std::vector<Anchor> anchors;
    // Said in the panel in place of an arrow ("Currency: 3 of 5...").
    std::string note;
    // What the player did this frame, for the World at its end.
    std::vector<TutorialSignal> signals;
    std::optional<int> selected_sector;
    std::optional<JumpResult> jump_failed;
    std::optional<BuildResult> build_failed;
    // The panel: folded to its title bar, asking whether to skip the step,
    // and where it was drawn this frame (if it was).
    bool folded = false;
    bool asking_skip = false;
    std::size_t asking_step = 0;  // the step asked about
    bool panel_shown = false;
    ImVec2 panel_min;
    ImVec2 panel_max;
};
TutorialUiState g_tutorial;

bool Matches(const AnchorId& wanted, const AnchorId& reported) {
    return wanted.kind == reported.kind && (wanted.index == -1 || wanted.index == reported.index) &&
           (wanted.item == ItemKind::Count || wanted.item == reported.item) &&
           (wanted.cell.x == -1 || wanted.cell.x == reported.cell.x) &&
           (wanted.cell.y == -1 || wanted.cell.y == reported.cell.y);
}

// --- What each task points at ---

AnchorId At(Kind kind) {
    return {.kind = kind};
}
AnchorId ItemAt(Kind kind, ItemKind item) {
    return {.kind = kind, .item = item};
}
AnchorId IndexAt(Kind kind, int index) {
    return {.kind = kind, .index = index};
}
AnchorId BridgeOf(int ship) {
    return {.kind = Kind::GridBridge, .index = ship};
}
AnchorId BuildingAt(int ship, GridPos cell) {
    return {.kind = Kind::GridBuilding, .index = ship, .cell = cell};
}

// The first building of ship `s` (its top-left cell) for which `f` holds.
template <typename F>
std::optional<GridPos> FindBuilding(const FleetShip& s, F f) {
    for (const GridPos p : s.ship.placement_order())
        if (const Building* b = s.ship.building_anchored_at(p); b && f(*b))
            return p;
    return std::nullopt;
}

// A machine of kind `kind`, and what it makes (nothing without a recipe).
bool IsKind(const Building& b, ItemKind kind) {
    return b.item_kind() == kind;
}
std::optional<ItemKind> Makes(const Building& b) {
    const auto* m = dynamic_cast<const Machine*>(&b);
    if (!m || !m->get_recipe())
        return std::nullopt;
    return m->get_recipe()->outputs.front().kind;
}

// The first ship of the fleet besides the flagship, if there's one.
const FleetShip* SecondShip(const World& world) {
    const auto& ships = world.get_fleet().get_ships();
    return ships.size() >= 2 ? ships[1].get() : nullptr;
}

// Building a machine of kind `kind` that makes `product`: its recipe, in
// the inspector, if one of its kind on the flagship makes something else;
// else that machine on the grid; else its palette slot.
std::vector<AnchorId> MachineFor(const World& world, ItemKind kind, std::initializer_list<ItemKind> products) {
    const FleetShip& flag = world.get_fleet().flagship();
    const auto right = [&](const Building& b) {
        const std::optional<ItemKind> out = Makes(b);
        return out && std::find(products.begin(), products.end(), *out) != products.end();
    };
    if (FindBuilding(flag, [&](const Building& b) { return IsKind(b, kind) && right(b); }))
        return {};
    if (const std::optional<GridPos> p = FindBuilding(flag, [&](const Building& b) { return IsKind(b, kind); }))
        return {ItemAt(Kind::InspectorRecipe, kind), BuildingAt(flag.id, *p)};
    return {ItemAt(Kind::PaletteSlot, kind), At(Kind::BuildTab)};
}

// Building a belt: its palette slot until it's picked, then the bridge.
std::vector<AnchorId> BeltTo(const World& world, int ship) {
    (void)world;
    if (g_build.selected != ItemKind::TransportBelt)
        return {ItemAt(Kind::PaletteSlot, ItemKind::TransportBelt), At(Kind::BuildTab), BridgeOf(ship)};
    return {BridgeOf(ship)};
}

// Aiming a collector of the flagship's at `ore`.
std::vector<AnchorId> AimAt(const World& world, ItemKind ore) {
    const FleetShip& flag = world.get_fleet().flagship();
    const std::optional<GridPos> p = FindBuilding(flag, [&](const Building& b) {
        const auto* c = dynamic_cast<const Collector*>(&b);
        return c && c->get_target() != ore;
    });
    if (!p)
        return {};
    return {ItemAt(Kind::InspectorTarget, ItemKind::AsteroidCollector), BuildingAt(flag.id, *p)};
}

// Jumping the flagship to `sector`: its Jump button, the sector on the map,
// the map.
std::vector<AnchorId> JumpTo(int sector) {
    return {IndexAt(Kind::MapJump, sector), IndexAt(Kind::MapSector, sector), At(Kind::TopBarMap)};
}

std::vector<AnchorId> AnchorsFor(const World& world, std::string_view step, std::string_view task,
                                 std::string& note) {
    const Fleet& fleet = world.get_fleet();
    const FleetShip& flag = fleet.flagship();
    const Tutorial& tutorial = *world.get_tutorial();
    const FleetShip* second = SecondShip(world);
    const auto docked_port = AnchorId{.kind = Kind::GridPort, .cell = {-1, 1}};
    const auto free_port = AnchorId{.kind = Kind::GridPort, .cell = {-1, 0}};

    if (step == "look_around")
        return {At(Kind::HintBar)};
    if (step == "starting_kit")
        return {At(Kind::CargoTab), BridgeOf(flag.id)};
    if (step == "first_collector") {
        if (task == "place_collector")
            return {ItemAt(Kind::PaletteSlot, ItemKind::AsteroidCollector), At(Kind::BuildTab)};
        return BeltTo(world, flag.id);
    }
    if (step == "smelting") {
        if (task == "place_furnace")
            return MachineFor(world, ItemKind::SolarFurnace, {ItemKind::IronPlate});
        if (task == "aim_copper")
            return AimAt(world, ItemKind::CopperOre);
        const ItemKind plate = task == "iron_plates" ? ItemKind::IronPlate : ItemKind::CopperPlate;
        std::vector<AnchorId> furnace = MachineFor(world, ItemKind::SolarFurnace, {plate});
        return furnace.empty() ? BeltTo(world, flag.id) : furnace;
    }
    if (step == "hand_crafting") {
        const ItemKind item = task == "craft_gear" ? ItemKind::Gear : ItemKind::Circuit;
        return {ItemAt(Kind::CraftTabItem, item), At(Kind::CraftTab)};
    }
    if (step == "assembly") {
        std::vector<AnchorId> fab = MachineFor(world, ItemKind::FabricatorMk1, {ItemKind::Gear, ItemKind::Circuit});
        if (!fab.empty() || task == "place_fabricator")
            return fab;
        if (const std::optional<GridPos> p =
                FindBuilding(flag, [](const Building& b) { return IsKind(b, ItemKind::FabricatorMk1); }))
            return {BuildingAt(flag.id, *p)};
        return {};
    }
    if (step == "first_delivery") {
        if (task == "place_provider")
            return {ItemAt(Kind::PaletteSlot, ItemKind::Provider), At(Kind::BuildTab)};
        return {At(Kind::TopBarDeliveries)};
    }
    if (step == "shop") {
        if (task == "open_shop")
            return {At(Kind::TopBarShop)};
        const std::size_t unloading = tech_index("Unloading");
        const Progress& progress = fleet.get_progress();
        const int cost = all_techs()[unloading].cost;
        if (!progress.bought(unloading) && progress.points() < cost) {
            note = std::string(kPointsName) + ": " + std::to_string(progress.points()) + " of " +
                   std::to_string(cost) + ", from the next delivery";
            return {};
        }
        const int t = static_cast<int>(unloading);
        return {IndexAt(Kind::ShopBuy, t), IndexAt(Kind::ShopTech, t), At(Kind::TopBarShop)};
    }
    if (step == "unloaders") {
        if (task == "place_unloader")
            return {ItemAt(Kind::PaletteSlot, ItemKind::Unloader), At(Kind::BuildTab)};
        return {BridgeOf(flag.id)};
    }
    if (step == "control") {
        if (task == "request")
            return {At(Kind::InspectorRequests), BridgeOf(flag.id)};
        if (task == "only_when_requested") {
            const std::optional<GridPos> p = FindBuilding(flag, [](const Building& b) {
                return dynamic_cast<const Machine*>(&b) || dynamic_cast<const Collector*>(&b);
            });
            std::vector<AnchorId> list{At(Kind::InspectorOnRequest)};
            if (p)
                list.push_back(BuildingAt(flag.id, *p));
            return list;
        }
        return {At(Kind::HintBar)};
    }
    if (step == "star_map") {
        const int target = tutorial.target_sector().value_or(-1);
        if (task == "open_map")
            return {At(Kind::TopBarMap)};
        return {IndexAt(Kind::MapSector, target), At(Kind::TopBarMap)};
    }
    if (step == "jump") {
        const int target = tutorial.target_sector().value_or(-1);
        if (task == "jump_there")
            return JumpTo(target);
        if (task == "gather_carbon")
            return AimAt(world, ItemKind::Carbon);
        if (task == "fuel_cell")
            return MachineFor(world, ItemKind::FabricatorMk1, {ItemKind::FuelCell});
        return JumpTo(kHomeSector);
    }
    if (step == "second_ship") {
        if (task == "open_build_ship")
            return {At(Kind::FleetBuildShip)};
        if (task == "launch")
            return {At(Kind::BuildShipLaunch), At(Kind::FleetBuildShip)};
        if (second)
            return {BridgeOf(second->id)};
        return {};
    }
    if (step == "docking") {
        if (task == "dock_again")
            return {free_port};
        return {docked_port};
    }
    if (step == "freight_route") {
        if (!second)
            return {};
        if (task == "miner")
            return BeltTo(world, second->id);
        if (task == "route")
            return {At(Kind::InspectorRoute), At(Kind::MapAddToRoute), BridgeOf(second->id)};
        if (task == "start_route")
            return {At(Kind::InspectorRoute), BridgeOf(second->id)};
        return {};
    }
    if (step == "scaling_up")
        return {At(Kind::HintBar)};
    return {};
}

// Whether something of kind `kind` is drawn on the grid (so not while the
// star map covers it).
bool OnGrid(Kind kind) {
    return kind == Kind::GridBridge || kind == Kind::GridBuilding || kind == Kind::GridPort;
}

// --- The overlay ---

// The point of `min`..`max` nearest `p`.
ImVec2 Nearest(ImVec2 min, ImVec2 max, ImVec2 p) {
    return ImVec2(std::clamp(p.x, min.x, max.x), std::clamp(p.y, min.y, max.y));
}

// The pulsing outline round `a`.
void DrawHighlight(ImDrawList* draw, const Anchor& a, float pulse) {
    const float s = theme::PixelScale();
    const float grow = 3.0f * s + pulse * 2.0f * s;
    const ImVec2 min(a.min.x - grow, a.min.y - grow);
    const ImVec2 max(a.max.x + grow, a.max.y + grow);
    draw->AddRect(ImVec2(min.x - 3.0f * s, min.y - 3.0f * s), ImVec2(max.x + 3.0f * s, max.y + 3.0f * s),
                  theme::U32(theme::kAccent, 0.15f + 0.2f * pulse), 0.0f, 0, 4.0f * s);
    draw->AddRect(min, max, theme::U32(theme::kShadow, 0.6f), 0.0f, 0, 4.0f * s);
    draw->AddRect(min, max, theme::U32(theme::kAccent, 0.65f + 0.35f * pulse), 0.0f, 0, 2.5f * s);
}

// The arrow from the panel to `a`: none when they overlap, or touch.
void DrawArrow(ImDrawList* draw, ImVec2 panel_min, ImVec2 panel_max, const Anchor& a, float pulse) {
    const ImVec2 target_c((a.min.x + a.max.x) * 0.5f, (a.min.y + a.max.y) * 0.5f);
    const ImVec2 from = Nearest(panel_min, panel_max, target_c);
    const float s = theme::PixelScale();
    const float gap = 8.0f * s;
    const ImVec2 to = Nearest(ImVec2(a.min.x - gap, a.min.y - gap), ImVec2(a.max.x + gap, a.max.y + gap), from);
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    const float head = 14.0f * s;
    if (len < head * 2.5f)
        return;
    const ImVec2 u(dx / len, dy / len);
    const ImVec2 n(-u.y, u.x);
    // It bobs toward the target, and starts a little off the panel.
    const float bob = pulse * 5.0f * s;
    const ImVec2 start(from.x + u.x * 6.0f * s, from.y + u.y * 6.0f * s);
    const ImVec2 tip(to.x - u.x * (5.0f * s - bob), to.y - u.y * (5.0f * s - bob));
    const ImVec2 base(tip.x - u.x * head, tip.y - u.y * head);
    const ImVec2 left(base.x + n.x * head * 0.6f, base.y + n.y * head * 0.6f);
    const ImVec2 right(base.x - n.x * head * 0.6f, base.y - n.y * head * 0.6f);
    const ImU32 shadow = theme::U32(theme::kShadow, 0.6f);
    const ImU32 amber = theme::U32(theme::kAccent, 0.75f + 0.25f * pulse);
    draw->AddLine(start, base, shadow, 7.0f * s);
    draw->AddTriangleFilled(tip, left, right, shadow);
    draw->AddTriangle(tip, left, right, shadow, 3.0f * s);
    draw->AddLine(start, base, amber, 4.0f * s);
    draw->AddTriangleFilled(tip, left, right, amber);
    draw->AddCircleFilled(start, 4.0f * s, amber);
}

// --- The panel ---

// A task's checkbox: ticked (green), the one under way (amber), or to come
// (dim); then its label, wrapped.
void TaskLine(const char* label, bool done, bool current) {
    const float box = ImGui::GetTextLineHeight() * 0.8f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float y = p.y + (ImGui::GetTextLineHeight() - box) * 0.5f;
    const ImVec2 min(p.x, y);
    const ImVec2 max(p.x + box, y + box);
    const ImVec4 color = done ? theme::kGood : current ? theme::kAccent : theme::kTextDim;
    draw->AddRectFilled(min, max, theme::U32(theme::kInset));
    draw->AddRect(min, max, theme::U32(color), 0.0f, 0, current ? 2.0f : 1.0f);
    if (done) {
        const float s = box;
        draw->AddPolyline(std::array<ImVec2, 3>{ImVec2(min.x + s * 0.2f, min.y + s * 0.5f),
                                                ImVec2(min.x + s * 0.42f, min.y + s * 0.75f),
                                                ImVec2(min.x + s * 0.82f, min.y + s * 0.25f)}
                              .data(),
                          3, theme::U32(theme::kGood), 0, 2.5f);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x + box + ImGui::GetStyle().ItemInnerSpacing.x * 1.5f, p.y));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(done ? theme::kGood : current ? theme::kAccent : theme::kTextDim, "%s", label);
    ImGui::PopTextWrapPos();
}

}  // namespace

void TutorialAnchor(const AnchorId& id) {
    TutorialAnchorRect(id, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void TutorialAnchorRect(const AnchorId& id, ImVec2 min, ImVec2 max) {
    if (!TutorialWants(id))
        return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 clip_min = draw->GetClipRectMin();
    const ImVec2 clip_max = draw->GetClipRectMax();
    min = ImVec2(std::max(min.x, clip_min.x), std::max(min.y, clip_min.y));
    max = ImVec2(std::min(max.x, clip_max.x), std::min(max.y, clip_max.y));
    if (max.x - min.x < 2.0f || max.y - min.y < 2.0f)
        return;
    g_tutorial.anchors.push_back({id, min, max});
}

bool TutorialWants(const AnchorId& id) {
    for (const AnchorId& w : g_tutorial.wanted)
        if (Matches(w, id))
            return true;
    return false;
}

void TutorialSignalUi(TutorialSignal signal) {
    TutorialUiState& t = g_tutorial;
    if (t.followed && std::find(t.signals.begin(), t.signals.end(), signal) == t.signals.end())
        t.signals.push_back(signal);
}

void TutorialSectorSelected(int sector) {
    if (g_tutorial.followed)
        g_tutorial.selected_sector = sector;
}

void TutorialJumpFailed(JumpResult result) {
    if (g_tutorial.followed)
        g_tutorial.jump_failed = result;
}

void TutorialBuildFailed(BuildResult result) {
    if (g_tutorial.followed)
        g_tutorial.build_failed = result;
}

// The panel's width (it's drawn after the map and the grid, which keep
// clear of it).
float PanelWidth() {
    return ImGui::GetFrameHeight() * 14.0f;
}

float TutorialPanelInset() {
    const TutorialUiState& t = g_tutorial;
    if (!t.followed || t.was_finished)
        return 0.0f;
    return PanelWidth() + ImGui::GetStyle().ItemSpacing.x;
}

void BeginTutorialFrame(World& world) {
    TutorialUiState& t = g_tutorial;
    const Tutorial* tutorial = world.get_tutorial();
    if (tutorial != t.followed) {
        // A new or loaded game: a finished tutorial's outro has been seen.
        t = {};
        t.followed = tutorial;
        t.was_finished = tutorial && tutorial->finished();
    }
    t.wanted.clear();
    t.anchors.clear();
    t.note.clear();
    t.panel_shown = false;
    if (!tutorial)
        return;
    if (tutorial->finished()) {
        if (!t.was_finished)
            QueueStoryScreen(kTutorialOutro);
        t.was_finished = true;
        return;
    }
    if (t.asking_skip && t.asking_step != tutorial->step_index())
        t.asking_skip = false;
    // What's open counts as opened, though it was opened before the step
    // asked for it.
    using Tab = BuildUiState::PanelTab;
    if (g_fleet.show_shop)
        TutorialSignalUi(TutorialSignal::OpenedShop);
    if (g_map.shown)
        TutorialSignalUi(TutorialSignal::OpenedMap);
    if (g_fleet.show_build)
        TutorialSignalUi(TutorialSignal::OpenedBuildShip);
    if (g_build.tab == Tab::Cargo)
        TutorialSignalUi(TutorialSignal::OpenedCargo);
    if (g_build.tab == Tab::Craft)
        TutorialSignalUi(TutorialSignal::OpenedCraftTab);
    // A hint about a building points at it; else the task under way, the
    // first not done yet.
    if (const std::optional<TutorialHint>& hint = tutorial->hint(); hint && hint->ship != 0) {
        t.wanted = {BuildingAt(hint->ship, hint->cell)};
    } else if (const TutorialStep* step = tutorial->current_step()) {
        for (std::size_t i = 0; i < step->tasks.size(); ++i)
            if (!tutorial->task_done(i)) {
                t.wanted = AnchorsFor(world, step->id, step->tasks[i].id, t.note);
                break;
            }
    }
    // What's on the grid is under the star map: closing it shows it.
    if (g_map.shown && std::any_of(t.wanted.begin(), t.wanted.end(), [](const AnchorId& a) { return OnGrid(a.kind); }))
        t.wanted.push_back(At(Kind::TopBarMap));
}

void DrawTutorialPanel(World& world, ImVec2 grid_min, float banners_h) {
    TutorialUiState& t = g_tutorial;
    t.panel_shown = false;
    const Tutorial* tutorial = world.get_tutorial();
    if (!tutorial || tutorial->finished())
        return;
    const TutorialStep* step = tutorial->current_step();
    if (!step)
        return;
    const ImGuiStyle& style = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight();
    const float width = PanelWidth();
    ImGui::SetCursorScreenPos(ImVec2(grid_min.x + style.WindowPadding.x, grid_min.y + banners_h + style.WindowPadding.y));
    theme::BeginFramedChild("##tutorial", ImVec2(width, 0.0f),
                            ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 win_min = ImGui::GetWindowPos();

    // The title bar: which step, and the fold button.
    const int index = static_cast<int>(tutorial->step_index());
    const std::string header = "TUTORIAL  " + std::to_string(index + 1) + "/" + std::to_string(tutorial_step_count());
    theme::PushMono(theme::kFontSmall);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(theme::kTeal, "%s", header.c_str());
    theme::PopMono();
    ImGui::SameLine(ImGui::GetContentRegionMax().x - fh);
    if (theme::ArrowButton("##fold", t.folded ? ImGuiDir_Down : ImGuiDir_Up)) {
        t.folded = !t.folded;
        PlayUi(t.folded ? audio::Sound::UiPanelClose : audio::Sound::UiPanelOpen);
    }
    ImGui::SetItemTooltip(t.folded ? "Show the tutorial's steps" : "Fold the tutorial away (its arrows stay)");
    ImGui::PushTextWrapPos(0.0f);
    theme::PushMono(theme::kFontTitle);
    ImGui::TextUnformatted(step->title);
    theme::PopMono();

    if (!t.folded) {
        ImGui::TextColored(theme::kTextDim, "%s", step->text);
        ImGui::Spacing();
        bool current_found = false;
        for (std::size_t i = 0; i < step->tasks.size(); ++i) {
            const bool done = tutorial->task_done(i);
            const bool current = !done && !current_found;
            current_found = current_found || current;
            TaskLine(step->tasks[i].label, done, current);
        }
        if (!t.note.empty())
            ImGui::TextColored(theme::kWarnText, "%s", t.note.c_str());
    }

    // A hint, folded or not: it's about something gone wrong.
    if (const std::optional<TutorialHint>& hint = tutorial->hint()) {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextColored(theme::kWarnText, "%s", hint->text.c_str());
        if (theme::SmallButton("Got it"))
            world.dismiss_tutorial_hint();
    }

    if (!t.folded) {
        ImGui::Spacing();
        ImGui::Separator();
        if (t.asking_skip) {
            ImGui::TextColored(theme::kTextDim, "Skip this step? Its tasks stay undone.");
            if (theme::Button("Skip")) {
                world.skip_tutorial_step();
                t.asking_skip = false;
                PlayUi(audio::Sound::UiPanelClose);
            }
            ImGui::SameLine();
            if (theme::Button("Cancel"))
                t.asking_skip = false;
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(theme::kTextDim, "Step %d of %d", index + 1, tutorial_step_count());
            const char* skip = "Skip step";
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(skip).x -
                            style.FramePadding.x * 2.0f);
            if (theme::SmallButton(skip)) {
                t.asking_skip = true;
                t.asking_step = tutorial->step_index();
            }
            ImGui::SetItemTooltip("Move on to the next step without finishing this one");
        }
    }
    ImGui::PopTextWrapPos();
    const ImVec2 win_size = ImGui::GetWindowSize();
    theme::EndFramedChild();
    t.panel_shown = true;
    t.panel_min = win_min;
    t.panel_max = ImVec2(win_min.x + win_size.x, win_min.y + win_size.y);
}

void EndTutorialFrame(World& world, bool overlay) {
    TutorialUiState& t = g_tutorial;
    if (!t.followed)
        return;
    for (const TutorialSignal s : t.signals)
        world.signal_tutorial(s);
    t.signals.clear();
    if (const std::optional<int> target = world.get_tutorial()->target_sector();
        t.selected_sector && target && *t.selected_sector == *target)
        world.signal_tutorial(TutorialSignal::SelectedTargetSector);
    t.selected_sector.reset();
    if (t.jump_failed)
        world.tutorial_jump_failed(*t.jump_failed);
    if (t.build_failed)
        world.tutorial_build_failed(*t.build_failed);
    t.jump_failed.reset();
    t.build_failed.reset();
    world.check_tutorial();

    if (!overlay || t.wanted.empty())
        return;
    // The first wanted that was reported, best first.
    const Anchor* pointed = nullptr;
    for (const AnchorId& w : t.wanted) {
        for (const Anchor& a : t.anchors)
            if (Matches(w, a.id)) {
                pointed = &a;
                break;
            }
        if (pointed)
            break;
    }
    if (!pointed)
        return;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
    DrawHighlight(draw, *pointed, pulse);
    if (t.panel_shown)
        DrawArrow(draw, t.panel_min, t.panel_max, *pointed, pulse);
}

void ResetTutorialUi() {
    g_tutorial = {};
}

}  // namespace ui
