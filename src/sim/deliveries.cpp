// deliveries.cpp — the delivery and tech tables, and progress through them
// (see deliveries.h).
#include "sim/deliveries.h"

#include "sim/rng.h"
#include "sim/sector.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace {

// One step of a finite chain: what its main good is picked from (each of
// the same tech tier, so a step never needs a lower tier than the one
// before it), and what goes with it (no higher tier).
struct ChainStep {
    std::vector<ItemKind> main;
    std::vector<ItemKind> side;
};

// A sector's line of goods. A chain with opening deliveries asks for its
// `steps` first; then, as a chain with none does from the start, standing
// orders picked from `items`, whatever of them the player can make by then.
struct ChainTheme {
    const char* role;
    bool endless;                         // standing orders from the start (no steps)
    std::vector<ItemKind> items;          // its standing orders' goods
    std::vector<ChainStep> steps;         // its opening deliveries: none, or kFiniteChainLength
    std::vector<const char*> nouns;       // to name its deliveries by
};

const std::vector<ChainTheme>& themes() {
    using enum ItemKind;
    // Five chains, one per sector, nearest home first, every one ordering
    // for good. The nearest, a shipyard, and the fuel depot ask for
    // standing orders from the start: the shipyard
    // iron and what's made from it (and iridium), the depot glass, copper
    // and what the refinery makes, so the two draw mostly on different
    // ores (the shipyard's steel takes some carbon, the depot's focus
    // crystals some iron). Never fuel cells,
    // which the fleet jumps on: a provider fed from the bridge would hand
    // over its jump fuel. The rest have
    // four opening deliveries each, the first of what a new ship can make
    // (plates, gears, circuits, glass; the furthest, the frontier outpost's,
    // steel, so it's out of sight till then), climbing from there (each
    // decodes a Signal log entry: see story.h). Then they ask for standing
    // orders too, of their own goods up to the top tiers: the electronics
    // works circuits to processors, the observatory glass, focus crystals,
    // advanced circuits and iridium, the frontier outpost steel, frames,
    // plastic and processors.
    static const std::vector<ChainTheme> table = {
        {"Shipyard", true, {IronPlate, Gear, Steel, StructuralFrame, IridiumPlate}, {},
         {"hull order", "keel contract", "dock requisition"}},
        {"Electronics works", false, {Circuit, AdvancedCircuit, Processor},
         {
             {{Circuit}, {CopperPlate, IronPlate}},
             {{Steel}, {Circuit, Glass}},
             {{AdvancedCircuit}, {Circuit, Plastic, Silicon}},
             {{Processor}, {AdvancedCircuit, Plastic}},
         },
         {"wiring order", "board contract", "component run"}},
        {"Fuel depot", true, {Glass, CopperPlate, Plastic, Silicon, FocusCrystal}, {},
         {"fuel run", "tanker contract", "reactor feed"}},
        {"Observatory", false, {Glass, FocusCrystal, AdvancedCircuit, IridiumPlate},
         {
             {{Glass}, {CopperPlate, IronPlate}},
             {{Steel, FocusCrystal}, {Glass, CopperPlate}},
             {{AdvancedCircuit}, {Glass, Silicon}},
             {{IridiumPlate}, {Glass, FocusCrystal, AdvancedCircuit}},
         },
         {"lens order", "mirror contract", "instrument run"}},
        {"Frontier outpost", false, {Steel, StructuralFrame, Plastic, Processor},
         {
             {{Steel}, {Circuit, Gear}},
             {{StructuralFrame}, {Steel, Circuit}},
             {{AdvancedCircuit}, {StructuralFrame, Plastic}},
             {{Processor}, {IridiumPlate, StructuralFrame}},
         },
         {"supply drop", "habitat contract", "outpost kit"}},
    };
    return table;
}

// The tech tier `kind` needs: 0 when unlocked from the start.
int item_tier(ItemKind kind) {
    const std::optional<std::size_t> t = tech_unlocking(kind);
    return t ? tech_tier(*t) : 0;
}

// A random number stream for step `step` of chain `chain`, from `seed`.
Rng step_rng(std::uint64_t seed, int chain, int step) {
    const std::uint64_t c = static_cast<unsigned>(chain);
    const std::uint64_t n = static_cast<unsigned>(step);
    Rng mix{seed ^ (c * 0x9E3779B97F4A7C15ull) ^ (n * 0xC2B2AE3D27D4EB4Full)};
    return Rng{mix.next()};
}

template <typename T>
const T& pick(Rng& rng, const std::vector<T>& from) {
    return from[static_cast<std::size_t>(rng.range(0, static_cast<int>(from.size()) - 1))];
}

// What `count` of `kind` take of each raw resource, by kRawResources index.
std::array<double, kRawResourceCount> raw_by_resource(ItemKind kind, double count) {
    std::array<double, kRawResourceCount> cost{};
    const auto add = [&](auto& self, ItemKind k, double n) -> void {
        if (const std::optional<int> r = raw_resource_index(k)) {
            cost[static_cast<std::size_t>(*r)] += n;
            return;
        }
        const Recipe* recipe = recipe_for(k);
        if (!recipe)
            return;
        const double runs = n / recipe->outputs.front().count;
        for (const ItemStack& in : recipe->inputs)
            self(self, in.kind, runs * in.count);
    };
    add(add, kind, count);
    return cost;
}

