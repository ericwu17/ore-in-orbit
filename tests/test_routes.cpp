// test_routes.cpp — headless tests for ore geography and freight: sectors'
// fields (rich deposits gathered faster), travel taking time (ships in
// transit gather and trade nothing), the shortest way between sectors,
// and ships running freight routes on their own; saving and loading all of
// it.
#include "persistence/save_file.h"
#include "sim/blueprint.h"
#include "sim/building.h"
#include "sim/fleet.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <deque>
#include <sstream>
#include <string>
#include <vector>

namespace {

// Room on the starting hull, away from the bridge, for 2x2 buildings.
const GridPos kCollectorA = layout_to_grid(starter_layout(), {2, 14});

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
}

// Runs until ship `id`'s jump is over (at most `limit` ticks).
void land(World& world, int id, Tick limit = 10'000) {
    for (Tick t = 0; t < limit && world.get_fleet().find(id)->in_transit(); ++t)
        world.advance_tick();
    assert(!world.get_fleet().find(id)->in_transit());
}

RouteStop wait_at(int sector, int seconds) {
    RouteStop stop;
    stop.sector = sector;
    stop.depart = Depart::Wait;
    stop.seconds = seconds;
    return stop;
}

RouteStop until(int sector, Depart depart, ItemKind item, int count) {
    RouteStop stop;
    stop.sector = sector;
    stop.depart = depart;
    stop.item = item;
    stop.count = count;
    return stop;
}

// Fewest jumps from `from` to every sector.
std::vector<int> hops_from(const StarMap& map, int from) {
    std::vector<int> hops(static_cast<std::size_t>(map.size()), -1);
    hops[static_cast<std::size_t>(from)] = 0;
    for (std::deque<int> queue{from}; !queue.empty(); queue.pop_front())
        for (const int j : map.at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    return hops;
}

// A collector aimed at its sector's field gathers kFieldBonus% faster;
// at anything else there, at the usual pace.
void test_field_bonus() {
    World world;
    FleetShip& flagship = world.get_fleet().flagship();
    const int next_door = world.get_map().at(0).neighbors.front();
    const ItemKind field = *world.get_map().at(next_door).field;
    flagship.sector = next_door;
    Ship& ship = flagship.ship;
    ship.stock().add(ItemKind::AsteroidCollector);
    assert(ship.place(ItemKind::AsteroidCollector, kCollectorA) == BuildResult::Ok);
    const auto* collector = dynamic_cast<const Collector*>(ship.building_at(kCollectorA));
    const double base = static_cast<double>(kTicksPerSecond) / static_cast<double>(collector->get_spec().interval);
    if (field != ItemKind::IridiumOre) {
        assert(ship.set_collector_target(kCollectorA, field));
        run(world, 1);
        assert(collector->rate_per_second() == base * (100 + kFieldBonus) / 100.0);
    }
    // Home has no field: the usual pace.
    flagship.sector = 0;
    assert(ship.set_collector_target(kCollectorA, ItemKind::IronOre));
    run(world, 1);
    assert(collector->rate_per_second() == base);
}

// The way between sectors: a neighbor one jump nearer, every time.
void test_next_hop() {
    const StarMap map = StarMap::generate(3);
    assert(!map.next_hop(0, 0));
    assert(!map.next_hop(0, map.size()));
    for (int from = 0; from < map.size(); ++from) {
        const std::vector<int> hops = hops_from(map, from);
        for (int to = 0; to < map.size(); ++to) {
            if (to == from)
                continue;
            const std::vector<int> back = hops_from(map, to);
            const std::optional<int> hop = map.next_hop(from, to);
            assert(hop && map.linked(from, *hop));
            assert(back[static_cast<std::size_t>(*hop)] == back[static_cast<std::size_t>(from)] - 1);
            (void)hops;
        }
    }
    // Further apart, longer to get there; never under the least.
    for (int i = 0; i < map.size(); ++i)
        for (const int j : map.at(i).neighbors)
            assert(map.travel_ticks(i, j) >= kMinTravelTicks && map.travel_ticks(i, j) == map.travel_ticks(j, i));
}

// In transit a ship gathers nothing, trades with no other ship and makes
// no deliveries; its machines and its own belts still run.
void test_in_transit() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int id = fleet.flagship().id;
    Ship& ship = fleet.flagship().ship;
    ship.stock().add(starter_layout().cost);
    int other = 0;
    assert(fleet.launch(id, starter_layout(), &other) == FleetResult::Ok);
    // Docked, it can't jump.
    assert(world.can_jump(id, world.get_map().at(0).neighbors.front()) == JumpResult::Docked);
    assert(fleet.undock(other));
    ship.stock().add(ItemKind::AsteroidCollector);
    assert(ship.place(ItemKind::AsteroidCollector, kCollectorA) == BuildResult::Ok);
    assert(ship.set_collector_target(kCollectorA, ItemKind::IronOre));
    const auto* collector = dynamic_cast<const Collector*>(ship.building_at(kCollectorA));

    const int next_door = world.get_map().at(0).neighbors.front();
    assert(world.jump(id, next_door) == JumpResult::Ok);
    const int iron = world.get_map().at(0).left(ItemKind::IronOre);
    const int caught = collector->stored();
    run(world, collector->get_spec().interval * 3);
    assert(fleet.flagship().in_transit());
    assert(collector->stored() == caught && world.get_map().at(0).left(ItemKind::IronOre) == iron);
    assert(fleet.can_dock(id, other) == FleetResult::InTransit);
    assert(fleet.can_dock(other, id) == FleetResult::InTransit);
    assert(fleet.can_launch(id, starter_layout()) == FleetResult::InTransit);

    // Told when it set out and when it came out.
    land(world, id);
    const std::vector<Event> events = world.take_events();
    const auto told = [&](EventKind kind) {
        return std::count_if(events.begin(), events.end(), [&](const Event& e) {
            return e.kind == kind && e.ship == id && e.sector == next_door;
        });
    };
    assert(told(EventKind::Jumped) == 1 && told(EventKind::Arrived) == 1);
    // There, it gathers again.
    run(world, collector->get_spec().interval * 3);
    assert(collector->stored() > caught || collector->is_exhausted());
}

