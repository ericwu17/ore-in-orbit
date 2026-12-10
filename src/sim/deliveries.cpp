// deliveries.cpp — the deliveries Home asks for (the acts' requisitions
// and the quota lines', see war.h), the tech table, and progress through
// them (see deliveries.h).
#include "sim/deliveries.h"

#include "sim/sector.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace {

using RawCost = std::array<double, kRawResourceCount>;

// What `count` of `kind` take of each raw resource, by kRawResources index.
RawCost raw_by_resource(ItemKind kind, double count) {
    RawCost cost{};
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

// The most of raw resource `r` (a kRawResources index) one quota may take:
// kQuotaMaxSectorShare of a fresh sector's, and, with `left` (what the map
// has left of each) known, kQuotaMaxLeftShare of that, or
// kQuotaLeastPoints' worth if that's more (so the last of an ore goes in a
// few quotas of a fair size, not ever smaller ones), as far as there is.
double most_for_a_quota(std::size_t r, const std::optional<Reserves>& left) {
    double most = kQuotaMaxSectorShare * kSectorReserves[r];
    if (left) {
        const double there = (*left)[r];
        most = std::min(most, std::max(kQuotaMaxLeftShare * there, std::min(there, kQuotaLeastPoints * kRawPerPoint)));
    }
    return most;
}

// The most of `kind` (in whole kQuotaLeastCounts) a quota may ask for
// beside goods taking `used` of each raw resource, within most_for_a_quota.
int most_count(ItemKind kind, const RawCost& used, const std::optional<Reserves>& left) {
    const RawCost per = raw_by_resource(kind, 1.0);
    double most = 1e9;
    for (std::size_t r = 0; r < per.size(); ++r)
        if (per[r] > 0.0)
            most = std::min(most, (most_for_a_quota(r, left) - used[r]) / per[r]);
    return std::max(0, static_cast<int>(std::floor(most / kQuotaLeastCount)) * kQuotaLeastCount);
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
// than kScarceQuotas quotas' worth of it left.
bool short_of(ItemKind kind, const std::optional<Reserves>& left) {
    if (!left)
        return false;
    const RawCost per = raw_by_resource(kind, 1.0);
    for (std::size_t r = 0; r < per.size(); ++r)
        if (per[r] > 0.0 && (*left)[r] < kScarceQuotas * kQuotaMaxSectorShare * kSectorReserves[r])
            return true;
    return false;
}

// Whether the map (`left`) has enough of what `kind` takes for a quota of
// it, and isn't short of it.
bool plenty_of(ItemKind kind, const std::optional<Reserves>& left) {
    return !short_of(kind, left) && most_count(kind, {}, left) >= kQuotaLeastCount;
}

// The goods of a quota aiming to pay `points`, of `main` (seven tenths of
// it, or all of it alone) and `side`, if any (the rest): each in whole
// kQuotaLeastCounts, at least one of them (or the side left out), none
// taking more than most_for_a_quota of any raw resource. A main good held
// short by that leaves more to its side.
std::vector<ItemStack> quota_goods(int points, ItemKind main, std::optional<ItemKind> side,
                                   const std::optional<Reserves>& left) {
    const double raw = points * kRawPerPoint;
    const auto count = [](ItemKind kind, double part) {
        const double per = std::max(1.0, raw_resources_in(kind, 1.0));
        return std::max(kQuotaLeastCount,
                        static_cast<int>(std::lround(part / per / kQuotaLeastCount)) * kQuotaLeastCount);
    };
    const int main_count =
        std::max(kQuotaLeastCount, std::min(count(main, side ? raw * 0.7 : raw), most_count(main, {}, left)));
    std::vector<ItemStack> wants = {{main, main_count}};
    if (side) {
        const double rest = raw - raw_resources_in(main, main_count);
        const int side_count =
            std::min(count(*side, rest), most_count(*side, raw_by_resource(main, main_count), left));
        if (rest >= raw_resources_in(*side, kQuotaLeastCount) / 2.0 && side_count >= kQuotaLeastCount)
            wants.push_back({*side, side_count});
    }
    // Rounded, it may pay a little over the most: never more.
    while (delivery_points(wants) > kQuotaMaxPoints && wants.front().count > kQuotaLeastCount)
        wants.front().count -= kQuotaLeastCount;
    return wants;
}

}  // namespace

const char* Delivery::brief() const {
    if (quota())
        return quota_lines()[static_cast<std::size_t>(line)].blurb;
    return war_acts()[static_cast<std::size_t>(act)].requisitions[static_cast<std::size_t>(req)].brief;
}

int quota_target_points(long long earned) {
    const double grown = kQuotaGrowth * std::sqrt(static_cast<double>(std::max(0LL, earned)));
    return std::min(kQuotaMaxPoints, kQuotaBasePoints + static_cast<int>(std::lround(grown)));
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

Progress::Progress() : line_goods_(quota_lines().size()), bought_(all_techs().size(), false) {
    post_due();
}

void Progress::post(Delivery delivery) {
    deliveries_.push_back(std::move(delivery));
    complete_.push_back(false);
    delivered_.push_back({});
}

void Progress::post_due() {
    if (const int a = act(); a < war_act_count() && act_requisitions(a).empty()) {
        const std::vector<Requisition>& reqs = war_acts()[static_cast<std::size_t>(a)].requisitions;
        for (std::size_t r = 0; r < reqs.size(); ++r)
            post({reqs[r].name, a, static_cast<int>(r), -1, 0, reqs[r].wants, delivery_points(reqs[r].wants)});
    }
    for (int line = 0; line < quota_line_count(); ++line)
        if (line_open(line) && !quota_current(line))
            post(make_quota(line, quotas_made(line) + 1));
}

Delivery Progress::make_quota(int line, int number) const {
    const std::vector<ItemKind> options = goods_options(line);
    assert(!options.empty() && "every quota line takes something made from the start");
    // The main good: the one picked for the line, if it can be made;
    // otherwise the most advanced the map has plenty of; otherwise (the map
    // short of every one) the one it has the most left of.
    std::optional<ItemKind> main;
    if (const std::optional<ItemKind> picked = line_goods_[static_cast<std::size_t>(line)];
        picked && std::find(options.begin(), options.end(), *picked) != options.end())
        main = picked;
    for (auto k = options.rbegin(); !main && k != options.rend(); ++k)
        if (plenty_of(*k, supply_))
            main = *k;
    if (!main)
        main = *std::max_element(options.begin(), options.end(), [&](ItemKind a, ItemKind b) {
            return pieces_left(a, supply_) < pieces_left(b, supply_);
        });
    // Beside it, the good before it in the line the map has plenty of, if
    // any (or, with none before it, the one after it).
    std::optional<ItemKind> side;
    const auto at = std::find(options.begin(), options.end(), *main);
    for (auto k = std::make_reverse_iterator(at); !side && k != options.rend(); ++k)
        if (plenty_of(*k, supply_))
            side = *k;
    for (auto k = at + 1; !side && k != options.end(); ++k)
        if (plenty_of(*k, supply_))
            side = *k;
    std::vector<ItemStack> wants = quota_goods(quota_target_points(earned_), *main, side, supply_);
    const int points = delivery_points(wants);
    std::string name = std::string(quota_lines()[static_cast<std::size_t>(line)].name) + " quota #" +
                       std::to_string(number);
    return {std::move(name), -1, 0, line, number, std::move(wants), points};
}

void Progress::finish(std::size_t d) {
    complete_[d] = true;
    points_ += deliveries_[d].points;
    earned_ += deliveries_[d].points;
    post_due();
}

bool Progress::open(std::size_t d) const {
    if (d >= complete_.size() || complete_[d])
        return false;
    const std::vector<ItemStack>& wants = deliveries_[d].wants;
    return std::all_of(wants.begin(), wants.end(), [&](const ItemStack& s) { return unlocked(s.kind); });
}

std::vector<std::size_t> Progress::open_deliveries() const {
    std::vector<std::size_t> found_now;
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        if (open(d))
            found_now.push_back(d);
    return found_now;
}

std::vector<std::size_t> Progress::waiting_deliveries() const {
    std::vector<std::size_t> waiting;
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        if (!complete_[d] && !open(d))
            waiting.push_back(d);
    return waiting;
}

std::size_t Progress::done_count() const {
    return static_cast<std::size_t>(std::count(complete_.begin(), complete_.end(), true));
}

int Progress::delivered(std::size_t d, ItemKind kind) const {
    return d < delivered_.size() ? delivered_[d][static_cast<std::size_t>(kind)] : 0;
}

int Progress::delivered_total(std::size_t d) const {
    int total = 0;
    for (const ItemStack& s : deliveries_[d].wants)
        total += delivered(d, s.kind);
    return total;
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

int Progress::act() const {
    int a = 0;
    while (a < war_act_count() && act_done(a))
        ++a;
    return a;
}

bool Progress::act_done(int a) const {
    const std::vector<std::size_t> reqs = act_requisitions(a);
    return !reqs.empty() && std::all_of(reqs.begin(), reqs.end(), [&](std::size_t d) { return complete_[d]; });
}

std::vector<std::size_t> Progress::act_requisitions(int a) const {
    std::vector<std::size_t> reqs;
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        if (!deliveries_[d].quota() && deliveries_[d].act == a)
            reqs.push_back(d);
    return reqs;
}

bool Progress::line_open(int line) const {
    const int after = quota_lines()[static_cast<std::size_t>(line)].opens_after;
    return after < 0 || act_done(after);
}

std::optional<std::size_t> Progress::quota_current(int line) const {
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        if (deliveries_[d].line == line && !complete_[d])
            return d;
    return std::nullopt;
}

int Progress::quotas_made(int line) const {
    int made = 0;
    for (std::size_t d = 0; d < deliveries_.size(); ++d)
        made += deliveries_[d].line == line && complete_[d] ? 1 : 0;
    return made;
}

std::vector<ItemKind> Progress::goods_options(int line) const {
    std::vector<ItemKind> options;
    for (const ItemKind k : quota_lines()[static_cast<std::size_t>(line)].goods)
        if (unlocked(k))
            options.push_back(k);
    return options;
}

std::optional<ItemKind> Progress::chosen_goods(int line) const {
    return line_goods_[static_cast<std::size_t>(line)];
}

bool Progress::choose_goods(int line, std::optional<ItemKind> kind) {
    if (line < 0 || line >= quota_line_count())
        return false;
    if (kind) {
        const std::vector<ItemKind> options = goods_options(line);
        if (std::find(options.begin(), options.end(), *kind) == options.end())
            return false;
    }
    line_goods_[static_cast<std::size_t>(line)] = kind;
    if (const std::optional<std::size_t> d = quota_current(line); d && delivered_total(*d) == 0)
        deliveries_[*d] = make_quota(line, deliveries_[*d].number);
    return true;
}

std::vector<ItemKind> Progress::next_goods(int line) const {
    Progress after = *this;
    int number = quotas_made(line) + 1;
    if (const std::optional<std::size_t> d = quota_current(line)) {
        after.complete_[*d] = true;
        after.earned_ += deliveries_[*d].points;
        number = deliveries_[*d].number + 1;
    }
    std::vector<ItemKind> kinds;
    for (const ItemStack& s : after.make_quota(line, number).wants)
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

void Progress::set_supply(const Reserves& left) {
    supply_ = left;
    // A quota the map can no longer fill (another took the last of an ore
    // it needs), with nothing delivered toward it yet, is made up again,
    // for goods the map has.
    for (int line = 0; line < quota_line_count(); ++line) {
        const std::optional<std::size_t> d = quota_current(line);
        if (!d || delivered_total(*d) > 0 || map_can_fill(*d))
            continue;
        Delivery again = make_quota(line, deliveries_[*d].number);
        if (again.wants == deliveries_[*d].wants)
            continue;
        std::swap(deliveries_[*d], again);
        if (!map_can_fill(*d))
            std::swap(deliveries_[*d], again);  // no better
    }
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
