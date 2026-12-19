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

// A Fabricator Mk1 making circuits (two ingredients, so two belts in).
bool assembles_circuits(const Machine& m) {
    return m.item_kind() == FabricatorMk1 && m.get_recipe() && m.get_recipe()->outputs.front().kind == Circuit;
}

int bridge_count(const World& world, ItemKind kind) {
    return world.flagship().inventory().count(kind);
}

// The flagship's bridge holds more of `kind` than when the step started.
bool more_than_at_start(const TutorialContext& c, ItemKind kind) {
    return bridge_count(c.world, kind) > c.tutorial.count_at_start(kind);
}

int hand_crafted(const World& world, ItemKind kind) {
    return world.get_fleet().get_pack().hand_crafted_count(kind);
}

bool is_flagship(const World& world, const FleetShip& s) {
    return s.id == world.get_fleet().flagship().id;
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

bool placed_belt(const TutorialContext& c) { return c.world.flagship().has_building(TransportBelt); }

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

bool circuit_fabricator(const TutorialContext& c) { return any_of_type<Machine>(c.world, assembles_circuits); }
bool fabricator_made(const TutorialContext& c) {
    return any_of_type<Machine>(c.world,
                                [](const Machine& m) { return assembles_circuits(m) && m.crafts_finished() > 0; });
}

// How many of each machine the More machines step has the player
// hand-craft.
constexpr int kCraftCollectors = 2;
constexpr int kCraftFurnaces = 1;
constexpr int kCraftFabricators = 1;
bool crafted_collectors(const TutorialContext& c) {
    return hand_crafted(c.world, AsteroidCollector) >= kCraftCollectors;
}
bool crafted_furnace(const TutorialContext& c) { return hand_crafted(c.world, SolarFurnace) >= kCraftFurnaces; }
bool crafted_fabricator(const TutorialContext& c) {
    return hand_crafted(c.world, FabricatorMk1) >= kCraftFabricators;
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

// A task done by any of `signals`.
TutorialTask by_signal(const char* id, const char* label, std::vector<TutorialSignal> signals) {
    return {id, label, std::move(signals), nullptr};
}

// A task done once `check` holds.
TutorialTask by_check(const char* id, const char* label, TutorialCheck check) {
    return {id, label, {}, check};
}

TutorialStep make_step(const char* id, const char* title, const char* text, std::vector<TutorialTask> tasks,
                       std::vector<ItemKind> counts = {}, std::vector<ItemStack> grant = {},
                       bool grant_skiff = false) {
    return {id, title, text, std::move(tasks), std::move(counts), std::move(grant), grant_skiff};
}

std::vector<TutorialStep> make_steps() {
    return {
        make_step("look_around", "Find your way around",
                  "Your flagship is the ship in the middle of the screen, and the little yellow drone below its "
                  "bridge is you. Hold W A S D to fly it over the hull: the view stays on you. Scroll the mouse "
                  "wheel to zoom, and press , or . to turn the view a quarter. The bar along the bottom always "
                  "lists the keys that do something right now.",
                  {
                      by_signal("zoom", "Zoom with the mouse wheel", {Signal::Zoomed}),
                      by_signal("pan", "Fly with W A S D", {Signal::Panned}),
                      by_signal("turn", "Turn the view with , or .", {Signal::TurnedView}),
                  }),
        make_step("starting_kit", "Your inventory and the bridge",
                  "You carry an inventory of your own, of 40 slots, each holding a stack of one item: every "
                  "building you place comes out of it, and the starting kit is in it. The bridge, the big square "
                  "in the middle of the ship, has 36 slots of its own: it's where your factory's belts deliver, "
                  "and you take what it holds by hand. Once every slot is full, it takes nothing more from its "
                  "belts. Press E to open your inventory and see what you carry.",
                  {
                      by_signal("open_cargo", "Open your inventory (E), or click the bridge",
                                {Signal::OpenedCargo, Signal::InspectedBridge}),
                  }),
        make_step("place_remove", "Placing and removing",
                  "Click to place, right-click to remove, within your reach: the ring round you while you build. "
                  "Pick the transport belt in the build palette on the left (or press its number key), then click on the hull to "
                  "place one; hold the button and drag to lay a line, and press R to turn it first. Click "
                  "beyond the ring and a ghost goes down instead: your drone builds it as soon as you fly close. "
                  "Right-click any building to remove it: it goes back into your inventory, with whatever was "
                  "inside it, so a mistake costs nothing. Ctrl+Z undoes too.",
                  {
                      by_check("place_belt", "Place a transport belt", placed_belt),
                      by_signal("plan_ghost", "Click beyond your reach to place a ghost, then fly to it",
                                {Signal::PlannedGhost}),
                      by_signal("remove", "Right-click a building to remove it", {Signal::RemovedBuilding}),
                  }),
        make_step("first_collector", "First collector and belts",
                  "Asteroid collectors gather raw resources from the sector the ship is in. Place one on the "
                  "hull, then lay a line of belts from it to the bridge, with the arrows pointing toward the "
                  "bridge. A collector stops when its buffer is full, so always give it a belt out.",
                  {
                      by_check("place_collector", "Place an asteroid collector", has_collector),
                      by_check("belt_to_bridge", "Belt its ore into the bridge", ore_in_bridge),
                  },
                  {IronOre}),
        make_step("smelting", "Smelting",
                  "A solar furnace turns ore into plates. Place one between the collector and the bridge, click "
                  "it and set its recipe to Iron plate, then belt the ore into it and the plates on into the "
                  "bridge. Do the same for copper: place the second collector, click it to aim it at copper ore, "
                  "and run it through the second furnace, set to Copper plate. Nearly everything is made from "
                  "plates, so keep both lines running.",
                  {
                      by_check("place_furnace", "Place a solar furnace set to Iron plate", iron_furnace),
                      by_check("iron_plates", "Get iron plates into the bridge", iron_plates),
                      by_check("aim_copper", "Place a second asteroid collector for copper ore", aimed_at_copper),
                      by_check("copper_plates", "Make copper plates the same way", copper_plates),
                  },
                  {IronPlate, CopperPlate}),
        make_step("hand_crafting", "Hand-crafting",
                  "You craft items by hand from what's in your own inventory. Fly up to the bridge, click it, "
                  "and click its iron and copper plates to take them. Then open your inventory (E) and click Gear (2 "
                  "iron plates), then Circuit (an iron plate and a copper plate). Hand-crafting is slow: next, "
                  "a fabricator will craft for you.",
                  {
                      by_signal("take_plates", "Take plates from the bridge (click it, then click them)",
                                {Signal::TookItems}),
                      by_check("craft_gear", "Hand-craft a gear", crafted_gear),
                      by_check("craft_circuit", "Hand-craft a circuit", crafted_circuit),
                  }),
        make_step("assembly", "Assembly",
                  "A fabricator crafts on its own, as long as its ingredients are belted in. Place the fabricator, "
                  "click it and set it to Circuit. A circuit takes an iron plate and a copper plate, so it needs a "
                  "belt of each coming in, and a belt taking its circuits to the bridge. A building hands its "
                  "output to every belt leading away from it in turn, so a second belt out of a furnace splits "
                  "its plates between the bridge and the fabricator.",
                  {
                      by_check("place_fabricator", "Place the fabricator, set to Circuit", circuit_fabricator),
                      by_check("fabricator_made", "Belt iron and copper plates into it until it makes a circuit",
                               fabricator_made),
                  }),
        make_step("craft_machines", "More machines",
                  "The first delivery needs a bigger factory. In your inventory (E), hand-craft two asteroid "
                  "collectors, a solar furnace and a fabricator (right-clicking a building in the build palette "
                  "crafts one too). Collectors and fabricators take plates, gears and circuits. A solar furnace "
                  "takes silica and iron ore: aim a collector at silica and belt it into the bridge, with some "
                  "iron ore, then take them from the bridge by hand. Later on, set a fabricator to the machine you need and let it build them for you: "
                  "it's much faster than crafting each one by hand.",
                  {
                      by_check("craft_collectors", "Hand-craft 2 asteroid collectors", crafted_collectors),
                      by_check("craft_furnace", "Hand-craft a solar furnace", crafted_furnace),
                      by_check("craft_fabricator", "Hand-craft a fabricator", crafted_fabricator),
                  }),
        // Playtest the grant: the first quota is about 150 raw resources,
        // several minutes for a starting factory alone.
        make_step("first_delivery", "The first delivery",
                  "Home pays currency for deliveries, and currency buys new technology. Open the Deliveries list "
                  "on the top bar to see what's asked for. Place the provider, and belt the items asked for into "
                  "it: it hands them over while the ship is at Home. Put the machines you just made to work on "
                  "more plate and component lines, so the delivery fills faster.",
                  {
                      by_signal("open_deliveries", "Open the Deliveries list", {Signal::OpenedDeliveries}),
                      by_check("place_provider", "Place the provider", has_provider),
                      by_check("deliver", "Complete a delivery", delivered),
                  },
                  {}, {{TransportBelt, 30}}),
        make_step("shop", "The Shop",
                  "The Shop is the tech tree, where currency buys new buildings and recipes. Open it from the top "
                  "bar, click Unloading in the first column, and buy it. The game is paused while the Shop is "
                  "open: Back to the ship (or Esc) returns. Short of currency? Complete another delivery first.",
                  {
                      by_signal("open_shop", "Open the Shop", {Signal::OpenedShop}),
                      by_check("buy_unloading", "Buy Unloading", bought_unloading),
                  }),
        make_step("unloaders", "Unloaders",
                  "An unloader takes items out of the bridge (or a cargo hold) behind it and puts them on the "
                  "belt in front. Hand-craft one, place it against the bridge, facing away from it, and belt its "
                  "output into the provider. Click it to choose which item it takes. Now the bridge's stock can "
                  "feed deliveries and machines.",
                  {
                      by_check("place_unloader", "Place an unloader against the bridge", unloader_on_bridge),
                      by_check("deliver_from_bridge", "Unload from the bridge into the provider",
                               delivered_from_bridge),
                  }),
        make_step("control", "Keeping a factory under control",
                  "A factory left to run fills the bridge with things you don't need. Click the bridge, open Requests and add an "
                  "item request: how many of an item to keep. Then click a machine or collector and turn on "
                  "\"run only while requested\": it works only while the bridge holds fewer than asked for. To "
                  "set up several the same way, Shift+right-click one to copy its settings, and Shift+left-click "
                  "the others to paste them.",
                  {
                      by_check("request", "Set an item request on the bridge", requested),
                      by_check("only_when_requested",
                               "Turn on \"run only while requested\" for a machine or collector", only_when_requested),
                      by_signal("paste_settings", "Paste settings onto another building (Shift+click)",
                                {Signal::PastedSettings}),
                  }),
        make_step("star_map", "The star map",
                  "Every sector has its own reserves of each ore, and they run out. Open the star map (M), hover "
                  "a sector to see what it holds, then click the carbon field nearest Home. Carbon is what fuel "
                  "cells are made from.",
                  {
                      by_signal("open_map", "Open the star map", {Signal::OpenedMap}),
                      by_signal("hover_sector", "Hover a sector to see its reserves", {Signal::HoveredSector}),
                      by_signal("select_target", "Click the carbon field nearest Home",
                                {Signal::SelectedTargetSector}),
                  }),
        make_step("jump", "Jumping",
                  "A jump needs every thruster fully charged, and they refill from the fuel cells in the bridge. "
                  "Always keep enough fuel cells to jump home again. With the carbon field picked on the star "
                  "map, press Jump. Once there, aim a collector at carbon and belt it into the bridge, set a "
                  "fabricator to Fuel cell to turn carbon into fuel, then jump back to Home.",
                  {
                      by_check("jump_there", "Jump to the carbon field", reached_target),
                      by_check("gather_carbon", "Gather carbon there", carbon_there),
                      by_check("fuel_cell", "Set a fabricator to Fuel cell", fuel_cells),
                      by_check("jump_home", "Jump back to Home", back_home),
                  },
                  {Carbon}),
        make_step("second_ship", "A second ship",
                  "More ships mean more room for factories. Open Build a new ship from the fleet panel, pick the "
                  "Skiff (you've been given what it costs), and launch it onto one of the flagship's docking "
                  "ports. Fly across the docking port onto it and build something there: every ship builds "
                  "from your inventory. To see a ship from afar, press V (or click its row in the fleet panel) "
                  "for remote view: what you build there goes down as ghosts, for your drone to build once you "
                  "fly over. V again brings you back.",
                  {
                      by_signal("open_build_ship", "Open Build a new ship", {Signal::OpenedBuildShip}),
                      by_check("launch", "Launch a Skiff", two_ships),
                      by_check("build_on_it", "Build something on the new ship", built_on_new_ship),
                  },
                  {}, {}, true),
        make_step("docking", "Docking",
                  "Docked ships pass items through the lanes of the ports they're docked at. Click a lane of the "
                  "docked port and set which way it carries items, then belt something into it to send it "
                  "across. Undock from the same pop-up (you go with whichever ship you're aboard), then dock "
                  "again: click a free docking port, and pick a port of the other ship to dock with. Docked "
                  "ships can't jump: undock first.",
                  {
                      by_check("open_lane", "Open a lane between the two ships", lane_open),
                      by_check("send_across", "Send an item across", sent_across),
                      by_check("undock", "Undock the two ships", undocked),
                      by_check("dock_again", "Dock them again by clicking a free port", docked_again),
                  }),
        make_step("freight_route", "Freight routes",
                  "A ship with a freight route flies between sectors on its own. While it's still docked, fly "
                  "onto the second ship and build a collector on it, belted into its bridge. It burns fuel on "
                  "every jump from its own bridge, so take some fuel cells from the flagship's bridge, then click "
                  "the second ship's bridge and click them in your slots to put them in. Fly back to the "
                  "flagship, or you'll leave with the ship. Then give it a route (click its bridge, then Freight route): a stop at "
                  "a field, and a stop at Home (the star map's Add to this ship's route button adds one). Start "
                  "it, and it undocks on its own.",
                  {
                      by_check("miner", "Build a collector on the second ship, belted into its bridge", miner),
                      by_check("route", "Give it a route with a stop at a field and a stop at Home", field_route),
                      by_check("start_route", "Start the route", route_running),
                  },
                  {}, {{AsteroidCollector, 2}, {TransportBelt, 20}, {ItemKind::Unloader, 1}}),
        make_step("scaling_up", "Scaling up",
                  "Once part of a factory works, copy it rather than building it again. Press Ctrl+C and drag a "
                  "box over the buildings to copy, then Ctrl+V to paste it, on this ship or another. A paste "
                  "goes down as ghosts, which your drone builds from your inventory as you fly over them. The "
                  "Blueprint library (B) keeps copies to use later.",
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
    // The trouble a hint is about was put right (a recipe picked, a belt
    // laid...): the hint goes too.
    if (hint_ && hint_->ship != 0 &&
        std::none_of(trouble.begin(), trouble.end(),
                     [&](const Trouble& t) { return t.ship == hint_->ship && t.cell == hint_->cell; }))
        hint_.reset();
}

int Tutorial::update(World& world, const std::vector<Event>& events) {
    if (finished_)
        return 0;
    update_tallies(world);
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
                    "You have none of those, so it went down as a ghost: it's built once you have one. Hand-craft "
                    "more in your inventory (E), right-click the palette icon, or take some from the bridge (click "
                    "it, then click them).",
                    0,
                    {}});
}
