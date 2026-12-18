// test_inventory.cpp — headless tests for slot inventories (building.h,
// pack.h): stacks and slots, a full bridge refusing belts, taking and
// putting by hand only what fits, a removal refused while the player's
// inventory is full, a craft waiting for room, and an over-full save.
#include "persistence/save_file.h"
#include "sim/building.h"
#include "sim/fleet.h"
#include "sim/pack.h"
#include "sim/player.h"
#include "sim/recipes.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include <cassert>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>

namespace {

std::string save_text(const World& world) {
    std::ostringstream out;
    write_save(out, "Test ship", 1'700'000'000, world);
    return out.str();
}

std::optional<LoadedSave> load_text(const std::string& text, std::string& error) {
    std::istringstream in(text);
    return read_save(in, error);
}

GridPos bridge_pos() {
    return layout_to_grid(starter_layout(), starter_layout().bridge);
}

// Fills `inv` with whole stacks of iron ore up to its last slot.
void fill_with_ore(Inventory& inv) {
    const int free = inv.slots() - inv.slots_used();
    inv.add(ItemKind::IronOre, free * stack_size(ItemKind::IronOre));
    assert(inv.slots_used() == inv.slots());
}

void test_slots() {
    Inventory inv(3);
    assert(inv.slots() == 3 && inv.slots_used() == 0);
    assert(stack_size(ItemKind::IronOre) == 50 && stack_size(ItemKind::IronPlate) == 100);
    assert(inv.room_for(ItemKind::IronOre) == 150);
    inv.add(ItemKind::IronOre, 51);  // a full stack and one
    assert(inv.slots_used() == 2);
    assert(inv.room_for(ItemKind::IronOre) == 49 + 50);
    assert(inv.room_for(ItemKind::IronPlate) == 100);
    assert(inv.fits({{ItemKind::IronPlate, 100}}) && !inv.fits({{ItemKind::IronPlate, 101}}));
    assert(inv.fits({{ItemKind::IronOre, 49}, {ItemKind::Gear, 100}}));
    assert(!inv.fits({{ItemKind::IronOre, 50}, {ItemKind::Gear, 1}}));
    // Over full (a refund given whatever the room): nothing more fits.
    inv.add(ItemKind::Gear, 1);
    inv.add(ItemKind::Circuit, 1);
    assert(inv.slots_used() == 4);
    assert(inv.room_for(ItemKind::Gear) == 0 && !inv.fits({{ItemKind::Gear, 1}}));
    // No slots, no limit.
    Inventory buffer;
    buffer.add(ItemKind::IronOre, 100000);
    assert(buffer.fits({{ItemKind::Steel, 100000}}) && buffer.room_for(ItemKind::Steel) > 100000);
}

void test_new_game_fits() {
    World world;
    const Inventory& pack = world.get_fleet().get_pack().get_inventory();
    const Inventory& bridge = world.flagship().inventory();
    assert(pack.slots() == kPlayerSlots && bridge.slots() == kBridgeSlots);
    assert(pack.slots_used() <= 10 && bridge.slots_used() <= 4);
}

// A full bridge takes nothing more from belts, and gives it when emptied.
void test_full_bridge_refuses() {
    World world;
    Bridge& bridge = world.flagship().get_bridge();
    fill_with_ore(bridge.get_inventory());
    assert(bridge.accepts(ItemKind::IronOre) == false);
    assert(!bridge.accepts(ItemKind::Gear));
    bridge.get_inventory().take(ItemKind::IronOre, 1);
    assert(bridge.accepts(ItemKind::IronOre) && !bridge.accepts(ItemKind::Gear));
}

// By hand, only what fits on the other side moves.
void test_take_and_put_what_fits() {
    World world;
    const int ship = world.get_fleet().flagship().id;
    Inventory& pack = world.get_fleet().get_pack().get_inventory();
    Inventory& bridge = world.flagship().inventory();
    const GridPos b = bridge_pos();
    // Room in the player's inventory for one partial stack of carbon only.
    bridge.add(ItemKind::Carbon, 200);
    fill_with_ore(pack);
    pack.take(ItemKind::IronOre, 50);
    pack.add(ItemKind::Carbon, 30);
    assert(world.take_items(ship, b, ItemKind::Carbon, 200) == 20);
    assert(pack.count(ItemKind::Carbon) == 50 && bridge.count(ItemKind::Carbon) == 180);
    assert(world.take_items(ship, b, ItemKind::Carbon, 1) == 0);
    // Putting fills what room the bridge has.
    fill_with_ore(bridge);
    bridge.take(ItemKind::IronOre, 10);
    assert(world.put_items(ship, b, ItemKind::IronOre, 100) == 10);
    // ...into a partial stack, but not a new one.
    assert(world.put_items(ship, b, ItemKind::Carbon, 10) == 10);
    assert(pack.count(ItemKind::IronPlate) > 0 && world.put_items(ship, b, ItemKind::IronPlate, 1) == 0);
}

// A removal needs room for the building and what it held.
void test_removal_needs_room() {
    World world;
    const int ship = world.get_fleet().flagship().id;
    Inventory& pack = world.get_fleet().get_pack().get_inventory();
    const GridPos at = cell_of(world.get_player().at);
    const GridPos hold{at.x + 2, at.y};
    assert(world.flagship().place(ItemKind::CargoHold, hold) == BuildResult::Ok);
    pack.add(ItemKind::Steel, 60);
    assert(world.put_items(ship, hold, ItemKind::Steel, 60) == 60);
    fill_with_ore(pack);
    assert(world.flagship().remove_building(hold) == BuildResult::InventoryFull);
    // Room for the hold, but not for the steel in it.
    pack.take(ItemKind::IronOre, 50);
    assert(world.flagship().remove_building(hold) == BuildResult::InventoryFull);
    assert(world.flagship().building_at(hold));
    pack.take(ItemKind::IronOre, 50);
    const int holds = pack.count(ItemKind::CargoHold);
    assert(world.flagship().remove_building(hold) == BuildResult::Ok);
    assert(pack.count(ItemKind::CargoHold) == holds + 1 && pack.count(ItemKind::Steel) == 60);
}

// A finished craft waits until what it makes fits.
void test_craft_waits_for_room() {
    World world;
    Pack& pack = world.get_fleet().get_pack();
    Inventory& inv = pack.get_inventory();
    const Recipe* gear = recipe_for(ItemKind::Gear);
    assert(gear);
    inv.add(ItemKind::IronPlate, 2);
    while (inv.count(ItemKind::Gear) > 0)
        inv.take(ItemKind::Gear);
    assert(pack.queue_craft(*gear));
    fill_with_ore(inv);
    for (Tick t = 0; t < gear->ticks + 5; ++t)
        pack.tick();
    assert(pack.craft_queue().size() == 1 && pack.craft_waits_for_room());
    assert(inv.count(ItemKind::Gear) == 0);
    inv.take(ItemKind::IronOre, 1);  // room for ore, not for a gear
    pack.tick();
    assert(pack.craft_waits_for_room());
    inv.take(ItemKind::IronOre, 49);
    pack.tick();
    assert(pack.craft_queue().empty() && inv.count(ItemKind::Gear) == 1);
}

// A save from before the slots, holding more than fits, loads over full.
void test_over_full_save_loads() {
    World world;
    world.flagship().inventory().add(ItemKind::IronOre, 50 * kBridgeSlots);
    std::string error;
    const std::optional<LoadedSave> loaded = load_text(save_text(world), error);
    assert(loaded && error.empty());
    const Inventory& bridge = loaded->world.flagship().inventory();
    assert(bridge.slots() == kBridgeSlots && bridge.slots_used() > kBridgeSlots);
    assert(bridge.count(ItemKind::IronOre) == 50 * kBridgeSlots);
    assert(!loaded->world.flagship().get_bridge().accepts(ItemKind::IronOre));
    assert(loaded->world.get_fleet().get_pack().get_inventory().slots() == kPlayerSlots);
}

}  // namespace

int main() {
    test_slots();
    test_new_game_fits();
    test_full_bridge_refuses();
    test_take_and_put_what_fits();
    test_removal_needs_room();
    test_craft_waits_for_room();
    test_over_full_save_loads();
    std::puts("test_inventory: all passed");
    return 0;
}
