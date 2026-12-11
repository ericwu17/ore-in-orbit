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
// a docking port on its left and right edges (see ship_layout.h), each
// kDockLanes lanes high; a ship's right port docks to another's left port,
// in the same sector, neither in transit, so docked ships stand in a row
// (a group), left to right. Each lane of a dock is closed, or carries items
// one way across it as an express belt (see DockPort, building.h): the
// lane's end on the sending ship takes items from the belts there, and the
// fleet passes its front item over to the other ship's end each tick.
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
// it runs on its own once started (see World::run_routes), like a train: at
// each stop it can dock with a ship there first, then waits until its
// condition is met (a time, or holding at least or at most so many of an
// item, in its bridge and cargo holds), undocks and heads for the next,
// jump by jump, as soon as its thrusters are charged. What it carries is
// loaded and unloaded by the buildings on board (docking lanes, providers,
// unloaders, belts), as for any ship.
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

// When a ship on a route leaves a stop.
enum class Depart {
    Wait,      // after `seconds` there
    Holds,     // holding at least `count` of `item`
    Emptied,   // holding at most `count` of `item`
};

struct RouteStop {
    int sector = 0;
    Depart depart = Depart::Wait;
    std::optional<ItemKind> item = std::nullopt;  // Holds and Emptied: what to count
    int count = 0;
    int seconds = 30;  // Wait
    // Dock with this ship (an id) on arriving, before waiting out the
    // condition; none: no docking. Its lanes, as seen from the ship on the
    // route: In carries items aboard it, Out off it.
    std::optional<int> dock_with = std::nullopt;
    // Which of its own ports it docks by (to the other ship's port on the
    // far side): the one its belts there run to.
    DockSide port = DockSide::Left;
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
    // At a Holds or Emptied stop: the count last seen, and since when it
    // has been that (see World::route_stall). Not saved: a loaded game
    // starts watching again.
    int last_count = -1;
    Tick unchanged_since = 0;
    // Whether the stall there has been reported (an event), once a stop.
    bool stall_reported = false;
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
    ToRight,  // from the left ship to the right one
    ToLeft,   // from the right ship to the left one
};

// Ship `left`'s right port docked to ship `right`'s left port.
struct Dock {
    int left = 0;  // ship ids
    int right = 0;
    std::array<Lane, kDockLanes> lanes{};
};

// A ship of a docked group, and where its grid's (0, 0) is in the group's
// view, the leftmost ship's grid (see Fleet::group_view).
struct GroupMember {
    int id = 0;
    GridPos offset{0, 0};
};

// Why a launch or a dock did (or didn't) happen.
enum class FleetResult {
    Ok,
    NoSuchShip,
    SameShip,       // docking to itself
    OtherSector,    // the ships aren't in the same sector
    LayoutLocked,   // its tech isn't researched yet
    NotEnoughForLayout,  // the layout's cost isn't all in the active bridge
    InTransit,      // a ship is between sectors
    PortTaken,      // something is docked there already
    SameGroup,      // already docked together, through others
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
    // the same sector, named "Ship <id>", docked to ship `from` (on its right
    // if that port is free, else its left; with neither free, to the right
    // end of its group). On success, `launched` (if given) is set to its id.
    FleetResult launch(int from, const ShipLayout& layout, int* launched = nullptr);

    // Whether dock(left, right) would succeed.
    FleetResult can_dock(int left, int right) const;
    // Docks ship `left`'s right port to ship `right`'s left port, its lanes
    // set to `lanes`.
    FleetResult dock(int left, int right, std::array<Lane, kDockLanes> lanes = {});
    // Undocks ships `a` and `b` (either way round); false if they aren't
    // docked to each other.
    bool undock(int a, int b);
    // Undocks ship `id` from every ship it's docked to.
    void undock_all(int id);
    // Sets lane `lane` of the dock between `left` and `right`; false if
    // there's no such dock or lane.
    bool set_lane(int left, int right, int lane, Lane mode);
    const std::vector<Dock>& get_docks() const { return docks; }
    // The dock on ship `id`'s `side`, if any.
    const Dock* dock_on(int id, DockSide side) const;
    // Whether ship `id` is docked to any other.
    bool docked(int id) const;
    // Ship `id`'s docked group, left to right (just itself, undocked).
    std::vector<int> group(int id) const;
    // The same, with where each ship's grid sits in the group's view: the
    // first one's at (0, 0), each next one's to its right, port to port.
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
