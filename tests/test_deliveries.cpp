// test_deliveries.cpp — headless tests for the deliveries and the techs
// their points buy: the war effort's acts (written out by hand, each asking
// for what its techs make possible, more than the one before), their
// requisitions all posted at once and the next act once every one is made;
// the quota lines (one quota at a time per open line, growing with the
// points earned all game, moving on to better goods as techs come, or kept
// to the goods the player picks, and fitted to what the map has left); the
// tech table; the economy (a greedy player makes every act and buys every
// tech); progress (open deliveries, paying out, the shop); providers making
// them at home (and nowhere else); the safe sectors around home; and travel
// from the very start: fuel cells from a fabricator, and providers.
#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/war.h"
#include "sim/world.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <set>
#include <string>

namespace {

// Whether `kind` is something to deliver: no building, weapon or fuel cell
// (the fleet's jump fuel), and made by a recipe.
bool deliverable(ItemKind kind) {
    return item_category(kind) != ItemCategory::Placeable && !is_weapon(kind) && kind != ItemKind::FuelCell &&
           recipe_for(kind);
}

// The war's tables: every act titled, briefed and reported, with two or
// three requisitions, each named (uniquely), briefed and asking for a few
// distinct goods in whole fives (or tens); every quota line named, with a
// few goods, some made from the start, and opening from the start or after
// an act. And the tech table: a wide tree of cheap techs.
void test_tables() {
    std::set<std::string> names;
    for (const WarAct& act : war_acts()) {
        assert(act.name && *act.name && act.briefing && *act.briefing && act.report && *act.report);
        assert(act.requisitions.size() >= 2 && act.requisitions.size() <= 3);
        for (const Requisition& r : act.requisitions) {
            assert(r.name && *r.name && r.brief && *r.brief && names.insert(r.name).second);
            assert(r.wants.size() >= 2 && r.wants.size() <= 3);
            for (const ItemStack& s : r.wants) {
                assert(deliverable(s.kind) && s.count > 0 && s.count % 5 == 0);
                assert(std::count_if(r.wants.begin(), r.wants.end(), [&](const ItemStack& o) { return o.kind == s.kind; }) == 1);
            }
        }
    }
    assert(war_act_count() >= 5 && war_dispatch_count() == 2 * war_act_count());
    for (const QuotaLine& line : quota_lines()) {
        assert(line.name && *line.name && line.blurb && *line.blurb);
        assert(line.goods.size() >= 3);
        assert(line.opens_after >= -1 && line.opens_after < war_act_count());
        for (const ItemKind kind : line.goods)
            assert(deliverable(kind));
        assert(std::any_of(line.goods.begin(), line.goods.end(),
                           [](ItemKind k) { return !tech_unlocking(k) && !weapon_unlocking(k); }));
    }
    assert(quota_line_count() >= 2 && quota_lines()[0].opens_after == -1 && quota_lines()[1].opens_after == -1);

    const std::vector<Tech>& techs = all_techs();
    assert(techs.size() >= 4);
    std::array<int, kItemKindCount> unlocked_by{};
    std::size_t roots = 0;
    for (std::size_t t = 0; t < techs.size(); ++t) {
        const Tech& tech = techs[t];
        // Each unlocks something: recipes, or a ship layout. Cheap, and
        // says what it's for.
        const bool unlocks_layout = std::any_of(all_layouts().begin(), all_layouts().end(),
                                                [&](const ShipLayout& l) { return l.tech == t; });
        assert(tech.cost > 0 && tech.cost <= 50 && (!tech.unlocks.empty() || unlocks_layout));
        assert(tech.blurb && *tech.blurb);
        assert(tech_tier(t) >= 1);
        for (const std::size_t before : tech_prerequisites(t))
            assert(tech_tier(before) < tech_tier(t));
        assert(tech_index(tech.name) == t);
        // Each item is unlocked once, and only items with a recipe.
        for (const ItemKind kind : tech.unlocks) {
            assert(recipe_for(kind) && !weapon_unlocking(kind));
            assert(++unlocked_by[static_cast<std::size_t>(kind)] == 1);
            assert(tech_unlocking(kind) == t);
        }
        // Each comes after techs listed before it.
        for (const std::size_t before : tech_prerequisites(t))
            assert(before < t);
        roots += tech_prerequisites(t).empty() ? 1u : 0u;
    }
    // A wide tree: several to choose from at the start, several tiers with
    // three or more side by side, and more than twice as many techs as
    // tiers.
    assert(roots >= 3);
    std::array<int, 16> per_tier{};
    int deepest = 0;
    for (std::size_t t = 0; t < techs.size(); ++t) {
        ++per_tier[static_cast<std::size_t>(tech_tier(t))];
        deepest = std::max(deepest, tech_tier(t));
    }
    assert(std::count_if(per_tier.begin(), per_tier.end(), [](int n) { return n >= 3; }) >= 2);
    assert(static_cast<int>(techs.size()) > 2 * deepest);
    // What a new ship makes, and travel, need no tech.
    for (const ItemKind kind : {ItemKind::TransportBelt, ItemKind::AsteroidCollector, ItemKind::SolarFurnace,
                                ItemKind::FabricatorMk1, ItemKind::IronPlate, ItemKind::CopperPlate, ItemKind::Gear,
                                ItemKind::Circuit, ItemKind::Glass, ItemKind::FuelCell, ItemKind::Provider})
        assert(!tech_unlocking(kind));
    // Branches: two techs come after the same one, for the player to pick
    // between.
    bool branches = false;
    for (std::size_t a = 0; a < techs.size(); ++a)
        for (std::size_t b = a + 1; b < techs.size(); ++b)
            branches = branches || (!tech_prerequisites(a).empty() && tech_prerequisites(a) == tech_prerequisites(b));
    assert(branches);
    // Every bigger ship layout comes with a tech.
    for (const ShipLayout& layout : all_layouts())
        assert(&layout == &starter_layout() ? !layout.tech : layout.tech && *layout.tech < techs.size());
}

// Tech `t` and every tech it comes after (theirs too), into `into`.
void with_prerequisites(std::size_t t, std::set<std::size_t>& into) {
    if (!into.insert(t).second)
        return;
    for (const std::size_t p : tech_prerequisites(t))
        with_prerequisites(p, into);
}

// The highest tech tier anything `wants` needs (0: none).
int tier_needed(const std::vector<ItemStack>& wants) {
    int tier = 0;
    for (const ItemStack& s : wants)
        if (const std::optional<std::size_t> t = tech_unlocking(s.kind))
            tier = std::max(tier, tech_tier(*t));
    return tier;
}

// What `wants` needs before it can be made: the techs unlocking its goods,
// with every tech they come after.
std::set<std::size_t> techs_for(const std::vector<ItemStack>& wants) {
    std::set<std::size_t> needed;
    for (const ItemStack& s : wants)
        if (const std::optional<std::size_t> t = tech_unlocking(s.kind))
            with_prerequisites(*t, needed);
    return needed;
}

// Whether `kind` can be had with only what's unlocked by the techs in
// `bought`: in a new game's inventory (which breaks the cycles: collectors
// are made from plates smelted from what they gather), gathered by an
// unlocked collector, or made by an unlocked recipe (run by hand or by an
// unlocked machine) from such items.
bool reachable(ItemKind kind, const std::set<std::size_t>& bought, int depth = 0) {
    assert(depth < 32);
    static const Ship start = Ship::new_game();
    if (start.inventory().count(kind) > 0)
        return true;
    auto unlocked = [&](ItemKind k) {
        const std::optional<std::size_t> at = tech_unlocking(k);
        return !at || bought.contains(*at);
    };
    if (item_category(kind) == ItemCategory::RawResource) {
        for (const ItemKind collector : {ItemKind::AsteroidCollector, ItemKind::TractorArray}) {
            const std::vector<ItemKind>& targets = collector_spec(collector).targets;
            if (unlocked(collector) && reachable(collector, bought, depth + 1) &&
                std::find(targets.begin(), targets.end(), kind) != targets.end())
                return true;
        }
        return false;
    }
    const Recipe* r = recipe_for(kind);
    if (!r || !unlocked(kind))
        return false;
    bool runnable = r->hand_craftable;
    for (int i = 0; i < kItemKindCount && !runnable; ++i) {
        const ItemKind machine = static_cast<ItemKind>(i);
        runnable = machine_crafts(machine, r->category) && unlocked(machine) && reachable(machine, bought, depth + 1);
    }
    if (!runnable)
        return false;
    for (const ItemStack& s : r->inputs)
        if (!reachable(s.kind, bought, depth + 1))
            return false;
    return true;
}

// Every requisition asks only for what the techs it needs make possible,
// so the game can't get stuck whichever is bought first; every quota
// line's goods likewise; everything each tech unlocks can be made once it
// (and those it comes after) are bought; and everything is reachable once
// they all are.
void test_no_dead_ends() {
    for (const WarAct& act : war_acts())
        for (const Requisition& r : act.requisitions)
            for (const ItemStack& s : r.wants) {
                if (!reachable(s.kind, techs_for(r.wants)))
                    std::printf("%s can't get %s\n", r.name, item_name(s.kind));
                assert(reachable(s.kind, techs_for(r.wants)));
            }
    for (const QuotaLine& line : quota_lines())
        for (const ItemKind kind : line.goods)
            if (!weapon_unlocking(kind))
                assert(reachable(kind, techs_for({{kind, 1}})));
    for (std::size_t t = 0; t < all_techs().size(); ++t) {
        std::set<std::size_t> bought;
        with_prerequisites(t, bought);
        for (const ItemKind kind : all_techs()[t].unlocks) {
            if (!reachable(kind, bought))
                std::printf("%s unlocks %s, which can't be made yet\n", all_techs()[t].name, item_name(kind));
            assert(reachable(kind, bought));
        }
    }
    std::set<std::size_t> all;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        all.insert(t);
    for (int i = 0; i < kItemKindCount; ++i) {
        const ItemKind kind = static_cast<ItemKind>(i);
        if (is_layout_part(kind) || is_weapon(kind) || weapon_unlocking(kind))
            continue;  // comes with a ship's layout, or is found (or comes with what is), never made
        if (!reachable(kind, all))
            std::printf("unreachable: %s\n", item_name(kind));
        assert(reachable(kind, all));
    }
}

// What `count` of `kind` take in raw resources, by kRawResources index.
std::array<double, kRawResourceCount> raw_cost(ItemKind kind, double count) {
    std::array<double, kRawResourceCount> cost{};
    if (const std::optional<int> r = raw_resource_index(kind)) {
        cost[static_cast<std::size_t>(*r)] = count;
        return cost;
    }
    const Recipe* recipe = recipe_for(kind);
    assert(recipe);
    const double runs = count / recipe->outputs.front().count;
    for (const ItemStack& in : recipe->inputs) {
        const std::array<double, kRawResourceCount> part = raw_cost(in.kind, runs * in.count);
        for (std::size_t i = 0; i < cost.size(); ++i)
            cost[i] += part[i];
    }
    return cost;
}

// Everything `wants` asks for, in raw resources, all kinds together.
double raw_total(const std::vector<ItemStack>& wants) {
    double total = 0.0;
    for (const ItemStack& s : wants)
        for (const double part : raw_cost(s.kind, s.count))
            total += part;
    return total;
}

// What `wants` takes of each raw resource, by kRawResources index.
std::array<double, kRawResourceCount> raw_of(const std::vector<ItemStack>& wants) {
    std::array<double, kRawResourceCount> cost{};
    for (const ItemStack& s : wants) {
        const std::array<double, kRawResourceCount> part = raw_cost(s.kind, s.count);
        for (std::size_t r = 0; r < cost.size(); ++r)
            cost[r] += part[r];
    }
    return cost;
}

// The acts grow, in a balanced way: each requisition pays what its goods
// take, and could be paid for twice over by a fresh sector's reserves of
// every kind it needs; each act pays more a requisition than the one
// before, but not three times as much (no sudden wall), and needs techs at
// least as far up the tree; the first needs none, each later one some tech
// the act before didn't, and the last the deepest of them.
void test_balance() {
    double last_pay = 0.0;
    int last_tier = -1;
    for (int a = 0; a < war_act_count(); ++a) {
        const WarAct& act = war_acts()[static_cast<std::size_t>(a)];
        double pay = 0.0;
        int tier = 0;
        std::set<std::size_t> needs;
        for (const Requisition& r : act.requisitions) {
            const int points = delivery_points(r.wants);
            assert(std::abs(points - std::max(1.0, raw_total(r.wants) / kRawPerPoint)) <= 0.5);
            const std::array<double, kRawResourceCount> cost = raw_of(r.wants);
            for (std::size_t k = 0; k < cost.size(); ++k)
                assert(cost[k] * 2.0 <= kSectorReserves[k]);
            pay += points;
            tier = std::max(tier, tier_needed(r.wants));
            const std::set<std::size_t> t = techs_for(r.wants);
            needs.insert(t.begin(), t.end());
        }
        pay /= static_cast<double>(act.requisitions.size());
        std::printf("act %d (%s): %.1f a requisition, tier %d\n", a + 1, act.name, pay, tier);
        if (a == 0) {
            assert(needs.empty());
        } else {
            assert(pay > last_pay && pay < 3.0 * last_pay);
            assert(tier >= last_tier);
            std::set<std::size_t> before;
            for (const Requisition& r : war_acts()[static_cast<std::size_t>(a - 1)].requisitions) {
                const std::set<std::size_t> t = techs_for(r.wants);
                before.insert(t.begin(), t.end());
            }
            assert(std::any_of(needs.begin(), needs.end(), [&](std::size_t t) { return !before.contains(t); }));
        }
        last_pay = pay;
        last_tier = tier;
    }
    int deepest = 0;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        if (!all_techs()[t].unlocks.empty())
            deepest = std::max(deepest, tech_tier(t));
    assert(last_tier >= deepest - 1);
}

// The acts, one after another: a new game posts the first act's
// requisitions and a quota for each line open from the start, all at home;
// an act's requisitions are made in any order, and the last one in posts
// the next act's, and opens the lines waiting on it. The war log follows:
// each act's briefing once it opens, its report once it's done.
void test_acts() {
    Progress progress;
    assert(progress.act() == 0);
    assert(progress.act_requisitions(0).size() == war_acts()[0].requisitions.size());
    for (int a = 1; a < war_act_count(); ++a)
        assert(progress.act_requisitions(a).empty());
    for (int line = 0; line < quota_line_count(); ++line)
        assert(progress.quota_current(line).has_value() == (quota_lines()[static_cast<std::size_t>(line)].opens_after < 0));
    assert((war_log(progress) == std::vector<Dispatch>{{0, false}}));
    assert(std::strcmp(war_log(progress).front().title(), war_acts()[0].name) == 0);
    assert(war_log(progress).front().text() == war_acts()[0].briefing);
    // The first act: open from the start, with what its brief says.
    for (const std::size_t d : progress.act_requisitions(0)) {
        assert(progress.open(d) && !progress.delivery(d).quota() && progress.delivery(d).act == 0);
        assert(progress.delivery(d).brief() == war_acts()[0].requisitions[static_cast<std::size_t>(progress.delivery(d).req)].brief);
    }
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
    for (int a = 0; a < war_act_count(); ++a) {
        const std::vector<std::size_t> reqs = progress.act_requisitions(a);
        assert(reqs.size() == war_acts()[static_cast<std::size_t>(a)].requisitions.size());
        // The last first: any order will do.
        for (std::size_t i = reqs.size(); i-- > 1;) {
            assert(progress.complete(reqs[i]));
            assert(progress.act() == a && !progress.act_done(a));
            if (a + 1 < war_act_count())
                assert(progress.act_requisitions(a + 1).empty());
        }
        const int points = progress.points();
        assert(progress.complete(reqs[0]));
        assert(progress.points() == points + progress.delivery(reqs[0]).points);
        assert(progress.act_done(a) && progress.act() == a + 1);
        if (a + 1 < war_act_count())
            assert(progress.act_requisitions(a + 1).size() == war_acts()[static_cast<std::size_t>(a + 1)].requisitions.size());
        // The lines waiting on it, open with a quota.
        for (int line = 0; line < quota_line_count(); ++line) {
            const int after = quota_lines()[static_cast<std::size_t>(line)].opens_after;
            assert(progress.line_open(line) == (after <= a));
            assert(progress.quota_current(line).has_value() == (after <= a));
        }
        const std::vector<Dispatch> log = war_log(progress);
        assert(log.size() == static_cast<std::size_t>(2 * (a + 1) + (a + 1 < war_act_count() ? 1 : 0)));
        assert(log[static_cast<std::size_t>(2 * a + 1)] == (Dispatch{a, true}));
    }
    assert(progress.act() == war_act_count());
    assert(static_cast<int>(war_log(progress).size()) == war_dispatch_count());
    // After the last act, only the quotas: one open per line.
    assert(progress.open_deliveries().size() == static_cast<std::size_t>(quota_line_count()));
}

// Quota lines: one quota at a time per line, the next posted, numbered, as
// soon as the last is made. Left to pick its own, a quota asks for the
// line's most advanced good the player can make, with the one before it
// beside it: so it moves on as techs come (next_goods telling ahead), and
// to a found weapon's ammunition. Each aims to pay quota_target_points
// of what's been earned, growing ever slower up to a most, and none takes
// more than a share of a fresh sector's reserves of anything.
void test_quotas() {
    // The target: from the base, growing, slower and slower, to the most.
    assert(quota_target_points(0) == kQuotaBasePoints);
    for (long long e = 0; e < 100'000; e += 37)
        assert(quota_target_points(e + 37) >= quota_target_points(e));
    assert(quota_target_points(1'000'000'000) == kQuotaMaxPoints);

    Progress progress;
    constexpr int kYards = 0;
    constexpr int kMunitions = 1;
    const Delivery first = progress.delivery(*progress.quota_current(kYards));
    assert(first.quota() && first.number == 1 && first.name == "Fleet yards quota #1");
    assert(first.wants.front().kind == ItemKind::Gear && first.wants.size() == 2 && first.wants[1].kind == ItemKind::IronPlate);
    assert(std::abs(first.points - kQuotaBasePoints) <= 1);
    // Same goods while no tech brings better.
    for (int n = 2; n < 6; ++n) {
        assert(progress.complete(*progress.quota_current(kYards)));
        const Delivery& now = progress.delivery(*progress.quota_current(kYards));
        assert(now.number == n && now.wants.front().kind == ItemKind::Gear);
        assert(now.points >= first.points);
    }
    // Steel: the next quota moves on to it, which next_goods says first.
    progress.grant(tech_index("Steelworks"));
    assert(progress.delivery(*progress.quota_current(kYards)).wants.front().kind == ItemKind::Gear);
    assert(progress.next_goods(kYards) == (std::vector<ItemKind>{ItemKind::Steel, ItemKind::Gear}));
    assert(progress.complete(*progress.quota_current(kYards)));
    assert(progress.delivery(*progress.quota_current(kYards)).wants.front().kind == ItemKind::Steel);
    // A weapon found: munitions moves on to its ammunition.
    assert(progress.add_found(ItemKind::MissileLauncher));
    assert(progress.complete(*progress.quota_current(kMunitions)));
    assert(progress.delivery(*progress.quota_current(kMunitions)).wants.front().kind == ItemKind::Missile);

    // Every tech, and many quotas: within bounds, never fuel cells, and the
    // yards never on copper or silica.
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
    for (int n = 0; n < 200; ++n)
        for (int line = 0; line < quota_line_count(); ++line) {
            const std::optional<std::size_t> d = progress.quota_current(line);
            if (!d)
                continue;
            const Delivery& q = progress.delivery(*d);
            assert(q.points <= kQuotaMaxPoints);
            const std::array<double, kRawResourceCount> cost = raw_of(q.wants);
            for (std::size_t r = 0; r < cost.size(); ++r)
                assert(cost[r] <= kQuotaMaxSectorShare * kSectorReserves[r] + 1.0);
            for (const ItemStack& s : q.wants)
                assert(s.kind != ItemKind::FuelCell && s.count >= kQuotaLeastCount && s.count % kQuotaLeastCount == 0);
            if (line == kYards)
                assert(cost[1] == 0.0 && cost[2] == 0.0);
            assert(progress.complete(*d));
        }
    assert(progress.earned() > 1000);
}

// The player picks a line's goods: its quota now is made up again for them
// if nothing is delivered toward it, otherwise kept, and the next ones ask
// for them; a good the line doesn't take, or can't be made yet, isn't
// picked. Letting the quotas pick again goes back to the most advanced.
void test_pick_goods() {
    Progress progress;
    constexpr int kYards = 0;
    assert(progress.goods_options(kYards) == (std::vector<ItemKind>{ItemKind::IronPlate, ItemKind::Gear}));
    assert(!progress.choose_goods(kYards, ItemKind::Steel));  // locked
    assert(!progress.choose_goods(kYards, ItemKind::Glass));  // not the yards'
    assert(!progress.chosen_goods(kYards));
    assert(progress.choose_goods(kYards, ItemKind::IronPlate));
    std::size_t d = *progress.quota_current(kYards);
    assert(progress.delivery(d).wants.front().kind == ItemKind::IronPlate && progress.delivery(d).number == 1);
    assert(progress.chosen_goods(kYards) == ItemKind::IronPlate);
    // Something in: it stays, the next changes.
    progress.grant(tech_index("Steelworks"));
    assert(progress.deliver(d, ItemKind::IronPlate, 5) == false);
    assert(progress.choose_goods(kYards, ItemKind::Steel));
    assert(progress.delivery(d).wants.front().kind == ItemKind::IronPlate && progress.delivered(d, ItemKind::IronPlate) == 5);
    assert(progress.next_goods(kYards).front() == ItemKind::Steel);
    assert(progress.complete(d));
    d = *progress.quota_current(kYards);
    assert(progress.delivery(d).wants.front().kind == ItemKind::Steel);
    // Kept, even once better goods come.
    progress.grant(tech_index("Structures"));
    assert(progress.complete(d));
    d = *progress.quota_current(kYards);
    assert(progress.delivery(d).wants.front().kind == ItemKind::Steel);
    // Let them pick: the most advanced, at once (nothing delivered yet).
    assert(progress.choose_goods(kYards, std::nullopt));
    assert(progress.delivery(d).wants.front().kind == ItemKind::StructuralFrame);
    assert(!progress.choose_goods(quota_line_count(), std::nullopt));
}

// Short on ore: quotas left to pick their own turn to goods the map has
// plenty of, never take more than kQuotaMaxLeftShare of what's left (but
// at least kQuotaLeastPoints' worth while it lasts), and once every good is
// short the one with the most left comes first; a quota with nothing
// delivered that the map can no longer fill is made up again.
void test_supply() {
    Progress progress;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
    for (int i = 0; i < 25; ++i)
        assert(progress.complete(*progress.quota_current(0)));
    Reserves left = {};
    for (std::size_t r = 0; r < left.size(); ++r)
        left[r] = 20 * kSectorReserves[r];
    // Iridium all but gone, iron low: both short.
    left[0] = 3000;
    left[4] = 30;
    progress.set_supply(left);
    assert(progress.short_on_map(ItemKind::Steel) && progress.short_on_map(ItemKind::IridiumPlate));
    assert(!progress.short_on_map(ItemKind::Glass));
    // (Each quota is made as the one before is completed, fitted to what
    // the map had then.)
    Reserves made_with = left;
    for (int i = 0; i < 6; ++i) {
        const std::size_t d = *progress.quota_current(0);
        const Delivery& quota = progress.delivery(d);
        assert(progress.map_can_fill(d));
        if (i >= 1)
            assert(quota.wants.front().kind != ItemKind::IridiumPlate);
        assert(quota.points >= kQuotaLeastPoints - 1);
        const std::array<double, kRawResourceCount> cost = raw_of(quota.wants);
        for (std::size_t r = 0; r < cost.size(); ++r) {
            if (i >= 1)
                assert(cost[r] <= std::max(kQuotaMaxLeftShare * made_with[r], kQuotaLeastPoints * kRawPerPoint) + 1.0);
            assert(cost[r] <= left[r]);
            left[r] -= static_cast<int>(std::ceil(cost[r]));
        }
        made_with = left;
        progress.set_supply(left);
        assert(progress.complete(d));
    }
    // Munitions' quota, untouched, its copper gone: made up again, without.
    left[1] = 0;
    const std::size_t d = *progress.quota_current(1);
    progress.set_supply(left);
    assert(*progress.quota_current(1) == d && progress.map_can_fill(d));
    for (const ItemStack& w : progress.delivery(d).wants)
        assert(raw_of({w})[1] == 0.0);
}

// The economy holds up: a player who makes every delivery they can, and
// buys the cheapest tech they can afford, makes every act and buys every
// tech, never stuck with nothing open; the first tech is paid for by the
// deliveries open at the start. The acts alone don't pay for the whole
// tree: the quotas are needed for the rest.
void test_economy() {
    int spent = 0;
    for (const Tech& tech : all_techs())
        spent += tech.cost;
    int acts = 0;
    for (const WarAct& act : war_acts())
        for (const Requisition& r : act.requisitions)
            acts += delivery_points(r.wants);
    std::printf("the acts pay %d; the techs cost %d\n", acts, spent);
    assert(acts < spent && acts * 3 > spent);
    Progress progress;
    std::size_t rounds = 0;
    for (; progress.bought_count() < all_techs().size() || progress.act() < war_act_count(); ++rounds) {
        assert(rounds < 200);
        const std::vector<std::size_t> open = progress.open_deliveries();
        assert(!open.empty());  // never stuck: a quota, at least
        for (const std::size_t d : open)
            assert(progress.complete(d));
        std::optional<std::size_t> cheapest;
        for (std::size_t t = 0; t < all_techs().size(); ++t)
            if (progress.can_buy(t) && (!cheapest || all_techs()[t].cost < all_techs()[*cheapest].cost))
                cheapest = t;
        if (rounds == 0)
            assert(cheapest.has_value());  // the first tech, from the first deliveries
        if (cheapest)
            assert(progress.buy(*cheapest));
    }
    std::printf("every act made and every tech bought in %zu rounds\n", rounds);
    assert(progress.earned() - spent == progress.points());
}

// Open deliveries, delivering (capped at what's wanted, and only toward
// open ones), completing one paying out, and the shop: techs for sale once
// those they come after are bought, bought only with the points for them.
void test_progress() {
    Progress progress;
    const std::size_t steelworks = tech_index("Steelworks");
    const std::size_t refining = tech_index("Refining");
    const std::size_t first = progress.act_requisitions(0).front();
    assert(progress.waiting_deliveries().empty());
    assert(progress.open_deliveries().size() == progress.delivery_count());
    assert(!progress.unlocked(ItemKind::Steel) && progress.unlocked(ItemKind::FuelCell));
    assert(progress.done_count() == 0 && progress.points() == 0 && progress.earned() == 0);

    // Nothing of what it doesn't want.
    assert(!progress.deliver(first, ItemKind::Steel) && progress.delivered(first, ItemKind::Steel) == 0);
    assert(progress.wanted(first, ItemKind::Steel) == 0);

    const std::vector<ItemStack> wants = progress.delivery(first).wants;
    const int pays = progress.delivery(first).points;
    // Past what's wanted doesn't count.
    assert(!progress.deliver(first, wants[0].kind, wants[0].count + 10));
    assert(progress.delivered(first, wants[0].kind) == wants[0].count);
    assert(progress.wanted(first, wants[0].kind) == 0);
    for (std::size_t i = 1; i < wants.size(); ++i) {
        assert(!progress.deliver(first, wants[i].kind, wants[i].count - 1));
        assert(progress.wanted(first, wants[i].kind) == 1);
    }
    assert(progress.delivered_total(first) > 0 && progress.points() == 0);
    assert(progress.deliver(first, wants.back().kind));  // the last one in
    assert(progress.done(first) && !progress.open(first) && progress.done_count() == 1);
    assert(progress.points() == pays && progress.earned() == pays);
    assert(!progress.deliver(first, wants[0].kind));  // done is done
    assert(progress.points() == pays);

    // The second act asks for steel: it waits for the tech.
    for (const std::size_t d : progress.act_requisitions(0))
        if (!progress.done(d))
            assert(progress.complete(d));
    assert(progress.act() == 1);
    const std::vector<std::size_t> opened = progress.deliveries_opened_by(steelworks);
    assert(!opened.empty());
    for (const std::size_t d : opened)
        assert(!progress.open(d) && progress.delivery(d).act == 1);
    const std::vector<std::size_t> waiting = progress.waiting_deliveries();
    assert(std::find(waiting.begin(), waiting.end(), opened.front()) != waiting.end());

    // The shop: only the root tech is for sale; the rest wait for it.
    assert(progress.for_sale(steelworks) && !progress.for_sale(refining));
    assert(!progress.buy(refining));
    progress.add_points(all_techs()[refining].cost);
    assert(!progress.can_buy(refining) && !progress.buy(refining));
    const int points = progress.points();
    assert(progress.can_buy(steelworks) && progress.buy(steelworks));
    assert(progress.points() == points - all_techs()[steelworks].cost);
    assert(progress.bought(steelworks) && !progress.for_sale(steelworks) && !progress.buy(steelworks));
    for (const ItemKind kind : all_techs()[steelworks].unlocks)
        assert(progress.unlocked(kind));
    for (const std::size_t d : opened)
        assert(progress.open(d) == std::all_of(progress.delivery(d).wants.begin(), progress.delivery(d).wants.end(),
                                               [&](const ItemStack& s) { return progress.unlocked(s.kind); }));
    assert(progress.for_sale(refining));
    // Not enough points: nothing changes.
    const int left = progress.points();
    if (left < all_techs()[refining].cost) {
        assert(!progress.can_buy(refining) && !progress.buy(refining) && progress.points() == left);
    }
    // Granting needs no points, but the order still holds.
    assert(!progress.grant(tech_index("Starforge")));
    assert(progress.grant(refining) && progress.points() == left && progress.bought(refining));

    // Layouts come with techs.
    assert(!layout_unlocked(all_layouts()[1], progress));
    assert(progress.grant(tech_index("Structures")) && progress.grant(tech_index("Microelectronics")));
    assert(progress.grant(tech_index("Sorting")) && progress.grant(tech_index("Logistics")));
    assert(progress.grant(tech_index("Shipwright")));
    assert(layout_unlocked(all_layouts()[1], progress));

    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
    assert(progress.bought_count() == all_techs().size());
    // Everything but weapons and what only finding one unlocks (see
    // test_combat).
    const auto found_only = [](ItemKind kind) { return is_weapon(kind) || weapon_unlocking(kind).has_value(); };
    for (int i = 0; i < kItemKindCount; ++i)
        assert(progress.unlocked(static_cast<ItemKind>(i)) == !found_only(static_cast<ItemKind>(i)));
    for (const ShipLayout& layout : all_layouts())
        assert(layout_unlocked(layout, progress));
}

// Feeds the provider `kind` if it takes one now, as a belt feeding it flat
// out would.
void top_up(Provider& provider, ItemKind kind) {
    if (provider.accepts(kind))
        provider.receive(kind);
}

// A provider on a ship at home passes what the deliveries want straight
// to them, an item every kLinkTicks, using it up; one anywhere else takes
// nothing. It holds nothing: it takes only what the deliveries still want
// and what requesters in its sector are ready for, so a surplus can't jam
// it. The last item completes one, as an event.
void test_provider_delivers() {
    World world;
    FleetShip& flagship = world.get_fleet().flagship();
    Ship& ship = flagship.ship;
    Progress& shared = world.get_fleet().get_progress();
    const Progress& progress = shared;
    // The first act's first requisition: iron plates and gears.
    const std::size_t first = progress.act_requisitions(0).front();
    const Delivery delivery = progress.delivery(first);
    assert(delivery.wants.size() == 2);
    const ItemKind plate = delivery.wants[0].kind;
    const ItemKind gear = delivery.wants[1].kind;
    assert(plate == ItemKind::IronPlate && gear == ItemKind::Gear);
    // The yards' quota wants the same goods: all in but one gear, so the
    // plates go to the requisition.
    const std::size_t yards = *progress.quota_current(0);
    shared.deliver(yards, ItemKind::IronPlate, progress.wanted(yards, ItemKind::IronPlate));
    shared.deliver(yards, ItemKind::Gear, progress.wanted(yards, ItemKind::Gear) - 1);
    for (const std::size_t d : progress.open_deliveries())
        assert(d == first || d == yards || progress.wanted(d, plate) + progress.wanted(d, gear) == 0);

    ship.inventory().add(ItemKind::Provider, 1);
    GridPos at{};
    bool placed = false;
    for (int y = 0; y < ship.size() && !placed; ++y)
        for (int x = 0; x < ship.size() && !placed; ++x)
            if (ship.can_place(ItemKind::Provider, {x, y}) == BuildResult::Ok) {
                at = {x, y};
                placed = ship.place(ItemKind::Provider, at) == BuildResult::Ok;
            }
    assert(placed);
    auto& provider = dynamic_cast<Provider&>(*ship.building_anchored_at(at));
    const auto idle = [&] {
        for (Tick t = 0; t < kLinkTicks; ++t)
            world.advance_tick();
    };

    // Away from home, nothing asks for it: it takes none, and nothing goes.
    const int away = world.get_map().at(kHomeSector).neighbors.front();
    flagship.sector = away;
    const int plates = ship.inventory().count(plate);
    for (Tick t = 0; t < kTicksPerSecond; ++t) {
        top_up(provider, plate);
        world.advance_tick();
    }
    assert(!provider.accepts(plate) && provider.contents().empty());
    assert(progress.delivered(first, plate) == 0);
    assert(ship.inventory().count(plate) == plates);

    // At home: an item every kLinkTicks, used up.
    flagship.sector = kHomeSector;
    world.advance_tick();
    const Tick run = 20 * kLinkTicks;
    for (Tick t = 0; t < run; ++t) {
        top_up(provider, plate);
        world.advance_tick();
        assert(provider.contents().empty());  // passed on within the tick
    }
    const int went = progress.delivered(first, plate);
    assert(went >= 19 && went <= 21);

    // Here, it doesn't take what no delivery wants.
    idle();
    assert(!provider.accepts(ItemKind::Steel) && provider.accepts(gear));

    // Once the iron plates are all in, it takes no more of them: a surplus
    // can't keep the gears out.
    shared.deliver(first, plate, progress.wanted(first, plate));
    world.advance_tick();
    assert(!provider.accepts(plate) && provider.accepts(gear));

    // What a requester in its sector is ready for, it takes too.
    ship.inventory().add(ItemKind::Requester, 1);
    GridPos req{};
    bool req_placed = false;
    for (int y = 0; y < ship.size() && !req_placed; ++y)
        for (int x = 0; x < ship.size() && !req_placed; ++x)
            if (ship.can_place(ItemKind::Requester, {x, y}) == BuildResult::Ok) {
                req = {x, y};
                req_placed = ship.place(ItemKind::Requester, req) == BuildResult::Ok;
            }
    assert(req_placed);
    assert(ship.set_filter(req, ItemKind::Steel));
    world.advance_tick();
    assert(provider.accepts(ItemKind::Steel) && !provider.accepts(plate));
    // Away from home, only that.
    flagship.sector = away;
    world.advance_tick();
    assert(provider.accepts(ItemKind::Steel) && !provider.accepts(gear) && !provider.accepts(plate));
    flagship.sector = kHomeSector;
    assert(ship.remove_building(req) == BuildResult::Ok);
    world.advance_tick();

    // The quota's last gear in first (it's earlier in the list), then all
    // but the requisition's last; the provider's last gear completes it,
    // the tick it takes it.
    shared.deliver(yards, gear, 1);
    shared.deliver(first, gear, progress.wanted(first, gear) - 1);
    world.advance_tick();
    assert(!progress.done(first));
    world.take_events();
    assert(provider.accepts(gear));
    const int points = progress.points();
    provider.receive(gear);
    world.advance_tick();
    assert(progress.done(first) && progress.points() == points + delivery.points);
    const std::vector<Event> events = world.take_events();
    const auto done = std::count_if(events.begin(), events.end(), [&](const Event& e) {
        return e.kind == EventKind::DeliveryComplete && e.delivery == static_cast<int>(first) &&
               e.sector == kHomeSector && e.ship == flagship.id;
    });
    assert(done == 1);

    // An item it was fed when nothing asked for it (between ticks, here)
    // goes to its bridge, not lost.
    idle();
    if (!provider.accepts(ItemKind::Junction)) {
        const int junctions = ship.inventory().count(ItemKind::Junction);
        provider.receive(ItemKind::Junction);
        world.advance_tick();
        assert(provider.contents().empty() && ship.inventory().count(ItemKind::Junction) == junctions + 1);
    }
}

// Hops from home to each sector.
std::vector<int> hops_from_home(const StarMap& map) {
    std::vector<int> hops(static_cast<std::size_t>(map.size()), -1);
    hops[0] = 0;
    for (std::deque<int> queue{0}; !queue.empty(); queue.pop_front())
        for (const int j : map.at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    return hops;
}

bool safe(const Sector& s) {
    return s.threat == 0 && !s.enemy;
}

// On every map: kSafeSectors safe sectors around home, home's neighbors
// among them, each joined to home through safe sectors only.
void test_map_placement() {
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const StarMap map = StarMap::generate(seed);
        const std::vector<int> hops = hops_from_home(map);
        std::vector<int> safe_ones;
        for (int i = 1; i < map.size(); ++i)
            if (safe(map.at(i)))
                safe_ones.push_back(i);
        assert(safe_ones.size() >= static_cast<std::size_t>(kSafeSectors));
        for (const int n : map.at(0).neighbors)
            assert(safe(map.at(n)));
        for (const int s : safe_ones)
            for (int at = s; at != 0;) {
                const std::vector<int>& n = map.at(at).neighbors;
                const auto nearer = std::find_if(n.begin(), n.end(), [&](int j) {
                    return hops[static_cast<std::size_t>(j)] == hops[static_cast<std::size_t>(at)] - 1 &&
                           (j == 0 || safe(map.at(j)));
                });
                assert(nearer != n.end());
                at = *nearer;
            }
    }
}

// Fuel comes first: fuel cells are made in a fabricator Mk1 (which a new
// ship can make by hand) from carbon alone, unlocked from the start, as is
// the provider; a skiff's first jump takes a small part of home's carbon.
void test_travel_from_the_start() {
    const Progress progress;
    const Recipe& fuel = *recipe_for(ItemKind::FuelCell);
    assert(progress.unlocked(fuel) && machine_crafts(ItemKind::FabricatorMk1, fuel.category));
    assert(recipe_for(ItemKind::FabricatorMk1)->hand_craftable);
    const auto per_cell = raw_cost(ItemKind::FuelCell, 1.0);
    for (int r = 0; r < kRawResourceCount; ++r)
        assert(per_cell[static_cast<std::size_t>(r)] == 0.0 || kRawResources[r] == ItemKind::Carbon);
    const auto jump = raw_cost(ItemKind::FuelCell,
                               static_cast<double>(kThrusterCharge * starter_layout().engines.size()));
    const auto carbon = static_cast<std::size_t>(*raw_resource_index(ItemKind::Carbon));
    assert(jump[carbon] * 10.0 <= kHomeReserves[carbon]);

    const Recipe& provider = *recipe_for(ItemKind::Provider);
    assert(progress.unlocked(provider) && provider.hand_craftable);
    for (const ItemStack& in : provider.inputs)
        assert(progress.unlocked(in.kind) || item_category(in.kind) == ItemCategory::RawResource);
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // what failed, before an assert aborts
    test_tables();
    test_no_dead_ends();
    test_balance();
    test_acts();
    test_quotas();
    test_pick_goods();
    test_supply();
    test_economy();
    test_progress();
    test_provider_delivers();
    test_map_placement();
    test_travel_from_the_start();
    std::puts("test_deliveries: all passed");
    return 0;
}
