// common.h — what the balance tools share: costs of items worked out from
// the game's own recipe table, star-map distances from the game's own map
// generator, fuel per jump from the layouts and the fuel cell recipe, and a
// few helpers for printing Markdown tables.
//
// Nothing here copies a game number: every figure comes from src/sim, so
// the tools follow the game when its content changes.
#pragma once

#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/reserves.h"
#include "sim/sector.h"
#include "sim/ship_layout.h"
#include "sim/war.h"
#include "sim/world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <numeric>
#include <string>
#include <vector>

namespace bal {

constexpr int R = kRawResourceCount;
constexpr int C = kCraftCategoryCount;
using Raw = std::array<double, R>;
using Work = std::array<double, C>;  // machine-seconds at crafting speed 1, per category

inline const char* ore_short(int r) {
    static const char* names[] = {"Fe", "Cu", "Si", "C", "Ir"};
    return r >= 0 && r < 5 ? names[r] : "?";
}

inline double sum(const Raw& r) { return std::accumulate(r.begin(), r.end(), 0.0); }
inline double sum(const Work& w) { return std::accumulate(w.begin(), w.end(), 0.0); }

// What `n` of `kind` take, all the way down to raw resources, and the
// machine time on the way (per craft category, at crafting speed 1), from
// the game's recipe table (recipe_for: a building's cost is its recipe).
struct Cost {
    Raw raw{};
    Work work{};
    double total_raw() const { return sum(raw); }
    double total_work() const { return sum(work); }
    Cost& operator+=(const Cost& o) {
        for (int r = 0; r < R; ++r) raw[r] += o.raw[r];
        for (int c = 0; c < C; ++c) work[c] += o.work[c];
        return *this;
    }
    Cost operator*(double k) const {
        Cost c = *this;
        for (double& x : c.raw) x *= k;
        for (double& x : c.work) x *= k;
        return c;
    }
};

inline void add_cost(ItemKind k, double n, Cost& c) {
    if (const std::optional<int> r = raw_resource_index(k)) {
        c.raw[static_cast<std::size_t>(*r)] += n;
        return;
    }
    const Recipe* rec = recipe_for(k);
    if (!rec)
        return;
    const double runs = n / rec->outputs.front().count;
    c.work[static_cast<std::size_t>(rec->category)] += runs * static_cast<double>(rec->ticks) / kTicksPerSecond;
    for (const ItemStack& in : rec->inputs)
        add_cost(in.kind, runs * in.count, c);
}
inline Cost cost_of(ItemKind k, double n = 1.0) {
    Cost c;
    add_cost(k, n, c);
    return c;
}
inline Cost cost_of(const std::vector<ItemStack>& v) {
    Cost c;
    for (const ItemStack& s : v)
        add_cost(s.kind, s.count, c);
    return c;
}
// Steps of crafting from raw (raw: 0, plate: 1, gear: 2, ...).
inline int craft_depth(ItemKind k) {
    if (raw_resource_index(k))
        return 0;
    const Recipe* rec = recipe_for(k);
    if (!rec)
        return 0;
    int d = 0;
    for (const ItemStack& in : rec->inputs)
        d = std::max(d, craft_depth(in.kind));
    return d + 1;
}
// The tech that unlocks `kind`'s recipe, by name, or "-" from the start.
inline const char* tech_name_for(ItemKind k) {
    const std::optional<std::size_t> t = tech_unlocking(k);
    return t ? all_techs()[*t].name : "-";
}
// The techs `kind` needs, all the way down its recipe tree (and their
// prerequisites): the currency to spend before it can be made at all.
inline void techs_needed(ItemKind k, std::vector<bool>& need) {
    const auto add_tech = [&](auto& self, std::size_t t) -> void {
        if (need[t])
            return;
        need[t] = true;
        for (std::size_t p : tech_prerequisites(t))
            self(self, p);
    };
    if (const std::optional<std::size_t> t = tech_unlocking(k))
        add_tech(add_tech, *t);
    if (const Recipe* rec = recipe_for(k))
        for (const ItemStack& in : rec->inputs)
            techs_needed(in.kind, need);
}

// --- Fuel, from the fuel cell recipe and the layouts.
inline const Recipe& fuel_recipe() { return *recipe_for(ItemKind::FuelCell); }
inline double carbon_per_cell() { return cost_of(ItemKind::FuelCell).raw[3]; }
inline double assembly_s_per_cell() { return cost_of(ItemKind::FuelCell).work[static_cast<int>(CraftCategory::Assembly)]; }
inline int engines_of(const ShipLayout& L) { return static_cast<int>(L.engines.size()); }
inline int cells_per_jump(const ShipLayout& L) { return engines_of(L) * kThrusterCharge; }
inline double carbon_per_jump(const ShipLayout& L) { return cells_per_jump(L) * carbon_per_cell(); }
// Hull cells free for buildings: the hull less the bridge, the engines and
// the four docking ports' strips.
inline int usable_cells(const ShipLayout& L) {
    const GridSize th = footprint_of(ItemKind::IonThruster, Direction::North);
    return layout_hull_count(L) - kBridgeSize * kBridgeSize - engines_of(L) * th.w * th.h - 4 * kDockLanes;
}
inline int footprint_cells(ItemKind k) {
    const GridSize s = footprint_of(k, Direction::North);
    return s.w * s.h;
}
// How much ore (one kind) a bridge or cargo hold holds with `other_slots`
// of its slots taken by something else.
inline int ore_capacity(int slots, int other_slots = 0) {
    return std::max(0, slots - other_slots) * stack_size(ItemKind::IronOre);
}
// Gathering rates, items per second, from the collector specs.
inline double gather_rate(ItemKind collector, bool field, int mining_level = 0) {
    const CollectorSpec& s = collector_spec(collector);
    const double base = static_cast<double>(kTicksPerSecond) / static_cast<double>(s.interval);
    return base * (1.0 + (field ? kFieldBonus : 0) / 100.0 + mining_level * kResearchStepPercent / 100.0);
}
// Items per second a belt of `kind` carries, from the belt constants.
inline double belt_items_per_s(ItemKind kind) {
    return static_cast<double>(belt_speed(kind)) * kTicksPerSecond / kBeltSpacing;
}
inline double unloader_items_per_s() { return static_cast<double>(kTicksPerSecond) / kUnloaderTicks; }
inline double provider_items_per_s() { return static_cast<double>(kTicksPerSecond) / kLinkTicks; }

// --- The map.
inline std::vector<int> hops_from(const StarMap& m, int from) {
    std::vector<int> h(static_cast<std::size_t>(m.size()), -1);
    h[static_cast<std::size_t>(from)] = 0;
    for (std::deque<int> q{from}; !q.empty(); q.pop_front())
        for (int b : m.at(q.front()).neighbors)
            if (h[static_cast<std::size_t>(b)] < 0) {
                h[static_cast<std::size_t>(b)] = h[static_cast<std::size_t>(q.front())] + 1;
                q.push_back(b);
            }
    return h;
}
// Seconds of map travel (no load factor) on the fewest-jumps path the
// routes take (next_hop), and the jumps on it.
inline double path_seconds(const StarMap& m, int from, int to, int* jumps = nullptr) {
    double t = 0;
    int n = 0;
    while (from != to) {
        const int nx = *m.next_hop(from, to);
        t += static_cast<double>(m.travel_ticks(from, nx)) / kTicksPerSecond;
        from = nx;
        ++n;
    }
    if (jumps)
        *jumps = n;
    return t;
}
// The field of `ore` nearest home by travel time, or -1.
inline int nearest_field(const StarMap& m, int ore, int from = kHomeSector) {
    int best = -1;
    double bt = 1e18;
    for (int s = 1; s < m.size(); ++s)
        if (m.at(s).field == kRawResources[ore]) {
            const double t = path_seconds(m, from, s);
            if (t < bt)
                bt = t, best = s;
        }
    return best;
}

// --- Stats and printing.
struct Stats {
    std::vector<double> v;
    void add(double x) { v.push_back(x); }
    bool empty() const { return v.empty(); }
    double pct(double p) {
        if (v.empty())
            return NAN;
        std::sort(v.begin(), v.end());
        const double i = p * static_cast<double>(v.size() - 1);
        const auto lo = static_cast<std::size_t>(std::floor(i));
        const auto hi = static_cast<std::size_t>(std::ceil(i));
        return v[lo] + (v[hi] - v[lo]) * (i - static_cast<double>(lo));
    }
    double median() { return pct(0.5); }
    double mean() const { return v.empty() ? NAN : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size()); }
    double min() { return pct(0); }
    double max() { return pct(1); }
};

