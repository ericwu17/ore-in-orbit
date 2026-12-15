// fleet.h — Fleet: the player's ships, the delivery progress they share,
// and the docks between them.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Every ship ticks every tick, whether or not the player is looking at it.
// A new ship is built in a layout the player picks (launch), from the
// active bridge of the ship building it: the layout's cost. It comes out
// empty (its bridge, engines and docking ports only), docked to the ship
// that built it.
//
// Docking is the only way items go from one ship to another. Every ship has
// a docking port on each of its four sides (see ship_layout.h), each
// kDockLanes lanes wide. Any port can dock to any port of another ship in the
// same sector, neither in transit, as long as the ships then fit together:
// the two ports face each other, lane to lane, which turns the second ship
// (and its group) a quarter, half or three quarters about if the ports
// aren't on opposite sides (left to right, bow to stern), and no hull of the
// one group overlaps any of the other. Docked ships make a group, laid out
// in one frame (group_view). Two ships of one group never dock again: when
// two groups dock, every other pair of free ports that ends up face to face
// across them docks too, closed. So no two ports of a group ever face each
// other undocked. Undocking splits a group in two at once: a ship undocks
// from one it's docked to, taking along every ship joined to that one only
// through it (undock_from), or from every ship it's docked to (undock).
// Each lane of a dock is closed, or carries
// items one way across it as an express belt (see DockPort, building.h):
// the lane's end on the sending ship takes items from the belts there, and
// the fleet passes its front item over to the other ship's end each tick.
// Undocking closes every lane, refunding what was on them to their bridges.
// Docked ships can't jump (see World::jump).
//
// Each group has one active bridge, which the player picks: building on any
// ship of the group takes items from it, and removing buildings puts them
// back there (see Ship::stock). The other bridges keep their own
// inventories, fed and emptied by belts and unloaders as ever.
//
// Providers (buildings: see building.h) make the deliveries (see
// deliveries.h): at home, where every delivery is taken, each provider
// hands over what it's fed of what the open deliveries still want, one item
// every kLinkTicks, and those items are used up (link). Anywhere else they
// take nothing.
//
// The deliveries are the fleet's: every bridge shares one Progress, so what
// any ship delivers counts, and a recipe unlocked is unlocked on every ship.
//
// Travel takes time (see World::jump): a ship that jumps is in transit
// until it arrives. In transit it docks with no other ship, makes no
// deliveries and gathers nothing, though its machines run on what it
// carries.
//
// Freight routes: a ship can be given a route, stops in sectors round which
// it runs on its own once started (see World::run_routes): at each stop it
// can dock with a ship there first, then waits until its condition is met
// (see Depart), undocks and heads for the next, jump by jump, as soon as its
// thrusters are charged. The player can send it on to any stop of its route
// at any time (World::go_to_stop). What it carries is loaded and unloaded by
// the buildings on board (docking lanes, providers, unloaders, belts), as
// for any ship.
#pragma once

#include "sim/building.h"
#include "sim/events.h"
#include "sim/game_types.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// A jump under way: where from and to, and when it set out and arrives.
struct Transit {
    int from = 0;
    int to = 0;
    Tick departed = 0;
    Tick arrives = 0;
};

// When a ship on a route leaves a stop. What it holds is counted in its
// bridge and cargo holds (count_aboard, world.h).
enum class Depart {
    Wait,      // after `seconds` there
    Holds,     // holding at least `count` of `item`
    Emptied,   // holding at most `count` of `item`
    Full,      // every cargo hold aboard full (never, with none)
    Empty,     // nothing in any cargo hold
    Idle,      // nothing it holds has changed for `seconds`
};

// How many kinds of Depart there are.
constexpr int kDepartCount = 6;

// Whether a stop's condition counts `item` (Holds, Emptied).
constexpr bool counts_item(Depart d) { return d == Depart::Holds || d == Depart::Emptied; }
// Whether it waits on what the ship holds, not the clock: everything but
// Wait, which may also be given a time limit.
constexpr bool watches_cargo(Depart d) { return d != Depart::Wait; }

struct RouteStop {
    int sector = 0;
    Depart depart = Depart::Wait;
    std::optional<ItemKind> item = std::nullopt;  // Holds and Emptied: what to count
    int count = 0;
    int seconds = 30;  // Wait and Idle
    // A condition watching the cargo is given up after this many seconds
    // there, if set: it leaves anyway.
    std::optional<int> limit = std::nullopt;
    // Dock with this ship (an id) on arriving, before waiting out the
    // condition; none: no docking. Its lanes, as seen from the ship on the
    // route: In carries items aboard it, Out off it.
    std::optional<int> dock_with = std::nullopt;
    // Which of its own ports it docks by (the one its belts there run to),
    // and to which of the other ship's.
    DockSide port = DockSide::Left;
    DockSide their_port = DockSide::Right;
    std::array<PortMode, kDockLanes> lanes{};