// Goods taking about `raw` raw resources: `main` the most of it (three
// fifths to three quarters), `side` (if any) the rest, each rounded to a
// whole five (at least five).
std::vector<ItemStack> goods(Rng& rng, double raw, ItemKind main, std::optional<ItemKind> side) {
    const double share = side ? 0.6 + 0.15 * static_cast<double>(rng.unit()) : 1.0;
    const auto count = [](ItemKind kind, double part) {
        const double per = std::max(1.0, raw_resources_in(kind, 1.0));
        return std::max(5, static_cast<int>(std::lround(part / per / 5.0)) * 5);
    };
    std::vector<ItemStack> wants = {{main, count(main, raw * share)}};
    if (side)
        wants.push_back({*side, count(*side, raw * (1.0 - share))});
    return wants;
}

// The most of raw resource `r` (a kRawResources index) one standing order
// may take: kEndlessMaxSectorShare of a fresh sector's, and, with `left`
// (what the map has left of each) known, kEndlessMaxLeftShare of that, or
// kEndlessLeastPoints' worth if that's more (so the last of an ore goes in
// a few orders of a fair size, not ever smaller ones), as far as there is.
double most_for_an_order(std::size_t r, const std::optional<Reserves>& left) {
    double most = kEndlessMaxSectorShare * kSectorReserves[r];
    if (left) {
        const double there = (*left)[r];
        most = std::min(most, std::max(kEndlessMaxLeftShare * there, std::min(there, kEndlessLeastPoints * kRawPerPoint)));
    }
    return most;
}

using RawCost = std::array<double, kRawResourceCount>;

// The fewest of a good an order asks for.
constexpr int kLeastCount = 5;

// The most of `kind` (in whole fives) an order may ask for beside goods
// taking `used` of each raw resource, within most_for_an_order.
int most_count(ItemKind kind, const RawCost& used, const std::optional<Reserves>& left) {
    const RawCost per = raw_by_resource(kind, 1.0);
    double most = 1e9;
    for (std::size_t r = 0; r < per.size(); ++r)
        if (per[r] > 0.0)
            most = std::min(most, (most_for_an_order(r, left) - used[r]) / per[r]);
    return std::max(0, static_cast<int>(std::floor(most / kLeastCount)) * kLeastCount);
}

// How many of `kind` the map (`left`) has the raw resources for, all told.
double pieces_left(ItemKind kind, const std::optional<Reserves>& left) {
    if (!left)
        return 1e18;
    const RawCost per = raw_by_resource(kind, 1.0);
    double most = 1e18;
    for (std::size_t r = 0; r < per.size(); ++r)
        if (per[r] > 0.0)
            most = std::min(most, (*left)[r] / per[r]);
    return most;
}

// Whether `kind` takes a raw resource the map (`left`) is short of: less
// than kScarceOrders standing orders' worth of it left.
bool short_of(ItemKind kind, const std::optional<Reserves>& left) {
    if (!left)
        return false;
    const RawCost per = raw_by_resource(kind, 1.0);
    for (std::size_t r = 0; r < per.size(); ++r)
        if (per[r] > 0.0 && (*left)[r] < kScarceOrders * kEndlessMaxSectorShare * kSectorReserves[r])
            return true;
    return false;
}

// Whether `a` is a more advanced good than `b`: a higher tier, or as high
// and more raw resources a piece.
bool more_advanced(ItemKind a, ItemKind b) {
    if (item_tier(a) != item_tier(b))
        return item_tier(a) > item_tier(b);
    return raw_resources_in(a, 1.0) > raw_resources_in(b, 1.0);
}

Delivery make_delivery(const ChainTheme& theme, Rng& rng, int chain, int step, std::vector<ItemStack> wants) {
    std::string name = item_name(wants.front().kind);
    const int opening = static_cast<int>(theme.steps.size());
    const bool standing = step >= opening;
    if (standing)  // named by its main good, so a standing order keeps its name
        name += std::string(" ") + theme.nouns[static_cast<std::size_t>(wants.front().kind) % theme.nouns.size()] +
                " #" + std::to_string(step - opening + 1);
    else
        name += std::string(" ") + pick(rng, theme.nouns);
    const int points = delivery_points(wants);
    return {std::move(name), chain, std::move(wants), points, standing};
}

// Step `step` of finite chain `chain`.
Delivery finite_delivery(std::uint64_t seed, int chain, int step) {
    const ChainTheme& theme = themes()[static_cast<std::size_t>(chain)];
    const ChainStep& at = theme.steps[static_cast<std::size_t>(step)];
    Rng rng = step_rng(seed, chain, step);
    const ItemKind main = pick(rng, at.main);
    std::vector<ItemKind> sides;
    for (const ItemKind k : at.side)
        if (k != main)
            sides.push_back(k);
    const std::optional<ItemKind> side = sides.empty() ? std::nullopt : std::optional(pick(rng, sides));
    const double raw = kFiniteStepPoints[static_cast<std::size_t>(step)] * kRawPerPoint;
    return make_delivery(theme, rng, chain, step, goods(rng, raw, main, side));
}

