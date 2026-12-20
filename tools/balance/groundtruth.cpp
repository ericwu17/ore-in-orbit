// groundtruth.cpp — step 2 of the balance analysis: ground truth from the
// real World, tick by tick, to calibrate the whole-game model (model.cpp).
//
//   G1  collectors round a skiff's bridge: rates at home and on a field,
//       and how soon the bridge fills
//   G2  machines fed by hand: crafts per minute against the recipe table
//   G3  the starting kit only, run by a small bot at home: the first
//       deliveries and the income of the first half hour
//   G4  a skiff miner hauling its own ore: field -> home, docking with the
//       factory at home and unloading over the dock's lanes, by batch size
//   G5  a hauler docking with a miner parked on the field, then with the
//       factory at home
//
//   build-balance/base/bin/groundtruth [seeds=8] [hours=2] > groundtruth.out.md
#include "common.h"

#include <cstdlib>
#include <functional>
#include <map>

using namespace bal;

namespace {

void run(World& w, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t) w.advance_tick();
}

Inventory& pack(World& w) { return w.get_fleet().get_pack().get_inventory(); }

// The bridge's top-left cell on the build grid.
GridPos bridge_cell(const Ship& s) { return layout_to_grid(*s.get_layout(), s.get_layout()->bridge); }

// Places `kind` from the pack (adding one first), asserting it fits.
bool put(World& w, Ship& s, ItemKind kind, GridPos p, Direction d = Direction::North) {
    pack(w).add(kind);
    const BuildResult r = s.place(kind, p, d);
    if (r != BuildResult::Ok) {
        pack(w).take(kind);
        std::fprintf(stderr, "place %s at %d,%d: %s\n", item_name(kind), p.x, p.y, describe(r));
        return false;
    }
    return true;
}

// Collectors touching the bridge, three a side, on the sides listed
// ("NSWE"), aimed at `ore`.
int collector_ring(World& w, Ship& s, ItemKind ore, const char* sides, ItemKind kind = ItemKind::AsteroidCollector) {
    const GridPos b = bridge_cell(s);
    const int f = footprint_of(kind).w;
    const int per = kBridgeSize / f;
    int n = 0;
    for (const char* c = sides; *c; ++c)
        for (int k = 0; k < per; ++k) {
            GridPos p{};
            switch (*c) {
            case 'N': p = {b.x + f * k, b.y - f}; break;
            case 'S': p = {b.x + f * k, b.y + kBridgeSize}; break;
            case 'W': p = {b.x - f, b.y + f * k}; break;
            case 'E': p = {b.x + kBridgeSize, b.y + f * k}; break;
            }
            if (put(w, s, kind, p)) {
                s.set_collector_target(p, ore);
                ++n;
            }
        }
    return n;
}

// Every lane of the docking port on `side` (Left or Right) wired to the
// bridge: `in` belts from the port into the bridge; otherwise unloaders out
// of the bridge (taking `item`) and belts to the port.
void wire_port(World& w, Ship& s, DockSide side, bool in, std::optional<ItemKind> item) {
    const GridPos b = bridge_cell(s);
    for (int lane = 0; lane < kDockLanes; ++lane) {
        const GridPos port = s.port_cell(side, lane);
        const int y = port.y;
        if (side == DockSide::Left) {
            if (in) {
                for (int x = port.x + 1; x < b.x; ++x) put(w, s, ItemKind::TransportBelt, {x, y}, Direction::East);
            } else {
                put(w, s, ItemKind::Unloader, {b.x - 1, y}, Direction::West);
                s.set_filter({b.x - 1, y}, item);
                for (int x = port.x + 1; x < b.x - 1; ++x) put(w, s, ItemKind::TransportBelt, {x, y}, Direction::West);
            }
        } else {
            const int x0 = b.x + kBridgeSize;
            if (in) {
                for (int x = x0; x < port.x; ++x) put(w, s, ItemKind::TransportBelt, {x, y}, Direction::West);
            } else {
                put(w, s, ItemKind::Unloader, {x0, y}, Direction::East);
                s.set_filter({x0, y}, item);
                for (int x = x0 + 1; x < port.x; ++x) put(w, s, ItemKind::TransportBelt, {x, y}, Direction::East);
            }
        }
    }
}

