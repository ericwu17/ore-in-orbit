// test_fleet.cpp — headless tests for the fleet: building a ship in a
// layout from its cost, docking ships and moving items across docks, the
// active bridge of a docked group, every ship ticking, and the delivery
// progress every ship shares.
#include "sim/building.h"
#include "sim/fleet.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <optional>
#include <vector>

namespace {

// The starter layout's bridge on the grid.
GridPos bridge_pos() {
    return layout_to_grid(starter_layout(), starter_layout().bridge);
}
// The cell just east of the bridge's east side, on a starter layout's hull.
const GridPos kBesideBridge{bridge_pos().x + kBridgeSize, bridge_pos().y};

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
}

// Launches a ship in the starter layout from ship `from` (the flagship by
// default), paying for it; returns its id.
int launch_from(World& world, std::optional<int> from = std::nullopt) {
    Fleet& fleet = world.get_fleet();
    const int builder = from.value_or(fleet.flagship().id);
    fleet.find(builder)->ship.stock().add(starter_layout().cost);
    int id = 0;
    assert(fleet.launch(builder, starter_layout(), &id) == FleetResult::Ok);
    return id;
}

// Puts one `kind` on the first free cell of `ship` where it fits, from its
// stock; returns the cell.
GridPos place_somewhere(Ship& ship, ItemKind kind) {
    ship.stock().add(kind, 1);
    for (int y = 0; y < ship.size(); ++y)
        for (int x = 0; x < ship.size(); ++x)
            if (ship.can_place(kind, {x, y}) == BuildResult::Ok) {
                assert(ship.place(kind, {x, y}) == BuildResult::Ok);
                return {x, y};
            }
    assert(false && "no room on the ship");
    return {};
}

void test_new_game() {
    const World world;
    const Fleet& fleet = world.get_fleet();
    assert(fleet.get_ships().size() == 1);
    assert(fleet.flagship().name == "Flagship" && fleet.flagship().sector == 0);
    assert(&world.flagship().get_bridge().get_progress() == &fleet.get_progress());
    assert(fleet.get_docks().empty() && fleet.flagship().active);
}

// Every layout has a docking port on each side, kDockLanes lanes on the
// hull's edge, closed, which can't be removed.
void test_ports() {
    for (const ShipLayout& layout : all_layouts()) {
        Ship ship = Ship::from_layout(layout);
        for (const DockSide side : kDockSides)
            for (int lane = 0; lane < kDockLanes; ++lane) {
                const GridPos p = ship.port_cell(side, lane);
                assert(ship.has_hull(p));
                // On the edge: no hull beyond it, nor to either side of the
                // jutting port, beyond its ends.
                assert(!ship.has_hull(neighbor(p, outward_of(side))));
                const Direction along = side == DockSide::Left || side == DockSide::Right ? Direction::South : Direction::East;
                if (lane == 0)
                    assert(!ship.has_hull(neighbor(p, rotated_cw(rotated_cw(along)))));
                if (lane == kDockLanes - 1)
                    assert(!ship.has_hull(neighbor(p, along)));
                assert(ship.port(side, lane).get_outward() == outward_of(side));
                assert(ship.port(side, lane).get_mode() == PortMode::Off);
                assert(ship.remove_building(p) == BuildResult::NotRemovable);
            }
        assert(ship.built_count() == 0);
    }
}

