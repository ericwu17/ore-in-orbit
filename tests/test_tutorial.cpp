// test_tutorial.cpp — headless tests for the tutorial (sim/tutorial.h): its
// step table, the tutorial world, each step's checks driven through the
// Ship, Fleet and World APIs and ticks, the UI's signals, steps advancing,
// skipping and grants, and the hints.
#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/fleet.h"
#include "sim/recipes.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/tutorial.h"
#include "sim/war.h"
#include "sim/world.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <deque>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

// A cell of the starter layout (the Skiff) on the build grid. Its bridge
// covers (18..23, 15..20); its body (1..40, 8..31).
GridPos at(int x, int y) {
    return layout_to_grid(starter_layout(), {x, y});
}

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
}

const Tutorial& tutorial(const World& world) {
    assert(world.get_tutorial());
    return *world.get_tutorial();
}

std::string_view step_id(const World& world) {
    const TutorialStep* step = tutorial(world).current_step();
    return step ? step->id : "";
}

// Skips steps until step `id` is under way.
void skip_to(World& world, std::string_view id) {
    while (step_id(world) != id) {
        assert(!tutorial(world).finished());
        world.skip_tutorial_step();
    }
}

// Whether the current step's task `id` is done.
bool done(const World& world, std::string_view id) {
    const TutorialStep* step = tutorial(world).current_step();
    assert(step);
    for (std::size_t i = 0; i < step->tasks.size(); ++i)
        if (step->tasks[i].id == id)
            return tutorial(world).task_done(i);
    assert(false && "no such task");
    return false;
}

// Runs until the step under way isn't `id` any more (at most `limit`
// ticks); whether it ended.
bool run_until_past(World& world, std::string_view id, Tick limit) {
    for (Tick t = 0; t < limit && step_id(world) == id; ++t)
        world.advance_tick();
    return step_id(world) != id;
}

// A belt line along row `y` from x = `from` to `to` (exclusive), facing East.
void belts_east(Ship& ship, int y, int from, int to) {
    ship.stock().add(ItemKind::TransportBelt, to - from);
    for (int x = from; x < to; ++x)
        assert(ship.place(ItemKind::TransportBelt, at(x, y), Direction::East) == BuildResult::Ok);
}

// A collector at (12, 16), aimed at `target`, belted east into the bridge.
void collector_into_bridge(Ship& ship, ItemKind target) {
    ship.stock().add(ItemKind::AsteroidCollector);
    assert(ship.place(ItemKind::AsteroidCollector, at(12, 16)) == BuildResult::Ok);
    assert(ship.set_collector_target(at(12, 16), target));
    belts_east(ship, 16, 14, 18);
}

// A collector at (8, y) aimed at `ore`, belted into a solar furnace at
// (12, y) smelting `plate`, belted into the bridge.
void smelter_into_bridge(Ship& ship, int y, ItemKind ore, ItemKind plate) {
    ship.stock().add(ItemKind::AsteroidCollector);
    ship.stock().add(ItemKind::SolarFurnace);
    assert(ship.place(ItemKind::AsteroidCollector, at(8, y)) == BuildResult::Ok);
    assert(ship.set_collector_target(at(8, y), ore));
    belts_east(ship, y, 10, 12);
    assert(ship.place(ItemKind::SolarFurnace, at(12, y)) == BuildResult::Ok);
    assert(ship.set_recipe(at(12, y), recipe_for(plate)));
    belts_east(ship, y, 14, 18);
}