// What endless chain `chain` could ask for now, of what `unlocked` says
// can be made:
// - the goods not short on the map (`left`) that it has enough of for an
//   order, the most advanced first;
// - or, were every good short, those it has enough of for an order, the
//   one with the most left first;
// - or, were there none (the map run dry of all of them), every one, the
//   one with the most left first.
template <typename Unlocked>
std::vector<ItemKind> endless_choices(int chain, Unlocked unlocked, const std::optional<Reserves>& left) {
    std::vector<ItemKind> plenty;
    std::vector<ItemKind> short_too;
    std::vector<ItemKind> all;
    for (const ItemKind k : themes()[static_cast<std::size_t>(chain)].items) {
        if (!unlocked(k))
            continue;
        all.push_back(k);
        if (most_count(k, {}, left) >= kLeastCount)
            (short_of(k, left) ? short_too : plenty).push_back(k);
    }
    if (!plenty.empty()) {
        std::stable_sort(plenty.begin(), plenty.end(), more_advanced);
        return plenty;
    }
    std::vector<ItemKind>& can = short_too.empty() ? all : short_too;
    std::stable_sort(can.begin(), can.end(),
                     [&](ItemKind a, ItemKind b) { return pieces_left(a, left) > pieces_left(b, left); });
    return can;
}

// An order moving on to other goods must pay at least this share of what
// it would otherwise.
constexpr double kFullOrderShare = 0.75;

// Whether step `step` of an endless chain may move on to better goods
// (every kEndlessGoodsRun-th), rather than keeping the last order's.
bool fresh_goods_at(int step) {
    return step % kEndlessGoodsRun == 0;
}

// The goods of an order aiming to pay `points`, of `main` (three fifths to
// three quarters of it, by `share`, or all of it alone) and `side`, if
// any (the rest): each in whole fives, at least five (or the side left
// out), none taking more than most_for_an_order of any raw resource. A
// main good held short by that leaves more to its side.
std::vector<ItemStack> endless_goods(int points, double share, ItemKind main, std::optional<ItemKind> side,
                                     const std::optional<Reserves>& left) {
    const double raw = points * kRawPerPoint;
    const auto count = [](ItemKind kind, double part) {
        const double per = std::max(1.0, raw_resources_in(kind, 1.0));
        return std::max(kLeastCount, static_cast<int>(std::lround(part / per / kLeastCount)) * kLeastCount);
    };
    const int main_count =
        std::max(kLeastCount, std::min(count(main, side ? raw * share : raw), most_count(main, {}, left)));
    std::vector<ItemStack> wants = {{main, main_count}};
    if (side) {
        const double rest = raw - raw_resources_in(main, main_count);
        const int side_count =
            std::min(count(*side, rest), most_count(*side, raw_by_resource(main, main_count), left));
        if (rest >= raw_resources_in(*side, kLeastCount) / 2.0 && side_count >= kLeastCount)
            wants.push_back({*side, side_count});
    }
    // Rounded to fives, it may pay a little over the most: never more.
    while (delivery_points(wants) > kEndlessMaxPoints && wants.front().count > kLeastCount)
        wants.front().count -= kLeastCount;
    return wants;
}

// An order of endless chain `chain` at step `step`, of `main` and a good
// from `can` to go with it (`prefer`, if it's one, otherwise whichever
// lets it pay the most, drawn from `rng` among those about as good), aiming
// to pay `points`, fitted to the map's supply `left`; `known` is
// Delivery::known.
Delivery endless_order(int chain, int step, Rng& rng, int points, ItemKind main, std::optional<ItemKind> prefer,
                       const std::vector<ItemKind>& can, const std::optional<Reserves>& left, int known) {
    const double share = 0.6 + 0.15 * static_cast<double>(rng.unit());
    std::vector<ItemStack> wants;
    const auto in = [](const std::vector<ItemStack>& goods, ItemKind k) {
        return std::any_of(goods.begin(), goods.end(), [&](const ItemStack& s) { return s.kind == k; });
    };
    if (prefer && *prefer != main && std::find(can.begin(), can.end(), *prefer) != can.end()) {
        wants = endless_goods(points, share, main, prefer, left);
    } else {
        std::vector<std::vector<ItemStack>> tries;
        int best = 0;
        for (const ItemKind k : can)
            if (k != main) {
                tries.push_back(endless_goods(points, share, main, k, left));
                best = std::max(best, delivery_points(tries.back()));
            }
        std::vector<std::vector<ItemStack>> good;
        for (std::vector<ItemStack>& t : tries)
            if (delivery_points(t) * 10 >= best * 9)
                good.push_back(std::move(t));
        wants = good.empty() ? endless_goods(points, share, main, std::nullopt, left) : pick(rng, good);
    }
    // Two goods held short by their ores: a third (of other ores, the one
    // making up the most of the rest) to make the order up.
    if (wants.size() == 2 && delivery_points(wants) < points * kFullOrderShare) {
        RawCost used{};
        for (const ItemStack& s : wants) {
            const RawCost of = raw_by_resource(s.kind, s.count);
            for (std::size_t r = 0; r < used.size(); ++r)
                used[r] += of[r];
        }
        const double rest = points * kRawPerPoint - raw_resources_in(main, wants[0].count) -
                            raw_resources_in(wants[1].kind, wants[1].count);
        std::optional<ItemStack> third;
        for (const ItemKind k : can) {
            if (in(wants, k))
                continue;
            const double per = std::max(1.0, raw_resources_in(k, 1.0));
            const int n = std::min(static_cast<int>(std::floor(rest / per / kLeastCount)) * kLeastCount,
                                   most_count(k, used, left));
            if (n >= kLeastCount && (!third || raw_resources_in(k, n) > raw_resources_in(third->kind, third->count)))
                third = ItemStack{k, n};
        }
        if (third)
            wants.push_back(*third);
    }
    Delivery order = make_delivery(themes()[static_cast<std::size_t>(chain)], rng, chain, step, std::move(wants));
    order.known = known;
    return order;
}

