// test_logistics.cpp — headless tests for moving items between buildings:
// belts (travel time, spacing and jams, which sides they take items from),
// buildings feeding their neighbors directly, machines crafting the recipe
// they were set to, filter and reverse sorters, junctions, routers, belt
// tunnels, unloaders, and a whole collector -> furnace -> belt -> bridge
// chain.
#include "sim/building.h"
#include "sim/recipes.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include <cassert>
#include <memory>
#include <cstdio>

namespace {

// The bridge covers b0..b1 on both axes (the starter layout has it on the
// diagonal); c, the middle of the grid, is a row (and column) through it.
constexpr int c = kShipGridSize / 2;
const int b0 = layout_to_grid(starter_layout(), starter_layout().bridge).x;
const int b1 = b0 + kBridgeSize - 1;

// The tests build on the starting hull, which must cover `p`.
void ensure_hull(const Ship& ship, GridPos p) {
    assert(ship.has_hull(p));
    (void)ship;
    (void)p;
}

// Ticks for an item to cross one transport belt cell.
Tick belt_cell_ticks() {
    return static_cast<Tick>(kBeltLength / belt_speed(ItemKind::TransportBelt));
}

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
}

const Conveyor& belt_at(const Ship& ship, GridPos p) {
    const auto* belt = dynamic_cast<const Conveyor*>(ship.building_at(p));
    assert(belt);
    return *belt;
}

const Tunnel& tunnel_at(const Ship& ship, GridPos p) {
    const auto* tunnel = dynamic_cast<const Tunnel*>(ship.building_at(p));
    assert(tunnel);
    return *tunnel;
}

const CargoHold& hold_at(const Ship& ship, GridPos p) {
    const auto* hold = dynamic_cast<const CargoHold*>(ship.building_at(p));
    assert(hold);
    return *hold;
}

// Puts `n` of `kind` into the cargo hold covering `p`.
void stock_hold(Ship& ship, GridPos p, ItemKind kind, int n) {
    for (int i = 0; i < n; ++i)
        assert(ship.insert_item(p, {p.x, p.y - 1}, kind));
}

const Machine& machine_at(const Ship& ship, GridPos p) {
    const auto* machine = dynamic_cast<const Machine*>(ship.building_at(p));
    assert(machine);
    return *machine;
}

// Three belts heading west into the bridge's east side carry an item there
// in exactly three cells' travel time.
void test_belt_to_bridge() {
    World world;
    Ship& ship = world.flagship();
    for (int x = b1 + 1; x <= b1 + 3; ++x) {
        ensure_hull(ship, {x, c});
        assert(ship.place(ItemKind::TransportBelt, {x, c}, Direction::West) == BuildResult::Ok);
    }

    // Not from the cell it points at; from behind, it starts at the back.
    assert(!ship.insert_item({b1 + 3, c}, {b1 + 2, c}, ItemKind::IronPlate));
    assert(ship.insert_item({b1 + 3, c}, {b1 + 4, c}, ItemKind::IronPlate));
    assert(belt_at(ship, {b1 + 3, c}).get_items().front().pos == 0);

    const int plates = ship.inventory().count(ItemKind::IronPlate);
    const Tick per_cell = belt_cell_ticks();
    run(world, 3 * per_cell - 1);
    assert(ship.inventory().count(ItemKind::IronPlate) == plates);
    assert(belt_at(ship, {b1 + 1, c}).get_items().size() == 1);
    run(world, 1);
    assert(ship.inventory().count(ItemKind::IronPlate) == plates + 1);
    for (int x = b1 + 1; x <= b1 + 3; ++x)
        assert(belt_at(ship, {x, c}).get_items().empty());
}

// A belt into nothing fills up, keeping its items apart, then refuses more;
// removing it refunds what was on it.
void test_belt_jam() {
    World world;
    Ship& ship = world.flagship();
    const GridPos p{c, b0 - 2};  // pointing north, into nothing
    assert(ship.place(ItemKind::TransportBelt, p, Direction::North) == BuildResult::Ok);
    const GridPos behind{p.x, p.y + 1};
    int accepted = 0;
    for (int t = 0; t < 300; ++t) {
        if (ship.insert_item(p, behind, ItemKind::Gear))
            ++accepted;
        world.advance_tick();
    }
    const int full = kBeltLength / kBeltSpacing + 1;
    assert(accepted == full);
    const std::vector<BeltItem>& items = belt_at(ship, p).get_items();
    assert(static_cast<int>(items.size()) == full);
    for (std::size_t i = 0; i < items.size(); ++i)
        assert(items[i].pos == kBeltLength - static_cast<int>(i) * kBeltSpacing);

    const int gears = ship.stock().count(ItemKind::Gear);
    assert(ship.remove_building(p) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::Gear) == gears + full);
}

// From the side, items join at the back edge, as from behind: at a corner,
// and with a belt feeding it from behind too.
void test_belt_sides() {
    World world;
    Ship& ship = world.flagship();
    const GridPos p{c, b0 - 2};
    assert(ship.place(ItemKind::TransportBelt, p, Direction::East) == BuildResult::Ok);
    assert(ship.insert_item(p, {p.x, p.y - 1}, ItemKind::Gear));
    assert(belt_at(ship, p).get_items().front().pos == 0);
    run(world, belt_cell_ticks());  // the gear to the front, where it stops

    assert(ship.place(ItemKind::TransportBelt, {p.x - 1, p.y}, Direction::East) == BuildResult::Ok);
    assert(ship.insert_item(p, {p.x, p.y + 1}, ItemKind::Glass));
    const std::vector<BeltItem>& items = belt_at(ship, p).get_items();
    assert(items.size() == 2);
    assert(items.back().kind == ItemKind::Glass && items.back().pos == 0);
    // No room left at the back edge, from either side or behind.
    assert(!ship.insert_item(p, {p.x, p.y - 1}, ItemKind::Gear));
    assert(!ship.insert_item(p, {p.x - 1, p.y}, ItemKind::Gear));
    // A belt facing into the side doesn't change that: it isn't behind.
    assert(ship.place(ItemKind::TransportBelt, {p.x + 1, p.y}, Direction::West) == BuildResult::Ok);
    assert(!ship.insert_item({p.x + 1, p.y}, p, ItemKind::Gear));  // p is its front cell
}