void grant_all(World& w) {
    Progress& p = w.get_fleet().get_progress();
    for (bool any = true; any;) {
        any = false;
        for (std::size_t t = 0; t < all_techs().size(); ++t) any |= p.grant(t);
    }
}

int launch_skiff(World& w) {
    Fleet& fl = w.get_fleet();
    pack(w).add(starter_layout().cost);
    int id = 0;
    const FleetResult r = fl.launch(fl.flagship().id, starter_layout(), &id);
    if (r != FleetResult::Ok) std::fprintf(stderr, "launch: %s\n", describe(r));
    fl.undock(id);
    return id;
}

// --- G1
void g1() {
    std::printf("## G1. Collectors round a skiff's bridge\n\n");
    std::printf("Collectors touching the bridge put their catch straight into it. Rates over the first 60 s; then "
                "how long until the bridge (with its fuel cells) is full and the collectors stall.\n\n");
    Table t({"where", "collectors", "ore/s (first 60 s)", "per collector", "expected (spec)", "bridge full after",
             "ore in it then"});
    struct Case { const char* name; bool field; ItemKind ore; ItemKind kind; const char* sides; };
    for (const Case& c : {Case{"home, iron", false, ItemKind::IronOre, ItemKind::AsteroidCollector, "NSWE"},
                          Case{"iron field", true, ItemKind::IronOre, ItemKind::AsteroidCollector, "NSWE"},
                          Case{"copper field", true, ItemKind::CopperOre, ItemKind::AsteroidCollector, "NSWE"},
                          Case{"iron field, tractor arrays", true, ItemKind::IronOre, ItemKind::TractorArray, "NSWE"},
                          Case{"iridium field, tractor arrays", true, ItemKind::IridiumOre, ItemKind::TractorArray, "NSWE"}}) {
        World w(1);
        grant_all(w);
        if (c.field) {
            for (int s = 1; s < w.get_map().size(); ++s)
                if (w.get_map().at(s).field == c.ore) { w.get_fleet().flagship().sector = s; break; }
        }
        Ship& s = w.flagship();
        const int n = collector_ring(w, s, c.ore, c.sides, c.kind);
        run(w, 60 * kTicksPerSecond);
        const double rate = s.inventory().count(c.ore) / 60.0;
        int sec = 60;
        for (; sec < 3600 && !s.inventory().full() && s.inventory().room_for(c.ore) > 0; ++sec) run(w, kTicksPerSecond);
        t.row({c.name, std::to_string(n), num(rate, 2), num(rate / n, 3), num(gather_rate(c.kind, c.field), 3),
               hms(sec), std::to_string(s.inventory().count(c.ore))});
    }
    t.print();
}

// --- G2
void g2() {
    std::printf("## G2. Machines fed by hand\n\n");
    Table t({"machine", "recipe", "crafts/min measured", "crafts/min from recipe and speed"});
    struct Case { ItemKind machine; ItemKind product; };
    for (const Case& c : {Case{ItemKind::SolarFurnace, ItemKind::IronPlate}, Case{ItemKind::SolarFurnace, ItemKind::Steel},
                          Case{ItemKind::Refinery, ItemKind::IronPlate}, Case{ItemKind::Refinery, ItemKind::Plastic},
                          Case{ItemKind::Refinery, ItemKind::IridiumPlate}, Case{ItemKind::FabricatorMk1, ItemKind::Gear},
                          Case{ItemKind::FabricatorMk1, ItemKind::FuelCell}, Case{ItemKind::FabricatorMk2, ItemKind::Gear},
                          Case{ItemKind::FabricatorMk3, ItemKind::Processor}}) {
        World w(1);
        grant_all(w);
        Ship& s = w.flagship();
        const GridPos p{bridge_cell(s).x - 12, bridge_cell(s).y};
        put(w, s, c.machine, p);
        const Recipe* rec = recipe_for(c.product);
        s.set_recipe(p, rec);
        auto* m = dynamic_cast<Machine*>(s.building_anchored_at(p));
        const Tick T = 600 * kTicksPerSecond;
        for (Tick k = 0; k < T; ++k) {
            for (const ItemStack& in : rec->inputs)
                while (m->accepts(in.kind)) m->receive(in.kind);
            w.advance_tick();
            *m->output_buffer() = Inventory{};
        }
        const double expect = 60.0 * machine_crafting_speed(c.machine) * kTicksPerSecond / static_cast<double>(rec->ticks);
        t.row({item_name(c.machine), recipe_name(*rec), num(m->crafts_finished() / 10.0, 1), num(expect, 1)});
    }
    t.print();
}

