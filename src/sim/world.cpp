// world.cpp — the simulation step, and travel between sectors (see
// world.h).
#include "sim/world.h"

#include <algorithm>
#include <utility>

const char* describe(JumpResult result) {
    switch (result) {
    case JumpResult::Ok:              return "Ok";
    case JumpResult::NoSuchShip:      return "No such ship";
    case JumpResult::NoSuchSector:    return "No such sector";
    case JumpResult::NotLinked:       return "Only a sector linked to this one is in reach";
    case JumpResult::NoThrusters:     return "Needs ion thrusters";
    case JumpResult::NotCharged:      return "Not every ion thruster is charged with fuel cells";
    }
    return "?";
}

namespace {

// Every engine charged (and at least one): ready to jump.
bool engines_ready(const Ship& ship) {
    const std::vector<const Thruster*> thrusters = ship.thrusters();
    return !thrusters.empty() &&
           std::all_of(thrusters.begin(), thrusters.end(), [](const Thruster* t) { return t->charged(); });
}

}  // namespace

World::World(std::uint64_t map_seed) : map(StarMap::generate(map_seed)) {
    // The first quotas, fitted to what the map holds.
    fleet.get_progress().set_supply(map.total_left());
}

bool World::shown(int i) const {
    return revealed || map.known(i);
}

void World::report_engines() {
    std::erase_if(ready_seen, [&](const std::pair<int, bool>& seen) { return !fleet.find(seen.first); });
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        const bool ready = engines_ready(s->ship);
        const auto seen = std::find_if(ready_seen.begin(), ready_seen.end(),
                                       [&](const std::pair<int, bool>& r) { return r.first == s->id; });
        if (seen == ready_seen.end()) {
            ready_seen.emplace_back(s->id, ready);
            continue;
        }
        if (ready && !seen->second)
            events.push({.kind = EventKind::ThrustersCharged, .ship = s->id, .sector = s->sector});
        seen->second = ready;
    }
}

void World::advance_tick() {
    ++current_tick;

    // Deliveries complete as the fleet ticks (its providers hand items
    // over). Resources run out as they do (collectors gather from their sector's
    // reserves): what was left before, to tell.
    std::vector<std::pair<int, Reserves>> before;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        if (std::none_of(before.begin(), before.end(), [&](const auto& b) { return b.first == s->sector; }))
            before.emplace_back(s->sector, map.at(s->sector).reserves);
    fleet.tick(current_tick, events, &map);
    for (const auto& [sector, was] : before)
        for (int r = 0; r < kRawResourceCount; ++r) {
            const auto i = static_cast<std::size_t>(r);
            if (was[i] > 0 && map.at(sector).reserves[i] == 0)
                events.push({.kind = EventKind::ResourceRunOut, .sector = sector, .item = kRawResources[r]});
        }
    report_engines();
}

void World::drain_sector(int sector, int left) {
    if (sector < 0 || sector >= map.size())
        return;
    for (int& r : map.at(sector).reserves)
        r = std::min(r, std::max(left, 0));
}

JumpResult World::can_jump(int ship, int sector) const {
    const FleetShip* s = fleet.find(ship);
    if (!s)
        return JumpResult::NoSuchShip;
    if (sector < 0 || sector >= map.size())
        return JumpResult::NoSuchSector;
    if (!map.linked(s->sector, sector))
        return JumpResult::NotLinked;
    const std::vector<const Thruster*> thrusters = s->ship.thrusters();
    if (thrusters.empty())
        return JumpResult::NoThrusters;
    if (!std::all_of(thrusters.begin(), thrusters.end(), [](const Thruster* t) { return t->charged(); }))
        return JumpResult::NotCharged;
    return JumpResult::Ok;
}

JumpResult World::jump(int ship, int sector) {
    const JumpResult result = can_jump(ship, sector);
    if (result != JumpResult::Ok)
        return result;
    FleetShip& s = *fleet.find(ship);
    s.ship.burn_thrusters();
    s.sector = sector;
    map.visit(sector);
    events.push({.kind = EventKind::Jumped, .ship = ship, .sector = sector});
    return JumpResult::Ok;
}