// Each item remembers the side it came on by, and where, for the UI to draw
// it coming round the corner or in from the side; it moves the same either
// way.
void test_belt_item_sides() {
    World world;
    Ship& ship = world.flagship();
    const GridPos p{c, b0 - 2};
    assert(ship.place(ItemKind::TransportBelt, p, Direction::East) == BuildResult::Ok);
    assert(ship.insert_item(p, {p.x, p.y - 1}, ItemKind::Gear));  // north: its left, round the corner
    BeltItem gear = belt_at(ship, p).get_items().front();
    assert(gear.from == BeltSide::Left && gear.pos == 0);

    assert(ship.place(ItemKind::TransportBelt, {p.x - 1, p.y}, Direction::East) == BuildResult::Ok);
    run(world, belt_cell_ticks());  // the gear to the front, where it stops
    // A belt behind it now, and still round the corner from the side.
    assert(ship.insert_item(p, {p.x, p.y + 1}, ItemKind::Glass));  // south: its right
    run(world, static_cast<Tick>(kBeltSpacing / belt_speed(ItemKind::TransportBelt)));  // room behind it
    assert(ship.insert_item(p, {p.x - 1, p.y}, ItemKind::Gear));      // from behind
    const std::vector<BeltItem>& items = belt_at(ship, p).get_items();
    assert(items.size() == 3);
    assert(items[1].kind == ItemKind::Glass && items[1].from == BeltSide::Right);
    assert(items[2].from == BeltSide::Back && items[2].pos == 0);
    run(world, 5);
    assert(belt_at(ship, p).get_items()[1].from == BeltSide::Right);
    assert(belt_at(ship, p).get_items()[1].pos > kBeltSpacing);
}

// Beside the bridge, a collector hands each catch straight in; one cell
// away, a belt between them carries it.
void test_collector_feeds() {
    {
        World world;
        Ship& ship = world.flagship();
        assert(ship.place(ItemKind::AsteroidCollector, {b1 + 1, c}) == BuildResult::Ok);
        const auto& collector = dynamic_cast<const Collector&>(*ship.building_at({b1 + 1, c}));
        const int before = ship.inventory().total();
        run(world, collector.get_spec().interval * 3);
        assert(ship.inventory().total() == before + 3);
        assert(collector.stored() == 0);
    }
    {
        World world;
        Ship& ship = world.flagship();
        assert(ship.place(ItemKind::AsteroidCollector, {b1 + 1, b1 + 1}) == BuildResult::Ok);
        assert(ship.place(ItemKind::TransportBelt, {b1, b1 + 1}, Direction::North) == BuildResult::Ok);
        const auto& collector = dynamic_cast<const Collector&>(*ship.building_at({b1 + 1, b1 + 1}));
        const int before = ship.inventory().total();
        const Tick per_cell = belt_cell_ticks();
        run(world, collector.get_spec().interval + per_cell - 1);
        assert(ship.inventory().total() == before);
        run(world, 1);
        assert(ship.inventory().total() == before + 1);
    }
}

void test_machine_recipe() {
    World world;
    Ship& ship = world.flagship();
    const GridPos p{b1 + 1, b1 + 1};  // diagonal from the bridge: no neighbors
    const GridPos east{b1 + 3, b1 + 1}, from_east{b1 + 2, b1 + 1};
    assert(ship.place(ItemKind::SolarFurnace, p) == BuildResult::Ok);
    const Machine& furnace = machine_at(ship, p);
    const Recipe& iron = *recipe_for(ItemKind::IronPlate);
    const Recipe& silicon = *recipe_for(ItemKind::Silicon);

    // No recipe: takes nothing. Can't run refining.
    assert(!furnace.get_recipe());
    assert(!ship.insert_item(from_east, east, ItemKind::IronOre));
    assert(!ship.set_recipe(p, &silicon));
    assert(!ship.set_recipe({b1 + 1, b0}, &iron));      // nothing there
    assert(ship.set_recipe({b1 + 2, b1 + 2}, &iron));  // any cell of it
    assert(furnace.get_recipe() == &iron);

    // Only its ingredients, kInputCrafts crafts' worth.
    assert(!ship.insert_item(from_east, east, ItemKind::CopperOre));
    for (int i = 0; i < kInputCrafts; ++i)
        assert(ship.insert_item(from_east, east, ItemKind::IronOre));
    assert(!ship.insert_item(from_east, east, ItemKind::IronOre));

    // One craft per recipe time (speed 1), into the output buffer.
    assert(furnace.crafts_per_minute() == 60.0 * kTicksPerSecond / static_cast<double>(iron.ticks));
    run(world, iron.ticks - 1);
    assert(furnace.crafting() && furnace.get_output().total() == 0);
    run(world, 1);
    assert(furnace.get_output().count(ItemKind::IronPlate) == 1);
    run(world, iron.ticks * 3);
    assert(furnace.get_output().count(ItemKind::IronPlate) == 2);
    assert(!furnace.crafting());

    // Picking the recipe it already runs changes nothing.
    assert(ship.insert_item(from_east, east, ItemKind::IronOre));
    assert(ship.insert_item(from_east, east, ItemKind::IronOre));
    run(world, 10);
    assert(furnace.crafting() && furnace.get_input().count(ItemKind::IronOre) == 1);
    const int ore = ship.stock().count(ItemKind::IronOre);
    const int plates = ship.stock().count(ItemKind::IronPlate);
    assert(ship.set_recipe(p, &iron));
    assert(furnace.crafting() && furnace.get_input().count(ItemKind::IronOre) == 1);
    assert(ship.stock().count(ItemKind::IronOre) == ore);

    // Switching recipe empties it: ingredients, even those of a craft under
    // way, and the products waiting to go out all go back to the bridge.
    assert(ship.set_recipe(p, nullptr));
    assert(ship.stock().count(ItemKind::IronOre) == ore + 2);
    assert(ship.stock().count(ItemKind::IronPlate) == plates + 2);
    assert(!furnace.crafting());
    assert(furnace.get_input().total() == 0 && furnace.get_output().total() == 0);

    // Removing it refunds what it made since.
    assert(ship.set_recipe(p, &iron));
    assert(ship.insert_item(from_east, east, ItemKind::IronOre));
    run(world, iron.ticks);
    assert(furnace.get_output().count(ItemKind::IronPlate) == 1);
    assert(ship.remove_building(p) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::IronPlate) == plates + 3);
}

// Output waits while there's nowhere for it to go, and the machine stops
// once kOutputCrafts crafts' worth is waiting.
void test_machine_output_full() {
    World world;
    Ship& ship = world.flagship();
    const GridPos p{b1 + 1, b1 + 1};
    ship.stock().add(ItemKind::FabricatorMk1, 1);
    for (int y = b1 + 1; y <= b1 + 3; ++y)
        for (int x = b1 + 1; x <= b1 + 3; ++x)
            ensure_hull(ship, {x, y});
    assert(ship.place(ItemKind::FabricatorMk1, p) == BuildResult::Ok);
    const Recipe& gear = *recipe_for(ItemKind::Gear);
    assert(ship.set_recipe(p, &gear));
    const Machine& fab = machine_at(ship, p);
    assert(!fab.output_full());
    for (Tick t = 0; t < gear.ticks * 10; ++t) {
        ship.insert_item({b1 + 3, b1 + 1}, {b1 + 4, b1 + 1}, ItemKind::IronPlate);
        world.advance_tick();
    }
    assert(fab.get_output().count(ItemKind::Gear) == kOutputCrafts);
    assert(!fab.crafting());
    assert(fab.output_full());
    assert(fab.get_input().count(ItemKind::IronPlate) == 2 * kInputCrafts);
}