// --- G3
struct KitBot {
    World& w;
    Ship& s;
    GridPos colA, colB, furnA, furnB, fab, provider;
    std::vector<GridPos> belt;
    Tick jam_since = 0;
    std::optional<ItemKind> jam_item;
    int cleared = 0;
    explicit KitBot(World& world) : w(world), s(world.flagship()) {
        // collector A -> furnace A -> fabricator <- furnace B <- collector B,
        // the furnaces and the fabricator over a belt to the provider.
        const GridPos b = bridge_cell(s);
        const int x = b.x - 16, y = b.y + 8;
        colA = {x, y + 1};
        furnA = {x + 2, y + 1};
        fab = {x + 4, y};
        furnB = {x + 7, y + 1};
        colB = {x + 9, y + 1};
        for (int i = 2; i <= 8; ++i) belt.push_back({x + i, y + 3});
        provider = {x + 9, y + 3};
        // From the starting kit only (it's all in the pack already).
        auto place = [&](ItemKind k, GridPos p, Direction d = Direction::North) {
            const BuildResult r = s.place(k, p, d);
            if (r != BuildResult::Ok) std::fprintf(stderr, "kit: %s at %d,%d: %s\n", item_name(k), p.x, p.y, describe(r));
        };
        place(ItemKind::AsteroidCollector, colA);
        place(ItemKind::SolarFurnace, furnA);
        place(ItemKind::FabricatorMk1, fab);
        place(ItemKind::SolarFurnace, furnB);
        place(ItemKind::AsteroidCollector, colB);
        for (GridPos p : belt) place(ItemKind::TransportBelt, p, Direction::East);
        place(ItemKind::Provider, provider);
        s.set_collector_target(colA, ItemKind::IronOre);
        s.set_collector_target(colB, ItemKind::IronOre);
        s.set_recipe(furnA, recipe_for(ItemKind::IronPlate));
        s.set_recipe(furnB, recipe_for(ItemKind::IronPlate));
        s.set_recipe(fab, recipe_for(ItemKind::Gear));
    }
    int wanted(ItemKind k) {
        Progress& p = w.get_fleet().get_progress();
        int n = 0;
        for (std::size_t d : p.open_deliveries()) n += p.wanted(d, k);
        return n;
    }
    // What a player would do every few seconds: aim collector B and the
    // fabricator at what's wanted, and take an unwanted item off the
    // belt's end once it has blocked it for 5 s.
    void think() {
        const bool copper = wanted(ItemKind::CopperPlate) > 0 || wanted(ItemKind::Circuit) > 0;
        const bool glass = wanted(ItemKind::Glass) > 0;
        const ItemKind ore_b = copper ? ItemKind::CopperOre : glass ? ItemKind::Silica : ItemKind::IronOre;
        if (dynamic_cast<const Collector*>(s.building_anchored_at(colB))->get_target() != ore_b) {
            s.set_collector_target(colB, ore_b);
            s.set_recipe(furnB, recipe_for(copper ? ItemKind::CopperPlate : glass ? ItemKind::Glass : ItemKind::IronPlate));
        }
        const ItemKind part = wanted(ItemKind::Circuit) > 0 ? ItemKind::Circuit : ItemKind::Gear;
        if (dynamic_cast<const Machine*>(s.building_anchored_at(fab))->get_recipe() != recipe_for(part))
            s.set_recipe(fab, recipe_for(part));
        auto* end = dynamic_cast<Conveyor*>(s.building_anchored_at(belt.back()));
        const std::optional<ItemKind> front = end->item_at_front();
        if (front && wanted(*front) == 0) {
            if (jam_item != front) jam_item = front, jam_since = w.get_tick();
            else if (w.get_tick() - jam_since > 3 * kTicksPerSecond) {
                end->pop_front();
                pack(w).add(*front);
                ++cleared;
            }
        } else {
            jam_item.reset();
        }
    }
};

