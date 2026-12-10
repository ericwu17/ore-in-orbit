// events.h — what just happened in the simulation, for the presentation
// layer to react to (the UI plays sounds for them, see ui/ui_sound.h).
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// World records events as they happen, each tick, in its EventLog; the UI
// takes them once a frame (World::take_events). Nothing in the simulation
// reads them back, and they are not saved. A log nobody takes (the headless
// tests) keeps only the newest kCapacity.
#pragma once

#include "sim/game_types.h"

#include <cstddef>
#include <vector>

enum class EventKind {
    // The fleet.
    DeliveryComplete,   // delivery `delivery` complete, in sector `sector`
    CargoLanded,        // cargo pods landed at ship `ship`
    ThrustersCharged,   // every engine of ship `ship` charged: it can jump
    Jumped,             // ship `ship` jumped, setting out for sector `sector`
    Arrived,            // ship `ship` arrived in sector `sector`, at the end of a jump
    ResourceRunOut,     // the last of raw resource `item` in sector `sector` was gathered
    RouteStalled,       // ship `ship`'s route is stuck at its stop in sector `sector`, waiting on `item`
};

struct Event {
    EventKind kind = EventKind::DeliveryComplete;
    int ship = 0;        // the player's ship it concerns (an id), 0 for none
    int sector = -1;     // where it happened, -1 for nowhere in particular
    ItemKind item = ItemKind::IronOre;  // ResourceRunOut: what ran out; RouteStalled: what it waits on
    int delivery = -1;   // DeliveryComplete: which (an index into the fleet's Progress::deliveries())
};

class EventLog {
private:
    std::vector<Event> events;  // oldest first

public:
    // The most it keeps: past that, each new event drops the oldest.
    static constexpr std::size_t kCapacity = 256;

    void push(const Event& e) {
        if (events.size() >= kCapacity)
            events.erase(events.begin());
        events.push_back(e);
    }
    // Everything since the last take, oldest first; the log is left empty.
    std::vector<Event> take() {
        std::vector<Event> taken;
        taken.swap(events);
        return taken;
    }
    // What's in it, without taking it (the tests).
    const std::vector<Event>& peek() const { return events; }
};