// A collector aimed at iron ore feeds a solar furnace, which puts plates on
// a belt into the bridge, keeping up with it. Aimed at something the
// furnace's recipe doesn't take, the collector backs up until it stalls.
void test_chain() {
    World world;
    Ship& ship = world.flagship();
    // North of the bridge, a row apart from it: the belt between them
    // leads into it.
    for (int y = b0 - 3; y <= b0 - 2; ++y)
        for (int x = c - 1; x <= c + 2; ++x)
            ensure_hull(ship, {x, y});
    const GridPos furnace{c - 1, b0 - 3};
    const GridPos collector_pos{c + 1, b0 - 3};
    assert(ship.place(ItemKind::SolarFurnace, furnace) == BuildResult::Ok);
    assert(ship.place(ItemKind::AsteroidCollector, collector_pos) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, {c, b0 - 1}, Direction::South) == BuildResult::Ok);
    assert(ship.set_recipe(furnace, recipe_for(ItemKind::IronPlate)));

    const auto& collector = dynamic_cast<const Collector&>(*ship.building_at(collector_pos));
    const int plates = ship.inventory().count(ItemKind::IronPlate);
    run(world, 30 * kTicksPerSecond);
    // One catch every two seconds, each smelted and delivered within a few.
    const int delivered = ship.inventory().count(ItemKind::IronPlate) - plates;
    assert(delivered >= 12 && delivered <= 15);
    assert(collector.stored() == 0);

    assert(ship.set_collector_target(collector_pos, ItemKind::Silica));
    run(world, 60 * kTicksPerSecond);
    assert(collector.full());
    assert(collector.items().count(ItemKind::Silica) == collector.capacity());
}

void test_cargo_hold() {
    World world;
    Ship& ship = world.flagship();
    const GridPos p{b1 + 1, b1 + 1};
    assert(ship.place(ItemKind::CargoHold, p) == BuildResult::Ok);
    int stored = 0;
    while (ship.insert_item({b1 + 2, b1 + 1}, {b1 + 3, b1 + 1}, ItemKind::Steel))
        ++stored;
    // A full stack in each of its slots, however many items that is.
    const int capacity = kCargoSlots * stack_size(ItemKind::Steel);
    assert(stored == capacity);
    const int steel = ship.stock().count(ItemKind::Steel);
    assert(ship.remove_building(p) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::Steel) == steel + capacity);

    // Mixed items: the slots fill, and then only what tops up a partial
    // stack goes in.
    assert(ship.place(ItemKind::CargoHold, p) == BuildResult::Ok);
    const GridPos in{b1 + 2, b1 + 1};
    const GridPos from{b1 + 3, b1 + 1};
    for (int i = 0; i < kCargoSlots - 1; ++i)
        for (int n = 0; n < stack_size(ItemKind::Gear); ++n)
            assert(ship.insert_item(in, from, ItemKind::Gear));
    assert(ship.insert_item(in, from, ItemKind::IronOre));
    assert(!ship.insert_item(in, from, ItemKind::Steel));
    assert(!ship.insert_item(in, from, ItemKind::Gear));
    const auto& hold = dynamic_cast<const CargoHold&>(*ship.building_at(p));
    assert(!hold.get_stored().full());
    for (int n = 1; n < stack_size(ItemKind::IronOre); ++n)
        assert(ship.insert_item(in, from, ItemKind::IronOre));
    assert(hold.get_stored().full());
    assert(!ship.insert_item(in, from, ItemKind::IronOre));
}

// A sorter (or another 1x1 building, `kind`) one cell diagonally off the
// bridge's north-east corner, with its west side as the way in and a belt
// leading away from each of the other three.
struct SorterRig {
    const GridPos sorter{b1 + 1, b0 - 1};
    const GridPos west{b1, b0 - 1};
    const GridPos east{b1 + 2, b0 - 1};
    const GridPos north{b1 + 1, b0 - 2};
    const GridPos south{b1 + 1, b0};

    explicit SorterRig(Ship& ship, ItemKind kind = ItemKind::FilterSorter) {
        ship.stock().add(kind, 1);
        assert(ship.place(kind, sorter) == BuildResult::Ok);
        assert(ship.place(ItemKind::TransportBelt, east, Direction::East) == BuildResult::Ok);
        assert(ship.place(ItemKind::TransportBelt, north, Direction::North) == BuildResult::Ok);
        assert(ship.place(ItemKind::TransportBelt, south, Direction::South) == BuildResult::Ok);
    }
};