void g3() {
    std::printf("## G3. The starting kit only, run by a bot at home\n\n");
    std::printf("Collector A (iron) -> furnace A -> Mk1 fabricator <- furnace B <- collector B; furnaces and "
                "fabricator onto a belt to the provider. Every second the bot aims collector B and furnace B at copper "
                "while copper plates or circuits are wanted (else silica, for glass, while glass is wanted), sets the fabricator to circuits while they're wanted "
                "(else gears), and takes an unwanted item off the end of the belt once the belt has been blocked 3 s (as a "
                "player would). No hand-crafting, no techs (so act 2, which wants steel, can't finish), nothing built beyond the kit: the floor of what the kit "
                "alone earns.\n\n");
    World w(1);
    KitBot bot(w);
    Progress& p = w.get_fleet().get_progress();
    std::vector<bool> seen(1000, false);
    Table t({"time", "delivery", "goods", "pays", "currency then"});
    for (int sec = 1; sec <= 3600; ++sec) {
        run(w, kTicksPerSecond);
        bot.think();
        for (std::size_t d = 0; d < p.delivery_count(); ++d)
            if (p.done(d) && !seen[d]) {
                seen[d] = true;
                t.row({hms(sec), p.delivery(d).name, goods_str(p.delivery(d).wants), std::to_string(p.delivery(d).points),
                       std::to_string(p.points())});
            }
    }
    t.print();
    std::printf("After 1 h: %lld currency earned, act %d under way, %d blocking items cleared by hand, home has Fe "
                "%d Cu %d left.\n\n",
                p.earned(), p.act() + 1, bot.cleared, w.get_map().at(0).reserves[0], w.get_map().at(0).reserves[1]);
}

// --- G4, G5: freight
struct RouteRun {
    double ore_per_h = 0, fuel_cells_per_h = 0, cycle_s = 0, one_way_s = 0, idle_share = 0;
    int trips = 0;
    bool stuck = false;
    int jumps = 0;
};

// Runs `w` for `hours`, draining `ore` out of the factory's bridge as it
// arrives (the factory using it), keeping ship `fuel_ship`'s bridge stocked
// with fuel cells at home, and counting what reached the factory.
RouteRun drive(World& w, int hauler, std::vector<int> fuel_ships, ItemKind ore, double hours, int fuel_keep,
               int miner_for_idle = -1) {
    RouteRun rr;
    Fleet& fl = w.get_fleet();
    Ship& factory = w.flagship();
    double fuel_added = 0;
    long long ore_home = 0;
    Tick first = 0, last = 0;
    int arrivals = 0;
    bool was_home = true;
    Tick idle_ticks = 0;
    const Tick T = static_cast<Tick>(hours * 3600 * kTicksPerSecond);
    for (Tick t = 0; t < T; ++t) {
        w.advance_tick();
        for (const Event& e : w.take_events())
            if (e.kind == EventKind::Jumped) ++rr.jumps;
        const int got = factory.inventory().count(ore);
        if (got) factory.inventory().take(ore, got), ore_home += got;
        for (int id : fuel_ships) {
            FleetShip& fs = *fl.find(id);
            if (!fs.in_transit() && fs.sector == kHomeSector) {
                const int have = fs.ship.inventory().count(ItemKind::FuelCell);
                if (have < fuel_keep) fs.ship.inventory().add(ItemKind::FuelCell, fuel_keep - have), fuel_added += fuel_keep - have;
            }
        }
        const FleetShip& h = *fl.find(hauler);
        const bool home = !h.in_transit() && h.sector == kHomeSector;
        if (home && !was_home) {
            if (!arrivals) first = t;
            last = t;
            ++arrivals;
        }
        was_home = home;
        if (miner_for_idle >= 0) {
            const Ship& m = fl.find(miner_for_idle)->ship;
            if (m.inventory().room_for(ore) == 0) ++idle_ticks;
        }
        if (t % (60 * kTicksPerSecond) == 0 && w.route_stall(hauler)) rr.stuck = true;
    }
    rr.trips = arrivals;
    rr.ore_per_h = ore_home / hours;
    rr.fuel_cells_per_h = fuel_added / hours;
    rr.cycle_s = arrivals > 1 ? static_cast<double>(last - first) / kTicksPerSecond / (arrivals - 1) : NAN;
    rr.idle_share = static_cast<double>(idle_ticks) / static_cast<double>(T);
    return rr;
}

