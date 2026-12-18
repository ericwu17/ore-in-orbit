// pack.h — Pack: the player's inventory, of kPlayerSlots slots, and their
// hand-crafting.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Every building is built from the pack, wherever the player builds, and
// removing one puts it back there with what it held (see Ship::stock, which
// the Fleet points at the pack). Only the player hand-crafts: from the
// pack's items, into the pack, one recipe at a time in the order queued; a
// finished craft waits until what it makes fits.
// The bridges keep inventories of their own, which belts fill, unloaders
// empty and the thrusters draw fuel from; the player moves items between
// those (and cargo holds) and the pack by hand, within reach (see
// World::take_items, World::put_items).
#pragma once

#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"

#include <cstddef>
#include <deque>
#include <memory>

// How many slots the player's inventory has (see Inventory).
constexpr int kPlayerSlots = 40;

class Pack {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Inventory inventory{kPlayerSlots};
    std::deque<CraftJob> queue;  // front is in progress
    // The fleet's: what's unlocked to hand-craft.
    std::shared_ptr<Progress> progress = std::make_shared<Progress>();
    // What its finished crafts have made, by item, since the game was
    // started or loaded (not saved: the tutorial watches it).
    Inventory hand_crafted;

public:
    Inventory& get_inventory() { return inventory; }
    const Inventory& get_inventory() const { return inventory; }
    const Progress& get_progress() const { return *progress; }
    // Follows `shared` from now on, instead of the progress it had.
    void share_progress(std::shared_ptr<Progress> shared) { progress = std::move(shared); }

    // Whether queue_craft(recipe) would succeed now.
    bool can_hand_craft(const Recipe& recipe) const;
    // Takes the recipe's inputs from the inventory and queues it; false (and
    // no change) if it isn't hand-craftable, isn't unlocked yet or the inputs
    // aren't there.
    bool queue_craft(const Recipe& recipe);
    // Drops queued job `index`, refunding its inputs; false if there is none.
    bool cancel_craft(std::size_t index);
    const std::deque<CraftJob>& craft_queue() const { return queue; }
    // Whether the front craft is done but waits for room for what it makes.
    bool craft_waits_for_room() const;
    // How many of `kind` its finished crafts have made since the game was
    // started or loaded.
    int hand_crafted_count(ItemKind kind) const { return hand_crafted.count(kind); }

    // Advances the front craft job; a finished one puts its outputs in the
    // inventory, once they fit.
    void tick();
};
