// ui_grid.cpp — the ship build grid: its camera, the hull and buildings,
// and building, removing, copying and pasting with the mouse (see
// ui_internal.h).
#include "ui/ui_internal.h"

#include "sim/ship_layout.h"

#include <algorithm>
#include <cmath>

namespace ui {

namespace {

// A hull cell over `min`..`max`: its sprite, or flat `hull`, also when
// zoomed out too far for the sprite to read.
void DrawHull(ImDrawList* draw, ImVec2 min, ImVec2 max, float cell, ImU32 hull) {
    const sprites::Sprite* sprite = sprites::Hull();
    if (sprite && cell >= 8.0f)
        DrawSprite(draw, *sprite, min, max, Direction::North, 1.0f);
    else
        draw->AddRectFilled(min, max, hull);
}

// Amber brackets round the corners of `min`..`max`, marking the building
// being inspected.
void DrawCornerBrackets(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float cell) {
    const float len = std::max(4.0f, std::min(cell * 0.5f, (max.x - min.x) * 0.3f));
    const float t = 2.0f;
    const ImVec2 a(min.x - 2.0f, min.y - 2.0f);
    const ImVec2 b(max.x + 2.0f, max.y + 2.0f);
    draw->AddRect(min, max, theme::U32(theme::kAccent, 0.35f), 0.0f, 0, 1.0f);
    draw->AddLine(a, ImVec2(a.x + len, a.y), color, t);
    draw->AddLine(a, ImVec2(a.x, a.y + len), color, t);
    draw->AddLine(ImVec2(b.x, a.y), ImVec2(b.x - len, a.y), color, t);
    draw->AddLine(ImVec2(b.x, a.y), ImVec2(b.x, a.y + len), color, t);
    draw->AddLine(ImVec2(a.x, b.y), ImVec2(a.x + len, b.y), color, t);
    draw->AddLine(ImVec2(a.x, b.y), ImVec2(a.x, b.y - len), color, t);
    draw->AddLine(b, ImVec2(b.x - len, b.y), color, t);
    draw->AddLine(b, ImVec2(b.x, b.y - len), color, t);
}

// Whether a left drag on the grid pans it: only with the build tool in hand
// and nothing selected to build, when a left press only inspects.
bool LeftDragPans() {
    return g_blueprints.tool == Tool::Build && !g_build.selected && !ImGui::GetIO().KeyShift;
}

// The cell size zoomed out all the way: the whole of `extent` fits the canvas.
float MinCell(GridSize extent, ImVec2 canvas_size) {
    return std::min(canvas_size.x / static_cast<float>(extent.w), canvas_size.y / static_cast<float>(extent.h));
}

// Pans and zooms the camera from this frame's input on the canvas (the
// InvisibleButton just submitted, `canvas_size` at `canvas_min`), keeping it
// within bounds. Returns whether the canvas is being panned.
bool UpdateCamera(GridSize extent, GridPos focus, ImVec2 canvas_min, ImVec2 canvas_size) {
    const ImGuiIO& io = ImGui::GetIO();
    Camera& cam = g_camera;
    // Zoomed out, the whole view fits; zoomed in, a few dozen cells do.
    const float min_cell = MinCell(extent, canvas_size);
    const float max_cell = std::max(min_cell, ImGui::GetFrameHeight() * 3.0f);
    if (!cam.placed) {
        // Centered on `focus` (the ship's grid's middle: every layout is
        // centered on its grid).
        cam.cell = std::clamp(ImGui::GetFrameHeight(), min_cell, max_cell);
        const ImVec2 center(static_cast<float>(focus.x) * cam.cell, static_cast<float>(focus.y) * cam.cell);
        cam.offset = ImVec2(canvas_size.x * 0.5f - center.x, canvas_size.y * 0.5f - center.y);
        cam.placed = true;
    }

    // Zoom about the mouse: the point under it stays put.
    float new_cell = cam.cell;
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f)
        new_cell = cam.cell * std::pow(kZoomStep, io.MouseWheel);
    new_cell = std::clamp(new_cell, min_cell, max_cell);  // also after a window resize
    if (new_cell != cam.cell) {
        const ImVec2 m(io.MousePos.x - canvas_min.x, io.MousePos.y - canvas_min.y);
        const float k = new_cell / cam.cell;
        cam.offset = ImVec2(m.x - (m.x - cam.offset.x) * k, m.y - (m.y - cam.offset.y) * k);
        cam.cell = new_cell;
    }

