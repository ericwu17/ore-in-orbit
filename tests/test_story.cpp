// test_story.cpp — headless tests for the Signal (sim/story.h): the log's
// entries and what unlocks each, the Lantern's sector and its guard on new
// maps, charting it, and reaching it.
#include "sim/deliveries.h"
#include "sim/sector.h"
#include "sim/story.h"
#include "sim/world.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <set>
#include <string>

namespace {

// Every tech bought, so every finite delivery opens in its turn.
void grant_all(Progress& progress) {
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
}

// Makes chain `role`'s deliveries up to and including its `step`th.
void make_through(Progress& progress, const char* role, int step) {
    const int chain = chain_of_role(role);
    assert(chain >= 0);
    for (int s = 0; s <= step; ++s) {
        const std::vector<std::size_t> in_chain = progress.chain_deliveries(chain);
        assert(static_cast<std::size_t>(s) < in_chain.size());
        const std::size_t d = in_chain[static_cast<std::size_t>(s)];
        if (!progress.done(d))
            assert(progress.complete(d));
    }
}

// Jumps from home to sector `i` along the map's links.
int hops_to(const StarMap& map, int target) {
    std::vector<int> hops(static_cast<std::size_t>(map.size()), -1);
    hops[0] = 0;
    for (std::deque<int> queue{0}; !queue.empty(); queue.pop_front())
        for (const int j : map.at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    return hops[static_cast<std::size_t>(target)];
}

void test_entries() {
    const std::vector<SignalEntry>& entries = signal_entries();
    assert(!entries.empty());
    std::set<std::string> titles;
    int lantern_entries = 0;
    for (const SignalEntry& e : entries) {
        assert(titles.insert(e.title).second);  // no two alike
        assert(std::strlen(e.text) > 0);
        if (e.trigger == SignalTrigger::Lantern) {
            ++lantern_entries;
            continue;
        }
        // Each follows a step of a finite chain that's there.
        const int chain = chain_of_role(e.role);
        assert(chain >= 0);
        assert(!chain_endless(chain));
        assert(e.step >= 0 && e.step < kFiniteChainLength);
    }
    assert(lantern_entries == 1);
    // Every step of the three story chains has its entry.
    for (const char* role : {"Observatory", "Electronics works", "Frontier outpost"})
        for (int step = 0; step < kFiniteChainLength; ++step) {
            int found = 0;
            for (const SignalEntry& e : entries)
                if (e.trigger == SignalTrigger::Delivery && std::strcmp(e.role, role) == 0 && e.step == step)
                    ++found;
            assert(found == 1);
        }
    assert(chain_of_role("No such sector") == -1);
}

void test_unlocking() {
    Progress progress(7);
    grant_all(progress);
    assert(signal_log(progress, false).empty());
    assert(!lantern_charted(progress));

    // Each delivery decodes its own entry, and only that.
    make_through(progress, "Electronics works", 0);
    std::vector<std::size_t> log = signal_log(progress, false);
    assert(log.size() == 1);
    assert(std::strcmp(signal_entries()[log[0]].title, "A header") == 0);
    make_through(progress, "Frontier outpost", 1);
    assert(signal_log(progress, false).size() == 3);

    // The Observatory's last charts the Lantern.
    make_through(progress, "Observatory", kFiniteChainLength - 2);
    assert(!lantern_charted(progress));
    make_through(progress, "Observatory", kFiniteChainLength - 1);
    assert(lantern_charted(progress));
    assert(signal_log(progress, false).size() == 3 + static_cast<std::size_t>(kFiniteChainLength));

    // The last entry waits for the Lantern to be reached.
    make_through(progress, "Electronics works", kFiniteChainLength - 1);
    make_through(progress, "Frontier outpost", kFiniteChainLength - 1);
    assert(signal_log(progress, false).size() == signal_entries().size() - 1);
    assert(signal_log(progress, true).size() == signal_entries().size());
    // In log order.
    log = signal_log(progress, true);
    for (std::size_t i = 0; i < log.size(); ++i)
        assert(log[i] == i);
    assert(!signal_unlocked(signal_entries().size(), progress, true));

    // The story's sectors keep ordering after it: standing orders, of
    // their own goods.
    for (const char* role : {"Observatory", "Electronics works", "Frontier outpost"}) {
        const int chain = chain_of_role(role);
        assert(chain_opening(chain) == kFiniteChainLength);
        const std::optional<std::size_t> d = progress.chain_current(chain);
        assert(d && progress.delivery(*d).standing && progress.open(*d));
        const std::vector<ItemKind> goods = chain_items(chain);
        for (const ItemStack& want : progress.delivery(*d).wants)
            assert(std::find(goods.begin(), goods.end(), want.kind) != goods.end());
    }
}

void test_lantern_sector() {
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        const StarMap map = StarMap::generate(seed);
        const int lantern = lantern_sector(map);
        assert(lantern > 0 && lantern < map.size());
        // As far from home as any, in jumps.
        const int furthest = hops_to(map, lantern);
        for (int i = 0; i < map.size(); ++i)
            assert(hops_to(map, i) <= furthest);
        // Not a sector taking deliveries, nor safe: under the heaviest guard.
        for (int c = 0; c < kDeliveryChains; ++c)
            assert(map.chain_sector(c) != lantern);
        const Sector& s = map.at(lantern);
        assert(s.threat == kMaxThreat);
        assert(s.enemy == EnemyClass::Dreadnought);
        assert(!s.visited);
        // The same map, the same sector.
        assert(lantern_sector(StarMap::generate(seed)) == lantern);
    }
}

void test_reached() {
    StarMap map = StarMap::generate(3);
    const int lantern = lantern_sector(map);
    assert(!lantern_reached(map));
    // Visited with the guard still there: not yet.
    map.visit(lantern);
    assert(!lantern_reached(map));
    // The guard beaten: reached, for good.
    map.at(lantern).enemy.reset();
    map.at(lantern).beaten = true;
    assert(lantern_reached(map));
}

void test_charted_on_the_map() {
    World world(5);
    const int lantern = lantern_sector(world.get_map());
    assert(!world.get_map().known(lantern));
    assert(!world.shown(lantern));
    Progress& progress = world.get_fleet().get_progress();
    grant_all(progress);
    make_through(progress, "Observatory", kFiniteChainLength - 1);
    // Charted: shown, though no ship has been near it.
    assert(world.shown(lantern));
    assert(!world.get_map().known(lantern));
    assert(!world.get_map().at(lantern).visited);
}

}  // namespace

int main() {
    test_entries();
    test_unlocking();
    test_lantern_sector();
    test_reached();
    test_charted_on_the_map();
    std::puts("test_story: all passed");
    return 0;
}