// Step `step` of endless chain `chain`, from what `unlocked` says can be
// made (`known` of the chain's goods) and the map has (`left`), sized for
// `earned` points earned so far; `last` is the chain's order before it, if
// any. It keeps the last standing order's goods, but:
// - at a step that may move on (fresh_goods_at), once more goods can be
//   made than when those were picked, it moves on to a more advanced one
//   (with the last's main good beside it), if one can fill an order about
//   as big;
// - if the last's main good can't be asked for now (short on the map, or
//   too little left of it for an order of kEndlessLeastPoints), or there's
//   no last standing order, it picks afresh: of the goods that can
//   fill an order about as big as the best can, the first endless_choices
//   gives (or, with no last order, one of the first two), with one of the
//   last's goods beside it if it can.
template <typename Unlocked>
Delivery endless_delivery(std::uint64_t seed, int chain, int step, long long earned, Unlocked unlocked, int known,
                          const std::optional<Reserves>& left, const Delivery* last) {
    Rng rng = step_rng(seed, chain, step);
    std::vector<ItemKind> can = endless_choices(chain, unlocked, left);
    assert(!can.empty() && "an endless chain asks for something made from the start");
    const auto takes = [&](ItemKind k) { return std::find(can.begin(), can.end(), k) != can.end(); };
    const int points = endless_target_points(earned);
    std::optional<ItemKind> worn_out;  // the last's main good, if too little is left for an order of it
    if (last && last->standing && takes(last->wants.front().kind)) {
        const ItemKind main = last->wants.front().kind;
        const std::optional<ItemKind> side =
            last->wants.size() > 1 ? std::optional(last->wants[1].kind) : std::nullopt;
        Rng keep_rng = rng;
        Delivery keep = endless_order(chain, step, keep_rng, points, main, side, can, left, last->known);
        // Not kept once the map has too little left for an order of a fair
        // size of them (others may have more).
        if (keep.points < std::min<double>(points, kEndlessLeastPoints) - 1.0) {
            worn_out = main;
        } else {
            if (!fresh_goods_at(step) || known <= last->known)
                return keep;
            keep.known = known;
            for (const ItemKind k : can) {
                if (!more_advanced(k, main))
                    break;
                Rng up_rng = rng;
                Delivery up = endless_order(chain, step, up_rng, points, k, main, can, left, known);
                if (up.points >= std::min(keep.points, points) * kFullOrderShare)
                    return up;
            }
            return keep;
        }
    }
    // Afresh, of goods that can fill an order about as big as the best can.
    std::optional<ItemKind> prefer;
    if (last)
        for (const ItemStack& s : last->wants)
            if (!prefer && takes(s.kind) && s.kind != worn_out)
                prefer = s.kind;
    std::vector<ItemKind> full;
    int best = 0;
    std::vector<int> pays;
    for (const ItemKind k : can) {
        Rng try_rng = rng;
        pays.push_back(endless_order(chain, step, try_rng, points, k, prefer, can, left, known).points);
        best = std::max(best, pays.back());
    }
    for (std::size_t i = 0; i < can.size(); ++i)
        if (pays[i] >= best * kFullOrderShare)
            full.push_back(can[i]);
    const int choices = last ? 1 : static_cast<int>(std::min<std::size_t>(2, full.size()));
    const ItemKind main = full[static_cast<std::size_t>(rng.range(0, choices - 1))];
    return endless_order(chain, step, rng, points, main, prefer, can, left, known);
}

}  // namespace

bool chain_endless(int chain) {
    return themes()[static_cast<std::size_t>(chain)].endless;
}

int chain_opening(int chain) {
    return static_cast<int>(themes()[static_cast<std::size_t>(chain)].steps.size());
}

const char* chain_role(int chain) {
    return themes()[static_cast<std::size_t>(chain)].role;
}

std::vector<ItemKind> chain_items(int chain) {
    const ChainTheme& theme = themes()[static_cast<std::size_t>(chain)];
    std::vector<ItemKind> items = theme.items;
    for (const ChainStep& step : theme.steps)
        for (const std::vector<ItemKind>* list : {&step.main, &step.side})
            for (const ItemKind k : *list)
                if (std::find(items.begin(), items.end(), k) == items.end())
                    items.push_back(k);
    return items;
}

