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
    assert(fleet.get_docks().empty());
    // The starting kit is in the player's pack, but for the bridge's fuel.
    assert(fleet.get_pack().get_inventory().count(ItemKind::TransportBelt) > 0);
    assert(world.flagship().inventory().count(ItemKind::TransportBelt) == 0);
    assert(world.flagship().inventory().count(ItemKind::FuelCell) > 0);
    assert(fleet.get_pack().get_inventory().count(ItemKind::FuelCell) == 0);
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
    Inventory& inv = world.flagship().stock();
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

    // Docked to the right of the ship that built it.
    const Dock* dock = fleet.dock_on(flagship, DockSide::Right);
    assert(dock && dock->a == flagship && dock->b == id);
    assert(fleet.group(id) == (std::vector<int>{flagship, id}));
    (void)launched;

    // The next ones go on its left, below it, then above it, each upright;
    // with all four of its ports taken, beside another of the group.
    const int third = launch_from(world);
    assert(third != id && third != flagship);
    assert(fleet.dock_on(flagship, DockSide::Left)->on(third, DockSide::Right));
    const int fourth = launch_from(world);
    assert(fleet.dock_on(flagship, DockSide::Bottom)->on(fourth, DockSide::Top));
    const int fifth = launch_from(world);
    assert(fleet.dock_on(flagship, DockSide::Top)->on(fifth, DockSide::Bottom));
    const int sixth = launch_from(world);
    assert(fleet.docked(sixth) && fleet.group(flagship).size() == 6);
    for (const GroupMember& m : fleet.group_view(flagship))
        assert(m.at.turns == 0);
    assert(fleet.group(flagship).front() == flagship);
}

// Launching at a spot the player picked: every free port of the group, by
// each of the new ship's ports where it fits, and docking there.
void test_launch_spots() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int flagship = fleet.flagship().id;
    const ShipLayout& skiff = starter_layout();
    // A lone ship: each of its four ports, by each of the new one's.
    std::vector<LaunchSpot> spots = fleet.launch_spots(flagship, skiff);
    assert(!spots.empty());
    for (const LaunchSpot& spot : spots) {
        assert(spot.to == flagship);
        // The preview puts the new ship's port face to face with the one
        // it docks to.
        const std::optional<Placement> at = fleet.launch_preview(flagship, skiff, spot);
        assert(at);
        const Ship ship = Ship::from_layout(skiff);
        const Direction out = outward_of(spot.to_side);
        const GridPos facing = neighbor(fleet.flagship().ship.port_cell(spot.to_side, 0), out);
        bool any = false;
        for (int lane = 0; lane < kDockLanes; ++lane)
            any = any || at->cell(ship.port_cell(spot.side, lane)) == facing;
        assert(any);
    }
    // Upright on its left (its own right port to the flagship's left) is one.
    const LaunchSpot left{flagship, DockSide::Left, DockSide::Right};
    assert(std::find(spots.begin(), spots.end(), left) != spots.end());
    assert(fleet.launch_preview(flagship, skiff, left)->turns == 0);
    // Turned (its bow port to the flagship's left) is another.
    const LaunchSpot turned{flagship, DockSide::Left, DockSide::Top};
    assert(std::find(spots.begin(), spots.end(), turned) != spots.end());
    assert(fleet.launch_preview(flagship, skiff, turned)->turns != 0);

    fleet.flagship().ship.stock().add(skiff.cost);
    int id = 0;
    assert(fleet.launch(flagship, skiff, &id, turned) == FleetResult::Ok);
    const Dock* dock = fleet.dock_on(flagship, DockSide::Left);
    assert(dock && dock->on(id, DockSide::Top));
    // That port is taken now: no spot there, and launching there fails
    // without taking the cost.
    spots = fleet.launch_spots(flagship, skiff);
    for (const LaunchSpot& spot : spots)
        assert(!(spot.to == flagship && spot.to_side == DockSide::Left) && !(spot.to == id && spot.to_side == DockSide::Top));
    // The new ship's free ports are spots too.
    assert(std::any_of(spots.begin(), spots.end(), [&](const LaunchSpot& s) { return s.to == id; }));
    fleet.flagship().ship.stock().add(skiff.cost);
    assert(fleet.launch(flagship, skiff, nullptr, left) == FleetResult::PortTaken);
    assert(fleet.flagship().ship.stock().has(skiff.cost));
    assert(fleet.get_ships().size() == 2);
    // A spot on a ship outside the group is no spot.
    assert(fleet.launch(flagship, skiff, nullptr, LaunchSpot{99, DockSide::Left, DockSide::Right}) ==
           FleetResult::NoSuchShip);
}

