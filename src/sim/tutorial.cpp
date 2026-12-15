// tutorial.cpp — the tutorial's steps, their checks, and the hints (see
// tutorial.h).
#include "sim/tutorial.h"

#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/fleet.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/war.h"
#include "sim/world.h"

#include <algorithm>
#include <deque>
#include <utility>

// What a check looks at: the world, the tutorial, and the events that just
// happened (none when the UI runs the checks between ticks).
struct TutorialContext {
    const World& world;
    const Tutorial& tutorial;
    const std::vector<Event>& events;

    // Whether the current step's task `id` is done.
    bool done(std::string_view id) const {
        const TutorialStep* step = tutorial.current_step();
        if (!step)
            return false;
        for (std::size_t i = 0; i < step->tasks.size(); ++i)
            if (step->tasks[i].id == id)
                return tutorial.task_done(i);
        return false;
    }
    long long gained(int tally) const { return tutorial.gained(tally); }
    // The freight route step's watch (see Tutorial::watch_route).
    const std::vector<int>& route_stops_seen() const { return tutorial.route_stops_seen; }
    int route_ship() const { return tutorial.route_ship; }
};

namespace {

using Signal = TutorialSignal;
constexpr ItemKind AsteroidCollector = ItemKind::AsteroidCollector;
constexpr ItemKind SolarFurnace = ItemKind::SolarFurnace;
constexpr ItemKind FabricatorMk1 = ItemKind::FabricatorMk1;
constexpr ItemKind TransportBelt = ItemKind::TransportBelt;
constexpr ItemKind IronOre = ItemKind::IronOre;
constexpr ItemKind CopperOre = ItemKind::CopperOre;
constexpr ItemKind Carbon = ItemKind::Carbon;
constexpr ItemKind IronPlate = ItemKind::IronPlate;
constexpr ItemKind CopperPlate = ItemKind::CopperPlate;
constexpr ItemKind FuelCell = ItemKind::FuelCell;
constexpr ItemKind Gear = ItemKind::Gear;
constexpr ItemKind Circuit = ItemKind::Circuit;

// The counters the checks follow (see Tutorial::tally_last).
enum Tally {
    kUnloadedFromBridge,  // items unloaders took out of a bridge
    kProviderHanded,      // items providers took to hand over
    kDockMoved,           // items carried across docks
    kMinerReceived,       // raw resources belted into a bridge other than the flagship's, on a ship with a collector
    kTallyCount,
};

// Whether `f(ship, cell, building)` holds for any building of the fleet.
template <typename F>
bool any_building(const World& world, F f) {
    for (const std::unique_ptr<FleetShip>& s : world.get_fleet().get_ships())
        for (const GridPos p : s->ship.placement_order())
            if (f(*s, p, *s->ship.building_anchored_at(p)))
                return true;
    return false;
}

// Whether a building of type T, for which `f` holds, is anywhere in the
// fleet.
template <typename T, typename F>
bool any_of_type(const World& world, F f) {
    return any_building(world, [&](const FleetShip&, GridPos, const Building& b) {
        const auto* t = dynamic_cast<const T*>(&b);
        return t && f(*t);
    });
}

bool any_kind(const World& world, ItemKind kind) {
    return any_building(world, [&](const FleetShip&, GridPos, const Building& b) { return b.item_kind() == kind; });
}

// A machine of kind `kind` (any, if none given) set to make `product`.
bool machine_making(const World& world, ItemKind product, std::optional<ItemKind> kind = std::nullopt) {
    return any_of_type<Machine>(world, [&](const Machine& m) {
        return (!kind || m.item_kind() == kind) && m.get_recipe() && m.get_recipe()->outputs.front().kind == product;
    });
}

// A Fabricator Mk1 making gears or circuits.
bool assembles_components(const Machine& m) {
    if (m.item_kind() != FabricatorMk1 || !m.get_recipe())
        return false;
    const ItemKind out = m.get_recipe()->outputs.front().kind;
    return out == Gear || out == Circuit;
}

int bridge_count(const World& world, ItemKind kind) {
    return world.flagship().inventory().count(kind);
}

// The flagship's bridge holds more of `kind` than when the step started.
bool more_than_at_start(const TutorialContext& c, ItemKind kind) {
    return bridge_count(c.world, kind) > c.tutorial.count_at_start(kind);
}

int hand_crafted(const World& world, ItemKind kind) {
    int n = 0;
    for (const std::unique_ptr<FleetShip>& s : world.get_fleet().get_ships())
        n += s->ship.get_bridge().hand_crafted_count(kind);
    return n;
}

bool is_flagship(const World& world, const FleetShip& s) {
    return s.id == world.get_fleet().flagship().id;
}

// The ship the freight route step watches (see Tutorial::watch_route).
const FleetShip* running_route_ship(const World& world, int id) {
    const FleetShip* s = world.get_fleet().find(id);
    return s && s->route.running && s->route.stops.size() >= 2 ? s : nullptr;
}

long long tally_now(const World& world, int tally) {
    long long n = 0;
    switch (tally) {
    case kUnloadedFromBridge:
        for (const std::unique_ptr<FleetShip>& s : world.get_fleet().get_ships())
            for (const GridPos p : s->ship.placement_order())
                if (const auto* u = dynamic_cast<const Unloader*>(s->ship.building_anchored_at(p));
                    u && s->ship.unload_source(p) == &s->ship.get_bridge())
                    n += u->moved_count();
        break;
    case kProviderHanded:
        any_of_type<Provider>(world, [&](const Provider& p) {
            n += p.handed_count();
            return false;
        });
        break;
    case kDockMoved:
        for (const Dock& d : world.get_fleet().get_docks())
            n += d.moved;
        break;
    case kMinerReceived:
        for (const std::unique_ptr<FleetShip>& s : world.get_fleet().get_ships()) {
            if (is_flagship(world, *s) || !s->ship.has_building(AsteroidCollector))
                continue;
            for (const ItemKind r : kRawResources)
                n += s->ship.get_bridge().received_count(r);
        }
        break;
    default:
        break;
    }
    return n;
}

// The checks, step by step.

bool has_collector(const TutorialContext& c) { return any_kind(c.world, AsteroidCollector); }
bool ore_in_bridge(const TutorialContext& c) { return more_than_at_start(c, IronOre); }

bool iron_furnace(const TutorialContext& c) { return machine_making(c.world, IronPlate, SolarFurnace); }
bool iron_plates(const TutorialContext& c) { return iron_furnace(c) && more_than_at_start(c, IronPlate); }
bool aimed_at_copper(const TutorialContext& c) {
    return any_of_type<Collector>(c.world, [](const Collector& k) { return k.get_target() == CopperOre; });
}
bool copper_plates(const TutorialContext& c) {
    return machine_making(c.world, CopperPlate, SolarFurnace) && more_than_at_start(c, CopperPlate);
}

bool crafted_gear(const TutorialContext& c) { return hand_crafted(c.world, Gear) > 0; }
bool crafted_circuit(const TutorialContext& c) { return hand_crafted(c.world, Circuit) > 0; }

bool component_fabricator(const TutorialContext& c) { return any_of_type<Machine>(c.world, assembles_components); }
bool fabricator_made(const TutorialContext& c) {
    return any_of_type<Machine>(c.world,
                                [](const Machine& m) { return assembles_components(m) && m.crafts_finished() > 0; });
}

bool has_provider(const TutorialContext& c) { return any_kind(c.world, ItemKind::Provider); }
bool delivered(const TutorialContext& c) { return c.world.get_fleet().get_progress().done_count() > 0; }

bool bought_unloading(const TutorialContext& c) {
    return c.world.get_fleet().get_progress().bought(tech_index("Unloading"));
}

bool unloader_on_bridge(const TutorialContext& c) {
    return any_building(c.world, [](const FleetShip& s, GridPos p, const Building& b) {
        return dynamic_cast<const Unloader*>(&b) && s.ship.unload_source(p) == &s.ship.get_bridge();
    });
}
bool delivered_from_bridge(const TutorialContext& c) {
    return c.gained(kUnloadedFromBridge) > 0 && c.gained(kProviderHanded) > 0;
}

bool requested(const TutorialContext& c) {
    for (const std::unique_ptr<FleetShip>& s : c.world.get_fleet().get_ships())
        if (!s->ship.get_bridge().get_requests().empty())
            return true;
    return false;
}
bool only_when_requested(const TutorialContext& c) {
    return any_of_type<Machine>(c.world, [](const Machine& m) { return m.get_only_when_requested(); }) ||
           any_of_type<Collector>(c.world, [](const Collector& k) { return k.get_only_when_requested(); });
}

bool reached_target(const TutorialContext& c) {
    const std::optional<int> t = c.tutorial.target_sector();
    return t && c.world.get_map().at(*t).visited;
}
bool carbon_there(const TutorialContext& c) {
    const std::optional<int> t = c.tutorial.target_sector();
    const FleetShip& flag = c.world.get_fleet().flagship();
    return t && flag.sector == *t && !flag.in_transit() && more_than_at_start(c, Carbon);
}
bool fuel_cells(const TutorialContext& c) { return machine_making(c.world, FuelCell); }
bool back_home(const TutorialContext& c) {
    if (!c.done("jump_there"))
        return false;
    const int flag = c.world.get_fleet().flagship().id;
    return std::any_of(c.events.begin(), c.events.end(), [&](const Event& e) {
        return e.kind == EventKind::Arrived && e.ship == flag && e.sector == kHomeSector;
    });
}

bool two_ships(const TutorialContext& c) { return c.world.get_fleet().get_ships().size() >= 2; }
bool built_on_new_ship(const TutorialContext& c) {
    for (const std::unique_ptr<FleetShip>& s : c.world.get_fleet().get_ships())
        if (!is_flagship(c.world, *s) && s->ship.built_count() > 0)
            return true;
    return false;
}

bool lane_open(const TutorialContext& c) {
    for (const Dock& d : c.world.get_fleet().get_docks())
        if (std::any_of(d.lanes.begin(), d.lanes.end(), [](Lane l) { return l != Lane::Off; }))
            return true;
    return false;
}
bool sent_across(const TutorialContext& c) { return c.gained(kDockMoved) > 0; }
bool undocked(const TutorialContext& c) {
    const Fleet& fleet = c.world.get_fleet();
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        if (!is_flagship(c.world, *s) && !fleet.docked(s->id))
            return true;
    return false;
}
bool docked_again(const TutorialContext& c) {
    return c.done("undock") && !c.world.get_fleet().get_docks().empty();
}

bool miner(const TutorialContext& c) { return c.gained(kMinerReceived) > 0; }
bool field_route(const TutorialContext& c) {
    for (const std::unique_ptr<FleetShip>& s : c.world.get_fleet().get_ships()) {
        bool home = false;
        bool field = false;
        for (const RouteStop& stop : s->route.stops) {
            home = home || stop.sector == kHomeSector;
            field = field || (stop.sector != kHomeSector && c.world.get_map().at(stop.sector).field);
        }
        if (home && field)
            return true;
    }
    return false;
}
bool route_running(const TutorialContext& c) {
    for (const std::unique_ptr<FleetShip>& s : c.world.get_fleet().get_ships())
        if (s->route.running)
            return true;
    return false;
}
bool full_loop(const TutorialContext& c) {
    const std::vector<int>& seen = c.route_stops_seen();
    const FleetShip* s = running_route_ship(c.world, c.route_ship());
    return s && seen.size() == s->route.stops.size() && s->route.arrived && s->route.next == seen.front();
}

// A task done by any of `signals`.
TutorialTask by_signal(const char* id, const char* label, std::vector<TutorialSignal> signals) {
    return {id, label, std::move(signals), nullptr};
}

// A task done once `check` holds.
TutorialTask by_check(const char* id, const char* label, TutorialCheck check) {
    return {id, label, {}, check};
}

TutorialStep make_step(const char* id, const char* title, std::vector<TutorialTask> tasks,
                       std::vector<ItemKind> counts = {}, std::vector<ItemStack> grant = {},
                       bool grant_skiff = false) {
    return {id, title, kTutorialPlaceholder, std::move(tasks), std::move(counts), std::move(grant), grant_skiff};
}

std::vector<TutorialStep> make_steps() {
    return {
        make_step("look_around", "Find your way around",
                  {
                      by_signal("zoom", "Zoom with the mouse wheel", {Signal::Zoomed}),
                      by_signal("pan", "Pan with W A S D, or drag with the middle mouse button", {Signal::Panned}),
                      by_signal("turn", "Turn the view with , or .", {Signal::TurnedView}),
                  }),
        make_step("starting_kit", "The bridge and the starting kit",
                  {
                      by_signal("open_cargo", "Open the Cargo tab, or click the bridge",
                                {Signal::OpenedCargo, Signal::InspectedBridge}),
                  }),
        make_step("first_collector", "First collector and belts",
                  {
                      by_check("place_collector", "Place an asteroid collector", has_collector),
                      by_check("belt_to_bridge", "Belt its ore into the bridge", ore_in_bridge),
                  },
                  {IronOre}),
        make_step("smelting", "Smelting",
                  {
                      by_check("place_furnace", "Place a solar furnace set to Iron plate", iron_furnace),
                      by_check("iron_plates", "Get iron plates into the bridge", iron_plates),
                      by_check("aim_copper", "Place a second asteroid collector for copper ore", aimed_at_copper),
                      by_check("copper_plates", "Make copper plates the same way", copper_plates),
                  },
                  {IronPlate, CopperPlate}),
        make_step("hand_crafting", "Hand-crafting",
                  {
                      by_check("craft_gear", "Hand-craft a gear", crafted_gear),
                      by_check("craft_circuit", "Hand-craft a circuit", crafted_circuit),
                  }),
        make_step("assembly", "Assembly",
                  {
                      by_check("place_fabricator", "Place the Fabricator Mk1 set to Gear or Circuit",
                               component_fabricator),
                      by_check("fabricator_made", "Feed it by belt until it makes one", fabricator_made),
                  }),
        // Playtest the grant: the first quota is about 150 raw resources,
        // several minutes for the starting two collectors alone.
        make_step("first_delivery", "The first delivery",
                  {
                      by_signal("open_deliveries", "Open the Deliveries list", {Signal::OpenedDeliveries}),
                      by_check("place_provider", "Place the provider", has_provider),
                      by_check("deliver", "Complete a delivery", delivered),
                  },
                  {}, {{AsteroidCollector, 2}, {SolarFurnace, 1}, {TransportBelt, 30}}),
        make_step("shop", "The Shop",
                  {
                      by_signal("open_shop", "Open the Shop", {Signal::OpenedShop}),
                      by_check("buy_unloading", "Buy Unloading", bought_unloading),
                  }),
        make_step("unloaders", "Unloaders",
                  {
                      by_check("place_unloader", "Place an unloader against the bridge", unloader_on_bridge),
                      by_check("deliver_from_bridge", "Unload from the bridge into the provider",
                               delivered_from_bridge),
                  }),
        make_step("control", "Keeping a factory under control",
                  {
                      by_check("request", "Set an item request on the bridge", requested),
                      by_check("only_when_requested",
                               "Turn on \"run only while requested\" for a machine or collector", only_when_requested),
                      by_signal("paste_settings", "Paste settings onto another building (Shift+click)",
                                {Signal::PastedSettings}),
                  }),
        make_step("star_map", "The star map",
                  {
                      by_signal("open_map", "Open the star map", {Signal::OpenedMap}),
                      by_signal("hover_sector", "Hover a sector to see its reserves", {Signal::HoveredSector}),
                      by_signal("select_target", "Click the carbon field nearest Home",
                                {Signal::SelectedTargetSector}),
                  }),
        make_step("jump", "Jumping",
                  {
                      by_check("jump_there", "Jump to the carbon field", reached_target),
                      by_check("gather_carbon", "Gather carbon there", carbon_there),
                      by_check("fuel_cell", "Set a fabricator to Fuel cell", fuel_cells),
                      by_check("jump_home", "Jump back to Home", back_home),
                  },
                  {Carbon}),
        make_step("second_ship", "A second ship",
                  {
                      by_signal("open_build_ship", "Open Build a new ship", {Signal::OpenedBuildShip}),
                      by_check("launch", "Launch a Skiff", two_ships),
                      by_check("build_on_it", "Build something on the new ship", built_on_new_ship),
                  },
                  {}, {}, true),
        make_step("docking", "Docking",
                  {
                      by_check("open_lane", "Open a lane between the two ships", lane_open),
                      by_check("send_across", "Send an item across", sent_across),
                      by_check("undock", "Undock the two ships", undocked),
                      by_check("dock_again", "Dock them again by clicking a free port", docked_again),
                  }),
        make_step("freight_route", "Freight routes",
                  {
                      by_check("miner", "Build a collector on the second ship, belted into its bridge", miner),
                      by_check("route", "Give it a route with a stop at a field and a stop at Home", field_route),
                      by_check("start_route", "Start the route", route_running),
                      by_check("full_loop", "Let it run a full loop", full_loop),
                  },
                  {}, {{AsteroidCollector, 2}, {TransportBelt, 20}, {ItemKind::Unloader, 1}}),
        make_step("scaling_up", "Scaling up",
                  {
                      by_signal("copy", "Copy part of a ship", {Signal::CopiedBlueprint}),
                      by_signal("paste", "Paste it", {Signal::PastedBlueprint}),
                  }),
    };
}

// The carbon field nearest Home: fewest jumps, then shortest distance on
// the map; failing that, the nearest sector with carbon left.
std::optional<int> pick_target(const StarMap& map) {
    std::vector<int> hops(static_cast<std::size_t>(map.size()), -1);
    hops[kHomeSector] = 0;
    for (std::deque<int> queue{kHomeSector}; !queue.empty(); queue.pop_front())
        for (const int j : map.at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    const Sector& home = map.at(kHomeSector);
    const auto further = [&](int a, int b) {
        const int ha = hops[static_cast<std::size_t>(a)];
        const int hb = hops[static_cast<std::size_t>(b)];
        if (ha != hb)
            return ha > hb;
        const auto d2 = [&](const Sector& s) { return (s.x - home.x) * (s.x - home.x) + (s.y - home.y) * (s.y - home.y); };
        return d2(map.at(a)) > d2(map.at(b));
    };
    std::optional<int> field;
    std::optional<int> any;
    for (int i = 0; i < map.size(); ++i) {
        if (i == kHomeSector || hops[static_cast<std::size_t>(i)] < 0)
            continue;
        if (map.at(i).field == Carbon && (!field || further(*field, i)))
            field = i;
        if (map.at(i).left(Carbon) > 0 && (!any || further(*any, i)))
            any = i;
    }
    return field ? field : any;
}

// Whether a belt next to the provider at `p` waits to hand it an item.
bool goods_waiting(const Ship& ship, GridPos p, const Building& provider) {
    const GridSize size = provider.footprint();
    for (int y = p.y - 1; y <= p.y + size.h; ++y)
        for (int x = p.x - 1; x <= p.x + size.w; ++x) {
            const GridPos q{x, y};
            const bool inside = x >= p.x && x < p.x + size.w && y >= p.y && y < p.y + size.h;
            const bool corner = (x < p.x || x >= p.x + size.w) && (y < p.y || y >= p.y + size.h);
            if (inside || corner)
                continue;
            const auto* belt = dynamic_cast<const Conveyor*>(ship.building_at(q));
            if (belt && ship.building_at(neighbor(q, belt->facing())) == &provider && belt->item_at_front())
                return true;
        }
    return false;
}

}  // namespace

const std::vector<TutorialStep>& tutorial_steps() {
    static const std::vector<TutorialStep> steps = make_steps();
    return steps;
}

int tutorial_step_count() {
    return static_cast<int>(tutorial_steps().size());
}

std::optional<std::size_t> tutorial_step_index(std::string_view id) {
    const std::vector<TutorialStep>& steps = tutorial_steps();
    for (std::size_t i = 0; i < steps.size(); ++i)
        if (steps[i].id == id)
            return i;
    return std::nullopt;
}

namespace {

// The hints' ids, and what each says.
constexpr const char* kMachineNoRecipe = "machine_no_recipe";
constexpr const char* kCollectorFull = "collector_full";
constexpr const char* kCollectorNothing = "collector_nothing";
constexpr const char* kUnloaderNoStorage = "unloader_no_storage";
constexpr const char* kProviderAway = "provider_away";
constexpr const char* kJumpNoFuel = "jump_no_fuel";
constexpr const char* kJumpDocked = "jump_docked";
constexpr const char* kBuildNoHull = "build_no_hull";
constexpr const char* kBuildNoneLeft = "build_none_left";

}  // namespace

const std::vector<const char*>& tutorial_hint_ids() {
    static const std::vector<const char*> ids = {kMachineNoRecipe, kCollectorFull,  kCollectorNothing,
                                                 kUnloaderNoStorage, kProviderAway, kJumpNoFuel,
                                                 kJumpDocked,      kBuildNoHull,    kBuildNoneLeft};
    return ids;
}

const TutorialStep* Tutorial::current_step() const {
    return finished_ ? nullptr : &tutorial_steps()[step];
}

int Tutorial::count_at_start(ItemKind kind) const {
    for (const ItemStack& c : counts)
        if (c.kind == kind)
            return c.count;
    return 0;
}

long long Tutorial::gained(int tally) const {
    return tally >= 0 && static_cast<std::size_t>(tally) < tally_gained.size()
               ? tally_gained[static_cast<std::size_t>(tally)]
               : 0;
}

void Tutorial::begin(World& world) {
    step = 0;
    finished_ = false;
    start_step(world);
}

void Tutorial::take_counts(const World& world) {
    counts.clear();
    for (const ItemKind kind : tutorial_steps()[step].counts)
        counts.push_back({kind, bridge_count(world, kind)});
}

void Tutorial::start_step(World& world) {
    const TutorialStep& s = tutorial_steps()[step];
    done.assign(s.tasks.size(), false);
    take_counts(world);
    route_stops_seen.clear();
    route_ship = 0;
    tally_gained.assign(kTallyCount, 0);
    if ((std::string_view(s.id) == "star_map" || std::string_view(s.id) == "jump") && !target)
        target = pick_target(world.get_map());
    Inventory& stock = world.flagship().stock();
    stock.add(s.grant);
    if (s.grant_skiff)
        for (const ItemStack& c : starter_layout().cost)
            if (stock.count(c.kind) < c.count)
                stock.add(c.kind, c.count - stock.count(c.kind));
}

void Tutorial::advance(World& world) {
    if (step + 1 >= tutorial_steps().size()) {
        finished_ = true;
        hint_.reset();
        return;
    }
    ++step;
    start_step(world);
}

void Tutorial::update_tallies(const World& world) {
    const bool fresh = tally_last.size() != kTallyCount;
    if (fresh)
        tally_last.assign(kTallyCount, 0);
    if (tally_gained.size() != kTallyCount)
        tally_gained.assign(kTallyCount, 0);
    for (int t = 0; t < kTallyCount; ++t) {
        const long long now = tally_now(world, t);
        long long& last = tally_last[static_cast<std::size_t>(t)];
        // Down when a building goes (taking its count with it): follow it
        // down, and count only what goes up.
        if (now > last && !fresh)
            tally_gained[static_cast<std::size_t>(t)] += now - last;
        last = now;
    }
}

void Tutorial::watch_route(const World& world) {
    if (finished_ || std::string_view(tutorial_steps()[step].id) != "freight_route")
        return;
    const FleetShip* s = running_route_ship(world, route_ship);
    if (!s) {
        // The first ship running a route. A loaded game watches it from
        // where the save left off; another ship starts afresh.
        const bool loaded = route_ship == 0;
        for (const std::unique_ptr<FleetShip>& f : world.get_fleet().get_ships())
            if ((s = running_route_ship(world, f->id)))
                break;
        if (!s)
            return;
        if (!loaded)
            route_stops_seen.clear();
        route_ship = s->id;
    }
    const Route& r = s->route;
    const int stops = static_cast<int>(r.stops.size());
    if (std::any_of(route_stops_seen.begin(), route_stops_seen.end(), [&](int i) { return i >= stops; }))
        route_stops_seen.clear();
    if (r.arrived && r.next < stops &&
        std::find(route_stops_seen.begin(), route_stops_seen.end(), r.next) == route_stops_seen.end())
        route_stops_seen.push_back(r.next);
}

void Tutorial::offer_hint(TutorialHint hint) {
    if (finished_ || hint_ ||
        std::find(hints_shown.begin(), hints_shown.end(), hint.id) != hints_shown.end())
        return;
    hints_shown.emplace_back(hint.id);
    hint_ = std::move(hint);
}

void Tutorial::watch_hints(const World& world) {
    const Fleet& fleet = world.get_fleet();
    // The building a hint is about went: so does the hint.
    if (hint_ && hint_->ship != 0) {
        const FleetShip* s = fleet.find(hint_->ship);
        if (!s || !s->ship.building_anchored_at(hint_->cell))
            hint_.reset();
    }
    const Tick now = world.get_tick();
    std::vector<Trouble> still;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        const Ship& ship = s->ship;
        for (const GridPos p : ship.placement_order()) {
            const Building& b = *ship.building_anchored_at(p);
            const char* id = nullptr;
            const char* text = nullptr;
            if (const auto* m = dynamic_cast<const Machine*>(&b); m && !m->get_recipe()) {
                id = kMachineNoRecipe;
                text = "This machine has no recipe, so it makes nothing. Click it, and pick one.";
            } else if (const auto* k = dynamic_cast<const Collector*>(&b)) {
                if (k->is_exhausted() && !s->in_transit()) {
                    id = kCollectorNothing;
                    text = "This collector has nothing to gather here. Aim it at an ore this sector has: the "
                           "star map shows what's left where.";
                } else if (k->full() && !k->on_standby()) {
                    id = kCollectorFull;
                    text = "This collector's buffer is full, so it has stopped. Belt its output away: into the "
                           "bridge, or a machine.";
                }
            } else if (dynamic_cast<const Unloader*>(&b) && !ship.unload_source(p)) {
                id = kUnloaderNoStorage;
                text = "This unloader has no bridge or cargo hold behind it, so it takes nothing. Turn it to "
                       "face away from one.";
            } else if (dynamic_cast<const Provider*>(&b) && (s->sector != kHomeSector || s->in_transit()) &&
                       goods_waiting(ship, p, b)) {
                id = kProviderAway;
                text = "Providers hand goods over only at Home. Bring this ship home to deliver.";
            }
            if (!id)
                continue;
            const auto seen = std::find_if(trouble.begin(), trouble.end(),
                                           [&](const Trouble& t) { return t.ship == s->id && t.cell == p; });
            const Tick since = seen == trouble.end() ? now : seen->since;
            still.push_back({s->id, p, since});
            if (now - since >= kTutorialHintTicks)
                offer_hint({id, text, s->id, p});
        }
    }
    trouble = std::move(still);
}

