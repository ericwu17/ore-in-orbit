// fleet.h — Fleet: the player's ships, the delivery progress they share,
// and the cargo pods in flight between them.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Every ship ticks every tick, whether or not the player is looking at it.
// A new ship is built in a layout the player picks (launch), from another
// ship's bridge inventory: a ship starter pack and the layout's cost. Items
// go from one bridge's inventory to another's in cargo pods (send): one pod,
// used up, per kPodCapacity items, and they land kTransferTicks later. Ships
// trade only with ships in the same sector.
//
// Providers: a ship can be set to provide (off by default). Once every
// kDispatchInterval, every ship in a sector with a provider is topped up to
// its bridge's item requests from the providers there, in cargo pods, with
// no clicking (dispatch). A provider gives only what it holds beyond its own
// requests and its pods can carry, and the one with the most of an item to
// spare gives it first (ties: the oldest), so one without pods leaves it to
// one with them. Cargo already on its way to a ship counts toward its
// requests. Automatic sends use up the provider's pods like manual ones
// (asked for cargo pods themselves, it keeps back the ones to carry them), so
// they go in whole pods: a part-filled pod goes only once it covers every
// shortfall it carries, or once it has waited kPartialPodWait.
//
// Providers and requesters (buildings: see building.h) are the bulk way:
// belts feed a provider, and every requester set to an item pulls it from
// the providers in its sector, on any ship of the fleet (its own included),
// as long as they have it (link). Each moves one item every kLinkTicks, an
// express belt's worth; nothing is used up, and nothing is in flight.
//
// Providers also make the deliveries (see deliveries.h): at home, where
// every delivery is taken, each provider hands over what it holds of what
// the open deliveries still want, one item every kLinkTicks, as it would to a
// requester (requesters there go first), and those items are used up
// (deliver).
//
// The deliveries are the fleet's: every bridge shares one Progress, so what
// any ship delivers counts, and a recipe unlocked is unlocked on every ship.
//
// Travel takes time (see World::jump): a ship that jumps is in transit
// until it arrives. In transit it trades with no other ship (its own
// providers and requesters still link), makes no deliveries and gathers
// nothing, though its machines run on what it carries.
//
// Freight routes: a ship can be given a route, stops in sectors round which
// it runs on its own once started (see World::run_routes), like a train: at
// each stop it waits until its condition is met (a time, or holding at
// least or at most so many of an item, in its bridge and cargo holds), then
// heads for the next, jump by jump, as soon as its thrusters are charged.
// What it carries is loaded and unloaded by the buildings on board
// (requesters and providers, unloaders, belts), as for any ship.
#pragma once

#include "sim/building.h"
#include "sim/events.h"
#include "sim/game_types.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"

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
};

struct FleetShip {
    int id = 0;  // stable for the whole game: what the UI and transfers name it by
    std::string name;
    Ship ship;
    int sector = 0;  // where it is: the index of a sector
    // Sends what its bridge holds beyond its own requests to ships in the
    // same sector that request it (see the top of this file).
    bool provides = false;
    // A jump under way: until it arrives, `sector` is still where it left.
    std::optional<Transit> transit = std::nullopt;
    Route route{};

    // Where it trades: its sector, or (in transit) a place of its own, so
    // it trades only with itself.
    int place() const { return transit ? -id : sector; }
    bool in_transit() const { return transit.has_value(); }
};

// A cargo pod carries up to this many items, of any kinds.
constexpr int kPodCapacity = 50;
// How long cargo is on its way.
constexpr Tick kTransferTicks = 5 * kTicksPerSecond;
// How often providers check the requests around them.
constexpr Tick kDispatchInterval = kTicksPerSecond;
// How long a provider holds back a part-filled pod, waiting for more to
// fill it, before sending it anyway.
constexpr Tick kPartialPodWait = 10 * kTicksPerSecond;

// The pods it takes to send `items` items (0 for none).
int pods_needed(int items);

// Cargo on its way from one ship to another. Its items (and the pods) left
// the sender when it was sent; if the receiver is gone when it lands, they
// are lost.
struct Transfer {
    int from = 0;  // ship ids
    int to = 0;
    std::vector<ItemStack> items;
    Tick arrives = 0;  // the tick it lands on (see Fleet::tick)
    bool automatic = false;  // sent by a provider, not by the player
};