RouteStop stop_at(int sector, Depart d, std::optional<ItemKind> item, int count, int seconds = 30) {
    RouteStop s;
    s.sector = sector;
    s.depart = d;
    s.item = item;
    s.count = count;
    s.seconds = seconds;
    return s;
}

// G4: a skiff miner, 9 collectors (N, S, W of its bridge) and 4 unloaders
// to its right port; at home it docks with the factory's left port and
// unloads over the 4 lanes.
RouteRun miner_route(std::uint64_t seed, ItemKind ore, int batch, double hours) {
    World w(seed);
    grant_all(w);
    Fleet& fl = w.get_fleet();
    const int factory = fl.flagship().id;
    wire_port(w, w.flagship(), DockSide::Left, true, std::nullopt);
    const int miner = launch_skiff(w);
    Ship& m = fl.find(miner)->ship;
    collector_ring(w, m, ore, "NSW");
    wire_port(w, m, DockSide::Right, false, ore);
    const int field = nearest_field(w.get_map(), static_cast<int>(*raw_resource_index(ore)));
    int jumps = 0;
    const double one_way = path_seconds(w.get_map(), kHomeSector, field, &jumps);
    const int keep = std::max(2, 2 * jumps) * kThrusterCharge * engines_of(starter_layout());
    m.inventory().add(ItemKind::FuelCell, keep + cells_per_jump(starter_layout()));
    RouteStop mine = stop_at(field, Depart::Holds, ore, batch);
    RouteStop home = stop_at(kHomeSector, Depart::Emptied, ore, 0);
    home.dock_with = factory;
    home.port = DockSide::Right;
    home.their_port = DockSide::Left;
    home.lanes = {PortMode::Out, PortMode::Out, PortMode::Out, PortMode::Out};
    if (w.set_route(miner, {mine, home}) != RouteResult::Ok) std::fprintf(stderr, "set_route failed\n");
    w.run_route(miner, true);
    RouteRun r = drive(w, miner, {miner}, ore, hours, keep, miner);
    r.one_way_s = one_way;
    return r;
}

// G5: the same miner parked on the field, and a lean skiff hauler: at the
// field it docks its left port with the miner's right (lanes in) until it
// holds `batch` (or nothing has come aboard for 20 s); at home its right
// port with the factory's left (lanes out) until it holds no more ore.
RouteRun hauler_route(std::uint64_t seed, ItemKind ore, int batch, double hours, int haulers = 1) {
    World w(seed);
    grant_all(w);
    Fleet& fl = w.get_fleet();
    const int factory = fl.flagship().id;
    wire_port(w, w.flagship(), DockSide::Left, true, std::nullopt);
    const int miner = launch_skiff(w);
    Ship& m = fl.find(miner)->ship;
    collector_ring(w, m, ore, "NSW");
    wire_port(w, m, DockSide::Right, false, ore);
    const int field = nearest_field(w.get_map(), static_cast<int>(*raw_resource_index(ore)));
    fl.find(miner)->sector = field;
    int jumps = 0;
    const double one_way = path_seconds(w.get_map(), kHomeSector, field, &jumps);
    const int keep = std::max(2, 2 * jumps) * kThrusterCharge * engines_of(starter_layout());
    std::vector<int> hs;
    for (int k = 0; k < haulers; ++k) {
        const int h = launch_skiff(w);
        Ship& hsh = fl.find(h)->ship;
        wire_port(w, hsh, DockSide::Left, true, std::nullopt);
        wire_port(w, hsh, DockSide::Right, false, ore);
        hsh.inventory().add(ItemKind::FuelCell, keep + cells_per_jump(starter_layout()));
        RouteStop load = stop_at(field, Depart::Holds, ore, batch);
        load.limit = 600;
        load.dock_with = miner;
        load.port = DockSide::Left;
        load.their_port = DockSide::Right;
        load.lanes = {PortMode::In, PortMode::In, PortMode::In, PortMode::In};
        RouteStop home = stop_at(kHomeSector, Depart::Emptied, ore, 0);
        home.dock_with = factory;
        home.port = DockSide::Right;
        home.their_port = DockSide::Left;
        home.lanes = {PortMode::Out, PortMode::Out, PortMode::Out, PortMode::Out};
        if (w.set_route(h, {load, home}) != RouteResult::Ok) std::fprintf(stderr, "set_route failed\n");
        w.run_route(h, true);
        hs.push_back(h);
        // stagger: the next one starts later
        run(w, static_cast<Tick>(one_way * kTicksPerSecond));
    }
    RouteRun r = drive(w, hs.front(), hs, ore, hours, keep, miner);
    r.one_way_s = one_way;
    return r;
}