int Tutorial::update(World& world, const std::vector<Event>& events) {
    if (finished_)
        return 0;
    update_tallies(world);
    watch_route(world);
    // The carbon gathered at the target counts from the flagship's arrival
    // there.
    if (std::string_view(tutorial_steps()[step].id) == "jump" && target)
        for (const Event& e : events)
            if (e.kind == EventKind::Arrived && e.ship == world.get_fleet().flagship().id && e.sector == *target)
                for (ItemStack& c : counts)
                    if (c.kind == ItemKind::Carbon)
                        c.count = bridge_count(world, ItemKind::Carbon);
    int ended = 0;
    while (!finished_) {
        const TutorialStep& s = tutorial_steps()[step];
        const TutorialContext context{world, *this, events};
        for (std::size_t i = 0; i < s.tasks.size(); ++i)
            if (!done[i] && s.tasks[i].check && s.tasks[i].check(context))
                done[i] = true;
        if (std::find(done.begin(), done.end(), false) != done.end())
            break;
        ++ended;
        advance(world);
        watch_route(world);
    }
    if (!finished_)
        watch_hints(world);
    return ended;
}

void Tutorial::signal(TutorialSignal signal) {
    if (finished_)
        return;
    const TutorialStep& s = tutorial_steps()[step];
    for (std::size_t i = 0; i < s.tasks.size(); ++i)
        if (std::find(s.tasks[i].signals.begin(), s.tasks[i].signals.end(), signal) != s.tasks[i].signals.end())
            done[i] = true;
}

void Tutorial::skip_step(World& world) {
    if (!finished_)
        advance(world);
}

void Tutorial::jump_failed(JumpResult result) {
    if (result == JumpResult::NotCharged)
        offer_hint({kJumpNoFuel,
                    "Not every thruster is charged. They fill up from the fuel cells in the bridge: make more from "
                    "carbon, in a fabricator.",
                    0,
                    {}});
    else if (result == JumpResult::Docked)
        offer_hint({kJumpDocked, "Docked ships can't jump. Undock first: click a docked lane, then Undock.", 0, {}});
}

void Tutorial::build_failed(BuildResult result) {
    if (result == BuildResult::NoHull)
        offer_hint({kBuildNoHull, "Buildings go only on the ship's hull, whose shape its layout fixes.", 0, {}});
    else if (result == BuildResult::NoneInInventory)
        offer_hint({kBuildNoneLeft,
                    "None of those left in the bridge. Hand-craft more in the Craft tab, or right-click the "
                    "palette icon.",
                    0,
                    {}});
}
