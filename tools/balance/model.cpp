// model.cpp — steps 3 to 5 of the balance analysis: a whole-game model,
// over many seeds and several player strategies, calibrated by the ground
// truth (groundtruth.cpp).
//
// What is the game's own: the deliveries (a real Progress: the acts'
// requisitions, quotas sized by its own logic to what's earned and what the
// map has left, the tech tree and research costs), the star map (a real
// StarMap from the generator: fields, minor deposits, reserves, travel
// times, next_hop), the recipe table (every cost, in raw and machine time),
// the layouts (hull, engines, cost), the collector and machine specs,
// storage slots, fuel per jump and the jump-time load factor.
//
// What is the model's: the player. A factory is pooled machine speed per
// craft category, fed from one pool of ore; a ship's hull is a budget of
// cells, each building taking its footprint times an overhead for belts;
// the player places a few buildings a minute, and decides by simple rules
// (below) what to build, buy, mine and where to fly. So its times are a
// near-perfect player's: read them as lower bounds.
//
// Strategies:
//   hopper    one factory ship that flies its factory from field to field
//             and home to deliver (upgrading to bigger hulls)
//   freight   the factory parked at Home; skiff miners haul ore home
//   pin       freight, with every quota line pinned to its cheapest good
//   nojump    never leaves Home
//   sprawl    freight, played sloppily: more belts per building, less of the
//             hull used, fewer buildings a minute, machines idle more, small
//             batches, ships late, techs bought cheapest-first
//
//   model [--seeds=N] [--hours=H] [--strategies=a,b] [--chain=K] [--chain-raw=X]
//         [--chain-time=Y] [--summary-only] [--trace=SEED]
#include "common.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

using namespace bal;

namespace {

// ---------------------------------------------------------------- options
struct Options {
    int seeds = 20;
    double hours = 40;  // stop after this much game time
    std::set<std::string> strategies;
    int chain = 0;            // extra tiers on every delivered good of craft depth >= 2
    double chain_raw = 1.5;   // raw multiplier per extra tier
    double chain_time = 2.0;  // machine-time multiplier per extra tier
    bool summary_only = false;
    int trace = 0;            // print a timeline for this seed
    double trip_overhead = 40;  // s per freight trip beyond travel, mining and unloading (G4)
};
Options opt;

// ---------------------------------------------------------------- strategy
struct Strategy {
    std::string name;
    bool jumps = true;
    bool park = true;          // the factory stays at Home; miners haul (false: it hops)
    int max_miners = 6;
    double overhead = 1.5;     // hull cells taken per footprint cell (belts, gaps)
    double hull_use = 0.9;     // share of the usable hull the player fills
    double build_per_min = 12; // buildings placed per minute, at most
    double util = 0.85;        // share of pooled machine time doing useful work
    bool pin = false;          // quota lines pinned to their cheapest good
    double ship_delay = 0;     // s after a new ship is affordable before it's built
    int miner_collectors = 24; // per skiff miner
    int miner_holds = 10;      // cargo holds per skiff miner
    int miner_tractors = 8;    // tractor arrays on the iridium miner
    double batch_frac = 0.95;  // share of a miner's storage a trip waits for
    bool story_first = true;   // techs: the story's first, then useful ones; else cheapest
};

std::vector<Strategy> strategies() {
    std::vector<Strategy> v;
    Strategy hop;
    hop.name = "hopper";
    hop.park = false;
    hop.max_miners = 0;
    v.push_back(hop);
    Strategy fr;
    fr.name = "freight";
    v.push_back(fr);
    Strategy pin = fr;
    pin.name = "pin";
    pin.pin = true;
    v.push_back(pin);
    Strategy nj;
    nj.name = "nojump";
    nj.jumps = false;
    nj.max_miners = 0;
    v.push_back(nj);
    Strategy sp;
    sp.name = "sprawl";
    sp.max_miners = 3;
    sp.overhead = 2.2;
    sp.hull_use = 0.7;
    sp.build_per_min = 4;
    sp.util = 0.6;
    sp.ship_delay = 1800;
    sp.miner_collectors = 9;
    sp.miner_holds = 0;
    sp.miner_tractors = 3;
    sp.batch_frac = 0.35;
    sp.story_first = false;
    v.push_back(sp);
    return v;
}

// ---------------------------------------------------------------- costs
const ItemKind kAssembler[] = {ItemKind::FabricatorMk1, ItemKind::FabricatorMk2, ItemKind::FabricatorMk3};

// What a delivered good costs, with --chain's extra tiers on goods of craft
// depth 2 or more. `quota`: the game sizes quotas by raw, so a deeper chain
// leaves a quota's raw alone and only adds machine time per raw.
Cost good_cost(ItemKind k, bool quota) {
    Cost c = cost_of(k);
    if (opt.chain > 0 && craft_depth(k) >= 2) {
        const double mr = std::pow(opt.chain_raw, opt.chain);
        const double mw = std::pow(opt.chain_time, opt.chain);
        if (quota) {
            for (double& w : c.work) w *= mw / mr;
        } else {
            for (double& r : c.raw) r *= mr;
            for (double& w : c.work) w *= mw;
        }
    }
    return c;
}

// ---------------------------------------------------------------- ships
struct ShipM {
    const ShipLayout* L = nullptr;
    bool factory = false;
    int sector = kHomeSector;
    double arrive = -1;  // in transit until then
    int dest = kHomeSector;
    double coll = 0, tract = 0, holds = 0;
    double cells_used = 0;     // with overhead
    double buildings = 0;      // placed (belts included), for the jump-time factor
    Raw cargo{};               // a miner's
    double fuel = 0;           // fuel cells aboard (beyond the charge it starts with)
    enum State { Idle, Out, Mining, In, Unloading } st = Idle;
    int ore = -1;
    double batch = 0;
    double mine_until = 0;
    double fuel_need = 0;      // cells it waits for at home, for its next trip

    double usable(const Strategy& S) const { return usable_cells(*L) * S.hull_use; }
    double free_cells(const Strategy& S) const { return usable(S) - cells_used; }
    double capacity() const { return ore_capacity(kBridgeSlots, 4) + holds * ore_capacity(kCargoSlots); }
    double cargo_total() const { return sum(cargo); }
    bool home() const { return arrive < 0 && sector == kHomeSector; }
};

// ---------------------------------------------------------------- results
struct Result {
    std::map<std::string, double> t;   // milestone -> s
    std::map<std::string, double> stall;  // reason -> s, up to victory
    std::map<std::string, double> stall_after;  // after victory
    std::vector<double> earned_at;     // per hour
    long long earned = 0;
    double end_t = 0;
    int research[kResearchCount]{};
    Raw left_start{}, left_end{};
    double fuel_carbon = 0, goods_carbon = 0, build_raw = 0, ore_mined = 0;
    int jumps = 0, ships = 1;
    std::string end_reason;
    double extra_pay = 0;  // --chain: pay for the extra raw in requisitions
    double discarded = 0;  // ore cleared out of a full factory to make room
};

// ---------------------------------------------------------------- the game
struct Game {
    const Strategy& S;
    std::uint64_t seed;
    StarMap map;
    Progress P;
    std::vector<ShipM> ships;
    Raw pool{};       // ore at the factory
    Raw reserve{};    // ore set aside for the next building or ship the player saves up for
    double reserve_since = -1;
    // Makes room for `need` more ore in the factory's storage, if it's
    // full: the player clears out (uses, ships off or dumps) the ore it has
    // most to spare of. Returns the room there is then.
    double make_room(double need) {
        double room = factory_capacity() - sum(pool);
        if (room >= need) return room;
        const Raw want = wants_ore();
        int r = -1;
        double spare = 0;
        for (int q = 0; q < R; ++q)
            if (pool[q] - want[q] - reserve[q] > spare) spare = pool[q] - want[q] - reserve[q], r = q;
        if (r < 0) return room;
        const double drop = std::min(spare, need - room);
        pool[r] -= drop;
        res.discarded += drop;
        return room + drop;
    }
    std::array<double, kItemKindCount> goods{};  // made, not yet delivered
    double fuel = 0;  // fuel cells at the factory
    double smelt = 0, refine = 0;
    std::array<double, 3> fabs{};  // Mk1, Mk2, Mk3
    double providers = 1;
    Work debt{};      // machine time owed to building
    double build_credit = 0;
    double t = 0;
    Result res;
    std::array<std::array<double, R>, 64> frac{};  // per sector, fractional catch
    double ship_affordable_since = -1;
    double last_income = 0;
    long long last_earned = 0;
    double rebuild_until = 0;  // the factory moving to a new hull
    // Per step, what held production back.
    Raw ore_short_now{};
    Work cat_short_now{};
    bool tech_wait_now = false, hull_full_now = false, fuel_wait_now = false, pool_full_now = false;
    std::array<double, C> util_ema{};

