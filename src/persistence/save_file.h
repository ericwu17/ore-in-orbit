// save_file.h — one saved game as a JSON document: a short header (what the
// save list shows) and the whole World. The format, and all the code that
// knows it, is in save_file.cpp.
// Headless like the simulation: no imgui/SDL/OpenGL headers.
//
//   {
//     "format": "ore-in-orbit-save",
//     "version": 12,               (kSaveVersion)
//     "name": "Ship 1",
//     "saved_at": 1760000000,      (Unix seconds)
//     "played": 3600,              (ticks: a copy of the World's, for the list)
//     "world": { "tick": 3600, "rng": 12345,
//       "star_map": { "sectors": [ { "name": "Home", "x": 0, "y": 0, "neighbors": [1, 2],
//                                    "reserves": {...}, "threat": 0, "enemy": null,
//                                    "beaten": false, "visited": true }, ... ],
//                     "delivery_chains": [2, 5, 1, 4, 7] },
//       "fleet": {
//         "next_ship_id": 2,
//         "progress": { "delivery_seed": 98765,
//                       "deliveries": [ { "name": "Circuit wiring order", "chain": 1,
//                                         "wants": [ { "item": "Circuit", "count": 40 }, ... ],
//                                         "points": 5, "standing": false, "known": 0, "done": false,
//                                         "delivered": {...} }, ... ],
//                       "points": 12, "earned": 20, "techs": ["Steelworks"],
//                       "found_weapons": [...] },
//         "ships": [ { "id": 1, "name": "Flagship", "sector": 0,
//                      "ship": { "layout": "skiff", "buildings": [...] } } ],
//         "transfers": [ { "from": 1, "to": 2, "items": {...}, "arrives": 3900 } ] },
//       "engagements": [ { "sector": 3, "enemy": "Raider", "ship": {...}, "shots": [...] } ] }
//   }
#pragma once

#include "sim/game_types.h"
#include "sim/world.h"

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

// The version write_save() writes; read_save() reads it and those back to
// kOldestSaveVersion. Bump it
// when the format changes (or a building's footprint or a ship layout
// changes, which can leave saved ones overlapping or off their hull). An
// item or recipe removed needs none: loading leaves out what it doesn't
// recognize. But so a renamed one is lost from every save, unless loading
// also takes its old name (a recipe named after its output, as most are,
// is renamed with that item's display name). A new key whose absence means
// what older saves meant (none, off) can be optional instead, read with
// that default.
constexpr int kSaveVersion = 12;
// The oldest version read_save() still reads: 11, from before deliveries
// were made up per game, whose deliveries load from the table every game
// had then (and are written back as 12). A build from then refuses a 12
// with a clear message rather than misreading it.
constexpr int kOldestSaveVersion = 11;

// What the save list shows about a save, read without loading the World.
struct SaveHeader {
    std::string name;
    std::int64_t saved_at = 0;  // Unix seconds
    Tick played = 0;            // the World's tick when saved
};

void write_save(std::ostream& out, const std::string& name, std::int64_t saved_at, const World& world);

// The header alone. On failure, `error` says why.
std::optional<SaveHeader> read_save_header(std::istream& in, std::string& error);

struct LoadedSave {
    SaveHeader header;
    World world;
};
// The header and the World. On failure, `error` says why.
std::optional<LoadedSave> read_save(std::istream& in, std::string& error);
