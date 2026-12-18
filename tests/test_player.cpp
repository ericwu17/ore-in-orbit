// test_player.cpp — headless tests for the player (player.h): where a new
// game starts them, walking the hull and stopping at its edge, crossing a
// docked port into another ship, riding along when their ship undocks, how
// far they reach, and saving where they stand.
#include "persistence/save_file.h"
#include "sim/building.h"
#include "sim/fleet.h"
#include "sim/player.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include "nlohmann/json.hpp"

#include <cassert>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>

namespace {

GridPos bridge_pos() {
    return layout_to_grid(starter_layout(), starter_layout().bridge);
}

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
}

// Walks the player `dx`, `dy` for `ticks` ticks, then stops them.
void walk_for(World& world, int dx, int dy, Tick ticks) {
    world.set_walk(dx, dy);
    run(world, ticks);
    world.set_walk(0, 0);
}

int launch_docked(World& world) {
    Fleet& fleet = world.get_fleet();
    const int builder = fleet.flagship().id;
    fleet.find(builder)->ship.stock().add(starter_layout().cost);
    int id = 0;
    assert(fleet.launch(builder, starter_layout(), &id) == FleetResult::Ok);
    assert(fleet.docked(id));
    return id;
}

std::string save_text(const World& world) {
    std::ostringstream out;
    write_save(out, "Test ship", 1'700'000'000, world);
    return out.str();
}

std::optional<LoadedSave> load_text(const std::string& text, std::string& error) {
    std::istringstream in(text);
    return read_save(in, error);
}

void test_spawn() {
    const World world;
    const Player& p = world.get_player();
    assert(p.ship == world.get_fleet().flagship().id);
    // Just below the bridge, in the middle of it.
    const GridPos cell = cell_of(p.at);
    assert(cell.x == bridge_pos().x + kBridgeSize / 2);
    assert(cell.y == bridge_pos().y + kBridgeSize);
    assert(world.flagship().has_hull(cell));
}

void test_point_transforms() {
    for (int turns = 0; turns < 4; ++turns) {
        const Placement at{turns, {7, -3}};
        const UnitPos p{1234, 567};
        assert(local_point(at, place_point(at, p)) == p);
        // A cell's middle lands in the cell Placement::cell puts it in.
        const GridPos c{5, 9};
        const UnitPos middle{c.x * kPlayerUnits + kPlayerUnits / 2, c.y * kPlayerUnits + kPlayerUnits / 2};
        assert(cell_of(place_point(at, middle)) == at.cell(c));
    }
}

void test_walks_and_stops_at_the_edge() {
    World world;
    const UnitPos start = world.get_player().at;
    // A second at walking pace: 8 cells.
    walk_for(world, 1, 0, kTicksPerSecond);
    assert(world.get_player().at.x == start.x + 8 * kPlayerUnits);
    assert(world.get_player().at.y == start.y);
    assert(world.get_player().facing == Direction::East);
    // Walking left for a long time stops at the hull's edge: still on hull.
    walk_for(world, -1, 0, 30 * kTicksPerSecond);
    const Player& p = world.get_player();
    assert(world.flagship().has_hull(cell_of(p.at)));
    assert(!world.flagship().has_hull(cell_of({p.at.x - kPlayerUnits, p.at.y})) ||
           !world.flagship().has_hull(cell_of({p.at.x - kPlayerHalfSize - 1, p.at.y})));
    // Every corner of the square is still on hull.
    assert(can_stand(world.get_fleet(), world.get_fleet().group_view(p.ship),
                     *player_on(p, world.get_fleet(), world.get_fleet().group(p.ship).front())));
    // A diagonal isn't faster.
    World diag;
    const UnitPos s = diag.get_player().at;
    walk_for(diag, 1, -1, 10);
    assert(diag.get_player().at.x - s.x == 10 * kPlayerDiagonalSpeed);
}

void test_crosses_a_dock() {
    World world;
    const int flagship = world.get_fleet().flagship().id;
    const int other = launch_docked(world);
    // The new ship docks on the flagship's right: walk right, level with
    // the port (the bridge's middle), until well across.
    Player p = world.get_player();
    p.at.y = (bridge_pos().y + kBridgeSize / 2) * kPlayerUnits;
    world.set_player(p);
    walk_for(world, 1, 0, 20 * kTicksPerSecond);
    assert(world.get_player().ship == other);
    // Undocking leaves them on the ship they stand on.
    assert(world.get_fleet().undock(other));
    run(world, 1);
    assert(world.get_player().ship == other);
    // Without the dock, they can't walk back.
    walk_for(world, -1, 0, 20 * kTicksPerSecond);
    assert(world.get_player().ship == other);
    (void)flagship;
}

void test_reach() {
    World world;
    const int ship = world.get_fleet().flagship().id;
    const GridPos at = cell_of(world.get_player().at);
    assert(world.player_reaches(ship, at, {1, 1}));
    assert(world.player_reaches(ship, {at.x + kPlayerReach, at.y}, {1, 1}));
    assert(!world.player_reaches(ship, {at.x + kPlayerReach + 2, at.y}, {1, 1}));
    // A big building is in reach if any of its cells is.
    assert(world.player_reaches(ship, {at.x + kPlayerReach, at.y - 3}, {6, 6}));
    // The bridge is a building: the player stands just below it.
    assert(world.player_reaches_building(ship, bridge_pos()));
    assert(!world.player_reaches_building(ship, {at.x + 1, at.y}) || world.flagship().building_at({at.x + 1, at.y}));
    // A ship not in their group is out of reach, wherever it is.
    const int other = launch_docked(world);
    assert(world.get_fleet().undock(other));
    assert(!world.player_reaches(other, {0, 0}, {kShipGridSize, kShipGridSize}));
}

void test_save_round_trip() {
    World world;
    walk_for(world, 1, 1, 37);
    const std::string text = save_text(world);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(text, error);
    assert(loaded && error.empty());
    assert(loaded->world.get_player() == world.get_player());

    // A save without a player (from before it) starts them by the bridge.
    nlohmann::json j = nlohmann::json::parse(text);
    j["world"].erase("player");
    const std::optional<LoadedSave> old = load_text(j.dump(), error);
    assert(old);
    assert(old->world.get_player() == World().get_player());
    // So does one standing off the hull.
    j = nlohmann::json::parse(text);
    j["world"]["player"]["x"] = 0;
    j["world"]["player"]["y"] = 0;
    const std::optional<LoadedSave> off = load_text(j.dump(), error);
    assert(off && off->world.get_player() == World().get_player());
}

// Taking from and putting into a bridge or cargo hold, by hand, in reach.
void test_take_and_put() {
    World world;
    const int ship = world.get_fleet().flagship().id;
    Inventory& pack = world.get_fleet().get_pack().get_inventory();
    Inventory& bridge = world.flagship().inventory();
    const GridPos b = bridge_pos();
    const int fuel = bridge.count(ItemKind::FuelCell);
    assert(fuel > 5 && pack.count(ItemKind::FuelCell) == 0);
    assert(world.take_items(ship, b, ItemKind::FuelCell, 5) == 5);
    assert(pack.count(ItemKind::FuelCell) == 5 && bridge.count(ItemKind::FuelCell) == fuel - 5);
    // No more than there is.
    assert(world.take_items(ship, b, ItemKind::Gear, 5) == 0);
    assert(world.put_items(ship, b, ItemKind::FuelCell, 100) == 5);
    assert(pack.count(ItemKind::FuelCell) == 0 && bridge.count(ItemKind::FuelCell) == fuel);
    // A cargo hold takes no more than it has room for.
    const GridPos at = cell_of(world.get_player().at);
    const GridPos hold{at.x + 2, at.y};
    assert(world.flagship().place(ItemKind::CargoHold, hold) == BuildResult::Ok);
    const int room = kCargoSlots * stack_size(ItemKind::Steel);
    pack.add(ItemKind::Steel, room + 10);
    assert(world.put_items(ship, hold, ItemKind::Steel, room + 10) == room);
    assert(pack.count(ItemKind::Steel) == 10);
    assert(world.take_items(ship, {hold.x + 1, hold.y + 1}, ItemKind::Steel, 3) == 3);
    // Nothing else is storage; and nothing out of reach.
    assert(!world.storage_in_reach(ship, at));
    walk_for(world, -1, 0, 3 * kTicksPerSecond);
    assert(world.take_items(ship, hold, ItemKind::Steel, 3) == 0);
    assert(world.take_items(ship, b, ItemKind::FuelCell, 3) == 0);
}

// Saves from before the pack: every building in the bridges goes into it.
void test_old_save_fills_the_pack() {
    World world;
    world.flagship().inventory().add(ItemKind::Router, 4);
    const std::string text = save_text(world);
    nlohmann::json j = nlohmann::json::parse(text);
    j["world"]["fleet"].erase("pack");
    std::string error;
    const std::optional<LoadedSave> old = load_text(j.dump(), error);
    assert(old && error.empty());
    const Inventory& pack = old->world.get_fleet().get_pack().get_inventory();
    assert(pack.count(ItemKind::Router) == 4);
    assert(old->world.flagship().inventory().count(ItemKind::Router) == 0);
    // Fuel stays in the bridge.
    assert(old->world.flagship().inventory().count(ItemKind::FuelCell) ==
           world.flagship().inventory().count(ItemKind::FuelCell));
}

}  // namespace

int main() {
    test_spawn();
    test_point_transforms();
    test_walks_and_stops_at_the_edge();
    test_crosses_a_dock();
    test_reach();
    test_save_round_trip();
    test_take_and_put();
    test_old_save_fills_the_pack();
    std::puts("test_player: all passed");
    return 0;
}
