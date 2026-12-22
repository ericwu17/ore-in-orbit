// world.cpp — the simulation step, and travel between sectors (see
// world.h).
#include "sim/world.h"

#include "sim/blueprint.h"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <utility>

const char* describe(JumpResult result) {
    switch (result) {
    case JumpResult::Ok:              return "Ok";
    case JumpResult::NoSuchShip:      return "No such ship";
    case JumpResult::NoSuchSector:    return "No such sector";
    case JumpResult::NotLinked:       return "Only a sector linked to this one is in reach";
    case JumpResult::NoThrusters:     return "Needs ion thrusters";
    case JumpResult::NotCharged:      return "Not every ion thruster is charged with fuel cells";
    case JumpResult::InTransit:       return "Already on its way: wait till it arrives";
    case JumpResult::Docked:          return "Docked ships can't jump: undock first";
    }
    return "?";
}

const char* describe(RouteResult result) {
    switch (result) {
    case RouteResult::Ok:              return "Ok";
    case RouteResult::NoSuchShip:      return "No such ship";
    case RouteResult::NoSuchSector:    return "A stop in a sector not on the map";
    case RouteResult::TooManyStops:    return "Too many stops";
    case RouteResult::NoItem:          return "A stop counts items, but no item is picked";
    case RouteResult::SameSectorTwice: return "Two stops in a row in the same sector";
    case RouteResult::BadDock:         return "A stop docks with the ship itself, or one that isn't there";
    }
    return "?";
}

int count_aboard(const Ship& ship, ItemKind kind) {
    int n = ship.inventory().count(kind);
    for (const GridPos p : ship.placement_order())
        if (const auto* hold = dynamic_cast<const CargoHold*>(ship.building_anchored_at(p)))
            n += hold->get_stored().count(kind);
    return n;
}

Inventory aboard(const Ship& ship) {
    Inventory all = ship.inventory();
    for (const GridPos p : ship.placement_order())
        if (const auto* hold = dynamic_cast<const CargoHold*>(ship.building_anchored_at(p)))
            all.add(hold->get_stored().stacks());
    return all;
}

int most_aboard(const Ship& ship, ItemKind kind) {
    return (ship.inventory().slots() + cargo_fill(ship).slots) * stack_size(kind);
}

CargoFill cargo_fill(const Ship& ship) {
    CargoFill fill;
    bool all_full = true;
    for (const GridPos p : ship.placement_order())
        if (const auto* hold = dynamic_cast<const CargoHold*>(ship.building_anchored_at(p))) {
            const Inventory& stored = hold->get_stored();
            fill.held += stored.total();
            fill.slots_used += stored.slots_used();
            fill.slots += stored.slots();
            all_full = all_full && stored.full();
        }
    fill.full = fill.slots > 0 && all_full;
    return fill;
}

namespace {

// Every engine charged (and at least one): ready to jump.
bool engines_ready(const Ship& ship) {
    const std::vector<const Thruster*> thrusters = ship.thrusters();
    return !thrusters.empty() &&
           std::all_of(thrusters.begin(), thrusters.end(), [](const Thruster* t) { return t->charged(); });
}

}  // namespace

World::World(std::uint64_t map_seed) : map(StarMap::generate(map_seed)) {
    // The first quotas, fitted to what the map holds.
    fleet.get_progress().set_supply(map.total_left());
}

World World::tutorial_game() {
    World world(kTutorialMapSeed);
    world.tutorial.emplace();
    world.tutorial->begin(world);
    return world;
}

void World::update_tutorial(const std::vector<Event>& happened) {
    if (!tutorial)
        return;
    for (int ended = tutorial->update(*this, happened); ended > 0; --ended)
        events.push({.kind = EventKind::TutorialStepDone});
}

void World::check_tutorial() {
    update_tutorial({});
}

void World::signal_tutorial(TutorialSignal signal) {
    if (!tutorial)
        return;
    tutorial->signal(signal);
    update_tutorial({});
}

void World::skip_tutorial_step() {
    if (tutorial)
        tutorial->skip_step(*this);
}

void World::dismiss_tutorial_hint() {
    if (tutorial)
        tutorial->dismiss_hint();
}

void World::tutorial_jump_failed(JumpResult result) {
    if (tutorial)
        tutorial->jump_failed(result);
}

void World::tutorial_build_failed(BuildResult result) {
    if (tutorial)
        tutorial->build_failed(result);
}

