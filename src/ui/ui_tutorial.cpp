// ui_tutorial.cpp — the tutorial on screen (see sim/tutorial.h): the
// checklist panel over the grid's top-left corner, and a pulsing outline
// round the part of the UI that the task under way introduces.
//
// The outline is kept for what's new: a tab, a top-bar button, an
// inspector setting, a tech in the Shop, a sector on the star map... the
// first time a task needs it. It's never drawn on the ship view itself
// (the step's text says what to build there), and no arrow points at it.
//
// Widgets that a task can outline report where they are each frame
// (TutorialAnchor), but only the ones the task wants (TutorialWants): the
// task's list of anchors, best first, is worked out at the start of the
// frame (AnchorsFor), and the first of them reported is outlined, at its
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
    // What the task under way outlines, best first; and where those of
    // them reported this frame are.
    std::vector<AnchorId> wanted;
    std::vector<Anchor> anchors;
    // Said in the panel under the tasks ("Currency: 3 of 5...").
    std::string note;
    // What the player did this frame, for the World at its end.
    std::vector<TutorialSignal> signals;
    std::optional<int> selected_sector;
    std::optional<JumpResult> jump_failed;
    std::optional<BuildResult> build_failed;
    // The panel: folded to its title bar, and asking whether to skip the
    // step.
    bool folded = false;
    bool asking_skip = false;
    std::size_t asking_step = 0;  // the step asked about
};
TutorialUiState g_tutorial;

bool Matches(const AnchorId& wanted, const AnchorId& reported) {
    return wanted.kind == reported.kind && (wanted.index == -1 || wanted.index == reported.index) &&
           (wanted.item == ItemKind::Count || wanted.item == reported.item);
}

// --- What each task outlines ---

AnchorId At(Kind kind) {
    return {.kind = kind};
}
AnchorId ItemAt(Kind kind, ItemKind item) {
    return {.kind = kind, .item = item};
}
AnchorId IndexAt(Kind kind, int index) {
    return {.kind = kind, .index = index};
}

// The parts of the UI task `task` of step `step` introduces, best first:
// none for a task done on the ship view, or with what an earlier task
// introduced.
std::vector<AnchorId> AnchorsFor(const World& world, std::string_view step, std::string_view task,
                                 std::string& note) {
    const Tutorial& tutorial = *world.get_tutorial();

    if (step == "look_around")
        return {At(Kind::HintBar)};
    if (step == "starting_kit")
        return {At(Kind::TopBarInventory)};
    if (step == "place_remove") {
        if (task == "place_belt")
            return {ItemAt(Kind::PaletteSlot, ItemKind::TransportBelt)};
        return {};
    }
    if (step == "smelting") {
        if (task == "place_furnace")
            return {ItemAt(Kind::InspectorRecipe, ItemKind::SolarFurnace)};
        if (task == "aim_copper")
            return {ItemAt(Kind::InspectorTarget, ItemKind::AsteroidCollector)};
        return {};
    }
    if (step == "hand_crafting") {
        const ItemKind item = task == "craft_gear" ? ItemKind::Gear : ItemKind::Circuit;
        return {ItemAt(Kind::CraftItem, item), At(Kind::TopBarInventory)};
    }
    if (step == "first_delivery") {
        if (task == "open_deliveries")
            return {At(Kind::TopBarDeliveries)};
        return {};
    }
    if (step == "shop") {
        if (task == "open_shop")
            return {At(Kind::TopBarShop)};
        const std::size_t unloading = tech_index("Unloading");
        const Progress& progress = world.get_fleet().get_progress();
        const int cost = all_techs()[unloading].cost;
        if (!progress.bought(unloading) && progress.points() < cost) {
            note = std::string(kPointsName) + ": " + std::to_string(progress.points()) + " of " +
                   std::to_string(cost) + ", from the next delivery";
            return {};
        }
        const int t = static_cast<int>(unloading);
        return {IndexAt(Kind::ShopBuy, t), IndexAt(Kind::ShopTech, t), At(Kind::TopBarShop)};
    }
    if (step == "control") {
        if (task == "request")
            return {At(Kind::InspectorRequests), At(Kind::InspectorRequestsButton)};
        if (task == "only_when_requested")
            return {At(Kind::InspectorOnRequest)};
        return {};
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
            return {IndexAt(Kind::MapJump, target), IndexAt(Kind::MapSector, target)};
        return {};
    }
    if (step == "second_ship") {
        if (task == "open_build_ship")
            return {At(Kind::FleetBuildShip)};
        if (task == "launch")
            return {At(Kind::BuildShipLaunch), At(Kind::FleetBuildShip)};
        return {};
    }
    if (step == "freight_route") {
        // Starting the route takes along whoever is aboard.
        const int aboard = world.get_player().ship;
        if (task == "start_route" && aboard != world.get_fleet().flagship().id)
            note = "You're aboard the second ship: fly back to the flagship before you start its route.";
        if (task == "route")
            return {At(Kind::InspectorRoute), At(Kind::MapAddToRoute), At(Kind::InspectorRouteButton)};
        return {};
    }
    return {};
}

// --- The overlay ---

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
    if (g_fleet.show_shop)
        TutorialSignalUi(TutorialSignal::OpenedShop);
    if (g_map.shown)
        TutorialSignalUi(TutorialSignal::OpenedMap);
    if (g_fleet.show_build)
        TutorialSignalUi(TutorialSignal::OpenedBuildShip);
    if (g_build.show_inventory) {
        TutorialSignalUi(TutorialSignal::OpenedCargo);
        TutorialSignalUi(TutorialSignal::OpenedCraftTab);
    }
    // What the task under way (the first not done yet) introduces.
    if (const TutorialStep* step = tutorial->current_step())
        for (std::size_t i = 0; i < step->tasks.size(); ++i)
            if (!tutorial->task_done(i)) {
                t.wanted = AnchorsFor(world, step->id, step->tasks[i].id, t.note);
                break;
            }
}

void DrawTutorialPanel(World& world, ImVec2 grid_min, float banners_h) {
    TutorialUiState& t = g_tutorial;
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
    ImGui::SetItemTooltip(t.folded ? "Show the tutorial's steps" : "Fold the tutorial away");
    ImGui::PushTextWrapPos(0.0f);
    theme::PushMono(theme::kFontTitle);
    ImGui::TextUnformatted(step->title);
    theme::PopMono();

    if (!t.folded) {
        ImGui::TextColored(theme::kTextDim, "%s", step->text);
        // What the step put in the player's inventory as it started, said
        // so it isn't a surprise.
        if (!step->grant.empty() || step->grant_skiff) {
            std::string given = "In your inventory for this step: ";
            for (std::size_t i = 0; i < step->grant.size(); ++i)
                given += (i ? ", " : "") + std::to_string(step->grant[i].count) + " x " +
                         LowerItemName(step->grant[i].kind);
            if (step->grant_skiff)
                given += step->grant.empty() ? "what a Skiff costs" : ", and what a Skiff costs";
            ImGui::TextColored(theme::kTeal, "%s.", given.c_str());
        }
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
    theme::EndFramedChild();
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
    const Anchor* outlined = nullptr;
    for (const AnchorId& w : t.wanted) {
        for (const Anchor& a : t.anchors)
            if (Matches(w, a.id)) {
                outlined = &a;
                break;
            }
        if (outlined)
            break;
    }
    if (!outlined)
        return;
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
    DrawHighlight(ImGui::GetForegroundDrawList(), *outlined, pulse);
}

void ResetTutorialUi() {
    g_tutorial = {};
}

}  // namespace ui
