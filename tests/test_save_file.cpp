// test_save_file.cpp — headless tests for saving a game as JSON and loading
// it back: every building's state survives the round trip, a loaded game
// carries on exactly as the original would have, and damaged or foreign
// files are refused with a reason (never an assert).
#include "persistence/save_file.h"
#include "sim/building.h"
#include "sim/fleet.h"
#include "sim/recipes.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/tutorial.h"
#include "sim/war.h"
#include "sim/world.h"

#include "nlohmann/json.hpp"

#include <cassert>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>
#include <string>

using Json = nlohmann::ordered_json;

namespace {

// Rows near the middle of the grid, through the bridge; and a column east
// of it, on the starting hull, with room for a 10x13 patch.
constexpr int c = kShipGridSize / 2;
const int x0 = layout_to_grid(starter_layout(), starter_layout().bridge).x + kBridgeSize + 3;
// The starting ship's first engine.
const GridPos kEngine = layout_to_grid(starter_layout(), starter_layout().engines.front());

// The quota lines: the yards, and stores.
constexpr int kYards = 0;
constexpr int kStores = 1;

// The index of `progress`'s delivery named `name` (which must be one).
std::size_t named(const Progress& progress, std::string_view name) {
    for (std::size_t d = 0; d < progress.delivery_count(); ++d)
        if (progress.delivery(d).name == name)
            return d;
    assert(false && "no delivery by that name");
    return progress.delivery_count();
}

void run(World& world, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        world.advance_tick();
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

const Recipe& recipe_named(const char* name) {
    for (const Recipe& r : all_recipes())
        if (std::string(recipe_name(r)) == name)
            return r;
    assert(false && "no such recipe");
    return all_recipes().front();
}

// A ship with one of everything that holds state, part way through running:
// a collector (aimed at silica) feeding belts into a cargo hold, an empty
// cargo hold, a filter sorter with items queued on the belt into it, two machines
// mid-craft, a west-facing express belt, a junction and a router holding
// items, and the bridge hand-crafting, part way through a delivery; an
// engine (ion thruster) part charged; and a second ship, with cargo on
// its way to it.
World busy_world() {
    World world;
    world.flagship().stock().add({{ItemKind::TransportBelt, 10},
                                      {ItemKind::ExpressBelt, 1},
                                      {ItemKind::FilterSorter, 1},
                                      {ItemKind::Junction, 1},
                                      {ItemKind::Router, 1},
                                      {ItemKind::CargoHold, 1},
                                      {ItemKind::Refinery, 1}});
    // Two techs granted (the refinery's recipes need them) and one bought,
    // the first act's first requisition made and some way into the second,
    // two of the yards' quotas made (so a third posted), the stores
    // quotas' goods picked, and points to spend.
    Progress& progress = world.flagship().get_bridge().get_progress();
    assert(progress.grant(tech_index("Steelworks")) && progress.grant(tech_index("Refining")));
    const std::vector<std::size_t> act = progress.act_requisitions(0);
    assert(progress.complete(act[0]));
    progress.add_points(7);
    assert(!progress.deliver(act[1], progress.delivery(act[1]).wants.front().kind, 3));
    for (int i = 0; i < 2; ++i)
        assert(progress.complete(*progress.quota_current(kYards)));
    assert(progress.choose_goods(kStores, ItemKind::Glass));
    assert(progress.buy(tech_index("Structures")));  // spent: less to spend than earned
    Ship& ship = world.flagship();

    assert(ship.place(ItemKind::AsteroidCollector, {x0, c - 6}) == BuildResult::Ok);
    assert(ship.set_collector_target({x0, c - 6}, ItemKind::Silica));
    for (int x = x0 + 2; x <= x0 + 4; ++x)
        assert(ship.place(ItemKind::TransportBelt, {x, c - 6}, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, {x0 + 5, c - 6}) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, {x0 + 8, c - 6}) == BuildResult::Ok);
    // The engines spent, and 3 fuel cells left to go into the first.
    ship.burn_thrusters();
    ship.inventory().take(ItemKind::FuelCell, ship.inventory().count(ItemKind::FuelCell));
    ship.inventory().add(ItemKind::FuelCell, 3);

    assert(ship.place(ItemKind::TransportBelt, {x0 + 2, c - 2}, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::FilterSorter, {x0 + 3, c - 2}) == BuildResult::Ok);
    assert(ship.set_filter({x0 + 3, c - 2}, ItemKind::IronOre));
    assert(ship.insert_item({x0 + 2, c - 2}, {x0 + 1, c - 2}, ItemKind::Silica));

    assert(ship.place(ItemKind::SolarFurnace, {x0, c}) == BuildResult::Ok);
    assert(ship.set_recipe({x0, c}, &recipe_named("Iron plate")));

    assert(ship.place(ItemKind::Refinery, {x0 + 5, c + 2}) == BuildResult::Ok);
    assert(ship.set_recipe({x0 + 5, c + 2}, &recipe_named("Silicon")));

    assert(ship.place(ItemKind::ExpressBelt, {x0 + 3, c + 4}, Direction::West) == BuildResult::Ok);
    assert(ship.insert_item({x0 + 3, c + 4}, {x0 + 4, c + 4}, ItemKind::Glass));

    // A junction into a router, which has nowhere to pass its item on: both
    // keep what they hold.
    assert(ship.place(ItemKind::Junction, {x0 + 6, c + 6}) == BuildResult::Ok);
    assert(ship.place(ItemKind::Router, {x0 + 7, c + 6}) == BuildResult::Ok);
    assert(ship.insert_item({x0 + 7, c + 6}, {x0 + 8, c + 6}, ItemKind::Gear));
    for (int i = 0; i < 2; ++i)
        assert(ship.insert_item({x0 + 6, c + 6}, {x0 + 5, c + 6}, ItemKind::Steel));

    // Long enough for the first catch to ride the belts into the cargo hold.
    run(world, 250);
    // Fed only now, so both machines are mid-craft when the game is saved.
    for (int i = 0; i < 2; ++i)
        assert(ship.insert_item({x0, c}, {x0 - 1, c}, ItemKind::IronOre));
    for (int i = 0; i < 2; ++i) {
        assert(ship.insert_item({x0 + 5, c + 2}, {x0 + 4, c + 2}, ItemKind::Silica));
        assert(ship.insert_item({x0 + 5, c + 2}, {x0 + 4, c + 2}, ItemKind::Carbon));
    }
    Fleet& fleet = world.get_fleet();
    assert(fleet.get_pack().queue_craft(recipe_named("Gear")));
    assert(fleet.get_pack().queue_craft(recipe_named("Gear")));

    // A second ship, renamed, docked with two lanes open, and a belt into
    // one of them.
    ship.stock().add(starter_layout().cost);
    int launched = 0;
    assert(fleet.launch(fleet.flagship().id, starter_layout(), &launched) == FleetResult::Ok);
    assert(fleet.rename(launched, "Tender"));
    assert(fleet.set_lane(fleet.flagship().id, launched, 1, Lane::AToB));
    assert(fleet.set_lane(fleet.flagship().id, launched, 3, Lane::BToA));
    const GridPos port = ship.port_cell(DockSide::Right, 1);
    ship.stock().add(ItemKind::TransportBelt, 1);
    assert(ship.place(ItemKind::TransportBelt, {port.x - 1, port.y}, Direction::East) == BuildResult::Ok);
    assert(ship.insert_item({port.x - 1, port.y}, {port.x - 2, port.y}, ItemKind::Gear));
    run(world, 10);
    return world;
}

// Every item has its own saved name, so each one loads back as what was
// saved; so does every recipe.
void test_names() {
    World world;
    Inventory& inv = world.flagship().inventory();
    inv = Inventory{};
    for (int i = 0; i < kItemKindCount; ++i)
        inv.add(static_cast<ItemKind>(i), i + 1);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(save_text(world), error);
    assert(loaded);
    for (int i = 0; i < kItemKindCount; ++i)
        assert(loaded->world.flagship().inventory().count(static_cast<ItemKind>(i)) == i + 1);

    std::set<std::string> recipes;
    for (const Recipe& r : all_recipes())
        assert(recipes.insert(recipe_name(r)).second);
}

// Save, load and save again: the same text, so nothing was lost.
void test_round_trip() {
    const World world = busy_world();
    const Ship& ship = world.flagship();
    // Everything is mid-flight.
    assert(world.get_fleet().get_pack().craft_queue().size() == 2);
    assert(dynamic_cast<const Machine&>(*ship.building_at({x0, c})).crafting());
    assert(dynamic_cast<const Machine&>(*ship.building_at({x0 + 5, c + 2})).crafting());
    assert(dynamic_cast<const CargoHold&>(*ship.building_at({x0 + 5, c - 6})).get_stored().total() > 0);

    const std::string text = save_text(world);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(text, error);
    if (!loaded)
        std::fprintf(stderr, "round trip refused: %s\n", error.c_str());
    assert(loaded && error.empty());
    assert(loaded->header.name == "Test ship");
    assert(loaded->header.saved_at == 1'700'000'000);
    assert(loaded->header.played == world.get_tick());
    assert(loaded->world.get_tick() == world.get_tick());
    assert(save_text(loaded->world) == text);

    // Spot checks through the public API.
    const Ship& copy = loaded->world.flagship();
    assert(copy.get_layout() == &starter_layout());
    assert(copy.hull_count() == ship.hull_count());
    assert(copy.get_bridge().get_inventory().count(ItemKind::TransportBelt) ==
           ship.inventory().count(ItemKind::TransportBelt));
    const auto* sorter = dynamic_cast<const Sorter*>(copy.building_at({x0 + 3, c - 2}));
    assert(sorter && sorter->get_filter() == ItemKind::IronOre);
    const auto* belt = dynamic_cast<const Conveyor*>(copy.building_at({x0 + 3, c + 4}));
    assert(belt && belt->facing() == Direction::West && belt->get_items().size() == 1);
    const auto* junction = dynamic_cast<const Junction*>(copy.building_at({x0 + 6, c + 6}));
    assert(junction && junction->lane(Direction::East).size() == 2);
    const auto* router = dynamic_cast<const Router*>(copy.building_at({x0 + 7, c + 6}));
    assert(router && router->get_held() == ItemKind::Gear && router->get_came_from() == Direction::East);
    const auto* thruster = dynamic_cast<const Thruster*>(copy.building_at({kEngine.x + 1, kEngine.y + 2}));
    assert(thruster && thruster->get_fuel() == 3);
    // The same star map.
    assert(loaded->world.get_map().size() == world.get_map().size());
    assert(loaded->world.get_map().at(3).name == world.get_map().at(3).name);

    // The fleet: both ships share the loaded progress.
    const Fleet& fleet = loaded->world.get_fleet();
    assert(fleet.get_ships().size() == 2);
    const FleetShip& tender = *fleet.get_ships()[1];
    assert(tender.name == "Tender");
    assert(&tender.ship.get_bridge().get_progress() == &fleet.get_progress());
    assert(&copy.get_bridge().get_progress() == &fleet.get_progress());
    // The deliveries posted, as they were.
    const Progress& was = world.get_fleet().get_progress();
    const Progress& now = fleet.get_progress();
    assert(now.delivery_count() == was.delivery_count());
    for (std::size_t d = 0; d < was.delivery_count(); ++d) {
        const Delivery& a = was.delivery(d);
        const Delivery& b = now.delivery(d);
        assert(a.name == b.name && a.act == b.act && a.req == b.req && a.line == b.line && a.number == b.number);
        assert(a.points == b.points && a.wants == b.wants);
        assert(was.done(d) == now.done(d));
        for (const ItemStack& s : a.wants)
            assert(was.delivered(d, s.kind) == now.delivered(d, s.kind));
    }
    const std::vector<std::size_t> act = now.act_requisitions(0);
    assert(now.delivered(act[1], now.delivery(act[1]).wants.front().kind) == 3);
    assert(now.done(act[0]) && now.open(act[1]) && now.act() == 0);
    assert(now.quotas_made(kYards) == 2 && now.delivery(*now.quota_current(kYards)).number == 3);
    assert(now.chosen_goods(kStores) == ItemKind::Glass && !now.chosen_goods(kYards));
    assert(now.points() == was.points() && now.earned() == was.earned() && now.earned() > now.points());
    assert(now.bought(tech_index("Refining")) && !now.bought(tech_index("Logistics")));
    assert(fleet.get_docks().size() == 1 && world.get_fleet().get_docks().size() == 1);
    assert(fleet.get_docks()[0].lanes == world.get_fleet().get_docks()[0].lanes);
    assert(fleet.get_pack().get_inventory() == world.get_fleet().get_pack().get_inventory());
    assert(fleet.get_pack().craft_queue().size() == 2);
}

// A loaded game carries on exactly as the original does.
void test_determinism() {
    World world = busy_world();
    std::string error;
    std::optional<LoadedSave> loaded = load_text(save_text(world), error);
    assert(loaded);
    run(world, 1'000);
    run(loaded->world, 1'000);
    assert(save_text(loaded->world) == save_text(world));
}

void test_header_only() {
    World world;
    run(world, 42);
    std::istringstream in(save_text(world));
    std::string error;
    const std::optional<SaveHeader> header = read_save_header(in, error);
    assert(header && header->name == "Test ship" && header->played == 42);
}

Json& fleet(Json& save) { return save["world"]["fleet"]; }
Json& sectors(Json& save) { return save["world"]["star_map"]["sectors"]; }
Json& progress(Json& save) { return fleet(save)["progress"]; }
Json& first_ship(Json& save) { return fleet(save)["ships"][0]; }
Json& ship_json(Json& save) { return first_ship(save)["ship"]; }
Json& buildings(Json& save) { return ship_json(save)["buildings"]; }
Json& bridge(Json& save) { return buildings(save)[0]; }
// The player's pack.
Json& pack(Json& save) { return save["world"]["fleet"]["pack"]; }
// The starter layout's engines, after the bridge.
Json& engine(Json& save, std::size_t i) { return buildings(save)[1 + i]; }

// A hand-written save: a ship in the starter layout, with just its bridge
// and engines, and the buildings below placed east and north-east of the
// bridge, on its hull.
static_assert(kBridgeSize == 6, "the hand-written saves below place things around a 6x6 bridge");
Json minimal() {
    Json save = Json::parse(R"({
        "format": "ore-in-orbit-save", "version": 0, "name": "T", "saved_at": 0, "played": 0,
        "world": {"tick": 100,
          "star_map": {"sectors": [
            {"name": "Home", "x": 0, "y": 0, "neighbors": [1],
             "reserves": {"IronOre": 7000, "CopperOre": 1200, "Silica": 1100, "Carbon": 1700, "IridiumOre": 0},
             "visited": true},
            {"name": "Next door", "x": 10, "y": -5.5, "neighbors": [0],
             "reserves": {"IronOre": 0, "CopperOre": 2700, "Silica": 1650, "Carbon": 2550, "IridiumOre": 0},
             "visited": false}]},
          "fleet": {
            "next_ship_id": 2,
            "progress": {"deliveries": [], "line_goods": {}, "points": 0, "earned": 0, "techs": []},
            "ships": [{"id": 1, "name": "Flagship", "sector": 0, "ship": {
                "layout": "skiff",
                "buildings": [
                    {"kind": "Bridge", "x": 0, "y": 0, "facing": "North", "output_side": 0,
                     "inventory": {}}
                ]}}],
            "docks": [],
            "pack": {"inventory": {}, "queue": []}}}})");
    save["version"] = kSaveVersion;
    const ShipLayout& layout = starter_layout();
    const GridPos at = layout_to_grid(layout, layout.bridge);
    assert(at == (GridPos{61, 61}));  // the positions below assume it
    bridge(save)["x"] = at.x;
    bridge(save)["y"] = at.y;
    for (const GridPos e : layout.engines) {
        const GridPos p = layout_to_grid(layout, e);
        buildings(save).push_back(
            {{"kind", "IonThruster"}, {"x", p.x}, {"y", p.y}, {"facing", "North"}, {"output_side", 0}, {"fuel", 0}});
    }
    // Its docking ports, closed.
    const Ship ports = Ship::from_layout(layout);
    for (const DockSide side : {DockSide::Left, DockSide::Right})
        for (int lane = 0; lane < kDockLanes; ++lane) {
            const GridPos p = ports.port_cell(side, lane);
            const char* out = side == DockSide::Left ? "West" : "East";
            buildings(save).push_back({{"kind", "DockingPort"}, {"x", p.x}, {"y", p.y}, {"facing", out},
                                       {"output_side", 0}, {"outward", out}, {"mode", "off"},
                                       {"items", Json::array()}});
        }
    return save;
}

bool loads(const std::string& text) {
    std::string error;
    const bool ok = load_text(text, error).has_value();
    assert(ok == error.empty());
    return ok;
}

void refused(const std::string& text, const char* what) {
    if (loads(text)) {
        std::printf("test_save_file: loaded a save with %s\n", what);
        assert(false);
    }
}

// A copy of `save` changed by `edit`, refused for `what`.
template <typename Edit>
void refused_after(const Json& save, const char* what, Edit edit) {
    Json changed = save;
    edit(changed);
    refused(changed.dump(), what);
}

// Docks by any port, turned ships and a ring closed by ports that met,
// load back as saved; so does a version 15 dock (left ship to right one).
void test_turned_docks() {
    World world;
    Fleet& fleet = world.get_fleet();
    const int a = fleet.flagship().id;
    std::vector<int> ids;
    for (int i = 0; i < 3; ++i) {
        fleet.flagship().ship.stock().add(starter_layout().cost);
        int id = 0;
        assert(fleet.launch(a, starter_layout(), &id) == FleetResult::Ok);
        fleet.undock(id);
        ids.push_back(id);
    }
    // a b / c d, with c turned: docked by its left port to a's stern.
    assert(fleet.dock(a, ids[0]) == FleetResult::Ok);
    assert(fleet.dock(a, DockSide::Bottom, ids[1], DockSide::Left) == FleetResult::Ok);
    assert(fleet.set_port_lane(ids[1], DockSide::Left, 0, PortMode::Out));
    assert(fleet.dock(ids[0], DockSide::Top, ids[2], DockSide::Top) == FleetResult::Ok);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(save_text(world), error);
    assert(loaded && error.empty());
    const Fleet& back = loaded->world.get_fleet();
    assert(back.get_docks().size() == fleet.get_docks().size());
    for (std::size_t i = 0; i < fleet.get_docks().size(); ++i) {
        const Dock& x = fleet.get_docks()[i];
        const Dock& y = back.get_docks()[i];
        assert(x.a == y.a && x.b == y.b && x.a_side == y.a_side && x.b_side == y.b_side && x.lanes == y.lanes);
    }
    const std::vector<GroupMember> was = fleet.group_view(a);
    const std::vector<GroupMember> is = back.group_view(a);
    assert(was.size() == is.size());
    for (std::size_t i = 0; i < was.size(); ++i)
        assert(was[i].id == is[i].id && was[i].at == is[i].at);
    assert(back.port_lane(ids[1], DockSide::Left, 0) == PortMode::Out);

    // A version 15 dock.
    nlohmann::ordered_json old = nlohmann::ordered_json::parse(save_text(world));
    old["version"] = 15;
    old["world"]["fleet"]["docks"] = nlohmann::ordered_json::parse(
        "[{\"left\": " + std::to_string(a) + ", \"right\": " + std::to_string(ids[0]) +
        ", \"lanes\": [\"to_right\", \"off\", \"off\", \"to_left\"]}]");
    // Its lanes' ends as that dock has them; every other port closed.
    for (auto& ship : old["world"]["fleet"]["ships"])
        for (auto& b : ship["ship"]["buildings"])
            if (b["kind"] == "DockingPort") {
                b["mode"] = "off";
                b["facing"] = b["outward"];
                b["items"] = nlohmann::ordered_json::array();
            }
    const auto set_mode = [&](int id, DockSide side, int lane, const char* mode) {
        const Ship& ship = fleet.find(id)->ship;
        const GridPos p = ship.port_cell(side, lane);
        for (auto& sj : old["world"]["fleet"]["ships"])
            if (sj["id"] == id)
                for (auto& b : sj["ship"]["buildings"])
                    if (b["kind"] == "DockingPort" && b["x"] == p.x && b["y"] == p.y) {
                        b["mode"] = mode;
                        if (std::string(mode) == "in")
                            b["facing"] = side == DockSide::Right ? "West" : "East";
                    }
    };
    set_mode(a, DockSide::Right, 0, "out");
    set_mode(ids[0], DockSide::Left, 0, "in");
    set_mode(a, DockSide::Right, 3, "in");
    set_mode(ids[0], DockSide::Left, 3, "out");
    const std::optional<LoadedSave> v15 = load_text(old.dump(), error);
    assert(v15 && error.empty());
    const Dock& d = v15->world.get_fleet().get_docks().front();
    assert(d.a == a && d.a_side == DockSide::Right && d.b == ids[0] && d.b_side == DockSide::Left);
    assert(d.lanes[0] == Lane::AToB && d.lanes[3] == Lane::BToA);
}

// A save with two ports of a group facing each other undocked (as an older
// game could leave them) loads with them docked, closed.
void test_facing_ports_docked() {
    World world;
    Fleet& fleet = world.get_fleet();
    std::vector<int> ids;
    for (int i = 0; i < 4; ++i) {
        fleet.flagship().ship.stock().add(starter_layout().cost);
        int id = 0;
        assert(fleet.launch(fleet.flagship().id, starter_layout(), &id) == FleetResult::Ok);
        fleet.undock(id);
        ids.push_back(id);
    }
    // p q / r s: q's stern meets s's bow as s docks.
    const int p = ids[0], q = ids[1], r = ids[2], s = ids[3];
    assert(fleet.dock(p, q) == FleetResult::Ok);
    assert(fleet.dock(p, DockSide::Bottom, r, DockSide::Top) == FleetResult::Ok);
    assert(fleet.dock(r, s) == FleetResult::Ok);
    const Dock* ring = fleet.dock_on(q, DockSide::Bottom);
    assert(ring && ring->on(s, DockSide::Top));
    // Saved without that dock.
    nlohmann::ordered_json open = nlohmann::ordered_json::parse(save_text(world));
    nlohmann::ordered_json& docks = open["world"]["fleet"]["docks"];
    const std::size_t before = docks.size();
    for (std::size_t i = 0; i < docks.size(); ++i)
        if ((docks[i]["a"] == q && docks[i]["b"] == s) || (docks[i]["a"] == s && docks[i]["b"] == q)) {
            docks.erase(i);
            break;
        }
    assert(docks.size() == before - 1);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(open.dump(), error);
    assert(loaded && error.empty());
    const Fleet& back = loaded->world.get_fleet();
    assert(back.get_docks().size() == fleet.get_docks().size());
    const Dock* closed = back.dock_on(q, DockSide::Bottom);
    assert(closed && closed->on(s, DockSide::Top));
    for (const Lane l : closed->lanes)
        assert(l == Lane::Off);
}

// A save from before ships had bow and stern docking ports (only the left
// and right ones in it) loads with them added, closed.
void test_bow_and_stern_ports_added() {
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(minimal().dump(), error);
    assert(loaded);
    const Ship& ship = loaded->world.flagship();
    for (const DockSide side : kDockSides)
        for (int lane = 0; lane < kDockLanes; ++lane)
            assert(ship.port(side, lane).get_mode() == PortMode::Off &&
                   ship.port(side, lane).get_outward() == outward_of(side));
    assert(ship.built_count() == 0);
}

void test_refused() {
    assert(loads(minimal().dump()));

    refused("", "nothing in it");
    refused("hello world", "no JSON");
    refused("[1, 2, 3]", "the wrong JSON");
    const std::string text = minimal().dump();
    refused(text.substr(0, text.size() - 1), "the end cut off");

    const Json save = minimal();
    refused_after(save, "the wrong format", [](Json& j) { j["format"] = "something-else"; });
    refused_after(save, "another format version", [](Json& j) { j["version"] = 99; });
    refused_after(save, "a format version older than the oldest read",
                  [](Json& j) { j["version"] = kOldestSaveVersion - 1; });
    refused_after(save, "a format version that isn't a number", [](Json& j) { j["version"] = "12"; });
    refused_after(save, "no name", [](Json& j) { j.erase("name"); });
    refused_after(save, "a name that isn't text", [](Json& j) { j["name"] = 42; });
    refused_after(save, "a negative play time", [](Json& j) { j["played"] = -1; });
    refused_after(save, "no world", [](Json& j) { j.erase("world"); });
    refused_after(save, "a negative count", [](Json& j) { bridge(j)["inventory"] = {{"Gear", -5}}; });
    refused_after(save, "a fractional count", [](Json& j) { bridge(j)["inventory"] = {{"Gear", 1.5}}; });
    refused_after(save, "an absurd count", [](Json& j) { bridge(j)["inventory"] = {{"Gear", 1e30}}; });
    refused_after(save, "a count as text", [](Json& j) { bridge(j)["inventory"] = {{"Gear", "5"}}; });
    refused_after(save, "a recipe that isn't unlocked yet", [](Json& j) {
        pack(j)["queue"] = Json::parse(R"([{"recipe": "Advanced circuit", "elapsed": 0}])");
    });
    refused_after(save, "no deliveries", [](Json& j) { progress(j).erase("deliveries"); });
    refused_after(save, "no earned", [](Json& j) { progress(j).erase("earned"); });
    refused_after(save, "no quota goods", [](Json& j) { progress(j).erase("line_goods"); });
    refused_after(save, "no points", [](Json& j) { progress(j).erase("points"); });
    refused_after(save, "points below zero", [](Json& j) { progress(j)["points"] = -5; });
    refused_after(save, "no techs", [](Json& j) { progress(j).erase("techs"); });
    refused_after(save, "a tech bought twice", [](Json& j) { progress(j)["techs"] = {"Steelworks", "Steelworks"}; });
    refused_after(save, "a tech bought before the one it comes after",
                  [](Json& j) { progress(j)["techs"] = {"Refining"}; });
    refused_after(save, "a recipe the bridge can't make", [](Json& j) {
        pack(j)["queue"] = Json::parse(R"([{"recipe": "Glass", "elapsed": 0}])");
    });
    refused_after(save, "a craft past its end", [](Json& j) {
        pack(j)["queue"] = Json::parse(R"([{"recipe": "Gear", "elapsed": 100000}])");
    });
    refused_after(save, "no craft queue", [](Json& j) { pack(j).erase("queue"); });
    refused_after(save, "requests that aren't a list", [](Json& j) { bridge(j)["requests"] = {{"Gear", 5}}; });
    refused_after(save, "a negative request", [](Json& j) {
        bridge(j)["requests"] = Json::parse(R"([{"item": "Gear", "count": -1}])");
    });
    refused_after(save, "an absurd request", [](Json& j) {
        bridge(j)["requests"] = Json::array({{{"item", "Gear"}, {"count", kMaxRequest + 1}}});
    });
    refused_after(save, "two requests for one item", [](Json& j) {
        bridge(j)["requests"] = Json::parse(R"([{"item": "Gear", "count": 5}, {"item": "Gear", "count": 9}])");
    });
    refused_after(save, "a request for an engine", [](Json& j) {
        bridge(j)["requests"] = Json::parse(R"([{"item": "IonThruster", "count": 1}])");
    });
    refused_after(save, "no layout", [](Json& j) { ship_json(j).erase("layout"); });
    refused_after(save, "an unknown layout", [](Json& j) { ship_json(j)["layout"] = "battlestar"; });
    refused_after(save, "hull tiles instead of a layout", [](Json& j) {
        ship_json(j).erase("layout");
        ship_json(j)["hull"] = Json::array();
    });
    refused_after(save, "no bridge", [](Json& j) { buildings(j).erase(0); });
    refused_after(save, "the bridge away from its layout's place", [](Json& j) { bridge(j)["x"] = 62; });
    refused_after(save, "the bridge off hull", [](Json& j) { bridge(j)["y"] = 10; });
    refused_after(save, "an engine missing", [](Json& j) { buildings(j).erase(1); });
    refused_after(save, "an engine moved", [](Json& j) { engine(j, 0)["x"] = 56; });
    refused_after(save, "an extra engine", [](Json& j) {
        buildings(j).push_back(engine(j, 0));
        buildings(j).back()["x"] = 70;
        buildings(j).back()["y"] = 64;
    });
    refused_after(save, "an overfull engine", [](Json& j) { engine(j, 0)["fuel"] = kThrusterCharge + 1; });
    refused_after(save, "no ships", [](Json& j) { fleet(j)["ships"] = Json::array(); });
    refused_after(save, "a ship id not given out yet", [](Json& j) { first_ship(j)["id"] = 2; });
    refused_after(save, "a ship id of 0", [](Json& j) { first_ship(j)["id"] = 0; });
    refused_after(save, "a ship with no name", [](Json& j) { first_ship(j).erase("name"); });
    refused_after(save, "a ship in a sector that doesn't exist", [](Json& j) { first_ship(j)["sector"] = 5; });
    refused_after(save, "two ships with one id", [](Json& j) {
        fleet(j)["next_ship_id"] = 3;
        fleet(j)["ships"].push_back(first_ship(j));
    });
    refused_after(save, "no docks list", [](Json& j) { fleet(j).erase("docks"); });
    refused_after(save, "a ship in a sector never visited", [](Json& j) { first_ship(j)["sector"] = 1; });
    refused_after(save, "no star map", [](Json& j) { j["world"].erase("star_map"); });
    refused_after(save, "no sectors", [](Json& j) { sectors(j) = Json::array(); });
    refused_after(save, "a link to a sector that isn't there", [](Json& j) { sectors(j)[0]["neighbors"] = {1, 2}; });
    refused_after(save, "a link only one way", [](Json& j) { sectors(j)[1]["neighbors"] = Json::array(); });
    refused_after(save, "a sector out of reach", [](Json& j) {
        sectors(j)[0]["neighbors"] = Json::array();
        sectors(j)[1]["neighbors"] = Json::array();
    });
    refused_after(save, "a sector linked to itself", [](Json& j) { sectors(j)[0]["neighbors"] = {0, 1}; });
    refused_after(save, "a sector linked twice", [](Json& j) {
        sectors(j)[0]["neighbors"] = {1, 1};
        sectors(j)[1]["neighbors"] = {0, 0};
    });
    refused_after(save, "reserves of a plate", [](Json& j) { sectors(j)[1]["reserves"]["IronPlate"] = 100; });
    refused_after(save, "missing reserves", [](Json& j) { sectors(j)[1]["reserves"].erase("Carbon"); });
    refused_after(save, "a sector at infinity", [](Json& j) { sectors(j)[1]["x"] = 1e300; });
    refused_after(save, "no reserves", [](Json& j) { sectors(j)[1].erase("reserves"); });

    refused_after(save, "two bridges", [](Json& j) {
        Json second = bridge(j);
        second["x"] = 70;
        buildings(j).push_back(second);
    });

    // Buildings after the bridge and engines: east of it at (70, 64), on
    // the hull.
    const Json one_more = minimal();
    auto with_building = [&](const char* building) {
        Json j = one_more;
        buildings(j).push_back(Json::parse(building));
        return j.dump();
    };
    assert(loads(with_building(
        R"({"kind": "TransportBelt", "x": 70, "y": 64, "facing": "East", "output_side": 0,
            "items": [{"item": "IronOre", "pos": 30}]})")));
    // An item in from the side keeps which side, saved again.
    {
        const std::string side_text = with_building(
            R"({"kind": "TransportBelt", "x": 70, "y": 64, "facing": "East", "output_side": 0,
                "items": [{"item": "IronOre", "pos": 40, "from": "left"}]})");
        std::string error;
        const std::optional<LoadedSave> side = load_text(side_text, error);
        assert(side && error.empty());
        const auto* belt = dynamic_cast<const Conveyor*>(side->world.flagship().building_at({70, 64}));
        assert(belt && belt->get_items().size() == 1);
        const BeltItem& item = belt->get_items()[0];
        assert(item.pos == 40 && item.from == BeltSide::Left);
        const std::string again = save_text(side->world);
        assert(again.find(R"("from": "left")") != std::string::npos);
    }
    refused(with_building(R"({"kind": "TransportBelt", "x": 70, "y": 64, "facing": "East", "output_side": 0,
                              "items": [{"item": "IronOre", "pos": 40, "from": "up"}]})"),
            "an unknown belt side");
    refused(with_building(R"({"kind": "TransportBelt", "x": 64, "y": 64, "facing": "East", "output_side": 0,
                              "items": []})"),
            "overlapping buildings");
    refused(with_building(R"({"kind": "TransportBelt", "x": 70, "y": 64, "facing": "Up", "output_side": 0,
                              "items": []})"),
            "an unknown direction");
    refused(with_building(R"({"kind": "TransportBelt", "x": 70, "y": 64, "facing": "East", "output_side": 0,
                              "items": [{"item": "IronOre", "pos": 30}, {"item": "IronOre", "pos": 20}]})"),
            "belt items too close");
    refused(with_building(R"({"kind": "TransportBelt", "x": 70, "y": 64, "facing": "East", "output_side": 0,
                              "items": [{"item": "IronOre", "pos": 61}]})"),
            "a belt item off the belt");
    refused(with_building(R"({"kind": "SolarFurnace", "x": 83, "y": 64, "facing": "North", "output_side": 0})"),
            "a building partly off hull");
    refused(with_building(R"({"kind": "Junction", "x": 70, "y": 64, "facing": "North", "output_side": 0,
                              "lanes": {"North": [], "East": [{"item": "Gear", "elapsed": 9999}],
                                        "South": [], "West": []}})"),
            "an item past the end of a junction");
    refused(with_building(R"({"kind": "Junction", "x": 70, "y": 64, "facing": "North", "output_side": 0,
                              "lanes": {"North": [], "East": [], "South": []}})"),
            "a junction missing a way across");
    refused(with_building(R"({"kind": "Router", "x": 70, "y": 64, "facing": "North", "output_side": 0,
                              "held": "Gear", "came_from": "Up", "elapsed": 0, "next_out": "North"})"),
            "a router item from an unknown side");
    refused(with_building(R"({"kind": "Unloader", "x": 70, "y": 64, "facing": "East", "output_side": 0,
                              "filter": null, "cooldown": 99, "next_kind": 0})"),
            "an unloader waiting longer than it ever does");
}