// How sector `i`'s reserves of raw resource `r` (a kRawResources index)
// stand on `map`: 2 while there are plenty, 1 once under a fifth of what it
// started with, 0 once run out (or never there).
namespace {
int reserves_band(const StarMap& map, int i, std::size_t r) {
    const int left = map.at(i).reserves[r];
    if (left <= 0)
        return 0;
    return left * 5 < map.started_with(i, kRawResources[r]) ? 1 : 2;
}
}  // namespace

void World::report_reserves() {
    const bool watching = reserves_seen.size() == static_cast<std::size_t>(map.size());
    if (!watching)
        reserves_seen.assign(static_cast<std::size_t>(map.size()), {});
    for (int i = 0; i < map.size(); ++i)
        for (std::size_t r = 0; r < std::size(kRawResources); ++r) {
            int& seen = reserves_seen[static_cast<std::size_t>(i)][r];
            const int now = reserves_band(map, i, r);
            if (watching && now < seen)
                events.push({.kind = now == 0 ? EventKind::ReservesGone : EventKind::ReservesLow,
                             .sector = i,
                             .item = kRawResources[r]});
            seen = now;
        }
}

void World::report_engines() {
    std::erase_if(ready_seen, [&](const std::pair<int, bool>& seen) { return !fleet.find(seen.first); });
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        const bool ready = engines_ready(s->ship);
        const auto seen = std::find_if(ready_seen.begin(), ready_seen.end(),
                                       [&](const std::pair<int, bool>& r) { return r.first == s->id; });
        if (seen == ready_seen.end()) {
            ready_seen.emplace_back(s->id, ready);
            continue;
        }
        if (ready && !seen->second)
            events.push({.kind = EventKind::ThrustersCharged, .ship = s->id, .sector = s->sector});
        seen->second = ready;
    }
}

void World::advance_tick() {
    ++current_tick;
    const std::size_t pushed = events.pushed();

    // Deliveries complete as the fleet ticks (its providers hand items
    // over).
    fleet.tick(current_tick, events, &map);
    report_engines();
    report_reserves();
    if (!fleet.find(player.ship))
        player = spawn_player(fleet, fleet.flagship().id);
    walk(player, fleet, walk_x, walk_y);
    if (current_tick % kPlanTicks == 0)
        carry_out_plans();

    arrive();
    run_routes();
    if (tutorial)
        update_tutorial(events.since(pushed));
}

void World::set_player(const Player& p) {
    player = fleet.find(p.ship) ? p : spawn_player(fleet, fleet.flagship().id);
}

void World::set_walk(int dx, int dy) {
    walk_x = std::clamp(dx, -1, 1);
    walk_y = std::clamp(dy, -1, 1);
}

bool World::player_reaches(int ship, GridPos min, GridSize size) const {
    return reaches(player, fleet, ship, min, size);
}

bool World::player_reaches_building(int ship, GridPos p) const {
    const FleetShip* s = fleet.find(ship);
    if (!s)
        return false;
    const std::optional<GridPos> anchor = s->ship.anchor_of(p);
    const Building* b = anchor ? s->ship.building_anchored_at(*anchor) : nullptr;
    if (!b)
        return false;
    return reaches(player, fleet, ship, *anchor, b->footprint());
}

Building* World::storage_in_reach(int ship, GridPos p) {
    FleetShip* s = fleet.find(ship);
    if (!s || !player_reaches_building(ship, p))
        return nullptr;
    const std::optional<GridPos> anchor = s->ship.anchor_of(p);
    Building* b = s->ship.building_anchored_at(*anchor);
    return dynamic_cast<Bridge*>(b) || dynamic_cast<CargoHold*>(b) ? b : nullptr;
}