void test_launch() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int flagship = fleet.flagship().id;
    const ShipLayout& skiff = starter_layout();
    assert(!skiff.tech);  // the Skiff is there from the start
    Inventory& inv = world.flagship().inventory();
    inv = Inventory{};
    assert(fleet.can_launch(flagship, skiff) == FleetResult::NotEnoughForLayout);
    assert(fleet.launch(99, skiff) == FleetResult::NoSuchShip);
    assert(fleet.get_ships().size() == 1);

    inv.add(skiff.cost);
    inv.add(ItemKind::Gear, 7);  // left alone
    int id = 0;
    assert(fleet.launch(flagship, skiff, &id) == FleetResult::Ok);
    assert(id != flagship);
    // The cost is used up, and nothing else.
    assert(inv.total() == 7 && inv.count(ItemKind::Gear) == 7);
    const FleetShip* launched = fleet.find(id);
    assert(launched && launched->name == "Ship " + std::to_string(id));
    assert(launched->sector == fleet.flagship().sector);

    // The layout's hull, bridge, engines and ports, and an empty inventory.
    const Ship& ship = launched->ship;
    assert(ship.get_layout() == &skiff);
    assert(ship.hull_count() == layout_hull_count(skiff));
    assert(ship.building_anchored_at(bridge_pos()) == &ship.get_bridge());
    assert(ship.thrusters().size() == skiff.engines.size());
    assert(ship.placement_order().size() == 1 + skiff.engines.size() + 4 * kDockLanes);
    assert(ship.inventory().total() == 0);

    // Docked to the right of the ship that built it, whose bridge stays the
    // active one.
    const Dock* dock = fleet.dock_on(flagship, DockSide::Right);
    assert(dock && dock->left == flagship && dock->right == id);
    assert(fleet.group(id) == (std::vector<int>{flagship, id}));
    assert(fleet.active_of(id) == flagship && !launched->active);

    // The next one goes on its left, and the one after at the right end.
    const int third = launch_from(world);
    assert(third != id && third != flagship);
    assert(fleet.group(flagship) == (std::vector<int>{third, flagship, id}));
    const int fourth = launch_from(world);
    assert(fleet.group(flagship) == (std::vector<int>{third, flagship, id, fourth}));
    assert(fleet.active_of(fourth) == flagship);
}

// Bigger layouts unlock with the techs.
void test_layout_unlocks() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int flagship = fleet.flagship().id;
    const ShipLayout& hauler = *find_layout("hauler");
    assert(hauler.tech);
    world.flagship().inventory().add(hauler.cost);
    assert(fleet.launch(flagship, hauler) == FleetResult::LayoutLocked);
    for (std::size_t t = 0; t <= *hauler.tech; ++t)
        fleet.get_progress().grant(t);
    assert(fleet.get_progress().bought(*hauler.tech));
    int id = 0;
    assert(fleet.launch(flagship, hauler, &id) == FleetResult::Ok);
    assert(fleet.find(id)->ship.get_layout() == &hauler);
    assert(fleet.find(id)->ship.thrusters().size() == hauler.engines.size());
}

// What docks with what, and undocking.
void test_dock_rules() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_from(world);
    assert(fleet.undock(a, b) && !fleet.docked(a) && !fleet.docked(b));
    assert(!fleet.undock(a, b));
    assert(fleet.can_dock(a, a) == FleetResult::SameShip);
    assert(fleet.can_dock(a, 99) == FleetResult::NoSuchShip);
    fleet.find(b)->sector = 3;
    assert(fleet.can_dock(a, b) == FleetResult::OtherSector);
    fleet.find(b)->sector = fleet.flagship().sector;

    // Either way round, a right port to a left one.
    assert(fleet.dock(b, a) == FleetResult::Ok);
    assert(fleet.group(a) == (std::vector<int>{b, a}));
    assert(fleet.can_dock(b, a) == FleetResult::PortTaken);
    // A ring isn't a row.
    assert(fleet.can_dock(a, b) == FleetResult::SameGroup);
    // A third one can join at either end, but not where a port is taken.
    const int c = launch_from(world, a);  // goes on a's right, free
    assert(fleet.group(a) == (std::vector<int>{b, a, c}));
    assert(fleet.can_dock(c, b) == FleetResult::SameGroup);
    fleet.undock_all(a);
    assert(!fleet.docked(a) && !fleet.docked(b) && !fleet.docked(c));
    // Undocked, each is its own active bridge again.
    assert(fleet.find(a)->active && fleet.find(b)->active && fleet.find(c)->active);
}