    // Pan: the pan keys (W A S D unless rebound), a middle drag, or a left
    // drag with nothing to build (a left click still inspects; with an item
    // selected, a left drag builds, as ever).
    const ImVec2 keys = KeyPanDelta();
    cam.offset.x += keys.x;
    cam.offset.y += keys.y;
    if (ImGui::IsItemActivated())
        cam.left_pans = false;
    if (ImGui::IsItemActive() && LeftDragPans() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, kPanDragThreshold))
        cam.left_pans = true;
    const bool panning = ImGui::IsItemActive() && (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
                                                   (cam.left_pans && ImGui::IsMouseDown(ImGuiMouseButton_Left)));
    if (panning) {
        cam.offset.x += io.MouseDelta.x;
        cam.offset.y += io.MouseDelta.y;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }

    // Keep the middle of the view over the grid.
    const float width = cam.cell * static_cast<float>(extent.w);
    const float height = cam.cell * static_cast<float>(extent.h);
    cam.offset.x = std::clamp(cam.offset.x, canvas_size.x * 0.5f - width, canvas_size.x * 0.5f);
    cam.offset.y = std::clamp(cam.offset.y, canvas_size.y * 0.5f - height, canvas_size.y * 0.5f);
    return panning;
}

// The copy tool's box, from cell `a` to cell `b` (either way round), and
// the buildings it will take, outlined (`origin`, `cell`: the grid on
// screen).
void DrawCopyBox(ImDrawList* draw, const Ship& ship, GridPos a, GridPos b, ImVec2 origin, float cell) {
    const GridPos lo{std::min(a.x, b.x), std::min(a.y, b.y)};
    const GridPos hi{std::max(a.x, b.x), std::max(a.y, b.y)};
    const ImVec2 min = CellMin(origin, cell, lo);
    const ImVec2 max = CellMin(origin, cell, {hi.x + 1, hi.y + 1});
    draw->AddRectFilled(min, max, theme::U32(theme::kAccent, 0.12f));
    for (const GridPos p : ship.placement_order()) {
        const Building* building = ship.building_anchored_at(p);
        const GridSize size = building->footprint();
        if (!building->item_kind() || p.x > hi.x || p.y > hi.y || p.x + size.w <= lo.x || p.y + size.h <= lo.y)
            continue;
        const ImVec2 bmin = CellMin(origin, cell, p);
        draw->AddRect(bmin, FootprintMax(bmin, cell, size), theme::U32(theme::kAccent, 0.7f), 0.0f, 0, 1.5f);
    }
    draw->AddRect(min, max, theme::U32(theme::kAccent), 0.0f, 0, 2.0f);
}

// A ghost of `blueprint` pasted with its top-left cell at `at`: what it would
// add (not what is there already), each piece that can't go down outlined
// (warning-colored when it only lacks the items), and its bounds, good or
// bad. Returns the plan.
PastePlan DrawPasteGhost(ImDrawList* draw, const Ship& ship, const Blueprint& blueprint, GridPos at, ImVec2 origin,
                         float cell) {
    const PastePlan plan = plan_paste(ship, blueprint, at);
    for (const PasteEntry& e : plan.entries) {
        if (e.satisfied)
            continue;
        const ImVec2 min = CellMin(origin, cell, e.at);
        const ImU32 bad = theme::U32(e.result == BuildResult::NoneInInventory ? theme::kWarn : theme::kBad);
        const BlueprintBuilding& b = blueprint.buildings[e.building];
        const GridSize size = footprint_of(b.kind, b.facing);
        const ImVec2 max = FootprintMax(min, cell, size);
        DrawBuilding(draw, min, cell, size, b.kind, b.facing, 0.45f);
        // Its settings, where the built one shows them.
        if (b.recipe && !b.recipe->outputs.empty())
            DrawCornerItem(draw, min, max, cell, b.recipe->outputs.front().kind);
        if (b.target)
            DrawCornerItem(draw, min, max, cell, *b.target);
        if (b.filter)
            DrawItem(draw, ImVec2(min.x + cell * 0.5f, min.y + cell * 0.5f), std::max(1.5f, cell * 0.2f), *b.filter);
        if (e.result != BuildResult::Ok)
            draw->AddRect(min, max, bad, 0.0f, 0, 2.0f);
    }
    const ImVec2 min = CellMin(origin, cell, at);
    draw->AddRect(min, FootprintMax(min, cell, blueprint.size), theme::U32(plan.ok() ? theme::kGood : theme::kBad),
                  0.0f, 0, 2.0f);
    return plan;
}

