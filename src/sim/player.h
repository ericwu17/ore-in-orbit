// player.h — Player: the drone that flies over the fleet's hulls and makes
// every construction change.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// The player stands on exactly one ship at a time, and goes wherever it
// goes (jumps included). They walk on its hull cells, its docking port tiles
// among them, and across a docked port into the ship on the other side;
// never into open space. Buildings never block them.
//
// Where they stand is kept in the frame of the ship under them, in
// kPlayerUnits per cell, so docking, undocking and turning the view never
// move them, and saves keep it exactly. Walking goes the way the player
// asks in the frame of the ship's docked group (Fleet::group_view), at
// kPlayerSpeed units a tick.
//
// Building and removing happen only within kPlayerReach cells of the
// player: a building is in reach if any of its cells is (reaches()).
#pragma once

#include "sim/fleet.h"
#include "sim/game_types.h"

#include <cstdint>
#include <optional>

// How finely a position on a ship's grid is kept: this many units a cell.
constexpr int kPlayerUnits = 240;
// How far the player walks a tick, straight along the grid: 8 cells a
// second.
constexpr int kPlayerSpeed = 8 * kPlayerUnits / kTicksPerSecond;
// The same, on a diagonal (so they're no faster that way).
constexpr int kPlayerDiagonalSpeed = kPlayerSpeed * 7071 / 10000;
// Half the side of the square the player stands on: every corner of it must
// be over hull.
constexpr int kPlayerHalfSize = kPlayerUnits * 3 / 10;
// How far the player reaches to build or remove: from their middle to the
// nearest point of the building, in cells.
constexpr int kPlayerReach = 10;

// A point on a grid, in kPlayerUnits per cell: (0, 0) is the top-left
// corner of cell (0, 0).
struct UnitPos {
    int x = 0;
    int y = 0;

    bool operator==(const UnitPos&) const = default;
};

// The point `p` of a ship's grid, placed in a frame at `at` (as
// Placement::cell does for cells).
UnitPos place_point(const Placement& at, UnitPos p);
// The ship's point at the frame's point `v` (the inverse of place_point).
UnitPos local_point(const Placement& at, UnitPos v);
// The cell holding point `p`.
GridPos cell_of(UnitPos p);

struct Player {
    int ship = 0;  // the ship they stand on (an id)
    UnitPos at;    // where on its grid: the middle of the player
    // Which way they last walked, on their ship's grid.
    Direction facing = Direction::South;

    bool operator==(const Player&) const = default;
};

// Where a new game's player starts on ship `ship`: on the hull just below
// its bridge (or on the bridge, if there's no hull there).
Player spawn_player(const Fleet& fleet, int ship);

// Whether the player could stand with their middle at `v`, in the frame of
// `view` (a group_view): every corner of their square over the hull of a
// ship of it.
bool can_stand(const Fleet& fleet, const std::vector<GroupMember>& view, UnitPos v);

// One tick's walk: `dx` and `dy` (each -1, 0 or 1) say which way, in the
// frame of the player's ship's docked group. Each way is tried on its own,
// so walking into an edge at a slant slides along it. The player ends up
// on the ship under their middle.
void walk(Player& player, const Fleet& fleet, int dx, int dy);

// Whether the player reaches the cells from `min`, `size` across, of ship
// `ship`: whether it's in their docked group, and the nearest point of
// those cells is within kPlayerReach cells of the player's middle.
bool reaches(const Player& player, const Fleet& fleet, int ship, GridPos min, GridSize size);
// The square of the distance, in units, from the player's middle to the
// nearest point of those cells, if they're in reach (else none): what
// building ghosts goes by, nearest first.
std::optional<std::int64_t> reach_distance(const Player& player, const Fleet& fleet, int ship, GridPos min,
                                           GridSize size);

// Where the player's middle is in the frame of ship `ship`'s grid, if it's
// in their docked group.
std::optional<UnitPos> player_on(const Player& player, const Fleet& fleet, int ship);
