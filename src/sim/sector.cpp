// sector.cpp — the star map and generating it (see sector.h).
#include "sim/sector.h"

#include "sim/deliveries.h"
#include "sim/rng.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <iterator>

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

bool StarMap::known(int i) const {
    if (at(i).visited)
        return true;
    for (const int n : at(i).neighbors)
        if (at(n).visited)
            return true;
    return false;
}

Reserves StarMap::total_left() const {
    Reserves left{};
    for (const Sector& s : sectors)
        for (std::size_t r = 0; r < left.size(); ++r)
            left[r] += s.reserves[r];
    return left;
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

    // Names, resources, and threat growing with the distance from home.
    for (int i = 1; i < n; ++i) {
        Sector& s = sectors[static_cast<std::size_t>(i)];
        const float far = distance(s, home) / kMapRadius;  // 0 to 1
        for (bool unique = false; !unique;) {
            s.name = make_name(rng);
            unique = std::none_of(sectors.begin(), sectors.begin() + i,
                                  [&](const Sector& other) { return other.name == s.name; });
        }
        // Each resource, likely; iridium less so near home. Two at least.
        s.threat = std::clamp(static_cast<int>(far * 5.0f + rng.unit() * 1.2f - 0.3f), 0, kMaxThreat);
        // An enemy, more likely the higher the threat.
        if (s.threat > 0 && rng.chance(0.5f + 0.1f * static_cast<float>(s.threat))) {
            const std::vector<EnemyClass> classes = enemies_for_threat(s.threat);
            s.enemy = classes[static_cast<std::size_t>(rng.range(0, static_cast<int>(classes.size()) - 1))];
        }
    }
    // Everything home lacks, or will run out of, is a jump away: each raw
    // resource in at least one of home's neighbors (the nearest of them,
    // if none has it).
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
    for (const int i : safe) {
        Sector& s = sectors[static_cast<std::size_t>(i)];
        s.threat = 0;
        s.enemy.reset();
    }

    // Fields. The safe sectors share out iron, copper, silica and carbon
    // (the nearest four one each, in an order of the seed's), then iron
    // and carbon again, the ores needed most; the rest, by chance, with
    // iridium likelier the further out.
    using enum ItemKind;
    std::vector<ItemKind> safe_fields = {IronOre, CopperOre, Silica, Carbon};
    std::vector<ItemKind> more_fields = {IronOre, Carbon};
    const auto shuffle = [&](std::vector<ItemKind>& v) {
        for (std::size_t k = v.size(); k > 1; --k)
            std::swap(v[k - 1], v[static_cast<std::size_t>(rng.range(0, static_cast<int>(k) - 1))]);
    };
    shuffle(safe_fields);
    shuffle(more_fields);
    safe_fields.insert(safe_fields.end(), more_fields.begin(), more_fields.end());
    for (int i = 1; i < n; ++i) {
        Sector& s = sectors[static_cast<std::size_t>(i)];
        const auto place = std::find(safe.begin(), safe.end(), i);
        ItemKind field = IronOre;
        if (place != safe.end() && static_cast<std::size_t>(place - safe.begin()) < safe_fields.size()) {
            field = safe_fields[static_cast<std::size_t>(place - safe.begin())];
        } else {
            const float far = distance(s, home) / kMapRadius;  // 0 to 1
            if (rng.chance(0.15f + far * 0.35f))
                field = IridiumOre;
            else
                field = kRawResources[static_cast<std::size_t>(rng.range(0, 3))];
        }
        s.field = field;
        const auto f = static_cast<std::size_t>(*raw_resource_index(field));
        s.reserves[f] = kFieldReserveFactor * kSectorReserves[f];
        // A minor one, now and then: never iridium in a safe sector, and
        // never iron with copper (or copper with iron).
        if (rng.chance(0.4f)) {
            std::vector<int> minor;
            for (int r = 0; r < kRawResourceCount; ++r) {
                const ItemKind kind = kRawResources[r];
                const bool metals = (kind == IronOre || kind == CopperOre) && (field == IronOre || field == CopperOre);
                if (kind != field && !metals && !(kind == IridiumOre && place != safe.end()))
                    minor.push_back(r);
            }
            const auto r = static_cast<std::size_t>(minor[static_cast<std::size_t>(
                rng.range(0, static_cast<int>(minor.size()) - 1))]);
            s.reserves[r] = kSectorReserves[r];
        }
    }
    // At least two iridium fields on every map: the nearest threatened
    // sectors without one, if chance made too few.
    const auto iridium = [](const Sector& sector) { return sector.field == IridiumOre; };
    while (std::count_if(sectors.begin(), sectors.end(), iridium) < 2) {
        int j = 1;
        while (j < n && (std::find(safe.begin(), safe.end(), j) != safe.end() ||
                         iridium(sectors[static_cast<std::size_t>(j)])))
            ++j;
        if (j >= n)
            break;
        Sector& s = sectors[static_cast<std::size_t>(j)];
        s.reserves = Reserves{};
        s.field = IridiumOre;
        const auto f = static_cast<std::size_t>(*raw_resource_index(IridiumOre));
        s.reserves[f] = kFieldReserveFactor * kSectorReserves[f];
    }

    map.visit(0);
    return map;
}