// What a route will take, and what it won't.
void test_set_route() {
    World world;
    const int id = world.get_fleet().flagship().id;
    const StarMap& map = world.get_map();
    const int next_door = map.at(0).neighbors.front();
    const int unknown = map.size();  // off the map

    assert(world.set_route(99, {}) == RouteResult::NoSuchShip);
    assert(world.set_route(id, {wait_at(0, 5), wait_at(unknown, 5)}) == RouteResult::NoSuchSector);
    assert(world.set_route(id, {wait_at(0, 5), wait_at(0, 5)}) == RouteResult::SameSectorTwice);
    RouteStop counting = wait_at(next_door, 0);
    counting.depart = Depart::Holds;
    assert(world.set_route(id, {wait_at(0, 5), counting}) == RouteResult::NoItem);
    std::vector<RouteStop> many;
    for (int i = 0; i <= kMaxRouteStops; ++i)
        many.push_back(wait_at(i % 2 == 0 ? 0 : next_door, 5));
    assert(world.set_route(id, many) == RouteResult::TooManyStops);
    assert(world.get_fleet().flagship().route.stops.empty());

    // One stop is a route, but not one to run.
    assert(world.set_route(id, {wait_at(next_door, 5)}) == RouteResult::Ok);
    assert(!world.run_route(id, true));
    assert(world.set_route(id, {wait_at(0, 5), wait_at(next_door, 5)}) == RouteResult::Ok);
    assert(world.run_route(id, true) && world.get_fleet().flagship().route.running);
    // Changed while running, it goes on running.
    assert(world.set_route(id, {wait_at(0, 7), wait_at(next_door, 5)}) == RouteResult::Ok);
    assert(world.get_fleet().flagship().route.running);
    // Down to one stop, it stops.
    assert(world.set_route(id, {wait_at(0, 7)}) == RouteResult::Ok);
    assert(!world.get_fleet().flagship().route.running);
    assert(world.set_route(id, {}) == RouteResult::Ok);
    assert(world.get_fleet().flagship().route.stops.empty());
}