// A belt tunnel's underground stretch, from cell `a` to cell `b`.
void DrawTunnelLink(ImDrawList* draw, GridPos a, GridPos b, ImVec2 origin, float cell) {
    const auto middle = [&](GridPos p) {
        const ImVec2 min = CellMin(origin, cell, p);
        return ImVec2(min.x + cell * 0.5f, min.y + cell * 0.5f);
    };
    const ImU32 color = theme::U32(theme::kAccent, 0.7f);
    draw->AddLine(middle(a), middle(b), color, std::max(1.5f, cell * 0.08f));
    draw->AddCircleFilled(middle(a), std::max(2.0f, cell * 0.1f), color);
    draw->AddCircleFilled(middle(b), std::max(2.0f, cell * 0.1f), color);
}

// The tunnels' links, for one being placed or looked at: all of them while
// `all`, else only the pair with `inspected` in it.
void DrawTunnelLinks(ImDrawList* draw, const Ship& ship, const Building* inspected, bool all, ImVec2 origin,
                     float cell) {
    if (!all && !dynamic_cast<const Tunnel*>(inspected))
        return;
    for (const GridPos p : ship.placement_order()) {
        const auto* tunnel = dynamic_cast<const Tunnel*>(ship.building_anchored_at(p));
        if (!tunnel || !tunnel->get_exit())
            continue;
        if (all || tunnel == inspected || ship.building_anchored_at(*tunnel->get_exit()) == inspected)
            DrawTunnelLink(draw, p, *tunnel->get_exit(), origin, cell);
    }
}

// Whether a left drag turns `kind` to face the way it goes: belts, so a
// line drawn round a corner carries items along it.
bool DragTurns(ItemKind kind) {
    return kind == ItemKind::TransportBelt || kind == ItemKind::ExpressBelt;
}

// The way from cell `a` to the neighboring cell `b`.
Direction DirectionBetween(GridPos a, GridPos b) {
    if (b.x > a.x)
        return Direction::East;
    if (b.x < a.x)
        return Direction::West;
    return b.y > a.y ? Direction::South : Direction::North;
}

// Gives the building just placed at `p` the settings last picked for its
// kind, if any.
void ApplyLastSettings(Ship& ship, GridPos p, ItemKind kind) {
    const auto last = g_settings.last.find(static_cast<int>(kind));
    if (last != g_settings.last.end())
        ApplySettings(ship, p, last->second);
}

// Turns the belt this drag put at `p` to face `facing` (taking it up and
// putting it down again), so the one before a corner points round it.
void RefaceDragged(Ship& ship, BuildHistory& history, GridPos p, ItemKind kind, Direction facing) {
    const std::vector<GridPos>& placed = g_build.drag_placed;
    const Building* b = ship.building_anchored_at(p);
    if (!b || b->item_kind() != kind || b->facing() == facing ||
        std::find(placed.begin(), placed.end(), p) == placed.end())
        return;
    const Direction before = b->facing();
    history.touch(ship, p);
    if (ship.remove_building(p) == BuildResult::Ok && ship.place(kind, p, facing) != BuildResult::Ok)
        ship.place(kind, p, before);
}

// Inspects the building at `p` on ship `id` (of `fleet`). A bridge clicked
// becomes the active one of its docked group, and its ship the one shown.
void InspectAt(Fleet& fleet, const Ship& ship, int id, GridPos p) {
    Inspect(ship, id, p);
    if (!dynamic_cast<const Bridge*>(ship.building_at(p)) || fleet.active_of(id) == id)
        return;
    fleet.set_active(id);
    SwitchToShip(id, true);
}