// The group's view puts each ship's left port just right of the last one's
// right port, row for row.
void test_group_view() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        fleet.get_progress().grant(t);
    world.flagship().inventory().add(find_layout("hauler")->cost);
    int b = 0;
    assert(fleet.launch(a, *find_layout("hauler"), &b) == FleetResult::Ok);
    const std::vector<GroupMember> view = fleet.group_view(b);
    assert(view.size() == 2 && view[0].id == a && view[1].id == b);
    assert(view[0].offset.x == 0 && view[0].offset.y == 0);
    for (int lane = 0; lane < kDockLanes; ++lane) {
        const GridPos l = fleet.find(a)->ship.port_cell(DockSide::Right, lane);
        const GridPos r = fleet.find(b)->ship.port_cell(DockSide::Left, lane);
        assert(r.x + view[1].offset.x == l.x + 1 && r.y + view[1].offset.y == l.y);
    }
}

// Docked ships can't jump.
void test_docked_no_jump() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_from(world);
    const int next_door = world.get_map().at(0).neighbors.front();
    assert(world.can_jump(a, next_door) == JumpResult::Docked);
    assert(world.jump(a, next_door) == JumpResult::Docked);
    assert(fleet.undock(a, b));
    assert(world.can_jump(a, next_door) == JumpResult::Ok);
}

// Building on any ship of a group takes from the active bridge, and
// removing gives back to it; picking another bridge moves that.
void test_active_bridge() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_from(world);
    Ship& flag = fleet.find(a)->ship;
    Ship& second = fleet.find(b)->ship;
    flag.inventory() = Inventory{};
    flag.inventory().add(ItemKind::TransportBelt, 2);
    assert(&second.stock() == &flag.inventory());
    assert(second.place(ItemKind::TransportBelt, kBesideBridge) == BuildResult::Ok);
    assert(flag.inventory().count(ItemKind::TransportBelt) == 1 && second.inventory().total() == 0);

    assert(fleet.set_active(b));
    assert(fleet.active_of(a) == b && !fleet.find(a)->active);
    assert(&flag.stock() == &second.inventory());
    assert(second.remove_building(kBesideBridge) == BuildResult::Ok);
    assert(second.inventory().count(ItemKind::TransportBelt) == 1);
    // The flagship builds from there too now.
    assert(flag.place(ItemKind::TransportBelt, kBesideBridge) == BuildResult::Ok);
    assert(second.inventory().count(ItemKind::TransportBelt) == 0);
    // Undocked, each builds from its own again.
    assert(fleet.undock(a, b));
    assert(&flag.stock() == &flag.inventory() && &second.stock() == &second.inventory());
}