    Game(const Strategy& s, std::uint64_t sd) : S(s), seed(sd), map(StarMap::generate(sd)) {
        res.left_start = to_raw(map.total_left());
        // The starting kit (from the game's own new World): its collectors
        // at home on the flagship, its furnaces and fabricator in the pool.
        const World w(sd);
        ShipM f;
        f.L = &starter_layout();
        f.factory = true;
        const Inventory& kit = w.get_fleet().get_pack().get_inventory();
        f.coll = kit.count(ItemKind::AsteroidCollector);
        smelt = kit.count(ItemKind::SolarFurnace);
        fabs[0] = kit.count(ItemKind::FabricatorMk1);
        f.holds = kit.count(ItemKind::CargoHold);
        for (const ItemStack& st : kit.stacks())
            if (is_placeable(st.kind) && st.kind != ItemKind::TransportBelt) place_cells(f, st.kind, st.count, false);
        goods[static_cast<std::size_t>(ItemKind::IronPlate)] = kit.count(ItemKind::IronPlate);
        goods[static_cast<std::size_t>(ItemKind::CopperPlate)] = kit.count(ItemKind::CopperPlate);
        fuel = w.flagship().inventory().count(ItemKind::FuelCell);
        ships.push_back(f);
        if (S.pin) pin_lines();
    }
    static Raw to_raw(const Reserves& r) {
        Raw x{};
        for (int i = 0; i < R; ++i) x[i] = r[i];
        return x;
    }
    ShipM& factory() { return ships.front(); }
    void place_cells(ShipM& s, ItemKind k, double n, bool count_building = true) {
        const double cells = footprint_cells(k) * n;
        s.cells_used += cells * S.overhead;
        // belts and the like come with it: one more building per extra cell
        s.buildings += n + cells * (S.overhead - 1.0);
        (void)count_building;
    }
    void mark(const std::string& k) {
        if (!res.t.count(k)) {
            res.t[k] = t;
            if (opt.trace == static_cast<int>(seed))
                std::fprintf(stderr, "[%s] %8s %s (earned %lld, pool %s)\n", S.name.c_str(), hms(t).c_str(), k.c_str(),
                             P.earned(), raw_str(pool).c_str());
        }
    }
    double mining_mult() const { return 1.0 + P.research_bonus(Research::Mining) / 100.0; }
    double asm_mult() const { return 1.0 + P.research_bonus(Research::Assembly) / 100.0; }
    double cat_speed(int c) const {
        double v = 0;
        if (c == static_cast<int>(CraftCategory::Smelting)) v = smelt;
        if (c == static_cast<int>(CraftCategory::Refining)) v = refine * machine_crafting_speed(ItemKind::Refinery);
        if (c == static_cast<int>(CraftCategory::Assembly)) {
            for (int i = 0; i < 3; ++i) v += fabs[i] * machine_crafting_speed(kAssembler[i]);
            v += 1;  // the player's hand-crafting, at speed 1
        }
        return v;
    }
    double factory_capacity() const {
        return ore_capacity(kBridgeSlots, 8) + ships.front().holds * ore_capacity(kCargoSlots);
    }
    void pin_lines() {
        for (int l = 0; l < quota_line_count(); ++l)
            if (P.line_open(l)) {
                // the line's good taking least machine time per currency
                const std::vector<ItemKind> opts = P.goods_options(l);
                ItemKind best = opts.front();
                double bv = 1e18;
                for (ItemKind k : opts) {
                    const Cost c = cost_of(k);
                    const double v = c.total_work() / std::max(1e-9, c.total_raw());
                    if (v < bv) bv = v, best = k;
                }
                if (P.chosen_goods(l) != best) P.choose_goods(l, best);
            }
    }

    // ------------------------------------------------ demand
    // Raw the open deliveries still want, less goods made.
    Raw demand() {
        Raw need{};
        for (std::size_t d : P.open_deliveries())
            for (const ItemStack& s : P.delivery(d).wants) {
                const double rem = P.wanted(d, s.kind) - goods[static_cast<std::size_t>(s.kind)];
                if (rem > 0) {
                    const Cost c = good_cost(s.kind, P.delivery(d).quota()) * rem;
                    for (int r = 0; r < R; ++r) need[r] += c.raw[r];
                }
            }
        return need;
    }
    double fuel_target() {
        if (!S.jumps) return 0;
        int maxj = 2;
        for (const ShipM& s : ships)
            if (s.ore >= 0 && s.st != ShipM::Idle) {
                int j = 0;
                path_seconds(map, kHomeSector, s.dest == kHomeSector ? s.sector : s.dest, &j);
                maxj = std::max(maxj, j);
            }
        double n = 0;
        for (const ShipM& s : ships)
            n += (s.factory && S.park && ships.size() > 1) ? 0
                 : s.factory                                ? 2.0 * (maxj + 2) * cells_per_jump(*s.L)
                                      : std::max(0.0, std::max(s.fuel_need, 4.0 * cells_per_jump(*s.L)) - s.fuel);
        return n + 2 * cells_per_jump(*factory().L);
    }
    // Carbon (as fuel cells or not) the fleet keeps for fuel: four jumps a
    // ship, so it can always fly for more.
    double carbon_floor() const {
        double cells = 0;
        for (const ShipM& s : ships) cells += 4.0 * cells_per_jump(*s.L);
        return cells * carbon_per_cell();
    }
    // What the factory wants to have in its pool of each ore: the open
    // deliveries' needs, the fuel to make, and stock for building.
    Raw wants_ore() {
        Raw need = demand();
        need[3] += std::max(0.0, fuel_target() - fuel) * carbon_per_cell() + carbon_floor();
        need[0] += 300;
        need[1] += 80;
        need[2] += 40;
        return need;
    }