// One frame of a left press or drag that builds, the mouse over `cell`:
// places the selected item on every cell from the last one the drag was over
// to this one, a step at a time, so a quick drag leaves no gaps; belts turn
// to face the way it goes. Belt tunnels go down on the press only: a row of
// them would pair off cell by cell. A press that fails to build inspects the
// building there, or says why. (With nothing selected, a press does nothing
// here: the click inspects on release, in DrawShipGrid, unless it panned.)
void BuildDrag(Fleet& fleet, Ship& ship, BuildHistory& history, GridPos cell) {
    BuildUiState& build = g_build;
    const bool pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (pressed || !build.drag_last) {
        build.drag_last.reset();
        build.drag_placed.clear();
    }
    std::vector<GridPos> path;
    GridPos prev = build.drag_last.value_or(cell);
    for (GridPos p = prev; p.x != cell.x || p.y != cell.y;) {
        if (p.x != cell.x)
            p.x += cell.x > p.x ? 1 : -1;
        else
            p.y += cell.y > p.y ? 1 : -1;
        path.push_back(p);
    }
    if (path.empty())
        path.push_back(cell);  // the press, or the mouse hasn't left the cell
    build.drag_last = cell;

    // With nothing selected, nothing gets built: a click only inspects.
    std::optional<BuildResult> result;
    for (const GridPos p : path) {
        if (!build.selected || (*build.selected == ItemKind::BeltTunnel && !pressed))
            break;
        const ItemKind kind = *build.selected;
        if (DragTurns(kind) && (p.x != prev.x || p.y != prev.y)) {
            build.facing = DirectionBetween(prev, p);
            RefaceDragged(ship, history, prev, kind, build.facing);
        }
        history.touch(ship, p);
        result = ship.place(kind, p, build.facing);
        if (result == BuildResult::Ok) {
            build.drag_placed.push_back(p);
            ApplyLastSettings(ship, p, kind);
            PlayUi(DragTurns(kind) ? audio::Sound::BuildPlaceBelt : audio::Sound::BuildPlace);
        }
        prev = p;
    }
    if (!pressed || !build.selected || result == BuildResult::Ok)
        return;
    // Clicking a building (rather than building on it) inspects it.
    if (ship.building_at(cell)) {
        InspectAt(fleet, ship, build.drag_ship, cell);
    } else if (result) {
        SetBuildMessage(*result);
    }
}

// Shift + mouse on the grid, over `cell`: a right click copies the settings
// of the building there, a left click (or drag) pastes them onto each one
// it goes over.
void SettingsDrag(Ship& ship, BuildHistory& history, GridPos cell) {
    const Building* b = ship.building_at(cell);
    const std::optional<BuildingSettings> here = b ? SettingsOf(*b) : std::nullopt;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        if (!here) {
            SetMessage("Nothing there with settings to copy");
            return;
        }
        g_settings.copied = here;
        const char* name = SettingsName(*here);
        SetMessage(std::string("Settings copied: ") + (name ? name : "none") +
                       (here->only_when_requested ? ", only on request" : ""),
                   theme::kGood);
        return;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        return;
    const bool pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (!g_settings.copied) {
        if (pressed)
            SetMessage("Shift+right-click a building first, to copy its settings");
        return;
    }
    history.touch(ship, cell);
    if (ApplySettings(ship, cell, *g_settings.copied)) {
        if (const std::optional<BuildingSettings> now = SettingsOf(*ship.building_at(cell)))
            RememberSettings(*now);
    } else if (pressed && here && !SameSettings(*here, *g_settings.copied)) {
        SetMessage("Those settings don't fit this building");
    }
}

// Ships' names show over their bridges zoomed out all the way, or a wheel
// notch in from there (kZoomStep), but not two: cells under this many
// times their size zoomed out all the way.
constexpr float kNameZoom = kZoomStep * 1.1f;

// A ship's name, centered on `center` on a dark plate; yellow for the active
// bridge of a docked group.
void DrawShipName(ImDrawList* draw, ImVec2 center, const std::string& name, bool active) {
    const ImVec2 size = ImGui::CalcTextSize(name.c_str());
    const ImVec2 pad = ImGui::GetStyle().FramePadding;
    const ImVec2 at(std::floor(center.x - size.x * 0.5f), std::floor(center.y - size.y * 0.5f));
    draw->AddRectFilled(ImVec2(at.x - pad.x, at.y - pad.y), ImVec2(at.x + size.x + pad.x, at.y + size.y + pad.y),
                        theme::U32(theme::kShadow, 0.7f), ImGui::GetStyle().FrameRounding);
    draw->AddText(at, theme::U32(active ? theme::kWarn : theme::kText), name.c_str());
}

// How long the mouse rests on a building before its tooltip shows.
constexpr double kTooltipDelay = 0.35;

// One ship of the group on screen, and where its grid's (0, 0) is in the
// view's cells.
struct Shown {
    FleetShip* fleet_ship;
    GridPos offset;
};

