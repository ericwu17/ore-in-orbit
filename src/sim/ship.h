// ship.h — Ship: the square build grid, its hull and the buildings on it,
// and the placement rules.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Rules: the hull is the ship's layout's (see ship_layout.h), fixed for good,
// as are the bridge and the ion thrusters it comes with. A building needs
// hull under every cell of its footprint, and all of them free; each
// placement takes one item from the bridge's inventory, and each removal
// gives it back.
//
// Storage: grids indexed [y][x]. A building lives in `buildings` at the
// top-left cell of its footprint (that index is its position); every cell
// it covers records that top-left cell in `anchor`, and `placed` lists the
// positions of all of them, oldest first.
//
// Item flow (Ship::tick): belts carry items to whatever they point at, and
// buildings hand their output to the neighbors that will take it, belts
// included (see insert_item). Filter and reverse sorters pass each item
// straight on to a neighbor in the same step; junctions and routers hold
// items a moment, then pass them on. A belt tunnel carries items underground
// to its other end. Unloaders take items out of the storage behind them.
// Providers hand items to the deliveries at home (see Fleet::link). Docking
// ports' lanes carry items across to a docked ship (see Fleet::tick).
//
// Stock: what the player builds on it comes out of its stock, and what is
// removed (or a building's buffers, emptied by a new setting) goes back
// there: its own bridge's inventory on its own (a lone Ship, as in the
// tests), or in a fleet the player's pack (see Fleet, which sets it).
#pragma once

#include "sim/building.h"
#include "sim/game_types.h"
#include "sim/sector.h"
#include "sim/ship_layout.h"

#include <memory>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>

// Side of the square build grid, in cells: room for the largest layout.
constexpr int kShipGridSize = 128;

// Why a place() or remove_*() call did (or didn't) change the ship.
enum class BuildResult {
    Ok,
    OutOfBounds,
    NoHull,            // a building needs hull under its whole footprint
    Occupied,          // another building covers one of those cells
    NoneInInventory,
    NothingThere,      // no building to remove on that cell
    NotRemovable,      // the bridge or an engine: part of the layout
    OutOfReach,        // too far from the player (see player.h); Ship never says so
    InventoryFull,     // no room in the stock for a removed building and what it held
};

// A short player-facing explanation ("Needs hull under every tile", ...).
const char* describe(BuildResult result);

// Placements not made yet, which a batch of them (a blueprint paste) checks
// each later one against: the cells to be built on, and the inventory as it
// will be by then. Cells are keyed by cell_key().
struct PlannedChanges {
    std::unordered_set<int> occupied;
    Inventory inventory;

    static constexpr int cell_key(GridPos p) { return p.y * kShipGridSize + p.x; }
};

// What a belt tunnel placed somewhere would link to: the other end, if any,
// and whether the new one would be the exit.
struct TunnelPreview {
    std::optional<GridPos> partner;
    bool is_exit = false;
};

class Ship {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    template <typename T>
    using Grid = std::vector<std::vector<T>>;

    const ShipLayout* layout = nullptr;          // null only for an empty Ship()
    Grid<char> hull;                             // per cell: 1 for hull (char, not vector<bool>)
    Grid<std::unique_ptr<Building>> buildings;  // at each footprint's top-left cell, else null
    Grid<std::optional<GridPos>> anchor;         // per cell: top-left of the building covering it
    std::vector<GridPos> placed;                 // every building's top-left cell, oldest first
    Bridge* bridge = nullptr;                    // owned by `buildings`
    Inventory* stock_from = nullptr;             // another bridge's (docked), or null: its own