// Machines check their recipe and progress, and collectors their target.
void test_machine_refused() {
    // A solar furnace at (70..71, 58..59).
    Json save = minimal();
    buildings(save).push_back(Json::parse(R"({
        "kind": "SolarFurnace", "x": 70, "y": 58, "facing": "North", "output_side": 0,
        "recipe": "Iron plate", "work": 10, "input": {}, "output": {"IronPlate": 2},
        "only_when_requested": true})"));
    assert(loads(save.dump()));
    auto furnace = [](Json& j) -> Json& { return buildings(j).back(); };
    refused_after(save, "a recipe the machine can't run", [&](Json& j) { furnace(j)["recipe"] = "Gear"; });
    refused_after(save, "craft progress past the end", [&](Json& j) { furnace(j)["work"] = 100000; });
    refused_after(save, "no output buffer", [&](Json& j) { furnace(j).erase("output"); });
    refused_after(save, "running on request, not true or false",
                  [&](Json& j) { furnace(j)["only_when_requested"] = "yes"; });

    // A collector gathers only what it can be aimed at.
    Json gathering = minimal();
    buildings(gathering).push_back(Json::parse(R"({
        "kind": "AsteroidCollector", "x": 70, "y": 58, "facing": "North", "output_side": 0,
        "progress": 0, "target": "Carbon", "caught": {"Carbon": 3}})"));
    assert(loads(gathering.dump()));
    auto collector = [](Json& j) -> Json& { return buildings(j).back(); };
    refused_after(gathering, "iridium for an asteroid collector",
                  [&](Json& j) { collector(j)["target"] = "IridiumOre"; });
    refused_after(gathering, "a collector aimed at a plate", [&](Json& j) { collector(j)["target"] = "IronPlate"; });
    refused_after(gathering, "a collector with no target", [&](Json& j) { collector(j).erase("target"); });
    refused_after(gathering, "negative collector progress", [&](Json& j) { collector(j)["progress"] = -1; });

}