    bool operator==(const RouteStop&) const = default;
};

// The most stops a route has.
constexpr int kMaxRouteStops = 8;

struct Route {
    std::vector<RouteStop> stops;
    bool running = false;
    // The stop it's at or heading for (an index into `stops`).
    int next = 0;
    // Since when it's been at stop `next` (none: not there yet).
    std::optional<Tick> arrived;
    // At a stop watching the cargo: the count last seen (Holds and
    // Emptied: of its item; Full and Empty: in its cargo holds), and since
    // when it has been that (see World::route_stall); at an Idle stop,
    // everything it held, and since when. Not saved: a loaded game starts
    // watching again.
    int last_count = -1;
    std::optional<Inventory> last_aboard;
    Tick unchanged_since = 0;
    // Since when it has been at a docking stop without docking (not saved).
    std::optional<Tick> undocked_since;
};

struct FleetShip {
    int id = 0;  // stable for the whole game: what the UI and docks name it by
    std::string name;
    Ship ship;
    int sector = 0;  // where it is: the index of a sector
    // A jump under way: until it arrives, `sector` is still where it left.
    std::optional<Transit> transit = std::nullopt;
    Route route{};
    // Whether its bridge is its docked group's active one (see the top of
    // this file). A ship on its own is always its own active bridge.
    bool active = true;

    bool in_transit() const { return transit.has_value(); }
};

// Which way a dock's lane carries items.
enum class Lane : std::uint8_t {
    Off,
    AToB,  // from ship `a` to ship `b`
    BToA,
};

// Ship `a`'s port on `a_side` docked to ship `b`'s on `b_side`. Its lanes are
// numbered as `a`'s port numbers them (see port_lane_step); `b`'s lane facing
// lane i is dock_lane_across(a_side, b_side, i).
struct Dock {
    int a = 0;  // ship ids
    DockSide a_side = DockSide::Right;
    int b = 0;
    DockSide b_side = DockSide::Left;
    std::array<Lane, kDockLanes> lanes{};
    // Items its lanes have carried across since it docked, or was loaded
    // (not saved: the tutorial watches it, see tutorial.h).
    int moved = 0;

    // Whether it's on ship `id`'s port on `side`.
    bool on(int id, DockSide side) const { return (a == id && a_side == side) || (b == id && b_side == side); }
    // The ship across it from ship `id` (one of its two).
    int other(int id) const { return id == a ? b : a; }
};

// The lane of a port on `to` facing lane `lane` of a port on `from` docked to
// it: the same one, or the other way along (kDockLanes - 1 - lane), as the
// two ports' lanes run the same way or not once they face each other.
int dock_lane_across(DockSide from, DockSide to, int lane);

// Turns of a quarter clockwise, 0 to 3.
// The cell `p` becomes when the plane is turned `turns` quarters clockwise
// about the origin (the corner of cell (0, 0)).
GridPos turn_cell(GridPos p, int turns);
// The step `v` turned so.
GridPos turn_step(GridPos v, int turns);
// The direction `d` turned so.
Direction turn_direction(Direction d, int turns);

// Where a ship's grid goes in a frame (a docked group's): turned `turns`
// quarters clockwise, then moved by `offset`.
struct Placement {
    int turns = 0;
    GridPos offset{0, 0};

    // Where the ship's cell `p` is in the frame.
    GridPos cell(GridPos p) const;
    // The ship's cell at the frame's cell `v`.
    GridPos local(GridPos v) const;
    // Which way the ship's `d` points in the frame.
    Direction direction(Direction d) const { return turn_direction(d, turns); }
    // The ship's direction pointing the frame's way `d`.
    Direction local_direction(Direction d) const { return turn_direction(d, 4 - turns); }
    // This placement, followed by `then` (from this frame into another).
    Placement then(const Placement& next) const;

    bool operator==(const Placement&) const = default;
};

// A ship of a docked group, and where its grid goes in the group's frame
// (see Fleet::group_view).
struct GroupMember {
    int id = 0;
    Placement at;
};

// Why a launch or a dock did (or didn't) happen.
enum class FleetResult {
    Ok,
    NoSuchShip,
    SameShip,       // docking to itself
    OtherSector,    // the ships aren't in the same sector
    LayoutLocked,   // its tech isn't researched yet
    NotEnoughForLayout,  // the layout's cost isn't all in the active bridge
    NotEnoughToCopy,     // a copy's (layout and buildings) isn't all in the active bridge
    InTransit,      // a ship is between sectors
    PortTaken,      // something is docked there already
    SameGroup,      // already docked together, through others
    Collides,       // the ships would overlap
};