    Building* building_at_mut(GridPos p);
    // The cell of the nearest belt tunnel facing `facing`, within kTunnelRange
    // of `p` going `way`, passing under anything else.
    std::optional<GridPos> tunnel_along(GridPos p, Direction way, Direction facing) const;
    // Links the belt tunnels up, from where they stand: walking each line
    // the way it runs, a tunnel not yet anyone's exit takes the nearest one
    // ahead, facing the same way and in range, as its exit (so a row of them
    // pairs off from the back). Called whenever one comes or goes.
    void link_tunnels();
    // Puts the layout's docking ports in place (every lane Off).
    void add_ports();
    // Offers one item from `b`'s output buffer to its neighbors, round
    // robin; moves it to the first that takes it.
    void push_output(GridPos p, Building& b);
    // For the unloader at `p`, once it's ready: takes one item out of the
    // storage behind it into the cell in front, if that takes one (the
    // filter's kind, or the first kind in turn that it takes).
    void unload(GridPos p, Unloader& unloader);
    // For a junction or router at `p`: hands on the items that are ready to
    // go (one per way across a junction; a router's one, to the next
    // neighbor in turn that takes it).
    void pass_on(GridPos p, Building& b);
    // insert_item(), for an item that left `source` (the building it was
    // output from, before any sorters): a belt that points into `source`
    // won't take it, as it would only carry it straight back.
    bool insert_item(GridPos to, GridPos from, const Building* source, ItemKind kind);
    // insert_item() for the sorter at `at`: hands the item on, from `from`,
    // to the neighbor its filter sends it to.
    bool sort_item(GridPos at, GridPos from, const Building* source, Sorter& sorter, ItemKind kind);

    // Puts a building at `p` (its top-left cell) and marks its footprint,
    // which must be free.
    void add_building(GridPos p, std::unique_ptr<Building> building);
    // Takes the building at `anchor` (its top-left cell) off the grid,
    // returning it.
    std::unique_ptr<Building> take_building(GridPos anchor);
    // Sets the hull to `ship_layout`'s, centered on the grid, without its
    // bridge or engines (loading adds them from the save).
    void set_hull(const ShipLayout& ship_layout);

public:
    // An empty grid (no hull, no bridge). Games start from new_game().
    Ship();

    // A ship in `ship_layout`: its hull, with its bridge and engines in
    // place, and nothing in the inventory.
    static Ship from_layout(const ShipLayout& ship_layout);
    // The starting ship: the starter layout, with the bridge inventory
    // stocked.
    static Ship new_game();

    int size() const { return kShipGridSize; }
    bool in_bounds(GridPos p) const;
    bool has_hull(GridPos p) const;
    // The layout it was built in (null only for an empty Ship()).
    const ShipLayout* get_layout() const { return layout; }
    // The top-left cell of the building covering `p`, if any.
    std::optional<GridPos> anchor_of(GridPos p) const;
    // The building covering `p` (any cell of its footprint), or null.
    const Building* building_at(GridPos p) const;
    // The building whose top-left cell is `p`, or null (also null on the
    // other cells of a larger building).
    const Building* building_anchored_at(GridPos p) const;
    // The same, to change it.
    Building* building_anchored_at(GridPos p);
    // Every building's top-left cell, oldest first (the order they tick in).
    const std::vector<GridPos>& placement_order() const { return placed; }
    // How many cells have hull.
    int hull_count() const;
    // How many buildings have been placed on it: all of them but its
    // bridge, engines and docking ports, which come with its layout.
    int built_count() const;
    // The smallest box holding all the hull: its top-left cell and size.
    std::pair<GridPos, GridSize> hull_bounds() const;
    // Every ion thruster (engine) on board.
    std::vector<const Thruster*> thrusters() const;
    // Burns every thruster's fuel (a jump).
    void burn_thrusters();
    // Moves fuel cells from the bridge inventory into the thrusters that
    // have room (Ship::tick does, every tick).
    void refuel_thrusters();
    // Whether a building of kind `kind` is on board.
    bool has_building(ItemKind kind) const;

    Bridge& get_bridge() { return *bridge; }
    const Bridge& get_bridge() const { return *bridge; }
    Inventory& inventory() { return bridge->get_inventory(); }
    const Inventory& inventory() const { return bridge->get_inventory(); }
    // Where building on it takes items from and removing it puts them (see
    // the top of this file).
    Inventory& stock() { return stock_from ? *stock_from : inventory(); }
    const Inventory& stock() const { return stock_from ? *stock_from : inventory(); }
    // Builds from `from` (another ship's bridge inventory, which must outlive
    // this setting), or from its own bridge again (null). The Fleet sets it.
    void set_stock(Inventory* from) { stock_from = from == &inventory() ? nullptr : from; }

    // Its docking port's lane `lane` (0 at the top) on `side`, and its cell.
    GridPos port_cell(DockSide side, int lane) const;
    DockPort& port(DockSide side, int lane);
    const DockPort& port(DockSide side, int lane) const;
    // Sets a lane's mode, refunding what was on it to its own bridge.
    void set_port_mode(DockSide side, int lane, PortMode mode);

