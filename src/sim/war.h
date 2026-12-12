// war.h — the war effort: the story the deliveries tell, and what they ask
// for. Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Home is at war, far off: the fighting is past the edge of the charted
// sectors, where the Navy holds the front, and it never comes near the
// factory-ship. Home's War Office turns to the factory-ship for the stores,
// ships and stations the front runs on: every delivery is taken at Home
// (kHomeSector), and every one is shipped out to the front.
//
// The war is told in acts (war_acts), one after another. Each act opens
// with a briefing from the War Office and posts its requisitions, written
// out by hand: goods for what Home is building next, from supply transports
// to the flagship that runs the supply fleet. Make every requisition of an
// act, in any order, and its report comes in and the next act opens. A
// requisition asking for something a tech unlocks waits for the tech.
//
// Beside the acts, from the start and for good, the War Office posts
// standing quotas, one line of goods each (quota_lines): one quota at a
// time per line, the next as soon as the last is made, sized to how much
// the player has earned and to what the map has left. They keep currency
// coming between acts, and once the last act is done, the war goes on
// through them. Some lines open only once an act is done.
//
// The war log lists the briefings and reports received so far
// (war_log): it is worked out from the deliveries made, so it has nothing
// of its own to save.
#pragma once

#include "sim/game_types.h"
#include "sim/recipes.h"

#include <cstddef>
#include <vector>

class Progress;

// The sector every delivery is taken in: home.
constexpr int kHomeSector = 0;

// One requisition of an act: what it's called, what it's for, and the
// goods it wants (what it pays follows from them: delivery_points).
struct Requisition {
    const char* name;
    const char* brief;
    std::vector<ItemStack> wants;
};

// One act of the war: its title, the War Office's briefing when it opens,
// its report when every requisition is made, and those.
struct WarAct {
    const char* name;
    const char* briefing;
    const char* report;
    std::vector<Requisition> requisitions;
};

// Every act, in order.
const std::vector<WarAct>& war_acts();
int war_act_count();
// What the War Office writes once the last act is done, after its report:
// the end of the story, and the game won.
const char* war_epilogue();

// A line of standing quotas: its name ("Fleet yards"), what it's for, the
// goods it may ask for (least advanced first: left to itself, a quota asks
// for the most advanced the player can make), and the act whose report
// opens it (-1: open from the start).
struct QuotaLine {
    const char* name;
    const char* blurb;
    std::vector<ItemKind> goods;
    int opens_after;
};

const std::vector<QuotaLine>& quota_lines();
int quota_line_count();

// One entry of the war log: an act's briefing, or its report.
struct Dispatch {
    int act;
    bool report;  // its report, not its briefing
    const char* title() const;
    const char* text() const;
    bool operator==(const Dispatch&) const = default;
};

// The dispatches received so far, oldest first: each act's briefing once it
// has opened, and its report once it's done.
std::vector<Dispatch> war_log(const Progress& progress);
// How many there are in all.
int war_dispatch_count();