// What the filter matches carries straight on; the rest turns.
void test_sorter_straight() {
    World world;
    Ship& ship = world.flagship();
    const SorterRig rig(ship);
    const Building& sorter = *ship.building_at(rig.sorter);
    assert(sorter.footprint() == (GridSize{1, 1}) && !sorter.rotatable());
    assert(ship.set_filter(rig.sorter, ItemKind::IronPlate));

    assert(ship.insert_item(rig.sorter, rig.west, ItemKind::IronPlate));
    assert(belt_at(ship, rig.east).get_items().size() == 1);
    assert(belt_at(ship, rig.east).get_items().front().pos == 0);
    assert(ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
    assert(belt_at(ship, rig.east).get_items().size() == 1);
    assert(belt_at(ship, rig.north).get_items().size() + belt_at(ship, rig.south).get_items().size() == 1);
    // It holds nothing.
    assert(sorter.contents().empty());
}

// With no filter, everything turns, taking turns between the sides; a side
// that won't take an item leaves it all to the other, and with neither the
// item is refused.
void test_sorter_alternates() {
    World world;
    Ship& ship = world.flagship();
    const SorterRig rig(ship);
    const Tick per_cell = belt_cell_ticks();
    for (int i = 0; i < 4; ++i) {
        assert(ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
        run(world, per_cell);
    }
    assert(belt_at(ship, rig.north).get_items().size() == 2);
    assert(belt_at(ship, rig.south).get_items().size() == 2);
    assert(belt_at(ship, rig.east).get_items().empty());

    // No north belt: all of it goes south, until that belt jams.
    assert(ship.remove_building(rig.north) == BuildResult::Ok);
    int accepted = 0;
    for (int t = 0; t < 300; ++t) {
        if (ship.insert_item(rig.sorter, rig.west, ItemKind::Gear))
            ++accepted;
        world.advance_tick();
    }
    const int full = kBeltLength / kBeltSpacing + 1;
    assert(accepted == full - 2);
    assert(static_cast<int>(belt_at(ship, rig.south).get_items().size()) == full);
    assert(!ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
}

void test_sorter_filter() {
    World world;
    Ship& ship = world.flagship();
    const SorterRig rig(ship);
    const auto& sorter = dynamic_cast<const Sorter&>(*ship.building_at(rig.sorter));
    assert(!sorter.get_filter());
    assert(!ship.set_filter(rig.east, ItemKind::Gear));          // a belt
    assert(!ship.set_filter({b0 - 1, b0 - 1}, ItemKind::Gear));  // nothing
    assert(ship.set_filter(rig.sorter, ItemKind::Gear));
    assert(sorter.get_filter() == ItemKind::Gear);
    assert(ship.set_filter(rig.sorter, std::nullopt));
    assert(!sorter.get_filter());

    const int total = ship.stock().total();
    const int sorters = ship.stock().count(ItemKind::FilterSorter);
    assert(ship.remove_building(rig.sorter) == BuildResult::Ok);
    assert(ship.stock().total() == total + 1);
    assert(ship.stock().count(ItemKind::FilterSorter) == sorters + 1);
}

// Two sorters in a row pass an item on, but not into a third; a ring of
// them refuses it rather than passing it round forever.
void test_sorter_chain() {
    {
        World world;
        Ship& ship = world.flagship();
        ship.stock().add(ItemKind::FilterSorter, 3);
        const int y = b0 - 2;  // a row apart from the bridge
        for (int x = c + 1; x <= c + 3; ++x) {
            assert(ship.place(ItemKind::FilterSorter, {x, y}) == BuildResult::Ok);
            assert(ship.set_filter({x, y}, ItemKind::IronPlate));
        }
        assert(ship.place(ItemKind::TransportBelt, {c + 4, y}, Direction::East) == BuildResult::Ok);
        assert(!ship.insert_item({c + 1, y}, {c, y}, ItemKind::IronPlate));
        assert(ship.remove_building({c + 3, y}) == BuildResult::Ok);
        assert(ship.place(ItemKind::TransportBelt, {c + 3, y}, Direction::East) == BuildResult::Ok);
        assert(ship.insert_item({c + 1, y}, {c, y}, ItemKind::IronPlate));
        assert(belt_at(ship, {c + 3, y}).get_items().size() == 1);
    }
    {
        World world;
        Ship& ship = world.flagship();
        ship.stock().add(ItemKind::FilterSorter, 4);
        // Diagonally off the bridge's bottom-right corner, touching nothing.
        for (int y = b1 + 1; y <= b1 + 2; ++y)
            for (int x = b1 + 1; x <= b1 + 2; ++x)
                assert(ship.place(ItemKind::FilterSorter, {x, y}) == BuildResult::Ok);
        assert(!ship.insert_item({b1 + 1, b1 + 1}, {b1, b1 + 1}, ItemKind::Gear));
    }
}

// A collector's catch rides a belt into a sorter beside the bridge: what
// the filter matches carries straight on into the bridge, the rest turns
// into a cargo hold.
void test_sorter_feeds() {
    World world;
    Ship& ship = world.flagship();
    for (int y = c - 1; y <= c; ++y)
        for (int x = b1 + 3; x <= b1 + 4; ++x)
            ensure_hull(ship, {x, y});
    ship.stock().add(ItemKind::FilterSorter, 1);
    const GridPos sorter{b1 + 1, c};
    const GridPos hold_pos{b1 + 1, c + 1};  // the sorter's south side
    assert(ship.place(ItemKind::AsteroidCollector, {b1 + 3, c - 1}) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, {b1 + 2, c}, Direction::West) == BuildResult::Ok);
    assert(ship.place(ItemKind::FilterSorter, sorter) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, hold_pos) == BuildResult::Ok);
    assert(ship.set_filter(sorter, ItemKind::IronOre));
    assert(ship.set_collector_target({b1 + 3, c - 1}, ItemKind::Silica));

    const Inventory before = ship.inventory();
    run(world, 60 * kTicksPerSecond);
    const auto& hold = dynamic_cast<const CargoHold&>(*ship.building_at(hold_pos));
    assert(ship.inventory().count(ItemKind::Silica) == before.count(ItemKind::Silica));
    assert(hold.get_stored().count(ItemKind::Silica) > 0);

    assert(ship.set_collector_target({b1 + 3, c - 1}, ItemKind::IronOre));
    run(world, 60 * kTicksPerSecond);
    assert(ship.inventory().count(ItemKind::IronOre) > before.count(ItemKind::IronOre));
    assert(hold.get_stored().count(ItemKind::IronOre) == 0);
}

// A sorter beside a furnace, just under the belt that feeds it: the plates
// it turns must not go onto that belt, which would carry them into the
// furnace (and jam there, as the furnace won't take plates).
void test_sorter_not_back_into_source() {
    World world;
    Ship& ship = world.flagship();
    const GridPos furnace{b1 + 4, b1 + 2};
    for (int y = b1 + 1; y <= b1 + 4; ++y)
        for (int x = b1 + 1; x <= b1 + 5; ++x)
            ensure_hull(ship, {x, y});
    ship.stock().add(ItemKind::FilterSorter, 1);
    const GridPos into{furnace.x - 1, furnace.y};    // points into the furnace
    const GridPos behind{furnace.x - 2, furnace.y};  // feeds it from behind
    assert(ship.place(ItemKind::SolarFurnace, furnace) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, into, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, behind, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::FilterSorter, {furnace.x - 1, furnace.y + 1}) == BuildResult::Ok);
    assert(ship.set_recipe(furnace, recipe_for(ItemKind::IronPlate)));

    ship.inventory().add(ItemKind::IronOre, 100);
    for (Tick t = 0; t < 60 * kTicksPerSecond; ++t) {
        if (t % (3 * belt_cell_ticks()) == 0)
            ship.insert_item(behind, {behind.x - 1, behind.y}, ItemKind::IronOre);
        world.advance_tick();
        for (const BeltItem& item : belt_at(ship, into).get_items())
            assert(item.kind == ItemKind::IronOre);
    }
    assert(machine_at(ship, furnace).get_output().total() > 0);
}

