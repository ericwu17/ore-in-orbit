// sector.h — the star map: the sectors of space the fleet can travel
// between, and what each one has to gather.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Sectors are linked to their neighbors; a ship jumps from one to a
// neighbor (see World::jump). Every sector is safe. Sector 0 is home, where
// a game starts, with every raw resource. Around home lie kSafeSectors more
// sectors (home's neighbors, then the nearest of theirs) with every raw
// resource too. Further out a sector may lack one resource or another.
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
// What the player knows: a sector a ship has been to is visited. It and
// its neighbors are known: shown on the map, with their resources.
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
    // the well-stocked sectors around home.
    static StarMap generate(std::uint64_t seed);

    int size() const { return static_cast<int>(sectors.size()); }
    const Sector& at(int i) const { return sectors[static_cast<std::size_t>(i)]; }
    Sector& at(int i) { return sectors[static_cast<std::size_t>(i)]; }
    const std::vector<Sector>& all() const { return sectors; }
    bool linked(int a, int b) const;
    // Visited, or next to a sector that is: shown on the map, with what's
    // there.
    bool known(int i) const;

    // What every sector together has left of each raw resource.
    Reserves total_left() const;

    // A ship arrived in `i`: visited from now on.
    void visit(int i);
};

// How many sectors StarMap::generate() makes.
constexpr int kStarMapSize = 24;
// How many sectors around home, home not counted, it stocks with every raw
// resource.
constexpr int kSafeSectors = 6;
