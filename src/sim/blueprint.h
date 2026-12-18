// blueprint.h — a copy of part of a ship (the buildings on it, with their
// settings), to paste elsewhere, as one piece.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// A blueprint holds what a player sets up, never what is going on: each
// building's kind, place, facing and settings (a machine's recipe, a
// collector's target, a sorter's or unloader's filter, whether
// a machine or collector runs only on the bridge's request), but no items,
// buffers or progress, which pasting would otherwise conjure up. The
// layout's own parts (the bridge and engines) are never in one, nor is hull:
// the ship's is fixed, and pasting needs hull under every building.
//
// Pasting is all or nothing: the buildings in the order they were placed,
// each checked as though everything before it were already down
// (Ship::can_place with PlannedChanges). An identical building already in
// place counts as done and costs nothing. Only if every piece fits and the
// inventory has everything is any of it placed.
#pragma once

#include "sim/game_types.h"
#include "sim/recipes.h"
#include "sim/ship.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

struct BlueprintBuilding {
    ItemKind kind = ItemKind::TransportBelt;
    GridPos offset;                         // its top-left cell, from the blueprint's
    Direction facing = Direction::North;    // North for those that don't turn
    const Recipe* recipe = nullptr;         // machines
    std::optional<ItemKind> target;         // collectors
    std::optional<ItemKind> filter;         // sorters, unloaders
    bool only_when_requested = false;       // collectors, machines

    bool operator==(const BlueprintBuilding&) const = default;
};

struct Blueprint {
    std::string name;  // empty until the player names it
    GridSize size;     // the box around its buildings
    std::vector<BlueprintBuilding> buildings;  // in the order they were placed
    // A whole ship's copy (copy_ship): the cell of a ship's grid, in the
    // ship's own frame, its top-left goes at, so it pastes where it was on
    // any ship (every layout is centered on the grid alike), never turned.
    // None: it goes wherever it's put.
    std::optional<GridPos> at;

    bool operator==(const Blueprint&) const = default;
};

// The building `b` as a blueprint piece: its kind, facing and settings, at
// `offset`. Only for a building made from an item (not the bridge).
BlueprintBuilding blueprint_building(const Building& b, GridPos offset);

// The buildings in the rectangle with corners `a` and `b` (either way
// round): a building partly inside it comes whole. Trimmed to what it holds;
// nullopt if that's nothing.
std::optional<Blueprint> copy_region(const Ship& ship, GridPos a, GridPos b);

// Every building on `ship` (never the bridge or engines), as a whole ship's
// copy: with `at` set to where they are on it. Nullopt if it has none.
std::optional<Blueprint> copy_ship(const Ship& ship);

// Sets the building anchored at `at` (which must be there) to `want`'s
// settings, changing only those that differ (each change refunds what it
// held, as in the inspector). Returns how many recipes couldn't be set (not
// allowed yet, or no longer): those are left as they are.
int apply_settings(Ship& ship, GridPos at, const BlueprintBuilding& want);

// What the blueprint's buildings cost: one of each.
Inventory blueprint_cost(const Blueprint& blueprint);

// The blueprint turned a quarter clockwise (every placeable building is
// square or rotatable, so any blueprint can be). A whole ship's copy turned
// has no place of its own any more (`at` is cleared).
Blueprint rotated_cw(const Blueprint& blueprint);

// One piece of a paste: a building, where it goes, and whether it can go
// there.
struct PasteEntry {
    GridPos at;
    ItemKind kind = ItemKind::TransportBelt;
    std::size_t building = 0;               // its index in the blueprint
    Direction facing = Direction::North;
    bool satisfied = false;                 // already there: nothing to do
    BuildResult result = BuildResult::Ok;   // NoneInInventory: fits, but can't be paid for
};

struct PastePlan {
    std::vector<PasteEntry> entries;  // in the order paste() places them
    std::vector<ItemStack> missing;   // what the inventory is short of
    int blocked = 0;                  // entries that don't fit, whatever the inventory
    bool ok() const { return blocked == 0 && missing.empty(); }
};

// What pasting `blueprint` with its top-left cell at `origin` would do.
PastePlan plan_paste(const Ship& ship, const Blueprint& blueprint, GridPos origin);
// Why a paste can't happen, for the player ("Something is already built
// there (3 in the way); missing 2 Transport belt"); "Ok" if it can.
std::string describe(const PastePlan& plan);

struct PasteResult {
    PastePlan plan;
    bool pasted = false;
    int settings_skipped = 0;  // recipes not unlocked yet, left unset
};
// Pastes it if plan_paste() says it all fits; otherwise changes nothing.
PasteResult paste(Ship& ship, const Blueprint& blueprint, GridPos origin);
