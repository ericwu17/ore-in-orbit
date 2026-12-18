// items.cpp — item names and ids, and item categories (see
// game_types.h).
#include "sim/game_types.h"

const char* item_name(ItemKind kind) {
    switch (kind) {
    case ItemKind::TransportBelt:     return "Transport belt";
    case ItemKind::ExpressBelt:       return "Express belt";
    case ItemKind::BeltTunnel:        return "Belt tunnel";
    case ItemKind::FilterSorter:      return "Filter sorter";
    case ItemKind::ReverseSorter:     return "Reverse sorter";
    case ItemKind::Junction:          return "Junction";
    case ItemKind::Router:            return "Router";
    case ItemKind::Unloader:          return "Unloader";
    case ItemKind::CargoHold:         return "Cargo hold";
    case ItemKind::Provider:          return "Provider";
    case ItemKind::AsteroidCollector: return "Asteroid collector";
    case ItemKind::TractorArray:      return "Tractor array";
    case ItemKind::SolarFurnace:      return "Solar furnace";
    case ItemKind::Refinery:          return "Refinery";
    case ItemKind::FabricatorMk1:     return "Fabricator Mk1";
    case ItemKind::FabricatorMk2:     return "Fabricator Mk2";
    case ItemKind::FabricatorMk3:     return "Fabricator Mk3";
    case ItemKind::IonThruster:       return "Ion thruster";
    case ItemKind::DockingPort:       return "Docking port";
    case ItemKind::IronOre:           return "Iron ore";
    case ItemKind::CopperOre:         return "Copper ore";
    case ItemKind::Silica:            return "Silica";
    case ItemKind::Carbon:            return "Carbon";
    case ItemKind::IridiumOre:        return "Iridium ore";
    case ItemKind::IronPlate:         return "Iron plate";
    case ItemKind::CopperPlate:       return "Copper plate";
    case ItemKind::Glass:             return "Glass";
    case ItemKind::Steel:             return "Steel";
    case ItemKind::Silicon:           return "Silicon";
    case ItemKind::IridiumPlate:      return "Iridium plate";
    case ItemKind::Plastic:           return "Plastic";
    case ItemKind::FuelCell:          return "Fuel cell";
    case ItemKind::Gear:              return "Gear";
    case ItemKind::Circuit:           return "Circuit";
    case ItemKind::StructuralFrame:   return "Structural frame";
    case ItemKind::AdvancedCircuit:   return "Advanced circuit";
    case ItemKind::Processor:         return "Processor";
    case ItemKind::Count:             break;
    }
    return "?";
}

// No default case, so a new ItemKind without an id is a -Wswitch error.
const char* item_id(ItemKind kind) {
    switch (kind) {
    case ItemKind::TransportBelt:     return "TransportBelt";
    case ItemKind::ExpressBelt:       return "ExpressBelt";
    case ItemKind::BeltTunnel:        return "BeltTunnel";
    case ItemKind::FilterSorter:      return "FilterSorter";
    case ItemKind::ReverseSorter:     return "ReverseSorter";
    case ItemKind::Junction:          return "Junction";
    case ItemKind::Router:            return "Router";
    case ItemKind::Unloader:          return "Unloader";
    case ItemKind::CargoHold:         return "CargoHold";
    case ItemKind::Provider:          return "Provider";
    case ItemKind::AsteroidCollector: return "AsteroidCollector";
    case ItemKind::TractorArray:      return "TractorArray";
    case ItemKind::SolarFurnace:      return "SolarFurnace";
    case ItemKind::Refinery:          return "Refinery";
    case ItemKind::FabricatorMk1:     return "FabricatorMk1";
    case ItemKind::FabricatorMk2:     return "FabricatorMk2";
    case ItemKind::FabricatorMk3:     return "FabricatorMk3";
    case ItemKind::IonThruster:       return "IonThruster";
    case ItemKind::DockingPort:       return "DockingPort";
    case ItemKind::IronOre:           return "IronOre";
    case ItemKind::CopperOre:         return "CopperOre";
    case ItemKind::Silica:            return "Silica";
    case ItemKind::Carbon:            return "Carbon";
    case ItemKind::IridiumOre:        return "IridiumOre";
    case ItemKind::IronPlate:         return "IronPlate";
    case ItemKind::CopperPlate:       return "CopperPlate";
    case ItemKind::Glass:             return "Glass";
    case ItemKind::Steel:             return "Steel";
    case ItemKind::Silicon:           return "Silicon";
    case ItemKind::IridiumPlate:      return "IridiumPlate";
    case ItemKind::Plastic:           return "Plastic";
    case ItemKind::FuelCell:          return "FuelCell";
    case ItemKind::Gear:              return "Gear";
    case ItemKind::Circuit:           return "Circuit";
    case ItemKind::StructuralFrame:   return "StructuralFrame";
    case ItemKind::AdvancedCircuit:   return "AdvancedCircuit";
    case ItemKind::Processor:         return "Processor";
    case ItemKind::Count:             break;
    }
    return "?";
}