// A reverse sorter turns what its filter matches and passes the rest
// straight on; with no filter, everything goes straight.
void test_reverse_sorter() {
    World world;
    Ship& ship = world.flagship();
    const SorterRig rig(ship, ItemKind::ReverseSorter);
    const auto& sorter = dynamic_cast<const Sorter&>(*ship.building_at(rig.sorter));
    assert(sorter.inverted());

    assert(ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
    assert(belt_at(ship, rig.east).get_items().size() == 1);
    run(world, belt_cell_ticks());

    assert(ship.set_filter(rig.sorter, ItemKind::IronPlate));
    for (int i = 0; i < 2; ++i) {
        assert(ship.insert_item(rig.sorter, rig.west, ItemKind::IronPlate));
        run(world, belt_cell_ticks());
    }
    assert(belt_at(ship, rig.north).get_items().size() == 1);
    assert(belt_at(ship, rig.south).get_items().size() == 1);
    assert(ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
    assert(belt_at(ship, rig.east).get_items().size() == 2);
    assert(belt_at(ship, rig.north).get_items().size() + belt_at(ship, rig.south).get_items().size() == 2);
}

// Items cross a junction straight, after kJunctionTicks, each way on its own:
// one way jamming doesn't hold up another. It takes nothing with nothing on
// the far side, and gives back what it holds when removed.
void test_junction() {
    World world;
    Ship& ship = world.flagship();
    const SorterRig rig(ship, ItemKind::Junction);

    assert(ship.insert_item(rig.sorter, rig.west, ItemKind::IronPlate));
    run(world, kJunctionTicks - 1);
    assert(belt_at(ship, rig.east).get_items().empty());
    run(world, 1);
    assert(belt_at(ship, rig.east).get_items().size() == 1);
    assert(belt_at(ship, rig.east).get_items().front().pos == 0);

    // North to south: the south belt takes it from behind.
    assert(ship.insert_item(rig.sorter, rig.north, ItemKind::Gear));
    run(world, kJunctionTicks);
    assert(belt_at(ship, rig.south).get_items().size() == 1);
    // Nothing to the west to cross to.
    assert(!ship.insert_item(rig.sorter, rig.east, ItemKind::Gear));

    // Turn the east belt round, into the junction: west to east jams, with
    // a full queue, while north to south still flows.
    assert(ship.remove_building(rig.east) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, rig.east, Direction::West) == BuildResult::Ok);
    int queued = 0;
    while (ship.insert_item(rig.sorter, rig.west, ItemKind::IronPlate))
        ++queued;
    assert(queued == kJunctionCapacity);
    run(world, 2 * kJunctionTicks);
    assert(!ship.insert_item(rig.sorter, rig.west, ItemKind::IronPlate));
    assert(ship.insert_item(rig.sorter, rig.north, ItemKind::Gear));
    run(world, kJunctionTicks);
    assert(belt_at(ship, rig.south).get_items().size() == 2);

    const int plates = ship.stock().count(ItemKind::IronPlate);
    assert(ship.remove_building(rig.sorter) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::IronPlate) == plates + kJunctionCapacity);
}

// Two belt lines cross through a junction without mixing.
void test_junction_crossing() {
    World world;
    Ship& ship = world.flagship();
    const int y = b0 - 4;  // the column down stops a row short of the bridge
    const GridPos junction{c, y};
    ship.stock().add(ItemKind::Junction, 1);
    for (int x = c - 2; x <= c + 2; ++x)
        if (x != c) {
            ensure_hull(ship, {x, y});
            assert(ship.place(ItemKind::TransportBelt, {x, y}, Direction::East) == BuildResult::Ok);
        }
    for (int dy = -2; dy <= 2; ++dy)
        if (dy != 0) {
            ensure_hull(ship, {c, y + dy});
            assert(ship.place(ItemKind::TransportBelt, {c, y + dy}, Direction::South) == BuildResult::Ok);
        }
    ensure_hull(ship, junction);
    assert(ship.place(ItemKind::Junction, junction) == BuildResult::Ok);

    int fed = 0;
    for (Tick t = 0; t < 20 * kTicksPerSecond; ++t) {
        if (ship.insert_item({c - 2, y}, {c - 3, y}, ItemKind::IronPlate))
            ++fed;
        ship.insert_item({c, y - 2}, {c, y - 3}, ItemKind::Gear);
        world.advance_tick();
    }
    assert(fed > 20);  // it keeps up, rather than jamming at once
    for (const BeltItem& item : belt_at(ship, {c + 2, y}).get_items())
        assert(item.kind == ItemKind::IronPlate);
    for (const BeltItem& item : belt_at(ship, {c, y + 2}).get_items())
        assert(item.kind == ItemKind::Gear);
    assert(!belt_at(ship, {c + 2, y}).get_items().empty());
    assert(!belt_at(ship, {c, y + 2}).get_items().empty());
}

// A router holds one item at a time and, after kRouterTicks, hands it to its
// other three sides in turn, never back the way it came.
void test_router() {
    World world;
    Ship& ship = world.flagship();
    const SorterRig rig(ship, ItemKind::Router);
    const auto& router = dynamic_cast<const Router&>(*ship.building_at(rig.sorter));

    assert(ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
    assert(!ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));  // full
    assert(router.contents().size() == 1);
    run(world, kRouterTicks - 1);
    assert(router.get_held() == ItemKind::Gear);
    run(world, 1);
    assert(router.empty());
    for (int i = 0; i < 5; ++i) {
        assert(ship.insert_item(rig.sorter, rig.west, ItemKind::Gear));
        run(world, belt_cell_ticks());
    }
    // Six items over three sides: two each.
    assert(belt_at(ship, rig.north).get_items().size() == 2);
    assert(belt_at(ship, rig.east).get_items().size() == 2);
    assert(belt_at(ship, rig.south).get_items().size() == 2);

    // From the east, it may go west (onto a belt leading away that way), but
    // not back east.
    ship.stock().add(ItemKind::TransportBelt, 1);
    assert(ship.place(ItemKind::TransportBelt, rig.west, Direction::West) == BuildResult::Ok);
    assert(ship.remove_building(rig.north) == BuildResult::Ok);
    assert(ship.remove_building(rig.south) == BuildResult::Ok);
    const std::size_t east = belt_at(ship, rig.east).get_items().size();
    for (int i = 0; i < 3; ++i) {
        assert(ship.insert_item(rig.sorter, rig.east, ItemKind::Steel));
        run(world, belt_cell_ticks());
    }
    assert(belt_at(ship, rig.west).get_items().size() == 3);
    assert(belt_at(ship, rig.east).get_items().size() == east);
}

void test_machine_recipes() {
    for (const Recipe* r : machine_recipes(ItemKind::FabricatorMk1))
        assert(r->category == CraftCategory::Assembly);
    assert(machine_recipes(ItemKind::Refinery).size() > machine_recipes(ItemKind::SolarFurnace).size());
    assert(machine_recipes(ItemKind::Junction).empty());
}

// Whether the tunnel at `a` has the one at `b` as its exit.
bool tunnel_linked(const Ship& ship, GridPos a, GridPos b) {
    return tunnel_at(ship, a).get_exit() == b && tunnel_at(ship, b).get_entrance() == a;
}

