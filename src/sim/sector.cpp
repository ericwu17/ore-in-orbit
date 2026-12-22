// sector.cpp — the star map and generating it (see sector.h).
#include "sim/sector.h"

#include "sim/deliveries.h"
#include "sim/rng.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <iterator>
#include <numeric>
#include <tuple>

std::optional<int> raw_resource_index(ItemKind kind) {
    for (int i = 0; i < kRawResourceCount; ++i)
        if (kRawResources[i] == kind)
            return i;
    return std::nullopt;
}

int Sector::left(ItemKind kind) const {
    const std::optional<int> i = raw_resource_index(kind);
    return i ? reserves[static_cast<std::size_t>(*i)] : 0;
}

bool StarMap::linked(int a, int b) const {
    const std::vector<int>& n = at(a).neighbors;
    return std::find(n.begin(), n.end(), b) != n.end();
}

Reserves StarMap::total_left() const {
    Reserves left{};
    for (const Sector& s : sectors)
        for (std::size_t r = 0; r < left.size(); ++r)
            left[r] += s.reserves[r];
    return left;
}

int StarMap::started_with(int i, ItemKind kind) const {
    const std::optional<int> r = raw_resource_index(kind);
    if (!r || i < 0 || i >= size())
        return 0;
    const auto at = static_cast<std::size_t>(*r);
    if (i == kHomeSector)
        return kHomeReserves[at];
    return sectors[static_cast<std::size_t>(i)].field == kind ? kFieldReserveFactor * kSectorReserves[at]
                                                                : kSectorReserves[at];
}