void freight_table(const char* title, const std::function<RouteRun(std::uint64_t, ItemKind, int)>& f, int seeds,
                   const std::vector<std::pair<ItemKind, int>>& cases) {
    std::printf("%s\n\n", title);
    Table t({"ore", "batch", "seeds", "one-way s", "cycle s", "trips/h", "ore/h home", "currency/h (as ore)",
             "fuel cells/h", "carbon burned / ore", "miner's bridge full (share of time)", "stuck runs"});
    for (auto [ore, batch] : cases) {
        Stats ow, cyc, oph, fph, idle, trips;
        int stuck = 0;
        for (int s = 1; s <= seeds; ++s) {
            const RouteRun r = f(static_cast<std::uint64_t>(s), ore, batch);
            ow.add(r.one_way_s);
            if (std::isfinite(r.cycle_s)) cyc.add(r.cycle_s);
            oph.add(r.ore_per_h);
            fph.add(r.fuel_cells_per_h);
            idle.add(r.idle_share);
            trips.add(r.trips);
            stuck += r.stuck;
        }
        const double carbon = fph.mean() * carbon_per_cell();
        t.row({item_name(ore), std::to_string(batch), std::to_string(seeds), num(ow.mean()), num(cyc.mean()),
               num(cyc.empty() ? 0 : 3600 / cyc.mean(), 1), num(oph.mean()), num(oph.mean() / kRawPerPoint),
               num(fph.mean()), oph.mean() > 0 ? fmt("%.1f%%", 100 * carbon / oph.mean()) : "-",
               fmt("%.0f%%", 100 * idle.mean()), std::to_string(stuck)});
    }
    t.print();
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const int seeds = argc > 1 ? std::atoi(argv[1]) : 8;
    const double hours = argc > 2 ? std::atof(argv[2]) : 2.0;
    std::printf("# Ground truth from the real World\n\n");
    std::printf("Generated by `tools/balance` (groundtruth): the game's own World, ticked %llu times a second. "
                "Seeds 1..%d, %.1f h of game time per freight run.\n\n",
                static_cast<unsigned long long>(kTicksPerSecond), seeds, hours);
    g1();
    g2();
    g3();
    const std::vector<std::pair<ItemKind, int>> cases = {
        {ItemKind::IronOre, 300}, {ItemKind::IronOre, 900}, {ItemKind::IronOre, 1500}, {ItemKind::IronOre, 3000},
        {ItemKind::CopperOre, 900}, {ItemKind::Carbon, 900}};
    freight_table("## G4. A skiff miner hauling its own ore (9 collectors; field -> home, docking with the factory "
                  "and unloading over 4 lanes; route: Holds >= batch at the field, Holds at most 0 at home). Fuel "
                  "is topped up at home and counted.",
                  [&](std::uint64_t s, ItemKind o, int b) { return miner_route(s, o, b, hours); }, seeds, cases);
    freight_table("## G5. One lean skiff hauler docking with a parked miner (9 collectors) on the field, then with "
                  "the factory at home (Holds >= batch, or leave after 600 s; then empty).",
                  [&](std::uint64_t s, ItemKind o, int b) { return hauler_route(s, o, b, hours); }, seeds,
                  {{ItemKind::IronOre, 900}, {ItemKind::IronOre, 1500}, {ItemKind::CopperOre, 900}});
    freight_table("## G5b. Two haulers on the same miner (staggered)",
                  [&](std::uint64_t s, ItemKind o, int b) { return hauler_route(s, o, b, hours, 2); }, seeds,
                  {{ItemKind::IronOre, 900}});
}
