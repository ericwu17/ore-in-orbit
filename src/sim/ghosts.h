// ghosts.h — planned changes to a ship that the player builds by walking up
// to them: ghosts (buildings to put down) and removal marks (buildings to
// take away).
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// A ghost is a building not built yet: its kind, top-left cell, facing and
// settings (a blueprint piece, its offset the cell on the ship's grid). It
// costs nothing to plan, holds nothing and does nothing: items and belts
// pass it by. A ghost needs hull under every cell, and no other ghost there,
// nor a building, unless that building is marked for removal (it will make
// way). A removal mark flags a building the player placed (never the bridge,
// an engine or a docking port) to come down.
//
// Every ship keeps its own Plans (FleetShip::plans). World::advance_tick
// carries them out where the player reaches (see build_plans in world.h):
// a ghost is built from the player's pack or, without one there, from the
// bridge of the ship it's on; a marked building is removed into the pack.
#pragma once

#include "sim/blueprint.h"
#include "sim/game_types.h"
#include "sim/ship.h"

#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

class Plans {
private:
    // By the cell key (PlannedChanges::cell_key) of each ghost's top-left
    // cell; `cover` maps every cell a ghost covers to that key.
    std::map<int, BlueprintBuilding> ghosts;
    std::unordered_map<int, int> cover;
    std::set<int> marks;  // the cell keys of marked buildings' top-left cells

public:
    static GridPos cell_of(int key) { return {key % kShipGridSize, key / kShipGridSize}; }

    // Every ghost, by its top-left cell (row by row).
    const std::map<int, BlueprintBuilding>& get_ghosts() const { return ghosts; }
    // Every marked building's top-left cell.
    const std::set<int>& get_marks() const { return marks; }
    bool empty() const { return ghosts.empty() && marks.empty(); }

    // The ghost covering cell `p`, or null.
    const BlueprintBuilding* ghost_at(GridPos p) const;
    // Whether a ghost of `kind` facing `facing` could be planned with its
    // top-left cell at `p` (Ok, OutOfBounds, NoHull or Occupied).
    BuildResult can_plan(const Ship& ship, ItemKind kind, GridPos p, Direction facing) const;
    // Plans `piece` (its offset the top-left cell), if can_plan says so. A
    // building just like it already there needs no ghost: that's Ok too,
    // and nothing is planned.
    BuildResult plan(const Ship& ship, const BlueprintBuilding& piece);
    // Takes away the ghost covering `p`, returning it (none: none there).
    std::optional<BlueprintBuilding> unplan(GridPos p);
    // Changes the settings of the ghost covering `p` to `settings`' (its
    // kind, place and facing stay); false if there's none.
    bool set_settings(GridPos p, const BlueprintBuilding& settings);

    // Whether the building with top-left cell `anchor` is marked.
    bool marked(GridPos anchor) const { return marks.contains(PlannedChanges::cell_key(anchor)); }
    // Marks the building covering `p` for removal; false if there's none
    // the player could remove, or it's marked already.
    bool mark(const Ship& ship, GridPos p);
    // Clears the mark of the building covering `p` (or anchored there);
    // false if it had none.
    bool unmark(const Ship& ship, GridPos p);

    // Drops what's no longer needed: ghosts with a building just like them
    // in place (built some other way), and marks on buildings gone.
    void tidy(const Ship& ship);
    // What building every ghost would take, beyond what `pack` and `bridge`
    // hold (each ghost from one or the other), one stack per kind.
    std::vector<ItemStack> lacking(const Inventory& pack, const Inventory& bridge) const;
    // Whether the ghost at `anchor` could be built from `pack` or `bridge`
    // as they stand.
    static bool affordable(const BlueprintBuilding& ghost, const Inventory& pack, const Inventory& bridge) {
        return pack.count(ghost.kind) > 0 || bridge.count(ghost.kind) > 0;
    }
    void clear();
};

// What pasting `blueprint` as ghosts with its top-left cell at `origin`
// would do (see plan_paste in blueprint.h): each piece checked as a ghost,
// against the ghosts and buildings there and the pieces before it. A piece
// with an identical building or ghost already there is satisfied. `missing`
// is left empty: ghosts cost nothing.
PastePlan plan_ghost_paste(const Ship& ship, const Plans& plans, const Blueprint& blueprint, GridPos origin);
// Plans every piece as a ghost if plan_ghost_paste() says they all fit
// (blocked == 0); otherwise changes nothing. Returns that plan.
PastePlan paste_ghosts(const Ship& ship, Plans& plans, const Blueprint& blueprint, GridPos origin);
