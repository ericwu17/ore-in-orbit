// sector.h — the star map: the sectors of space the fleet can travel
// between, and what each one has to gather.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Sectors are linked to their neighbors; a ship jumps from one to a
// neighbor (see World::jump), and the jump takes time, more the further
// apart they are (travel_ticks). Every sector is safe. Sector 0 is home,
// where a game starts, with a starter stock of the common ores and no
// iridium. Around home lie kSafeSectors more sectors (home's neighbors,
// then the nearest of theirs), the well-stocked ones.
//
// Ore geography: every sector but home has one field, a rich deposit of
// one raw resource (kFieldReserveFactor times the usual reserves, gathered
// kFieldBonus% faster), and sometimes a minor one of another at the usual
// reserves; nothing else. Iron and copper never share a sector, so the
// simplest component, a circuit, takes ore from two places. Every map has
// the same number of fields of each ore (kFieldShares), spread so that
// fields of one ore lie as far apart as they can. The well-stocked sectors
// have a field each of iron, copper, silica and carbon between them;
// iridium fields lie further out. So a factory has to bring
// ore together from several places: haulers on freight routes (see
// fleet.h) are how.
//
// The deliveries (see deliveries.h, war.h) are all taken at home.
//
// Every sector's resources run out: each holds so many of each raw
// resource (its reserves), and every catch a collector makes there takes
// one. Once one is gone, it's gone for good: collectors aimed at it there
// stall, and the fleet has to go elsewhere for more, and haul what it
// makes there home. The other sectors hold more of what they have than
// home does.
//
// The whole map is on show from the start, every sector with its
// resources, for planning jumps and routes. A sector a ship has been to is
// visited (ringed on the map).
#pragma once

#include "sim/reserves.h"
#include "sim/game_types.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct Sector {
    std::string name;
    float x = 0.0f;  // where it is drawn on the map (home at 0, 0)
    float y = 0.0f;
    std::vector<int> neighbors;  // indices of the sectors linked to it
    // What's left to gather of each, from kHomeReserves (home) or
    // kSectorReserves (of what it has) down to 0.
    Reserves reserves{};
    // Its field: the raw resource it's rich in (none at home, and in saves
    // from before fields).
    std::optional<ItemKind> field;
    bool visited = false;

    // How many of `kind` are left to gather: 0 for a kind that isn't
    // gathered, or none of which is left there.
    int left(ItemKind kind) const;
};

class StarMap {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::vector<Sector> sectors;

public:
    // About kStarMapSize sectors scattered around home (sector 0, visited),
    // each linked to its nearest neighbors and all of them reachable, laid
    // out, named and stocked from `seed`: the same seed, the same map, with
    // the well-stocked sectors around home and the fields spread evenly.
    static StarMap generate(std::uint64_t seed);

    int size() const { return static_cast<int>(sectors.size()); }
    const Sector& at(int i) const { return sectors[static_cast<std::size_t>(i)]; }
    Sector& at(int i) { return sectors[static_cast<std::size_t>(i)]; }
    const std::vector<Sector>& all() const { return sectors; }
    bool linked(int a, int b) const;

    // What every sector together has left of each raw resource.
    Reserves total_left() const;
    // What sector `i` started with of `kind`: kHomeReserves at home,
    // kFieldReserveFactor times kSectorReserves for its field, and
    // kSectorReserves for anything else (its minor ore, if it has any of it).
    int started_with(int i, ItemKind kind) const;

    // The neighbor of `from` on a shortest path (fewest jumps) to `to`;
    // nullopt if `from` is `to`, or either isn't on the map.
    std::optional<int> next_hop(int from, int to) const;
    // How long a jump from `a` to `b` (neighbors) takes: kTicksPerSecond for
    // every unit of map distance between them, at least kMinTravelTicks.
    Tick travel_ticks(int a, int b) const;

    // A ship arrived in `i`: visited from now on.
    void visit(int i);
};

// How many sectors StarMap::generate() makes.
constexpr int kStarMapSize = 24;
// The shortest jump.
constexpr Tick kMinTravelTicks = 10 * kTicksPerSecond;
// How much faster collectors gather a sector's field (percent).
constexpr int kFieldBonus = 50;

// How many well-stocked sectors there are around home, home not counted:
// between them, a field of each common ore.
constexpr int kSafeSectors = 6;
// How the sectors other than home share out the fields, by kRawResources
// index (iron, copper, silica, carbon, iridium): of kStarMapSize - 1 = 23,
// 4 iron, 5 copper, 5 silica, 5 carbon and 4 iridium. With each field
// holding kFieldReserveFactor times kSectorReserves, which already allow
// for how much more iron the factory eats than anything else, that gives
// each ore about the same number of acts' worth.
constexpr int kFieldShares[] = {4, 5, 5, 5, 4};
