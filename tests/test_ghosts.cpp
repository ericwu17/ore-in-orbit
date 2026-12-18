// test_ghosts.cpp — headless tests for ghosts and removal marks (ghosts.h):
// where a ghost can be planned, the player building those in reach from
// their pack or the ship's bridge and removing marked buildings, pasting a
// blueprint as ghosts, undoing through ghosts and marks out of reach, and
// saving them.
#include "persistence/save_file.h"
#include "sim/blueprint.h"
#include "sim/build_history.h"
#include "sim/building.h"
#include "sim/events.h"
#include "sim/fleet.h"
#include "sim/ghosts.h"
#include "sim/player.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <cassert>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>

namespace {

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
}

BlueprintBuilding piece(ItemKind kind, GridPos at, Direction facing = Direction::North) {
    BlueprintBuilding b;
    b.kind = kind;
    b.offset = at;
    b.facing = facing;
    return b;
}

// The cell the player stands on.
GridPos player_cell(const World& world) {
    return cell_of(world.get_player().at);
}

// A bare hull cell of the flagship `dx` cells right of the player and `dy`
// below, which must be one.
GridPos bare(World& world, int dx, int dy) {
    const GridPos at = player_cell(world);
    const GridPos p{at.x + dx, at.y + dy};
    const Ship& ship = world.get_fleet().flagship().ship;
    assert(ship.has_hull(p) && !ship.building_at(p));
    return p;
}

// Puts the player on the flagship's cell `p`.
void stand_at(World& world, GridPos p) {
    Player player = world.get_player();
    player.at = {p.x * kPlayerUnits + kPlayerUnits / 2, p.y * kPlayerUnits + kPlayerUnits / 2};
    world.set_player(player);
}

void test_where_ghosts_go() {
    World world;
    const Ship& ship = world.get_fleet().flagship().ship;
    Plans plans;
    const GridPos p = bare(world, 2, 2);
    assert(plans.plan(ship, piece(ItemKind::TransportBelt, p, Direction::East)) == BuildResult::Ok);
    assert(plans.ghost_at(p) && plans.ghost_at(p)->facing == Direction::East);
    // Not over another ghost, nor off the hull.
    assert(plans.can_plan(ship, ItemKind::TransportBelt, p, Direction::North) == BuildResult::Occupied);
    assert(plans.can_plan(ship, ItemKind::TransportBelt, {0, 0}, Direction::North) == BuildResult::NoHull);
    // A 2x2 collector over the belt's cell is in the way too.
    assert(plans.can_plan(ship, ItemKind::AsteroidCollector, {p.x - 1, p.y - 1}, Direction::North) ==
           BuildResult::Occupied);
    assert(plans.unplan(p) && !plans.ghost_at(p) && plans.empty());
    // Not over a building, unless it's marked to go.
    assert(plans.can_plan(ship, ItemKind::TransportBelt, ship.placement_order().front(), Direction::North) ==
           BuildResult::Occupied);
    assert(!plans.mark(ship, ship.placement_order().front()));  // the bridge can't go
}