ItemCategory item_category(ItemKind kind) {
    const int k = static_cast<int>(kind);
    if (is_building(kind))
        return ItemCategory::Placeable;
    if (k < static_cast<int>(ItemKind::IronPlate))
        return ItemCategory::RawResource;
    if (k < static_cast<int>(ItemKind::Gear))
        return ItemCategory::Material;
    return ItemCategory::Component;
}

// No default case, so a new ItemKind without a stack size is a -Wswitch
// error.
int stack_size(ItemKind kind) {
    switch (kind) {
    // Belts go down by the hundred; small logistics pieces often; machines
    // one at a time.
    case ItemKind::TransportBelt:     return 100;
    case ItemKind::ExpressBelt:       return 100;
    case ItemKind::BeltTunnel:        return 50;
    case ItemKind::FilterSorter:      return 50;
    case ItemKind::ReverseSorter:     return 50;
    case ItemKind::Junction:          return 50;
    case ItemKind::Router:            return 50;
    case ItemKind::Unloader:          return 20;
    case ItemKind::CargoHold:         return 20;
    case ItemKind::Provider:          return 10;
    case ItemKind::AsteroidCollector: return 10;
    case ItemKind::TractorArray:      return 5;
    case ItemKind::SolarFurnace:      return 10;
    case ItemKind::Refinery:          return 10;
    case ItemKind::FabricatorMk1:     return 10;
    case ItemKind::FabricatorMk2:     return 10;
    case ItemKind::FabricatorMk3:     return 5;
    // Never carried (part of a ship's layout).
    case ItemKind::IonThruster:       return 1;
    case ItemKind::DockingPort:       return 1;
    // Raw resources: bulky, so hauling them wants ships.
    case ItemKind::IronOre:           return 50;
    case ItemKind::CopperOre:         return 50;
    case ItemKind::Silica:            return 50;
    case ItemKind::Carbon:            return 50;
    case ItemKind::IridiumOre:        return 50;
    // Materials: a skiff's 100 iron plates are one stack.
    case ItemKind::IronPlate:         return 100;
    case ItemKind::CopperPlate:       return 100;
    case ItemKind::Glass:             return 100;
    case ItemKind::Steel:             return 100;
    case ItemKind::Silicon:           return 100;
    case ItemKind::IridiumPlate:      return 50;
    case ItemKind::Plastic:           return 100;
    // One stack is one jump of a skiff's two thrusters.
    case ItemKind::FuelCell:          return 20;
    case ItemKind::Gear:              return 100;
    case ItemKind::Circuit:           return 100;
    case ItemKind::StructuralFrame:   return 50;
    case ItemKind::AdvancedCircuit:   return 50;
    case ItemKind::Processor:         return 20;
    case ItemKind::Count:             break;
    }
    return 1;
}