// A tunnel saved with an item partway under comes back linked, and the item
// carries on, however far past a belt's length it had got.
void test_tunnel_round_trip() {
    World world;
    Ship& ship = world.flagship();
    ship.stock().add(ItemKind::BeltTunnel, 2);
    const GridPos entrance{x0, c + 8};
    const GridPos exit{x0 + 4, c + 8};
    const GridPos hold{x0 + 5, c + 8};
    assert(ship.place(ItemKind::BeltTunnel, entrance, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::BeltTunnel, exit, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, hold) == BuildResult::Ok);
    assert(ship.insert_item(entrance, {x0 - 1, c + 8}, ItemKind::Gear));
    run(world, 40);
    const auto* tunnel = dynamic_cast<const Tunnel*>(ship.building_at(entrance));
    assert(tunnel->get_items().front().pos > 2 * kBeltLength);

    const std::string text = save_text(world);
    std::string error;
    std::optional<LoadedSave> loaded = load_text(text, error);
    assert(loaded && error.empty());
    assert(save_text(loaded->world) == text);
    const Ship& copy = loaded->world.flagship();
    const auto* in = dynamic_cast<const Tunnel*>(copy.building_at(entrance));
    assert(in && in->get_exit() == exit && in->get_items().size() == 1);
    run(loaded->world, 100);
    assert(dynamic_cast<const CargoHold&>(*copy.building_at(hold)).get_stored().count(ItemKind::Gear) == 1);
}