bool World::carry_out_plans() {
    struct Job {
        std::int64_t distance;
        int ship;
        GridPos at;
        bool removal;
    };
    std::vector<Job> jobs;
    for (const GroupMember& m : fleet.group_view(player.ship)) {
        FleetShip& s = *fleet.find(m.id);
        s.plans.tidy(s.ship);
        if (s.plans.empty())
            continue;
        for (const int k : s.plans.get_marks()) {
            const GridPos at = Plans::cell_of(k);
            const Building* b = s.ship.building_anchored_at(at);
            if (const auto d = reach_distance(player, fleet, s.id, at, b->footprint()))
                jobs.push_back({*d, s.id, at, true});
        }
        for (const auto& [k, g] : s.plans.get_ghosts())
            if (const auto d = reach_distance(player, fleet, s.id, g.offset, footprint_of(g.kind, g.facing)))
                jobs.push_back({*d, s.id, g.offset, false});
    }
    // Nearest first; removals before ghosts as near, so they make way.
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.removal > b.removal;
    });
    Inventory& pack = fleet.get_pack().get_inventory();
    for (const Job& job : jobs) {
        FleetShip& s = *fleet.find(job.ship);
        if (job.removal) {
            const GridSize size = s.ship.building_anchored_at(job.at)->footprint();
            if (s.ship.remove_building(job.at) != BuildResult::Ok)
                continue;
            s.plans.unmark(s.ship, job.at);
            events.push({EventKind::MarkRemoved, s.id, s.sector, -1, job.at.x, job.at.y, size.w, size.h});
            return true;
        }
        const BlueprintBuilding ghost = *s.plans.ghost_at(job.at);
        Inventory& from = pack.count(ghost.kind) > 0 ? pack : s.ship.inventory();
        if (from.count(ghost.kind) <= 0)
            continue;
        if (s.ship.place_from(from, ghost.kind, ghost.offset, ghost.facing) != BuildResult::Ok)
            continue;
        s.plans.unplan(ghost.offset);
        apply_settings(s.ship, ghost.offset, ghost);
        const GridSize size = footprint_of(ghost.kind, ghost.facing);
        events.push({EventKind::GhostBuilt, s.id, s.sector, -1, ghost.offset.x, ghost.offset.y, size.w, size.h});
        return true;
    }
    return false;
}

Inventory* World::output_in_reach(int ship, GridPos p) {
    FleetShip* s = fleet.find(ship);
    if (!s || !player_reaches_building(ship, p))
        return nullptr;
    Building* b = s->ship.building_anchored_at(*s->ship.anchor_of(p));
    return dynamic_cast<Machine*>(b) || dynamic_cast<Collector*>(b) ? b->output_buffer() : nullptr;
}

int World::take_items(int ship, GridPos p, ItemKind kind, int count) {
    if (count <= 0)
        return 0;
    Inventory& pack = fleet.get_pack().get_inventory();
    if (Building* b = storage_in_reach(ship, p)) {
        const int n = std::min({count, b->storage()->count(kind), pack.room_for(kind)});
        for (int i = 0; i < n; ++i)
            b->unload(kind);
        pack.add(kind, n);
        return n;
    }
    Inventory* out = output_in_reach(ship, p);
    if (!out)
        return 0;
    const int n = std::min({count, out->count(kind), pack.room_for(kind)});
    out->take(kind, n);
    pack.add(kind, n);
    return n;
}

int World::put_items(int ship, GridPos p, ItemKind kind, int count) {
    Building* b = storage_in_reach(ship, p);
    Inventory& pack = fleet.get_pack().get_inventory();
    if (!b || count <= 0)
        return 0;
    int n = 0;
    if (auto* bridge = dynamic_cast<Bridge*>(b)) {
        n = std::min({count, pack.count(kind), bridge->get_inventory().room_for(kind)});
        bridge->get_inventory().add(kind, n);
    } else {
        for (; n < count && pack.count(kind) > n && b->accepts(kind); ++n)
            b->receive(kind);
    }
    pack.take(kind, n);
    return n;
}

void World::drain_sector(int sector, int left) {
    if (sector < 0 || sector >= map.size())
        return;
    for (int& r : map.at(sector).reserves)
        r = std::min(r, std::max(left, 0));
}

JumpResult World::can_jump(int ship, int sector) const {
    const FleetShip* s = fleet.find(ship);
    if (!s)
        return JumpResult::NoSuchShip;
    if (s->in_transit())
        return JumpResult::InTransit;
    if (fleet.docked(ship))
        return JumpResult::Docked;
    if (sector < 0 || sector >= map.size())
        return JumpResult::NoSuchSector;
    if (!map.linked(s->sector, sector))
        return JumpResult::NotLinked;
    const std::vector<const Thruster*> thrusters = s->ship.thrusters();
    if (thrusters.empty())
        return JumpResult::NoThrusters;
    if (!std::all_of(thrusters.begin(), thrusters.end(), [](const Thruster* t) { return t->charged(); }))
        return JumpResult::NotCharged;
    return JumpResult::Ok;
}

