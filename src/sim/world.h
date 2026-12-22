// world.h — World: owns all simulation state and drives it tick by tick.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Travel: a ship jumps from its sector to a linked one when every ion
// thruster its layout has is charged with fuel cells; the jump
// burns all their fuel, and takes the map's travel time between them
// (StarMap::travel_ticks), longer the more it has built aboard
// (World::travel_ticks), in transit (see fleet.h) until it arrives.
// Every sector is safe.
//
// Freight routes (see fleet.h): every tick, each ship running a route
// heads for its next stop, jumping as soon as it can, or, there, docks with
// the stop's ship (if it names one) and waits until its condition is met
// (or its time limit is up), then undocks from every ship and leaves
// (run_routes). It docks by the port the stop names, to the other ship's
// port it names; while either isn't free, the ships wouldn't fit, or the
// other ship isn't there, it waits.
//
// Collectors gather from their sector's reserves (see sector.h), and what
// runs out there is gone for good.
//
// What happens along the way (cargo landing, deliveries, jumps...)
// is recorded as events (see events.h), for the UI to take each frame.
//
// A tutorial world (tutorial_game) carries a Tutorial (see tutorial.h),
// which each tick checks against what just happened; a normal game has
// none, and the tutorial calls below do nothing in it.
#pragma once

#include "sim/events.h"
#include "sim/fleet.h"
#include "sim/game_types.h"
#include "sim/player.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/tutorial.h"

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

// Why a jump did (or didn't) happen.
enum class JumpResult {
    Ok,
    NoSuchShip,
    NoSuchSector,
    NotLinked,        // not a neighbor of the ship's sector
    NoThrusters,
    NotCharged,       // some thruster isn't full of fuel
    InTransit,        // already on its way somewhere
    Docked,           // docked to another ship
};

// Each building placed on a ship (not its bridge or engines) makes its
// jumps this much longer, as a share of the map's travel time: a factory
// is heavy to move, a lean miner or hauler isn't.
constexpr double kJumpTimePerBuilding = 0.005;
// At most this many times the map's travel time.
constexpr double kMaxJumpTimeFactor = 4.0;

// How long ship `ship`, with `built` buildings placed on it, takes over
// `base` ticks of map distance.
Tick loaded_travel_ticks(Tick base, int built);

// A route stop where nothing has changed this long is stalled.
constexpr Tick kRouteStallTicks = 60 * kTicksPerSecond;

// Why a ship on its route is stuck at a stop.
enum class RouteStall {
    FieldRunOut,  // waiting to hold an ore that has run out in this sector
    NoProgress,   // its count hasn't moved for kRouteStallTicks
    CantDock,     // it hasn't been able to dock for kRouteDockStallTicks
    NoHolds,      // waiting to fill its cargo holds, with none aboard
};

// A ship at a docking stop that can't dock this long is stalled.
constexpr Tick kRouteDockStallTicks = 5 * kTicksPerSecond;

// Why a route couldn't be set.
enum class RouteResult {
    Ok,
    NoSuchShip,
    NoSuchSector,     // a stop in a sector not on the map, or not shown on it
    TooManyStops,     // more than kMaxRouteStops
    NoItem,           // a stop counting items, with no item to count
    SameSectorTwice,  // two stops in a row in one sector
    BadDock,          // docking with itself, or a ship not in the fleet
};

const char* describe(RouteResult result);

// How many of `kind` ship `ship` carries: in its bridge and cargo holds.
int count_aboard(const Ship& ship, ItemKind kind);
// Everything it carries so.
Inventory aboard(const Ship& ship);
// The most of `kind` it could ever carry so: a full stack of it in every
// slot of its bridge and cargo holds (0 for an item it has no room for at
// all). A route stop waiting to hold more than this never ends.
int most_aboard(const Ship& ship, ItemKind kind);

// What ship `ship`'s cargo holds hold between them: how many items, how
// many of their slots those fill, out of how many in all (0 with none
// aboard), and whether every one of them is full (takes nothing more, see
// Inventory::full; never with none aboard).
struct CargoFill {
    int held = 0;
    int slots_used = 0;
    int slots = 0;
    bool full = false;
};
CargoFill cargo_fill(const Ship& ship);

// A short player-facing explanation ("Not every thruster is charged", ...).
const char* describe(JumpResult result);

// The star map a World() is made with, for tests and anything else that
// needs the same map every time.
constexpr std::uint64_t kDefaultMapSeed = 1;

