// ui_grid.cpp — the ship build grid: its camera, the hull and buildings,
// and building, removing, copying and pasting with the mouse (see
// ui_internal.h).
#include "ui/ui_internal.h"

#include "sim/ship_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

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

// The view: each ship of a docked group drawn where its grid goes in the
// group's frame (see Fleet::group_view), the whole turned as the camera is
// (Camera::turns). A ship's own cells ("local") map to the view's cells by
// its Placement. Sprites are never turned but to show which way a building
// faces (belts, tunnels, unloaders, docking lanes); a building that isn't
// square, on a ship seen turned a quarter, takes its sideways sprite.

// `size` (a ship's own) as it looks on screen with it placed at `pl`.
GridSize OnScreen(const Placement& pl, GridSize size) {
    return pl.turns % 2 ? GridSize{size.h, size.w} : size;
}

// The view cells a footprint of `size` at local cell `p` covers: their
// top-left cell, and their size on screen.
std::pair<GridPos, GridSize> ViewRect(const Placement& pl, GridPos p, GridSize size) {
    const GridPos a = pl.cell(p);
    const GridPos b = pl.cell({p.x + size.w - 1, p.y + size.h - 1});
    return {{std::min(a.x, b.x), std::min(a.y, b.y)}, OnScreen(pl, size)};
}

// The local top-left cell of a footprint of `size` (its own) whose top-left
// cell on screen is view cell `v`.
GridPos AnchorAt(const Placement& pl, GridPos v, GridSize size) {
    const GridSize screen = OnScreen(pl, size);
    const GridPos a = pl.local(v);
    const GridPos b = pl.local({v.x + screen.w - 1, v.y + screen.h - 1});
    return {std::min(a.x, b.x), std::min(a.y, b.y)};
}

// `blueprint` turned `turns` quarters clockwise.
Blueprint Turned(Blueprint blueprint, int turns) {
    for (int i = 0; i < ((turns % 4) + 4) % 4; ++i)
        blueprint = rotated_cw(blueprint);
    return blueprint;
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
// within bounds (the pan keys and a left drag pan only with `keys_pan`:
// otherwise the view is kept on the player). Returns whether the canvas is being panned; `panned` is set
// to how far the player's panning moved the view on screen this frame
// (pixels), leaving out what zooming moved it.
bool UpdateCamera(GridSize extent, GridPos focus, ImVec2 canvas_min, ImVec2 canvas_size, bool keys_pan,
                  ImVec2& panned) {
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
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) {
        new_cell = cam.cell * std::pow(kZoomStep, io.MouseWheel);
        TutorialSignalUi(TutorialSignal::Zoomed);
    }
    new_cell = std::clamp(new_cell, min_cell, max_cell);  // also after a window resize
    if (new_cell != cam.cell) {
        const ImVec2 m(io.MousePos.x - canvas_min.x, io.MousePos.y - canvas_min.y);
        const float k = new_cell / cam.cell;
        cam.offset = ImVec2(m.x - (m.x - cam.offset.x) * k, m.y - (m.y - cam.offset.y) * k);
        cam.cell = new_cell;
    }
    const ImVec2 zoomed = cam.offset;  // where zooming left it

    // Pan: the pan keys (W A S D unless rebound: they walk the player
    // instead, on the player's own group, unless `keys_pan`), or a left
    // drag with nothing to build (a left click still inspects; with an item
    // selected, a left drag builds, as ever).
    const ImVec2 keys = keys_pan ? KeyPanDelta() : ImVec2(0.0f, 0.0f);
    cam.offset.x += keys.x;
    cam.offset.y += keys.y;
    if (ImGui::IsItemActivated())
        cam.left_pans = false;
    if (keys_pan && ImGui::IsItemActive() && LeftDragPans() &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, kPanDragThreshold))
        cam.left_pans = true;
    const bool panning = ImGui::IsItemActive() && cam.left_pans && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (panning) {
        cam.offset.x += io.MouseDelta.x;
        cam.offset.y += io.MouseDelta.y;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (keys.x != 0.0f || keys.y != 0.0f || (panning && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)))
        TutorialSignalUi(TutorialSignal::Panned);

    // Keep the middle of the view over the grid.
    const float width = cam.cell * static_cast<float>(extent.w);
    const float height = cam.cell * static_cast<float>(extent.h);
    const ImVec2 kept(std::clamp(cam.offset.x, canvas_size.x * 0.5f - width, canvas_size.x * 0.5f),
                      std::clamp(cam.offset.y, canvas_size.y * 0.5f - height, canvas_size.y * 0.5f));
    if (ImGui::GetTime() < cam.settle_until && !panning) {
        // Just after the group changed (ships docked or undocked, and the
        // view may now be off it): ease back, rather than snap.
        const float k = 1.0f - std::exp(-12.0f * io.DeltaTime);
        cam.offset = ImVec2(cam.offset.x + (kept.x - cam.offset.x) * k, cam.offset.y + (kept.y - cam.offset.y) * k);
    } else {
        cam.offset = kept;
    }
    // Only a frame the player pans in counts (and then, as far as the view
    // moved, kept over the grid); one that only zooms or eases back doesn't.
    const bool pan_input = panning || keys.x != 0.0f || keys.y != 0.0f;
    panned = pan_input ? ImVec2(cam.offset.x - zoomed.x, cam.offset.y - zoomed.y) : ImVec2(0.0f, 0.0f);
    return panning;
}

// The copy tool's box, from local cell `a` to local cell `b` (either way
// round), and the buildings it will take, outlined (the ship placed at `pl`
// in the view, whose (0, 0) is at `origin`, `cell` pixels a cell).
void DrawCopyBox(ImDrawList* draw, const Ship& ship, GridPos a, GridPos b, const Placement& pl, ImVec2 origin,
                 float cell) {
    const GridPos lo{std::min(a.x, b.x), std::min(a.y, b.y)};
    const GridPos hi{std::max(a.x, b.x), std::max(a.y, b.y)};
    const auto [vmin, vsize] = ViewRect(pl, lo, {hi.x - lo.x + 1, hi.y - lo.y + 1});
    const ImVec2 min = CellMin(origin, cell, vmin);
    const ImVec2 max = FootprintMax(min, cell, vsize);
    draw->AddRectFilled(min, max, theme::U32(theme::kAccent, 0.12f));
    for (const GridPos p : ship.placement_order()) {
        const Building* building = ship.building_anchored_at(p);
        const GridSize size = building->footprint();
        if (!building->item_kind() || p.x > hi.x || p.y > hi.y || p.x + size.w <= lo.x || p.y + size.h <= lo.y)
            continue;
        const auto [bv, bsize] = ViewRect(pl, p, size);
        const ImVec2 bmin = CellMin(origin, cell, bv);
        draw->AddRect(bmin, FootprintMax(bmin, cell, bsize), theme::U32(theme::kAccent, 0.7f), 0.0f, 0, 1.5f);
    }
    draw->AddRect(min, max, theme::U32(theme::kAccent), 0.0f, 0, 2.0f);
}