Tick loaded_travel_ticks(Tick base, int built) {
    const double factor = std::min(kMaxJumpTimeFactor, 1.0 + kJumpTimePerBuilding * std::max(0, built));
    return static_cast<Tick>(static_cast<double>(base) * factor);
}

Tick World::travel_ticks(int ship, int sector) const {
    const FleetShip* s = fleet.find(ship);
    if (!s || sector < 0 || sector >= map.size())
        return 0;
    return loaded_travel_ticks(map.travel_ticks(s->sector, sector), s->ship.built_count());
}

JumpResult World::jump(int ship, int sector) {
    const JumpResult result = can_jump(ship, sector);
    if (result != JumpResult::Ok)
        return result;
    FleetShip& s = *fleet.find(ship);
    s.ship.burn_thrusters();
    s.transit = Transit{.from = s.sector,
                        .to = sector,
                        .departed = current_tick,
                        .arrives = current_tick + travel_ticks(ship, sector)};
    events.push({.kind = EventKind::Jumped, .ship = ship, .sector = sector});
    return JumpResult::Ok;
}

void World::arrive() {
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        if (!s->transit || s->transit->arrives > current_tick)
            continue;
        s->sector = s->transit->to;
        s->transit.reset();
        map.visit(s->sector);
        events.push({.kind = EventKind::Arrived, .ship = s->id, .sector = s->sector});
    }
}

namespace {

Tick seconds_to_ticks(int seconds) { return static_cast<Tick>(seconds) * kTicksPerSecond; }

// The count a stop watching the cargo watches (see Route::last_count), or
// none: an Idle stop watches everything aboard, a Wait stop nothing.
std::optional<int> watched_count(const Ship& ship, const RouteStop& stop) {
    switch (stop.depart) {
    case Depart::Holds:
    case Depart::Emptied:
        return stop.item ? std::optional<int>(count_aboard(ship, *stop.item)) : std::nullopt;
    case Depart::Full:
    case Depart::Empty:
        return cargo_fill(ship).held;
    case Depart::Wait:
    case Depart::Idle:
        return std::nullopt;
    }
    return std::nullopt;
}

// Notes what ship `s` holds at tick `now`, at its route's stop `stop`: the
// count its condition watches, or (Idle) everything, and since when it's
// been so.
void watch_cargo(const FleetShip& s, const RouteStop& stop, Route& route, Tick now) {
    if (stop.depart == Depart::Idle) {
        Inventory held = aboard(s.ship);
        if (!route.last_aboard || *route.last_aboard != held) {
            route.last_aboard = std::move(held);
            route.unchanged_since = now;
        }
        return;
    }
    if (const std::optional<int> n = watched_count(s.ship, stop); n && *n != route.last_count) {
        route.last_count = *n;
        route.unchanged_since = now;
    }
}

// Whether ship `s`, at its route's stop `stop` (watched so far by
// watch_cargo), may leave at tick `now`.
bool may_leave(const FleetShip& s, const RouteStop& stop, const Route& route, Tick now) {
    const Tick there = now - *route.arrived;
    if (watches_cargo(stop.depart) && stop.limit && there >= seconds_to_ticks(*stop.limit))
        return true;
    switch (stop.depart) {
    case Depart::Wait:
        return there >= seconds_to_ticks(stop.seconds);
    case Depart::Holds:
        return stop.item && count_aboard(s.ship, *stop.item) >= stop.count;
    case Depart::Emptied:
        return stop.item && count_aboard(s.ship, *stop.item) <= stop.count;
    case Depart::Full:
        return cargo_fill(s.ship).full;
    case Depart::Empty:
        return cargo_fill(s.ship).held == 0;
    case Depart::Idle:
        return route.last_aboard && now - route.unchanged_since >= seconds_to_ticks(stop.seconds);
    }
    return true;
}

// Forgets what was seen at the stop: it's a new one, or a new visit.
void leave_stop(Route& route) {
    route.arrived.reset();
    route.undocked_since.reset();
    route.last_count = -1;
    route.last_aboard.reset();
    route.unchanged_since = 0;
}

}  // namespace

bool World::dock_for_route(const FleetShip& s, const RouteStop& stop) {
    const int other = *stop.dock_with;
    if (const Dock* d = fleet.dock_on(s.id, stop.port); d && d->on(other, stop.their_port))
        return true;
    // The stop's lanes, from this ship's side, as the dock's (this ship its
    // ship `a`).
    std::array<Lane, kDockLanes> lanes{};
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        const PortMode m = stop.lanes[i];
        lanes[i] = m == PortMode::Off ? Lane::Off : m == PortMode::Out ? Lane::AToB : Lane::BToA;
    }
    return fleet.dock(s.id, stop.port, other, stop.their_port, lanes) == FleetResult::Ok;
}