int endless_target_points(long long earned) {
    const double grown = kEndlessGrowth * std::sqrt(static_cast<double>(std::max(0LL, earned)));
    return std::min(kEndlessMaxPoints, kEndlessBasePoints + static_cast<int>(std::lround(grown)));
}

const std::vector<Tech>& all_techs() {
    using enum ItemKind;
    // A wide tree of cheap techs, so there's a choice at every step: four
    // to pick from at the start, each opening more. Travel needs none of
    // them: fuel cells and providers are there from the start. Steel and
    // refining lead on to most of the rest; the ships, fabricators and
    // combat techs branch off them, and join up again in the capstones.
    static const std::vector<Tech> techs = {
        // Tier 1: from the start.
        {"Steelworks", 8, {}, {Steel}, "Steel, in a solar furnace: the way to bigger deliveries"},
        {"Sorting", 5, {}, {FilterSorter, ReverseSorter, Router}, "Split and merge belts"},
        {"Unloading", 5, {}, {Unloader, BeltTunnel},
         "Pull items out of the bridge and other buildings, and tunnel belts under others"},
        {"Optics", 8, {}, {FocusCrystal}, "Focus crystals: the burst laser's ammunition, and wanted by some deliveries"},
        // Tier 2.
        {"Refining", 15, {"Steelworks"}, {Refinery, Plastic, Silicon}, "The refinery, for plastic and silicon"},
        {"Structures", 12, {"Steelworks"}, {StructuralFrame}, "Structural frames, from steel and gears"},
        {"Logistics", 12, {"Steelworks", "Sorting"}, {ExpressBelt, CargoPod},
         "Express belts, twice as fast; cargo pods, to send cargo between ships"},
        // Tier 3.
        {"Microelectronics", 20, {"Refining"}, {AdvancedCircuit}, "Advanced circuits, for nearly all that follows"},
        // Tier 4.
        {"Shipwright", 30, {"Structures", "Microelectronics", "Logistics"}, {ShipStarterPack},
         "Ship starter packs, to build a second ship, and the Hauler"},
        {"Fabrication", 25, {"Structures", "Microelectronics"}, {FabricatorMk2}, "The Fabricator Mk2: faster assembly"},
        {"Tractor beams", 15, {"Structures", "Microelectronics"}, {TractorArray},
         "The tractor array: a faster collector, for every resource"},
        {"Requesters", 20, {"Logistics", "Microelectronics"}, {Requester},
         "Requesters, to pull items from providers on other ships"},
        {"Shielding", 25, {"Structures", "Microelectronics"}, {ShieldProjector}, "Shield projectors, for fights"},
        // Tier 5: iridium (which only tractor arrays gather), the Frigate,
        // and what they lead to.
        {"Iridium refining", 15, {"Tractor beams"}, {IridiumPlate}, "Iridium plates, from the ore tractor arrays gather"},
        {"Frigate hull", 35, {"Shipwright", "Shielding"}, {}, "The Frigate, a bigger warship"},
        // Tier 6.
        {"Processors", 25, {"Microelectronics", "Iridium refining"}, {Processor},
         "Processors, for the last deliveries"},
        // Tier 7: the capstones.
        {"Starforge", 50, {"Fabrication", "Processors"}, {FabricatorMk3}, "The Fabricator Mk3: the fastest assembly"},
        {"Carrier hull", 50, {"Frigate hull", "Processors"}, {}, "The Carrier, the biggest ship"},
    };
    return techs;
}

namespace {

template <typename T>
std::size_t index_by_name(const std::vector<T>& table, std::string_view name) {
    for (std::size_t i = 0; i < table.size(); ++i)
        if (table[i].name == name)
            return i;
    assert(false && "nothing by that name");
    return table.size();
}

}  // namespace

std::size_t tech_index(std::string_view name) {
    return index_by_name(all_techs(), name);
}

double raw_resources_in(ItemKind kind, double count) {
    if (item_category(kind) == ItemCategory::RawResource)
        return count;
    const Recipe* recipe = recipe_for(kind);
    if (!recipe)
        return 0.0;
    const double runs = count / recipe->outputs.front().count;
    double total = 0.0;
    for (const ItemStack& in : recipe->inputs)
        total += raw_resources_in(in.kind, runs * in.count);
    return total;
}

int delivery_points(const std::vector<ItemStack>& wants) {
    double raw = 0.0;
    for (const ItemStack& s : wants)
        raw += raw_resources_in(s.kind, s.count);
    return std::max(1, static_cast<int>(std::lround(raw / kRawPerPoint)));
}

std::vector<std::size_t> tech_prerequisites(std::size_t t) {
    std::vector<std::size_t> before;
    for (const std::string_view name : all_techs()[t].after)
        before.push_back(tech_index(name));
    return before;
}

