// test_events.cpp — headless tests for the events the World records as the
// game goes on (sim/events.h), which the UI plays sounds for: engines
// charged, jumps, cargo landing, deliveries, and the log's cap.
#include "sim/building.h"
#include "sim/events.h"
#include "sim/fleet.h"
#include "sim/deliveries.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <optional>
#include <vector>

namespace {

// Steps `world` `ticks` times, gathering every event on the way.
std::vector<Event> run(World& world, Tick ticks) {
    std::vector<Event> all;
    for (Tick t = 0; t < ticks; ++t) {
        world.advance_tick();
        for (const Event& e : world.take_events())
            all.push_back(e);
    }
    return all;
}

// How many of `events` are of `kind`, and match `also`.
template <typename Pred>
int count(const std::vector<Event>& events, EventKind kind, Pred also) {
    return static_cast<int>(
        std::count_if(events.begin(), events.end(), [&](const Event& e) { return e.kind == kind && also(e); }));
}
int count(const std::vector<Event>& events, EventKind kind) {
    return count(events, kind, [](const Event&) { return true; });
}

// Puts the fuel cells to charge every ion thruster on `ship` in its
// bridge, which they draw from as the ship ticks.
void charge_thrusters(Ship& ship) {
    ship.inventory().add(ItemKind::FuelCell, kThrusterCharge * static_cast<int>(ship.thrusters().size()));
}

void test_engines_and_jumps() {
    World world;
    FleetShip& flagship = world.get_fleet().flagship();
    // Spent, with nothing in the bridge to charge them.
    flagship.ship.burn_thrusters();
    flagship.ship.inventory().take(ItemKind::FuelCell, flagship.ship.inventory().count(ItemKind::FuelCell));
    run(world, 1);
    charge_thrusters(flagship.ship);
    std::vector<Event> events = run(world, 3);
    assert(count(events, EventKind::ThrustersCharged, [&](const Event& e) { return e.ship == flagship.id; }) == 1);
    const int to = world.get_map().at(flagship.sector).neighbors.front();
    assert(world.jump(flagship.id, to) == JumpResult::Ok);
    events = world.take_events();
    assert(count(events, EventKind::Jumped, [&](const Event& e) { return e.ship == flagship.id && e.sector == to; }) ==
           1);
    // The jump burned the fuel: no longer ready, so charging again reports it again.
    run(world, 1);
    charge_thrusters(flagship.ship);
    events = run(world, 1);
    assert(count(events, EventKind::ThrustersCharged) == 1);
}

// Cargo pods report landing, at the ship they land at.
void test_cargo() {
    World world;
    Fleet& fleet = world.get_fleet();
    Inventory& inv = world.flagship().inventory();
    inv.add(ItemKind::ShipStarterPack);
    inv.add(starter_layout().cost);
    int to = 0;
    assert(fleet.launch(fleet.flagship().id, starter_layout(), &to) == FleetResult::Ok);
    inv.add({{ItemKind::Gear, 10}, {ItemKind::CargoPod, 1}});
    assert(fleet.send(fleet.flagship().id, to, {{ItemKind::Gear, 10}}, world.get_tick()) == FleetResult::Ok);
    const std::vector<Event> events = run(world, kTransferTicks);
    assert(count(events, EventKind::CargoLanded, [&](const Event& e) { return e.ship == to; }) == 1);
}

// The last item a delivery wants, handed over by a provider at home,
// completes it: reported once, naming it and where.
void test_delivery() {
    World world;
    FleetShip& flagship = world.get_fleet().flagship();
    Progress& progress = world.get_fleet().get_progress();
    const std::size_t first = 0;
    flagship.sector = kHomeSector;
    // All but one of what it wants, in already.
    const std::vector<ItemStack> wanted = progress.delivery(first).wants;
    for (const ItemStack& s : wanted)
        assert(!progress.deliver(first, s.kind, &s == &wanted.back() ? s.count - 1 : s.count));
    // The last one, from a provider.
    Ship& ship = flagship.ship;
    ship.inventory().add(ItemKind::Provider, 1);
    std::optional<GridPos> at;
    for (int y = 0; y < ship.size() && !at; ++y)
        for (int x = 0; x < ship.size() && !at; ++x)
            if (ship.place(ItemKind::Provider, {x, y}) == BuildResult::Ok)
                at = GridPos{x, y};
    assert(at);
    dynamic_cast<Provider&>(*ship.building_anchored_at(*at)).receive(wanted.back().kind);
    const std::vector<Event> events = run(world, 2 * kLinkTicks);
    assert(progress.done(first));
    assert(count(events, EventKind::DeliveryComplete, [&](const Event& e) {
               return e.delivery == static_cast<int>(first) && e.sector == flagship.sector;
           }) == 1);
}

// A log nobody takes keeps only the newest kCapacity events.
void test_log_cap() {
    EventLog log;
    for (int i = 0; i < static_cast<int>(EventLog::kCapacity) + 10; ++i)
        log.push({.kind = EventKind::Jumped, .ship = i});
    assert(log.peek().size() == EventLog::kCapacity);
    assert(log.peek().front().ship == 10);
    const std::vector<Event> taken = log.take();
    assert(taken.size() == EventLog::kCapacity && taken.back().ship == static_cast<int>(EventLog::kCapacity) + 9);
    assert(log.peek().empty());
}

}  // namespace

int main() {
    test_engines_and_jumps();
    test_cargo();
    test_delivery();
    test_log_cap();
    std::puts("test_events: all passed");
    return 0;
}