void test_building_in_reach() {
    World world;
    Fleet& fleet = world.get_fleet();
    FleetShip& flag = fleet.flagship();
    Inventory& pack = fleet.get_pack().get_inventory();
    const int belts = pack.count(ItemKind::TransportBelt);
    assert(belts > 0);

    // In reach: built within a tenth of a second, from the pack, saying
    // where (the drone's beams play there).
    world.take_events();
    const GridPos near = bare(world, 3, 1);
    assert(flag.plans.plan(flag.ship, piece(ItemKind::TransportBelt, near, Direction::West)) == BuildResult::Ok);
    run(world, kPlanTicks);
    const Building* built = flag.ship.building_anchored_at(near);
    assert(built && built->facing() == Direction::West && !flag.plans.ghost_at(near));
    assert(pack.count(ItemKind::TransportBelt) == belts - 1);
    {
        const std::vector<Event> events = world.take_events();
        assert(events.size() == 1 && events[0].kind == EventKind::GhostBuilt && events[0].ship == flag.id);
        assert(events[0].x == near.x && events[0].y == near.y && events[0].w == 1 && events[0].h == 1);
    }

    // Out of reach: it waits for the player to walk over.
    const GridPos far = bare(world, kPlayerReach + 4, 1);
    assert(flag.plans.plan(flag.ship, piece(ItemKind::TransportBelt, far)) == BuildResult::Ok);
    run(world, kTicksPerSecond);
    assert(!flag.ship.building_at(far) && flag.plans.ghost_at(far));
    stand_at(world, {far.x - 2, far.y});
    run(world, kPlanTicks);
    assert(flag.ship.building_at(far) && flag.plans.empty());

    // With none in the pack, from the ship's bridge; with none there either,
    // it stays a ghost.
    const GridPos next = {far.x, far.y + 1};
    pack.take(ItemKind::TransportBelt, pack.count(ItemKind::TransportBelt));
    flag.ship.inventory().add(ItemKind::TransportBelt);
    assert(flag.plans.plan(flag.ship, piece(ItemKind::TransportBelt, next)) == BuildResult::Ok);
    assert(flag.plans.plan(flag.ship, piece(ItemKind::TransportBelt, {next.x, next.y + 1})) == BuildResult::Ok);
    assert(flag.plans.lacking(pack, flag.ship.inventory()).size() == 1);
    run(world, kTicksPerSecond);
    assert(flag.ship.inventory().count(ItemKind::TransportBelt) == 0);
    assert(flag.plans.get_ghosts().size() == 1);
    const std::vector<ItemStack> lacking = flag.plans.lacking(pack, flag.ship.inventory());
    assert(lacking.size() == 1 && lacking[0].kind == ItemKind::TransportBelt && lacking[0].count == 1);

    // A marked building in reach is removed into the pack, with what it held.
    assert(flag.plans.mark(flag.ship, far) && flag.plans.marked(far));
    world.take_events();
    run(world, kPlanTicks);
    assert(!flag.ship.building_at(far) && !flag.plans.marked(far));
    {
        const std::vector<Event> events = world.take_events();
        assert(events.size() == 1 && events[0].kind == EventKind::MarkRemoved);
        assert(events[0].x == far.x && events[0].y == far.y && events[0].w == 1 && events[0].h == 1);
    }
    assert(pack.count(ItemKind::TransportBelt) == 1);
    // ...and the ghost left waiting takes that belt next.
    run(world, kPlanTicks);
    assert(flag.plans.empty());
}

void test_ghost_waits_on_a_mark() {
    World world;
    FleetShip& flag = world.get_fleet().flagship();
    const GridPos p = bare(world, 2, 1);
    assert(flag.ship.place(ItemKind::TransportBelt, p, Direction::North) == BuildResult::Ok);
    assert(flag.plans.can_plan(flag.ship, ItemKind::TransportBelt, p, Direction::East) == BuildResult::Occupied);
    assert(flag.plans.mark(flag.ship, p));
    assert(flag.plans.plan(flag.ship, piece(ItemKind::TransportBelt, p, Direction::East)) == BuildResult::Ok);
    run(world, kPlanTicks * 2);
    assert(flag.ship.building_anchored_at(p)->facing() == Direction::East && flag.plans.empty());
}

void test_paste_as_ghosts() {
    World world;
    FleetShip& flag = world.get_fleet().flagship();
    Blueprint bp;
    bp.size = {3, 1};
    bp.buildings = {piece(ItemKind::TransportBelt, {0, 0}, Direction::East),
                    piece(ItemKind::TransportBelt, {1, 0}, Direction::East),
                    piece(ItemKind::TransportBelt, {2, 0}, Direction::East)};
    const GridPos at = bare(world, kPlayerReach + 3, 2);
    // Needs nothing in the pack.
    world.get_fleet().get_pack().get_inventory() = Inventory{};
    const PastePlan plan = paste_ghosts(flag.ship, flag.plans, bp, at);
    assert(plan.blocked == 0 && flag.plans.get_ghosts().size() == 3);
    // All or nothing: one more over them doesn't fit, and changes nothing.
    Blueprint turned = rotated_cw(bp);
    const PastePlan blocked = paste_ghosts(flag.ship, flag.plans, turned, {at.x + 1, at.y - 1});
    assert(blocked.blocked == 1 && flag.plans.get_ghosts().size() == 3);
    // The same again is all done already.
    assert(paste_ghosts(flag.ship, flag.plans, bp, at).blocked == 0 && flag.plans.get_ghosts().size() == 3);
}