// A world with tunnels to build, and a row on bare hull north of the bridge
// (running from `kTunnelRow` east, with room for a few rows below it).
constexpr GridPos kTunnelRow{c - 8, c - 8};

World tunnel_world() {
    World world;
    world.flagship().stock().add(ItemKind::BeltTunnel, 20);
    return world;
}

// Items pass under a building, come up at the exit and go on, as fast as
// the tunnel's speed takes them over the distance.
void test_tunnel_carries() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const GridPos entrance{b1 + 6, c};
    const GridPos exit{b1 + 2, c};
    assert(ship.place(ItemKind::BeltTunnel, entrance, Direction::West) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, exit, Direction::West) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, {b1 + 3, c}) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, {b1 + 1, c}, Direction::West) == BuildResult::Ok);
    assert(tunnel_linked(ship, entrance, exit));
    assert(!tunnel_at(ship, entrance).is_exit() && tunnel_at(ship, exit).is_exit());
    assert(tunnel_at(ship, entrance).length() == 4 * kBeltLength);
    assert(tunnel_at(ship, exit).length() == kBeltLength);

    assert(ship.insert_item(entrance, {b1 + 7, c}, ItemKind::IronPlate));
    const int plates = ship.inventory().count(ItemKind::IronPlate);
    const Tick tunnel_cell = static_cast<Tick>(kBeltLength / belt_speed(ItemKind::BeltTunnel));
    run(world, 4 * tunnel_cell - 1);
    assert(belt_at(ship, entrance).get_items().size() == 1);
    assert(belt_at(ship, exit).get_items().empty());
    run(world, 1);
    assert(belt_at(ship, entrance).get_items().empty());
    assert(belt_at(ship, exit).get_items().size() == 1);
    assert(belt_at(ship, exit).get_items().front().pos == 0);
    run(world, tunnel_cell + belt_cell_ticks() - 1);
    assert(ship.inventory().count(ItemKind::IronPlate) == plates);
    run(world, 1);
    assert(ship.inventory().count(ItemKind::IronPlate) == plates + 1);
    // The cargo hold it went under never saw it.
    assert(dynamic_cast<const CargoHold&>(*ship.building_at({b1 + 3, c})).get_stored().total() == 0);
}

// A tunnel links to the nearest one ahead facing the same way, in range,
// whichever was placed first; others on the line don't matter.
void test_tunnel_links() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const auto row = [](int dx, int dy) { return GridPos{kTunnelRow.x + dx, kTunnelRow.y + dy}; };

    // In range, placed exit first.
    assert(ship.place(ItemKind::BeltTunnel, row(kTunnelRange, 0), Direction::East) == BuildResult::Ok);
    assert(!tunnel_at(ship, row(kTunnelRange, 0)).linked());
    assert(ship.place(ItemKind::BeltTunnel, row(0, 0), Direction::East) == BuildResult::Ok);
    assert(tunnel_linked(ship, row(0, 0), row(kTunnelRange, 0)));
    assert(tunnel_at(ship, row(0, 0)).get_distance() == kTunnelRange);

    // Out of range.
    assert(ship.place(ItemKind::BeltTunnel, row(0, 1), Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, row(kTunnelRange + 1, 1), Direction::East) == BuildResult::Ok);
    assert(!tunnel_at(ship, row(0, 1)).linked() && !tunnel_at(ship, row(kTunnelRange + 1, 1)).linked());

    // Lines the other way, and across, pass through.
    assert(ship.place(ItemKind::BeltTunnel, row(0, 2), Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, row(1, 2), Direction::West) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, row(2, 2), Direction::North) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, row(3, 2), Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, row(4, 2), Direction::West) == BuildResult::Ok);
    assert(tunnel_linked(ship, row(0, 2), row(3, 2)));
    assert(tunnel_linked(ship, row(4, 2), row(1, 2)));
    assert(!tunnel_at(ship, row(2, 2)).linked());
}

// A row pairs off from the back, and pairs off anew when one goes; what a
// new one would link to is known beforehand.
void test_tunnel_row() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const auto at = [](int dx) { return GridPos{kTunnelRow.x + dx, kTunnelRow.y}; };
    for (const int dx : {6, 2, 0, 4})
        assert(ship.place(ItemKind::BeltTunnel, at(dx), Direction::East) == BuildResult::Ok);
    assert(tunnel_linked(ship, at(0), at(2)));
    assert(tunnel_linked(ship, at(4), at(6)));

    assert(ship.remove_building(at(0)) == BuildResult::Ok);
    assert(tunnel_linked(ship, at(2), at(4)));
    assert(!tunnel_at(ship, at(6)).linked());

    // At the back of the row: an entrance, with the first one as its exit.
    TunnelPreview preview = ship.tunnel_preview(at(0), Direction::East);
    assert(preview.partner == at(2) && !preview.is_exit);
    // Just past an exit: an entrance too.
    preview = ship.tunnel_preview(at(5), Direction::East);
    assert(preview.partner == at(6) && !preview.is_exit);
    // Ahead of the lone one: its exit.
    preview = ship.tunnel_preview(at(8), Direction::East);
    assert(preview.partner == at(6) && preview.is_exit);
    assert(ship.place(ItemKind::BeltTunnel, at(8), Direction::East) == BuildResult::Ok);
    assert(tunnel_linked(ship, at(6), at(8)));
    // Facing another way, it's on its own.
    assert(!ship.tunnel_preview(at(3), Direction::North).partner);
}

// With no exit a tunnel fills up and holds on to its items: nothing goes on
// to the cell it points at. Removing it refunds them.
void test_tunnel_alone() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const GridPos p = kTunnelRow;
    const GridPos ahead{p.x + 1, p.y};
    assert(ship.place(ItemKind::BeltTunnel, p, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::TransportBelt, ahead, Direction::East) == BuildResult::Ok);
    int accepted = 0;
    for (int t = 0; t < 300; ++t) {
        if (ship.insert_item(p, {p.x - 1, p.y}, ItemKind::Gear))
            ++accepted;
        world.advance_tick();
    }
    assert(accepted == kBeltLength / kBeltSpacing + 1);
    assert(belt_at(ship, ahead).get_items().empty());

    const int gears = ship.stock().count(ItemKind::Gear);
    assert(ship.remove_building(p) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::Gear) == gears + accepted);
}