// Bigger layouts unlock with the techs.
void test_layout_unlocks() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int flagship = fleet.flagship().id;
    const ShipLayout& hauler = *find_layout("hauler");
    assert(hauler.tech);
    world.flagship().stock().add(hauler.cost);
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
    assert(fleet.undock(b) && !fleet.docked(a) && !fleet.docked(b));
    assert(!fleet.undock(b));
    assert(fleet.can_dock(a, a) == FleetResult::SameShip);
    assert(fleet.can_dock(a, 99) == FleetResult::NoSuchShip);
    fleet.find(b)->sector = 3;
    assert(fleet.can_dock(a, b) == FleetResult::OtherSector);
    fleet.find(b)->sector = fleet.flagship().sector;

    // Either way round, a right port to a left one.
    assert(fleet.dock(b, a) == FleetResult::Ok);
    // The oldest ship comes first, upright.
    assert(fleet.group(a) == (std::vector<int>{a, b}));
    assert(fleet.can_dock(b, a) == FleetResult::PortTaken);
    // Two ships of one group never dock again.
    assert(fleet.can_dock(a, b) == FleetResult::SameGroup);
    // A third one can join, but not where a port is taken.
    const int c = launch_from(world, a);  // goes on a's right, free
    assert(fleet.group(a) == (std::vector<int>{a, b, c}));
    assert(fleet.can_dock(c, b) == FleetResult::SameGroup);
    fleet.undock(a);
    assert(!fleet.docked(a) && !fleet.docked(b) && !fleet.docked(c));
}

// The group's view puts each ship's left port just right of the last one's
// right port, row for row.
void test_group_view() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        fleet.get_progress().grant(t);
    world.flagship().stock().add(find_layout("hauler")->cost);
    int b = 0;
    assert(fleet.launch(a, *find_layout("hauler"), &b) == FleetResult::Ok);
    const std::vector<GroupMember> view = fleet.group_view(b);
    assert(view.size() == 2 && view[0].id == a && view[1].id == b);
    assert(view[0].at == Placement{} && view[1].at.turns == 0);
    for (int lane = 0; lane < kDockLanes; ++lane) {
        const GridPos l = fleet.find(a)->ship.port_cell(DockSide::Right, lane);
        const GridPos r = fleet.find(b)->ship.port_cell(DockSide::Left, lane);
        assert(view[1].at.cell(r) == neighbor(l, Direction::East));
    }
}

// Launches a ship in layout `id` from the flagship, then undocks it; returns
// its id.
int launch_loose(World& world, const char* id) {
    Fleet& fleet = world.get_fleet();
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        fleet.get_progress().grant(t);
    const ShipLayout& layout = *find_layout(id);
    fleet.flagship().ship.stock().add(layout.cost);
    int launched = 0;
    assert(fleet.launch(fleet.flagship().id, layout, &launched) == FleetResult::Ok);
    fleet.undock(launched);
    return launched;
}

// Where ship `id` goes in its group's frame.
Placement placed(const Fleet& fleet, int id) {
    for (const GroupMember& m : fleet.group_view(id))
        if (m.id == id)
            return m.at;
    assert(false);
    return {};
}