void test_undo_through_plans() {
    World world;
    FleetShip& flag = world.get_fleet().flagship();
    const int id = flag.id;
    const ReachTest reach = [&](GridPos min, GridSize size) { return world.player_reaches(id, min, size); };
    BuildHistory history;
    const GridPos start = player_cell(world);

    // Built in reach, then undone from far away: marked, and removed once
    // the player is back.
    const GridPos p = bare(world, 2, 1);
    history.touch(flag.ship, p);
    assert(flag.ship.place(ItemKind::TransportBelt, p, Direction::East) == BuildResult::Ok);
    assert(history.commit(flag.ship, &flag.plans));
    stand_at(world, {start.x + kPlayerReach + 8, start.y});
    UndoOutcome undone = history.undo(flag.ship, flag.plans, reach);
    assert(undone.result == UndoResult::Ok && undone.marks == 1 && flag.plans.marked(p));
    assert(flag.ship.building_at(p));
    stand_at(world, start);
    run(world, kPlanTicks);
    assert(!flag.ship.building_at(p));

    // Removed in reach, then undone from far away: a ghost, with its
    // settings, built once the player is back.
    assert(flag.ship.place(ItemKind::TransportBelt, p, Direction::South) == BuildResult::Ok);
    history.touch(flag.ship, p);
    assert(flag.ship.remove_building(p) == BuildResult::Ok);
    history.commit(flag.ship, &flag.plans);
    stand_at(world, {start.x + kPlayerReach + 8, start.y});
    undone = history.undo(flag.ship, flag.plans, reach);
    assert(undone.result == UndoResult::Ok && undone.ghosts == 1);
    assert(flag.plans.ghost_at(p) && flag.plans.ghost_at(p)->facing == Direction::South);
    assert(describe(undone).find("walk there") != std::string::npos);
    stand_at(world, start);
    run(world, kPlanTicks);
    assert(flag.ship.building_anchored_at(p)->facing() == Direction::South);

    // A paste of ghosts, undone: the ghosts go, and what was built of them
    // already comes down (in reach) or is marked (out of it).
    Blueprint bp;
    bp.size = {2, 1};
    bp.buildings = {piece(ItemKind::TransportBelt, {0, 0}, Direction::East),
                    piece(ItemKind::TransportBelt, {1, 0}, Direction::East)};
    const GridPos at = bare(world, -3, 2);
    history.commit(flag.ship, &flag.plans);
    for (const BlueprintBuilding& b : bp.buildings)
        history.touch_ghost(flag.plans, {at.x + b.offset.x, at.y + b.offset.y});
    assert(paste_ghosts(flag.ship, flag.plans, bp, at).blocked == 0);
    history.commit(flag.ship, &flag.plans);
    run(world, kPlanTicks);  // one built, one left
    assert(flag.ship.building_at(at) || flag.ship.building_at({at.x + 1, at.y}));
    assert(flag.plans.get_ghosts().size() == 1);
    undone = history.undo(flag.ship, flag.plans, reach);
    assert(undone.result == UndoResult::Ok && flag.plans.empty());
    assert(!flag.ship.building_at(at) && !flag.ship.building_at({at.x + 1, at.y}));

    // Marking, undone: unmarked.
    assert(flag.ship.place(ItemKind::TransportBelt, at, Direction::North) == BuildResult::Ok);
    history.touch_mark(flag.ship, flag.plans, at);
    assert(flag.plans.mark(flag.ship, at));
    history.commit(flag.ship, &flag.plans);
    undone = history.undo(flag.ship, flag.plans, reach);
    assert(undone.result == UndoResult::Ok && !flag.plans.marked(at));
}

void test_save_round_trip() {
    World world;
    FleetShip& flag = world.get_fleet().flagship();
    const GridPos far = bare(world, kPlayerReach + 4, 1);
    BlueprintBuilding collector = piece(ItemKind::AsteroidCollector, {far.x, far.y - 3});
    collector.target = ItemKind::CopperOre;
    assert(flag.plans.plan(flag.ship, piece(ItemKind::TransportBelt, far, Direction::West)) == BuildResult::Ok);
    assert(flag.plans.plan(flag.ship, collector) == BuildResult::Ok);
    const GridPos marked{far.x, far.y + 2};
    world.get_fleet().get_pack().get_inventory().add(ItemKind::TransportBelt);
    assert(flag.ship.place(ItemKind::TransportBelt, marked, Direction::North) == BuildResult::Ok);
    assert(flag.plans.mark(flag.ship, marked));

    std::ostringstream out;
    write_save(out, "Test ship", 1'700'000'000, world);
    std::istringstream in(out.str());
    std::string error;
    const std::optional<LoadedSave> loaded = read_save(in, error);
    assert(loaded && error.empty());
    const Plans& plans = loaded->world.get_fleet().flagship().plans;
    assert(plans.get_ghosts() == flag.plans.get_ghosts());
    assert(plans.get_marks() == flag.plans.get_marks());
    assert(plans.ghost_at({far.x + 1, far.y - 2})->target == ItemKind::CopperOre);
}

}  // namespace

int main() {
    test_where_ghosts_go();
    test_building_in_reach();
    test_ghost_waits_on_a_mark();
    test_paste_as_ghosts();
    test_undo_through_plans();
    test_save_round_trip();
    std::printf("test_ghosts: all passed\n");
    return 0;
}
