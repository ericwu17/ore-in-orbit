// world.cpp — the simulation step, and travel between sectors (see
// world.h).
#include "sim/world.h"

#include <algorithm>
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

bool World::shown(int i) const {
    return revealed || map.known(i);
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

    // Deliveries complete as the fleet ticks (its providers hand items
    // over). Resources run out as they do (collectors gather from their sector's
    // reserves): what was left before, to tell.
    std::vector<std::pair<int, Reserves>> before;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        if (std::none_of(before.begin(), before.end(), [&](const auto& b) { return b.first == s->sector; }))
            before.emplace_back(s->sector, map.at(s->sector).reserves);
    fleet.tick(current_tick, events, &map);
    for (const auto& [sector, was] : before)
        for (int r = 0; r < kRawResourceCount; ++r) {
            const auto i = static_cast<std::size_t>(r);
            if (was[i] > 0 && map.at(sector).reserves[i] == 0)
                events.push({.kind = EventKind::ResourceRunOut, .sector = sector, .item = kRawResources[r]});
        }
    report_engines();

    arrive();
    run_routes();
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

JumpResult World::jump(int ship, int sector) {
    const JumpResult result = can_jump(ship, sector);
    if (result != JumpResult::Ok)
        return result;
    FleetShip& s = *fleet.find(ship);
    s.ship.burn_thrusters();
    s.transit = Transit{.from = s.sector,
                        .to = sector,
                        .departed = current_tick,
                        .arrives = current_tick + map.travel_ticks(s.sector, sector)};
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

// Whether ship `s`, at its route's stop `stop` since `since`, may leave.
bool may_leave(const FleetShip& s, const RouteStop& stop, Tick since, Tick now) {
    switch (stop.depart) {
    case Depart::Wait:
        return now - since >= static_cast<Tick>(stop.seconds) * kTicksPerSecond;
    case Depart::Holds:
        return stop.item && count_aboard(s.ship, *stop.item) >= stop.count;
    case Depart::Emptied:
        return stop.item && count_aboard(s.ship, *stop.item) <= stop.count;
    }
    return true;
}

}  // namespace

void World::run_routes() {
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        Route& route = s->route;
        if (!route.running || route.stops.size() < 2 || s->in_transit())
            continue;
        route.next = std::clamp(route.next, 0, static_cast<int>(route.stops.size()) - 1);
        const RouteStop& stop = route.stops[static_cast<std::size_t>(route.next)];
        if (s->sector == stop.sector) {
            if (!route.arrived)
                route.arrived = current_tick;
            if (!may_leave(*s, stop, *route.arrived, current_tick))
                continue;
            route.next = (route.next + 1) % static_cast<int>(route.stops.size());
            route.arrived.reset();
            continue;  // off next tick
        }
        route.arrived.reset();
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
        if (stop.sector < 0 || stop.sector >= map.size() || !shown(stop.sector))
            return RouteResult::NoSuchSector;
        if (stop.depart != Depart::Wait && !stop.item)
            return RouteResult::NoItem;
        if (stops.size() > 1 && stop.sector == stops[(i + 1) % stops.size()].sector)
            return RouteResult::SameSectorTwice;
    }
    for (RouteStop& stop : stops) {
        stop.count = std::max(0, stop.count);
        stop.seconds = std::max(0, stop.seconds);
    }
    // Running on if it was (and still can), at the same stop if it's still
    // there, still waiting if it's the same stop.
    Route& route = s->route;
    const std::optional<RouteStop> was =
        route.stops.empty() ? std::nullopt
                            : std::optional<RouteStop>(route.stops[static_cast<std::size_t>(
                                  std::clamp(route.next, 0, static_cast<int>(route.stops.size()) - 1))]);
    route.stops = std::move(stops);
    route.running = route.running && route.stops.size() >= 2;
    route.next = route.stops.empty() ? 0 : std::clamp(route.next, 0, static_cast<int>(route.stops.size()) - 1);
    if (!was || route.stops.empty() || route.stops[static_cast<std::size_t>(route.next)].sector != was->sector)
        route.arrived.reset();
    return RouteResult::Ok;
}

bool World::run_route(int ship, bool on) {
    FleetShip* s = fleet.find(ship);
    if (!s || (on && s->route.stops.size() < 2))
        return false;
    s->route.running = on;
    s->route.arrived.reset();
    return true;
}

std::optional<int> World::route_progress(int ship) const {
    const FleetShip* s = fleet.find(ship);
    if (!s || !s->route.running || !s->route.arrived || s->route.stops.empty())
        return std::nullopt;
    const RouteStop& stop = s->route.stops[static_cast<std::size_t>(
        std::clamp(s->route.next, 0, static_cast<int>(s->route.stops.size()) - 1))];
    if (stop.depart == Depart::Wait) {
        const Tick waited = current_tick - *s->route.arrived;
        const Tick wait = static_cast<Tick>(stop.seconds) * kTicksPerSecond;
        return waited >= wait ? 0 : static_cast<int>((wait - waited + kTicksPerSecond - 1) / kTicksPerSecond);
    }
    return stop.item ? count_aboard(s->ship, *stop.item) : 0;
}