std::optional<ItemKind> weapon_unlocking(ItemKind kind) {
    using enum ItemKind;
    switch (kind) {
    case Missile: return MissileLauncher;
    case IonCell: return IonBlaster;
    case FlakShell: return FlakCannon;
    case IridiumLens: return BeamEmitter;
    default: return std::nullopt;
    }
}

int tech_tier(std::size_t t) {
    int tier = 1;
    for (const std::size_t p : tech_prerequisites(t))
        tier = std::max(tier, tech_tier(p) + 1);
    return tier;
}

std::optional<std::size_t> tech_unlocking(ItemKind kind) {
    const std::vector<Tech>& techs = all_techs();
    for (std::size_t i = 0; i < techs.size(); ++i) {
        const std::vector<ItemKind>& unlocks = techs[i].unlocks;
        if (std::find(unlocks.begin(), unlocks.end(), kind) != unlocks.end())
            return i;
    }
    return std::nullopt;
}

const ResearchLine& research_line(Research r) {
    static const std::array<ResearchLine, kResearchCount> lines = {{
        {"Mining yield", "Tractor beams", 40, "Collectors and tractor arrays gather faster"},
        {"Assembly", "Fabrication", 40, "Furnaces, fabricators and refineries craft faster"},
        {"Gunnery", "Shielding", 40, "The fleet's weapons do more damage"},
    }};
    return lines[static_cast<std::size_t>(r)];
}

int research_cost(Research r, int level) {
    const double cost = research_line(r).base_cost * std::pow(kResearchCostGrowth, std::max(0, level - 1));
    return static_cast<int>(std::lround(std::min(cost, 1e9)));
}

std::optional<Research> research_from_name(std::string_view name) {
    for (int i = 0; i < kResearchCount; ++i)
        if (research_line(static_cast<Research>(i)).name == name)
            return static_cast<Research>(i);
    return std::nullopt;
}

bool Progress::research_open(Research r) const {
    return bought(tech_index(research_line(r).after)) && research_level(r) < kResearchMaxLevel;
}

bool Progress::can_research(Research r) const {
    return research_open(r) && points_ >= next_research_cost(r);
}

bool Progress::research(Research r) {
    if (!can_research(r))
        return false;
    points_ -= next_research_cost(r);
    ++research_[static_cast<std::size_t>(r)];
    return true;
}

void Progress::set_research_level(Research r, int level) {
    research_[static_cast<std::size_t>(r)] = std::clamp(level, 0, kResearchMaxLevel);
}

Progress::Progress(std::uint64_t seed) : bought_(all_techs().size(), false) {
    make_up_deliveries(seed);
}

void Progress::make_up_deliveries(std::uint64_t seed) {
    seed_ = seed;
    deliveries_.clear();
    complete_.clear();
    delivered_.clear();
    for (int chain = 0; chain < kDeliveryChains; ++chain)
        for (int step = 0; step < chain_opening(chain); ++step) {
            deliveries_.push_back(finite_delivery(seed_, chain, step));
            complete_.push_back(false);
            delivered_.push_back({});
        }
    extend_endless();
}

void Progress::extend_endless() {
    for (int chain = 0; chain < kDeliveryChains; ++chain) {
        if (chain_current(chain))
            continue;  // one to make yet (an opening delivery, or a standing order)
        deliveries_.push_back(next_order(chain));
        complete_.push_back(false);
        delivered_.push_back({});
    }
}

Delivery Progress::next_order(int chain) const {
    return order_at(chain, chain_deliveries(chain).size());
}

Delivery Progress::order_at(int chain, std::size_t step) const {
    const std::vector<std::size_t> before = chain_deliveries(chain);
    const Delivery* last = step == 0 ? nullptr : &deliveries_[before[step - 1]];
    return endless_delivery(seed_, chain, static_cast<int>(step), earned_,
                            [this](ItemKind k) { return unlocked(k); }, goods_known(chain), supply_, last);
}

void Progress::set_supply(const Reserves& left) {
    supply_ = left;
    // A standing order the map can no longer fill (the other chain took
    // the last of an ore it shares), with nothing delivered toward it yet,
    // is made up again, for goods the map has.
    for (int chain = 0; chain < kDeliveryChains; ++chain) {
        const std::optional<std::size_t> d = chain_current(chain);
        if (!d || !deliveries_[*d].standing || delivered_total(*d) > 0 || map_can_fill(*d))
            continue;
        const std::vector<std::size_t> in_chain = chain_deliveries(chain);
        if (in_chain.back() != *d)
            continue;
        Delivery again = order_at(chain, in_chain.size() - 1);
        if (again.wants == deliveries_[*d].wants)
            continue;
        std::swap(deliveries_[*d], again);
        if (!map_can_fill(*d))
            std::swap(deliveries_[*d], again);  // no better
    }
}