// The ship of `view` that view cell `v` belongs to: the one with hull there,
// else the one whose hull is nearest across, and that cell in its grid.
std::pair<const Shown*, GridPos> ShipAt(const std::vector<Shown>& view, GridPos v) {
    const Shown* best = &view.front();
    int best_gap = 1 << 30;
    for (const Shown& s : view) {
        const GridPos local{v.x - s.offset.x, v.y - s.offset.y};
        const Ship& ship = s.fleet_ship->ship;
        if (ship.has_hull(local))
            return {&s, local};
        const auto [min, size] = ship.hull_bounds();
        const int gap = local.x < min.x ? min.x - local.x : local.x >= min.x + size.w ? local.x - (min.x + size.w - 1) : 0;
        if (gap < best_gap) {
            best_gap = gap;
            best = &s;
        }
    }
    return {best, {v.x - best->offset.x, v.y - best->offset.y}};
}

// Draws ship `ship` (ship `id`) with its grid's (0, 0) at `origin`: its hull,
// buildings and the items on them, the cells from `lo` to `hi` (its own).
// `active_bridge`: its bridge is outlined, the active one of a docked group.
void DrawShipCells(ImDrawList* draw, const Ship& ship, int id, ImVec2 origin, float cell, GridPos lo, GridPos hi,
                   bool active_bridge) {
    const ImU32 hull = theme::U32(theme::kTileHull);
    for (int y = lo.y; y <= hi.y; ++y) {
        for (int x = lo.x; x <= hi.x; ++x) {
            const GridPos p{x, y};
            if (ship.has_hull(p)) {
                const ImVec2 min = CellMin(origin, cell, p);
                DrawHull(draw, min, ImVec2(min.x + cell, min.y + cell), cell, hull);
            }
        }
    }
    // Buildings after all the hull, since larger ones overlap later cells.
    // Ones anchored up to kMaxFootprint - 1 cells above / left of the view
    // still reach into it.
    constexpr int kMaxFootprint = kBridgeSize;  // the largest building
    for (int y = std::max(0, lo.y - (kMaxFootprint - 1)); y <= hi.y; ++y)
        for (int x = std::max(0, lo.x - (kMaxFootprint - 1)); x <= hi.x; ++x)
            if (const Building* b = ship.building_anchored_at({x, y})) {
                const ImVec2 min = CellMin(origin, cell, {x, y});
                const auto* tunnel = dynamic_cast<const Tunnel*>(b);
                // A machine or collector on standby (the bridge has what it
                // requests), dimmed; a docking port's lane, closed.
                const auto* collector = dynamic_cast<const Collector*>(b);
                const auto* machine = dynamic_cast<const Machine*>(b);
                const auto* port = dynamic_cast<const DockPort*>(b);
                const bool standby = (collector && collector->on_standby()) || (machine && machine->on_standby()) ||
                                     (port && port->get_mode() == PortMode::Off);
                const float alpha = standby ? 0.55f : 1.0f;
                // A port's arrow points the way its lane carries items; up
                // while it's closed.
                const Direction facing = port && port->get_mode() == PortMode::Off ? Direction::North : b->facing();
                DrawBuilding(draw, min, cell, b->footprint(), b->item_kind(), facing, alpha,
                             tunnel && tunnel->is_exit(),
                             b->item_kind() && sprites::HasShapes(*b->item_kind()) ? BeltShapeAt(ship, {x, y}, b->facing())
                                                           : sprites::BeltShape::Straight);
                const ImVec2 max = FootprintMax(min, cell, b->footprint());
                // A tunnel with nowhere to send its items, an unloader with
                // nothing to take them from, a collector with nothing to
                // gather (none here, or run out).
                const auto* unloader = dynamic_cast<const Unloader*>(b);
                if ((tunnel && !tunnel->linked()) || (unloader && !ship.unload_source({x, y})) ||
                    (collector && collector->is_exhausted()))
                    draw->AddRect(min, max, theme::U32(theme::kWarn), 0.0f, 0, std::max(1.0f, cell * 0.08f));
                if (collector)
                    DrawCollectorStatus(draw, *collector, min, max, cell);
                if (machine)
                    DrawMachineStatus(draw, *machine, min, max, cell);
                if (const auto* sorter = dynamic_cast<const Sorter*>(b))
                    DrawFilterIcon(draw, sorter->get_filter(), min, cell);
                if (unloader)
                    DrawFilterIcon(draw, unloader->get_filter(), min, cell);
                if (active_bridge && dynamic_cast<const Bridge*>(b))
                    draw->AddRect(min, max, theme::U32(theme::kWarn), 0.0f, 0, std::max(2.0f, cell * 0.15f));
                if (b == InspectedBuilding(ship, id))
                    DrawCornerBrackets(draw, min, max, theme::U32(theme::kAccent), cell);
            }
    // Items on belts, junctions and routers, over every building (they
    // cross onto the next cell).
    for (int y = lo.y; y <= hi.y; ++y)
        for (int x = lo.x; x <= hi.x; ++x) {
            const Building* b = ship.building_anchored_at({x, y});
            const ImVec2 min = CellMin(origin, cell, {x, y});
            if (const auto* belt = dynamic_cast<const Conveyor*>(b))
                DrawBeltItems(draw, *belt, min, cell);
            else if (const auto* junction = dynamic_cast<const Junction*>(b))
                DrawJunctionItems(draw, *junction, min, cell);
            else if (const auto* router = dynamic_cast<const Router*>(b))
                DrawRouterItem(draw, *router, min, cell);
        }
}

}  // namespace