// Turning cells, steps and directions, and placements, undo and compose.
void test_turns() {
    for (int t = 0; t < 4; ++t) {
        const Placement p{t, {5, -7}};
        for (const GridPos c : {GridPos{0, 0}, GridPos{3, 9}, GridPos{-2, 4}}) {
            assert(p.local(p.cell(c)) == c);
            // A cell's neighbor turns with it.
            for (const Direction d : {Direction::North, Direction::East, Direction::South, Direction::West})
                assert(p.cell(neighbor(c, d)) == neighbor(p.cell(c), p.direction(d)));
        }
        assert(p.local_direction(p.direction(Direction::East)) == Direction::East);
        const Placement q{(t + 1) % 4, {-3, 2}};
        const GridPos c{4, 1};
        assert(p.then(q).cell(c) == q.cell(p.cell(c)));
    }
    assert(turn_cell({0, 0}, 1) == (GridPos{-1, 0}));
    assert(turn_direction(Direction::North, 1) == Direction::East);
    // Facing ports on opposite sides number their lanes the same way; a right
    // port facing a bow port, the other way along.
    assert(dock_lane_across(DockSide::Right, DockSide::Left, 1) == 1);
    assert(dock_lane_across(DockSide::Bottom, DockSide::Top, 0) == 0);
    assert(dock_lane_across(DockSide::Right, DockSide::Top, 0) == kDockLanes - 1);
    assert(dock_lane_across(DockSide::Right, DockSide::Right, 1) == kDockLanes - 2);
}

// Any port docks to any other: the second ship turns so the two face each
// other, lane to lane, and its lanes carry items across.
void test_turned_dock() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_loose(world, "skiff");
    assert(!fleet.docked(a) && !fleet.docked(b));
    assert(fleet.dock(a, DockSide::Right, b, DockSide::Top) == FleetResult::Ok);
    // b's bow faces west, toward a: turned three quarters.
    const Placement pb = placed(fleet, b);
    assert(placed(fleet, a) == Placement{} && pb.turns == 3);
    const Ship& sa = fleet.find(a)->ship;
    const Ship& sb = fleet.find(b)->ship;
    for (int lane = 0; lane < kDockLanes; ++lane)
        assert(pb.cell(sb.port_cell(DockSide::Top, kDockLanes - 1 - lane)) ==
               neighbor(sa.port_cell(DockSide::Right, lane), Direction::East));
    assert(fleet.dock_on(b, DockSide::Top) == fleet.dock_on(a, DockSide::Right));
    // Lanes as each ship's port numbers them.
    assert(fleet.set_port_lane(a, DockSide::Right, 0, PortMode::Out));
    assert(fleet.port_lane(a, DockSide::Right, 0) == PortMode::Out);
    assert(fleet.port_lane(b, DockSide::Top, kDockLanes - 1) == PortMode::In);
    assert(sb.port(DockSide::Top, kDockLanes - 1).get_mode() == PortMode::In);
    assert(sb.port(DockSide::Top, 0).get_mode() == PortMode::Off);
    assert(fleet.set_port_lane(b, DockSide::Top, 1, PortMode::Out));
    assert(sa.port(DockSide::Right, kDockLanes - 2).get_mode() == PortMode::In);

    // An item put on a's sending lane ends up on b's lane facing it (with
    // nothing past it, it waits there).
    Ship& ma = fleet.find(a)->ship;
    DockPort& from = ma.port(DockSide::Right, 0);
    assert(from.has_room_at(0));
    from.insert(ItemKind::IronPlate, 0);
    run(world, kTicksPerSecond);
    assert(from.get_items().empty());
    assert(sb.port(DockSide::Top, kDockLanes - 1).get_items().size() == 1);

    // Undocking either ship.
    assert(fleet.undock(b) && !fleet.docked(a) && !fleet.docked(b));
}