inline std::string fmt(const char* f, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}
// Seconds as "1h23" / "12m05" / "45s".
inline std::string hms(double s) {
    if (!std::isfinite(s) || s < 0)
        return "-";
    const long t = std::lround(s);
    if (t >= 3600)
        return fmt("%ldh%02ld", t / 3600, (t % 3600) / 60);
    if (t >= 60)
        return fmt("%ldm%02ld", t / 60, t % 60);
    return fmt("%lds", t);
}
inline std::string num(double x, int prec = 0) {
    if (!std::isfinite(x))
        return "-";
    return fmt("%.*f", prec, x);
}

struct Table {
    std::vector<std::string> head;
    std::vector<std::vector<std::string>> rows;
    explicit Table(std::vector<std::string> h) : head(std::move(h)) {}
    void row(std::vector<std::string> r) { rows.push_back(std::move(r)); }
    void print() const {
        std::printf("|");
        for (const auto& h : head) std::printf(" %s |", h.c_str());
        std::printf("\n|");
        for (std::size_t i = 0; i < head.size(); ++i) std::printf("%s|", i == 0 ? "---" : "---:");
        std::printf("\n");
        for (const auto& r : rows) {
            std::printf("|");
            for (const auto& c : r) std::printf(" %s |", c.c_str());
            std::printf("\n");
        }
        std::printf("\n");
    }
};

inline std::string raw_str(const Raw& r, int prec = 0) {
    std::string s;
    for (int i = 0; i < R; ++i)
        if (r[i] > 0.0005) {
            if (!s.empty()) s += " ";
            s += fmt("%s %.*f", ore_short(i), prec, r[i]);
        }
    return s.empty() ? "-" : s;
}
inline std::string goods_str(const std::vector<ItemStack>& v) {
    std::string s;
    for (const ItemStack& g : v) {
        if (!s.empty()) s += ", ";
        s += fmt("%d %s", g.count, item_name(g.kind));
    }
    return s;
}

}  // namespace bal