// Fewest jumps from home to every sector.
std::vector<int> hops_from_home(const StarMap& map) {
    std::vector<int> hops(static_cast<std::size_t>(map.size()), -1);
    hops[0] = 0;
    for (std::deque<int> queue{0}; !queue.empty(); queue.pop_front())
        for (const int j : map.at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    return hops;
}

// Runs until ship `id` has landed.
void land(World& world, int id) {
    for (int t = 0; t < 100'000 && world.get_fleet().find(id)->in_transit(); ++t)
        world.advance_tick();
    assert(!world.get_fleet().find(id)->in_transit());
}

// Runs until ship `id`'s thrusters are charged.
void charge(World& world, int id) {
    const auto charged = [&] {
        const std::vector<const Thruster*> t = world.get_fleet().find(id)->ship.thrusters();
        return std::all_of(t.begin(), t.end(), [](const Thruster* k) { return k->charged(); });
    };
    for (int t = 0; t < 1000 && !charged(); ++t)
        world.advance_tick();
    assert(charged());
}

// The step table: unique step ids, each step with tasks, unique task ids
// within a step, each task done somehow, and grants of real items.
void test_table() {
    const std::vector<TutorialStep>& steps = tutorial_steps();
    assert(!steps.empty() && tutorial_step_count() == static_cast<int>(steps.size()));
    std::set<std::string> ids;
    for (std::size_t s = 0; s < steps.size(); ++s) {
        const TutorialStep& step = steps[s];
        assert(ids.insert(step.id).second);
        assert(tutorial_step_index(step.id) == s);
        assert(*step.title && *step.text);
        assert(!step.tasks.empty());
        std::set<std::string> tasks;
        for (const TutorialTask& task : step.tasks) {
            assert(tasks.insert(task.id).second);
            assert(*task.label);
            assert(task.check || !task.signals.empty());
        }
        for (const ItemStack& g : step.grant)
            assert(g.count > 0 && static_cast<int>(g.kind) < kItemKindCount && !is_layout_part(g.kind));
    }
    assert(!tutorial_step_index("no_such_step"));
    std::set<std::string> hints;
    for (const char* h : tutorial_hint_ids())
        assert(hints.insert(h).second);
}

// A normal game has no tutorial, and every tutorial call does nothing in
// it; a tutorial game starts at the first step, on the tutorial's map.
void test_worlds() {
    World normal;
    assert(!normal.get_tutorial());
    normal.signal_tutorial(TutorialSignal::Zoomed);
    normal.skip_tutorial_step();
    normal.check_tutorial();
    run(normal, 10);
    assert(!normal.get_tutorial());

    World world = World::tutorial_game();
    assert(world.get_tutorial());
    assert(tutorial(world).step_index() == 0 && !tutorial(world).finished());
    assert(step_id(world) == tutorial_steps().front().id);
    const StarMap expected = StarMap::generate(kTutorialMapSeed);
    assert(world.get_map().size() == expected.size());
    for (int i = 0; i < expected.size(); ++i)
        assert(world.get_map().at(i).name == expected.at(i).name);
    // Its flagship is a new game's.
    assert(world.flagship().inventory() == World().flagship().inventory());
}

// The tutorial's map has a carbon field within 2 jumps of home.
void test_map() {
    const StarMap map = StarMap::generate(kTutorialMapSeed);
    const std::vector<int> hops = hops_from_home(map);
    bool near = false;
    for (int i = 1; i < map.size(); ++i)
        near = near || (map.at(i).field == ItemKind::Carbon && hops[static_cast<std::size_t>(i)] <= 2);
    assert(near);
}

// Signals tick their tasks; a signal for another step does nothing, now or
// later.
void test_signals() {
    World world = World::tutorial_game();
    world.signal_tutorial(TutorialSignal::OpenedShop);
    world.signal_tutorial(TutorialSignal::Zoomed);
    assert(done(world, "zoom") && !done(world, "pan") && !done(world, "turn"));
    world.signal_tutorial(TutorialSignal::Panned);
    world.signal_tutorial(TutorialSignal::TurnedView);
    // The step is over: the next one's under way, and the step's end is
    // reported.
    assert(step_id(world) == "starting_kit");
    const std::vector<Event> events = world.take_events();
    assert(std::count_if(events.begin(), events.end(),
                         [](const Event& e) { return e.kind == EventKind::TutorialStepDone; }) == 1);
    // Either signal does for a task taking two.
    world.signal_tutorial(TutorialSignal::InspectedBridge);
    assert(step_id(world) == "place_remove");
    // The Shop opened back then doesn't count in the Shop's step.
    skip_to(world, "shop");
    world.check_tutorial();
    assert(!done(world, "open_shop"));
    world.signal_tutorial(TutorialSignal::OpenedShop);
    assert(done(world, "open_shop"));
}

// Steps advance in order, each grant landing in the player's inventory once;
// skipping a step starts the next with its grant; skipping the last
// finishes the tutorial.
void test_steps_and_grants() {
    World world = World::tutorial_game();
    skip_to(world, "craft_machines");
    const Inventory before = world.flagship().stock();
    world.skip_tutorial_step();
    assert(step_id(world) == "first_delivery");
    const Inventory& after = world.flagship().stock();
    // The machines are the player's to craft: only belts are given.
    assert(after.count(ItemKind::AsteroidCollector) == before.count(ItemKind::AsteroidCollector));
    assert(after.count(ItemKind::SolarFurnace) == before.count(ItemKind::SolarFurnace));
    assert(after.count(ItemKind::TransportBelt) == before.count(ItemKind::TransportBelt) + 30);
    // Not again, however long it runs.
    run(world, 120);
    assert(world.flagship().stock().count(ItemKind::TransportBelt) ==
           before.count(ItemKind::TransportBelt) + 30);

    // A Skiff's cost, topped up to what it lacks.
    skip_to(world, "jump");
    world.flagship().stock().add(ItemKind::IronPlate, 500);
    world.skip_tutorial_step();
    assert(step_id(world) == "second_ship");
    for (const ItemStack& c : starter_layout().cost)
        assert(world.flagship().stock().count(c.kind) >= c.count);
    assert(world.flagship().stock().count(ItemKind::IronPlate) >= 500);

    // Docking gives what sending an item across takes; the Skiff took the
    // player's plates.
    skip_to(world, "second_ship");
    const Inventory before_docking = world.flagship().stock();
    world.skip_tutorial_step();
    assert(step_id(world) == "docking");
    assert(world.flagship().stock().count(ItemKind::Unloader) == before_docking.count(ItemKind::Unloader) + 1);

    while (!tutorial(world).finished())
        world.skip_tutorial_step();
    assert(!tutorial(world).current_step());
    // Finished, it does nothing more.
    world.signal_tutorial(TutorialSignal::Zoomed);
    world.skip_tutorial_step();
    run(world, 10);
    assert(tutorial(world).finished());
}

// A task done before its step starts ticks at once.
void test_got_ahead() {
    World world = World::tutorial_game();
    Ship& ship = world.flagship();
    ship.stock().add(ItemKind::Provider);
    assert(ship.place(ItemKind::Provider, at(30, 10)) == BuildResult::Ok);
    world.get_fleet().get_progress().grant(tech_index("Unloading"));
    skip_to(world, "first_delivery");
    world.check_tutorial();
    assert(done(world, "place_provider") && !done(world, "deliver"));
    // Two steps on, the tech bought long ago and the Shop opened.
    skip_to(world, "shop");
    world.signal_tutorial(TutorialSignal::OpenedShop);
    assert(step_id(world) == "unloaders");
}

// Step 3: a belt placed, then a building removed with a right click
// (which only the UI sees).
void test_place_remove() {
    World world = World::tutorial_game();
    skip_to(world, "place_remove");
    // Removing comes from the UI alone: a building removed otherwise (an
    // undo, a replaced belt) doesn't count.
    Ship& ship = world.flagship();
    assert(ship.place(ItemKind::TransportBelt, at(12, 16), Direction::East) == BuildResult::Ok);
    assert(ship.remove_building(at(12, 16)) == BuildResult::Ok);
    world.check_tutorial();
    assert(!done(world, "place_belt") && !done(world, "remove"));
    assert(ship.place(ItemKind::TransportBelt, at(12, 16), Direction::East) == BuildResult::Ok);
    world.check_tutorial();
    assert(done(world, "place_belt") && !done(world, "remove"));
    world.signal_tutorial(TutorialSignal::RemovedBuilding);
    assert(step_id(world) == "place_remove");
    world.signal_tutorial(TutorialSignal::PlannedGhost);
    assert(step_id(world) == "first_collector");
}

// Step 4: a collector, its ore belted into the bridge.
void test_first_collector() {
    World world = World::tutorial_game();
    skip_to(world, "first_collector");
    Ship& ship = world.flagship();
    collector_into_bridge(ship, ItemKind::IronOre);
    world.check_tutorial();
    assert(done(world, "place_collector") && !done(world, "belt_to_bridge"));
    assert(run_until_past(world, "first_collector", 20 * kTicksPerSecond));
    assert(step_id(world) == "smelting");
}

// Step 5: iron and copper smelted, into the bridge.
void test_smelting() {
    World world = World::tutorial_game();
    skip_to(world, "smelting");
    Ship& ship = world.flagship();
    smelter_into_bridge(ship, 16, ItemKind::IronOre, ItemKind::IronPlate);
    world.check_tutorial();
    assert(done(world, "place_furnace") && !done(world, "iron_plates") && !done(world, "aim_copper"));
    run(world, 20 * kTicksPerSecond);
    assert(done(world, "iron_plates") && !done(world, "copper_plates"));
    smelter_into_bridge(ship, 19, ItemKind::CopperOre, ItemKind::CopperPlate);
    assert(run_until_past(world, "smelting", 20 * kTicksPerSecond));
}

// Step 6: hand-crafting a gear and a circuit.
void test_hand_crafting() {
    World world = World::tutorial_game();
    skip_to(world, "hand_crafting");
    Pack& bridge = world.get_fleet().get_pack();
    world.signal_tutorial(TutorialSignal::TookItems);
    assert(bridge.queue_craft(*recipe_for(ItemKind::Gear)));
    run(world, 2 * kTicksPerSecond);
    assert(done(world, "craft_gear") && !done(world, "craft_circuit"));
    assert(bridge.queue_craft(*recipe_for(ItemKind::Circuit)));
    assert(run_until_past(world, "hand_crafting", 2 * kTicksPerSecond));
}

// Step 7: a fabricator on circuits (not gears), fed till it makes one.
void test_assembly() {
    World world = World::tutorial_game();
    skip_to(world, "assembly");
    Ship& ship = world.flagship();
    const GridPos fab = at(10, 22);
    assert(ship.place(ItemKind::FabricatorMk1, fab) == BuildResult::Ok);
    world.check_tutorial();
    assert(!done(world, "place_fabricator"));
    // Gears, which take one ingredient, don't do.
    assert(ship.set_recipe(fab, recipe_for(ItemKind::Gear)));
    world.check_tutorial();
    assert(!done(world, "place_fabricator"));
    assert(ship.insert_item(fab, at(9, 22), ItemKind::IronPlate));
    assert(ship.insert_item(fab, at(9, 22), ItemKind::IronPlate));
    run(world, 5 * kTicksPerSecond);
    assert(!done(world, "place_fabricator") && !done(world, "fabricator_made"));
    assert(ship.set_recipe(fab, recipe_for(ItemKind::Circuit)));
    world.check_tutorial();
    assert(done(world, "place_fabricator") && !done(world, "fabricator_made"));
    assert(ship.insert_item(fab, at(9, 22), ItemKind::IronPlate));
    assert(ship.insert_item(fab, at(9, 22), ItemKind::CopperPlate));
    assert(run_until_past(world, "assembly", 5 * kTicksPerSecond));
}

// Step 8: two collectors, a solar furnace and a fabricator hand-crafted.
void test_craft_machines() {
    World world = World::tutorial_game();
    skip_to(world, "craft_machines");
    Pack& bridge = world.get_fleet().get_pack();
    Inventory& stock = bridge.get_inventory();
    stock.add(ItemKind::IronPlate, 100);
    stock.add(ItemKind::Gear, 20);
    stock.add(ItemKind::Circuit, 20);
    stock.add(ItemKind::Silica, 8);
    stock.add(ItemKind::IronOre, 4);
    assert(bridge.queue_craft(*recipe_for(ItemKind::AsteroidCollector)));
    run(world, 4 * kTicksPerSecond);
    assert(!done(world, "craft_collectors"));
    assert(bridge.queue_craft(*recipe_for(ItemKind::AsteroidCollector)));
    assert(bridge.queue_craft(*recipe_for(ItemKind::SolarFurnace)));
    run(world, 6 * kTicksPerSecond);
    assert(done(world, "craft_collectors") && done(world, "craft_furnace") && !done(world, "craft_fabricator"));
    assert(bridge.queue_craft(*recipe_for(ItemKind::FabricatorMk1)));
    assert(run_until_past(world, "craft_machines", 4 * kTicksPerSecond));
    assert(step_id(world) == "first_delivery");
}

// Step 9: the deliveries opened, the provider placed, and a delivery made.
void test_first_delivery() {
    World world = World::tutorial_game();
    skip_to(world, "first_delivery");
    world.signal_tutorial(TutorialSignal::OpenedDeliveries);
    Ship& ship = world.flagship();
    assert(ship.place(ItemKind::Provider, at(30, 10)) == BuildResult::Ok);
    world.check_tutorial();
    assert(done(world, "open_deliveries") && done(world, "place_provider") && !done(world, "deliver"));
    Progress& progress = world.get_fleet().get_progress();
    assert(progress.complete(progress.open_deliveries().front()));
    world.check_tutorial();
    assert(step_id(world) == "shop");
}

// Step 10: Unloading bought.
void test_shop() {
    World world = World::tutorial_game();
    skip_to(world, "shop");
    world.signal_tutorial(TutorialSignal::OpenedShop);
    Progress& progress = world.get_fleet().get_progress();
    progress.add_points(10);
    assert(progress.buy(tech_index("Unloading")));
    world.check_tutorial();
    assert(step_id(world) == "unloaders");
}

// Step 11: an unloader on the bridge, unloading into a provider.
void test_unloaders() {
    World world = World::tutorial_game();
    world.get_fleet().get_progress().grant(tech_index("Unloading"));
    Ship& ship = world.flagship();
    // A provider at work before the step doesn't count toward it.
    ship.stock().add(ItemKind::Unloader);
    ship.stock().add(ItemKind::Provider);
    assert(ship.place(ItemKind::Provider, at(25, 18)) == BuildResult::Ok);
    run(world, 1);  // the fleet tells it what the deliveries want
    assert(ship.insert_item(at(25, 18), at(24, 18), ItemKind::IronPlate));
    skip_to(world, "unloaders");
    // Facing the bridge, it has none behind it.
    assert(ship.place(ItemKind::Unloader, at(24, 16), Direction::West) == BuildResult::Ok);
    world.check_tutorial();
    assert(!done(world, "place_unloader"));
    assert(ship.remove_building(at(24, 16)) == BuildResult::Ok);
    assert(ship.place(ItemKind::Unloader, at(24, 16), Direction::East) == BuildResult::Ok);
    // With no item picked, it would take everything, fuel cells too.
    assert(ship.set_filter(at(24, 16), std::nullopt));
    world.check_tutorial();
    assert(!done(world, "place_unloader"));
    assert(ship.set_filter(at(24, 16), ItemKind::IronPlate));
    world.check_tutorial();
    assert(done(world, "place_unloader") && !done(world, "deliver_from_bridge"));
    run(world, kTicksPerSecond);
    assert(!done(world, "deliver_from_bridge"));
    // A provider in front of it, and plates in the bridge (belted there by
    // the factory, by now) for it to deliver.
    ship.inventory().add(ItemKind::IronPlate, 20);
    assert(ship.place(ItemKind::Provider, at(25, 16)) == BuildResult::Ok);
    assert(run_until_past(world, "unloaders", 2 * kTicksPerSecond));
}

// Step 12: a request on the bridge, a collector run only on request, and
// settings pasted.
void test_control() {
    World world = World::tutorial_game();
    skip_to(world, "control");
    Ship& ship = world.flagship();
    ship.get_bridge().set_request(ItemKind::IronPlate, 50);
    assert(ship.place(ItemKind::AsteroidCollector, at(12, 16)) == BuildResult::Ok);
    world.check_tutorial();
    assert(done(world, "request") && !done(world, "only_when_requested"));
    // An iron ore collector waits on iron ore requested, not iron plate: it
    // would stay off for good.
    assert(ship.set_only_when_requested(at(12, 16), true));
    world.check_tutorial();
    assert(!done(world, "only_when_requested"));
    ship.get_bridge().set_request(ItemKind::IronOre, 50);
    world.check_tutorial();
    assert(done(world, "only_when_requested"));
    world.signal_tutorial(TutorialSignal::PastedSettings);
    assert(step_id(world) == "star_map");
}

// Steps 13 and 14: the carbon field nearest home picked, then the jump
// there, carbon gathered there, fuel cells set going, and the jump home.
void test_star_map_and_jump() {
    World world = World::tutorial_game();
    skip_to(world, "control");
    assert(!tutorial(world).target_sector());
    world.skip_tutorial_step();
    assert(step_id(world) == "star_map");
    const std::optional<int> target = tutorial(world).target_sector();
    assert(target && world.get_map().at(*target).field == ItemKind::Carbon);
    // The nearest: no carbon field fewer jumps away.
    const std::vector<int> hops = hops_from_home(world.get_map());
    for (int i = 1; i < world.get_map().size(); ++i)
        if (world.get_map().at(i).field == ItemKind::Carbon)
            assert(hops[static_cast<std::size_t>(i)] >= hops[static_cast<std::size_t>(*target)]);
    world.signal_tutorial(TutorialSignal::OpenedMap);
    world.signal_tutorial(TutorialSignal::HoveredSector);
    world.signal_tutorial(TutorialSignal::SelectedTargetSector);
    assert(step_id(world) == "jump");
    assert(tutorial(world).target_sector() == target);

    FleetShip& flag = world.get_fleet().flagship();
    Ship& ship = flag.ship;
    // Fuel cells, any time: once one is made, not just the recipe set.
    assert(ship.place(ItemKind::FabricatorMk1, at(10, 22)) == BuildResult::Ok);
    assert(ship.set_recipe(at(10, 22), recipe_for(ItemKind::FuelCell)));
    // Carbon at home doesn't count.
    collector_into_bridge(ship, ItemKind::Carbon);
    run(world, 10 * kTicksPerSecond);
    assert(!done(world, "fuel_cell") && !done(world, "gather_carbon") && !done(world, "jump_there"));
    for (int i = 0; i < 2; ++i)
        assert(ship.insert_item(at(10, 22), at(9, 22), ItemKind::Carbon));
    run(world, 10 * kTicksPerSecond);
    assert(done(world, "fuel_cell") && !done(world, "gather_carbon") && !done(world, "jump_there"));
    assert(hops[static_cast<std::size_t>(*target)] == 1);
    assert(world.jump(flag.id, *target) == JumpResult::Ok);
    land(world, flag.id);
    world.check_tutorial();
    assert(done(world, "jump_there") && !done(world, "gather_carbon"));
    run(world, 10 * kTicksPerSecond);
    assert(done(world, "gather_carbon") && !done(world, "jump_home"));
    charge(world, flag.id);
    assert(world.jump(flag.id, kHomeSector) == JumpResult::Ok);
    land(world, flag.id);
    assert(step_id(world) == "second_ship");
}

// Steps 15 to 17, in one fleet: a second ship launched and built on; a
// lane across, an item sent, undocking and docking again; a miner belted
// into its own bridge, sent round a route, all the way.
void test_fleet_steps() {
    World world = World::tutorial_game();
    Fleet& fleet = world.get_fleet();
    skip_to(world, "second_ship");
    const int flag = fleet.flagship().id;
    world.signal_tutorial(TutorialSignal::OpenedBuildShip);
    int second = 0;
    assert(fleet.launch(flag, starter_layout(), &second) == FleetResult::Ok);
    world.check_tutorial();
    assert(done(world, "launch") && !done(world, "build_on_it"));
    Ship& other = fleet.find(second)->ship;
    // Docked, it builds from the flagship's bridge.
    assert(other.place(ItemKind::TransportBelt, at(30, 26), Direction::East) == BuildResult::Ok);
    world.check_tutorial();
    assert(step_id(world) == "docking");

    // A lane out of whichever ship is the dock's `a`, an item put on it.
    assert(fleet.get_docks().size() == 1);
    const Dock dock = fleet.get_docks().front();
    assert(fleet.set_lane(dock.a, dock.b, 0, Lane::AToB));
    world.check_tutorial();
    assert(done(world, "open_lane") && !done(world, "send_across"));
    Ship& sender = fleet.find(dock.a)->ship;
    const GridPos lane = sender.port_cell(dock.a_side, 0);
    const Direction inward = rotated_cw(rotated_cw(outward_of(dock.a_side)));
    assert(sender.insert_item(lane, neighbor(lane, inward), ItemKind::IronPlate));
    run(world, 2 * kTicksPerSecond);
    assert(done(world, "send_across") && !done(world, "undock"));
    assert(fleet.undock(second));
    world.check_tutorial();
    assert(done(world, "undock") && !done(world, "dock_again"));
    assert(fleet.dock(dock.a, dock.a_side, dock.b, dock.b_side) == FleetResult::Ok);
    world.check_tutorial();
    assert(step_id(world) == "freight_route");

    // The miner: undocked, it builds from its own bridge.
    assert(fleet.undock(second));
    collector_into_bridge(other, ItemKind::IronOre);
    world.check_tutorial();
    assert(!done(world, "miner"));
    run(world, 10 * kTicksPerSecond);
    assert(done(world, "miner") && !done(world, "fuel") && !done(world, "route"));
    other.inventory().add(ItemKind::FuelCell, 200);
    world.check_tutorial();
    assert(done(world, "fuel"));
    const int field = world.get_map().at(kHomeSector).neighbors.front();
    assert(world.get_map().at(field).field);
    RouteStop home;
    home.sector = kHomeSector;
    home.seconds = 1;
    RouteStop away = home;
    away.sector = field;
    assert(world.set_route(second, {home, away}) == RouteResult::Ok);
    world.check_tutorial();
    assert(done(world, "route") && !done(world, "start_route"));
    // Started with the player aboard, it would take them along: not yet.
    const Player on_flagship = world.get_player();
    Player aboard = on_flagship;
    aboard.ship = second;
    world.set_player(aboard);
    assert(world.run_route(second, true));
    world.check_tutorial();
    assert(!done(world, "start_route"));
    world.set_player(on_flagship);
    world.check_tutorial();
    // Started is enough: no need to wait for a loop.
    assert(step_id(world) == "scaling_up");
    world.signal_tutorial(TutorialSignal::CopiedBlueprint);
    world.signal_tutorial(TutorialSignal::PastedBlueprint);
    assert(tutorial(world).finished());
}

// The hints: a machine with no recipe, after a while, once; a failed jump
// or placement; none once finished.
void test_hints() {
    World world = World::tutorial_game();
    Ship& ship = world.flagship();
    assert(ship.place(ItemKind::SolarFurnace, at(12, 22)) == BuildResult::Ok);
    run(world, kTutorialHintTicks - 1);
    assert(!tutorial(world).hint());
    run(world, 2);
    assert(tutorial(world).hint() && std::string_view(tutorial(world).hint()->id) == "machine_no_recipe");
    assert(tutorial(world).hint()->ship == world.get_fleet().flagship().id &&
           tutorial(world).hint()->cell == at(12, 22));
    // While one shows, no other.
    world.tutorial_jump_failed(JumpResult::Docked);
    assert(std::string_view(tutorial(world).hint()->id) == "machine_no_recipe");
    world.dismiss_tutorial_hint();
    assert(!tutorial(world).hint());
    // Once only.
    assert(ship.place(ItemKind::SolarFurnace, at(12, 26)) == BuildResult::Ok);
    run(world, 2 * kTutorialHintTicks);
    assert(!tutorial(world).hint());
    world.tutorial_jump_failed(JumpResult::NotCharged);
    assert(std::string_view(tutorial(world).hint()->id) == "jump_no_fuel");
    world.dismiss_tutorial_hint();
    world.tutorial_build_failed(BuildResult::Occupied);
    assert(!tutorial(world).hint());
    world.tutorial_build_failed(BuildResult::NoHull);
    assert(std::string_view(tutorial(world).hint()->id) == "build_no_hull");
    // The building a hint is about goes: so does the hint.
    world.dismiss_tutorial_hint();
    assert(ship.place(ItemKind::AsteroidCollector, at(30, 10)) == BuildResult::Ok);
    run(world, 35 * kTicksPerSecond);
    assert(tutorial(world).hint() && std::string_view(tutorial(world).hint()->id) == "collector_full");
    assert(ship.remove_building(at(30, 10)) == BuildResult::Ok);
    world.check_tutorial();
    assert(!tutorial(world).hint());

    while (!tutorial(world).finished())
        world.skip_tutorial_step();
    world.tutorial_build_failed(BuildResult::NoneInInventory);
    assert(!tutorial(world).hint());
}

}  // namespace

int main() {
    test_table();
    test_worlds();
    test_map();
    test_signals();
    test_steps_and_grants();
    test_got_ahead();
    test_first_collector();
    test_smelting();
    test_place_remove();
    test_hand_crafting();
    test_assembly();
    test_craft_machines();
    test_first_delivery();
    test_shop();
    test_unloaders();
    test_control();
    test_star_map_and_jump();
    test_fleet_steps();
    test_hints();
    std::puts("test_tutorial: all passed");
    return 0;
}