// Ships that would overlap don't dock; when two groups dock, every other
// pair of free ports facing each other docks too, and two ships of one group
// never dock again.
void test_dock_geometry() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_loose(world, "skiff");
    const int c = launch_loose(world, "skiff");
    const int d = launch_loose(world, "skiff");
    // a b
    // c d
    assert(fleet.dock(a, b) == FleetResult::Ok);
    assert(fleet.dock(a, DockSide::Bottom, c, DockSide::Top) == FleetResult::Ok);
    assert(fleet.dock(c, d) == FleetResult::Ok);
    // b's stern and d's bow met: docked, closed.
    const Dock* closing = fleet.dock_on(b, DockSide::Bottom);
    assert(closing && closing->on(d, DockSide::Top));
    for (const Lane l : closing->lanes)
        assert(l == Lane::Off);
    assert(fleet.group(a).size() == 4);
    assert(fleet.can_dock(b, DockSide::Left, c, DockSide::Right) == FleetResult::PortTaken);
    assert(fleet.can_dock(b, DockSide::Right, c, DockSide::Left) == FleetResult::SameGroup);
    // Undocking one of a ring takes it out whole, from both its neighbours.
    assert(fleet.undock(b) && !fleet.docked(b));
    assert(fleet.group(d) == (std::vector<int>{a, c, d}));
    assert(!fleet.dock_on(a, DockSide::Right) && !fleet.dock_on(d, DockSide::Top));
    // Back in, both its ports that meet the group dock again.
    assert(fleet.dock(a, b) == FleetResult::Ok);
    closing = fleet.dock_on(b, DockSide::Bottom);
    assert(closing && closing->on(d, DockSide::Top));
    // Undocked from a, b leaves alone: d still meets a through c.
    assert(fleet.undocking_with(b, a) == (std::vector<int>{b}));
    assert(fleet.undock_from(b, a) && !fleet.docked(b));
    assert(fleet.group(a).size() == 3 && !fleet.dock_on(d, DockSide::Top));
    assert(fleet.dock(a, b) == FleetResult::Ok && fleet.dock_on(b, DockSide::Bottom));
    // Undocking the ship whose ports meet two others splits nothing else.
    assert(fleet.undock(d));
    assert(fleet.group(a).size() == 3 && fleet.group(d) == (std::vector<int>{d}));
    assert(!fleet.dock_on(b, DockSide::Bottom) && !fleet.dock_on(c, DockSide::Right));

    // A frigate docked above a, a skiff above b: their sterns would overlap.
    World other;
    Fleet& f2 = other.get_fleet();
    const int p = f2.flagship().id;
    const int q = launch_loose(other, "skiff");
    const int frigate = launch_loose(other, "frigate");
    const int r = launch_loose(other, "skiff");
    assert(f2.dock(p, q) == FleetResult::Ok);
    assert(f2.dock(q, DockSide::Top, r, DockSide::Bottom) == FleetResult::Ok);
    assert(f2.can_dock(p, DockSide::Top, frigate, DockSide::Bottom) == FleetResult::Collides);
    assert(f2.dock(p, DockSide::Top, frigate, DockSide::Bottom) == FleetResult::Collides);
    assert(!f2.docked(frigate));
    // Once the skiff leaves, it fits.
    assert(f2.undock(r));
    assert(f2.dock(p, DockSide::Top, frigate, DockSide::Bottom) == FleetResult::Ok);
}

// Undocking a ship from another takes along the ships docked on through
// it: a b c in a line, b undocked from a leaves with c.
void test_undock_from() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_loose(world, "skiff");
    const int c = launch_loose(world, "skiff");
    assert(fleet.dock(a, b) == FleetResult::Ok);
    assert(fleet.dock(b, c) == FleetResult::Ok);
    assert(fleet.set_port_lane(a, DockSide::Right, 0, PortMode::Out));
    assert(fleet.set_port_lane(b, DockSide::Right, 0, PortMode::Out));
    // Only ships docked to each other.
    assert(!fleet.undock_from(c, a) && !fleet.undock_from(a, a));
    assert(fleet.undocking_with(c, a).empty() && fleet.undocking_with(a, a).empty());
    // What would leave, without leaving.
    assert(fleet.undocking_with(b, a) == (std::vector<int>{b, c}));
    assert(fleet.undocking_with(b, c) == (std::vector<int>{b, a}));
    assert(fleet.undocking_with(c, b) == (std::vector<int>{c}));
    assert(fleet.group(a).size() == 3);
    assert(fleet.undock_from(b, a));
    assert(!fleet.docked(a) && fleet.group(b) == (std::vector<int>{b, c}));
    // The lanes between the parts close; those within stay as they were.
    assert(fleet.find(a)->ship.port(DockSide::Right, 0).get_mode() == PortMode::Off);
    assert(fleet.port_lane(b, DockSide::Right, 0) == PortMode::Out);
    // The other way about, a leaves on its own.
    assert(fleet.dock(a, b) == FleetResult::Ok);
    assert(fleet.undock_from(a, b) && !fleet.docked(a) && fleet.group(b).size() == 2);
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
    assert(fleet.undock(b));
    assert(world.can_jump(a, next_door) == JumpResult::Ok);
}