    // ------------------------------------------------ the shop
    std::vector<bool> on_story_path() {
        std::vector<bool> on(all_techs().size(), false);
        for (std::size_t d : P.waiting_deliveries())
            for (const ItemStack& s : P.delivery(d).wants) techs_needed(s.kind, on);
        // and what the next acts will want, once these are posted
        for (int a = P.act(); a < war_act_count() && a <= P.act() + 1; ++a)
            for (const Requisition& rq : war_acts()[static_cast<std::size_t>(a)].requisitions)
                for (const ItemStack& s : rq.wants) techs_needed(s.kind, on);
        return on;
    }
    bool useful_now(std::size_t t) {
        const std::string n = all_techs()[t].name;
        if (n == "Unloading") return S.jumps && S.park;
        if (n == "Hauler hull") return factory().free_cells(S) < factory().usable(S) * 0.25;
        if (n == "Fabrication" || n == "Tractor beams" || n == "Logistics") return true;
        return false;
    }
    void shop() {
        for (int guard = 0; guard < 50; ++guard) {
            const std::vector<bool> story = on_story_path();
            const bool won = P.act() >= war_act_count();
            // the tech to buy next: the story's, then useful ones, then (once
            // the story is done, or for a cheapest-first player) any
            std::optional<std::size_t> pick;
            int best = 1 << 30;
            bool priority = false;
            for (std::size_t i = 0; i < all_techs().size(); ++i) {
                if (!P.for_sale(i)) continue;
                int c = all_techs()[i].cost;
                bool pr = false;
                if (S.story_first) {
                    if (story[i]) c -= 10000, pr = true;
                    else if (useful_now(i)) c -= 5000, pr = true;
                    else if (!won) continue;
                }
                if (c < best) best = c, pick = i, priority = pr;
            }
            std::optional<Research> rp;
            for (int r = 0; r < kResearchCount; ++r)
                if (P.research_open(static_cast<Research>(r)) &&
                    (!rp || P.next_research_cost(static_cast<Research>(r)) < P.next_research_cost(*rp)))
                    rp = static_cast<Research>(r);
            const bool research_next =
                rp && !priority && (!pick || P.next_research_cost(*rp) <= all_techs()[*pick].cost);
            if (research_next) {
                if (!P.research(*rp)) return;
                mark(fmt("research %s %d", research_line(*rp).name, P.research_level(*rp)));
                continue;
            }
            if (!pick || !P.buy(*pick)) return;  // saving up for it
            mark(std::string("tech ") + all_techs()[*pick].name);
            if (P.bought_count() == all_techs().size()) mark("all techs");
            if (S.pin) pin_lines();
        }
    }

    // ------------------------------------------------ building
    bool pay(const Cost& c) {
        bool ok = true;
        for (int r = 0; r < R; ++r)
            if (c.raw[r] > 0 && pool[r] < c.raw[r]) ok = false;
        if (!ok) {
            // save up for it: production leaves this much alone
            if (reserve_since < 0) reserve_since = t;
            for (int r = 0; r < R; ++r) reserve[r] = std::max(reserve[r], std::min(c.raw[r], 3000.0));
            return false;
        }
        reserve = Raw{};
        reserve_since = -1;
        for (int r = 0; r < R; ++r) pool[r] -= c.raw[r], res.build_raw += c.raw[r];
        for (int k = 0; k < C; ++k) debt[k] += c.work[k];
        return true;
    }
    // One building on ship `s` if there's room, it's paid for and the
    // player has the time.
    bool build(ShipM& s, ItemKind k) {
        if (build_credit < 1) return false;
        if (s.free_cells(S) < footprint_cells(k) * S.overhead) {
            hull_full_now = true;
            return false;
        }
        if (!pay(cost_of(k))) return false;
        build_credit -= 1;
        place_cells(s, k, 1);
        return true;
    }
    ItemKind best_assembler() const {
        if (P.unlocked(ItemKind::FabricatorMk3)) return ItemKind::FabricatorMk3;
        if (P.unlocked(ItemKind::FabricatorMk2)) return ItemKind::FabricatorMk2;
        return ItemKind::FabricatorMk1;
    }
    void grow_factory() {
        ShipM& f = factory();
        for (int guard = 0; guard < 4 && build_credit >= 1; ++guard) {
            // a machine for the busiest category that an open delivery needs
            int cat = -1;
            double busiest = 0.8;
            for (int c = 0; c < C; ++c) {
                if (cat_short_now[c] <= 0) continue;
                const bool none = (c == 1 && refine == 0 && P.unlocked(ItemKind::Refinery));
                const double u = none ? 2.0 : util_ema[c];
                if (u > busiest) busiest = u, cat = c;
            }
            if (cat == 1 && !P.unlocked(ItemKind::Refinery)) cat = -1;
            bool done = false;
            if (cat == 0) done = build(f, ItemKind::SolarFurnace) && (smelt += machine_crafting_speed(ItemKind::SolarFurnace), true);
            else if (cat == 1) done = build(f, ItemKind::Refinery) && (refine += 1, true);
            else if (cat == 2) {
                const ItemKind a = best_assembler();
                const int tier = a == ItemKind::FabricatorMk3 ? 2 : a == ItemKind::FabricatorMk2 ? 1 : 0;
                // upgrade one in place when the hull is full (the recipe takes the old one)
                if (f.free_cells(S) < footprint_cells(a) * S.overhead && tier > 0 && fabs[tier - 1] > 0) {
                    Cost up = cost_of(a);
                    const Cost old = cost_of(kAssembler[tier - 1]);
                    for (int r = 0; r < R; ++r) up.raw[r] = std::max(0.0, up.raw[r] - old.raw[r]);
                    if (build_credit >= 1 && pay(up)) fabs[tier - 1] -= 1, fabs[tier] += 1, build_credit -= 1, done = true;
                } else if (build(f, a)) {
                    fabs[tier] += 1;
                    done = true;
                }
            }
            if (cat >= 0 && done) {
                util_ema[cat] *= 0.8;
                continue;
            }
            // storage: a cargo hold when the pool is full (a hopper carries
            // stock of every ore between fields: it wants plenty)
            if ((pool_full_now || (!S.park && S.jumps && factory_capacity() < 8000)) && build(f, ItemKind::CargoHold)) {
                f.holds += 1;
                continue;
            }
            // ore at home or on a hopping factory: more collectors
            bool here = false;
            for (int r = 0; r < R; ++r)
                here |= ore_short_now[r] > 0 && map.at(f.sector).reserves[r] > 0;
            const bool mines_itself = !S.park || ships.size() == 1;
            // a hopper needs tractor arrays for iridium before it can go for it
            if (mines_itself && S.jumps && P.unlocked(ItemKind::TractorArray) && f.tract < 4 &&
                demand()[4] > pool[4] && build(f, ItemKind::TractorArray)) {
                f.tract += 1;
                continue;
            }
            if (mines_itself && here) {
                const bool tractor = P.unlocked(ItemKind::TractorArray) &&
                                     (f.tract < 2 || f.free_cells(S) < f.usable(S) * 0.4);
                const bool iridium_short = ore_short_now[4] > 0 && P.unlocked(ItemKind::TractorArray);
                if ((tractor || iridium_short) && build(f, ItemKind::TractorArray)) { f.tract += 1; continue; }
                if (f.coll < 60 && build(f, ItemKind::AsteroidCollector)) { f.coll += 1; continue; }
            }
            break;
        }
        // providers keep up with deliveries: one per 12 items/s
        if (providers < 1 + (smelt + refine * 2 + cat_speed(2)) / 12.0 && build(f, ItemKind::Provider)) providers += 1;
    }
    // A bigger hull for the factory, once its own is nearly full.
    void upgrade_factory() {
        ShipM& f = factory();
        if (f.free_cells(S) > f.usable(S) * 0.12 || t < rebuild_until || !f.home()) return;
        const ShipLayout* next = nullptr;
        for (const ShipLayout& L : all_layouts())
            if (usable_cells(L) > usable_cells(*f.L) * 1.5 && layout_unlocked(L, P) &&
                (!next || usable_cells(L) > usable_cells(*next)))
                next = &L;
        if (!next) return;
        if (!pay(cost_of(next->cost))) return;
        // the factory moves across: everything rebuilt there (the player's
        // time, not new materials), a few minutes without production
        const double moved = f.buildings;
        f.L = next;
        rebuild_until = t + std::min(600.0, moved * 60.0 / S.build_per_min * 0.5);
        mark(std::string("factory moves to a ") + next->name);
    }