// Unloaders keep their filter and where they are in their wait and their
// turn through the kinds, so a loaded game unloads just as the original
// does.
void test_unloader_round_trip() {
    World world;
    Ship& ship = world.flagship();
    ship.stock().add({{ItemKind::Unloader, 2}, {ItemKind::CargoHold, 1}});
    const GridPos from{x0, c + 8};
    const GridPos filtered{x0 + 2, c + 8};
    const GridPos unfiltered{x0 + 2, c + 9};
    const GridPos to{x0 + 3, c + 8};
    assert(ship.place(ItemKind::CargoHold, from) == BuildResult::Ok);
    assert(ship.place(ItemKind::Unloader, filtered, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::Unloader, unfiltered, Direction::East) == BuildResult::Ok);
    assert(ship.place(ItemKind::CargoHold, to) == BuildResult::Ok);
    assert(ship.set_filter(filtered, ItemKind::Gear));
    for (const ItemKind kind : {ItemKind::Gear, ItemKind::Steel, ItemKind::Glass})
        for (int i = 0; i < 10; ++i)
            assert(ship.insert_item(from, {x0 - 1, c + 8}, kind));
    run(world, kUnloaderTicks + 3);

    const std::string text = save_text(world);
    std::string error;
    std::optional<LoadedSave> loaded = load_text(text, error);
    assert(loaded && error.empty());
    assert(save_text(loaded->world) == text);
    const Ship& copy = loaded->world.flagship();
    const auto* u = dynamic_cast<const Unloader*>(copy.building_at(filtered));
    assert(u && u->facing() == Direction::East && u->get_filter() == ItemKind::Gear);
    assert(!dynamic_cast<const Unloader&>(*copy.building_at(unfiltered)).get_filter());
    run(world, 40);
    run(loaded->world, 40);
    assert(save_text(loaded->world) == save_text(world));
}