// How often the player builds a ghost or removes a marked building in reach
// (see ghosts.h): ten a second.
constexpr Tick kPlanTicks = kTicksPerSecond / 10;

class World {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Tick current_tick = 0;
    StarMap map;
    Fleet fleet = Fleet::new_game();
    // The player (see player.h), and which way they're walking, in the
    // frame of their ship's docked group (not saved: the UI sets it each
    // frame).
    Player player = spawn_player(fleet, fleet.flagship().id);
    int walk_x = 0;
    int walk_y = 0;
    // What happened since the UI last looked (not saved).
    EventLog events;
    // Whether each ship's engines were ready to jump at the end of the last
    // tick, by ship id, to report them becoming ready (not saved: a
    // reloaded game starts watching afresh).
    std::vector<std::pair<int, bool>> ready_seen;
    // Reports the ships whose engines just became ready to jump.
    void report_engines();
    // How each sector's reserves of each raw resource stood when last
    // looked at, by sector then kRawResources index: 2 plenty, 1 low (under
    // a fifth of what it started with), 0 run out (not saved: a reloaded
    // game starts watching afresh, from where it stands).
    std::vector<std::array<int, kRawResourceCount>> reserves_seen;
    // Reports each sector's raw resources that just ran low, or out.
    void report_reserves();
    // Ships whose jump is over arrive.
    void arrive();
    // Ships running a route head for their next stop, or wait at it (see
    // the top of this file).
    void run_routes();
    // Docks ship `s` with its stop's ship, unless it already is; whether it's
    // docked with it now.
    bool dock_for_route(const FleetShip& s, const RouteStop& stop);
    // The tutorial, in a tutorial world (none in a normal game).
    std::optional<Tutorial> tutorial;
    // Runs the tutorial's checks against `happened`, reporting each step it
    // ends.
    void update_tutorial(const std::vector<Event>& happened);

public:
    // A new game on the map kDefaultMapSeed makes.
    World() : World(kDefaultMapSeed) {}
    // A new game on the map `map_seed` makes.
    explicit World(std::uint64_t map_seed);
    // A new game with the tutorial, at its first step, on the map
    // kTutorialMapSeed makes.
    static World tutorial_game();

    // One fixed simulation step (kTicksPerSecond of them per real second).
    void advance_tick();

    Tick get_tick() const { return current_tick; }

    Fleet& get_fleet() { return fleet; }
    const Fleet& get_fleet() const { return fleet; }
    // The fleet's oldest ship (a new game's only one).
    Ship& flagship() { return fleet.flagship().ship; }
    const Ship& flagship() const { return fleet.flagship().ship; }

    const StarMap& get_map() const { return map; }

    // --- The player (player.h). ---
    const Player& get_player() const { return player; }
    // Puts the player at `p` (the debug menu, the tests); one on a ship
    // that isn't in the fleet is put back beside the flagship's bridge.
    void set_player(const Player& p);
    // Which way the player walks each tick from now on, in the frame of
    // their ship's docked group (each -1, 0 or 1; both 0 to stand still).
    void set_walk(int dx, int dy);
    // Moving items by hand between the player's pack and the bridge or
    // cargo hold covering cell `p` of ship `ship`, within the player's
    // reach: up to `count` of `kind`, as many as there are and the other
    // side has room for (slots, see Inventory). How many moved: none with no such
    // storage there, or out of reach. take_items also takes out of the
    // output buffer of a machine or collector there (what it has made or
    // gathered); nothing is ever put into one.
    int take_items(int ship, GridPos p, ItemKind kind, int count);
    int put_items(int ship, GridPos p, ItemKind kind, int count);
    // The bridge or cargo hold covering cell `p` of ship `ship`, if the
    // player can take from and put into it (one in reach); else null.
    Building* storage_in_reach(int ship, GridPos p);
    // The output buffer of the machine or collector covering cell `p` of
    // ship `ship`, if the player can take from it (one in reach); else null.
    Inventory* output_in_reach(int ship, GridPos p);
    // Carries out the nearest ghost or removal mark the player reaches, on
    // any ship of their group (advance_tick does, every kPlanTicks): a
    // marked building is removed into the pack, a ghost built from the pack
    // or, without one there, from its ship's bridge, with its settings.
    // What can't be done yet (nothing to build it from, or a building still
    // in the way) is passed over. True if something was done.
    bool carry_out_plans();

