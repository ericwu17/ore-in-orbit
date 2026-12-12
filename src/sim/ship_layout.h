// ship_layout.h — the ship layouts: the fixed shapes a ship is built in, each
// with its hull, its bridge and its ion thrusters in place, and what it costs.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// The player picks a layout when building a new ship (see Fleet::launch),
// paying the layout's cost; a new game's flagship
// is the first, smallest one (starter_layout). The hull never changes after:
// buildings go on it, and the bridge and engines stay where the layout puts
// them. Bigger layouts unlock with techs (see deliveries.h).
//
// Every layout has a docking port of kDockLanes lanes on each of its four
// sides (see building.h), fixed like its bridge and engines. Each port stands
// on a strip of hull jutting one cell out from the side, so docked ships
// touch port to port.
//
// A layout is drawn in its own coordinates, from its top-left corner (0, 0);
// a ship centers it on the build grid (layout_origin).
#pragma once

#include "sim/game_types.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

// A rectangle of hull, in layout coordinates.
struct HullRect {
    GridPos at;
    GridSize size;
};

struct ShipLayout {
    const char* id;           // stable: saves name a ship's layout by it
    const char* name;         // player-facing ("Skiff")
    const char* description;  // a line for the build window
    std::vector<HullRect> hull;            // the hull is their union
    GridPos bridge;                        // the bridge's top-left cell
    std::vector<GridPos> engines;          // each ion thruster's top-left cell (facing North)
    std::vector<ItemStack> cost;           // what building one takes
    std::optional<std::size_t> tech;       // unlocked once this tech is bought; nullopt: from the start
    // How many cells right of the middle its stern port stands (0: centered;
    // more where an engine stands in the middle).
    int stern_port_shift = 0;
};

// A ship's four docking ports: on the left and right edges of its hull, its
// bow (the top) and its stern (the bottom).
enum class DockSide { Left, Right, Top, Bottom };
constexpr DockSide kDockSides[] = {DockSide::Left, DockSide::Right, DockSide::Top, DockSide::Bottom};

// The way out of the hull from the port on `side` (West for the left one).
Direction outward_of(DockSide side);
// The side whose port leads out of the hull `outward`.
DockSide dock_side_facing(Direction outward);
// The step from one lane of the port on `side` to the next: down the left
// and right ports (lane 0 at the top), rightward along the bow and stern
// ones (lane 0 at the left).
GridPos port_lane_step(DockSide side);

// Every layout, smallest first.
const std::vector<ShipLayout>& all_layouts();
// The layout a new game's flagship has: the smallest.
const ShipLayout& starter_layout();
// The layout with id `id`, or null.
const ShipLayout* find_layout(std::string_view id);

// The size of the smallest box holding all its hull (from (0, 0)).
GridSize layout_bounds(const ShipLayout& layout);
// Whether it has hull at `p` (layout coordinates).
bool layout_has_hull(const ShipLayout& layout, GridPos p);
// How many cells of hull it has.
int layout_hull_count(const ShipLayout& layout);
// Where its (0, 0) goes on the ship's build grid: centered on it.
GridPos layout_origin(const ShipLayout& layout);
// Where its cell `p` is on the ship's build grid.
GridPos layout_to_grid(const ShipLayout& layout, GridPos p);
// The cell of lane 0 of its docking port on `side` (layout coordinates). The
// left and right ports stand on the hull's outermost columns, kDockLanes
// cells high, level with the middle of the bridge; the bow and stern ports on
// its top and bottom rows, kDockLanes cells wide, in the middle (the stern
// one stern_port_shift right of it). Those rows and columns have hull only
// under the ports, which jut one cell out from the hull.
GridPos layout_port(const ShipLayout& layout, DockSide side);
// Whether the player can build it yet.
bool layout_unlocked(const ShipLayout& layout, const Progress& progress);