// The bridge's requests keep their order and counts, and machines and
// collectors whether they run only on request; a loaded game goes on
// standby just as the original does.
void test_request_round_trip() {
    World world;
    Ship& ship = world.flagship();
    ship.inventory().add(ItemKind::IronOre, 10);
    const GridPos furnace{x0, c + 8};
    const GridPos collector{x0, c + 10};
    assert(ship.place(ItemKind::SolarFurnace, furnace) == BuildResult::Ok);
    assert(ship.set_recipe(furnace, &recipe_named("Iron plate")));
    assert(ship.set_only_when_requested(furnace, true));
    assert(ship.place(ItemKind::AsteroidCollector, collector) == BuildResult::Ok);
    Bridge& bridge = ship.get_bridge();
    bridge.set_request(ItemKind::Gear, 40);
    bridge.set_request(ItemKind::IronPlate, ship.inventory().count(ItemKind::IronPlate) + 1);
    bridge.set_request(ItemKind::Carbon, 0);
    for (int i = 0; i < 2; ++i)
        assert(ship.insert_item(furnace, {x0 - 1, c + 8}, ItemKind::IronOre));
    run(world, 30);

    const std::string text = save_text(world);
    std::string error;
    std::optional<LoadedSave> loaded = load_text(text, error);
    assert(loaded && error.empty());
    assert(save_text(loaded->world) == text);
    const Ship& copy = loaded->world.flagship();
    const std::vector<ItemStack>& requests = copy.get_bridge().get_requests();
    assert(requests.size() == 3 && requests[0].kind == ItemKind::Gear && requests[0].count == 40);
    assert(requests[1].kind == ItemKind::IronPlate && requests[2].kind == ItemKind::Carbon && requests[2].count == 0);
    assert(dynamic_cast<const Machine&>(*copy.building_at(furnace)).get_only_when_requested());
    assert(!dynamic_cast<const Collector&>(*copy.building_at(collector)).get_only_when_requested());
    run(world, 300);
    run(loaded->world, 300);
    assert(save_text(loaded->world) == save_text(world));
}