    // Whether the player reaches the cells from `min`, `size` across, on
    // ship `ship` (see player.h): building and removing need it.
    bool player_reaches(int ship, GridPos min, GridSize size) const;
    // The same, for the building covering cell `p` of ship `ship` (false
    // with none there).
    bool player_reaches_building(int ship, GridPos p) const;
    // Leaves `left` of each raw resource in sector `sector`, of those it
    // has, at most (the debug menu); one already run out stays so.
    void drain_sector(int sector, int left);
    // What happened since the last call, oldest first (see events.h).
    std::vector<Event> take_events() { return events.take(); }
    // The same, without taking them (the tests).
    const std::vector<Event>& peek_events() const { return events.peek(); }

    // Whether jump(ship, sector) would succeed.
    JumpResult can_jump(int ship, int sector) const;
    // How long ship `ship`'s jump from its sector to `sector` takes: the
    // map's travel time, longer for each building it has aboard.
    Tick travel_ticks(int ship, int sector) const;
    // Moves ship `ship` (an id) to `sector`, burning all its thrusters'
    // fuel; the sector is visited from now on.
    JumpResult jump(int ship, int sector);

    // What a copy of ship `source` costs (copy_ship): its layout's cost
    // (its buildings come as ghosts). Empty if there's no such ship.
    std::vector<ItemStack> copy_cost(int source) const;
    // Whether copy_ship(from, source, ...) would succeed (wherever it goes).
    FleetResult can_copy_ship(int from, int source) const;
    // Builds a copy of ship `source` (in any sector): a new ship in its
    // layout, launched from ship `from` as Fleet::launch does (docked at
    // `at`, if given), the layout paid for from the player's pack, with
    // every building of `source`'s planned where it is there as a ghost,
    // with its settings (see ghosts.h), for the player to build. With `with_route`, it's given `source`'s route too, stopped.
    // On success, `launched` (if given) is set to its id.
    FleetResult copy_ship(int from, int source, bool with_route, int* launched = nullptr,
                          std::optional<LaunchSpot> at = std::nullopt);
    // Gives ship `to` the stops of ship `from`'s route (see set_route), to
    // start or not as the player likes; ship `to`'s route, if running, goes
    // on running.
    RouteResult copy_route(int from, int to);

    // Gives ship `ship` the route `stops` (its stops shown on the map). A
    // route running goes on running (if it still has two stops or more),
    // heading for the stop at the same place in the list. An empty list
    // clears it.
    RouteResult set_route(int ship, std::vector<RouteStop> stops);
    // Starts or stops ship `ship`'s route; starting needs two stops or more.
    // False if there's no such ship, or starting a route too short.
    bool run_route(int ship, bool on);
    // Sends ship `ship` on to stop `stop` of its route (an index) now,
    // leaving the stop it's at or heading for, without starting or stopping
    // the route: running, it heads there next (undocking, if it's at a stop,
    // unless that's the one: then it waits out its condition afresh);
    // stopped, that's where it starts from. A jump under way finishes
    // first. False if there's no such ship or stop.
    bool go_to_stop(int ship, int stop);
    // Whether ship `ship` is waiting at its route's stop for its condition,
    // and if so, how it stands: the count so far (Holds, Emptied: of its
    // item; Full, Empty: in its cargo holds) or the seconds left (Wait;
    // Idle, if nothing changes meanwhile).
    std::optional<int> route_progress(int ship) const;
    // Whether ship `ship` is stuck at its route's stop, waiting on a count
    // (Holds, Emptied, Full, Empty) that can't or doesn't move, or to dock,
    // and why. A stop with a time limit isn't stuck on its count: it leaves
    // when the time is up.
    std::optional<RouteStall> route_stall(int ship) const;

    // --- The tutorial (tutorial.h). Each call does nothing in a normal
    // game. ---
    // The tutorial, or null in a normal game.
    const Tutorial* get_tutorial() const { return tutorial ? &*tutorial : nullptr; }
    // Runs its checks with nothing new happened: the UI does once a frame,
    // so what's done while the game is paused (in the Shop) ticks off at
    // once. (advance_tick runs them with each tick's events.)
    void check_tutorial();
    // The UI saw the player do `signal`.
    void signal_tutorial(TutorialSignal signal);
    // Skips the tutorial's current step.
    void skip_tutorial_step();
    // Puts away the tutorial's hint showing.
    void dismiss_tutorial_hint();
    // The player tried a jump, or a placement, that failed with `result`
    // (which may bring up a hint).
    void tutorial_jump_failed(JumpResult result);
    void tutorial_build_failed(BuildResult result);
};