void World::run_routes() {
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        Route& route = s->route;
        if (!route.running || route.stops.size() < 2 || s->in_transit())
            continue;
        route.next = std::clamp(route.next, 0, static_cast<int>(route.stops.size()) - 1);
        const RouteStop& stop = route.stops[static_cast<std::size_t>(route.next)];
        if (s->sector == stop.sector) {
            // Docking first, if the stop says to: till then it waits.
            if (stop.dock_with && !dock_for_route(*s, stop)) {
                if (!route.undocked_since)
                    route.undocked_since = current_tick;
                continue;
            }
            route.undocked_since.reset();
            if (!route.arrived)
                route.arrived = current_tick;
            // Watching what it holds: to tell when it's idle, or stuck.
            watch_cargo(*s, stop, route, current_tick);
            if (!may_leave(*s, stop, route, current_tick))
                continue;
            route.next = (route.next + 1) % static_cast<int>(route.stops.size());
            leave_stop(route);
            fleet.undock(s->id);
            continue;  // off next tick
        }
        leave_stop(route);
        // Docked by hand on the way (or when the route was started): off.
        fleet.undock(s->id);
        if (const std::optional<int> hop = map.next_hop(s->sector, stop.sector);
            hop && can_jump(s->id, *hop) == JumpResult::Ok)
            jump(s->id, *hop);
    }
}

RouteResult World::set_route(int ship, std::vector<RouteStop> stops) {
    FleetShip* s = fleet.find(ship);
    if (!s)
        return RouteResult::NoSuchShip;
    if (stops.size() > static_cast<std::size_t>(kMaxRouteStops))
        return RouteResult::TooManyStops;
    for (std::size_t i = 0; i < stops.size(); ++i) {
        const RouteStop& stop = stops[i];
        if (stop.sector < 0 || stop.sector >= map.size())
            return RouteResult::NoSuchSector;
        if (counts_item(stop.depart) && !stop.item)
            return RouteResult::NoItem;
        if (stops.size() > 1 && stop.sector == stops[(i + 1) % stops.size()].sector)
            return RouteResult::SameSectorTwice;
        if (stop.dock_with && (*stop.dock_with == ship || !fleet.find(*stop.dock_with)))
            return RouteResult::BadDock;
    }
    for (RouteStop& stop : stops) {
        stop.count = std::max(0, stop.count);
        stop.seconds = std::max(0, stop.seconds);
        if (stop.limit)
            stop.limit = std::max(0, *stop.limit);
    }
    // Running on if it was (and still can), at the same stop if it's still
    // there, still waiting if it's the same stop.
    Route& route = s->route;
    // Only the sector of the stop it was at matters: -1 with no stops (a
    // plain int, since GCC at -O1 thinks an optional here may be unset).
    const int was = route.stops.empty() ? -1
                                        : route.stops[static_cast<std::size_t>(std::clamp(
                                              route.next, 0, static_cast<int>(route.stops.size()) - 1))].sector;
    route.stops = std::move(stops);
    route.running = route.running && route.stops.size() >= 2;
    route.next = route.stops.empty() ? 0 : std::clamp(route.next, 0, static_cast<int>(route.stops.size()) - 1);
    if (was < 0 || route.stops.empty() || route.stops[static_cast<std::size_t>(route.next)].sector != was)
        leave_stop(route);
    else {
        // The condition may have changed: watch it afresh.
        route.last_count = -1;
        route.last_aboard.reset();
    }
    return RouteResult::Ok;
}

std::vector<ItemStack> World::copy_cost(int source) const {
    const FleetShip* s = fleet.find(source);
    if (!s || !s->ship.get_layout())
        return {};
    return s->ship.get_layout()->cost;
}

FleetResult World::can_copy_ship(int from, int source) const {
    const FleetShip* s = fleet.find(source);
    if (!s || !s->ship.get_layout() || !fleet.find(from))
        return FleetResult::NoSuchShip;
    return fleet.can_launch(from, *s->ship.get_layout());
}