// Saves from before item requests (the same format version) have no
// requests, and every machine and collector in them always runs.
void test_before_requests() {
    Json save = minimal();
    buildings(save).push_back(Json::parse(R"({
        "kind": "SolarFurnace", "x": 70, "y": 58, "facing": "North", "output_side": 0,
        "recipe": "Iron plate", "work": null, "input": {}, "output": {}})"));
    buildings(save).push_back(Json::parse(R"({
        "kind": "AsteroidCollector", "x": 72, "y": 58, "facing": "North", "output_side": 0,
        "progress": 0, "target": "Carbon", "caught": {}})"));
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(save.dump(), error);
    assert(loaded && error.empty());
    const Ship& ship = loaded->world.flagship();
    assert(ship.get_bridge().get_requests().empty());
    assert(!dynamic_cast<const Machine&>(*ship.building_at({70, 58})).get_only_when_requested());
    assert(!dynamic_cast<const Collector&>(*ship.building_at({72, 58})).get_only_when_requested());
    // Saved again, it's written as it was: the keys only come when set.
    const std::string text = save_text(loaded->world);
    assert(text.find("requests") == std::string::npos && text.find("only_when_requested") == std::string::npos);
}

// What was delivered toward the open deliveries, which are complete, the
// points to spend and earned, the techs bought, and the goods picked for
// the quotas load back as they were; a tech, item or quota line no longer
// known is left out, and whatever is due and missing is posted.
void test_delivery_progress() {
    Json save = minimal();
    // The first act made, the second part way.
    progress(save)["deliveries"] = Json::parse(R"([
        {"act": 0, "requisition": 0, "done": true},
        {"act": 0, "requisition": 1, "done": true},
        {"line": "Fleet yards", "number": 1, "wants": [{"item": "Gear", "count": 10}], "points": 1, "done": true},
        {"line": "Fleet yards", "number": 2, "wants": [{"item": "Gear", "count": 10}, {"item": "BatteryBank", "count": 5}],
         "points": 1, "done": false, "delivered": {"Gear": 4, "BatteryBank": 3}},
        {"act": 1, "requisition": 2, "done": false, "delivered": {"Glass": 12}},
        {"act": 1, "requisition": 0, "done": false},
        {"act": 1, "requisition": 1, "done": false}
    ])");
    progress(save)["points"] = 5;
    progress(save)["earned"] = 17;
    progress(save)["techs"] = {"Steelworks", "Warp drive"};
    progress(save)["line_goods"] = {{"Stores", "Glass"}, {"Skunkworks", "Gear"}, {"Fleet yards", "BatteryBank"}};
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(save.dump(), error);
    if (!loaded)
        std::fprintf(stderr, "refused: %s\n", error.c_str());
    assert(loaded && error.empty());
    const Progress& p = loaded->world.get_fleet().get_progress();
    assert(p.act() == 1 && p.act_done(0) && p.done_count() == 3);
    assert(p.delivered(named(p, "Placeholder requisition 2.3"), ItemKind::Glass) == 12);
    assert(p.delivered(named(p, "Fleet yards quota #2"), ItemKind::Gear) == 4);
    assert(p.delivery(named(p, "Fleet yards quota #2")).wants.size() == 1);
    assert(p.delivery(named(p, "Placeholder requisition 2.1")).wants == war_acts()[1].requisitions[0].wants);
    assert(p.points() == 5 && p.earned() == 17 && p.bought(tech_index("Steelworks")) && p.bought_count() == 1);
    assert(p.unlocked(ItemKind::Steel) && !p.unlocked(ItemKind::Refinery));
    assert(p.chosen_goods(kStores) == ItemKind::Glass && !p.chosen_goods(kYards));
    // Stores had no quota saved: one is posted, of the goods picked.
    const std::optional<std::size_t> stores = p.quota_current(kStores);
    assert(stores && p.delivery(*stores).number == 1);
    assert(p.delivery(*stores).wants.front().kind == ItemKind::Glass);
    // Saved again, it loads back the same.
    const std::string text = save_text(loaded->world);
    const std::optional<LoadedSave> again = load_text(text, error);
    assert(again && save_text(again->world) == text);
}