    // ------------------------------------------------ miners
    Cost miner_kit(int collectors, int tractors, int holds) {
        Cost c = cost_of(starter_layout().cost);
        c += cost_of(ItemKind::AsteroidCollector, collectors);
        c += cost_of(ItemKind::TractorArray, tractors);
        c += cost_of(ItemKind::CargoHold, holds);
        c += cost_of(ItemKind::Unloader, 4 + holds);
        c += cost_of(ItemKind::TransportBelt, 40);
        return c;
    }
    void maybe_miner() {
        const int miners = static_cast<int>(ships.size()) - 1;
        if (!S.jumps || !S.park || miners > S.max_miners || !P.unlocked(ItemKind::Unloader)) return;
        // wanted once home can't meet what's wanted, or the miners are busy
        bool want = false;
        const Raw need = wants_ore();
        for (int r = 0; r < R; ++r)
            if (need[r] > pool[r] + 50 && map.at(kHomeSector).reserves[r] < std::max(200.0, 0.4 * kHomeReserves[r]))
                want = true;
        int busy = 0;
        for (std::size_t i = 1; i < ships.size(); ++i) busy += ships[i].st != ShipM::Idle;
        if (miners > 0 && busy < miners) want = false;
        const bool ir = P.unlocked(ItemKind::TractorArray) && need[4] > pool[4] &&
                        std::none_of(ships.begin() + 1, ships.end(), [](const ShipM& s) { return s.tract > 0; });
        if (ir) want = true;
        else if (miners >= S.max_miners) want = false;  // one more only for iridium
        if (!want) return;
        const int tractors = ir ? S.miner_tractors : 0;
        const Cost c = miner_kit(ir ? 0 : S.miner_collectors, tractors, S.miner_holds);
        if (ship_affordable_since < 0) ship_affordable_since = t;
        if (t - ship_affordable_since < S.ship_delay) return;
        if (!pay(c)) return;
        ship_affordable_since = -1;
        ShipM m;
        m.L = &starter_layout();
        m.coll = ir ? 0 : S.miner_collectors;
        m.tract = tractors;
        m.holds = S.miner_holds;
        place_cells(m, ItemKind::AsteroidCollector, m.coll);
        place_cells(m, ItemKind::TractorArray, m.tract);
        place_cells(m, ItemKind::CargoHold, m.holds);
        place_cells(m, ItemKind::Unloader, 4 + m.holds);
        m.buildings += 40;
        ships.push_back(m);
        res.ships = static_cast<int>(ships.size());
        mark(fmt("ship %d", static_cast<int>(ships.size())));
    }
    double rate(const ShipM& s, int r, int sector) const {
        const ItemKind k = kRawResources[r];
        const double fieldb = map.at(sector).field == k;
        double v = s.tract * gather_rate(ItemKind::TractorArray, fieldb);
        if (r != 4) v += s.coll * gather_rate(ItemKind::AsteroidCollector, fieldb);
        return v * mining_mult();
    }
    double travel(const ShipM& s, int from, int to, int* jumps) {
        const double base = path_seconds(map, from, to, jumps);
        return static_cast<double>(loaded_travel_ticks(static_cast<Tick>(base * kTicksPerSecond),
                                                       static_cast<int>(s.buildings))) /
               kTicksPerSecond;
    }
    // Where ship `s` mines ore `r` best: ore per second of a round trip.
    int pick_sector(const ShipM& s, int r, double batch, int from = kHomeSector) {
        int best = -1;
        double bv = 0;
        for (int i = 1; i < map.size(); ++i) {
            const double left = map.at(i).reserves[r];
            if (left < 100) continue;
            const double rt = rate(s, r, i);
            if (rt <= 0) continue;
            int j;
            const double tt = travel(s, from, i, &j) + travel(s, i, kHomeSector, &j);
            const double amount = std::min(left, batch);
            const double v = amount / (tt + amount / rt + opt.trip_overhead);
            if (v > bv) bv = v, best = i;
        }
        return best;
    }
    bool depart(ShipM& s, int to) {
        int j = 0;
        const double tt = travel(s, s.sector, to, &j);
        const double cells = static_cast<double>(j) * cells_per_jump(*s.L);
        double& tank = (s.factory || !S.park) ? fuel : s.fuel;
        // never leave without the fuel to get back to carbon (or home)
        double spare = 0;
        if (!s.factory && to != kHomeSector) {
            // a miner makes no fuel: it needs the way back home too
            int back = 0;
            path_seconds(map, to, kHomeSector, &back);
            spare = static_cast<double>(back) * cells_per_jump(*s.L);
        } else if (map.at(to).reserves[3] < 200) {
            int back = 0;
            int best = 1 << 20;
            for (int i = 0; i < map.size(); ++i)
                if (map.at(i).reserves[3] >= 200 || i == kHomeSector) {
                    int jj = 0;
                    path_seconds(map, to, i, &jj);
                    best = std::min(best, jj);
                }
            back = best;
            spare = static_cast<double>(back) * cells_per_jump(*s.L);
        }
        if (tank < cells + spare) {
            fuel_wait_now = true;
            return false;
        }
        tank -= cells;
        res.fuel_carbon += cells * carbon_per_cell();
        res.jumps += j;
        s.dest = to;
        s.arrive = t + tt;
        return true;
    }
    // Which ore the fleet should fetch next.
    int pick_ore(const ShipM& s) {
        Raw need = wants_ore();
        Raw short_by{};
        for (int r = 0; r < R; ++r) {
            short_by[r] = need[r] - pool[r];
            for (const ShipM& o : ships)
                if (&o != &s && o.ore == r && o.st != ShipM::Idle) short_by[r] -= std::max(o.batch, o.cargo_total());
        }
        int best = -1;
        double bv = 0;
        for (int r = 0; r < R; ++r) {
            if (r == 4 && s.tract == 0) continue;
            if (r != 4 && s.coll == 0) continue;
            if (short_by[r] > bv && map.total_left()[r] > 0) bv = short_by[r], best = r;
        }
        if (best < 0) {
            // nothing short: stock up on what the pool has least of, for
            // the quotas ahead, while there's plenty of room
            if (sum(pool) > factory_capacity() * 0.3) return -1;
            double least = 1e18;
            for (int r = 0; r < R; ++r) {
                if ((r == 4) != (s.coll == 0)) continue;
                if (pool[r] < least && map.total_left()[r] > 500) least = pool[r], best = r;
            }
        }
        return best;
    }
    void step_miner(ShipM& s) {
        if (s.arrive >= 0) {
            if (t < s.arrive) return;
            s.arrive = -1;
            s.sector = s.dest;
            if (s.st == ShipM::Out) s.st = ShipM::Mining, s.mine_until = t + 1200;
            else if (s.st == ShipM::In) s.st = ShipM::Unloading;
            return;
        }
        switch (s.st) {
        case ShipM::Idle: {
            // pick a trip, refuel for it at home, then out
            const int r = pick_ore(s);
            if (r < 0) return;
            s.batch = s.capacity() * S.batch_frac;
            const int sec = pick_sector(s, r, s.batch);
            if (sec < 0) return;
            int j1 = 0, j2 = 0;
            path_seconds(map, kHomeSector, sec, &j1);
            path_seconds(map, sec, kHomeSector, &j2);
            s.fuel_need = static_cast<double>(j1 + j2) * cells_per_jump(*s.L);
            const double give = std::min(fuel, std::max(0.0, s.fuel_need - s.fuel));
            s.fuel += give, fuel -= give;
            s.ore = r;
            if (depart(s, sec)) s.st = ShipM::Out;
            else s.ore = -1;
            return;
        }
        case ShipM::Mining: {
            const double got = mine(s, s.ore, s.capacity() - s.cargo_total(), &s.cargo);
            (void)got;
            const bool empty = map.at(s.sector).reserves[s.ore] <= 0;
            if (s.cargo_total() >= s.batch || empty || t > s.mine_until) {
                if (depart(s, kHomeSector)) s.st = ShipM::In;
            }
            return;
        }
        case ShipM::Unloading: {
            const double lanes = P.unlocked(ItemKind::ExpressBelt) ? 2 * belt_items_per_s(ItemKind::TransportBelt)
                                                                    : belt_items_per_s(ItemKind::TransportBelt);
            if (factory_capacity() - sum(pool) <= 1) pool_full_now = true;
            // room for what's short is made; the rest waits for room
            double room = std::max(0.0, factory_capacity() - sum(pool));
            const Raw want_now = wants_ore();
            for (int r = 0; r < R; ++r)
                if (s.cargo[r] > 0 && want_now[r] > pool[r]) room = std::max(room, make_room(std::min(s.cargo[r], want_now[r] - pool[r])));
            double rate_s = kDockLanes * std::min(lanes, unloader_items_per_s() * (1 + s.holds / 4.0));
            double moved = 0;
            for (int r = 0; r < R && rate_s > 0 && room > 0; ++r) {
                const double m = std::min({s.cargo[r], rate_s, room});
                s.cargo[r] -= m, pool[r] += m, rate_s -= m, room -= m, moved += m;
            }
            if (s.cargo_total() < 1) {
                s.cargo = Raw{};
                s.st = ShipM::Idle;
                s.ore = -1;
                // the per-trip overhead (docking, waiting on the stop): G4
                s.arrive = t + opt.trip_overhead;
                s.dest = kHomeSector;
            }
            return;
        }
        default: return;
        }
    }
    // Gathers ore `r` with ship `s` where it is, at most `room`, into `into`.
    double mine(ShipM& s, int r, double room, Raw* into) {
        Sector& sec = map.at(s.sector);
        double got = std::min({rate(s, r, s.sector), room, static_cast<double>(sec.reserves[r])});
        if (got <= 0) return 0;
        (*into)[r] += got;
        res.ore_mined += got;
        frac[static_cast<std::size_t>(s.sector)][r] += got;
        const int whole = static_cast<int>(frac[static_cast<std::size_t>(s.sector)][r]);
        frac[static_cast<std::size_t>(s.sector)][r] -= whole;
        sec.reserves[r] = std::max(0, sec.reserves[r] - whole);
        return got;
    }

