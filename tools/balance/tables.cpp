// tables.cpp — step 1 of the balance analysis: tables straight from the
// game's data, with no model and no assumptions. Items, the acts'
// requisitions, techs and research against the currency there is, quotas,
// buildings, ship layouts, the star map over many seeds, and fuel.
//
//   build-balance/base/bin/tables [seeds=1000] > tables.out.md
#include "common.h"

#include <cstdlib>
#include <map>

using namespace bal;

namespace {

void items() {
    std::printf("## 1. Items: raw content and machine time\n\n");
    std::printf("Worked out from the recipe table. Machine-seconds are at crafting speed 1 (a solar furnace or "
                "Mk1 fabricator; a refinery or Mk2 is 2x, a Mk3 4x). Currency is what a delivery pays for the "
                "item: one per %.0f raw (`kRawPerPoint`).\n\n",
                kRawPerPoint);
    Table t({"item", "depth", "tech", "raw by ore", "raw", "smelt s", "refine s", "assembly s", "machine s",
             "currency each", "currency per machine-s", "stack"});
    for (int k = 0; k < kItemKindCount; ++k) {
        const ItemKind kind = static_cast<ItemKind>(k);
        if (is_layout_part(kind) || raw_resource_index(kind))
            continue;
        const Cost c = cost_of(kind);
        const double cur = c.total_raw() / kRawPerPoint;
        t.row({item_name(kind), std::to_string(craft_depth(kind)), tech_name_for(kind), raw_str(c.raw, 1),
               num(c.total_raw(), 1), num(c.work[0], 1), num(c.work[1], 1), num(c.work[2], 1),
               num(c.total_work(), 1), num(cur, 2), c.total_work() > 0 ? num(cur / c.total_work(), 3) : "-",
               std::to_string(stack_size(kind))});
    }
    t.print();
}

void acts() {
    std::printf("## 2. The acts' requisitions\n\n");
    Table t({"act", "requisition", "goods", "raw by ore", "raw", "machine s (S/R/A)", "currency", "techs needed"});
    Table tot({"act", "requisitions", "raw by ore", "raw", "smelt s", "refine s", "assembly s", "currency",
               "cum. currency", "techs needed (cum. cost)"});
    double cum = 0;
    for (int a = 0; a < war_act_count(); ++a) {
        const WarAct& act = war_acts()[static_cast<std::size_t>(a)];
        Cost at;
        int pay = 0;
        std::vector<bool> need(all_techs().size(), false);
        for (const Requisition& rq : act.requisitions) {
            const Cost c = cost_of(rq.wants);
            const int p = delivery_points(rq.wants);
            std::vector<bool> n(all_techs().size(), false);
            for (const ItemStack& s : rq.wants)
                techs_needed(s.kind, n);
            std::string ts;
            for (std::size_t i = 0; i < n.size(); ++i)
                if (n[i]) {
                    need[i] = true;
                    if (all_techs()[i].unlocks.empty())
                        continue;
                    // only the ones whose items it asks for, directly
                    for (const ItemStack& s : rq.wants)
                        if (tech_unlocking(s.kind) == i) {
                            ts += std::string(ts.empty() ? "" : ", ") + all_techs()[i].name;
                            break;
                        }
                }
            t.row({std::to_string(a + 1), rq.name, goods_str(rq.wants), raw_str(c.raw), num(c.total_raw()),
                   fmt("%.0f/%.0f/%.0f", c.work[0], c.work[1], c.work[2]), std::to_string(p),
                   ts.empty() ? "-" : ts});
            at += c;
            pay += p;
        }
        cum += pay;
        int tc = 0;
        std::string tn;
        for (std::size_t i = 0; i < need.size(); ++i)
            if (need[i]) tc += all_techs()[i].cost;
        tot.row({std::to_string(a + 1), std::to_string(act.requisitions.size()), raw_str(at.raw),
                 num(at.total_raw()), num(at.work[0]), num(at.work[1]), num(at.work[2]), std::to_string(pay),
                 num(cum), std::to_string(tc)});
    }
    t.print();
    std::printf("Per act (\"techs needed\": the total price of every tech the act's goods need, prerequisites "
                "included, from a fresh start):\n\n");
    tot.print();
}

void techs() {
    std::printf("## 3. Techs and research against the currency there is\n\n");
    Table t({"tech", "tier", "cost", "after", "unlocks"});
    int total = 0;
    for (std::size_t i = 0; i < all_techs().size(); ++i) {
        const Tech& tc = all_techs()[i];
        std::string after, un;
        for (auto a : tc.after) after += std::string(after.empty() ? "" : ", ") + std::string(a);
        for (ItemKind k : tc.unlocks) un += std::string(un.empty() ? "" : ", ") + item_name(k);
        for (const ShipLayout& L : all_layouts())
            if (L.tech == i) un += std::string(un.empty() ? "" : ", ") + L.name + " layout";
        t.row({tc.name, std::to_string(tech_tier(i)), std::to_string(tc.cost), after.empty() ? "-" : after,
               un.empty() ? "-" : un});
        total += tc.cost;
    }
    t.print();
    int acts_pay = 0;
    for (const WarAct& a : war_acts())
        for (const Requisition& rq : a.requisitions) acts_pay += delivery_points(rq.wants);
    std::printf("Every tech: **%d** currency. Every requisition of every act pays: **%d**.\n\n", total, acts_pay);

    std::printf("### Research (each line, level by level)\n\n");
    Table r({"level", "bonus", "cost (each line)", "cum. one line", "cum. both lines", "+ every tech"});
    double cum = 0;
    for (int lv = 1; lv <= kResearchMaxLevel; ++lv) {
        double both = 0;
        for (int l = 0; l < kResearchCount; ++l) both += research_cost(static_cast<Research>(l), lv);
        cum += both;
        if (lv <= 12 || lv % 4 == 0)
            r.row({std::to_string(lv), fmt("+%d%%", lv * kResearchStepPercent),
                   std::to_string(research_cost(Research::Mining, lv)), num(cum / kResearchCount), num(cum),
                   num(cum + total)});
    }
    r.print();

    std::printf("### Quota pay curve (`quota_target_points`)\n\n");
    Table q({"earned so far", "quota aims to pay", "raw per quota"});
    for (long long e : {0LL, 25LL, 50LL, 100LL, 200LL, 342LL, 500LL, 683LL, 1000LL, 1500LL, 2000LL, 3000LL, 5000LL})
        q.row({std::to_string(e), std::to_string(quota_target_points(e)), num(quota_target_points(e) * kRawPerPoint)});
    q.print();
    long long e = 0;
    while (quota_target_points(e) < kQuotaMaxPoints) ++e;
    std::printf("Quotas reach the cap of %d at %lld currency earned. The cap per quota on one ore is %.0f%% of a "
                "fresh minor deposit: ",
                kQuotaMaxPoints, e, kQuotaMaxSectorShare * 100);
    for (int i = 0; i < R; ++i)
        std::printf("%s %.0f (%.0f currency)%s", ore_short(i), kQuotaMaxSectorShare * kSectorReserves[i],
                    kQuotaMaxSectorShare * kSectorReserves[i] / kRawPerPoint, i + 1 < R ? ", " : ".\n\n");
    // Earned over a game of quotas alone, from 0: how many quotas to reach X.
    Table qq({"quotas made (one line at a time, from 0 earned)", "earned"});
    long long earned = 0;
    for (int n = 1; n <= 200; ++n) {
        earned += quota_target_points(earned);
        if (n == 5 || n == 10 || n == 20 || n == 30 || n == 50 || n == 100 || n == 200)
            qq.row({std::to_string(n), std::to_string(earned)});
    }
    qq.print();
}

// What each quota line asks for once quotas are at their cap: left on auto,
// and pinned to each good it takes (the game's own Progress, every tech
// bought, the map fresh).
void quota_sizes() {
    std::printf("### Quota sizes at the cap (every tech bought, the map fresh)\n\n");
    Progress p;
    for (bool any = true; any;) {
        any = false;
        for (std::size_t t = 0; t < all_techs().size(); ++t) any |= p.grant(t);
    }
    for (int guard = 0; guard < 10000 && (p.earned() < 2000 || p.act() < war_act_count()); ++guard) {
        const std::vector<std::size_t> open = p.open_deliveries();
        if (open.empty()) break;
        p.complete(open.front());
    }
    Table t({"line", "goods", "asks for", "pays", "raw by ore", "machine s (speed 1)", "machine s per currency"});
    for (int l = 0; l < quota_line_count(); ++l) {
        std::vector<std::optional<ItemKind>> picks = {std::nullopt};
        for (ItemKind k : p.goods_options(l)) picks.push_back(k);
        for (const std::optional<ItemKind>& k : picks) {
            p.choose_goods(l, k);
            const std::optional<std::size_t> d = p.quota_current(l);
            if (!d) continue;
            const Delivery& del = p.delivery(*d);
            const Cost c = cost_of(del.wants);
            t.row({quota_lines()[static_cast<std::size_t>(l)].name, k ? std::string("pinned: ") + item_name(*k) : "auto",
                   goods_str(del.wants), std::to_string(del.points), raw_str(c.raw), num(c.total_work()),
                   num(c.total_work() / std::max(1, del.points), 1)});
        }
        p.choose_goods(l, std::nullopt);
    }
    t.print();
}

void buildings() {
    std::printf("## 4. Buildings\n\n");
    Table t({"building", "cells", "raw by ore", "raw", "assembly s", "speed / rate", "tech"});
    for (int k = 0; k < kItemKindCount; ++k) {
        const ItemKind kind = static_cast<ItemKind>(k);
        if (!is_placeable(kind))
            continue;
        const Cost c = cost_of(kind);
        std::string rate = "-";
        if (kind == ItemKind::AsteroidCollector || kind == ItemKind::TractorArray)
            rate = fmt("%.2f/s (%.2f/s on a field); %.3f/s per cell; pays its raw back in %.0f s on a field",
                       gather_rate(kind, false), gather_rate(kind, true), gather_rate(kind, false) / footprint_cells(kind),
                       c.total_raw() / gather_rate(kind, true));
        else if (machine_crafting_speed(kind) > 0 &&
                 (kind == ItemKind::SolarFurnace || kind == ItemKind::Refinery || kind == ItemKind::FabricatorMk1 ||
                  kind == ItemKind::FabricatorMk2 || kind == ItemKind::FabricatorMk3))
            rate = fmt("speed %d; %.3f per cell", machine_crafting_speed(kind),
                       machine_crafting_speed(kind) / static_cast<double>(footprint_cells(kind)));
        else if (kind == ItemKind::TransportBelt || kind == ItemKind::ExpressBelt || kind == ItemKind::BeltTunnel)
            rate = fmt("%.0f items/s", belt_items_per_s(kind));
        else if (kind == ItemKind::Unloader)
            rate = fmt("%.0f items/s", unloader_items_per_s());
        else if (kind == ItemKind::Provider)
            rate = fmt("%.0f items/s", provider_items_per_s());
        else if (kind == ItemKind::CargoHold)
            rate = fmt("%d slots: %d ore", kCargoSlots, ore_capacity(kCargoSlots));
        t.row({item_name(kind), std::to_string(footprint_cells(kind)), raw_str(c.raw), num(c.total_raw()),
               num(c.work[2], 1), rate, tech_name_for(kind)});
    }
    t.print();
}

void layouts() {
    std::printf("## 5. Ship layouts\n\n");
    std::printf("Fuel: a fuel cell is %.0f carbon and %.0f assembly-s; a thruster takes %d cells a jump. The bridge "
                "has %d slots (%d ore of one kind when empty), a cargo hold %d slots (%d ore) in %d cells.\n\n",
                carbon_per_cell(), assembly_s_per_cell(), kThrusterCharge, kBridgeSlots, ore_capacity(kBridgeSlots),
                kCargoSlots, ore_capacity(kCargoSlots), footprint_cells(ItemKind::CargoHold));
    Table t({"layout", "tech", "hull cells", "usable cells", "engines", "fuel cells / jump", "carbon / jump",
             "assembly s / jump", "cost", "raw", "raw by ore", "machine s", "usable cells per engine",
             "raw per usable cell"});
    for (const ShipLayout& L : all_layouts()) {
        const Cost c = cost_of(L.cost);
        t.row({L.name, L.tech ? all_techs()[*L.tech].name : "-", std::to_string(layout_hull_count(L)),
               std::to_string(usable_cells(L)), std::to_string(engines_of(L)), std::to_string(cells_per_jump(L)),
               num(carbon_per_jump(L)), num(cells_per_jump(L) * assembly_s_per_cell()), goods_str(L.cost),
               num(c.total_raw()), raw_str(c.raw), num(c.total_work()),
               num(usable_cells(L) / static_cast<double>(engines_of(L))),
               num(c.total_raw() / usable_cells(L), 2)});
    }
    t.print();
    // The starting kit.
    const World w(1);
    const Inventory& pack = w.get_fleet().get_pack().get_inventory();
    std::vector<ItemStack> kit;
    for (const ItemStack& s : pack.stacks()) kit.push_back(s);
    const Cost kc = cost_of(kit);
    std::printf("Starting kit (the player's pack): %s = %.0f raw. In the flagship's bridge: %d fuel cells "
                "(%d jumps), plus thrusters charged.\n\n",
                goods_str(kit).c_str(), kc.total_raw(), w.flagship().inventory().count(ItemKind::FuelCell),
                w.flagship().inventory().count(ItemKind::FuelCell) / cells_per_jump(starter_layout()));
}

void geography(int seeds) {
    std::printf("## 6. Star map geography over %d seeds\n\n", seeds);
    std::array<Stats, R> total, home_dist_s, home_dist_hops, fields, minors, minor_amount;
    Stats sectors, links, home_neighbors, story_far;
    // What the story takes of each ore.
    Raw story{};
    for (const WarAct& a : war_acts())
        for (const Requisition& rq : a.requisitions) {
            const Cost c = cost_of(rq.wants);
            for (int r = 0; r < R; ++r) story[r] += c.raw[r];
        }
    // The four layouts once each (a fleet of one of each).
    Raw ships{};
    for (const ShipLayout& L : all_layouts()) {
        const Cost c = cost_of(L.cost);
        for (int r = 0; r < R; ++r) ships[r] += c.raw[r];
    }
    std::array<Stats, R> jump_s;  // seconds per jump, by hop count from home of nearest field
    Stats all_jump_s;
    for (int seed = 1; seed <= seeds; ++seed) {
        const StarMap m = StarMap::generate(static_cast<std::uint64_t>(seed));
        sectors.add(m.size());
        const Reserves left = m.total_left();
        for (int r = 0; r < R; ++r) total[r].add(left[r]);
        int nlinks = 0;
        for (int i = 0; i < m.size(); ++i) {
            nlinks += static_cast<int>(m.at(i).neighbors.size());
            for (int j : m.at(i).neighbors)
                if (j > i) all_jump_s.add(static_cast<double>(m.travel_ticks(i, j)) / kTicksPerSecond);
        }
        links.add(nlinks / 2.0);
        home_neighbors.add(static_cast<double>(m.at(0).neighbors.size()));
        const std::vector<int> hops = hops_from(m, 0);
        std::array<int, R> nf{}, nm{};
        for (int r = 0; r < R; ++r) {
            const int f = nearest_field(m, r);
            int j = 0;
            if (f >= 0) {
                home_dist_s[r].add(path_seconds(m, 0, f, &j));
                home_dist_hops[r].add(j);
            }
        }
        for (int s = 1; s < m.size(); ++s)
            for (int r = 0; r < R; ++r)
                if (m.at(s).reserves[r] > 0) {
                    if (m.at(s).field == kRawResources[r]) ++nf[r];
                    else ++nm[r], minor_amount[r].add(m.at(s).reserves[r]);
                }
        for (int r = 0; r < R; ++r) fields[r].add(nf[r]), minors[r].add(nm[r]);
    }
    Table t({"ore", "map total mean", "min", "max", "fields", "minor deposits", "home stock", "story needs",
             "one of each ship", "map / story", "nearest field from home: s (p10/med/p90/max)", "jumps (med/max)"});
    for (int r = 0; r < R; ++r)
        t.row({ore_short(r), num(total[r].mean()), num(total[r].min()), num(total[r].max()),
               num(fields[r].mean(), 2), num(minors[r].mean(), 2), std::to_string(kHomeReserves[r]), num(story[r]),
               num(ships[r]), story[r] > 0 ? num(total[r].mean() / story[r], 1) : "-",
               fmt("%.0f / %.0f / %.0f / %.0f", home_dist_s[r].pct(0.1), home_dist_s[r].median(),
                   home_dist_s[r].pct(0.9), home_dist_s[r].max()),
               fmt("%.0f / %.0f", home_dist_hops[r].median(), home_dist_hops[r].max())});
    t.print();
    Raw map_mean{};
    for (int r = 0; r < R; ++r) map_mean[r] = total[r].mean();
    std::printf("Whole map, mean (home's stock of %.0f raw included): %.0f raw = %.0f currency at %.0f raw each. Sectors "
                "%.0f, links %.1f, home's links %.1f. A jump takes %.0f s median (p10 %.0f, p90 %.0f, max %.0f) at "
                "the map's pace.\n\n",
                static_cast<double>(std::accumulate(kHomeReserves.begin(), kHomeReserves.end(), 0)), sum(map_mean),
                sum(map_mean) / kRawPerPoint, kRawPerPoint, sectors.mean(),
                links.mean(), home_neighbors.mean(), all_jump_s.median(), all_jump_s.pct(0.1), all_jump_s.pct(0.9),
                all_jump_s.max());
    std::printf("Home's stock against the first acts (raw by ore): home %s; acts 1-2 need %s; acts 1-3 %s.\n\n",
                raw_str([] { Raw h{}; for (int r = 0; r < R; ++r) h[r] = kHomeReserves[r]; return h; }()).c_str(),
                raw_str([] {
                    Raw n{};
                    for (int a = 0; a < 2; ++a)
                        for (const Requisition& rq : war_acts()[static_cast<std::size_t>(a)].requisitions) {
                            const Cost c = cost_of(rq.wants);
                            for (int r = 0; r < R; ++r) n[r] += c.raw[r];
                        }
                    return n;
                }()).c_str(),
                raw_str([] {
                    Raw n{};
                    for (int a = 0; a < 3; ++a)
                        for (const Requisition& rq : war_acts()[static_cast<std::size_t>(a)].requisitions) {
                            const Cost c = cost_of(rq.wants);
                            for (int r = 0; r < R; ++r) n[r] += c.raw[r];
                        }
                    return n;
                }()).c_str());
}

void fuel() {
    std::printf("## 7. Fuel economics: carbon burned per ore hauled\n\n");
    std::printf("A round trip of J jumps each way burns 2 J x (carbon per jump). Carbon burned as a share of the "
                "ore a trip brings home, by layout, batch size (ore per trip) and jumps each way. The batch a ship "
                "can carry is capped by its storage: %d ore in an empty bridge, %d more per cargo hold (%d cells "
                "each).\n\n",
                ore_capacity(kBridgeSlots), ore_capacity(kCargoSlots), footprint_cells(ItemKind::CargoHold));
    Table t({"layout", "carbon/jump", "batch", "1 jump each way", "2 jumps", "3 jumps", "currency of carbon burned per trip (1 jump)"});
    for (const ShipLayout& L : all_layouts())
        for (int b : {300, 900, 1800, 3000, 6000}) {
            std::vector<std::string> row = {L.name, num(carbon_per_jump(L)), std::to_string(b)};
            for (int j = 1; j <= 3; ++j) row.push_back(fmt("%.1f%%", 100.0 * 2 * j * carbon_per_jump(L) / b));
            row.push_back(num(2 * carbon_per_jump(L) / kRawPerPoint, 1));
            t.row(row);
        }
    t.print();
    // How much a map's carbon jumps.
    std::printf("Carbon a field holds: %d. That is %.0f skiff jumps, %.0f hauler jumps. Home's carbon (%d) is %.0f "
                "skiff jumps.\n\n",
                kFieldReserveFactor * kSectorReserves[3], kFieldReserveFactor * kSectorReserves[3] / carbon_per_jump(starter_layout()),
                kFieldReserveFactor * kSectorReserves[3] / carbon_per_jump(*find_layout("hauler")), kHomeReserves[3],
                kHomeReserves[3] / carbon_per_jump(starter_layout()));
    // Storage: what a miner skiff can hold, by cargo holds.
    Table s({"skiff miner: cargo holds", "cells they take", "ore it can carry (bridge + holds, 2 slots kept for fuel)",
             "carbon burned per ore, 1 jump each way", "2 jumps"});
    const ShipLayout& sk = starter_layout();
    for (int h : {0, 4, 10, 20, 40}) {
        const int cap = ore_capacity(kBridgeSlots, 2) + h * ore_capacity(kCargoSlots);
        s.row({std::to_string(h), std::to_string(h * footprint_cells(ItemKind::CargoHold)), std::to_string(cap),
               fmt("%.1f%%", 100.0 * 2 * carbon_per_jump(sk) / cap), fmt("%.1f%%", 100.0 * 4 * carbon_per_jump(sk) / cap)});
    }
    s.print();
}

}  // namespace

int main(int argc, char** argv) {
    const int seeds = argc > 1 ? std::atoi(argv[1]) : 1000;
    std::printf("# Balance tables, straight from the game's data\n\n");
    std::printf("Generated by `tools/balance` (tables). Every number is read from src/sim: recipes, items, acts, "
                "techs, research, layouts, the star map generator. No model.\n\n");
    items();
    acts();
    techs();
    quota_sizes();
    buildings();
    layouts();
    geography(seeds);
    fuel();
}