// A ship on a route shuttles between its stops on its own: it waits out
// each stop, then jumps as soon as its thrusters are charged, on the fuel
// in its bridge.
void test_shuttle() {
    World world;
    const int id = world.get_fleet().flagship().id;
    Ship& ship = world.flagship();
    ship.inventory().add(ItemKind::FuelCell, 200);
    const int next_door = world.get_map().at(0).neighbors.front();
    assert(world.set_route(id, {wait_at(0, 2), wait_at(next_door, 2)}) == RouteResult::Ok);
    assert(world.run_route(id, true));

    // Waiting at home, its first stop.
    run(world, kTicksPerSecond);
    assert(!world.get_fleet().flagship().in_transit());
    assert(world.route_progress(id) && *world.route_progress(id) >= 1);
    run(world, kTicksPerSecond + 2);
    assert(world.get_fleet().flagship().in_transit());
    assert(world.get_fleet().flagship().transit->to == next_door);

    (void)world.take_events();
    const Tick round_trip = 2 * world.get_map().travel_ticks(0, next_door) + 4 * kTicksPerSecond;
    run(world, round_trip * 3);
    const std::vector<Event> events = world.take_events();
    const auto arrivals = [&](int sector) {
        return std::count_if(events.begin(), events.end(), [&](const Event& e) {
            return e.kind == EventKind::Arrived && e.ship == id && e.sector == sector;
        });
    };
    assert(arrivals(next_door) >= 2 && arrivals(0) >= 2);

    // Stopped, it stays where it is.
    land(world, id);
    assert(world.run_route(id, false));
    const int at = world.get_fleet().flagship().sector;
    run(world, round_trip);
    assert(!world.get_fleet().flagship().in_transit() && world.get_fleet().flagship().sector == at);
}

// A stop counting cargo holds the ship there until it has it (or is rid
// of it); the bridge and cargo holds both count.
void test_cargo_conditions() {
    World world;
    const int id = world.get_fleet().flagship().id;
    Ship& ship = world.flagship();
    ship.inventory().add(ItemKind::FuelCell, 200);
    const int next_door = world.get_map().at(0).neighbors.front();
    ship.inventory().take(ItemKind::IronPlate, ship.inventory().count(ItemKind::IronPlate));
    assert(world.set_route(id, {until(0, Depart::Holds, ItemKind::IronPlate, 50),
                                until(next_door, Depart::Emptied, ItemKind::IronPlate, 0)}) == RouteResult::Ok);
    assert(world.run_route(id, true));
    run(world, 5 * kTicksPerSecond);
    assert(!world.get_fleet().flagship().in_transit());
    assert(world.route_progress(id) == 0);

    ship.inventory().add(ItemKind::IronPlate, 30);
    ship.stock().add(ItemKind::CargoHold);
    assert(ship.place(ItemKind::CargoHold, kCollectorA) == BuildResult::Ok);
    auto* hold = dynamic_cast<CargoHold*>(ship.building_anchored_at(kCollectorA));
    for (int i = 0; i < 20; ++i)
        hold->receive(ItemKind::IronPlate);
    assert(count_aboard(ship, ItemKind::IronPlate) == 50);
    run(world, 2);
    assert(world.get_fleet().flagship().in_transit());
    land(world, id);
    assert(world.get_fleet().flagship().sector == next_door);

    // Holding them still, it waits there till they're gone.
    run(world, 5 * kTicksPerSecond);
    assert(!world.get_fleet().flagship().in_transit());
    assert(world.route_progress(id) == 50);
    ship.inventory().take(ItemKind::IronPlate, 30);
    for (int i = 0; i < 20; ++i)
        hold->unload(ItemKind::IronPlate);
    run(world, 2);
    assert(world.get_fleet().flagship().in_transit());
}

// A stop more than a jump away is reached jump by jump, through the
// sectors between.
void test_multi_hop() {
    World world;
    const StarMap& map = world.get_map();
    const std::vector<int> hops = hops_from(map, 0);
    int far = -1;
    for (int i = 1; i < map.size() && far < 0; ++i)
        if (hops[static_cast<std::size_t>(i)] == 2)
            far = i;
    assert(far > 0);
    const int id = world.get_fleet().flagship().id;
    world.flagship().inventory().add(ItemKind::FuelCell, 200);
    assert(world.set_route(id, {wait_at(0, 0), wait_at(far, 60)}) == RouteResult::Ok);
    assert(world.run_route(id, true));
    (void)world.take_events();
    run(world, 4 * kMinTravelTicks * 10);
    const std::vector<Event> events = world.take_events();
    std::vector<int> arrived;
    for (const Event& e : events)
        if (e.kind == EventKind::Arrived && e.ship == id)
            arrived.push_back(e.sector);
    assert(arrived.size() >= 2);
    assert(map.linked(0, arrived[0]) && map.linked(arrived[0], far) && arrived[1] == far);
}