// A ghost of `blueprint` (as it goes on the ship: its own frame) pasted
// with its top-left cell at local cell `at`: what it would add (not what is
// there already), each piece that can't go down outlined (warning-colored
// when it only lacks the items), and its bounds, good or bad. Returns the
// plan.
PastePlan DrawPasteGhost(ImDrawList* draw, const Ship& ship, const Plans& plans, const Blueprint& blueprint,
                         GridPos at, const Placement& pl, ImVec2 origin, float cell) {
    const PastePlan plan = plan_ghost_paste(ship, plans, blueprint, at);
    for (const PasteEntry& e : plan.entries) {
        if (e.satisfied)
            continue;
        const ImU32 bad = theme::U32(e.result == BuildResult::NoneInInventory ? theme::kWarn : theme::kBad);
        const BlueprintBuilding& b = blueprint.buildings[e.building];
        const auto [v, size] = ViewRect(pl, e.at, footprint_of(b.kind, b.facing));
        const ImVec2 min = CellMin(origin, cell, v);
        const ImVec2 max = FootprintMax(min, cell, size);
        DrawBuilding(draw, min, cell, size, b.kind, pl.direction(b.facing), 0.45f);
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
    const auto [v, size] = ViewRect(pl, at, blueprint.size);
    const ImVec2 min = CellMin(origin, cell, v);
    draw->AddRect(min, FootprintMax(min, cell, size), theme::U32(plan.blocked == 0 ? theme::kGood : theme::kBad), 0.0f,
                  0, 2.0f);
    return plan;
}

// Ship `s`'s ghosts, translucent and tinted blue (outlined amber when
// neither `pack` nor its bridge has the building), and a red cross over each
// building marked for removal (see ghosts.h).
void DrawPlans(ImDrawList* draw, const FleetShip& s, const Inventory& pack, const Placement& pl, ImVec2 origin,
               float cell) {
    const Plans& plans = s.plans;
    const ImVec2 clip_min = draw->GetClipRectMin(), clip_max = draw->GetClipRectMax();
    const float line = std::max(1.5f, cell * 0.1f);
    for (const auto& [k, g] : plans.get_ghosts()) {
        const auto [v, size] = ViewRect(pl, g.offset, footprint_of(g.kind, g.facing));
        const ImVec2 min = CellMin(origin, cell, v);
        const ImVec2 max = FootprintMax(min, cell, size);
        if (max.x < clip_min.x || max.y < clip_min.y || min.x > clip_max.x || min.y > clip_max.y)
            continue;
        DrawBuilding(draw, min, cell, size, g.kind, pl.direction(g.facing), 0.6f);
        draw->AddRectFilled(min, max, theme::U32(theme::kGhost, 0.12f));
        if (g.recipe && !g.recipe->outputs.empty())
            DrawCornerItem(draw, min, max, cell, g.recipe->outputs.front().kind);
        if (g.target)
            DrawCornerItem(draw, min, max, cell, *g.target);
        const bool can = Plans::affordable(g, pack, s.ship.inventory());
        draw->AddRect(min, max, theme::U32(can ? theme::kGhost : theme::kGhostLacking, 0.9f), 0.0f, 0,
                      std::max(1.0f, cell * 0.06f));
    }
    for (const int k : plans.get_marks()) {
        const GridPos at = Plans::cell_of(k);
        const Building* b = s.ship.building_anchored_at(at);
        if (!b)
            continue;
        const auto [v, size] = ViewRect(pl, at, b->footprint());
        const ImVec2 min = CellMin(origin, cell, v);
        const ImVec2 max = FootprintMax(min, cell, size);
        if (max.x < clip_min.x || max.y < clip_min.y || min.x > clip_max.x || min.y > clip_max.y)
            continue;
        const ImU32 red = theme::U32(theme::kRemovalMark, 0.9f);
        const float inset = cell * 0.2f;
        draw->AddRectFilled(min, max, theme::U32(theme::kRemovalMark, 0.15f));
        draw->AddLine(ImVec2(min.x + inset, min.y + inset), ImVec2(max.x - inset, max.y - inset), red, line);
        draw->AddLine(ImVec2(max.x - inset, min.y + inset), ImVec2(min.x + inset, max.y - inset), red, line);
        draw->AddRect(min, max, red, 0.0f, 0, std::max(1.0f, cell * 0.06f));
    }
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
void DrawTunnelLinks(ImDrawList* draw, const Ship& ship, const Building* inspected, bool all, const Placement& pl,
                     ImVec2 origin, float cell) {
    if (!all && !dynamic_cast<const Tunnel*>(inspected))
        return;
    for (const GridPos p : ship.placement_order()) {
        const auto* tunnel = dynamic_cast<const Tunnel*>(ship.building_anchored_at(p));
        if (!tunnel || !tunnel->get_exit())
            continue;
        if (all || tunnel == inspected || ship.building_anchored_at(*tunnel->get_exit()) == inspected)
            DrawTunnelLink(draw, pl.cell(p), pl.cell(*tunnel->get_exit()), origin, cell);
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

// A ghost of `kind` at `anchor` facing `facing`, with the settings last
// picked for its kind, as a building placed there would get them.
BlueprintBuilding GhostPiece(ItemKind kind, GridPos anchor, Direction facing) {
    BlueprintBuilding piece;
    piece.kind = kind;
    piece.offset = anchor;
    piece.facing = facing;
    const auto last = g_settings.last.find(static_cast<int>(kind));
    if (last != g_settings.last.end()) {
        piece.recipe = last->second.recipe;
        piece.target = last->second.target;
        if (last->second.has_filter)
            piece.filter = last->second.filter;
        piece.only_when_requested = last->second.only_when_requested;
    }
    return piece;
}

// Turns the belt this drag put at `p` to face `facing` (taking it up and
// putting it down again), so the one before a corner points round it.
void RefaceDragged(Ship& ship, Plans& plans, BuildHistory& history, GridPos p, ItemKind kind, Direction facing) {
    const std::vector<GridPos>& placed = g_build.drag_placed;
    if (std::find(placed.begin(), placed.end(), p) == placed.end())
        return;
    // A ghost it planned there turns the same way.
    if (const BlueprintBuilding* ghost = plans.ghost_at(p);
        ghost && ghost->offset == p && ghost->kind == kind && ghost->facing != facing) {
        history.touch_ghost(plans, p);
        BlueprintBuilding turned = *plans.unplan(p);
        const Direction before = turned.facing;
        turned.facing = facing;
        if (plans.plan(ship, turned) != BuildResult::Ok) {
            turned.facing = before;
            plans.plan(ship, turned);
        }
        return;
    }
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
// A lane of a docked port opens its pop-over instead.
void InspectAt(Fleet& fleet, const Ship& ship, int id, GridPos p) {
    if (const auto* port = dynamic_cast<const DockPort*>(ship.building_at(p))) {
        const DockSide side = dock_side_facing(port->get_outward());
        if (fleet.dock_on(id, side)) {
            for (int lane = 0; lane < kDockLanes; ++lane)
                if (ship.port_cell(side, lane) == p)
                    OpenLanePopover(id, side, lane);
            return;
        }
    }
    Inspect(ship, id, p);
}

// One frame of a left press or drag that builds, the mouse over `cell`:
// places the selected item on every cell from the last one the drag was over
// to this one, a step at a time, so a quick drag leaves no gaps; belts turn
// to face the way it goes. Belt tunnels go down on the press only: a row of
// them would pair off cell by cell. A press that fails to build inspects the
// building there, or says why. (With nothing selected, a press does nothing
// here: the click inspects on release, in DrawShipGrid, unless it panned.)
// `cell` is a local cell of the ship, placed at `pl` in the view; the
// selected item's footprint goes with its top-left corner on screen there,
// facing as build.facing is seen on screen. Within the player's reach, and
// in their pack, it's built at once (a ghost in the way gives way);
// otherwise it's planned as a ghost (see ghosts.h), for them to build when
// they come (or from the ship's bridge).
void BuildDrag(World& world, Ship& ship, BuildHistory& history, const Placement& pl, GridPos cell) {
    Fleet& fleet = world.get_fleet();
    Plans& plans = fleet.find(g_build.drag_ship)->plans;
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
            const Direction way = DirectionBetween(prev, p);
            build.facing = pl.direction(way);
            RefaceDragged(ship, plans, history, prev, kind, way);
        }
        const Direction facing = pl.local_direction(build.facing);
        const GridPos anchor = AnchorAt(pl, pl.cell(p), footprint_of(kind, facing));
        const GridSize size = footprint_of(kind, facing);
        if (!InReach(world, build.drag_ship, anchor, size) ||
            ship.can_place(kind, anchor, facing) == BuildResult::NoneInInventory) {
            history.touch_ghost(plans, anchor);
            result = plans.plan(ship, GhostPiece(kind, anchor, facing));
            if (result == BuildResult::Ok && plans.ghost_at(anchor)) {
                build.drag_placed.push_back(anchor);
                PlayUi(audio::Sound::BuildBlueprintPlace, 0.6f);
                TutorialSignalUi(TutorialSignal::PlannedGhost);
            }
            prev = p;
            continue;
        }
        // Ghosts in the way give way to a building put down by hand.
        if (ship.can_place(kind, anchor, facing) == BuildResult::Ok)
            for (int y = anchor.y; y < anchor.y + size.h; ++y)
                for (int x = anchor.x; x < anchor.x + size.w; ++x)
                    if (plans.ghost_at({x, y})) {
                        history.touch_ghost(plans, {x, y});
                        plans.unplan({x, y});
                    }
        history.touch(ship, anchor);
        result = ship.place(kind, anchor, facing);
        if (result == BuildResult::Ok) {
            build.drag_placed.push_back(anchor);
            ApplyLastSettings(ship, anchor, kind);
            AddBuildBeam(build.drag_ship, anchor, size, false);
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

// One frame of a right press or drag over `cell` of ship `ship_id`: takes
// away a ghost there (wherever it is), removes a building the player
// reaches, and marks one they don't for removal (see ghosts.h); a click on
// a marked one clears its mark instead.
void RemoveDrag(World& world, Ship& ship, int ship_id, GridPos cell) {
    const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    Plans& plans = world.get_fleet().find(ship_id)->plans;
    BuildHistory& history = History(ship_id);
    if (plans.ghost_at(cell)) {
        history.touch_ghost(plans, cell);
        plans.unplan(cell);
        PlayUi(audio::Sound::BuildRemove, 0.6f);
        return;
    }
    if (!ship.building_at(cell)) {
        if (clicked)
            SetBuildMessage(BuildResult::NothingThere);
        return;
    }
    const GridPos anchor = *ship.anchor_of(cell);
    if (InReach(world, ship_id, anchor, ship.building_anchored_at(anchor)->footprint())) {
        history.touch(ship, cell);
        const GridSize size = ship.building_anchored_at(anchor)->footprint();
        const BuildResult r = ship.remove_building(cell);
        if (r == BuildResult::Ok) {
            AddBuildBeam(ship_id, anchor, size, true);
            PlayUi(audio::Sound::BuildRemove);
            TutorialSignalUi(TutorialSignal::RemovedBuilding);
        } else if (clicked)
            SetBuildMessage(r);
        return;
    }
    if (plans.marked(anchor)) {
        if (clicked) {
            history.touch_mark(ship, plans, cell);
            plans.unmark(ship, cell);
            PlayUi(audio::Sound::UiToggleOff);
        }
        return;
    }
    history.touch_mark(ship, plans, cell);
    if (plans.mark(ship, cell))
        PlayUi(audio::Sound::BuildRemove, 0.6f);
    else if (clicked)
        SetBuildMessage(BuildResult::NotRemovable);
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
        TutorialSignalUi(TutorialSignal::PastedSettings);
    } else if (pressed && here && !SameSettings(*here, *g_settings.copied)) {
        SetMessage("Those settings don't fit this building");
    }
}

// Ships' names show over their bridges zoomed out all the way, or a wheel
// notch in from there (kZoomStep), but not two: cells under this many
// times their size zoomed out all the way.
constexpr float kNameZoom = kZoomStep * 1.1f;

// A ship's name, centered on `center` on a dark plate.
void DrawShipName(ImDrawList* draw, ImVec2 center, const std::string& name) {
    const ImVec2 size = ImGui::CalcTextSize(name.c_str());
    const ImVec2 pad = ImGui::GetStyle().FramePadding;
    const ImVec2 at(std::floor(center.x - size.x * 0.5f), std::floor(center.y - size.y * 0.5f));
    draw->AddRectFilled(ImVec2(at.x - pad.x, at.y - pad.y), ImVec2(at.x + size.x + pad.x, at.y + size.y + pad.y),
                        theme::U32(theme::kShadow, 0.7f), ImGui::GetStyle().FrameRounding);
    draw->AddText(at, theme::U32(theme::kText), name.c_str());
}

// How long the mouse rests on a building before its tooltip shows.
constexpr double kTooltipDelay = 0.35;

// One ship of the group on screen: where its grid goes in the view.
struct Shown {
    FleetShip* fleet_ship;
    Placement at;
};

// In the grid's top-left corner, at `at`: how many ghosts and removal marks
// wait on the ships of `view`, and what buildings the ghosts lack, beyond
// what `pack` and each ship's bridge hold ("38 ghosts: need 12 Transport
// belt, 2 Solar furnace"), and whether removals wait for room in `pack`.
void DrawPlansCount(ImDrawList* draw, const std::vector<Shown>& view, const Inventory& pack, ImVec2 at) {
    std::size_t ghosts = 0, marks = 0;
    Inventory lacking;
    for (const Shown& s : view) {
        ghosts += s.fleet_ship->plans.get_ghosts().size();
        marks += s.fleet_ship->plans.get_marks().size();
        lacking.add(s.fleet_ship->plans.lacking(pack, s.fleet_ship->ship.inventory()));
    }
    if (ghosts == 0 && marks == 0)
        return;
    std::string text;
    if (ghosts > 0)
        text = std::to_string(ghosts) + (ghosts == 1 ? " ghost" : " ghosts");
    if (marks > 0)
        text += (text.empty() ? "" : ", ") + std::to_string(marks) + " to remove";
    std::string need;
    for (const ItemStack& st : lacking.stacks())
        need += (need.empty() ? "need " : ", ") + std::to_string(st.count) + " " + item_name(st.kind);
    if (marks > 0 && pack.slots_used() >= pack.slots())
        need += std::string(need.empty() ? "" : "; ") + "your inventory is full: removals wait";
    const ImVec2 pad = ImGui::GetStyle().FramePadding;
    const float line = ImGui::GetTextLineHeight();
    const ImVec2 size1 = ImGui::CalcTextSize(text.c_str());
    const ImVec2 size2 = need.empty() ? ImVec2(0.0f, 0.0f) : ImGui::CalcTextSize(need.c_str());
    const ImVec2 min(at.x + pad.x * 2.0f, at.y + pad.y * 2.0f);
    const ImVec2 max(min.x + std::max(size1.x, size2.x) + pad.x * 2.0f,
                     min.y + line * (need.empty() ? 1.0f : 2.0f) + pad.y * 2.0f);
    draw->AddRectFilled(min, max, theme::U32(theme::kShadow, 0.75f), ImGui::GetStyle().FrameRounding);
    draw->AddText(ImVec2(min.x + pad.x, min.y + pad.y), theme::U32(theme::kGhost), text.c_str());
    if (!need.empty())
        draw->AddText(ImVec2(min.x + pad.x, min.y + pad.y + line), theme::U32(theme::kGhostLacking), need.c_str());
}

// Remote view's marks on the grid from `min` to `max`: a blue frame round
// it, and a banner at the top naming the ship shown and where it is.
void DrawRemoteFrame(ImDrawList* draw, const World& world, int ship, ImVec2 min, ImVec2 max) {
    draw->AddRect(min, max, theme::U32(theme::kGhost, 0.9f), 0.0f, 0, 3.0f);
    const FleetShip* s = world.get_fleet().find(ship);
    if (!s)
        return;
    const std::string text = "Remote view: " + s->name + ", at " + world.get_map().at(s->sector).name + "  (" +
                             KeyName(Action::RemoteView) + " or " + KeyName(Action::Pause) + ": back to you)";
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    const ImVec2 pad = ImGui::GetStyle().FramePadding;
    const ImVec2 at(std::floor((min.x + max.x - size.x) * 0.5f), min.y + pad.y * 2.0f);
    draw->AddRectFilled(ImVec2(at.x - pad.x, at.y - pad.y), ImVec2(at.x + size.x + pad.x, at.y + size.y + pad.y),
                        theme::U32(theme::kShadow, 0.8f), ImGui::GetStyle().FrameRounding);
    draw->AddText(at, theme::U32(theme::kGhost), text.c_str());
}

// The ship of `view` that view cell `v` belongs to: the one with hull there,
// else the one whose hull is nearest, and that cell in its grid.
std::pair<const Shown*, GridPos> ShipAt(const std::vector<Shown>& view, GridPos v) {
    const Shown* best = &view.front();
    int best_gap = 1 << 30;
    for (const Shown& s : view) {
        const GridPos local = s.at.local(v);
        const Ship& ship = s.fleet_ship->ship;
        if (ship.has_hull(local))
            return {&s, local};
        const auto [min, size] = ship.hull_bounds();
        const auto [vmin, vsize] = ViewRect(s.at, min, size);
        const auto gap_along = [](int x, int lo, int n) { return x < lo ? lo - x : x >= lo + n ? x - (lo + n - 1) : 0; };
        const int gap = gap_along(v.x, vmin.x, vsize.w) + gap_along(v.y, vmin.y, vsize.h);
        if (gap < best_gap) {
            best_gap = gap;
            best = &s;
        }
    }
    return {best, best->at.local(v)};
}

// Draws ship `ship` (ship `id`) placed at `pl` in the view, whose (0, 0) is
// at `origin`: its hull, buildings and the items on them, its own cells from
// `lo` to `hi`.
void DrawShipCells(ImDrawList* draw, const Ship& ship, int id, const Placement& pl, ImVec2 origin, float cell,
                   GridPos lo, GridPos hi) {
    const ImU32 hull = theme::U32(theme::kTileHull);
    for (int y = lo.y; y <= hi.y; ++y) {
        for (int x = lo.x; x <= hi.x; ++x) {
            const GridPos p{x, y};
            if (ship.has_hull(p)) {
                const ImVec2 min = CellMin(origin, cell, pl.cell(p));
                DrawHull(draw, min, ImVec2(min.x + cell, min.y + cell), cell, hull);
            }
        }
    }
    // Buildings after all the hull, since larger ones overlap later cells.
    // Ones anchored up to kMaxFootprint - 1 cells above / left of the cells
    // drawn still reach into them.
    constexpr int kMaxFootprint = kBridgeSize;  // the largest building
    for (int y = std::max(0, lo.y - (kMaxFootprint - 1)); y <= hi.y; ++y)
        for (int x = std::max(0, lo.x - (kMaxFootprint - 1)); x <= hi.x; ++x)
            if (const Building* b = ship.building_anchored_at({x, y})) {
                const auto [v, size] = ViewRect(pl, {x, y}, b->footprint());
                const ImVec2 min = CellMin(origin, cell, v);
                const auto* tunnel = dynamic_cast<const Tunnel*>(b);
                // A machine or collector on standby (the bridge has what it
                // requests), dimmed; a docking port's lane, closed.
                const auto* collector = dynamic_cast<const Collector*>(b);
                const auto* machine = dynamic_cast<const Machine*>(b);
                const auto* port = dynamic_cast<const DockPort*>(b);
                const bool standby = (collector && collector->on_standby()) || (machine && machine->on_standby()) ||
                                     (port && port->get_mode() == PortMode::Off);
                const float alpha = standby ? 0.55f : 1.0f;
                // A port's arrow points the way its lane carries items; out
                // of the hull while it's closed.
                const Direction facing =
                    pl.direction(port && port->get_mode() == PortMode::Off ? port->get_outward() : b->facing());
                DrawBuilding(draw, min, cell, size, b->item_kind(), facing, alpha, tunnel && tunnel->is_exit(),
                             b->item_kind() && sprites::HasShapes(*b->item_kind()) ? BeltShapeAt(ship, {x, y}, b->facing())
                                                                                     : sprites::BeltShape::Straight);
                const ImVec2 max = FootprintMax(min, cell, size);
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
                if (b == InspectedBuilding(ship, id))
                    DrawCornerBrackets(draw, min, max, theme::U32(theme::kAccent), cell);
            }
    // Items on belts, junctions and routers, over every building (they
    // cross onto the next cell).
    for (int y = lo.y; y <= hi.y; ++y)
        for (int x = lo.x; x <= hi.x; ++x) {
            const Building* b = ship.building_anchored_at({x, y});
            if (!b)
                continue;
            const ImVec2 min = CellMin(origin, cell, pl.cell({x, y}));
            if (const auto* belt = dynamic_cast<const Conveyor*>(b))
                DrawBeltItems(draw, *belt, min, cell, pl.direction(belt->facing()));
            else if (const auto* junction = dynamic_cast<const Junction*>(b))
                DrawJunctionItems(draw, *junction, min, cell, pl.turns);
            else if (const auto* router = dynamic_cast<const Router*>(b))
                DrawRouterItem(draw, *router, min, cell);
        }
}

// The hull of every ship of `ghost` (placed in the view), flat, in `color`:
// where a ship's group would go, docked.
void DrawGhostHulls(ImDrawList* draw, const Fleet& fleet, const std::vector<Shown>& ghost, ImVec2 origin, float cell,
                    ImU32 color) {
    for (const Shown& g : ghost) {
        const ShipLayout* layout = g.fleet_ship->ship.get_layout();
        if (!layout)
            continue;
        for (const HullRect& r : layout->hull) {
            const auto [v, size] = ViewRect(g.at, layout_to_grid(*layout, r.at), r.size);
            const ImVec2 min = CellMin(origin, cell, v);
            draw->AddRectFilled(min, FootprintMax(min, cell, size), color);
        }
    }
    (void)fleet;
}

// A ghost of a new ship in `layout`, placed at `pl` in the view: its hull,
// flat, in `hull`, then its bridge and ion thrusters faded.
void DrawLayoutGhost(ImDrawList* draw, const ShipLayout& layout, const Placement& pl, ImVec2 origin, float cell,
                     ImU32 hull) {
    for (const HullRect& r : layout.hull) {
        const auto [v, size] = ViewRect(pl, layout_to_grid(layout, r.at), r.size);
        const ImVec2 min = CellMin(origin, cell, v);
        draw->AddRectFilled(min, FootprintMax(min, cell, size), hull);
    }
    const auto [bv, bsize] = ViewRect(pl, layout_to_grid(layout, layout.bridge), {kBridgeSize, kBridgeSize});
    DrawBuilding(draw, CellMin(origin, cell, bv), cell, bsize, std::nullopt, pl.direction(Direction::North), 0.55f);
    for (const GridPos e : layout.engines) {
        const auto [ev, esize] = ViewRect(pl, layout_to_grid(layout, e), footprint_of(ItemKind::IonThruster));
        DrawBuilding(draw, CellMin(origin, cell, ev), cell, esize, ItemKind::IonThruster,
                     pl.direction(Direction::North), 0.55f);
    }
}

// The screen rectangle of the lanes of a port on `side` whose lane 0 is at
// the ship's cell `first`, the ship placed at `pl`.
std::pair<ImVec2, ImVec2> PortRect(GridPos first, DockSide side, const Placement& pl, ImVec2 origin, float cell) {
    const GridPos step = port_lane_step(side);
    const auto [v, size] = ViewRect(pl, first, {1 + step.x * (kDockLanes - 1), 1 + step.y * (kDockLanes - 1)});
    const ImVec2 min = CellMin(origin, cell, v);
    return {min, FootprintMax(min, cell, size)};
}

// The four lanes of ship `ship`'s port on `side`, placed at `pl`, outlined.
void OutlinePort(ImDrawList* draw, const Ship& ship, DockSide side, const Placement& pl, ImVec2 origin, float cell,
                 ImU32 color, float thickness) {
    const auto [min, max] = PortRect(ship.port_cell(side, 0), side, pl, origin, cell);
    draw->AddRect(min, max, color, 0.0f, 0, thickness);
}

// The picker of ports to dock the armed port to (see DockUiState): each
// other docked group in its sector (a ship on its own is a group of one),
// drawn small as it's laid out (group_view), its free ports to click. Sets
// g_dock.preview to the port the mouse is on.
void DrawDockPicker(Fleet& fleet, const FleetShip& armed, ImVec2 at) {
    DockUiState& dock = g_dock;
    dock.preview.reset();
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetNextWindowPos(at, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (!ImGui::Begin("##dock_picker", nullptr,
                      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                          ImGuiWindowFlags_NoNav)) {
        ImGui::End();
        return;
    }
    ImGui::Text("Dock %s's %s port to...", armed.name.c_str(), PortName(dock.side));
    ImGui::TextColored(theme::kTextDim, "Click a port of another ship here. Right-click or %s to cancel.",
                       KeyName(Action::Pause));
    // Ships already shown (as part of a group listed before), the armed
    // ship's group among them.
    std::vector<int> seen = fleet.group(armed.id);
    bool any = false;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        if (std::find(seen.begin(), seen.end(), s->id) != seen.end() || s->sector != armed.sector ||
            s->in_transit() || armed.in_transit())
            continue;
        const std::vector<GroupMember> members = fleet.group_view(s->id);
        for (const GroupMember& m : members)
            seen.push_back(m.id);
        // The group's hull, in its frame: the box holding it all.
        GridPos lo{1 << 30, 1 << 30};
        GridPos hi{-(1 << 30), -(1 << 30)};
        std::string title;
        for (const GroupMember& m : members) {
            const FleetShip* fs = fleet.find(m.id);
            const ShipLayout* layout = fs ? fs->ship.get_layout() : nullptr;
            if (!layout)
                continue;
            title += (title.empty() ? "" : " + ") + fs->name;
            for (const HullRect& r : layout->hull) {
                const auto [v, size] = ViewRect(m.at, layout_to_grid(*layout, r.at), r.size);
                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
                hi = {std::max(hi.x, v.x + size.w), std::max(hi.y, v.y + size.h)};
            }
        }
        if (title.empty())
            continue;
        any = true;
        ImGui::PushID(s->id);
        theme::SubHeading(title.c_str());
        // The group, `scale` pixels a cell, at most `box_w` by `box_h`, with
        // a margin for its ports.
        const float w = static_cast<float>(hi.x - lo.x);
        const float h = static_cast<float>(hi.y - lo.y);
        const float box_w = fh * 9.0f;
        const float box_h = fh * 5.0f;
        const float scale = std::min(box_w / w, box_h / h);
        const float margin = fh * 0.4f;
        const ImVec2 origin(ImGui::GetCursorScreenPos().x + margin, ImGui::GetCursorScreenPos().y + margin);
        const auto to_screen = [&](GridPos v) {
            return ImVec2(origin.x + static_cast<float>(v.x - lo.x) * scale,
                          origin.y + static_cast<float>(v.y - lo.y) * scale);
        };
        ImDrawList* draw = ImGui::GetWindowDrawList();
        for (const GroupMember& m : members) {
            const ShipLayout* layout = fleet.find(m.id)->ship.get_layout();
            if (!layout)
                continue;
            for (const HullRect& r : layout->hull) {
                const auto [v, size] = ViewRect(m.at, layout_to_grid(*layout, r.at), r.size);
                draw->AddRectFilled(to_screen(v), to_screen({v.x + size.w, v.y + size.h}),
                                    theme::U32(theme::kTileHull));
            }
        }
        const ImVec2 after(ImGui::GetCursorScreenPos().x,
                           origin.y + h * scale + margin + ImGui::GetStyle().ItemSpacing.y);
        for (const GroupMember& m : members) {
            const FleetShip* target = fleet.find(m.id);
            if (!target->ship.get_layout())
                continue;
            ImGui::PushID(m.id);
            for (const DockSide side : kDockSides) {
                if (fleet.dock_on(m.id, side))
                    continue;  // docked within the group
                const GridPos first = target->ship.port_cell(side, 0);
                const GridPos step = port_lane_step(side);
                const auto [v, size] =
                    ViewRect(m.at, first, {1 + step.x * (kDockLanes - 1), 1 + step.y * (kDockLanes - 1)});
                ImVec2 min = to_screen(v);
                ImVec2 max = to_screen({v.x + size.w, v.y + size.h});
                // Big enough to click: grown about its middle.
                const float grow = std::max(0.0f, fh * 0.45f - std::min(max.x - min.x, max.y - min.y)) * 0.5f;
                min = ImVec2(min.x - grow, min.y - grow);
                max = ImVec2(max.x + grow, max.y + grow);
                const FleetResult result = fleet.can_dock(armed.id, dock.side, m.id, side);
                ImGui::SetCursorScreenPos(min);
                ImGui::PushID(static_cast<int>(side));
                const bool clicked = ImGui::InvisibleButton("##port", ImVec2(max.x - min.x, max.y - min.y));
                const bool hovered = ImGui::IsItemHovered();
                ImGui::PopID();
                const ImVec4 color = result == FleetResult::Ok ? theme::kGood : theme::kBad;
                draw->AddRectFilled(min, max, theme::U32(color, hovered ? 1.0f : 0.6f));
                if (hovered) {
                    dock.preview = std::pair{m.id, side};
                    if (result == FleetResult::Ok)
                        ImGui::SetTooltip("Dock to %s's %s port", target->name.c_str(), PortName(side));
                    else
                        ImGui::SetTooltip("%s's %s port: %s", target->name.c_str(), PortName(side),
                                          describe(result));
                }
                if (clicked) {
                    if (result == FleetResult::Ok) {
                        const std::string name = target->name;
                        fleet.dock(armed.id, dock.side, m.id, side);
                        PlayUi(audio::Sound::GameCargoLand);
                        SetMessage("Docked with " + name + ": click a lane of its docking port to set it", theme::kGood);
                        dock = {};
                        break;
                    }
                    SetMessage(describe(result));
                }
            }
            ImGui::PopID();
            if (!dock.ship)
                break;  // docked: the group is out of date
        }
        ImGui::SetCursorScreenPos(after);
        ImGui::Dummy(ImVec2(box_w + margin * 2.0f, 0.0f));
        ImGui::PopID();
        if (!dock.ship)
            break;  // docked: the list is out of date
    }
    if (!any)
        ImGui::TextColored(theme::kTextDim, "No other ship in this sector to dock with.");
    ImGui::End();
}

// The two buttons turning the view a quarter either way, at the canvas's
// top-right corner `corner`.
void DrawTurnButtons(ImVec2 corner) {
    const float fh = ImGui::GetFrameHeight();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::SetNextWindowPos(ImVec2(corner.x - style.WindowPadding.x, corner.y + style.WindowPadding.y),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    if (ImGui::Begin("##turn_view", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoNav)) {
        if (theme::ArrowButton("##turn_left", ImGuiDir_Left))
            g_camera.turn_request -= 1;
        ImGui::SetItemTooltip("Turn the view a quarter left (%s)", KeyName(Action::TurnViewLeft));
        ImGui::SameLine();
        if (theme::ArrowButton("##turn_right", ImGuiDir_Right))
            g_camera.turn_request += 1;
        ImGui::SetItemTooltip("Turn the view a quarter right (%s)", KeyName(Action::TurnViewRight));
    }
    (void)fh;
    ImGui::End();
}

// Space streaming past behind a ship in transit, over the canvas `min`..
// `max`: a darker sky, and stars in three layers drawn as streaks running
// the way `flow` points (a unit vector on screen: from the bow to the
// stern), the nearer ones longer, brighter and faster, with now and then a
// long teal streak racing by. Worked out afresh each frame from the time.
void DrawTransitBackdrop(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec2 flow) {
    const float w = max.x - min.x;
    const float h = max.y - min.y;
    if (w <= 0.0f || h <= 0.0f)
        return;
    draw->AddRectFilled(min, max, theme::U32(theme::kShadow, 0.55f));
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const ImVec2 across(-flow.y, flow.x);
    // Every star runs along a line the diagonal long, so the whole canvas
    // is covered whichever way they stream.
    const float span = std::hypot(w, h);
    const float scale = ImGui::GetFrameHeight() / 20.0f;  // follows DPI scaling
    const float t = static_cast<float>(ImGui::GetTime());
    struct Layer {
        float per_star;  // square pixels of sky per star
        float speed;     // pixels per second (before DPI scaling)
        float length;    // streak length, pixels
        float width;
        float brightness;
    };
    static constexpr Layer kLayers[] = {
        {1800.0f, 60.0f, 6.0f, 1.0f, 0.35f},
        {4200.0f, 160.0f, 18.0f, 1.3f, 0.6f},
        {11000.0f, 420.0f, 46.0f, 1.8f, 0.9f},
    };
    for (std::uint32_t layer = 0; layer < 3; ++layer) {
        const Layer& l = kLayers[layer];
        const int count = std::min(500, static_cast<int>(span * span / (l.per_star * scale * scale)));
        for (int i = 0; i < count; ++i) {
            const std::uint32_t n = static_cast<std::uint32_t>(i) + layer * 1000u;
            const float speed = l.speed * scale * (0.7f + 0.6f * Hash01(n, 11));
            const float along = std::fmod(Hash01(n, 12) * span + t * speed, span) - span * 0.5f;
            const float side = (Hash01(n, 13) - 0.5f) * span;
            const ImVec2 head(center.x + flow.x * along + across.x * side, center.y + flow.y * along + across.y * side);
            if (head.x < min.x - 60.0f || head.x > max.x + 60.0f || head.y < min.y - 60.0f || head.y > max.y + 60.0f)
                continue;
            const float len = l.length * scale * (0.6f + 0.8f * Hash01(n, 14));
            const ImVec2 tail(head.x - flow.x * len, head.y - flow.y * len);
            const float tint = Hash01(n, 15);
            const ImVec4 color = tint < 0.15f ? theme::kTeal : tint < 0.22f ? theme::kAccentHover : theme::kText;
            const float a = l.brightness * (0.6f + 0.4f * Hash01(n, 16));
            draw->AddLine(tail, head, theme::U32(color, a), l.width * scale);
        }
    }
    // The odd long streak, fast and faint.
    constexpr int kRacers = 14;
    for (int i = 0; i < kRacers; ++i) {
        const std::uint32_t n = static_cast<std::uint32_t>(i) + 5000u;
        const float speed = span * (1.2f + 1.5f * Hash01(n, 21));
        const float len = span * (0.15f + 0.25f * Hash01(n, 22));
        const float run = span * 2.0f + len;  // a pause off screen between passes
        const float along = std::fmod(Hash01(n, 23) * run + t * speed, run) - span * 0.5f;
        const float side = (Hash01(n, 24) - 0.5f) * span;
        const ImVec2 head(center.x + flow.x * along + across.x * side, center.y + flow.y * along + across.y * side);
        const ImVec2 tail(head.x - flow.x * len, head.y - flow.y * len);
        draw->AddLine(tail, head, theme::U32(theme::kTeal, 0.18f + 0.2f * Hash01(n, 25)), 1.2f * scale);
    }
}

// The exhaust of ship `ship`'s ion thrusters while it's in transit, placed
// at `pl` in the view: from the middle of each thruster's stern edge, a
// plume of glowing particles streaming out behind the ship (its local
// South), hot and white at the nozzle, cooling to teal and fading as they
// spread. Worked out afresh each frame from the time.
void DrawThrusterPlumes(ImDrawList* draw, const Ship& ship, const Placement& pl, ImVec2 origin, float cell) {
    const ShipLayout* layout = ship.get_layout();
    if (!layout)
        return;
    const GridPos back = turn_step({0, 1}, pl.turns);
    const ImVec2 out(static_cast<float>(back.x), static_cast<float>(back.y));
    const ImVec2 across(-out.y, out.x);
    const GridSize size = footprint_of(ItemKind::IonThruster);
    const float t = static_cast<float>(ImGui::GetTime());
    const float length = cell * 9.0f;  // how far a particle gets before it's gone
    const float width = cell * static_cast<float>(size.w) * 0.55f;
    constexpr int kParticles = 70;
    for (std::size_t e = 0; e < layout->engines.size(); ++e) {
        // The nozzle: the middle of the stern edge, in the ship's own cells
        // (as a point, not a cell), then in the view.
        const GridPos at = layout_to_grid(*layout, layout->engines[e]);
        const GridPos corner = pl.cell(at);  // that cell's place in the view
        // The middle of the stern edge, as an offset from the top-left cell's
        // corner in the ship's frame, turned into the view's.
        const float lx = static_cast<float>(size.w) * 0.5f;
        const float ly = static_cast<float>(size.h);
        ImVec2 local(lx, ly);
        switch (((pl.turns % 4) + 4) % 4) {
        case 1: local = ImVec2(1.0f - ly, lx); break;
        case 2: local = ImVec2(1.0f - lx, 1.0f - ly); break;
        case 3: local = ImVec2(ly, 1.0f - lx); break;
        default: break;
        }
        const ImVec2 cmin = CellMin(origin, cell, corner);
        const ImVec2 nozzle(cmin.x + local.x * cell, cmin.y + local.y * cell);
        // A soft glow at the nozzle, flickering.
        const float flicker = 0.8f + 0.2f * std::sin(t * 37.0f + static_cast<float>(e) * 2.1f);
        draw->AddCircleFilled(ImVec2(nozzle.x + out.x * cell * 0.4f, nozzle.y + out.y * cell * 0.4f),
                              width * 0.75f * flicker, theme::U32(theme::kTeal, 0.25f), 16);
        for (int i = 0; i < kParticles; ++i) {
            const std::uint32_t n = static_cast<std::uint32_t>(i) + static_cast<std::uint32_t>(e) * 131u;
            const float rate = 1.6f + 1.2f * Hash01(n, 31);  // lives a second
            const float life = std::fmod(Hash01(n, 32) + t * rate, 1.0f);
            const float spread = (Hash01(n, 33) - 0.5f) * width * (0.35f + 1.3f * life);
            const float dist = length * life * (0.75f + 0.5f * Hash01(n, 34));
            const ImVec2 p(nozzle.x + out.x * dist + across.x * spread, nozzle.y + out.y * dist + across.y * spread);
            const float radius = std::max(1.0f, cell * (0.45f - 0.3f * life) * (0.7f + 0.6f * Hash01(n, 35)));
            // White hot, then teal, then gone.
            const ImVec4 hot = theme::kText;
            const ImVec4 cool = theme::kTeal;
            const float k = std::min(1.0f, life * 2.5f);
            const ImVec4 color(hot.x + (cool.x - hot.x) * k, hot.y + (cool.y - hot.y) * k,
                               hot.z + (cool.z - hot.z) * k, 1.0f);
            const float a = (1.0f - life) * (1.0f - life) * 0.9f;
            draw->AddCircleFilled(p, radius, theme::U32(color, a), 8);
        }
    }
}

// How long turning the view takes to play out, in seconds.
constexpr double kTurnSeconds = 0.22;

// How far the view is drawn turned back from where it is (radians,
// clockwise on screen), as a turn eases in; 0 once it's done.
float TurnAngle(const Camera& cam) {
    const double age = ImGui::GetTime() - cam.turn_at;
    if (age >= kTurnSeconds || age < 0.0)
        return 0.0f;
    const float u = static_cast<float>(age / kTurnSeconds);
    const float left = 1.0f - u;
    return cam.turn_from * left * left * left;  // eases out: fast, then settling
}

// `v` turned `angle` radians clockwise on screen (y down).
ImVec2 Rotated(ImVec2 v, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return ImVec2(v.x * c - v.y * s, v.x * s + v.y * c);
}

// Turns everything drawn into `draw` since its vertex `first` by `angle`
// radians clockwise about `center`.
void RotateDrawn(ImDrawList* draw, int first, ImVec2 center, float angle) {
    if (angle == 0.0f)
        return;
    for (int i = first; i < draw->VtxBuffer.Size; ++i) {
        ImVec2& p = draw->VtxBuffer[i].pos;
        const ImVec2 r = Rotated(ImVec2(p.x - center.x, p.y - center.y), angle);
        p = ImVec2(center.x + r.x, center.y + r.y);
    }
}

// The point `p` (in cells, not a cell) turned `turns` quarters clockwise
// about the origin, as turn_cell turns cells.
ImVec2 TurnPoint(ImVec2 p, int turns) {
    switch (((turns % 4) + 4) % 4) {
    case 1:  return ImVec2(-p.y, p.x);
    case 2:  return ImVec2(-p.x, -p.y);
    case 3:  return ImVec2(p.y, -p.x);
    default: return p;
    }
}

// After ships dock or undock, how long the view takes to ease back over the
// grid (if it's off it), in seconds.
constexpr double kSettleSeconds = 0.6;
// A ship undocking: how long it's drawn drifting away from the group, in
// seconds, and how far it drifts, in cells...
constexpr double kUndockSeconds = 0.6;
constexpr float kUndockDrift = 10.0f;
// ...or at least this much of the canvas (its shorter side), zoomed out.
constexpr float kUndockDriftView = 0.12f;

// The middle of ship `at`'s grid in the view, in cells (every layout is
// centered on its grid).
ImVec2 ShipMiddle(const Placement& at) {
    const GridPos c = at.cell({kShipGridSize / 2, kShipGridSize / 2});
    return ImVec2(static_cast<float>(c.x) + 0.5f, static_cast<float>(c.y) + 0.5f);
}

// Docking and undocking change the group shown: its frame (from its oldest
// ship) can move or turn, and so can the view's bounds. Keeps a ship that
// was in view last frame (the one shown, if it was) where it was on screen
// and the same way up, turning `cam` and re-laying `view` (with
// `relayout`) if need be; and starts ships that left the group drifting
// away.
template <typename Relayout>
void KeepViewSteady(Camera& cam, Fleet& fleet, int shown, std::vector<Shown>& view, Relayout relayout) {
    const double now = ImGui::GetTime();
    const auto seen_of = [&](int id) -> const GroupMember* {
        for (const GroupMember& m : cam.seen)
            if (m.id == id)
                return &m;
        return nullptr;
    };
    const auto anchor_of = [&]() -> const Shown* {
        const Shown* any = nullptr;
        for (const Shown& s : view)
            if (seen_of(s.fleet_ship->id)) {
                if (s.fleet_ship->id == shown)
                    return &s;
                if (!any)
                    any = &s;
            }
        return any;
    };
    if (!cam.placed || cam.seen.empty())
        return;
    const Shown* anchor = anchor_of();
    if (!anchor)
        return;  // nothing in common with last frame's view
    const int id = anchor->fleet_ship->id;
    const GroupMember* seen = seen_of(id);
    if (!seen)
        return;
    const GroupMember was = *seen;
    bool changed = false;
    // The same way up as it was: turn the view by as much as the frame turned.
    if (const int turn = ((was.at.turns - anchor->at.turns) % 4 + 4) % 4; turn != 0) {
        cam.turns = (cam.turns + turn) % 4;
        view = relayout();
        anchor = &*std::find_if(view.begin(), view.end(), [&](const Shown& s) { return s.fleet_ship->id == id; });
        changed = true;
    }
    // Where it was: the frame, turned the same, moved by `move` cells.
    const GridPos move{anchor->at.offset.x - was.at.offset.x, anchor->at.offset.y - was.at.offset.y};
    if (move.x != 0 || move.y != 0) {
        cam.offset.x -= static_cast<float>(move.x) * cam.cell;
        cam.offset.y -= static_cast<float>(move.y) * cam.cell;
        for (Camera::Departing& d : cam.departing)
            d.at.offset = {d.at.offset.x + move.x, d.at.offset.y + move.y};
        changed = true;
    }
    // Ships in view last frame that have left the group (and are still
    // about), each where it was, drifting straight away from the group.
    if (now - cam.seen_at < 0.25) {
        std::vector<Camera::Departing> left;
        ImVec2 left_mid(0.0f, 0.0f);
        for (const GroupMember& m : cam.seen) {
            const bool here = std::any_of(view.begin(), view.end(), [&](const Shown& s) { return s.fleet_ship->id == m.id; });
            if (here || !fleet.find(m.id))
                continue;
            Placement at = m.at;
            at.offset = {at.offset.x + move.x, at.offset.y + move.y};
            const ImVec2 mid = ShipMiddle(at);
            left_mid = ImVec2(left_mid.x + mid.x, left_mid.y + mid.y);
            left.push_back({m.id, at, ImVec2(0.0f, 0.0f), now});
        }
        if (!left.empty()) {
            ImVec2 stay_mid(0.0f, 0.0f);
            for (const Shown& s : view) {
                const ImVec2 mid = ShipMiddle(s.at);
                stay_mid = ImVec2(stay_mid.x + mid.x, stay_mid.y + mid.y);
            }
            const float nl = static_cast<float>(left.size());
            const float ns = static_cast<float>(view.size());
            const ImVec2 d(left_mid.x / nl - stay_mid.x / ns, left_mid.y / nl - stay_mid.y / ns);
            // Ports face square on, so it backs straight off them.
            const ImVec2 dir = std::abs(d.x) > std::abs(d.y) ? ImVec2(d.x < 0.0f ? -1.0f : 1.0f, 0.0f)
                                                             : ImVec2(0.0f, d.y < 0.0f ? -1.0f : 1.0f);
            for (Camera::Departing& l : left) {
                l.dir = dir;
                cam.departing.push_back(l);
            }
            changed = true;
        }
    }
    if (changed)
        cam.settle_until = now + kSettleSeconds;
}


// --- The player's drone ------------------------------------------------------
//
// The player is a little quadcopter drone. The simulation walks them at a
// steady speed; the drone is drawn gliding after where they are (a spring,
// a little under-damped: it eases off, and overshoots a touch as it
// stops), tilted the way it's flying, bobbing as it hovers. The camera eases
// after the drone (it can't keep it exactly in the middle any more), and
// shakes a little when something is taken apart. All of it is drawing only:
// reach and building go by where the simulation has them.

// The drone's glide: how stiff its spring is (per second) and how damped.
constexpr float kGlideStiffness = 22.0f;
constexpr float kGlideDamping = 0.62f;
// The camera's: softer, and critically damped (it never overshoots)...
constexpr float kCameraStiffness = 6.5f;
// ...looking this many seconds ahead of the drone's flight.
constexpr float kCameraLead = 0.16f;
// A jump of more than this many cells in a frame (a dock, a turn of the
// view, another ship) snaps the drone and camera there: it isn't flight.
constexpr float kGlideSnap = 3.0f;
// How fast the drone must fly, in cells a second, to tilt.
constexpr float kTiltSpeed = 1.2f;
// The hover's bob: how far (cells) and how often (per second).
constexpr float kBobCells = 0.035f;
constexpr float kBobHz = 0.9f;
// The camera's shake when something is removed: how far (cells), how long.
constexpr float kShakeCells = 0.09f;
constexpr double kShakeSeconds = 0.22;

struct Hover {
    bool placed = false;
    int ship = 0;     // the player's ship last frame
    int turns = 0;    // the view's quarter turns last frame
    ImVec2 pos;       // where the drone is drawn: view cells
    ImVec2 vel;       // and how fast it's going, cells a second
    ImVec2 cam;       // where the camera looks: view cells
    ImVec2 cam_vel;
    double shake_at = -1.0e9;
};
Hover g_hover;

// One frame of a damped spring pulling `pos` (moving at `vel`) toward
// `target`, over `dt` seconds, in small steps so a slow frame stays stable.
void SpringStep(ImVec2& pos, ImVec2& vel, ImVec2 target, float stiffness, float damping, float dt) {
    const int steps = std::max(1, static_cast<int>(std::ceil(dt / (1.0f / 240.0f))));
    const float h = dt / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) {
        const ImVec2 acc((target.x - pos.x) * stiffness * stiffness - vel.x * 2.0f * damping * stiffness,
                         (target.y - pos.y) * stiffness * stiffness - vel.y * 2.0f * damping * stiffness);
        vel = ImVec2(vel.x + acc.x * h, vel.y + acc.y * h);
        pos = ImVec2(pos.x + vel.x * h, pos.y + vel.y * h);
    }
}

// Moves the drone and the camera on by this frame, toward the player at
// `target` (view cells) on ship `ship`.
void UpdateHover(ImVec2 target, int ship, int turns) {
    Hover& h = g_hover;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
    const float jump = std::hypot(target.x - h.pos.x, target.y - h.pos.y);
    if (!h.placed || h.turns != turns || jump > kGlideSnap) {
        h = Hover{true, ship, turns, target, ImVec2(0.0f, 0.0f), target, ImVec2(0.0f, 0.0f), h.shake_at};
        return;
    }
    h.ship = ship;
    SpringStep(h.pos, h.vel, target, kGlideStiffness, kGlideDamping, dt);
    const ImVec2 look(h.pos.x + h.vel.x * kCameraLead, h.pos.y + h.vel.y * kCameraLead);
    SpringStep(h.cam, h.cam_vel, look, kCameraStiffness, 1.0f, dt);
}

// Where the camera looks this frame (view cells), shake included.
ImVec2 HoverCamera() {
    const Hover& h = g_hover;
    const double age = ImGui::GetTime() - h.shake_at;
    if (age < 0.0 || age >= kShakeSeconds)
        return h.cam;
    const float left = 1.0f - static_cast<float>(age / kShakeSeconds);
    const float a = kShakeCells * left * left;
    const float t = static_cast<float>(ImGui::GetTime());
    return ImVec2(h.cam.x + a * std::sin(t * 97.0f), h.cam.y + a * std::cos(t * 83.0f));
}

// Which way the drone tilts on screen (each -1, 0 or 1): toward the way it's
// flying, to the nearest eighth of a turn, or level when it's (nearly) still.
std::pair<int, int> DroneTilt(ImVec2 vel) {
    if (std::hypot(vel.x, vel.y) < kTiltSpeed)
        return {0, 0};
    const float angle = std::atan2(vel.y, vel.x);
    const int octant = (static_cast<int>(std::lround(angle / 0.78539816f)) + 8) % 8;
    static constexpr int kX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    static constexpr int kY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    return {kX[octant], kY[octant]};
}

// Draws the drone hovering over `center`, a cell `cell` pixels across,
// tilted toward (tx, ty) on screen: its shadow on the deck below, then the
// drone, lifted a little and bobbing.
void DrawDrone(ImDrawList* draw, ImVec2 center, float cell, int tx, int ty) {
    const float t = static_cast<float>(ImGui::GetTime());
    const float bob = std::sin(t * kBobHz * 6.2831853f) * kBobCells * cell;
    const float lift = cell * 0.16f + bob;
    // The shadow: down and to the right of it (light from the top left),
    // smaller and fainter the higher it is.
    const float shadow = cell * (0.36f - bob / cell * 0.6f);
    draw->AddEllipseFilled(ImVec2(center.x + cell * 0.1f, center.y + cell * 0.14f), ImVec2(shadow, shadow * 0.8f),
                           theme::U32(theme::kShadow, 0.4f), 24);
    const float side = std::floor(cell * 1.15f);
    const ImVec2 min(std::floor(center.x - side * 0.5f), std::floor(center.y - lift - side * 0.5f));
    const ImVec2 max(min.x + side, min.y + side);
    if (const sprites::Sprite* s = sprites::Drone(tx, ty)) {
        draw->AddImage(s->tex, min, max, s->uv0, s->uv1);
        return;
    }
    // No sprite: a stand-in, a yellow disc on four rotors.
    const ImVec2 mid((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    for (const ImVec2 k : {ImVec2(-1, -1), ImVec2(1, -1), ImVec2(-1, 1), ImVec2(1, 1)})
        draw->AddCircleFilled(ImVec2(mid.x + k.x * side * 0.28f, mid.y + k.y * side * 0.28f), side * 0.14f,
                              theme::U32(theme::kPlayerDrone, 0.8f));
    draw->AddCircleFilled(mid, side * 0.2f, theme::U32(theme::kPlayerDrone));
}

// --- Building and removing: the drone's beams ----------------------------------

// How long a beam plays, in seconds.
constexpr double kBeamSeconds = 0.42;

struct Beam {
    int ship = 0;
    GridPos at;       // the building's top-left cell, on its ship
    GridSize size;    // its footprint
    bool removal = false;
    double since = 0.0;
};
std::vector<Beam> g_beams;

// Draws every beam playing on a ship of `view` (and forgets the ones done):
// over the building's footprint, a glow that fades and a line sweeping across
// it (down as it's built, up as it's taken apart), and beams from the drone
// at `drone` (if it's in view) to the sweep, flickering. Blue building, red
// removing.
void DrawBeams(ImDrawList* draw, const std::vector<Shown>& view, const ImVec2* drone, ImVec2 origin, float cell) {
    const double now = ImGui::GetTime();
    std::erase_if(g_beams, [&](const Beam& b) { return now - b.since >= kBeamSeconds || now < b.since; });
    for (const Beam& b : g_beams) {
        const auto shown = std::find_if(view.begin(), view.end(), [&](const Shown& s) { return s.fleet_ship->id == b.ship; });
        if (shown == view.end())
            continue;
        const auto [v, vsize] = ViewRect(shown->at, b.at, b.size);
        const ImVec2 min = CellMin(origin, cell, v);
        const ImVec2 max = FootprintMax(min, cell, vsize);
        const float u = static_cast<float>((now - b.since) / kBeamSeconds);
        const float fade = 1.0f - u;
        const ImVec4 color = b.removal ? theme::kBeamRemove : theme::kBeamBuild;
        const ImVec4 core(color.x + (1.0f - color.x) * 0.6f, color.y + (1.0f - color.y) * 0.6f,
                          color.z + (1.0f - color.z) * 0.6f, 1.0f);
        draw->AddRectFilled(min, max, theme::U32(color, 0.28f * fade));
        draw->AddRect(min, max, theme::U32(color, 0.85f * fade), 0.0f, 0, std::max(1.0f, cell * 0.06f));
        // The sweep: eased, so it lingers at the far end.
        const float s = 1.0f - (1.0f - u) * (1.0f - u);
        const float y = b.removal ? max.y - (max.y - min.y) * s : min.y + (max.y - min.y) * s;
        draw->AddLine(ImVec2(min.x, y), ImVec2(max.x, y), theme::U32(core, fade), std::max(1.0f, cell * 0.08f));
        // Sparks along the sweep.
        const float t = static_cast<float>(now);
        for (int i = 0; i < 4; ++i) {
            const float f = 0.5f + 0.5f * std::sin(t * (11.0f + 3.0f * static_cast<float>(i)) + static_cast<float>(i) * 2.1f);
            const ImVec2 p(min.x + (max.x - min.x) * f, y + (b.removal ? 1.0f : -1.0f) * cell * 0.12f * static_cast<float>(i % 2));
            const float r = std::max(1.0f, cell * 0.05f);
            draw->AddRectFilled(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), theme::U32(core, fade));
        }
        if (!drone || u > 0.8f)
            continue;
        // The beams: from under the drone to both ends of the sweep and
        // its middle, each a wide glow round a bright flickering core.
        const float flicker = 0.75f + 0.25f * std::sin(t * 70.0f + static_cast<float>(b.at.x * 7 + b.at.y * 13));
        const float w = std::max(1.0f, cell * 0.07f) * flicker;
        for (const float f : {0.08f, 0.5f, 0.92f}) {
            const ImVec2 to(min.x + (max.x - min.x) * f, y);
            draw->AddLine(*drone, to, theme::U32(color, 0.3f * fade), w * 3.5f);
            draw->AddLine(*drone, to, theme::U32(core, 0.95f * fade), w);
        }
        draw->AddCircleFilled(*drone, w * 2.2f, theme::U32(core, 0.9f * fade), 12);
    }
}

}  // namespace

void AddBuildBeam(int ship, GridPos at, GridSize size, bool removal) {
    g_beams.push_back({ship, at, size, removal, ImGui::GetTime()});
    if (removal)
        g_hover.shake_at = ImGui::GetTime();
}

namespace {

// Where the player's middle is on screen, given where their ship is in the
// view (`at`) and the view's (0, 0) on screen.
ImVec2 PlayerOnScreen(const Player& player, const Placement& at, ImVec2 origin, float cell) {
    const UnitPos v = place_point(at, player.at);
    const float k = cell / static_cast<float>(kPlayerUnits);
    return ImVec2(origin.x + static_cast<float>(v.x) * k, origin.y + static_cast<float>(v.y) * k);
}

}  // namespace

void DrawShipGrid(World& world, int shown, ImVec2 avail) {
    Fleet& fleet = world.get_fleet();
    const ImVec2 canvas_min = ImGui::GetCursorScreenPos();
    const ImVec2 canvas_size(std::max(avail.x, 1.0f), std::max(avail.y, 1.0f));
    const ImVec2 canvas_max(canvas_min.x + canvas_size.x, canvas_min.y + canvas_size.y);

    // The group in one view, turned as the camera is: from the group's frame,
    // turned, then moved so every ship's grid is at or right of / below
    // (0, 0). `shift` is that move.
    const std::vector<GroupMember> members = fleet.group_view(shown);
    const auto layout_view = [&](int turns, GridPos* shift, GridSize* extent) {
        std::vector<Shown> view;
        for (const GroupMember& m : members)
            view.push_back({fleet.find(m.id), m.at.then(Placement{turns, {0, 0}})});
        GridPos lo{1 << 30, 1 << 30};
        GridPos hi{-(1 << 30), -(1 << 30)};
        for (const Shown& s : view) {
            const auto [v, size] = ViewRect(s.at, {0, 0}, {kShipGridSize, kShipGridSize});
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
            hi = {std::max(hi.x, v.x + size.w), std::max(hi.y, v.y + size.h)};
        }
        for (Shown& s : view)
            s.at.offset = {s.at.offset.x - lo.x, s.at.offset.y - lo.y};
        *shift = {-lo.x, -lo.y};
        *extent = {hi.x - lo.x, hi.y - lo.y};
        return view;
    };
    GridPos shift;
    GridSize extent;
    std::vector<Shown> view = layout_view(g_camera.turns, &shift, &extent);
    KeepViewSteady(g_camera, fleet, shown, view, [&] { return layout_view(g_camera.turns, &shift, &extent); });
    // Turning the view keeps the point in the middle of the canvas there.
    if (const int turn = g_camera.turn_request; turn != 0 && g_camera.placed) {
        g_camera.turn_request = 0;
        const float cell = g_camera.cell;
        const ImVec2 middle((canvas_size.x * 0.5f - g_camera.offset.x) / cell - static_cast<float>(shift.x),
                            (canvas_size.y * 0.5f - g_camera.offset.y) / cell - static_cast<float>(shift.y));
        const ImVec2 turned = TurnPoint(middle, turn);
        g_camera.turns = ((g_camera.turns + turn) % 4 + 4) % 4;
        g_camera.sky_turns = ((g_camera.sky_turns + turn) % 4 + 4) % 4;
        view = layout_view(g_camera.turns, &shift, &extent);
        g_camera.offset = ImVec2(canvas_size.x * 0.5f - (turned.x + static_cast<float>(shift.x)) * cell,
                                 canvas_size.y * 0.5f - (turned.y + static_cast<float>(shift.y)) * cell);
        // Drawn turned back to where it was (and any turn still easing in),
        // easing round to the new way.
        g_camera.turn_from = TurnAngle(g_camera) - static_cast<float>(turn) * 1.5707963f;
        g_camera.turn_at = ImGui::GetTime();
        g_camera.departing.clear();  // they'd be drawn the old way round
        PlayUi(audio::Sound::BuildRotate);
        TutorialSignalUi(TutorialSignal::TurnedView);
    }
    g_camera.turn_request = 0;
    // What's in view, for the next frame (KeepViewSteady); and the ships
    // still drifting off, unless they're done, gone or back.
    g_camera.seen.clear();
    for (const Shown& s : view)
        g_camera.seen.push_back({s.fleet_ship->id, s.at});
    g_camera.seen_at = ImGui::GetTime();
    std::erase_if(g_camera.departing, [&](const Camera::Departing& d) {
        return ImGui::GetTime() - d.since >= kUndockSeconds || !fleet.find(d.id) ||
               std::any_of(view.begin(), view.end(), [&](const Shown& s) { return s.fleet_ship->id == d.id; });
    });
    const Shown& focus = *std::find_if(view.begin(), view.end(), [&](const Shown& s) { return s.fleet_ship->id == shown; });
    // Placing a ship's group (in the group's frame) in this view.
    const auto to_view = [&](const Placement& in_group) {
        Placement p = in_group.then(Placement{g_camera.turns, {0, 0}});
        p.offset = {p.offset.x + shift.x, p.offset.y + shift.y};
        return p;
    };

    // The player, if they're on a ship of this group: the pan keys walk
    // them, the way they point on screen (turned back into the group's
    // frame), and the view follows them.
    const Player& player = world.get_player();
    const Shown* player_shown = nullptr;
    for (const Shown& s : view)
        if (s.fleet_ship->id == player.ship)
            player_shown = &s;
    // In remote view, they stand still and the pan keys pan.
    const Shown* walker = g_fleet.remote ? nullptr : player_shown;
    {
        const ImVec2 keys = KeyPanDelta();  // which way the view would pan: the other way from walking
        const GridPos screen{keys.x < 0.0f ? 1 : keys.x > 0.0f ? -1 : 0, keys.y < 0.0f ? 1 : keys.y > 0.0f ? -1 : 0};
        const GridPos way = walker ? turn_step(screen, 4 - g_camera.turns) : GridPos{0, 0};
        world.set_walk(way.x, way.y);
        if (way.x != 0 || way.y != 0)
            TutorialSignalUi(TutorialSignal::Panned);
    }

    ImGui::InvisibleButton("##ship_grid", canvas_size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImVec2 panned;
    const bool panning = UpdateCamera(extent, focus.at.cell({kShipGridSize / 2, kShipGridSize / 2}), canvas_min,
                                      canvas_size, !walker, panned);
    // The drone glides after the player, and the camera after the drone
    // (see Hover), in view cells.
    if (player_shown)
        UpdateHover(PlayerOnScreen(player, player_shown->at, ImVec2(0.0f, 0.0f), 1.0f), player.ship,
                    g_camera.turns);
    // Following the player: the view keeps the camera's point in the middle
    // of the canvas (zooming too goes about it).
    if (walker) {
        const ImVec2 look = HoverCamera();
        g_camera.offset.x = (canvas_max.x - canvas_min.x) * 0.5f - look.x * g_camera.cell;
        g_camera.offset.y = (canvas_max.y - canvas_min.y) * 0.5f - look.y * g_camera.cell;
    }
    // The stars pan as the player pans the view (not as it zooms, is first
    // placed, or is re-framed by docking): what it moved on screen, in the
    // sky's own frame.
    const ImVec2 sky_moved = Rotated(panned, -static_cast<float>(g_camera.sky_turns) * 1.5707963f);
    g_camera.sky_pan = ImVec2(g_camera.sky_pan.x + sky_moved.x, g_camera.sky_pan.y + sky_moved.y);
    const float cell = g_camera.cell;
    const ImVec2 view_origin(std::floor(canvas_min.x + g_camera.offset.x), std::floor(canvas_min.y + g_camera.offset.y));

    // The docking port armed, if it's on a ship in view.
    DockUiState& dock = g_dock;
    const Shown* armed = nullptr;
    for (const Shown& s : view)
        if (dock.ship && s.fleet_ship->id == *dock.ship)
            armed = &s;
    if (!armed || fleet.dock_on(*dock.ship, dock.side))
        dock = {};

    // Placing a new ship: it goes on the free port of the group nearest the
    // mouse, by the port of its own the turn key picks (at first, the one
    // standing it upright as the group is seen). Put away if the ship
    // building it isn't in view any more, can't build it now, or the
    // player picked something else to do.
    FleetUiState& placing = g_fleet;
    const ShipLayout* new_layout = nullptr;
    std::optional<LaunchSpot> new_spot;
    std::optional<Placement> new_at;  // in the view
    std::vector<LaunchSpot> spots;
    if (placing.placing) {
        const bool builder_shown = std::any_of(view.begin(), view.end(), [&](const Shown& s) {
            return s.fleet_ship->id == placing.placing_from;
        });
        new_layout = &all_layouts()[std::min(*placing.placing, all_layouts().size() - 1)];
        const FleetResult can = placing.placing_copy ? world.can_copy_ship(placing.placing_from, *placing.placing_copy)
                                                     : fleet.can_launch(placing.placing_from, *new_layout);
        if (!builder_shown || g_build.selected || g_blueprints.tool != Tool::Build) {
            placing.placing.reset();
        } else if (can != FleetResult::Ok) {
            SetMessage(describe(can));
            placing.placing.reset();
        } else {
            spots = fleet.launch_spots(placing.placing_from, *new_layout);
            if (spots.empty()) {
                SetMessage(std::string("No free docking port fits a ") + new_layout->name);
                placing.placing.reset();
            }
        }
        if (!placing.placing)
            new_layout = nullptr;
    }

    // The view cell under the mouse; the ship there (the one the mouse works
    // on: during a copy drag, the one it started on), and that cell on it.
    const ImVec2 m = ImGui::GetMousePos();
    const GridPos mouse_view{static_cast<int>(std::floor((m.x - view_origin.x) / cell)),
                             static_cast<int>(std::floor((m.y - view_origin.y) / cell))};
    if (new_layout) {
        // The port nearest the mouse, of those it fits on.
        const auto port_center = [&](const LaunchSpot& spot) {
            const Shown& to = *std::find_if(view.begin(), view.end(),
                                            [&](const Shown& s) { return s.fleet_ship->id == spot.to; });
            const auto [min, max] = PortRect(to.fleet_ship->ship.port_cell(spot.to_side, 0), spot.to_side, to.at,
                                             view_origin, cell);
            return ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        };
        const LaunchSpot* nearest = nullptr;
        float best = 0.0f;
        for (const LaunchSpot& spot : spots) {
            const ImVec2 c = port_center(spot);
            const float d = std::hypot(c.x - m.x, c.y - m.y);
            if (!nearest || d < best) {
                nearest = &spot;
                best = d;
            }
        }
        // The ways it fits there, upright first, then turned clockwise.
        std::vector<std::pair<int, LaunchSpot>> ways;
        for (const LaunchSpot& spot : spots)
            if (spot.to == nearest->to && spot.to_side == nearest->to_side)
                if (const std::optional<Placement> at = fleet.launch_preview(placing.placing_from, *new_layout, spot))
                    ways.push_back({to_view(*at).turns, spot});
        std::sort(ways.begin(), ways.end(), [&](const auto& a, const auto& b) {
            const auto rank = [&](int turns) { return ((turns - g_camera.turns) % 4 + 4) % 4; };
            return rank(a.first) < rank(b.first);
        });
        const int count = static_cast<int>(ways.size());
        new_spot = ways[static_cast<std::size_t>(((placing.placing_turn % count) + count) % count)].second;
        new_at = to_view(*fleet.launch_preview(placing.placing_from, *new_layout, *new_spot));
    }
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
    const Placement& pl = under->at;
    const int n = ship.size();
    const GridPos mouse_cell = pl.local(mouse_view);
    const GridPos nearest_cell{std::clamp(mouse_cell.x, 0, n - 1), std::clamp(mouse_cell.y, 0, n - 1)};
    std::optional<GridPos> hover_cell;
    if (ImGui::IsItemHovered() && !panning && ship.in_bounds(mouse_cell))
        hover_cell = mouse_cell;
    g_build.hover_cell = hover_cell;
    g_build.hover_ship = ship_id;
    g_build.hover_turns = pl.turns;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        g_build.drag_last.reset();
    if (!g_build.drag_last)
        g_build.drag_ship = ship_id;

    // Pasting: the blueprint (held as seen on screen) centered on the mouse,
    // turned back to the ship's own frame, and its top-left cell there.
    std::optional<Blueprint> paste_bp;
    std::optional<GridPos> paste_at;
    // A whole ship's copy goes where it was, on the ship under the mouse.
    if (bp.tool == Tool::Paste && bp.held && hover_cell) {
        if (bp.held->at) {
            paste_bp = *bp.held;
            paste_at = *bp.held->at;
        } else {
            paste_bp = Turned(*bp.held, 4 - pl.turns);
            const GridPos top_left{mouse_view.x - bp.held->size.w / 2, mouse_view.y - bp.held->size.h / 2};
            paste_at = AnchorAt(pl, top_left, paste_bp->size);
        }
    }

    // Input: a click reports why it failed; dragging just skips cells that
    // don't work, so painting a row over existing tiles stays quiet.
    // Only while the press started on the grid (the button is active).
    if (new_layout) {
        // Right click puts the new ship away; a left click (on the release,
        // so a drag still pans) launches it, below.
        if (ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            placing.placing.reset();
    } else if (dock.ship && hover_cell && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        // Right click lets go of the armed port.
        dock = {};
    } else if (bp.tool != Tool::Build) {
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
                // Copied in the ship's own frame, held as seen on screen.
                if (const std::optional<Blueprint> copy = copy_region(ship, *bp.copy_start, nearest_cell)) {
                    const Blueprint seen = Turned(*copy, pl.turns);
                    bp.clipboard = seen;
                    HoldBlueprint(seen);
                    TutorialSignalUi(TutorialSignal::CopiedBlueprint);
                    PlayUi(audio::Sound::UiConfirm);
                    SetMessage("Copied " + BlueprintSummary(seen), theme::kGood);
                } else {
                    bp.copy_start.reset();
                    SetMessage("Nothing there to copy");
                }
            }
        } else if (paste_at && ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            // A paste is one action of its own, done at once: every piece a
            // ghost, built as the player reaches it (see ghosts.h).
            Plans& plans = fleet.find(ship_id)->plans;
            BuildHistory& history = History(ship_id);
            history.commit(ship, &plans);
            for (const BlueprintBuilding& b : paste_bp->buildings)
                history.touch_ghost(plans, {paste_at->x + b.offset.x, paste_at->y + b.offset.y});
            const PastePlan result = paste_ghosts(ship, plans, *paste_bp, *paste_at);
            history.commit(ship, &plans);
            if (result.blocked == 0) {
                PlayUi(audio::Sound::BuildBlueprintPlace);
                TutorialSignalUi(TutorialSignal::PastedBlueprint);
            } else
                SetMessage(describe(result));
        }
    } else if (hover_cell && ImGui::IsItemActive() && ImGui::GetIO().KeyShift) {
        SettingsDrag(ship, History(ship_id), *hover_cell);
    } else if (hover_cell && ImGui::IsItemActive()) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            BuildDrag(world, ship, History(ship_id), pl, *hover_cell);
        } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            RemoveDrag(world, ship, ship_id, *hover_cell);
        }
    }
    // With nothing selected to build, a left click on a building inspects
    // it, on the release, so a press that turns into a pan doesn't. A free
    // docking port clicked is armed, to dock (see DrawDockPicker); one
    // clicked again lets go.
    if (new_layout && placing.placing && new_spot && ImGui::IsItemDeactivated() &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !g_camera.left_pans) {
        int id = 0;
        const FleetResult launched =
            placing.placing_copy ? world.copy_ship(placing.placing_from, *placing.placing_copy,
                                                   placing.placing_copy_route, &id, *new_spot)
                                 : fleet.launch(placing.placing_from, *new_layout, &id, *new_spot);
        if (launched == FleetResult::Ok && placing.placing_copy) {
            PlayUi(audio::Sound::GameShipBuilt);
            const FleetShip* original = fleet.find(*placing.placing_copy);
            const bool route = placing.placing_copy_route && !fleet.find(id)->route.stops.empty();
            SetMessage("Built " + fleet.find(id)->name + ", a copy of " + (original ? original->name : "a ship") +
                           (route ? ", with its route (start it from its bridge's inspector)" : ""),
                       theme::kGood);
        } else if (launched == FleetResult::Ok) {
            PlayUi(audio::Sound::GameShipBuilt);
            SetMessage("Built " + fleet.find(id)->name + ", a " + new_layout->name +
                           ": belt it what it needs through a docking port",
                       theme::kGood);
        } else {
            SetMessage(describe(launched));
        }
        placing.placing.reset();
        new_at.reset();
    } else if (hover_cell && ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
        LeftDragPans() && !g_camera.left_pans && !new_layout) {
        const auto* port = dynamic_cast<const DockPort*>(ship.building_at(*hover_cell));
        const std::optional<DockSide> side =
            port ? std::optional<DockSide>(dock_side_facing(port->get_outward())) : std::nullopt;
        if (side && !fleet.dock_on(ship_id, *side)) {
            if (dock.ship == ship_id && dock.side == *side) {
                dock = {};
            } else {
                dock = {ship_id, *side, std::nullopt};
                PlayUi(audio::Sound::UiConfirm);
            }
        } else {
            dock = {};
            InspectAt(fleet, ship, ship_id, *hover_cell);
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(canvas_min, canvas_max, true);
    // In transit, space streams past behind the ship, from its bow to its
    // stern as it's seen on screen.
    // Otherwise, still stars (as behind the star map), turning with the
    // view.
    const float turn_angle = TurnAngle(g_camera);
    if (focus.fleet_ship->in_transit()) {
        const GridPos stern = turn_step({0, 1}, focus.at.turns);
        DrawTransitBackdrop(draw, canvas_min, canvas_max,
                            Rotated(ImVec2(static_cast<float>(stern.x), static_cast<float>(stern.y)), turn_angle));
    } else {
        theme::DrawStarfield(draw, canvas_min, canvas_max, g_camera.sky_pan, 0.8f, false,
                             static_cast<float>(g_camera.sky_turns) * 1.5707963f + turn_angle);
    }
    // What's drawn from here on turns with the view while a turn eases in.
    const int turning_from = draw->VtxBuffer.Size;
    // Each ship of the group: only its cells in view get drawn, [lo, hi] on
    // each axis of its own grid (while the view turns, every cell that
    // could swing into view: those within half the canvas's diagonal of
    // its middle).
    const float swing = turn_angle == 0.0f ? 0.0f
                                           : (std::hypot(canvas_size.x, canvas_size.y) -
                                              std::min(canvas_size.x, canvas_size.y)) * 0.5f;
    const GridPos canvas_lo{static_cast<int>(std::floor((canvas_min.x - swing - view_origin.x) / cell)),
                            static_cast<int>(std::floor((canvas_min.y - swing - view_origin.y) / cell))};
    const GridPos canvas_hi{static_cast<int>(std::floor((canvas_max.x + swing - view_origin.x) / cell)),
                            static_cast<int>(std::floor((canvas_max.y + swing - view_origin.y) / cell))};
    // Ships undocking: each drifts straight off from where it was docked,
    // easing out, and fades away (drawn under the group).
    for (const Camera::Departing& d : g_camera.departing) {
        const FleetShip* gone = fleet.find(d.id);
        if (!gone)
            continue;
        const float u = std::clamp(static_cast<float>((ImGui::GetTime() - d.since) / kUndockSeconds), 0.0f, 1.0f);
        const float left = 1.0f - u;
        // So many cells, or zoomed out, enough of the canvas to see it go.
        const float reach = std::max(kUndockDrift * cell, kUndockDriftView * std::min(canvas_size.x, canvas_size.y));
        const float drift = reach * (1.0f - left * left * left);  // pixels
        const ImVec2 by(d.dir.x * drift, d.dir.y * drift);
        // Only its cells that drift into view.
        const GridPos dlo{static_cast<int>(std::floor((canvas_min.x - swing - by.x - view_origin.x) / cell)),
                          static_cast<int>(std::floor((canvas_min.y - swing - by.y - view_origin.y) / cell))};
        const GridPos dhi{static_cast<int>(std::floor((canvas_max.x + swing - by.x - view_origin.x) / cell)),
                          static_cast<int>(std::floor((canvas_max.y + swing - by.y - view_origin.y) / cell))};
        const GridPos a = d.at.local(dlo);
        const GridPos b = d.at.local(dhi);
        const GridPos lo{std::clamp(std::min(a.x, b.x), 0, n - 1), std::clamp(std::min(a.y, b.y), 0, n - 1)};
        const GridPos hi{std::clamp(std::max(a.x, b.x), 0, n - 1), std::clamp(std::max(a.y, b.y), 0, n - 1)};
        const int first = draw->VtxBuffer.Size;
        DrawShipCells(draw, gone->ship, gone->id, d.at, view_origin, cell, lo, hi);
        const float fade = 1.0f - u * u;  // fades out as it goes
        for (int i = first; i < draw->VtxBuffer.Size; ++i) {
            ImDrawVert& v = draw->VtxBuffer[i];
            v.pos = ImVec2(v.pos.x + by.x, v.pos.y + by.y);
            const auto alpha = static_cast<float>((v.col >> IM_COL32_A_SHIFT) & 0xFFu) * fade;
            v.col = (v.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
        }
    }
    for (const Shown& s : view) {
        const GridPos a = s.at.local(canvas_lo);
        const GridPos b = s.at.local(canvas_hi);
        const GridPos lo{std::clamp(std::min(a.x, b.x), 0, n - 1), std::clamp(std::min(a.y, b.y), 0, n - 1)};
        const GridPos hi{std::clamp(std::max(a.x, b.x), 0, n - 1), std::clamp(std::max(a.y, b.y), 0, n - 1)};
        DrawShipCells(draw, s.fleet_ship->ship, s.fleet_ship->id, s.at, view_origin, cell, lo, hi);
        if (s.fleet_ship->in_transit())
            DrawThrusterPlumes(draw, s.fleet_ship->ship, s.at, view_origin, cell);
        DrawTunnelLinks(draw, s.fleet_ship->ship, InspectedBuilding(s.fleet_ship->ship, s.fleet_ship->id),
                        s.fleet_ship->id == ship_id && g_build.selected == ItemKind::BeltTunnel, s.at, view_origin,
                        cell);
    }
    for (const Shown& s : view)
        DrawPlans(draw, *s.fleet_ship, fleet.get_pack().get_inventory(), s.at, view_origin, cell);
    // The player's drone, over the buildings, and how far they reach while
    // there's something to build, paste or remove; under the drone, the
    // beams of what was just built or removed.
    if (player_shown) {
        const ImVec2 at = PlayerOnScreen(player, player_shown->at, view_origin, cell);
        const bool building = g_build.selected || bp.tool == Tool::Paste || ImGui::IsMouseDown(ImGuiMouseButton_Right);
        if (building && !dock.ship && !new_layout && walker) {
            const float r = static_cast<float>(kPlayerReach) * cell;
            draw->AddCircleFilled(at, r, theme::U32(theme::kPlayerReach, 0.06f), 64);
            draw->AddCircle(at, r, theme::U32(theme::kPlayerReach, 0.45f), 64, std::max(1.0f, cell * 0.06f));
        }
        const ImVec2 drone(view_origin.x + g_hover.pos.x * cell, view_origin.y + g_hover.pos.y * cell);
        DrawBeams(draw, view, &drone, view_origin, cell);
        const auto [tx, ty] = DroneTilt(g_hover.vel);
        DrawDrone(draw, drone, cell, tx, ty);
    } else {
        DrawBeams(draw, view, nullptr, view_origin, cell);
    }
    // The ships that would leave, while the mouse is on a lane pop-over's
    // Undock button.
    if (!g_lane.would_leave.empty()) {
        std::vector<Shown> leaving;
        for (const Shown& s : view)
            if (std::find(g_lane.would_leave.begin(), g_lane.would_leave.end(), s.fleet_ship->id) !=
                g_lane.would_leave.end())
                leaving.push_back(s);
        DrawGhostHulls(draw, fleet, leaving, view_origin, cell, theme::U32(theme::kBad, 0.35f));
    }
    // Docking: the armed port, and where the ship (and its group) whose port
    // the mouse is on in the picker would go.
    if (armed) {
        const float pulse = 0.6f + 0.4f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.0f);
        OutlinePort(draw, armed->fleet_ship->ship, dock.side, armed->at, view_origin, cell,
                    theme::U32(theme::kWarn, pulse), std::max(2.0f, cell * 0.15f));
        if (dock.preview) {
            const auto [target, side] = *dock.preview;
            const bool ok = fleet.can_dock(armed->fleet_ship->id, dock.side, target, side) == FleetResult::Ok;
            std::vector<Shown> ghost;
            for (const GroupMember& g : fleet.dock_preview(armed->fleet_ship->id, dock.side, target, side))
                ghost.push_back({fleet.find(g.id), to_view(g.at)});
            DrawGhostHulls(draw, fleet, ghost, view_origin, cell, theme::U32(ok ? theme::kGood : theme::kBad, 0.35f));
            for (const Shown& g : ghost)
                if (g.fleet_ship->id == target)
                    OutlinePort(draw, g.fleet_ship->ship, side, g.at, view_origin, cell,
                                theme::U32(ok ? theme::kGood : theme::kBad), std::max(2.0f, cell * 0.15f));
        }
    }

    // Placing a new ship: every free port it fits on, outlined, and a ghost
    // of it on the one picked.
    if (new_layout && placing.placing && new_at) {
        const float thick = std::max(2.0f, cell * 0.15f);
        for (const LaunchSpot& spot : spots)
            for (const Shown& s : view)
                if (s.fleet_ship->id == spot.to)
                    OutlinePort(draw, s.fleet_ship->ship, spot.to_side, s.at, view_origin, cell,
                                theme::U32(theme::kGood, 0.45f), thick);
        DrawLayoutGhost(draw, *new_layout, *new_at, view_origin, cell, theme::U32(theme::kGood, 0.3f));
        const auto [pmin, pmax] =
            PortRect(layout_to_grid(*new_layout, layout_port(*new_layout, new_spot->side)), new_spot->side, *new_at,
                     view_origin, cell);
        const float pulse = 0.6f + 0.4f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.0f);
        draw->AddRect(pmin, pmax, theme::U32(theme::kGood, pulse), 0.0f, 0, thick);
    }

    // Copying: the box being dragged, or the cell it would start from.
    if (bp.tool == Tool::Copy) {
        if (bp.copy_start)
            DrawCopyBox(draw, ship, *bp.copy_start, nearest_cell, pl, view_origin, cell);
        else if (hover_cell)
            DrawCopyBox(draw, ship, *hover_cell, *hover_cell, pl, view_origin, cell);
    }
    // Pasting: a ghost of the blueprint, and why it can't go there if so.
    bp.paste_status.clear();
    if (paste_at && bp.tool == Tool::Paste && bp.held) {
        const PastePlan plan =
            DrawPasteGhost(draw, ship, fleet.find(ship_id)->plans, *paste_bp, *paste_at, pl, view_origin, cell);
        if (plan.blocked > 0)
            bp.paste_status = describe(plan);
    }

    // Hover preview: a ghost of what would be built (its footprint's
    // top-left corner on screen at the hovered cell), outlined in good / bad.
    if (hover_cell && bp.tool == Tool::Build && !dock.ship) {
        if (const std::optional<ItemKind> selected = g_build.selected) {
            const Direction facing = pl.local_direction(g_build.facing);
            const GridSize local_size = footprint_of(*selected, facing);
            const GridPos anchor = AnchorAt(pl, mouse_view, local_size);
            const GridSize size = OnScreen(pl, local_size);
            const ImVec2 min = CellMin(view_origin, cell, mouse_view);
            const ImVec2 max = FootprintMax(min, cell, size);
            // Out of reach, or with none in the pack, it would be planned as
            // a ghost: outlined blue.
            BuildResult r = ship.can_place(*selected, anchor, facing);
            const bool reached =
                InReach(world, ship_id, anchor, local_size) && r != BuildResult::NoneInInventory;
            if (!reached)
                r = fleet.find(ship_id)->plans.can_plan(ship, *selected, anchor, facing);
            // A tunnel: its other end, or how far off that can go.
            TunnelPreview tunnel;
            if (*selected == ItemKind::BeltTunnel && r == BuildResult::Ok) {
                tunnel = ship.tunnel_preview(anchor, facing);
                if (tunnel.partner) {
                    DrawTunnelLink(draw, pl.cell(anchor), pl.cell(*tunnel.partner), view_origin, cell);
                } else {
                    GridPos a = neighbor(anchor, facing);
                    GridPos b = a;
                    for (int i = 1; i < kTunnelRange; ++i)
                        b = neighbor(b, facing);
                    const GridPos top_left{std::min(a.x, b.x), std::min(a.y, b.y)};
                    const auto [v, vsize] = ViewRect(pl, top_left, {std::abs(a.x - b.x) + 1, std::abs(a.y - b.y) + 1});
                    const ImVec2 rmin = CellMin(view_origin, cell, v);
                    draw->AddRectFilled(rmin, FootprintMax(rmin, cell, vsize), theme::U32(theme::kAccent, 0.15f));
                }
            }
            if (r == BuildResult::Ok)
                DrawBuilding(draw, min, cell, size, *selected, g_build.facing, 0.45f, tunnel.is_exit,
                             sprites::HasShapes(*selected) ? BeltShapeAt(ship, anchor, facing)
                                                           : sprites::BeltShape::Straight);
            draw->AddRect(min, max,
                          theme::U32(r != BuildResult::Ok ? theme::kBad : reached ? theme::kGood : theme::kGhost), 0.0f,
                          0, 2.0f);
        }
    }

    RotateDrawn(draw, turning_from, ImVec2((canvas_min.x + canvas_max.x) * 0.5f, (canvas_min.y + canvas_max.y) * 0.5f),
                turn_angle);
    // Zoomed out, each ship's name over its bridge.
    if (cell < MinCell(extent, canvas_size) * kNameZoom)
        for (const Shown& s : view) {
            const ShipLayout* layout = s.fleet_ship->ship.get_layout();
            if (!layout)
                continue;
            const auto [v, size] = ViewRect(s.at, layout_to_grid(*layout, layout->bridge), {kBridgeSize, kBridgeSize});
            const ImVec2 bmin = CellMin(view_origin, cell, v);
            const float half = cell * static_cast<float>(kBridgeSize) * 0.5f;
            // Upright, but where the bridge is while the view turns.
            const ImVec2 middle((canvas_min.x + canvas_max.x) * 0.5f, (canvas_min.y + canvas_max.y) * 0.5f);
            const ImVec2 r = Rotated(ImVec2(bmin.x + half - middle.x, bmin.y + half - middle.y), turn_angle);
            DrawShipName(draw, ImVec2(middle.x + r.x, middle.y + r.y), s.fleet_ship->name);
        }
    DrawPlansCount(draw, view, fleet.get_pack().get_inventory(), canvas_min);
    if (g_fleet.remote)
        DrawRemoteFrame(draw, world, focus.fleet_ship->id, canvas_min, canvas_max);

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
        if (const auto* port = dynamic_cast<const DockPort*>(tip_under);
            port && !fleet.dock_on(ship_id, dock_side_facing(port->get_outward())))
            ImGui::TextColored(theme::kTextDim, "Click to dock another ship here");
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    draw->PopClipRect();

    DrawTurnButtons(ImVec2(canvas_max.x, canvas_min.y));
    DrawLanePopover(fleet);
    if (armed)
        DrawDockPicker(fleet, *armed->fleet_ship,
                       ImVec2(canvas_min.x + ImGui::GetStyle().WindowPadding.x + TutorialPanelInset(),
                              canvas_min.y + ImGui::GetStyle().WindowPadding.y));
}

}  // namespace ui