// What a save says of the deliveries is checked: each act's requisitions
// all there once, only once the act before is done; quotas on open lines,
// one to make at a time; what's delivered only toward open ones, and none
// with everything in but not complete.
void test_deliveries_refused() {
    World world;
    Progress& p = world.get_fleet().get_progress();
    assert(p.complete(p.act_requisitions(0)[0]));
    const Json save = Json::parse(save_text(world));
    std::string error;
    assert(load_text(save.dump(), error));
    // The first act's two requisitions, then the quotas.
    const auto delivery = [](Json& j, std::size_t d) -> Json& { return progress(j)["deliveries"][d]; };
    assert(save["world"]["fleet"]["progress"]["deliveries"][2].contains("line"));
    refused_after(save, "an act that isn't there", [&](Json& j) { delivery(j, 0)["act"] = 99; });
    refused_after(save, "a requisition that isn't there", [&](Json& j) { delivery(j, 0)["requisition"] = 9; });
    refused_after(save, "a requisition posted twice", [&](Json& j) { delivery(j, 1)["requisition"] = 0; });
    refused_after(save, "only some of an act's requisitions",
                  [&](Json& j) { progress(j)["deliveries"].erase(1); });
    refused_after(save, "an act under way before the one before is done", [&](Json& j) {
        progress(j)["deliveries"].push_back({{"act", 2}, {"requisition", 0}, {"done", false}});
    });
    refused_after(save, "a quota line that isn't there", [&](Json& j) { delivery(j, 2)["line"] = "Skunkworks"; });
    refused_after(save, "a quota that pays nothing", [&](Json& j) { delivery(j, 2)["points"] = 0; });
    refused_after(save, "a quota numbered 0", [&](Json& j) { delivery(j, 2)["number"] = 0; });
    refused_after(save, "a quota wanting a building", [&](Json& j) {
        delivery(j, 2)["wants"].push_back({{"item", "TransportBelt"}, {"count", 5}});
    });
    refused_after(save, "a quota wanting one item twice",
                  [&](Json& j) { delivery(j, 2)["wants"].push_back(delivery(j, 2)["wants"][0]); });
    refused_after(save, "two quotas to make on one line",
                  [&](Json& j) { progress(j)["deliveries"].push_back(delivery(j, 2)); });
    refused_after(save, "a quota on a line not open yet", [&](Json& j) {
        Json q = delivery(j, 2);
        q["line"] = "Signals corps";
        progress(j)["deliveries"].push_back(q);
    });
    refused_after(save, "a complete delivery with something delivered toward it",
                  [&](Json& j) { delivery(j, 0)["delivered"] = {{"IronPlate", 1}}; });
    refused_after(save, "something delivered that the delivery doesn't want",
                  [&](Json& j) { delivery(j, 1)["delivered"] = {{"Steel", 1}}; });
    refused_after(save, "more delivered than wanted",
                  [&](Json& j) { delivery(j, 1)["delivered"] = {{"Circuit", 41}}; });
    refused_after(save, "everything a delivery wants delivered, but not complete",
                  [&](Json& j) { delivery(j, 1)["delivered"] = {{"Circuit", 40}, {"CopperPlate", 40}}; });
    refused_after(save, "a negative earned", [](Json& j) { progress(j)["earned"] = -1; });
    refused_after(save, "quota goods that aren't an object", [](Json& j) { progress(j)["line_goods"] = 3; });
    refused_after(save, "quota goods the line doesn't take",
                  [](Json& j) { progress(j)["line_goods"]["Fleet yards"] = "Glass"; });
    // A quota wanting only an item no longer known is left out, and the
    // line's next posted.
    Json unknown = save;
    delivery(unknown, 2)["wants"] = Json::parse(R"([{"item": "Unobtainium", "count": 5}])");
    const std::optional<LoadedSave> loaded = load_text(unknown.dump(), error);
    assert(loaded && loaded->world.get_fleet().get_progress().delivery_count() == p.delivery_count());
}

std::optional<SaveHeader> header_text(const std::string& text, std::string& error) {
    std::istringstream in(text);
    return read_save_header(in, error);
}

// The header is read without the world: reading stops where it starts, so
// what follows isn't even parsed (the save list stays quick for big saves).
void test_header_stops_at_world() {
    const std::string header = R"({"format": "ore-in-orbit-save", "version": )" + std::to_string(kSaveVersion) +
                               R"(, "name": "Big ship", "saved_at": 1700000000, "played": 99, "world": )";
    std::string error;
    const std::optional<SaveHeader> read = header_text(header + "this isn't JSON at all", error);
    assert(read && read->name == "Big ship" && read->saved_at == 1'700'000'000 && read->played == 99);
    // A file cut off just after the header still has one; loading it fails.
    assert(header_text(header, error));
    assert(!loads(header + "this isn't JSON at all"));
}

// What's wrong with a header is refused as it was when the whole file was
// read, with a reason.
void test_header_refused() {
    const auto refused_header = [](const std::string& text, const char* what) {
        std::string error;
        if (header_text(text, error) || error.empty()) {
            std::printf("test_save_file: read the header of a save with %s\n", what);
            assert(false);
        }
    };
    const auto refused_header_after = [&](const char* what, auto edit) {
        Json changed = minimal();
        edit(changed);
        refused_header(changed.dump(), what);
    };
    refused_header("", "nothing in it");
    refused_header("hello world", "no JSON");
    refused_header("[1, 2, 3]", "the wrong JSON");
    refused_header("\"ore-in-orbit-save\"", "a string for a save");
    refused_header(R"({"format": "ore-in-orbit-save", "vers)", "the header cut off");
    refused_header_after("the wrong format", [](Json& j) { j["format"] = "something-else"; });
    refused_header_after("another format version", [](Json& j) { j["version"] = 99; });
    refused_header_after("a format version that isn't a number", [](Json& j) { j["version"] = "12"; });
    refused_header_after("no name", [](Json& j) { j.erase("name"); });
    refused_header_after("a name that isn't text", [](Json& j) { j["name"] = 42; });
    refused_header_after("a name that is an object", [](Json& j) { j["name"] = {{"first", "Big"}}; });
    refused_header_after("a negative play time", [](Json& j) { j["played"] = -1; });
    refused_header_after("no time saved", [](Json& j) { j.erase("saved_at"); });
}

// Saves from before the war effort (format 12 and older, with deliveries
// taken around the map) aren't read, with a reason.
void test_old_saves_refused() {
    Json save = minimal();
    save["version"] = 12;
    std::string error;
    assert(!load_text(save.dump(), error) && error.find("another version") != std::string::npos);
    std::istringstream in(save.dump());
    assert(!read_save_header(in, error));
}

// What's left to gather in each sector loads back as it was.
void test_reserves_round_trip() {
    World world;
    world.drain_sector(0, 42);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(save_text(world), error);
    assert(loaded && error.empty());
    assert(loaded->world.get_map().at(0).left(ItemKind::IronOre) == 42);
    assert(loaded->world.get_map().at(1).reserves == world.get_map().at(1).reserves);


    Json save = minimal();
    sectors(save)[0]["reserves"] = {{"IronOre", 5}, {"CopperOre", 5}, {"Silica", 5}, {"Carbon", 5}};
    assert(!load_text(save.dump(), error));
    sectors(save)[0]["reserves"]["IridiumOre"] = -1;
    assert(!load_text(save.dump(), error));
    sectors(save)[0]["reserves"]["IridiumOre"] = 0;
    const std::optional<LoadedSave> edited = load_text(save.dump(), error);
    assert(edited && edited->world.get_map().at(0).left(ItemKind::Silica) == 5);
}

}  // namespace

