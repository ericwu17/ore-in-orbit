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
    case JumpResult::EngineOffline:   return "An ion thruster is knocked offline: wait for it to mend";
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

// Every engine charged and online (and at least one): ready to jump.
bool engines_ready(const Ship& ship) {
    const std::vector<const Thruster*> thrusters = ship.thrusters();
    return !thrusters.empty() && std::all_of(thrusters.begin(), thrusters.end(), [](const Thruster* t) {
        return !t->offline() && t->charged();
    });
}

}  // namespace

World::World(std::uint64_t map_seed) : map(StarMap::generate(map_seed)), rng{map_seed ^ 0x5EC7012ull} {
    // The first quotas, fitted to what the map holds.
    fleet.get_progress().set_supply(map.total_left());
}

bool World::shown(int i) const {
    return revealed || map.known(i);
}

std::vector<FleetShip*> World::ships_in(int sector) {
    std::vector<FleetShip*> here;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        if (!s->in_transit() && s->sector == sector)
            here.push_back(s.get());
    return here;
}

void World::fight() {
    // A fight wherever a ship meets an enemy.
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        if (s->in_transit())
            continue;
        const Sector& sector = map.at(s->sector);
        if (sector.enemy && !engagement_in(s->sector)) {
            engagements.push_back(make_engagement(s->sector, *sector.enemy, rng));
            events.push({.kind = EventKind::EnemyEngaged, .ship = s->id, .sector = s->sector});
        }
    }
    std::vector<Salvage> beaten;
    std::erase_if(engagements, [&](Engagement& e) {
        const std::vector<FleetShip*> here = ships_in(e.sector);
        if (here.empty())
            return true;  // left behind: the enemy waits as it was found
        const Sector& sector = map.at(e.sector);
        std::optional<Salvage> salvage =
            combat_tick(e, here, sector.threat, fleet.get_progress(), rng, current_tick, events);
        if (!salvage)
            return false;
        beaten.push_back(std::move(*salvage));
        return true;
    });
    for (Salvage& s : beaten)
        collect(std::move(s));

    std::vector<std::pair<int, int>> lost;  // (ship, sector)
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        if (s->ship.bridge_destroyed())
            lost.emplace_back(s->id, s->sector);
    for (const auto& [id, sector] : lost) {
        fleet.remove(id);
        events.push({.kind = fleet_lost() ? EventKind::FleetLost : EventKind::ShipLost, .ship = id, .sector = sector});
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

void World::stand_down(FleetShip& s) {
    for (const GridPos p : s.ship.placement_order())
        if (auto* w = dynamic_cast<Weapon*>(s.ship.building_anchored_at(p)))
            w->discharge();
    s.target.reset();
}

void World::collect(Salvage salvage) {
    Sector& sector = map.at(salvage.sector);
    sector.enemy.reset();
    sector.beaten = true;
    for (FleetShip* s : ships_in(salvage.sector))
        stand_down(*s);
    if (FleetShip* s = fleet.find(salvage.ship))
        s->ship.inventory().add(salvage.items);
    events.push({.kind = EventKind::EnemyBeaten, .ship = salvage.ship, .sector = salvage.sector});
    for (const ItemStack& item : salvage.items)
        if (fleet.get_progress().add_found(item.kind))
            salvage.found.push_back(item.kind);
    salvaged.push_back(std::move(salvage));
}

void World::advance_tick() {
    if (fleet_lost())
        return;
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
    fight();
    run_routes();
    if (current_tick % kTicksPerSecond == 0) {
        for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
            if (s->in_transit() || !engagement_in(s->sector))
                s->ship.repair_all(kRepairPercent);
    }
}

const Engagement* World::engagement_in(int sector) const {
    for (const Engagement& e : engagements)
        if (e.sector == sector)
            return &e;
    return nullptr;
}

bool World::set_target(int ship, std::optional<GridPos> cell) {
    FleetShip* s = fleet.find(ship);
    if (!s || s->in_transit())
        return false;
    const Engagement* e = engagement_in(s->sector);
    if (!e)
        return false;
    if (!cell) {
        s->target.reset();
        return true;
    }
    const std::optional<GridPos> anchor = e->ship.anchor_of(*cell);
    if (!anchor)
        return false;
    s->target = anchor;
    return true;
}

std::vector<Salvage> World::take_salvage() {
    std::vector<Salvage> taken;
    taken.swap(salvaged);
    return taken;
}

bool World::spawn_enemy(int ship, EnemyClass enemy) {
    FleetShip* s = fleet.find(ship);
    if (!s || s->in_transit())
        return false;
    std::erase_if(engagements, [&](const Engagement& e) { return e.sector == s->sector; });
    for (FleetShip* here : ships_in(s->sector))
        stand_down(*here);
    Sector& sector = map.at(s->sector);
    sector.enemy = enemy;
    sector.beaten = false;
    return true;
}

bool World::defeat_enemy(int ship) {
    const FleetShip* s = fleet.find(ship);
    if (!s || s->in_transit())
        return false;
    for (Engagement& e : engagements)
        if (e.sector == s->sector) {
            Bridge& bridge = e.ship.get_bridge();
            bridge.take_damage(bridge.get_hp());
            return true;
        }
    return false;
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
    if (std::any_of(thrusters.begin(), thrusters.end(), [](const Thruster* t) { return t->offline(); }))
        return JumpResult::EngineOffline;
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
    stand_down(s);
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
        if (!route.running || route.stops.size() < 2 || s->in_transit() || engagement_in(s->sector))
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