// Fields, a ship in transit and a route all come back from a save as they
// were.
void test_save_round_trip() {
    World world;
    const int id = world.get_fleet().flagship().id;
    world.flagship().inventory().add(ItemKind::FuelCell, 200);
    const int next_door = world.get_map().at(0).neighbors.front();
    assert(world.set_route(id, {wait_at(0, 1), until(next_door, Depart::Holds, ItemKind::Gear, 40)}) ==
           RouteResult::Ok);
    assert(world.run_route(id, true));
    run(world, kTicksPerSecond + 5);
    assert(world.get_fleet().flagship().in_transit());

    std::ostringstream out;
    write_save(out, "Routes", 1'700'000'000, world);
    std::istringstream in(out.str());
    std::string error;
    std::optional<LoadedSave> loaded = read_save(in, error);
    assert(loaded);
    const World& back = loaded->world;
    for (int i = 0; i < world.get_map().size(); ++i)
        assert(back.get_map().at(i).field == world.get_map().at(i).field);
    const FleetShip& a = world.get_fleet().flagship();
    const FleetShip& b = back.get_fleet().flagship();
    assert(b.transit && b.transit->from == a.transit->from && b.transit->to == a.transit->to &&
           b.transit->departed == a.transit->departed && b.transit->arrives == a.transit->arrives);
    assert(b.route.stops == a.route.stops && b.route.running && b.route.next == a.route.next);

    // And it goes on: it arrives when the original would.
    World& resumed = loaded->world;
    land(resumed, id);
    land(world, id);
    assert(resumed.get_tick() == world.get_tick());
    assert(resumed.get_fleet().flagship().sector == next_door);
}

}  // namespace

