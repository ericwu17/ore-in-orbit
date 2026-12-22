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

#include <algorithm>
#include <cstddef>
#include <vector>

enum class EventKind {
    // The fleet.
    DeliveryComplete,   // delivery `delivery` complete, in sector `sector`
    ThrustersCharged,   // every engine of ship `ship` charged: it can jump
    Jumped,             // ship `ship` jumped, setting out for sector `sector`
    Arrived,            // ship `ship` arrived in sector `sector`, at the end of a jump
    // The player.
    GhostBuilt,         // a ghost on ship `ship` was built (see ghosts.h)
    MarkRemoved,        // a building marked on ship `ship` was removed
    // The star map.
    ReservesLow,        // sector `sector`'s `item` fell under a fifth of what it started with
    ReservesGone,       // sector `sector`'s `item` ran out
    // The tutorial (see tutorial.h).
    TutorialStepDone,   // every task of the tutorial's step was done
};

struct Event {
    EventKind kind = EventKind::DeliveryComplete;
    int ship = 0;        // the player's ship it concerns (an id), 0 for none
    int sector = -1;     // where it happened, -1 for nowhere in particular
    int delivery = -1;   // DeliveryComplete: which (an index into the fleet's Progress::deliveries())
    // GhostBuilt, MarkRemoved: the building's top-left cell on ship `ship`
    // (x, y), and its footprint as it faces (w, h).
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    ItemKind item = ItemKind::IronOre;  // ReservesLow, ReservesGone: the raw resource
};

class EventLog {
private:
    std::vector<Event> events;  // oldest first
    std::size_t pushed_ = 0;    // every event ever pushed

public:
    // The most it keeps: past that, each new event drops the oldest.
    static constexpr std::size_t kCapacity = 256;

    void push(const Event& e) {
        if (events.size() >= kCapacity)
            events.erase(events.begin());
        events.push_back(e);
        ++pushed_;
    }
    // How many events have been pushed, all told (taken or not).
    std::size_t pushed() const { return pushed_; }
    // The events pushed since pushed() was `then`, oldest first: as many of
    // them as it still holds.
    std::vector<Event> since(std::size_t then) const {
        const std::size_t n = std::min(pushed_ - then, events.size());
        return {events.end() - static_cast<std::ptrdiff_t>(n), events.end()};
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