// Where a new ship goes as it's launched: docked by its own port on `side`
// to ship `to`'s port on `to_side` (`to` one of the launching ship's group).
struct LaunchSpot {
    int to = 0;
    DockSide to_side = DockSide::Right;
    DockSide side = DockSide::Left;

    bool operator==(const LaunchSpot&) const = default;
};

// A short player-facing explanation ("Not every thruster is charged", ...).
const char* describe(FleetResult result);

class Fleet {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::vector<std::unique_ptr<FleetShip>> ships;  // oldest first
    int next_id = 1;
    std::shared_ptr<Progress> progress = std::make_shared<Progress>();
    std::vector<Dock> docks;

    // Adds `ship`, sharing the fleet's progress, under the next id.
    FleetShip& add(std::string name, Ship ship, int sector);
    // Hands on what each provider took this tick toward an open delivery
    // taken there (on `map`; none if null), reporting each it completes in
    // `events`.
    void link(EventLog& events, const StarMap* map);
    // Sets what the providers at home take between them this tick: what the
    // open deliveries (on `map`; none if null) still want, less what they
    // took already and still have to pass on. Nothing elsewhere.
    void limit_providers(const StarMap* map);
    // Sets each lane's mode on both ships of `dock` from the dock's lanes.
    void apply_lanes(const Dock& dock);
    // Passes the items at the front of each open lane's sending end across.
    void cross_docks();
    // Keeps exactly one active bridge in every group, and points every
    // ship's stock at its group's.
    void settle_groups();
    // Ship `b`'s group laid out in the frame of ship `a`'s group_view so
    // that `b`'s port on `b_side` faces `a`'s on `a_side`, lane to lane.
    std::vector<GroupMember> mated_view(int a, DockSide a_side, int b, DockSide b_side) const;
    // Whether any hull of the ships in `one` overlaps any in `other` (both
    // laid out in one frame).
    bool overlap(const std::vector<GroupMember>& one, const std::vector<GroupMember>& other) const;
    // Whether a ship `ship` placed at `at` in the frame of `view` (a
    // group_view) would overlap any of its ships' hulls.
    bool overlaps(const std::vector<GroupMember>& view, const Ship& ship, const Placement& at) const;
    // Where `ship` would go docked at `spot`, in the frame of `view` (a
    // group_view), or none if `spot.to` isn't in it; and whether it fits
    // there, `to`'s port free.
    std::optional<Placement> spot_placement(const std::vector<GroupMember>& view, const Ship& ship,
                                            const LaunchSpot& spot) const;
    FleetResult can_place(const std::vector<GroupMember>& view, const Ship& ship, const LaunchSpot& spot) const;
    // Adds the dock (whose ports must be free), setting its lanes.
    void add_dock(const Dock& dock);
    // Docks every pair of free ports of ship `id`'s group that face each
    // other, closed.
    void dock_facing(int id);

public:
    // No ships yet (loading fills it in). Games start from new_game().
    Fleet() = default;

    // A new game's fleet: one ship, the flagship (Ship::new_game()), in the
    // home sector.
    static Fleet new_game();

    // Every ship, oldest first.
    const std::vector<std::unique_ptr<FleetShip>>& get_ships() const { return ships; }
    // The ship with id `id`, or null.
    FleetShip* find(int id);
    const FleetShip* find(int id) const;
    // The oldest ship: a new game's only one.
    FleetShip& flagship() { return *ships.front(); }
    const FleetShip& flagship() const { return *ships.front(); }

    Progress& get_progress() { return *progress; }
    const Progress& get_progress() const { return *progress; }

    // Whether launch(from, layout) would succeed.
    FleetResult can_launch(int from, const ShipLayout& layout) const;
    // Takes `layout`'s cost from ship `from`'s stock (its group's active
    // bridge) and launches a new ship in that layout (Ship::from_layout) into
    // the same sector, named "Ship <id>". With `at`, docked there (which
    // must be one of launch_spots(from, layout)). Without, docked to ship
    // `from` by the first of its right, left, stern and bow ports where it
    // fits (by its own port on the far side, so it stands upright beside
    // it); where none do, to another ship of the group so; where none of
    // those, undocked. On success, `launched` (if given) is set to its id.
    FleetResult launch(int from, const ShipLayout& layout, int* launched = nullptr,
                       std::optional<LaunchSpot> at = std::nullopt);
    // Every spot a new ship in `layout` could be launched from ship `from`
    // into, docked (whether or not its cost is there): each free port of a
    // ship of `from`'s group, by each of the new ship's own ports, where it
    // fits without overlapping the group. Ship by ship (as group_view lists
    // them), then port by port.
    std::vector<LaunchSpot> launch_spots(int from, const ShipLayout& layout) const;
    // Where a new ship in `layout` launched at `spot` would go, in the frame
    // of ship `from`'s group_view (whether or not it fits), or none if
    // `spot.to` isn't of that group.
    std::optional<Placement> launch_preview(int from, const ShipLayout& layout, const LaunchSpot& spot) const;