    // Whether place() would succeed, without changing anything.
    BuildResult can_place(ItemKind kind, GridPos p, Direction facing = Direction::North) const;
    // can_place() as if the `planned` changes had been made first, with
    // their inventory instead of the bridge's.
    BuildResult can_place(ItemKind kind, GridPos p, Direction facing, const PlannedChanges& planned) const;
    // What a belt tunnel facing `facing` would link to if placed at `p`.
    TunnelPreview tunnel_preview(GridPos p, Direction facing) const;
    // Places one building, taking it from the inventory. `p` is the
    // top-left cell of its footprint. `facing` is used by rotatable
    // buildings only (and turns a non-square one's footprint).
    BuildResult place(ItemKind kind, GridPos p, Direction facing = Direction::North);
    // place(), taking the building from `from` instead of the stock (a
    // ghost built from its ship's bridge, see ghosts.h).
    BuildResult place_from(Inventory& from, ItemKind kind, GridPos p, Direction facing);
    // Removes the building covering `p` (whole footprint), refunding it and
    // what it held to the stock: only if it all fits there, unless
    // `even_if_full` (an undo, which puts back what was there).
    BuildResult remove_building(GridPos p, bool even_if_full = false);

    // Hands one item to the building covering `to`, coming from the next
    // cell over, `from`; false (and no change) if it won't take it. A belt
    // takes items from behind or from the side, never from the cell it
    // points at: from behind or the side they start at its back edge; nor,
    // from a sorter, if it points into the building
    // the item came from before the sorter. A sorter takes the item only if
    // the neighbor it sends it to takes it now; an item from one sorter
    // never goes through a second straight into a third (nor round a ring
    // of them). A junction takes it while its queue that way has room and
    // something stands on the far side; a router while it's empty. A tunnel's
    // entrance takes items as a belt does; its exit takes none (its items
    // come only from its entrance, underground).
    bool insert_item(GridPos to, GridPos from, ItemKind kind);
    // Whether the building covering `from` can ever hand items to the cell
    // next to it toward `toward`, as tick() moves them (whether that cell
    // takes them is insert_item's business): a belt or an unloader pointing
    // that way (not a tunnel's entrance, whose items go underground); a
    // machine or collector, out of any side; a router, out of
    // any side (it skips only the one its current item came in by, which
    // changes from item to item); a junction, if something can send into it
    // from the far side; a sorter, if something can send into it from any
    // other side. It
    // looks back through at most a few junctions and sorters in a row.
    bool can_send(GridPos from, Direction toward) const;
    // Sets the recipe of the machine covering `p` (null: none), refunding
    // everything it held (ingredients and products) to the inventory; false
    // if there's no machine there, it can't run `recipe` or `recipe` isn't
    // unlocked yet.
    bool set_recipe(GridPos p, const Recipe* recipe);
    // Sets the filter of the sorter or unloader at `p` (nullopt: none: every
    // item turns at a sorter, an unloader takes every kind); false if
    // there's neither there.
    bool set_filter(GridPos p, std::optional<ItemKind> item);
    // The storage (the bridge or a cargo hold) behind the unloader at `p`,
    // which it takes items out of; null if there's none, or no unloader.
    const Building* unload_source(GridPos p) const;
    // Aims the collector at `p` at `target`, refunding what it had caught to
    // the inventory; false if there's no collector there or it can't gather
    // that.
    bool set_collector_target(GridPos p, ItemKind target);
    // Sets whether the collector or machine at `p` runs only while the
    // bridge requests its product; false if there's neither there.
    bool set_only_when_requested(GridPos p, bool on);

    // One simulation step: collectors and machines set to run only on
    // request go on standby (or off it) by the bridge's requests as they
    // stand, every building ticks (gathering, crafting, belts
    // moving), then junctions and routers pass on what's ready, then each
    // belt's front item goes to what it points at (a tunnel's, to its exit),
    // then each building puts one item of output out to a neighbor, and
    // each ready unloader takes one out of storage. Collectors gather from `reserves`, what's left of
    // each raw resource where the ship is, taking what they catch out of
    // it (see Collector::gather); null, as for a ship on its own, gives
    // them no end of it. Those aimed at `field`, the sector's field, gather
    // kFieldBonus% faster.
    void tick(Reserves* reserves = nullptr, std::optional<ItemKind> field = std::nullopt);
};