std::optional<std::vector<ItemKind>> Progress::next_goods(int chain) const {
    const std::optional<std::size_t> d = chain_current(chain);
    if (!d || (!chain_endless(chain) && !deliveries_[*d].standing))
        return std::nullopt;  // an opening delivery's chain: no standing order yet
    // An older save's order with more of its own after it: the next of them.
    const std::vector<std::size_t> in_chain = chain_deliveries(chain);
    if (in_chain.back() != *d) {
        const std::size_t next = *std::upper_bound(in_chain.begin(), in_chain.end(), *d);
        std::vector<ItemKind> kinds;
        for (const ItemStack& s : deliveries_[next].wants)
            kinds.push_back(s.kind);
        return kinds;
    }
    if (!deliveries_[*d].standing)
        return std::nullopt;
    // As if the order now were made (its points earned).
    Progress after = *this;
    after.complete_[*d] = true;
    after.earned_ += deliveries_[*d].points;
    std::vector<ItemKind> kinds;
    for (const ItemStack& s : after.next_order(chain).wants)
        kinds.push_back(s.kind);
    return kinds;
}

bool Progress::short_on_map(ItemKind kind) const {
    return short_of(kind, supply_);
}

bool Progress::map_can_fill(std::size_t d) const {
    if (!supply_)
        return true;
    RawCost need{};
    for (const ItemStack& s : deliveries_[d].wants) {
        const RawCost of = raw_by_resource(s.kind, std::max(0, s.count - delivered(d, s.kind)));
        for (std::size_t r = 0; r < need.size(); ++r)
            need[r] += of[r];
    }
    for (std::size_t r = 0; r < need.size(); ++r)
        if (need[r] > (*supply_)[r])
            return false;
    return true;
}

int Progress::goods_known(int chain) const {
    const std::vector<ItemKind>& items = themes()[static_cast<std::size_t>(chain)].items;
    return static_cast<int>(std::count_if(items.begin(), items.end(), [this](ItemKind k) { return unlocked(k); }));
}

std::vector<Delivery> Progress::order_options(int chain) const {
    const std::optional<std::size_t> d = chain_current(chain);
    if (!d || !deliveries_[*d].standing)
        return {};
    const Delivery& now = deliveries_[*d];
    const std::vector<std::size_t> in_chain = chain_deliveries(chain);
    const int step = static_cast<int>(std::find(in_chain.begin(), in_chain.end(), *d) - in_chain.begin());
    const std::vector<ItemKind> can = endless_choices(chain, [this](ItemKind k) { return unlocked(k); }, supply_);
    const auto takes = [&](ItemKind k) { return std::find(can.begin(), can.end(), k) != can.end(); };
    // Aiming at what a new order would pay, not this one (which may have
    // been cut short, or changed to goods that pay less).
    const int points = endless_target_points(earned_);
    const int known = goods_known(chain);
    // Each a set of goods once (main and side either way round).
    const auto kinds_of = [](const Delivery& order) {
        std::vector<ItemKind> kinds;
        for (const ItemStack& s : order.wants)
            kinds.push_back(s.kind);
        std::sort(kinds.begin(), kinds.end());
        return kinds;
    };
    std::vector<std::vector<ItemKind>> seen = {kinds_of(now)};
    std::vector<Delivery> options;
    const auto offer = [&](Delivery order) {
        const std::vector<ItemKind> kinds = kinds_of(order);
        if (std::find(seen.begin(), seen.end(), kinds) != seen.end())
            return;
        seen.push_back(kinds);
        options.push_back(std::move(order));
    };
    // The goods of the order before, as they were (a line built for them
    // can go back to them).
    if (step > 0) {
        const Delivery& before = deliveries_[in_chain[static_cast<std::size_t>(step - 1)]];
        const ItemKind main = before.wants.front().kind;
        if (before.standing && takes(main)) {
            Rng rng = step_rng(seed_ ^ 0x5851F42D4C957F2Dull, chain, step);
            const std::optional<ItemKind> side =
                before.wants.size() > 1 ? std::optional(before.wants[1].kind) : std::nullopt;
            offer(endless_order(chain, step, rng, points, main, side, can, supply_, known));
        }
    }
    // Then each other main good, with this order's main good beside it
    // (so what's delivered of that is kept) where it can be.
    for (const ItemKind main : can) {
        if (main == now.wants.front().kind)
            continue;
        // Its own draw, the same each time it's offered.
        Rng rng = step_rng(seed_ ^ (static_cast<std::uint64_t>(main) + 1) * 0xA24BAED4963EE407ull, chain, step);
        offer(endless_order(chain, step, rng, points, main, now.wants.front().kind, can, supply_, known));
    }
    return options;
}

bool Progress::can_change_order(int chain) const {
    return !order_options(chain).empty();
}

bool Progress::change_order(int chain, std::size_t option) {
    const std::vector<Delivery> options = order_options(chain);
    if (option >= options.size())
        return false;
    const std::size_t d = *chain_current(chain);
    // What was delivered of goods the new order wants too is kept.
    const std::array<int, kItemKindCount> was = delivered_[d];
    deliveries_[d] = options[option];
    delivered_[d] = {};
    for (const ItemStack& s : deliveries_[d].wants)
        delivered_[d][static_cast<std::size_t>(s.kind)] = std::min(was[static_cast<std::size_t>(s.kind)], s.count - 1);
    return true;
}

int Progress::kept_on_change(int chain, std::size_t option) const {
    const std::vector<Delivery> options = order_options(chain);
    if (option >= options.size())
        return 0;
    const std::size_t d = *chain_current(chain);
    int kept = 0;
    for (const ItemStack& s : options[option].wants)
        kept += std::min(delivered(d, s.kind), s.count - 1);
    return kept;
}

