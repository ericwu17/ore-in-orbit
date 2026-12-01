// story.h — the Signal: the story the finite deliveries tell, and the
// Lantern it leads to.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// The Observatory hears a signal from beyond the charted sectors. Making
// the finite deliveries decodes it, one log entry each: the Observatory's
// chain finds where it comes from, the Electronics works' decodes what it
// says, and the Frontier outpost's turns up the pirates' part in it. The
// three threads can be followed in any order, and meet at the Lantern: an
// ancient automated factory-ship at the far edge of the map, whose beacon
// the signal is.
//
// The Lantern's sector is the one furthest from home in jumps (see
// lantern_sector); StarMap::generate puts a Dreadnought there, on guard. Once
// the Observatory's chain is done the sector is charted: shown on the map,
// though no ship has been near it. The last entry is unlocked by reaching
// it, with no enemy left there (lantern_reached).
//
// Everything here is worked out from what a game already holds (the
// deliveries made, the map), so there is nothing of its own to save.
#pragma once

#include <cstddef>
#include <vector>

class Progress;
class StarMap;

// What unlocks a log entry.
enum class SignalTrigger {
    Delivery,  // a finite chain's delivery made: `role` and `step`
    Lantern,   // the Lantern reached (lantern_reached)
};

struct SignalEntry {
    const char* title;
    const char* text;
    SignalTrigger trigger = SignalTrigger::Delivery;
    const char* role = nullptr;  // the chain's (chain_role), for a delivery
    int step = 0;                // its step, from 0
};

// Every log entry, in the order the log lists them: each thread in order,
// then the Lantern's.
const std::vector<SignalEntry>& signal_entries();

// The chain taking deliveries in a sector of role `role` ("Observatory"),
// or -1 if none.
int chain_of_role(const char* role);

// The Lantern's sector on `map`: the one furthest from home in jumps (the
// furthest out of those, on a tie), or -1 if the map is home alone.
int lantern_sector(const StarMap& map);

// Whether the Lantern's sector is charted: the Observatory's chain done.
bool lantern_charted(const Progress& progress);

// Whether the fleet has reached the Lantern: its sector visited, and no
// enemy there (its guard beaten, or none). Visiting is for good, and a
// guard can only be beaten from there, so once reached it stays so.
bool lantern_reached(const StarMap& map);

// Whether log entry `e` (a signal_entries index) is unlocked.
bool signal_unlocked(std::size_t e, const Progress& progress, bool reached);

// The unlocked entries, in log order.
std::vector<std::size_t> signal_log(const Progress& progress, bool reached);
