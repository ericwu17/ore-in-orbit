// world.h — World: owns all simulation state and drives it tick by tick.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Travel: a ship jumps from its sector to a linked one, at once, when every
// ion thruster its layout has is online and charged with fuel cells; the
// jump burns all their fuel. Every sector is safe.
//
// Collectors gather from their sector's reserves (see sector.h), and what
// runs out there is gone for good.
//
// What happens along the way (cargo landing, deliveries, jumps...)
// is recorded as events (see events.h), for the UI to take each frame.
#pragma once

#include "sim/events.h"
#include "sim/fleet.h"
#include "sim/game_types.h"
#include "sim/sector.h"
#include "sim/ship.h"

#include <cstdint>
#include <utility>
#include <vector>

// Why a jump did (or didn't) happen.
enum class JumpResult {
    Ok,
    NoSuchShip,
    NoSuchSector,
    NotLinked,        // not a neighbor of the ship's sector
    NoThrusters,
    NotCharged,       // some thruster isn't full of fuel
};

// A short player-facing explanation ("Not every thruster is charged", ...).
const char* describe(JumpResult result);

// The star map a World() is made with, for tests and anything else that
// needs the same map every time.
constexpr std::uint64_t kDefaultMapSeed = 1;

class World {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Tick current_tick = 0;
    StarMap map;
    Fleet fleet = Fleet::new_game();
    // What happened since the UI last looked (not saved).
    EventLog events;
    // Whether each ship's engines were ready to jump at the end of the last
    // tick, by ship id, to report them becoming ready (not saved: a
    // reloaded game starts watching afresh).
    std::vector<std::pair<int, bool>> ready_seen;
    // The whole map is shown (the debug menu; not saved).
    bool revealed = false;

    // Reports the ships whose engines just became ready to jump.
    void report_engines();

public:
    // A new game on the map kDefaultMapSeed makes.
    World() : World(kDefaultMapSeed) {}
    // A new game on the map `map_seed` makes.
    explicit World(std::uint64_t map_seed);

    // One fixed simulation step (kTicksPerSecond of them per real second).
    void advance_tick();

    Tick get_tick() const { return current_tick; }

    Fleet& get_fleet() { return fleet; }
    const Fleet& get_fleet() const { return fleet; }
    // The fleet's oldest ship (a new game's only one).
    Ship& flagship() { return fleet.flagship().ship; }
    const Ship& flagship() const { return fleet.flagship().ship; }

    const StarMap& get_map() const { return map; }
    // Whether sector `i` is shown on the map, with what's there: known (see
    // StarMap::known), or the map revealed.
    bool shown(int i) const;
    // Shows every sector (the debug menu), until the game is reloaded.
    void reveal_map() { revealed = true; }
    // Leaves `left` of each raw resource in sector `sector`, of those it
    // has, at most (the debug menu); one already run out stays so.
    void drain_sector(int sector, int left);
    // What happened since the last call, oldest first (see events.h).
    std::vector<Event> take_events() { return events.take(); }
    // The same, without taking them (the tests).
    const std::vector<Event>& peek_events() const { return events.peek(); }

    // Whether jump(ship, sector) would succeed.
    JumpResult can_jump(int ship, int sector) const;
    // Moves ship `ship` (an id) to `sector`, burning all its thrusters'
    // fuel; the sector is visited from now on.
    JumpResult jump(int ship, int sector);
};
