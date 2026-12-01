// story.cpp — the Signal's log entries and the Lantern (see story.h).
#include "sim/story.h"

#include "sim/deliveries.h"
#include "sim/sector.h"

#include <cstring>
#include <deque>

const std::vector<SignalEntry>& signal_entries() {
    // Each thread fits the deliveries it follows: the Observatory's lenses,
    // focus crystals, advanced circuits and iridium; the Electronics
    // works' circuits, boards and processors; the Frontier outpost's steel
    // and frames. Each reads on from the one before it in its thread, and
    // none leans on another thread's, which may come later.
    static const std::vector<SignalEntry> entries = {
        {"Static",
         "The new lenses are in, and the first sky survey came back wrong. A pulse every 4.2 seconds, from "
         "beyond the charted sectors. Not a star, not a pulsar: too patient for either.",
         SignalTrigger::Delivery, "Observatory", 0},
        {"Three mirrors",
         "With focus crystals fitted, the array can split the pulse. It arrives three times, from three "
         "directions, a few milliseconds apart. Something out there is bouncing this signal across the "
         "cluster on purpose.",
         SignalTrigger::Delivery, "Observatory", 1},
        {"Triangulation",
         "The new boards traced each echo back to its mirror: relay buoys, centuries old, still turning. "
         "Drawn back from all three, the lines cross at one point, at the far edge of the map.",
         SignalTrigger::Delivery, "Observatory", 2},
        {"The source",
         "Iridium mirrors brought the crossing point into focus. There is a ship there, larger than anything "
         "the Shipyard has ever built, and it is still transmitting. The crews have started calling it the "
         "Lantern. Its sector is now on your star map.",
         SignalTrigger::Delivery, "Observatory", 3},
        {"A header",
         "The works ran the Observatory's recording through the new circuits. The pulse isn't noise: it's a "
         "header, the same 64 bits over and over, like a ship hailing on an open channel.",
         SignalTrigger::Delivery, "Electronics works", 0},
        {"A manifest",
         "Under the header is a body, and the body is a list. Ore, by kind and tonnage: iron, copper, silica, "
         "carbon, iridium. The tonnages are enormous, and every line ends in the same word: delivered.",
         SignalTrigger::Delivery, "Electronics works", 1},
        {"Return vector",
         "The advanced boards cracked the last block: a set of coordinates, and an order to whoever hears it. "
         "Return. The signal isn't a call for help. It's calling something home.",
         SignalTrigger::Delivery, "Electronics works", 2},
        {"Unit count",
         "The processors rebuilt the sender's registry. Mining units, numbered 1 to 512, every one marked "
         "lost but one. The last one's entry describes a factory-ship: hull, bridge, collectors. It fits ours.",
         SignalTrigger::Delivery, "Electronics works", 3},
        {"Scrap trade",
         "The outpost's quartermaster says the pirates trade in weapons none of them can build. Lasers, flak, "
         "missiles: all old, all refitted by hand. Nobody out here knows where they come from, or how to make "
         "more.",
         SignalTrigger::Delivery, "Frontier outpost", 0},
        {"Under the paint",
         "A salvaged laser came in with the frames. Under three coats of pirate paint, its housing carries a "
         "mark: the same pattern as the pulse the Observatory keeps hearing.",
         SignalTrigger::Delivery, "Frontier outpost", 1},
        {"The wreck field",
         "A captured scavenger talked. The pirates strip their guns from a field of wreckage around a hull too "
         "big to move, far out past the last beacons. They say it hums. They say the guns are all it gives up.",
         SignalTrigger::Delivery, "Frontier outpost", 2},
        {"Old ore",
         "The outpost's assayers dated the tailings in the outer belts. Every sector in the cluster was mined "
         "before, long before any colony came. That's why the reserves run dry so fast: we are taking what "
         "something else left behind.",
         SignalTrigger::Delivery, "Frontier outpost", 3},
        {"Welcome home",
         "With its guard gone, the Lantern's docking lights came on as the fleet arrived. Its bridge sent one "
         "line, then went quiet: \"Harvest complete. Awaiting return of all units. Unit count: 1. Welcome "
         "home.\" Its core is dormant. Waking it will take parts the fleet has never made in bulk.",
         SignalTrigger::Lantern},
    };
    return entries;
}

int chain_of_role(const char* role) {
    for (int c = 0; c < kDeliveryChains; ++c)
        if (std::strcmp(chain_role(c), role) == 0)
            return c;
    return -1;
}

int lantern_sector(const StarMap& map) {
    const int n = map.size();
    std::vector<int> hops(static_cast<std::size_t>(n), -1);
    hops[0] = 0;
    for (std::deque<int> queue{0}; !queue.empty(); queue.pop_front())
        for (const int j : map.at(queue.front()).neighbors)
            if (hops[static_cast<std::size_t>(j)] < 0) {
                hops[static_cast<std::size_t>(j)] = hops[static_cast<std::size_t>(queue.front())] + 1;
                queue.push_back(j);
            }
    // The index grows outward from home (see StarMap::generate), so the
    // last of the furthest is the furthest out of them.
    int best = -1;
    for (int i = 1; i < n; ++i)
        if (best < 0 || hops[static_cast<std::size_t>(i)] >= hops[static_cast<std::size_t>(best)])
            best = i;
    return best;
}

namespace {

// Whether chain `role`'s opening delivery at `step` is made.
bool step_done(const Progress& progress, const char* role, int step) {
    const int chain = chain_of_role(role);
    if (chain < 0)
        return false;
    const std::vector<std::size_t> in_chain = progress.chain_deliveries(chain);
    return step >= 0 && static_cast<std::size_t>(step) < in_chain.size() &&
           progress.done(in_chain[static_cast<std::size_t>(step)]);
}

}  // namespace

bool lantern_charted(const Progress& progress) {
    return step_done(progress, "Observatory", kFiniteChainLength - 1);
}

bool lantern_reached(const StarMap& map) {
    const int i = lantern_sector(map);
    return i >= 0 && map.at(i).visited && !map.at(i).hostile();
}

bool signal_unlocked(std::size_t e, const Progress& progress, bool reached) {
    const std::vector<SignalEntry>& entries = signal_entries();
    if (e >= entries.size())
        return false;
    const SignalEntry& entry = entries[e];
    switch (entry.trigger) {
    case SignalTrigger::Delivery: return step_done(progress, entry.role, entry.step);
    case SignalTrigger::Lantern:  return reached;
    }
    return false;
}

std::vector<std::size_t> signal_log(const Progress& progress, bool reached) {
    std::vector<std::size_t> log;
    for (std::size_t e = 0; e < signal_entries().size(); ++e)
        if (signal_unlocked(e, progress, reached))
            log.push_back(e);
    return log;
}