// A lane open to the right carries what the left ship belts into its end
// across, onto the right ship's belts; closing it (undocking) refunds what
// was on it.
void test_lane_moves_items() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_from(world);
    Ship& flag = fleet.find(a)->ship;
    Ship& second = fleet.find(b)->ship;
    const GridPos out = flag.port_cell(DockSide::Right, 0);
    const GridPos in = second.port_cell(DockSide::Left, 0);
    // An unloader out of the flagship's bridge, along its row to the port...
    const int row = out.y;
    const int bridge_right = bridge_pos().x + kBridgeSize;  // first cell east of it
    flag.inventory().add(ItemKind::Unloader, 1);
    flag.inventory().add(ItemKind::TransportBelt, 40);
    assert(flag.place(ItemKind::Unloader, {bridge_right, row}, Direction::East) == BuildResult::Ok);
    assert(flag.set_filter({bridge_right, row}, ItemKind::IronPlate));
    for (int x = bridge_right + 1; x < out.x; ++x)
        assert(flag.place(ItemKind::TransportBelt, {x, row}, Direction::East) == BuildResult::Ok);
    // ...and from the second ship's port along its row into its bridge,
    // built from the flagship's bridge (the active one).
    for (int x = in.x + 1; x < bridge_pos().x; ++x)
        assert(second.place(ItemKind::TransportBelt, {x, in.y}, Direction::East) == BuildResult::Ok);
    flag.inventory().add(ItemKind::IronPlate, 30);
    const int plates = flag.inventory().count(ItemKind::IronPlate);

    // Closed, nothing crosses.
    run(world, 30 * kTicksPerSecond);
    assert(second.inventory().count(ItemKind::IronPlate) == 0);
    // The belts into a closed port's end don't feed it.
    assert(second.port(DockSide::Left, 0).get_items().empty());

    assert(fleet.set_lane(a, b, 0, Lane::ToRight));
    assert(flag.port(DockSide::Right, 0).get_mode() == PortMode::Out);
    assert(second.port(DockSide::Left, 0).get_mode() == PortMode::In);
    run(world, 30 * kTicksPerSecond);
    const int moved = second.inventory().count(ItemKind::IronPlate);
    assert(moved > 0);
    // Nothing lost: what left the flagship's bridge is aboard the second, or
    // on the way.
    const auto on_belts = [&](const Ship& ship) {
        int n = 0;
        for (const GridPos p : ship.placement_order())
            if (const auto* belt = dynamic_cast<const Conveyor*>(ship.building_anchored_at(p)))
                n += static_cast<int>(belt->get_items().size());
        return n;
    };
    assert(flag.inventory().count(ItemKind::IronPlate) + moved + on_belts(flag) + on_belts(second) == plates);

    // Undocking closes the lanes and gives back what was on them.
    assert(fleet.undock(a, b));
    assert(flag.port(DockSide::Right, 0).get_mode() == PortMode::Off);
    assert(second.port(DockSide::Left, 0).get_mode() == PortMode::Off);
    assert(flag.inventory().count(ItemKind::IronPlate) + second.inventory().count(ItemKind::IronPlate) +
               on_belts(flag) + on_belts(second) ==
           plates);
}

// A provider makes deliveries at home only; what any ship's providers
// deliver counts, and its points buy techs for every ship.
void test_shared_progress() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int to = launch_from(world);
    Ship& second = fleet.find(to)->ship;
    const Progress& progress = fleet.get_progress();
    const std::size_t first = 0;
    const Delivery delivery = progress.delivery(first);

    const GridPos at = place_somewhere(second, ItemKind::Provider);
    auto& provider = dynamic_cast<Provider&>(*second.building_anchored_at(at));
    for (const ItemStack& s : delivery.wants)
        while (progress.delivered(first, s.kind) < s.count) {
            if (provider.accepts(s.kind))
                provider.receive(s.kind);
            run(world, 1);
        }
    assert(progress.done(first));
    Progress& flagship_progress = world.flagship().get_bridge().get_progress();
    assert(flagship_progress.points() == delivery.points);
    flagship_progress.add_points(all_techs()[tech_index("Steelworks")].cost);
    assert(flagship_progress.buy(tech_index("Steelworks")));
    assert(progress.unlocked(ItemKind::Steel));
}

// Every ship ticks, not just the flagship.
void test_every_ship_ticks() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int id = launch_from(world);
    Bridge& bridge = fleet.find(id)->ship.get_bridge();
    bridge.get_inventory().add(ItemKind::IronPlate, 2);
    const Recipe& gear = *recipe_for(ItemKind::Gear);
    assert(bridge.queue_craft(gear));
    run(world, gear.ticks);
    assert(bridge.get_inventory().count(ItemKind::Gear) == 1);
}

void test_rename() {
    World world;
    Fleet& fleet = world.get_fleet();
    assert(fleet.rename(fleet.flagship().id, "Ark"));
    assert(fleet.flagship().name == "Ark");
    assert(!fleet.rename(99, "Nobody"));
}

}  // namespace

int main() {
    test_new_game();
    test_ports();
    test_launch();
    test_layout_unlocks();
    test_dock_rules();
    test_group_view();
    test_docked_no_jump();
    test_active_bridge();
    test_lane_moves_items();
    test_shared_progress();
    test_every_ship_ticks();
    test_rename();
    std::puts("test_fleet: all passed");
    return 0;
}