// Items and recipes the game doesn't know (here the power buildings, since
// removed) are left out, wherever the save has them, and the rest loads.
void test_skips_unknown() {
    const World world = busy_world();
    const Ship& ship = world.flagship();
    Json j = Json::parse(save_text(world));
    Json& fleet = j["world"]["fleet"];
    Json& flagship = fleet["ships"][0]["ship"];
    const auto at = [&](int x, int y) -> Json& {
        for (Json& b : flagship["buildings"])
            if (b["x"] == x && b["y"] == y)
                return b;
        assert(false && "no building there");
        return flagship;
    };
    // A solar panel where the empty cargo hold is (both 2x2, holding nothing).
    at(x0 + 8, c - 6)["kind"] = "SolarPanel";
    for (Json& b : flagship["buildings"])
        if (b["kind"] == "Bridge") {
            b["inventory"]["BatteryBank"] = 3;
            b["requests"] = Json::array({{{"item", "SolarArray"}, {"count", 2}}, {{"item", "Gear"}, {"count", 5}}});
        }
    fleet["pack"]["queue"].push_back({{"recipe", "Solar panel"}, {"elapsed", 10}});
    at(x0 + 3, c - 2)["filter"] = "BatteryBank";                   // the sorter
    at(x0 + 3, c + 4)["items"].push_back({{"item", "SolarPanel"}, {"pos", 0}});  // the express belt
    at(x0 + 5, c - 6)["stored"]["SolarArray"] = 4;                 // the cargo hold
    Json& furnace = at(x0, c);                                     // mid-craft
    furnace["recipe"] = "Solar panel";
    furnace["output"]["SolarPanel"] = 2;
    const std::string old_text = j.dump();

    std::string error;
    std::optional<LoadedSave> loaded = load_text(old_text, error);
    assert(loaded && error.empty());
    const Ship& copy = loaded->world.flagship();
    assert(!copy.building_at({x0 + 8, c - 6}));
    assert(copy.placement_order().size() == ship.placement_order().size() - 1);
    // The hand-craft dropped, its ingredients with it, the rest as it was.
    const Bridge& bridge = copy.get_bridge();
    assert(loaded->world.get_fleet().get_pack().craft_queue().size() == 2);
    assert(bridge.get_inventory().total() == ship.inventory().total());
    assert(bridge.get_requests().size() == 1 && bridge.get_requests()[0].kind == ItemKind::Gear);
    const auto* sorter = dynamic_cast<const Sorter*>(copy.building_at({x0 + 3, c - 2}));
    assert(sorter && !sorter->get_filter());
    const auto* belt = dynamic_cast<const Conveyor*>(copy.building_at({x0 + 3, c + 4}));
    assert(belt && belt->get_items().size() == 1 && belt->get_items()[0].kind == ItemKind::Glass);
    const auto& hold = dynamic_cast<const CargoHold&>(*copy.building_at({x0 + 5, c - 6}));
    assert(hold.get_stored().total() ==
           dynamic_cast<const CargoHold&>(*ship.building_at({x0 + 5, c - 6})).get_stored().total());
    // No recipe, and the craft under way dropped, its ingredients with it.
    const auto& machine = dynamic_cast<const Machine&>(*copy.building_at({x0, c}));
    const auto& before = dynamic_cast<const Machine&>(*ship.building_at({x0, c}));
    assert(!machine.get_recipe() && !machine.crafting());
    assert(machine.get_input().total() == before.get_input().total());
    assert(machine.get_output().total() == before.get_output().total());

    // Saved again, there's no trace of power, and it carries on.
    const std::string resaved = save_text(loaded->world);
    for (const char* id : {"SolarPanel", "SolarArray", "BatteryBank", "Solar panel"})
        assert(resaved.find(id) == std::string::npos);
    run(loaded->world, 600);
}

// A tutorial world's tutorial round-trips: its step, the tasks done, the
// counts, the sector picked, the hints shown. A save without one is a
// normal game; one naming an unknown step, task or hint is refused; the
// route stops seen that earlier saves have are ignored.
void test_tutorial_round_trip() {
    World world = World::tutorial_game();
    while (std::string_view(world.get_tutorial()->current_step()->id) != "jump")
        world.skip_tutorial_step();
    world.flagship().inventory().add(ItemKind::Carbon, 7);
    world.skip_tutorial_step();
    world.skip_tutorial_step();
    world.skip_tutorial_step();
    assert(std::string_view(world.get_tutorial()->current_step()->id) == "freight_route");
    world.tutorial_build_failed(BuildResult::NoHull);
    // Counts edited in: no step under way here has them.
    Json save = Json::parse(save_text(world));
    Json& t = save["world"]["tutorial"];
    assert(t["step"] == "freight_route");
    assert(t["tasks_done"].empty() && t["finished"] == false);
    assert(t["hints_shown"] == Json::array({"build_no_hull"}));
    t["tasks_done"] = {"miner", "route"};
    t["counts"] = {{"Carbon", 12}};
    std::string error;
    std::optional<LoadedSave> loaded = load_text(save.dump(), error);
    assert(loaded && error.empty());
    const Tutorial& tutorial = *loaded->world.get_tutorial();
    assert(std::string_view(tutorial.current_step()->id) == "freight_route");
    assert(tutorial.task_done(0) && !tutorial.task_done(1) && tutorial.task_done(2) && !tutorial.task_done(3));
    assert(tutorial.count_at_start(ItemKind::Carbon) == 12);
    assert(tutorial.target_sector() == world.get_tutorial()->target_sector() && tutorial.target_sector());
    assert(!tutorial.finished());
    // Written again, the same.
    assert(Json::parse(save_text(loaded->world))["world"]["tutorial"] == t);
    // The hint shown before isn't again.
    World again = std::move(loaded->world);
    again.tutorial_build_failed(BuildResult::NoHull);
    assert(!again.get_tutorial()->hint());

    // Finished.
    while (!world.get_tutorial()->finished())
        world.skip_tutorial_step();
    const std::optional<LoadedSave> over = load_text(save_text(world), error);
    assert(over && over->world.get_tutorial()->finished() && !over->world.get_tutorial()->current_step());

    // None in a normal game's save, nor after loading one.
    const Json normal = Json::parse(save_text(World()));
    assert(!normal["world"].contains("tutorial"));
    const std::optional<LoadedSave> plain = load_text(normal.dump(), error);
    assert(plain && !plain->world.get_tutorial());

    refused_after(save, "an unknown tutorial step", [](Json& j) { j["world"]["tutorial"]["step"] = "nonsense"; });
    refused_after(save, "a task of another step",
                  [](Json& j) { j["world"]["tutorial"]["tasks_done"] = {"zoom"}; });
    refused_after(save, "an unknown hint", [](Json& j) { j["world"]["tutorial"]["hints_shown"] = {"nonsense"}; });
    refused_after(save, "a target sector off the map",
                  [](Json& j) { j["world"]["tutorial"]["target_sector"] = 1000; });
    // An earlier save's route stops seen, from a task since dropped.
    {
        Json old = save;
        old["world"]["tutorial"]["route_stops_seen"] = {1, 0};
        const std::optional<LoadedSave> earlier = load_text(old.dump(), error);
        assert(earlier && error.empty());
        assert(!Json::parse(save_text(earlier->world))["world"]["tutorial"].contains("route_stops_seen"));
    }
    refused_after(save, "a tutorial without its step", [](Json& j) { j["world"]["tutorial"].erase("step"); });
}

int main() {
    test_tutorial_round_trip();
    test_names();
    test_round_trip();
    test_tunnel_round_trip();
    test_unloader_round_trip();
    test_request_round_trip();
    test_before_requests();
    test_delivery_progress();
    test_deliveries_refused();
    test_old_saves_refused();
    test_reserves_round_trip();
    test_determinism();
    test_header_only();
    test_header_stops_at_world();
    test_header_refused();
    test_refused();
    test_bow_and_stern_ports_added();
    test_turned_docks();
    test_facing_ports_docked();
    test_machine_refused();
    test_skips_unknown();
    std::puts("test_save_file: all passed");
    return 0;
}