// Taking the exit away leaves the items on their way in the entrance, past
// where it now ends; once it has an exit again (a nearer one, here), they
// all come out.
void test_tunnel_relink() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const GridPos entrance = kTunnelRow;
    const GridPos far{entrance.x + 4, entrance.y};
    const GridPos near{entrance.x + 2, entrance.y};
    assert(ship.place(ItemKind::BeltTunnel, entrance, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, far, Direction::East) == BuildResult::Ok);
    int inserted = 0;
    for (int t = 0; t < 45; ++t) {
        if (ship.insert_item(entrance, {entrance.x - 1, entrance.y}, ItemKind::Gear))
            ++inserted;
        world.advance_tick();
    }
    assert(inserted > 2);
    assert(tunnel_at(ship, entrance).get_items().front().pos > 2 * kBeltLength);

    assert(ship.remove_building(far) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::Gear) == 0);  // none got that far
    run(world, 200);
    assert(static_cast<int>(belt_at(ship, entrance).get_items().size()) == inserted);

    assert(ship.place(ItemKind::BeltTunnel, near, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, {near.x + 1, near.y}) == BuildResult::Ok);
    run(world, 200);
    assert(belt_at(ship, entrance).get_items().empty() && belt_at(ship, near).get_items().empty());
    assert(dynamic_cast<const CargoHold&>(*ship.building_at({near.x + 1, near.y})).get_stored().total() == inserted);
}

// Removing an entrance refunds the items on their way underground too.
void test_tunnel_remove_entrance() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const GridPos entrance = kTunnelRow;
    const GridPos exit{entrance.x + 4, entrance.y};
    assert(ship.place(ItemKind::BeltTunnel, entrance, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, exit, Direction::East) == BuildResult::Ok);
    assert(ship.insert_item(entrance, {entrance.x - 1, entrance.y}, ItemKind::Gear));
    run(world, 30);
    assert(ship.remove_building(entrance) == BuildResult::Ok);
    assert(ship.stock().count(ItemKind::Gear) == 1);
    assert(!tunnel_at(ship, exit).linked());
}

// An exit takes nothing from its neighbors (its back is the tunnel's mouth,
// and not from its sides either); an entrance takes items as a belt does.
void test_tunnel_sides() {
    World world = tunnel_world();
    Ship& ship = world.flagship();
    const GridPos entrance = kTunnelRow;
    const GridPos exit{entrance.x + 3, entrance.y};
    assert(ship.place(ItemKind::BeltTunnel, entrance, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, exit, Direction::East) == BuildResult::Ok);

    assert(!ship.insert_item(exit, {exit.x - 1, exit.y}, ItemKind::Gear));  // through the mouth
    assert(!ship.insert_item(exit, {exit.x + 1, exit.y}, ItemKind::Gear));  // the cell it feeds
    assert(!ship.insert_item(exit, {exit.x, exit.y - 1}, ItemKind::Gear));  // a side
    assert(!ship.insert_item(exit, {exit.x, exit.y + 1}, ItemKind::Gear));  // the other side
    assert(belt_at(ship, exit).get_items().empty());

    assert(!ship.insert_item(entrance, {entrance.x + 1, entrance.y}, ItemKind::Gear));  // the cell it feeds
    assert(ship.insert_item(entrance, {entrance.x, entrance.y + 1}, ItemKind::Gear));   // a corner
    assert(belt_at(ship, entrance).get_items().front().pos == 0);
}

// Which way each building can send items (what the UI shapes belts by): a
// belt the way it points; a junction what something sends in across it; a
// sorter out of any side but the one its items came in by; a router out of
// any side; a tunnel's exit the way it points, its entrance nowhere; a
// cargo hold nowhere (an unloader takes from it).
void test_can_send() {
    {
        World world = tunnel_world();
        Ship& ship = world.flagship();
        ship.stock().add(ItemKind::Junction, 1);
        ship.stock().add(ItemKind::FilterSorter, 1);
        ship.stock().add(ItemKind::Router, 1);
        const GridPos belt{b1 + 1, c};
        const GridPos junction{b1 + 2, c};
        const GridPos sorter{b1 + 3, c};
        const GridPos router{b1 + 4, c};
        for (int x = belt.x; x <= router.x; ++x)
            for (const int y : {c - 1, c + 1})
                assert(!ship.building_at({x, y}));  // nothing else around them

        assert(!ship.can_send(belt, Direction::East));  // nothing there yet
        assert(ship.place(ItemKind::TransportBelt, belt, Direction::East) == BuildResult::Ok);
        assert(ship.can_send(belt, Direction::East));
        assert(!ship.can_send(belt, Direction::North) && !ship.can_send(belt, Direction::West));

        assert(ship.place(ItemKind::Junction, junction) == BuildResult::Ok);
        assert(ship.can_send(junction, Direction::East));    // the belt's, across
        assert(!ship.can_send(junction, Direction::North));  // nothing to its south
        assert(!ship.can_send(junction, Direction::West));   // the belt points away

        assert(ship.place(ItemKind::FilterSorter, sorter) == BuildResult::Ok);
        for (const Direction d : {Direction::North, Direction::East, Direction::South})
            assert(ship.can_send(sorter, d));
        assert(!ship.can_send(sorter, Direction::West));  // back the way it came

        assert(ship.place(ItemKind::Router, router) == BuildResult::Ok);
        for (const Direction d : {Direction::North, Direction::East, Direction::South, Direction::West})
            assert(ship.can_send(router, d));
    }
    {
        World world = tunnel_world();
        Ship& ship = world.flagship();
        const GridPos entrance{b1 + 6, c};
        const GridPos exit{b1 + 2, c};
        const GridPos hold{b1 + 3, c};
        assert(ship.place(ItemKind::BeltTunnel, entrance, Direction::West) == BuildResult::Ok);
        assert(ship.place(ItemKind::BeltTunnel, exit, Direction::West) == BuildResult::Ok);
        assert(ship.place(ItemKind::CargoHold, hold) == BuildResult::Ok);
        assert(tunnel_linked(ship, entrance, exit));
        assert(ship.can_send(exit, Direction::West));
        assert(!ship.can_send(exit, Direction::North));
        assert(!ship.can_send(entrance, Direction::West));  // its items go underground
        for (const Direction d : {Direction::North, Direction::East, Direction::South, Direction::West})
            assert(!ship.can_send(hold, d));
    }
}