    // ------------------------------------------------ the factory ship's own mining and moves
    void factory_mining() {
        ShipM& f = factory();
        if (f.arrive >= 0) return;
        if (factory_capacity() - sum(pool) <= 1) pool_full_now = true;
        Raw need = wants_ore();
        bool short_here = false;
        for (int r = 0; r < R; ++r) short_here |= need[r] > pool[r] && map.at(f.sector).reserves[r] > 0;
        const double room = short_here ? make_room(f.coll * 1.5 + f.tract * 4) : factory_capacity() - sum(pool);
        if (room <= 0) return;
        Raw w{};
        double tot = 0;
        const Sector& sec = map.at(f.sector);
        for (int r = 0; r < R; ++r)
            if (sec.reserves[r] > 0 && rate(f, r, f.sector) > 0) {
                // at home: what's short; on a field: what's there, short first
                w[r] = std::max(0.0, need[r] - pool[r]) + (f.sector != kHomeSector ? 1.0 : 0.0);
                tot += w[r];
            }
        if (tot <= 0) return;
        const double total_rate = f.coll * gather_rate(ItemKind::AsteroidCollector, false) +
                                  f.tract * gather_rate(ItemKind::TractorArray, false);
        (void)total_rate;
        double left = room;
        for (int r = 0; r < R; ++r) {
            if (w[r] <= 0) continue;
            // the share of collectors aimed at it
            ShipM part = f;
            part.coll = f.coll * w[r] / tot;
            part.tract = f.tract * w[r] / tot;
            left -= mine(part, r, left, &pool);
        }
    }
    bool home_has_short_ore() {
        for (int r = 0; r < R; ++r)
            if (ore_short_now[r] > 0 && map.at(kHomeSector).reserves[r] > 0) return true;
        return false;
    }
    // The hopper: the factory itself flies to the fields and home.
    double hop_until = 0;
    int hop_ore = -1;
    void hopper_moves() {
        ShipM& f = factory();
        if (f.arrive >= 0) {
            if (t < f.arrive) return;
            f.arrive = -1;
            f.sector = f.dest;
            if (f.sector == kHomeSector) hop_until = t + 30;  // deliver, buy
            return;
        }
        if (t < hop_until) return;
        const Raw need = wants_ore();
        // low on fuel on carbon: stay and make it
        if (fuel < fuel_target() * 0.5 && map.at(f.sector).reserves[3] > 0 && pool[3] + 1 < need[3]) {
            hop_until = t + 20;
            return;
        }
        // ready to deliver something worth the trip home?
        if (f.sector != kHomeSector && goods_ready_value() > 0) {
            depart(f, kHomeSector);
            return;
        }
        // the most-short ore, if this sector can't give it
        int r = -1;
        double bv = 50;
        // what's short, with a stock of each ore to carry on with
        const double buffer = factory_capacity() * 0.15;
        for (int q = 0; q < R; ++q) {
            if (q == 4 && f.tract == 0) continue;
            const double s = need[q] + (q == 4 ? buffer * 0.3 : buffer) - pool[q];
            if (s > bv && map.total_left()[q] > 0) bv = s, r = q;
        }
        if (r < 0) {
            // nothing short: at home wait; elsewhere go home
            if (f.sector != kHomeSector && goods_any()) depart(f, kHomeSector);
            return;
        }
        if (map.at(f.sector).reserves[r] > 0 && rate(f, r, f.sector) > 0) {
            hop_until = t + 20;  // keep mining here
            return;
        }
        const double batch = std::min(factory_capacity() * 0.8, std::max(need[r] + buffer - pool[r], 500.0));
        const int sec = pick_sector(f, r, batch, f.sector);
        if (sec >= 0 && depart(f, sec)) {
            hop_ore = r;
            return;
        }
        // can't get there on the fuel aboard: to carbon first
        if (r != 3 && map.at(f.sector).reserves[3] <= 0) {
            const int c = pick_sector(f, 3, batch, f.sector);
            if (c >= 0 && depart(f, c)) hop_ore = 3;
        }
    }
    // Whether goods made would complete a delivery now (worth flying home).
    double goods_ready_value() {
        double v = 0;
        for (std::size_t d : P.open_deliveries()) {
            bool all = true;
            for (const ItemStack& s : P.delivery(d).wants)
                if (goods[static_cast<std::size_t>(s.kind)] + 1e-6 < P.wanted(d, s.kind)) all = false;
            if (all) v += P.delivery(d).points;
        }
        return v;
    }
    bool goods_any() {
        for (std::size_t d : P.open_deliveries())
            for (const ItemStack& s : P.delivery(d).wants)
                if (goods[static_cast<std::size_t>(s.kind)] >= 1 && P.wanted(d, s.kind) > 0) return true;
        return false;
    }