void DrawShipGrid(Fleet& fleet, int shown, ImVec2 avail) {
    // The group, left to right, in one view: its cells start at (0, 0).
    std::vector<Shown> view;
    for (const GroupMember& m : fleet.group_view(shown))
        view.push_back({fleet.find(m.id), m.offset});
    int top = 0;
    for (const Shown& s : view)
        top = std::min(top, s.offset.y);
    GridSize extent{0, 0};
    for (Shown& s : view) {
        s.offset.y -= top;
        extent.w = std::max(extent.w, s.offset.x + kShipGridSize);
        extent.h = std::max(extent.h, s.offset.y + kShipGridSize);
    }
    const Shown& focus = *std::find_if(view.begin(), view.end(), [&](const Shown& s) { return s.fleet_ship->id == shown; });

    const ImVec2 canvas_min = ImGui::GetCursorScreenPos();
    const ImVec2 canvas_size(std::max(avail.x, 1.0f), std::max(avail.y, 1.0f));
    const ImVec2 canvas_max(canvas_min.x + canvas_size.x, canvas_min.y + canvas_size.y);
    ImGui::InvisibleButton("##ship_grid", canvas_size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool panning = UpdateCamera(extent,
                                      {focus.offset.x + kShipGridSize / 2, focus.offset.y + kShipGridSize / 2},
                                      canvas_min, canvas_size);
    const float cell = g_camera.cell;
    const ImVec2 view_origin(std::floor(canvas_min.x + g_camera.offset.x), std::floor(canvas_min.y + g_camera.offset.y));
    const auto origin_of = [&](const Shown& s) {
        return ImVec2(view_origin.x + static_cast<float>(s.offset.x) * cell,
                      view_origin.y + static_cast<float>(s.offset.y) * cell);
    };

    // The view cell under the mouse; the ship there (the one the mouse works
    // on: during a copy drag, the one it started on), and that cell on it.
    const ImVec2 m = ImGui::GetMousePos();
    const GridPos mouse_view{static_cast<int>(std::floor((m.x - view_origin.x) / cell)),
                             static_cast<int>(std::floor((m.y - view_origin.y) / cell))};
    BlueprintUiState& bp = g_blueprints;
    const Shown* under = ShipAt(view, mouse_view).first;
    if (bp.tool == Tool::Copy && bp.copy_start)
        for (const Shown& s : view)
            if (s.fleet_ship->id == bp.copy_ship)
                under = &s;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && g_build.drag_last)
        for (const Shown& s : view)
            if (s.fleet_ship->id == g_build.drag_ship)
                under = &s;
    Ship& ship = under->fleet_ship->ship;
    const int ship_id = under->fleet_ship->id;
    const ImVec2 origin = origin_of(*under);
    const int n = ship.size();
    const float side = cell * static_cast<float>(n);
    const GridPos mouse_cell{mouse_view.x - under->offset.x, mouse_view.y - under->offset.y};
    const GridPos nearest_cell{std::clamp(mouse_cell.x, 0, n - 1), std::clamp(mouse_cell.y, 0, n - 1)};
    std::optional<GridPos> hover_cell;
    if (ImGui::IsItemHovered() && !panning && ship.in_bounds(mouse_cell))
        hover_cell = mouse_cell;
    g_build.hover_cell = hover_cell;
    g_build.hover_ship = ship_id;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        g_build.drag_last.reset();
    if (!g_build.drag_last)
        g_build.drag_ship = ship_id;

    // Pasting: the blueprint centered on the mouse.
    std::optional<GridPos> paste_at;
    if (bp.tool == Tool::Paste && bp.held && hover_cell)
        paste_at = GridPos{hover_cell->x - bp.held->size.w / 2, hover_cell->y - bp.held->size.h / 2};

    // Input: a click reports why it failed; dragging just skips cells that
    // don't work, so painting a row over existing tiles stays quiet.
    // Only while the press started on the grid (the button is active).
    if (bp.tool != Tool::Build) {
        // Right click puts the tool away.
        if (hover_cell && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            LeaveBlueprintTool();
            // The held blueprint is gone now: drop the spot computed from it,
            // or the ghost below would be drawn from an empty optional.
            paste_at.reset();
        } else if (bp.tool == Tool::Copy) {
            if (hover_cell && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                bp.copy_start = hover_cell;
                bp.copy_ship = ship_id;
            }
            if (bp.copy_start && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (const std::optional<Blueprint> copy = copy_region(ship, *bp.copy_start, nearest_cell)) {
                    bp.clipboard = copy;
                    HoldBlueprint(*copy);
                    PlayUi(audio::Sound::UiConfirm);
                    SetMessage("Copied " + BlueprintSummary(*copy), theme::kGood);
                } else {
                    bp.copy_start.reset();
                    SetMessage("Nothing there to copy");
                }
            }
        } else if (paste_at && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            // A paste is one action of its own, done at once.
            BuildHistory& history = History(ship_id);
            history.commit(ship);
            for (const BlueprintBuilding& b : bp.held->buildings)
                history.touch(ship, {paste_at->x + b.offset.x, paste_at->y + b.offset.y});
            const PasteResult result = paste(ship, *bp.held, *paste_at);
            history.commit(ship);
            if (result.pasted)
                PlayUi(audio::Sound::BuildBlueprintPlace);
            else
                SetMessage(describe(result.plan));
            if (result.pasted && result.settings_skipped > 0)
                SetMessage(std::to_string(result.settings_skipped) +
                               " recipe(s) not unlocked yet: those machines have none",
                           theme::kWarnText);
        }
    } else if (hover_cell && ImGui::IsItemActive() && ImGui::GetIO().KeyShift) {
        SettingsDrag(ship, History(ship_id), *hover_cell);
    } else if (hover_cell && ImGui::IsItemActive()) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            BuildDrag(fleet, ship, History(ship_id), *hover_cell);
        } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
            History(ship_id).touch(ship, *hover_cell);
            const BuildResult r = ship.remove_building(*hover_cell);
            if (r == BuildResult::Ok)
                PlayUi(audio::Sound::BuildRemove);
            else if (clicked)
                SetBuildMessage(r);
        }
    }
    // With nothing selected to build, a left click on a building inspects
    // it, on the release, so a press that turns into a pan doesn't.
    if (hover_cell && ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
        LeftDragPans() && !g_camera.left_pans)
        InspectAt(fleet, ship, ship_id, *hover_cell);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(canvas_min, canvas_max, true);
    // Each ship of the group: only the cells in view get drawn, [lo, hi] on
    // each axis of its own grid.
    for (const Shown& s : view) {
        const ImVec2 o = origin_of(s);
        const auto first_visible = [&](float canvas_edge, float grid_edge) {
            return std::clamp(static_cast<int>(std::floor((canvas_edge - grid_edge) / cell)), 0, n - 1);
        };
        const GridPos lo{first_visible(canvas_min.x, o.x), first_visible(canvas_min.y, o.y)};
        const GridPos hi{first_visible(canvas_max.x, o.x), first_visible(canvas_max.y, o.y)};
        DrawShipCells(draw, s.fleet_ship->ship, s.fleet_ship->id, o, cell, lo, hi,
                      view.size() > 1 && s.fleet_ship->active);
        DrawTunnelLinks(draw, s.fleet_ship->ship, InspectedBuilding(s.fleet_ship->ship, s.fleet_ship->id),
                        s.fleet_ship->id == ship_id && g_build.selected == ItemKind::BeltTunnel, o, cell);
    }
    // Zoomed out, each ship's name over its bridge (the active one's in the
    // highlight's yellow, docked).
    if (cell < MinCell(extent, canvas_size) * kNameZoom)
        for (const Shown& s : view) {
            const ShipLayout* layout = s.fleet_ship->ship.get_layout();
            if (!layout)
                continue;
            const ImVec2 bmin = CellMin(origin_of(s), cell, layout_to_grid(*layout, layout->bridge));
            const float half = cell * static_cast<float>(kBridgeSize) * 0.5f;
            DrawShipName(draw, ImVec2(bmin.x + half, bmin.y + half), s.fleet_ship->name,
                         view.size() > 1 && s.fleet_ship->active);
        }

    // Copying: the box being dragged, or the cell it would start from.
    if (bp.tool == Tool::Copy) {
        if (bp.copy_start)
            DrawCopyBox(draw, ship, *bp.copy_start, nearest_cell, origin, cell);
        else if (hover_cell)
            DrawCopyBox(draw, ship, *hover_cell, *hover_cell, origin, cell);
    }
    // Pasting: a ghost of the blueprint, and why it can't go there if so.
    // Clipped to the grid.
    bp.paste_status.clear();
    if (paste_at && bp.tool == Tool::Paste && bp.held) {
        draw->PushClipRect(origin, ImVec2(origin.x + side, origin.y + side), true);  // within the canvas clip
        const PastePlan plan = DrawPasteGhost(draw, ship, *bp.held, *paste_at, origin, cell);
        draw->PopClipRect();
        if (!plan.ok())
            bp.paste_status = describe(plan);
    }

    // Hover preview: a ghost of what would be built (its footprint starting
    // at the hovered cell), outlined in good / bad. Clipped to the grid.
    if (hover_cell && bp.tool == Tool::Build) {
        if (const std::optional<ItemKind> selected = g_build.selected) {
            const GridSize size = footprint_of(*selected, g_build.facing);
            const ImVec2 min = CellMin(origin, cell, *hover_cell);
            const ImVec2 max = FootprintMax(min, cell, size);
            const BuildResult r = ship.can_place(*selected, *hover_cell, g_build.facing);
            draw->PushClipRect(origin, ImVec2(origin.x + side, origin.y + side), true);  // within the canvas clip
            // A tunnel: its other end, or how far off that can go.
            TunnelPreview tunnel;
            if (*selected == ItemKind::BeltTunnel && r == BuildResult::Ok) {
                tunnel = ship.tunnel_preview(*hover_cell, g_build.facing);
                if (tunnel.partner) {
                    DrawTunnelLink(draw, *hover_cell, *tunnel.partner, origin, cell);
                } else {
                    GridPos a = neighbor(*hover_cell, g_build.facing);
                    GridPos b = a;
                    for (int i = 1; i < kTunnelRange; ++i)
                        b = neighbor(b, g_build.facing);
                    const GridPos top_left{std::min(a.x, b.x), std::min(a.y, b.y)};
                    const GridPos bottom_right{std::max(a.x, b.x) + 1, std::max(a.y, b.y) + 1};
                    draw->AddRectFilled(CellMin(origin, cell, top_left), CellMin(origin, cell, bottom_right),
                                        theme::U32(theme::kAccent, 0.15f));
                }
            }
            if (r == BuildResult::Ok)
                DrawBuilding(draw, min, cell, size, *selected, g_build.facing, 0.45f, tunnel.is_exit,
                             sprites::HasShapes(*selected) ? BeltShapeAt(ship, *hover_cell, g_build.facing)
                                                           : sprites::BeltShape::Straight);
            draw->AddRect(min, max, theme::U32(r == BuildResult::Ok ? theme::kGood : theme::kBad), 0.0f, 0, 2.0f);
            draw->PopClipRect();
        }

    }

    // The tooltip of the building under the mouse, once it has rested there
    // a moment with no button down (not while building past it).
    static const Building* tip_building = nullptr;
    static double tip_since = 0.0;
    const bool buttons = ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right);
    const Building* tip_under =
        hover_cell && bp.tool == Tool::Build && !buttons ? ship.building_at(*hover_cell) : nullptr;
    if (tip_under != tip_building) {
        tip_building = tip_under;
        tip_since = ImGui::GetTime();
    }
    if (tip_under && ImGui::GetTime() - tip_since >= kTooltipDelay) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
        BuildingDetails(*tip_under, true);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    draw->PopClipRect();
}

}  // namespace ui