// An unloader takes an item every kUnloaderTicks out of the cargo hold
// behind it, onto the belt in front, which carries them into the bridge.
void test_unloader_from_hold() {
    World world;
    Ship& ship = world.flagship();
    ship.stock().add(ItemKind::Unloader, 1);
    const GridPos hold{b1 + 4, c};
    const GridPos unloader{b1 + 3, c};
    assert(ship.place(ItemKind::CargoHold, hold) == BuildResult::Ok);
    assert(ship.place(ItemKind::Unloader, unloader, Direction::West) == BuildResult::Ok);
    for (int x = b1 + 1; x <= b1 + 2; ++x)
        assert(ship.place(ItemKind::TransportBelt, {x, c}, Direction::West) == BuildResult::Ok);
    stock_hold(ship, hold, ItemKind::IronPlate, 20);
    assert(ship.unload_source(unloader) == ship.building_at(hold));

    const int plates = ship.inventory().count(ItemKind::IronPlate);
    run(world, kTicksPerSecond);
    const int per_second = static_cast<int>(kTicksPerSecond / kUnloaderTicks);
    assert(hold_at(ship, hold).get_stored().count(ItemKind::IronPlate) == 20 - per_second);
    run(world, 10 * kTicksPerSecond);
    assert(hold_at(ship, hold).get_stored().total() == 0);
    assert(ship.inventory().count(ItemKind::IronPlate) == plates + 20);

    // It holds nothing: removing it refunds just itself.
    const Inventory before = ship.stock();
    assert(ship.remove_building(unloader) == BuildResult::Ok);
    assert(ship.stock().total() == before.total() + 1);
}

// With no filter, an unloader takes every kind in turn; with one, only that
// kind. Into a full cargo hold, it takes nothing.
void test_unloader_filter() {
    World world;
    Ship& ship = world.flagship();
    ship.stock().add({{ItemKind::Unloader, 1}, {ItemKind::CargoHold, 1}});
    const GridPos from{b1 + 4, c};
    const GridPos unloader{b1 + 3, c};
    const GridPos to{b1 + 1, c};
    assert(ship.place(ItemKind::CargoHold, from) == BuildResult::Ok);
    assert(ship.place(ItemKind::Unloader, unloader, Direction::West) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, to) == BuildResult::Ok);
    stock_hold(ship, from, ItemKind::Steel, 5);
    stock_hold(ship, from, ItemKind::Gear, 5);

    run(world, 2 * kUnloaderTicks);
    const Inventory& moved = hold_at(ship, to).get_stored();
    assert(moved.count(ItemKind::Steel) == 1 && moved.count(ItemKind::Gear) == 1);

    assert(ship.set_filter(unloader, ItemKind::Gear));
    run(world, 10 * kUnloaderTicks);
    assert(moved.count(ItemKind::Steel) == 1 && moved.count(ItemKind::Gear) == 5);
    const Inventory& left = hold_at(ship, from).get_stored();
    assert(left.count(ItemKind::Steel) == 4 && left.count(ItemKind::Gear) == 0);

    assert(ship.set_filter(unloader, std::nullopt));
    // Full: a full stack in every slot.
    stock_hold(ship, to, ItemKind::Steel, stack_size(ItemKind::Steel) - moved.count(ItemKind::Steel));
    stock_hold(ship, to, ItemKind::Gear, stack_size(ItemKind::Gear) - moved.count(ItemKind::Gear));
    stock_hold(ship, to, ItemKind::Glass, (kCargoSlots - 2) * stack_size(ItemKind::Glass));
    assert(moved.full());
    run(world, 10 * kUnloaderTicks);
    assert(left.count(ItemKind::Steel) == 4);
}

// From the bridge: one ingredient out to a fabricator until its input is
// full (missing the other, it never crafts). A filter for something the
// fabricator doesn't take moves nothing; with none, the kinds it won't take
// are passed over.
void test_unloader_from_bridge() {
    const GridPos unloader{b1 + 1, c};
    const GridPos fabricator_at{b1 + 2, c};
    World world;
    Ship& ship = world.flagship();
    ship = Ship::from_layout(starter_layout());
    ship.get_bridge().share_progress(std::make_shared<Progress>());
    ship.inventory().add(
        {{ItemKind::Unloader, 1}, {ItemKind::FabricatorMk1, 1}, {ItemKind::CopperPlate, 20}, {ItemKind::Gear, 5}});
    assert(ship.place(ItemKind::Unloader, unloader, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::FabricatorMk1, fabricator_at) == BuildResult::Ok);
    assert(ship.set_recipe(fabricator_at, recipe_for(ItemKind::Circuit)));
    assert(ship.unload_source(unloader) == &ship.get_bridge());
    const auto& fabricator = dynamic_cast<const Machine&>(*ship.building_at(fabricator_at));

    assert(ship.set_filter(unloader, ItemKind::Gear));
    run(world, kTicksPerSecond);
    assert(fabricator.get_input().total() == 0);

    assert(ship.set_filter(unloader, std::nullopt));
    run(world, 5 * kTicksPerSecond);
    assert(fabricator.get_input().count(ItemKind::CopperPlate) == kInputCrafts);
    assert(ship.inventory().count(ItemKind::CopperPlate) == 20 - kInputCrafts);
    assert(ship.inventory().count(ItemKind::Gear) == 5);
}

// Without storage behind it (nothing, or a belt), an unloader moves
// nothing, and a belt pointing into it can't hand it items.
void test_unloader_no_source() {
    World world;
    Ship& ship = world.flagship();
    ship.stock().add(ItemKind::Unloader, 1);
    const GridPos unloader{b1 + 3, c};
    const GridPos behind{b1 + 2, c};
    const GridPos hold{b1 + 4, c};
    assert(ship.place(ItemKind::Unloader, unloader, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, hold) == BuildResult::Ok);
    assert(!ship.unload_source(unloader));
    assert(!ship.unload_source(hold));  // not an unloader

    assert(ship.place(ItemKind::TransportBelt, behind, Direction::East) == BuildResult::Ok);
    assert(!ship.unload_source(unloader));
    assert(ship.insert_item(behind, {behind.x - 1, behind.y}, ItemKind::Gear));
    run(world, 4 * belt_cell_ticks());
    const std::vector<BeltItem>& items = belt_at(ship, behind).get_items();
    assert(items.size() == 1 && items.front().pos == kBeltLength);
    assert(hold_at(ship, hold).get_stored().total() == 0);
}

}  // namespace

int main() {
    test_belt_to_bridge();
    test_belt_jam();
    test_belt_sides();
    test_belt_item_sides();
    test_collector_feeds();
    test_machine_recipe();
    test_machine_output_full();
    test_chain();
    test_cargo_hold();
    test_sorter_straight();
    test_sorter_alternates();
    test_sorter_filter();
    test_sorter_chain();
    test_sorter_feeds();
    test_sorter_not_back_into_source();
    test_reverse_sorter();
    test_junction();
    test_junction_crossing();
    test_router();
    test_tunnel_carries();
    test_tunnel_links();
    test_tunnel_row();
    test_tunnel_alone();
    test_tunnel_relink();
    test_tunnel_remove_entrance();
    test_tunnel_sides();
    test_can_send();
    test_unloader_from_hold();
    test_unloader_filter();
    test_unloader_from_bridge();
    test_unloader_no_source();
    test_machine_recipes();
    std::puts("test_logistics: all passed");
    return 0;
}