    // ------------------------------------------------ production and deliveries
    void produce() {
        ore_short_now = Raw{};
        cat_short_now = Work{};
        if (t < rebuild_until) return;
        Work budget{};
        for (int c = 0; c < C; ++c) {
            budget[c] = cat_speed(c) * asm_mult() * S.util;
            const double pay_debt = std::min(debt[c], budget[c] * 0.5);
            debt[c] -= pay_debt;
            budget[c] -= pay_debt;
        }
        const Work full = budget;
        Raw avail{};
        for (int r = 0; r < R; ++r) avail[r] = std::max(0.0, pool[r] - reserve[r]);
        // fuel cells first, to the target
        if (S.jumps) {
            const double want = fuel_target() - fuel;
            if (want > 0) {
                const Cost c = cost_of(ItemKind::FuelCell);
                double n = std::min({want, budget[2] / c.work[2], avail[3] / c.raw[3]});
                n = std::max(0.0, n);
                fuel += n;
                pool[3] -= n * c.raw[3];
                avail[3] -= n * c.raw[3];
                budget[2] -= n * c.work[2];
            }
        }
        // carbon kept back for fuel, so the fleet can always fly for more
        if (S.jumps) {
            const double floor_c = carbon_floor() - fuel * carbon_per_cell();
            avail[3] = std::max(0.0, avail[3] - std::max(0.0, floor_c));
        }
        // then the deliveries: the acts' first, then the quotas
        std::vector<std::size_t> open = P.open_deliveries();
        std::stable_sort(open.begin(), open.end(),
                         [&](std::size_t a, std::size_t b) { return !P.delivery(a).quota() && P.delivery(b).quota(); });
        bool any_open_req = false;
        for (std::size_t d : open) {
            const bool quota = P.delivery(d).quota();
            any_open_req |= !quota;
            for (const ItemStack& s : P.delivery(d).wants) {
                double& have = goods[static_cast<std::size_t>(s.kind)];
                const double rem = P.wanted(d, s.kind) - have;
                if (rem <= 1e-9) continue;
                const Cost c = good_cost(s.kind, quota);
                double n = rem;
                int lim_c = -1, lim_r = -1;
                for (int k = 0; k < C; ++k)
                    if (c.work[k] > 0 && budget[k] / c.work[k] < n) n = budget[k] / c.work[k], lim_c = k, lim_r = -1;
                for (int r = 0; r < R; ++r)
                    if (c.raw[r] > 0 && avail[r] / c.raw[r] < n) n = avail[r] / c.raw[r], lim_r = r, lim_c = -1;
                n = std::max(0.0, n);
                have += n;
                for (int k = 0; k < C; ++k) budget[k] -= n * c.work[k];
                for (int r = 0; r < R; ++r) pool[r] -= n * c.raw[r], avail[r] -= n * c.raw[r];
                if (c.raw[3] > 0) res.goods_carbon += n * c.raw[3];
                if (lim_r >= 0) ore_short_now[lim_r] += (rem - n) * c.raw[lim_r];
                if (lim_c >= 0) cat_short_now[lim_c] += 1;
            }
        }
        for (int c = 0; c < C; ++c)
            util_ema[c] = 0.98 * util_ema[c] + 0.02 * (full[c] > 0 ? 1.0 - budget[c] / full[c] : 0.0);
        // the story waiting on a tech
        tech_wait_now = !any_open_req && P.act() < war_act_count();
    }
    void deliver() {
        if (!factory().home()) return;
        double cap = providers * provider_items_per_s();
        for (std::size_t d : P.open_deliveries()) {
            if (P.done(d)) continue;
            const Delivery del = P.delivery(d);
            for (const ItemStack& s : del.wants) {
                double& have = goods[static_cast<std::size_t>(s.kind)];
                const int n = std::min({static_cast<int>(have + 1e-6), P.wanted(d, s.kind), static_cast<int>(cap)});
                if (n <= 0) continue;
                have -= n;
                cap -= n;
                const int act_before = P.act();
                const bool done = P.deliver(d, s.kind, n);
                if (done) {
                    if (!del.quota() && opt.chain > 0) {
                        // the extra raw of the deeper chain pays too, at kRawPerPoint
                        double extra = 0;
                        for (const ItemStack& w : del.wants)
                            extra += (good_cost(w.kind, false).total_raw() - cost_of(w.kind).total_raw()) * w.count;
                        const int pts = static_cast<int>(std::lround(extra / kRawPerPoint));
                        P.add_points(pts);
                        res.extra_pay += pts;
                    }
                    mark("first delivery");
                    if (P.act() != act_before) {
                        mark(fmt("act %d", act_before + 1));
                        if (P.act() == war_act_count()) mark("victory");
                    }
                    if (S.pin) pin_lines();
                    break;
                }
            }
        }
    }