    // Whether dock(a, a_side, b, b_side) would succeed.
    FleetResult can_dock(int a, DockSide a_side, int b, DockSide b_side) const;
    // Docks ship `a`'s port on `a_side` to ship `b`'s on `b_side`, its lanes
    // set to `lanes` (numbered as `a`'s port numbers them), then every other
    // pair of free ports facing each other across the two groups, closed.
    // The two groups become one, whose active bridge is `a`'s group's.
    FleetResult dock(int a, DockSide a_side, int b, DockSide b_side, std::array<Lane, kDockLanes> lanes = {});
    // The same, `left`'s right port to `right`'s left one.
    FleetResult can_dock(int left, int right) const { return can_dock(left, DockSide::Right, right, DockSide::Left); }
    FleetResult dock(int left, int right, std::array<Lane, kDockLanes> lanes = {}) {
        return dock(left, DockSide::Right, right, DockSide::Left, lanes);
    }
    // Where ship `b`'s group would go in the frame of ship `a`'s group_view,
    // docked so (whether or not it can be).
    std::vector<GroupMember> dock_preview(int a, DockSide a_side, int b, DockSide b_side) const {
        return mated_view(a, a_side, b, b_side);
    }
    // Undocks ship `id` from every ship it's docked to, closing every lane
    // of those docks (refunding what was on them to their bridges); it
    // leaves its group, which may fall apart into several. False if it
    // wasn't docked.
    bool undock(int id);
    // Undocks ship `id`, docked to ship `from`, from `from`'s group: it
    // leaves with every ship joined to `from` only through it (docked in a
    // line a b c, undocking b from a takes c along), closing every lane
    // between the two parts as undock does. The group splits in two. False
    // if the two aren't docked to each other.
    bool undock_from(int id, int from);
    // The ships undock_from(id, from) would take away: `id` first, then
    // those joined to `from` only through it. None if the two aren't docked
    // to each other.
    std::vector<int> undocking_with(int id, int from) const;
    // Sets lane `lane` of the dock between `a` and `b` (`a` its ship `a`,
    // numbered as `a`'s port numbers it); false if there's no such dock or
    // lane.
    bool set_lane(int a, int b, int lane, Lane mode);
    // Sets lane `lane` (numbered as its port numbers it) of the dock on
    // ship `id`'s port on `side` to carry items out of it, into it, or
    // neither; false if there's no such dock or lane.
    bool set_port_lane(int id, DockSide side, int lane, PortMode mode);
    // How lane `lane` of ship `id`'s port on `side` carries items, as its
    // dock has it (Off undocked).
    PortMode port_lane(int id, DockSide side, int lane) const;
    const std::vector<Dock>& get_docks() const { return docks; }
    // The dock on ship `id`'s `side`, if any.
    const Dock* dock_on(int id, DockSide side) const;
    // Whether ship `id` is docked to any other.
    bool docked(int id) const;
    // Ship `id`'s docked group (just itself, undocked): its oldest ship
    // first, then the ships docked to those already listed, in turn.
    std::vector<int> group(int id) const;
    // The same, with where each ship's grid goes in the group's frame: the
    // first one's upright at (0, 0), each next one's port to port with a
    // ship before it.
    std::vector<GroupMember> group_view(int id) const;
    // The ship whose bridge is the active one in ship `id`'s group.
    int active_of(int id) const;
    // Makes ship `id`'s bridge its group's active one; false if there's no
    // such ship.
    bool set_active(int id);

    // Renames ship `id`; false if there's none.
    bool rename(int id, std::string name);

    // One simulation step at tick `now`: providers are set to take what
    // the deliveries ask for (limit_providers), every ship ticks (its belts
    // feeding its providers and docking lanes), then what the providers took
    // goes on to the deliveries (link), and the docking lanes pass their
    // front items across.
    // Each ship's collectors gather from its sector's reserves on `map`
    // (null: no end to them, and no deliveries).
    void tick(Tick now, EventLog& events, StarMap* map = nullptr);
};