int Progress::delivered_total(std::size_t d) const {
    int total = 0;
    for (const ItemStack& s : deliveries_[d].wants)
        total += delivered(d, s.kind);
    return total;
}

void Progress::finish(std::size_t d) {
    complete_[d] = true;
    points_ += deliveries_[d].points;
    earned_ += deliveries_[d].points;
    extend_endless();
}

std::vector<std::size_t> Progress::chain_deliveries(int chain) const {
    std::vector<std::size_t> in_chain;
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        if (deliveries_[d].chain == chain)
            in_chain.push_back(d);
    return in_chain;
}

std::optional<std::size_t> Progress::delivery_before(std::size_t d) const {
    std::optional<std::size_t> before;
    for (std::size_t e = 0; e < d; ++e)
        if (deliveries_[e].chain == deliveries_[d].chain)
            before = e;
    return before;
}

bool Progress::open(std::size_t d) const {
    if (d >= complete_.size() || complete_[d])
        return false;
    if (const std::optional<std::size_t> before = delivery_before(d); before && !complete_[*before])
        return false;
    const std::vector<ItemStack>& wants = deliveries_[d].wants;
    return std::all_of(wants.begin(), wants.end(), [&](const ItemStack& s) { return unlocked(s.kind); });
}

std::vector<std::size_t> Progress::open_deliveries() const {
    std::vector<std::size_t> open_now;
    for (std::size_t d = 0; d < complete_.size(); ++d)
        if (open(d))
            open_now.push_back(d);
    return open_now;
}

std::optional<std::size_t> Progress::chain_current(int chain) const {
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        if (deliveries_[d].chain == chain && !complete_[d])
            return d;
    return std::nullopt;
}

std::size_t Progress::done_count() const {
    return static_cast<std::size_t>(std::count(complete_.begin(), complete_.end(), true));
}

int Progress::delivered(std::size_t d, ItemKind kind) const {
    return d < delivered_.size() ? delivered_[d][static_cast<std::size_t>(kind)] : 0;
}

int Progress::wanted(std::size_t d, ItemKind kind) const {
    if (!open(d))
        return 0;
    for (const ItemStack& s : deliveries_[d].wants)
        if (s.kind == kind)
            return std::max(0, s.count - delivered(d, kind));
    return 0;
}

bool Progress::deliver(std::size_t d, ItemKind kind, int count) {
    const int take = std::min(count, wanted(d, kind));
    if (take <= 0)
        return false;
    delivered_[d][static_cast<std::size_t>(kind)] += take;
    const std::vector<ItemStack>& wants = deliveries_[d].wants;
    const bool all_in = std::all_of(wants.begin(), wants.end(), [&](const ItemStack& s) {
        return delivered(d, s.kind) >= s.count;
    });
    if (!all_in)
        return false;
    finish(d);
    return true;
}

bool Progress::complete(std::size_t d) {
    if (!open(d))
        return false;
    for (const ItemStack& s : deliveries_[d].wants)
        delivered_[d][static_cast<std::size_t>(s.kind)] = s.count;
    finish(d);
    return true;
}

std::vector<std::size_t> Progress::deliveries_opened_by(std::size_t t) const {
    std::vector<std::size_t> opened;
    for (std::size_t d = 0; d < deliveries_.size(); ++d) {
        if (complete_[d])
            continue;
        for (const ItemStack& want : deliveries_[d].wants)
            if (tech_unlocking(want.kind) == t) {
                opened.push_back(d);
                break;
            }
    }
    return opened;
}

bool Progress::for_sale(std::size_t t) const {
    if (t >= bought_.size() || bought_[t])
        return false;
    const std::vector<std::size_t> before = tech_prerequisites(t);
    return std::all_of(before.begin(), before.end(), [&](std::size_t p) { return bought_[p]; });
}

bool Progress::can_buy(std::size_t t) const {
    return for_sale(t) && points_ >= all_techs()[t].cost;
}

bool Progress::buy(std::size_t t) {
    if (!can_buy(t))
        return false;
    points_ -= all_techs()[t].cost;
    bought_[t] = true;
    return true;
}

bool Progress::grant(std::size_t t) {
    if (!for_sale(t))
        return false;
    bought_[t] = true;
    return true;
}

std::size_t Progress::bought_count() const {
    return static_cast<std::size_t>(std::count(bought_.begin(), bought_.end(), true));
}

bool Progress::has_found(ItemKind weapon) const {
    return std::find(found.begin(), found.end(), weapon) != found.end();
}

bool Progress::add_found(ItemKind weapon) {
    if (!is_weapon(weapon) || has_found(weapon))
        return false;
    found.push_back(weapon);
    return true;
}

bool Progress::unlocked(ItemKind kind) const {
    if (is_weapon(kind))
        return has_found(kind);
    if (const std::optional<ItemKind> weapon = weapon_unlocking(kind))
        return has_found(*weapon);
    const std::optional<std::size_t> at = tech_unlocking(kind);
    return !at || bought(*at);
}