std::optional<int> StarMap::next_hop(int from, int to) const {
    if (from == to || from < 0 || to < 0 || from >= size() || to >= size())
        return std::nullopt;
    // Back from `to`: the first step on a shortest path from `from` is the
    // neighbor of `from` nearest `to`.
    std::vector<int> hops(sectors.size(), -1);
    hops[static_cast<std::size_t>(to)] = 0;
    for (std::deque<int> queue{to}; !queue.empty(); queue.pop_front())
        for (const int j : at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    std::optional<int> best;
    for (const int j : at(from).neighbors)
        if (hops[static_cast<std::size_t>(j)] >= 0 &&
            (!best || hops[static_cast<std::size_t>(j)] < hops[static_cast<std::size_t>(*best)]))
            best = j;
    return best;
}

Tick StarMap::travel_ticks(int a, int b) const {
    const float d = std::hypot(at(a).x - at(b).x, at(a).y - at(b).y);
    return std::max(kMinTravelTicks, static_cast<Tick>(d * static_cast<float>(kTicksPerSecond)));
}

void StarMap::visit(int i) {
    sectors[static_cast<std::size_t>(i)].visited = true;
}

namespace {

// The map's layout: sectors scattered over a disc this wide around home, no
// two closer than kMinSpacing.
constexpr float kMapRadius = 100.0f;
constexpr float kMinSpacing = 16.0f;
// How many swaps spread_fields tries.
constexpr int kSpreadTries = 12000;

float distance(const Sector& a, const Sector& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

std::string make_name(Rng& rng) {
    static constexpr const char* kStarts[] = {"Kar", "Vel", "Or",  "Ix",  "Tau", "Ser", "Mon", "Dra", "Lys", "Quor",
                                              "Nem", "Bri", "Zan", "Hel", "Cor", "Phi", "Ast", "Ery", "Gal", "Ves"};
    static constexpr const char* kEnds[] = {"is", "on", "a", "ex", "ar", "eth", "ium", "os", "un"};
    static constexpr const char* kKinds[] = {"Reach", "Drift", "Expanse", "Verge", "Belt", "Deep", "Shoal", "Gate"};
    const auto pick = [&](const auto& list) {
        return list[static_cast<std::size_t>(rng.range(0, static_cast<int>(std::size(list)) - 1))];
    };
    return std::string(pick(kStarts)) + pick(kEnds) + " " + pick(kKinds);
}

void link(std::vector<Sector>& sectors, int a, int b) {
    std::vector<int>& na = sectors[static_cast<std::size_t>(a)].neighbors;
    if (a == b || std::find(na.begin(), na.end(), b) != na.end())
        return;
    na.push_back(b);
    sectors[static_cast<std::size_t>(b)].neighbors.push_back(a);
}

// How many jumps apart every two sectors are (fewest), by index.
std::vector<std::vector<int>> all_hops(const std::vector<Sector>& sectors) {
    const std::size_t n = sectors.size();
    std::vector<std::vector<int>> hops(n, std::vector<int>(n, -1));
    for (std::size_t from = 0; from < n; ++from) {
        std::vector<int>& h = hops[from];
        h[from] = 0;
        for (std::deque<std::size_t> queue{from}; !queue.empty(); queue.pop_front())
            for (const int j : sectors[queue.front()].neighbors)
                if (h[static_cast<std::size_t>(j)] < 0) {
                    h[static_cast<std::size_t>(j)] = h[queue.front()] + 1;
                    queue.push_back(static_cast<std::size_t>(j));
                }
    }
    return hops;
}

// How much two fields of the same ore `hops` jumps apart crowd each other:
// a lot next door, less two jumps apart, a little at three, not at all
// further.
int crowding(int hops) {
    static constexpr int kByHops[] = {0, 9, 3, 1};
    return hops > 0 && hops < static_cast<int>(std::size(kByHops)) ? kByHops[hops] : 0;
}

// Swaps the fields of sectors (`fields`, by index; home has none) about
// while that spreads fields of the same ore further apart: fewer next door
// to each other, then fewer two jumps apart, and so on (see crowding).
// Never puts iridium in a well-stocked (`safe`) sector, nor takes the last
// field of a common ore out of them.
void spread_fields(const std::vector<Sector>& sectors, std::vector<std::optional<ItemKind>>& fields,
                   const std::vector<bool>& safe, Rng& rng) {
    const std::vector<std::vector<int>> hops = all_hops(sectors);
    const int n = static_cast<int>(sectors.size());
    std::vector<int> movable;
    for (int i = 1; i < n; ++i)
        if (fields[static_cast<std::size_t>(i)])
            movable.push_back(i);
    if (movable.size() < 2)
        return;
    // How crowded sector `i` would be with field `kind`, by the others
    // (`but` not counted).
    const auto crowded = [&](int i, ItemKind kind, int but) {
        int c = 0;
        for (int j = 1; j < n; ++j)
            if (j != i && j != but && fields[static_cast<std::size_t>(j)] == kind)
                c += crowding(hops[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
        return c;
    };
    // Whether `kind` may leave well-stocked sector `i` for `instead`.
    const auto may_leave = [&](int i, ItemKind kind, ItemKind instead) {
        if (!safe[static_cast<std::size_t>(i)])
            return true;
        if (instead == ItemKind::IridiumOre)
            return false;
        int others = 0;
        for (int j = 1; j < n; ++j)
            if (j != i && safe[static_cast<std::size_t>(j)] && fields[static_cast<std::size_t>(j)] == kind)
                ++others;
        return others > 0;
    };
    const int last = static_cast<int>(movable.size()) - 1;
    for (int tries = 0; tries < kSpreadTries; ++tries) {
        const int a = movable[static_cast<std::size_t>(rng.range(0, last))];
        const int b = movable[static_cast<std::size_t>(rng.range(0, last))];
        const ItemKind fa = *fields[static_cast<std::size_t>(a)];
        const ItemKind fb = *fields[static_cast<std::size_t>(b)];
        if (fa == fb)
            continue;
        if (safe[static_cast<std::size_t>(a)] != safe[static_cast<std::size_t>(b)] &&
            (!may_leave(a, fa, fb) || !may_leave(b, fb, fa)))
            continue;
        const int before = crowded(a, fa, b) + crowded(b, fb, a);
        const int after = crowded(a, fb, b) + crowded(b, fa, a);
        if (after <= before)  // even sideways, to wander off a plateau
            std::swap(fields[static_cast<std::size_t>(a)], fields[static_cast<std::size_t>(b)]);
    }
}

}  // namespace

StarMap StarMap::generate(std::uint64_t seed) {
    Rng rng{seed};
    StarMap map;
    std::vector<Sector>& sectors = map.sectors;

    // Home at the middle, the rest scattered around it.
    Sector home;
    home.name = "Home";
    home.reserves = kHomeReserves;
    sectors.push_back(home);
    for (int tries = 0; static_cast<int>(sectors.size()) < kStarMapSize && tries < 100'000; ++tries) {
        Sector s;
        const float angle = rng.unit() * 6.2831853f;
        const float r = std::sqrt(rng.unit()) * kMapRadius;
        s.x = std::cos(angle) * r;
        s.y = std::sin(angle) * r;
        const bool crowded = std::any_of(sectors.begin(), sectors.end(),
                                         [&](const Sector& other) { return distance(s, other) < kMinSpacing; });
        if (!crowded)
            sectors.push_back(s);
    }
    // Nearest home first, so the index grows outward.
    std::sort(sectors.begin() + 1, sectors.end(),
              [&](const Sector& a, const Sector& b) { return distance(a, home) < distance(b, home); });
    const int n = static_cast<int>(sectors.size());

    // Each linked to its two nearest, sometimes three.
    for (int i = 0; i < n; ++i) {
        std::vector<int> by_distance;
        for (int j = 0; j < n; ++j)
            if (j != i)
                by_distance.push_back(j);
        std::sort(by_distance.begin(), by_distance.end(), [&](int a, int b) {
            return distance(sectors[static_cast<std::size_t>(i)], sectors[static_cast<std::size_t>(a)]) <
                   distance(sectors[static_cast<std::size_t>(i)], sectors[static_cast<std::size_t>(b)]);
        });
        const int links = rng.chance(0.35f) ? 3 : 2;
        for (int k = 0; k < std::min(links, n - 1); ++k)
            link(sectors, i, by_distance[static_cast<std::size_t>(k)]);
    }
    // Then joined up: while some can't be reached from home, link the
    // closest pair across the gap.
    for (;;) {
        std::vector<bool> reached(static_cast<std::size_t>(n), false);
        std::vector<int> stack{0};
        reached[0] = true;
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            for (const int j : sectors[static_cast<std::size_t>(i)].neighbors)
                if (!reached[static_cast<std::size_t>(j)]) {
                    reached[static_cast<std::size_t>(j)] = true;
                    stack.push_back(j);
                }
        }
        int best_a = -1;
        int best_b = -1;
        float best = 0.0f;
        for (int a = 0; a < n; ++a)
            for (int b = 0; b < n; ++b) {
                if (!reached[static_cast<std::size_t>(a)] || reached[static_cast<std::size_t>(b)])
                    continue;
                const float d = distance(sectors[static_cast<std::size_t>(a)], sectors[static_cast<std::size_t>(b)]);
                if (best_a < 0 || d < best) {
                    best_a = a;
                    best_b = b;
                    best = d;
                }
            }
        if (best_a < 0)
            break;
        link(sectors, best_a, best_b);
    }

    // Names.
    for (int i = 1; i < n; ++i) {
        Sector& s = sectors[static_cast<std::size_t>(i)];
        for (bool unique = false; !unique;) {
            s.name = make_name(rng);
            unique = std::none_of(sectors.begin(), sectors.begin() + i,
                                  [&](const Sector& other) { return other.name == s.name; });
        }
    }
    // The well-stocked sectors: home's neighbors, then theirs, and so on,
    // the nearest first, kSafeSectors of them.
    std::vector<int> hops(static_cast<std::size_t>(n), -1);
    hops[0] = 0;
    for (std::deque<int> queue{0}; !queue.empty(); queue.pop_front())
        for (const int j : sectors[static_cast<std::size_t>(queue.front())].neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    std::vector<int> safe;
    for (int i = 1; i < n; ++i)
        safe.push_back(i);
    std::stable_sort(safe.begin(), safe.end(), [&](int a, int b) {
        return hops[static_cast<std::size_t>(a)] < hops[static_cast<std::size_t>(b)];
    });  // the index grows outward, so the nearest come first within a hop
    safe.resize(std::min(safe.size(), static_cast<std::size_t>(kSafeSectors)));

    // Fields. Every map has the same number of each (kFieldShares, scaled
    // to the sectors there are), so no ore is ever scarce or overabundant
    // on one map and not another. The well-stocked sectors have one each
    // of iron, copper, silica and carbon among them (dealt to the nearest
    // four first, in an order of the seed's), and never iridium. The rest
    // are dealt out at random, then all are swapped about until fields of
    // the same ore lie as far apart as they can (see spread_fields), so
    // every part of the map has a bit of everything rather than clumps of
    // one ore.
    using enum ItemKind;
    std::vector<int> share(static_cast<std::size_t>(kRawResourceCount), 0);
    {
        const int sum = std::accumulate(std::begin(kFieldShares), std::end(kFieldShares), 0);
        std::vector<std::pair<int, int>> remainders;  // (remainder, ore), for the largest-remainder rule
        int dealt = 0;
        for (int r = 0; r < kRawResourceCount; ++r) {
            share[static_cast<std::size_t>(r)] = (n - 1) * kFieldShares[r] / sum;
            dealt += share[static_cast<std::size_t>(r)];
            remainders.emplace_back((n - 1) * kFieldShares[r] % sum, -r);  // ties: the first ore first
        }
        std::sort(remainders.rbegin(), remainders.rend());
        for (std::size_t k = 0; dealt < n - 1; ++k, ++dealt)
            ++share[static_cast<std::size_t>(-remainders[k % remainders.size()].second)];
    }
    std::vector<std::optional<ItemKind>> fields(static_cast<std::size_t>(n));
    std::vector<bool> placed(static_cast<std::size_t>(n), false);
    std::vector<bool> is_safe(static_cast<std::size_t>(n), false);
    for (const int i : safe)
        is_safe[static_cast<std::size_t>(i)] = true;
    {
        std::vector<ItemKind> commons = {IronOre, CopperOre, Silica, Carbon};
        for (std::size_t k = commons.size(); k > 1; --k)
            std::swap(commons[k - 1], commons[static_cast<std::size_t>(rng.range(0, static_cast<int>(k) - 1))]);
        for (std::size_t k = 0; k < commons.size() && k < safe.size(); ++k) {
            const auto i = static_cast<std::size_t>(safe[k]);
            fields[i] = commons[k];
            placed[i] = true;
            --share[static_cast<std::size_t>(*raw_resource_index(commons[k]))];
        }
    }
    // The rest in a random order, iridium first into sectors that aren't
    // well-stocked.
    std::vector<int> open;
    for (int i = 1; i < n; ++i)
        if (!placed[static_cast<std::size_t>(i)])
            open.push_back(i);
    for (std::size_t k = open.size(); k > 1; --k)
        std::swap(open[k - 1], open[static_cast<std::size_t>(rng.range(0, static_cast<int>(k) - 1))]);
    std::stable_partition(open.begin(), open.end(), [&](int i) { return !is_safe[static_cast<std::size_t>(i)]; });
    {
        std::vector<ItemKind> bag;
        for (int r = kRawResourceCount - 1; r >= 0; --r)  // iridium first
            for (int k = 0; k < share[static_cast<std::size_t>(r)]; ++k)
                bag.push_back(kRawResources[r]);
        for (std::size_t k = 0; k < open.size() && k < bag.size(); ++k)
            fields[static_cast<std::size_t>(open[k])] = bag[k];
    }
    spread_fields(sectors, fields, is_safe, rng);

    for (int i = 1; i < n; ++i) {
        Sector& s = sectors[static_cast<std::size_t>(i)];
        const ItemKind field = fields[static_cast<std::size_t>(i)].value_or(IronOre);
        s.field = field;
        const auto f = static_cast<std::size_t>(*raw_resource_index(field));
        s.reserves[f] = kFieldReserveFactor * kSectorReserves[f];
    }
    // A minor deposit, now and then: never iridium near home, and never
    // iron with copper (or copper with iron). Of the ores it may be, the
    // one whose nearest field (or minor deposit) is furthest away, so it
    // fills a gap; the one with the fewest minor deposits yet if that's a
    // tie, and then by chance.
    const std::vector<std::vector<int>> hops_between = all_hops(sectors);
    std::vector<int> minors(static_cast<std::size_t>(kRawResourceCount), 0);
    for (int i = 1; i < n; ++i) {
        if (!rng.chance(0.4f))
            continue;
        Sector& s = sectors[static_cast<std::size_t>(i)];
        const ItemKind field = *s.field;
        int best = -1;
        std::tuple<int, int, int> best_score{};
        for (int r = 0; r < kRawResourceCount; ++r) {
            const ItemKind kind = kRawResources[r];
            const bool metals = (kind == IronOre || kind == CopperOre) && (field == IronOre || field == CopperOre);
            if (kind == field || metals || (kind == IridiumOre && is_safe[static_cast<std::size_t>(i)]))
                continue;
            int nearest = n;
            for (int j = 0; j < n; ++j)
                if (j != i && sectors[static_cast<std::size_t>(j)].reserves[static_cast<std::size_t>(r)] > 0)
                    nearest = std::min(nearest, hops_between[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
            const std::tuple<int, int, int> score{nearest, -minors[static_cast<std::size_t>(r)], rng.range(0, 1000)};
            if (best < 0 || score > best_score) {
                best = r;
                best_score = score;
            }
        }
        if (best < 0)
            continue;
        s.reserves[static_cast<std::size_t>(best)] = kSectorReserves[static_cast<std::size_t>(best)];
        ++minors[static_cast<std::size_t>(best)];
    }

    map.visit(0);
    return map;
}