FleetResult World::copy_ship(int from, int source, bool with_route, int* launched, std::optional<LaunchSpot> at) {
    const FleetResult can = can_copy_ship(from, source);
    if (can != FleetResult::Ok)
        return can;
    const FleetShip& original = *fleet.find(source);
    const std::optional<Blueprint> buildings = ::copy_ship(original.ship);
    const std::vector<RouteStop> stops = original.route.stops;
    int id = 0;
    const FleetResult result = fleet.launch(from, *original.ship.get_layout(), &id, at);
    if (result != FleetResult::Ok)
        return result;
    FleetShip& copy = *fleet.find(id);
    if (buildings) {
        // The same layout, empty: every piece fits, as a ghost.
        const PastePlan planned = paste_ghosts(copy.ship, copy.plans, *buildings, *buildings->at);
        assert(planned.blocked == 0 && "a ship's copy didn't fit its own layout");
        (void)planned;
    }
    if (with_route && !stops.empty())
        set_route(id, stops);
    if (launched)
        *launched = id;
    return FleetResult::Ok;
}

RouteResult World::copy_route(int from, int to) {
    const FleetShip* s = fleet.find(from);
    if (!s || !fleet.find(to))
        return RouteResult::NoSuchShip;
    return set_route(to, s->route.stops);
}

bool World::run_route(int ship, bool on) {
    FleetShip* s = fleet.find(ship);
    if (!s || (on && s->route.stops.size() < 2))
        return false;
    s->route.running = on;
    leave_stop(s->route);
    return true;
}

bool World::go_to_stop(int ship, int stop) {
    FleetShip* s = fleet.find(ship);
    if (!s || stop < 0 || stop >= static_cast<int>(s->route.stops.size()))
        return false;
    Route& route = s->route;
    // Leaving the stop it's docked at for another: off.
    if (route.running && stop != route.next && (route.arrived || route.undocked_since))
        fleet.undock(s->id);
    route.next = stop;
    leave_stop(route);
    return true;
}

std::optional<int> World::route_progress(int ship) const {
    const FleetShip* s = fleet.find(ship);
    if (!s || !s->route.running || !s->route.arrived || s->route.stops.empty())
        return std::nullopt;
    const RouteStop& stop = s->route.stops[static_cast<std::size_t>(
        std::clamp(s->route.next, 0, static_cast<int>(s->route.stops.size()) - 1))];
    const auto seconds_left = [](Tick waited, Tick wait) {
        return waited >= wait ? 0 : static_cast<int>((wait - waited + kTicksPerSecond - 1) / kTicksPerSecond);
    };
    if (stop.depart == Depart::Wait)
        return seconds_left(current_tick - *s->route.arrived, seconds_to_ticks(stop.seconds));
    if (stop.depart == Depart::Idle)
        return seconds_left(s->route.last_aboard ? current_tick - s->route.unchanged_since : 0,
                            seconds_to_ticks(stop.seconds));
    return watched_count(s->ship, stop).value_or(0);
}

std::optional<RouteStall> World::route_stall(int ship) const {
    const FleetShip* s = fleet.find(ship);
    if (!s || !s->route.running || (!s->route.arrived && !s->route.undocked_since) || s->route.stops.empty() ||
        s->in_transit())
        return std::nullopt;
    const RouteStop& stop = s->route.stops[static_cast<std::size_t>(
        std::clamp(s->route.next, 0, static_cast<int>(s->route.stops.size()) - 1))];
    if (s->sector == stop.sector && s->route.undocked_since &&
        current_tick - *s->route.undocked_since >= kRouteDockStallTicks)
        return RouteStall::CantDock;
    if (stop.depart == Depart::Wait || stop.depart == Depart::Idle || stop.limit || s->sector != stop.sector ||
        !s->route.arrived)
        return std::nullopt;
    if (stop.depart == Depart::Full && cargo_fill(s->ship).slots == 0)
        return RouteStall::NoHolds;
    if (s->route.last_count < 0)
        return std::nullopt;
    const Tick still = current_tick - s->route.unchanged_since;
    // Waiting to fill up with an ore this sector has none left of: nothing
    // more will come (once what the collectors hold has come aboard).
    if (stop.depart == Depart::Holds) {
        const std::optional<int> r = raw_resource_index(*stop.item);
        if (r && map.at(stop.sector).reserves[static_cast<std::size_t>(*r)] <= 0 && still >= 5 * kTicksPerSecond)
            return RouteStall::FieldRunOut;
    }
    if (still >= kRouteStallTicks)
        return RouteStall::NoProgress;
    return std::nullopt;
}