// The more a ship has built aboard, the longer its jumps take (up to a
// cap): a lean ship jumps at the map's pace.
void test_loaded_jump_time() {
    assert(loaded_travel_ticks(1000, 0) == 1000);
    assert(loaded_travel_ticks(1000, 100) == 1500);
    assert(loaded_travel_ticks(1000, 100'000) == static_cast<Tick>(1000 * kMaxJumpTimeFactor));

    World world;
    const int id = world.get_fleet().flagship().id;
    Ship& ship = world.flagship();
    const int next_door = world.get_map().at(0).neighbors.front();
    const Tick base = world.get_map().travel_ticks(0, next_door);
    const int built = ship.built_count();
    assert(world.travel_ticks(id, next_door) == loaded_travel_ticks(base, built));
    ship.stock().add(ItemKind::CargoHold);
    assert(ship.place(ItemKind::CargoHold, kCollectorA) == BuildResult::Ok);
    assert(ship.built_count() == built + 1);
    assert(world.travel_ticks(id, next_door) > loaded_travel_ticks(base, built) || base < 200);

    // The jump takes that long.
    const Tick expected = world.travel_ticks(id, next_door);
    assert(world.jump(id, next_door) == JumpResult::Ok);
    const Transit& t = *world.get_fleet().flagship().transit;
    assert(t.arrives - t.departed == expected);
}

// A route waiting to fill up with an ore its stop's sector has run out of
// is stuck, as is one whose count hasn't moved for a
// minute; it isn't, while the count moves.
void test_route_stall() {
    World world;
    const int id = world.get_fleet().flagship().id;
    Ship& ship = world.flagship();
    ship.inventory().add(ItemKind::FuelCell, 200);
    const int next_door = world.get_map().at(0).neighbors.front();
    ship.inventory().take(ItemKind::IronOre, ship.inventory().count(ItemKind::IronOre));
    assert(world.set_route(id, {until(0, Depart::Holds, ItemKind::IronOre, 500), wait_at(next_door, 2)}) ==
           RouteResult::Ok);
    assert(world.run_route(id, true));
    run(world, 10 * kTicksPerSecond);
    assert(!world.route_stall(id));  // home still has iron: just slow

    world.drain_sector(0, 0);
    run(world, 6 * kTicksPerSecond);
    assert(world.route_stall(id) == RouteStall::FieldRunOut);

    // Ore coming aboard another way: not stuck, until it stops again.
    ship.inventory().add(ItemKind::IronOre, 10);
    run(world, 2);
    assert(!world.route_stall(id));

    // A count that can move but doesn't: stuck after a minute.
    ship.inventory().take(ItemKind::IronPlate, ship.inventory().count(ItemKind::IronPlate));
    assert(world.set_route(id, {until(0, Depart::Holds, ItemKind::IronPlate, 50), wait_at(next_door, 2)}) ==
           RouteResult::Ok);
    run(world, kRouteStallTicks - kTicksPerSecond);
    assert(!world.route_stall(id));
    run(world, 2 * kTicksPerSecond);
    assert(world.route_stall(id) == RouteStall::NoProgress);

    // Stopped, it isn't stuck.
    assert(world.run_route(id, false));
    assert(!world.route_stall(id));
}

// A ship's cargo holds, emptied: one placed on the starting hull.
CargoHold& place_hold(Ship& ship) {
    ship.stock().add(ItemKind::CargoHold);
    assert(ship.place(ItemKind::CargoHold, kCollectorA) == BuildResult::Ok);
    return *dynamic_cast<CargoHold*>(ship.building_anchored_at(kCollectorA));
}

RouteStop when(int sector, Depart depart) {
    RouteStop stop;
    stop.sector = sector;
    stop.depart = depart;
    return stop;
}

// Leaving when the cargo holds are full (stuck with none aboard), when
// they're empty, or once nothing has come aboard or gone off for a while.
// The most a ship could ever hold of an item: every slot of its bridge and
// cargo holds full of it.
void test_most_aboard() {
    World world;
    Ship& ship = world.flagship();
    const int bridge = ship.inventory().slots() * stack_size(ItemKind::IronOre);
    assert(most_aboard(ship, ItemKind::IronOre) == bridge);
    const CargoHold& hold = place_hold(ship);
    assert(most_aboard(ship, ItemKind::IronOre) ==
           bridge + hold.get_stored().slots() * stack_size(ItemKind::IronOre));
    assert(most_aboard(ship, ItemKind::Steel) > most_aboard(ship, ItemKind::IronOre));
}

void test_more_conditions() {
    {
        World world;
        const int id = world.get_fleet().flagship().id;
        Ship& ship = world.flagship();
        ship.inventory().add(ItemKind::FuelCell, 200);
        const int next_door = world.get_map().at(0).neighbors.front();
        assert(world.set_route(id, {when(0, Depart::Full), wait_at(next_door, 2)}) == RouteResult::Ok);
        assert(world.run_route(id, true));
        run(world, 3 * kTicksPerSecond);
        assert(!world.get_fleet().flagship().in_transit());
        assert(world.route_stall(id) == RouteStall::NoHolds);

        CargoHold& hold = place_hold(ship);
        run(world, 2);
        assert(!world.route_stall(id) && !world.get_fleet().flagship().in_transit());
        assert(world.route_progress(id) == 0);
        // A full stack in every slot: one short isn't full.
        const int capacity = kCargoSlots * stack_size(ItemKind::IronOre);
        for (int i = 0; i < capacity - 1; ++i)
            hold.receive(ItemKind::IronOre);
        run(world, 2);
        assert(!world.get_fleet().flagship().in_transit());
        assert(world.route_progress(id) == capacity - 1);
        hold.receive(ItemKind::IronOre);
        run(world, 2);
        assert(world.get_fleet().flagship().in_transit());
    }
    {
        World world;
        const int id = world.get_fleet().flagship().id;
        Ship& ship = world.flagship();
        ship.inventory().add(ItemKind::FuelCell, 200);
        const int next_door = world.get_map().at(0).neighbors.front();
        CargoHold& hold = place_hold(ship);
        for (int i = 0; i < 5; ++i)
            hold.receive(ItemKind::Gear);
        // The bridge's own stock doesn't count: only the holds.
        assert(world.set_route(id, {when(0, Depart::Empty), wait_at(next_door, 2)}) == RouteResult::Ok);
        assert(world.run_route(id, true));
        run(world, 3 * kTicksPerSecond);
        assert(!world.get_fleet().flagship().in_transit());
        for (int i = 0; i < 5; ++i)
            hold.unload(ItemKind::Gear);
        run(world, 2);
        assert(world.get_fleet().flagship().in_transit());
    }
    {
        World world;
        const int id = world.get_fleet().flagship().id;
        Ship& ship = world.flagship();
        ship.inventory().add(ItemKind::FuelCell, 200);
        const int next_door = world.get_map().at(0).neighbors.front();
        RouteStop idle = when(0, Depart::Idle);
        idle.seconds = 3;
        assert(world.set_route(id, {idle, wait_at(next_door, 2)}) == RouteResult::Ok);
        assert(world.run_route(id, true));
        run(world, 2 * kTicksPerSecond + 1);
        assert(world.route_progress(id) == 1);
        // Something coming aboard starts the clock again.
        ship.inventory().add(ItemKind::Gear);
        run(world, 2 * kTicksPerSecond + 1);
        assert(!world.get_fleet().flagship().in_transit());
        assert(world.route_progress(id) == 1);
        run(world, kTicksPerSecond + 2);
        assert(world.get_fleet().flagship().in_transit());
    }
}

// A stop watching the cargo with a time limit leaves when it's up, met or
// not, and isn't stuck meanwhile.
void test_time_limit() {
    World world;
    const int id = world.get_fleet().flagship().id;
    Ship& ship = world.flagship();
    ship.inventory().add(ItemKind::FuelCell, 200);
    const int next_door = world.get_map().at(0).neighbors.front();
    world.drain_sector(0, 0);
    RouteStop fill = until(0, Depart::Holds, ItemKind::IronOre, 1'000'000);
    fill.limit = 8;
    assert(world.set_route(id, {fill, wait_at(next_door, 2)}) == RouteResult::Ok);
    assert(world.run_route(id, true));
    run(world, 7 * kTicksPerSecond);
    assert(!world.get_fleet().flagship().in_transit());
    assert(!world.route_stall(id));
    run(world, kTicksPerSecond + 2);
    assert(world.get_fleet().flagship().in_transit());
    assert(world.get_fleet().flagship().transit->to == next_door);
}

// Sent on to a stop, a ship on a running route heads there now, the route
// still running; a stopped route stays stopped, starting from that stop.
void test_go_to_stop() {
    World world;
    const int id = world.get_fleet().flagship().id;
    world.flagship().inventory().add(ItemKind::FuelCell, 200);
    const int next_door = world.get_map().at(0).neighbors.front();
    assert(world.set_route(id, {wait_at(0, 100), wait_at(next_door, 100)}) == RouteResult::Ok);
    assert(!world.go_to_stop(99, 0));
    assert(!world.go_to_stop(id, 2) && !world.go_to_stop(id, -1));

    // Stopped: it stays put, stopped, but starts from there.
    assert(world.go_to_stop(id, 1));
    const FleetShip& s = world.get_fleet().flagship();
    assert(!s.route.running && s.route.next == 1);
    run(world, 2 * kTicksPerSecond);
    assert(!s.in_transit() && s.sector == 0);
    assert(world.go_to_stop(id, 0));

    // Running, waiting at home: off next door right away.
    assert(world.run_route(id, true));
    run(world, 5 * kTicksPerSecond + 1);
    assert(!s.in_transit() && world.route_progress(id) == 95);
    // The stop it's at: it waits it out afresh.
    assert(world.go_to_stop(id, 0));
    run(world, 2);
    assert(world.route_progress(id) == 100);
    assert(world.go_to_stop(id, 1));
    assert(s.route.running && s.route.next == 1);
    run(world, 2);
    assert(s.in_transit() && s.transit->to == next_door && s.route.running);
}

// The new conditions and time limits come back from a save as they were.
void test_save_conditions() {
    World world;
    const int id = world.get_fleet().flagship().id;
    const int next_door = world.get_map().at(0).neighbors.front();
    RouteStop full = when(0, Depart::Full);
    full.limit = 90;
    RouteStop idle = when(next_door, Depart::Idle);
    idle.seconds = 12;
    RouteStop empty = when(0, Depart::Empty);
    RouteStop emptied = until(next_door, Depart::Emptied, ItemKind::Gear, 3);
    emptied.limit = 0;
    assert(world.set_route(id, {full, idle, empty, emptied}) == RouteResult::Ok);
    assert(world.go_to_stop(id, 2));

    std::ostringstream out;
    write_save(out, "Conditions", 1'700'000'000, world);
    std::istringstream in(out.str());
    std::string error;
    std::optional<LoadedSave> loaded = read_save(in, error);
    assert(loaded);
    const Route& back = loaded->world.get_fleet().flagship().route;
    assert(back.stops == world.get_fleet().flagship().route.stops);
    assert(back.next == 2 && !back.running);
}

// Places a row of transport belts on `ship` (from its stock), facing `d`.
void belt_row(Ship& ship, int y, int x0, int x1, Direction d) {
    for (int x = x0; x <= x1; ++x) {
        ship.stock().add(ItemKind::TransportBelt);
        assert(ship.place(ItemKind::TransportBelt, {x, y}, d) == BuildResult::Ok);
    }
}

// A hauler on a route docks at each stop by the port it names, with its
// lanes as set: it loads ore from a miner next door over one lane, comes
// home, docks with the flagship and unloads over another, undocking to jump
// each time. With the other ship gone, it waits, stuck, and says so.
void test_docking_route() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int flag = fleet.flagship().id;
    Ship& home_ship = fleet.flagship().ship;
    const int bx = layout_to_grid(starter_layout(), starter_layout().bridge).x;
    const int next_door = world.get_map().at(0).neighbors.front();
    const auto launch = [&] {
        home_ship.stock().add(starter_layout().cost);
        int id = 0;
        assert(fleet.launch(flag, starter_layout(), &id) == FleetResult::Ok);
        fleet.undock(id);
        return id;
    };
    const int hauler = launch();
    const int miner = launch();
    fleet.find(miner)->sector = next_door;
    Ship& hs = fleet.find(hauler)->ship;
    Ship& ms = fleet.find(miner)->ship;
    hs.inventory().add(ItemKind::FuelCell, 200);
    // The miner: ore out of its bridge to its right port's lane 1.
    const GridPos m_out = ms.port_cell(DockSide::Right, 1);
    ms.stock().add(ItemKind::Unloader);
    assert(ms.place(ItemKind::Unloader, {bx + kBridgeSize, m_out.y}, Direction::East) == BuildResult::Ok);
    assert(ms.set_filter({bx + kBridgeSize, m_out.y}, ItemKind::IronOre));
    belt_row(ms, m_out.y, bx + kBridgeSize + 1, m_out.x - 1, Direction::East);
    ms.inventory().add(ItemKind::IronOre, 300);
    // The hauler: lane 1 of its left port into its bridge, and ore out of
    // its bridge to lane 2.
    const GridPos h_in = hs.port_cell(DockSide::Left, 1);
    belt_row(hs, h_in.y, h_in.x + 1, bx - 1, Direction::East);
    const GridPos h_out = hs.port_cell(DockSide::Left, 2);
    hs.stock().add(ItemKind::Unloader);
    assert(hs.place(ItemKind::Unloader, {bx - 1, h_out.y}, Direction::West) == BuildResult::Ok);
    assert(hs.set_filter({bx - 1, h_out.y}, ItemKind::IronOre));
    belt_row(hs, h_out.y, h_out.x + 1, bx - 2, Direction::West);
    // The flagship: lane 2 of its right port into its bridge.
    const GridPos f_in = home_ship.port_cell(DockSide::Right, 2);
    belt_row(home_ship, f_in.y, bx + kBridgeSize, f_in.x - 1, Direction::West);

    RouteStop load = until(next_door, Depart::Holds, ItemKind::IronOre, 200);
    load.dock_with = miner;
    load.lanes = {PortMode::Off, PortMode::In, PortMode::Off, PortMode::Off};
    RouteStop unload = until(kHomeSector, Depart::Emptied, ItemKind::IronOre, 0);
    unload.dock_with = flag;
    unload.lanes = {PortMode::Off, PortMode::Off, PortMode::Out, PortMode::Off};
    RouteStop self = unload;
    self.dock_with = hauler;
    assert(world.set_route(hauler, {load, self}) == RouteResult::BadDock);
    assert(world.set_route(hauler, {load, unload}) == RouteResult::Ok);
    assert(world.run_route(hauler, true));

    bool docked_there = false;
    bool docked_home = false;
    bool home_again = false;
    for (int s = 0; s < 400 && !home_again; ++s) {
        run(world, kTicksPerSecond);
        const Dock* d = fleet.dock_on(hauler, DockSide::Left);
        if (d && d->other(hauler) == miner) {
            docked_there = true;
            // The hauler is the dock's ship `a`: lanes as its own.
            assert(d->a == hauler && d->lanes[1] == Lane::BToA && d->lanes[2] == Lane::Off);
        }
        // Docked at home with the flagship.
        if (d && d->other(hauler) == flag) {
            docked_home = true;
            assert(d->lanes[2] == Lane::AToB);
        }
        home_again = docked_there && home_ship.inventory().count(ItemKind::IronOre) >= 200;
    }
    assert(docked_there && docked_home && home_again);
    // Emptied, it undocks and heads off again.
    run(world, 10 * kTicksPerSecond);
    assert(!fleet.docked(hauler));

    // A save keeps the docking stops.
    std::ostringstream out;
    write_save(out, "Docking", 1'700'000'000, world);
    std::istringstream in(out.str());
    std::string error;
    const std::optional<LoadedSave> loaded = read_save(in, error);
    assert(loaded && loaded->world.get_fleet().find(hauler)->route.stops == fleet.find(hauler)->route.stops);

    // The miner gone elsewhere: the hauler waits there, and it's stuck.
    fleet.find(miner)->sector = kHomeSector;
    for (int s = 0; s < 200 && !world.route_stall(hauler); ++s)
        run(world, kTicksPerSecond);
    assert(world.route_stall(hauler) == RouteStall::CantDock && !fleet.docked(hauler));
}

// Copying a ship: a new one in its layout, paid for from the player's pack,
// with its buildings and their settings planned as ghosts where they are on
// it, and its route (stopped); and copying a route from one ship to another.
void test_copy_ship_and_route() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int flag = fleet.flagship().id;
    Inventory& stock = fleet.flagship().ship.stock();
    const int next_door = world.get_map().at(0).neighbors.front();

    // The original: a lone Skiff with a collector and a belt, on a route.
    stock.add(starter_layout().cost);
    int original = 0;
    assert(fleet.launch(flag, starter_layout(), &original) == FleetResult::Ok);
    fleet.undock(original);
    Ship& os = fleet.find(original)->ship;
    os.stock().add(ItemKind::AsteroidCollector);
    os.stock().add(ItemKind::TransportBelt);
    assert(os.place(ItemKind::AsteroidCollector, kCollectorA) == BuildResult::Ok);
    assert(os.set_collector_target(kCollectorA, ItemKind::CopperOre));
    const GridPos belt{kCollectorA.x + 2, kCollectorA.y};
    assert(os.place(ItemKind::TransportBelt, belt, Direction::East) == BuildResult::Ok);
    RouteStop dock_home = wait_at(kHomeSector, 10);
    dock_home.dock_with = flag;
    const std::vector<RouteStop> stops{until(next_door, Depart::Holds, ItemKind::CopperOre, 100), dock_home};
    assert(world.set_route(original, stops) == RouteResult::Ok);
    assert(world.run_route(original, true));

    // It costs only the hull, from the player's pack; its buildings come
    // as ghosts.
    assert(world.copy_cost(original) == starter_layout().cost);
    stock = Inventory{};
    assert(world.can_copy_ship(flag, original) == FleetResult::NotEnoughForLayout);
    assert(world.copy_ship(flag, original, true) == FleetResult::NotEnoughForLayout);
    assert(fleet.get_ships().size() == 2);
    assert(world.can_copy_ship(flag, 99) == FleetResult::NoSuchShip);
    stock.add(starter_layout().cost);
    stock.add(ItemKind::Gear, 3);  // left alone

    // Docked beside the builder, empty, every building a ghost with its
    // settings.
    int copy = 0;
    assert(world.copy_ship(flag, original, true, &copy) == FleetResult::Ok);
    assert(stock.total() == 3 && stock.count(ItemKind::Gear) == 3);
    const FleetShip& c = *fleet.find(copy);
    assert(c.ship.get_layout() == &starter_layout() && fleet.docked(copy));
    assert(c.ship.built_count() == 0 && c.plans.get_ghosts().size() == 2);
    const BlueprintBuilding* ghost = c.plans.ghost_at(kCollectorA);
    assert(ghost && ghost->kind == ItemKind::AsteroidCollector && ghost->target == ItemKind::CopperOre);
    assert(c.plans.ghost_at(belt)->facing == Direction::East);
    // With the route, stopped, its docking stop docking with the same ship.
    assert(c.route.stops == stops && !c.route.running);
    assert(c.ship.inventory().total() == 0);

    // Without the route, none.
    stock.add(starter_layout().cost);
    int bare = 0;
    assert(world.copy_ship(flag, original, false, &bare) == FleetResult::Ok);
    assert(fleet.find(bare)->route.stops.empty() && fleet.find(bare)->plans.get_ghosts().size() == 2);
    assert(stock.total() == 3);

    // Copying a route: the same stops, on a ship with none.
    stock.add(starter_layout().cost);
    int empty = 0;
    assert(fleet.launch(flag, starter_layout(), &empty) == FleetResult::Ok);
    assert(world.copy_route(original, empty) == RouteResult::Ok);
    assert(fleet.find(empty)->route.stops == stops && !fleet.find(empty)->route.running);
    // Not onto the ship a stop docks with, nor from or to a ship not there.
    assert(world.copy_route(original, flag) == RouteResult::BadDock && fleet.flagship().route.stops.empty());
    assert(world.copy_route(99, empty) == RouteResult::NoSuchShip);
    assert(world.copy_route(original, 99) == RouteResult::NoSuchShip);
}

int main() {
    test_copy_ship_and_route();
    test_docking_route();
    test_field_bonus();
    test_next_hop();
    test_in_transit();
    test_set_route();
    test_shuttle();
    test_cargo_conditions();
    test_multi_hop();
    test_save_round_trip();
    test_loaded_jump_time();
    test_route_stall();
    test_more_conditions();
    test_most_aboard();
    test_time_limit();
    test_go_to_stop();
    test_save_conditions();
    std::puts("test_routes: all passed");
    return 0;
}