// Why a launch or a send did (or didn't) happen.
enum class FleetResult {
    Ok,
    NoSuchShip,
    SameShip,       // sending to itself
    OtherSector,    // the ships aren't in the same sector
    LayoutLocked,   // its tech isn't researched yet
    NoStarterPack,  // launching takes one from the bridge inventory
    NotEnoughForLayout,  // the layout's cost isn't all in the bridge inventory
    NothingToSend,
    NotEnoughItems,
    NotEnoughPods,
    InTransit,      // a ship is between sectors
};

// A short player-facing explanation ("Not enough cargo pods", ...).
const char* describe(FleetResult result);

class Fleet {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::vector<std::unique_ptr<FleetShip>> ships;  // oldest first
    int next_id = 1;
    std::shared_ptr<Progress> progress = std::make_shared<Progress>();
    std::vector<Transfer> transfers;  // in flight

    // Since when each provider-to-requester pair (from, to) has had a
    // part-filled pod waiting (saved, so a reloaded game sends it when the
    // original would).
    std::vector<std::pair<std::pair<int, int>, Tick>> partial_since;
    // Providers that had cargo to send but not the pods to carry it all, at
    // the last dispatch. Only the UI reads it: not saved.
    std::vector<int> out_of_pods;

    // Adds `ship`, sharing the fleet's progress, under the next id.
    FleetShip& add(std::string name, Ship ship, int sector);
    // Tops up every ship's requests from the providers in its sector (see
    // the top of this file).
    void dispatch(Tick now);
    // Hands on what each provider took this tick: to the requester in its
    // sector that wants it and has waited longest since its last item
    // (ties: oldest ship, then oldest building), so a provider short of
    // items shares them out evenly however many requesters there are;
    // failing that, toward an open delivery taken there (on `map`; none if
    // null), reporting each it completes in `events`.
    void link(Tick now, EventLog& events, const StarMap* map);
    // Sets what the providers in each sector take between them this tick:
    // an item for each requester there that will be ready for one, and what
    // the open deliveries there (on `map`; none if null) still want, less
    // what those providers took already and still have to pass on. Nothing
    // else.
    void limit_providers(const StarMap* map);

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
    // Takes a starter pack and `layout`'s cost from ship `from`'s bridge
    // inventory and launches a new ship in that layout (Ship::from_layout)
    // into the same sector, named "Ship <id>". On success, `launched` (if
    // given) is set to its id.
    FleetResult launch(int from, const ShipLayout& layout, int* launched = nullptr);

    // Whether send(from, to, items) would succeed.
    FleetResult can_send(int from, int to, const std::vector<ItemStack>& items) const;
    // Takes `items` and the pods to carry them from ship `from`'s bridge
    // inventory, to land in ship `to`'s at `now` + kTransferTicks.
    FleetResult send(int from, int to, const std::vector<ItemStack>& items, Tick now);
    const std::vector<Transfer>& in_flight() const { return transfers; }
    // How many of `kind` are on their way to ship `to`.
    int in_flight_to(int to, ItemKind kind) const;

    // Makes ship `id` a provider, or not; false if there's none.
    bool set_provides(int id, bool on);
    // Whether provider `id` had cargo to send at the last dispatch but not
    // the cargo pods to carry it all (whether or not it went yet).
    bool short_of_pods(int id) const;

    // Renames ship `id`; false if there's none.
    bool rename(int id, std::string name);

    // One simulation step at tick `now`: providers are set to take what
    // their sector asks for (limit_providers), every ship ticks (its belts
    // feeding its providers), then what the providers took goes on to
    // requesters and deliveries (link), then the cargo due by `now` lands (each landing reported in
    // `events`), then (every kDispatchInterval) providing ships send what
    // bridges request.
    // Each ship's collectors gather from its sector's reserves on `map`
    // (null: no end to them, and no deliveries).
    void tick(Tick now, EventLog& events, StarMap* map = nullptr);
};