    // ------------------------------------------------ the loop
    void record_stall() {
        const bool won = P.act() >= war_act_count();
        auto& m = won ? res.stall_after : res.stall;
        std::string why;
        if (t < rebuild_until) why = "moving the factory";
        else if (tech_wait_now) why = "story waits on currency (tech)";
        else if (sum(ore_short_now) > 0) {
            int r = 0;
            for (int q = 1; q < R; ++q)
                if (ore_short_now[q] > ore_short_now[r]) r = q;
            why = fmt("ore: %s", ore_short(r));
            if (fuel_wait_now) why = "fuel: can't fly";
            else if (pool_full_now) why = "factory storage full";
        } else if (cat_short_now[0] + cat_short_now[1] + cat_short_now[2] > 0) {
            int c = 0;
            for (int q = 1; q < C; ++q)
                if (cat_short_now[q] > cat_short_now[c]) c = q;
            why = fmt("machines: %s", craft_category_name(static_cast<CraftCategory>(c)));
            if (hull_full_now) why += " (hull full)";
        } else if (!factory().home() && goods_any()) why = "goods on the way home";
        else why = "nothing to make";
        m[why] += 1;
    }
    void run() {
        const double end = opt.hours * 3600;
        res.earned_at.assign(static_cast<std::size_t>(opt.hours) + 1, NAN);
        for (t = 0; t < end; t += 1) {
            if (static_cast<long>(t) % 10 == 0) P.set_supply(map.total_left());
            hull_full_now = fuel_wait_now = pool_full_now = false;
            if (reserve_since >= 0 && t - reserve_since > 900) reserve = Raw{}, reserve_since = -1;  // gives up saving
            build_credit = std::min(build_credit + S.build_per_min / 60.0, 6.0);
            // mining and moving
            const bool stranded_factory = S.park && S.jumps && ships.size() == 1 && sum(ore_short_now) > 0 &&
                                          !home_has_short_ore();
            if ((S.park && !stranded_factory && factory().home()) || !S.jumps) factory_mining();
            else {
                hopper_moves();
                factory_mining();
            }
            for (std::size_t i = 1; i < ships.size(); ++i) step_miner(ships[i]);
            produce();
            deliver();
            if (static_cast<long>(t) % 5 == 0) {
                shop();
                grow_factory();
                maybe_miner();
                upgrade_factory();
            }
            record_stall();
            if (opt.trace == static_cast<int>(seed) && static_cast<long>(t) % 300 == 0) {
                std::string sh;
                for (const ShipM& x : ships)
                    sh += fmt(" [%s s%d st%d ore%d tank%.0f cargo%.0f]", x.factory ? "F" : "m", x.arrive >= 0 ? -1 : x.sector,
                              static_cast<int>(x.st), x.ore, x.fuel, x.cargo_total());
                std::fprintf(stderr, "[%s] %s pool %s | fuel %.0f | reserve %s | short %s%s\n", S.name.c_str(), hms(t).c_str(),
                             raw_str(pool).c_str(), fuel, raw_str(reserve).c_str(), raw_str(ore_short_now).c_str(), sh.c_str());
            }
            if (static_cast<long>(t) % 3600 == 0) res.earned_at[static_cast<std::size_t>(t / 3600)] = static_cast<double>(P.earned());
            if (P.earned() != last_earned) last_earned = P.earned(), last_income = t;
            // milestones of the map running dry
            const Raw left = to_raw(map.total_left());
            const double frac_left = sum(left) / sum(res.left_start);
            if (frac_left < 0.5) mark("map half mined");
            if (frac_left < 0.1) mark("map 90% mined");
            if (t - last_income > 3 * 3600) {
                res.end_reason = "no income for 3 h";
                break;
            }
        }
        res.end_t = t;
        res.earned = P.earned();
        for (int r = 0; r < kResearchCount; ++r) res.research[r] = P.research_level(static_cast<Research>(r));
        res.left_end = to_raw(map.total_left());
        if (res.end_reason.empty()) res.end_reason = "time limit";
        res.t["income stops"] = last_income;
    }
};

// ---------------------------------------------------------------- reporting
struct Agg {
    std::vector<Result> runs;
};

std::string ms(Agg& a, const std::string& key, bool show_count = true) {
    Stats s;
    for (const Result& r : a.runs)
        if (r.t.count(key)) s.add(r.t.at(key));
    if (s.empty()) return "-";
    std::string out = hms(s.median());
    if (show_count && s.v.size() < a.runs.size()) out += fmt(" (%zu/%zu)", s.v.size(), a.runs.size());
    return out;
}

void report(std::map<std::string, Agg>& all, const std::vector<std::string>& order) {
    std::printf("## Milestones (median game time over seeds; \"(n/N)\": reached in n of N seeds)\n\n");
    std::vector<std::string> head = {"milestone"};
    for (const auto& n : order) head.push_back(n);
    Table t(head);
    std::vector<std::string> keys = {"first delivery"};
    for (int a = 1; a <= war_act_count(); ++a) keys.push_back(fmt("act %d", a));
    keys.push_back("victory");
    for (const Tech& tc : all_techs()) keys.push_back(std::string("tech ") + tc.name);
    keys.push_back("all techs");
    for (int s = 2; s <= 8; ++s) keys.push_back(fmt("ship %d", s));
    for (const ShipLayout& L : all_layouts()) keys.push_back(std::string("factory moves to a ") + L.name);
    for (int r = 0; r < kResearchCount; ++r)
        for (int lv : {1, 3, 5, 7, 9, 10, 12})
            keys.push_back(fmt("research %s %d", research_line(static_cast<Research>(r)).name, lv));
    keys.push_back("map half mined");
    keys.push_back("map 90% mined");
    keys.push_back("income stops");
    for (const auto& k : keys) {
        std::vector<std::string> row = {k};
        bool any = false;
        for (const auto& n : order) {
            row.push_back(ms(all[n], k));
            any |= row.back() != "-";
        }
        if (any) t.row(row);
    }
    t.print();

    std::printf("## Currency earned over time (median)\n\n");
    std::vector<std::string> h2 = {"game time"};
    for (const auto& n : order) h2.push_back(n);
    Table e(h2);
    for (int hr : {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 40}) {
        if (hr > opt.hours) break;
        std::vector<std::string> row = {fmt("%d h", hr)};
        for (const auto& n : order) {
            Stats s;
            for (const Result& r : all[n].runs) {
                double v = hr < static_cast<int>(r.earned_at.size()) ? r.earned_at[static_cast<std::size_t>(hr)] : NAN;
                if (!std::isfinite(v)) v = static_cast<double>(r.earned);  // ended: what it had
                s.add(v);
            }
            row.push_back(num(s.median()));
        }
        e.row(row);
    }
    e.print();

    std::printf("## How games end\n\n");
    Table f({"strategy", "earned (p10 / median / p90)", "research Mining / Assembly (median)", "game length (median)",
             "map left at end Fe/Cu/Si/C/Ir %", "jumps", "carbon as fuel", "carbon into delivered goods",
             "fuel share of carbon used", "raw into buildings and ships", "ore cleared out of a full factory", "ships", "end"});
    for (const auto& n : order) {
        Agg& a = all[n];
        Stats earned, rm, ra, len, jumps, fc, gc, br, sh, dc;
        std::array<Stats, R> left;
        std::map<std::string, int> ends;
        for (const Result& r : a.runs) {
            earned.add(static_cast<double>(r.earned));
            rm.add(r.research[0]);
            ra.add(r.research[1]);
            len.add(r.end_t);
            jumps.add(r.jumps);
            fc.add(r.fuel_carbon);
            gc.add(r.goods_carbon);
            br.add(r.build_raw);
            dc.add(r.discarded);
            sh.add(r.ships);
            for (int q = 0; q < R; ++q) left[q].add(100.0 * r.left_end[q] / std::max(1.0, r.left_start[q]));
            ends[r.end_reason]++;
        }
        std::string lft, end;
        for (int q = 0; q < R; ++q) lft += fmt("%s%.0f", q ? "/" : "", left[q].median());
        for (auto& [k, v] : ends) end += fmt("%s%s x%d", end.empty() ? "" : ", ", k.c_str(), v);
        f.row({n, fmt("%.0f / %.0f / %.0f", earned.pct(0.1), earned.median(), earned.pct(0.9)),
               fmt("%.0f / %.0f", rm.median(), ra.median()), hms(len.median()), lft, num(jumps.median()),
               num(fc.median()), num(gc.median()),
               fmt("%.0f%%", 100 * fc.median() / std::max(1.0, fc.median() + gc.median())), num(br.median()),
               num(dc.median()), num(sh.median()), end});
    }
    f.print();

    std::printf("## What held production back (share of game time, all seeds; before victory | after)\n\n");
    for (const auto& n : order) {
        Agg& a = all[n];
        std::map<std::string, double> before, after;
        double tb = 0, ta = 0;
        for (const Result& r : a.runs) {
            for (auto& [k, v] : r.stall) before[k] += v, tb += v;
            for (auto& [k, v] : r.stall_after) after[k] += v, ta += v;
        }
        std::vector<std::pair<double, std::string>> bs, as;
        for (auto& [k, v] : before) bs.push_back({v, k});
        for (auto& [k, v] : after) as.push_back({v, k});
        std::sort(bs.rbegin(), bs.rend());
        std::sort(as.rbegin(), as.rend());
        std::printf("- **%s**: before victory:", n.c_str());
        for (std::size_t i = 0; i < bs.size() && i < 5; ++i)
            std::printf(" %s %.0f%%%s", bs[i].second.c_str(), 100 * bs[i].first / tb, i + 1 < std::min<std::size_t>(5, bs.size()) ? "," : "");
        std::printf(" | after:");
        for (std::size_t i = 0; i < as.size() && i < 4; ++i)
            std::printf(" %s %.0f%%%s", as[i].second.c_str(), 100 * as[i].first / std::max(1.0, ta), i + 1 < std::min<std::size_t>(4, as.size()) ? "," : "");
        std::printf("\n");
    }
    std::printf("\n");
}

// One line per strategy, for sweeps (sweep.py reads these).
void summary(std::map<std::string, Agg>& all, const std::vector<std::string>& order) {
    for (const auto& n : order) {
        Agg& a = all[n];
        auto med = [&](const std::string& k) {
            Stats s;
            for (const Result& r : a.runs)
                if (r.t.count(k)) s.add(r.t.at(k));
            return s.empty() ? NAN : s.median();
        };
        auto count = [&](const std::string& k) {
            int c = 0;
            for (const Result& r : a.runs) c += r.t.count(k) > 0;
            return c;
        };
        Stats earned, e2, e6, rm, ra, fc, gc, len;
        for (const Result& r : a.runs) {
            earned.add(static_cast<double>(r.earned));
            auto at = [&](int h) {
                return h < static_cast<int>(r.earned_at.size()) && std::isfinite(r.earned_at[static_cast<std::size_t>(h)])
                           ? r.earned_at[static_cast<std::size_t>(h)]
                           : static_cast<double>(r.earned);
            };
            e2.add(at(2));
            e6.add(at(6));
            rm.add(r.research[0]);
            ra.add(r.research[1]);
            fc.add(r.fuel_carbon);
            gc.add(r.goods_carbon);
            len.add(r.end_t);
        }
        std::printf("SUMMARY strategy=%s seeds=%zu act3=%.0f act5=%.0f victory=%.0f victories=%d alltechs=%.0f "
                    "earned2h=%.0f earned6h=%.0f earned=%.0f research_mining=%.0f research_assembly=%.0f "
                    "map90=%.0f income_stops=%.0f fuel_share=%.3f\n",
                    n.c_str(), a.runs.size(), med("act 3"), med("act 5"), med("victory"), count("victory"),
                    med("all techs"), e2.median(), e6.median(), earned.median(), rm.median(), ra.median(),
                    med("map 90% mined"), med("income stops"),
                    fc.median() / std::max(1.0, fc.median() + gc.median()));
    }
}

// A check of the freight model against groundtruth G4: one skiff miner, 9
// collectors, no holds, on the nearest iron field.
void calibration() {
    std::printf("## Calibration: the model's freight trip against the real World (groundtruth G4)\n\n");
    std::printf("A skiff miner with 9 collectors, no cargo holds, on the nearest iron field, unloading over 4 "
                "lanes at home. The model adds %.0f s a trip for docking and the stops' bookkeeping (set with "
                "--trip-overhead); compare with G4's measured cycle times.\n\n",
                opt.trip_overhead);
    Table t({"batch", "model cycle s (seeds 1-8, mean)", "model ore/h"});
    for (int batch : {300, 900, 1500}) {
        Stats cyc, oph;
        for (int seed = 1; seed <= 8; ++seed) {
            const StarMap m = StarMap::generate(static_cast<std::uint64_t>(seed));
            const int f = nearest_field(m, 0);
            const double base = path_seconds(m, kHomeSector, f);
            const double built = 9 + 4 + 4 * 15;  // collectors, unloaders, ~15 belts a lane
            const double tt = static_cast<double>(loaded_travel_ticks(static_cast<Tick>(base * kTicksPerSecond),
                                                                      static_cast<int>(built))) / kTicksPerSecond;
            const double fill = batch / (9 * gather_rate(ItemKind::AsteroidCollector, true));
            const double unload = batch / (kDockLanes * std::min(belt_items_per_s(ItemKind::TransportBelt), unloader_items_per_s()));
            const double c = 2 * tt + fill + unload + opt.trip_overhead;
            cyc.add(c);
            oph.add(batch * 3600 / c);
        }
        t.row({std::to_string(batch), num(cyc.mean()), num(oph.mean())});
    }
    t.print();
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto val = [&](const char* k) -> const char* {
            const std::size_t n = std::strlen(k);
            return a.compare(0, n, k) == 0 ? a.c_str() + n : nullptr;
        };
        if (auto v = val("--seeds=")) opt.seeds = std::atoi(v);
        else if (auto v2 = val("--hours=")) opt.hours = std::atof(v2);
        else if (auto v3 = val("--strategies=")) {
            std::string s = v3;
            for (std::size_t p = 0; p <= s.size();) {
                const std::size_t q = std::min(s.find(',', p), s.size());
                opt.strategies.insert(s.substr(p, q - p));
                p = q + 1;
            }
        } else if (auto v4 = val("--chain=")) opt.chain = std::atoi(v4);
        else if (auto v5 = val("--chain-raw=")) opt.chain_raw = std::atof(v5);
        else if (auto v6 = val("--chain-time=")) opt.chain_time = std::atof(v6);
        else if (a == "--summary-only") opt.summary_only = true;
        else if (auto v7 = val("--trace=")) opt.trace = std::atoi(v7);
        else if (auto v8 = val("--trip-overhead=")) opt.trip_overhead = std::atof(v8);
        else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    std::map<std::string, Agg> all;
    std::vector<std::string> order;
    for (const Strategy& s : strategies()) {
        if (!opt.strategies.empty() && !opt.strategies.count(s.name)) continue;
        order.push_back(s.name);
        for (int seed = 1; seed <= opt.seeds; ++seed) {
            Game g(s, static_cast<std::uint64_t>(seed));
            g.run();
            all[s.name].runs.push_back(g.res);
        }
    }
    if (!opt.summary_only) {
        std::printf("# Whole-game model\n\n");
        std::printf("Generated by `tools/balance` (model): %d seeds per strategy, up to %.0f h of game time each "
                    "(a game ends early after 3 h without income). Read the times as a near-perfect player's: lower "
                    "bounds.%s\n\n",
                    opt.seeds, opt.hours,
                    opt.chain ? fmt(" Chains %d tiers deeper: goods of craft depth 2+ take x%.2f raw and x%.2f "
                                    "machine time in requisitions (paid for at the same rate), x%.2f machine time per "
                                    "raw in quotas.",
                                    opt.chain, std::pow(opt.chain_raw, opt.chain), std::pow(opt.chain_time, opt.chain),
                                    std::pow(opt.chain_time / opt.chain_raw, opt.chain)).c_str()
                              : "");
        calibration();
        report(all, order);
    }
    summary(all, order);
}