// Building on any ship, docked or not, takes from the player's pack, and
// removing gives back to it; the bridges are left alone.
void test_pack() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    const int b = launch_from(world);
    Ship& flag = fleet.find(a)->ship;
    Ship& second = fleet.find(b)->ship;
    Inventory& pack = fleet.get_pack().get_inventory();
    pack = Inventory{};
    pack.add(ItemKind::TransportBelt, 2);
    flag.inventory().add(ItemKind::TransportBelt, 5);
    assert(&second.stock() == &pack && &flag.stock() == &pack);
    assert(second.place(ItemKind::TransportBelt, kBesideBridge) == BuildResult::Ok);
    assert(pack.count(ItemKind::TransportBelt) == 1 && second.inventory().total() == 0);
    assert(flag.inventory().count(ItemKind::TransportBelt) == 5);
    assert(fleet.undock(b));
    world.advance_tick();
    assert(&second.stock() == &pack);
    assert(second.remove_building(kBesideBridge) == BuildResult::Ok);
    assert(pack.count(ItemKind::TransportBelt) == 2);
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
    flag.stock().add(ItemKind::Unloader, 1);
    flag.stock().add(ItemKind::TransportBelt, 40);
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

    assert(fleet.set_lane(a, b, 0, Lane::AToB));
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
    assert(fleet.undock(b));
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

// A provider feeds the act's requisitions before the quotas: a good both
// want goes to the requisition, even when the quota was posted first (as
// every act's are after the first).
void test_requisitions_first() {
    World world;
    Fleet& fleet = world.get_fleet();
    Progress& progress = fleet.get_progress();
    // Act 1 made, so act 2's requisitions come after the quotas.
    for (const std::size_t d : progress.open_deliveries())
        if (progress.delivery(d).act == 0)
            for (const ItemStack& want : progress.delivery(d).wants)
                progress.deliver(d, want.kind, progress.wanted(d, want.kind));
    assert(progress.act() == 1);
    std::optional<std::size_t> req;
    std::optional<std::size_t> quota;
    std::optional<ItemKind> kind;
    for (const std::size_t q : progress.open_deliveries())
        for (const std::size_t r : progress.open_deliveries())
            for (const ItemStack& want : progress.delivery(r).wants)
                if (!kind && q < r && progress.delivery(r).act >= 0 && progress.delivery(q).act < 0 &&
                    progress.wanted(q, want.kind) > 0) {
                    req = r;
                    quota = q;
                    kind = want.kind;
                }
    assert(kind && "a quota posted before a requisition, wanting one of its goods");

    Ship& ship = world.flagship();
    const GridPos at = place_somewhere(ship, ItemKind::Provider);
    auto& provider = dynamic_cast<Provider&>(*ship.building_anchored_at(at));
    // Every requisition's want of it, then the quota's.
    const auto requisitions_want = [&] {
        int n = 0;
        for (const std::size_t d : progress.open_deliveries())
            if (progress.delivery(d).act >= 0)
                n += progress.wanted(d, *kind);
        return n;
    };
    const auto feed = [&](int n) {
        for (int fed = 0; fed < n; run(world, 1))
            if (provider.accepts(*kind)) {
                provider.receive(*kind);
                ++fed;
            }
        run(world, kTicksPerSecond);
    };
    feed(requisitions_want());
    assert(requisitions_want() == 0);
    assert(progress.delivered(*quota, *kind) == 0);
    feed(1);
    assert(progress.delivered(*quota, *kind) == 1);
}

// Every ship ticks, not just the flagship.
void test_every_ship_ticks() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int id = launch_from(world);
    const GridPos at = place_somewhere(fleet.find(id)->ship, ItemKind::AsteroidCollector);
    run(world, 3 * kTicksPerSecond);
    assert(!fleet.find(id)->ship.building_at(at)->contents().empty());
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
    test_launch_spots();
    test_layout_unlocks();
    test_dock_rules();
    test_group_view();
    test_turns();
    test_turned_dock();
    test_dock_geometry();
    test_undock_from();
    test_docked_no_jump();
    test_pack();
    test_lane_moves_items();
    test_shared_progress();
    test_requisitions_first();
    test_every_ship_ticks();
    test_rename();
    std::puts("test_fleet: all passed");
    return 0;
}
