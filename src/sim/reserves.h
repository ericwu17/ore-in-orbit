// reserves.h — the raw resources sectors hold, and how much of each a
// sector starts with (see sector.h, where they're gathered from, and
// deliveries.h, whose standing orders are sized to what's left).
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
#pragma once

#include "sim/game_types.h"

#include <array>
#include <iterator>
#include <optional>

// The raw resources, the ones collectors gather, in ItemKind order: what a
// sector's reserves are listed by.
constexpr ItemKind kRawResources[] = {ItemKind::IronOre, ItemKind::CopperOre, ItemKind::Silica, ItemKind::Carbon,
                                      ItemKind::IridiumOre};
constexpr int kRawResourceCount = static_cast<int>(std::size(kRawResources));

// Where `kind` is in kRawResources, or nullopt if it isn't a raw resource.
std::optional<int> raw_resource_index(ItemKind kind);

// How many of each raw resource are left to gather in a sector, by
// kRawResources index. 0: run out (or never there).
using Reserves = std::array<int, kRawResourceCount>;

// What home starts with: enough of each to reach the "Escape velocity"
// delivery (weapons) with a factory of a fair size, a jump and a first
// fight's ammunition, and a margin over (see the readme's
// "Running out" section for the sums); and some of everything, iridium
// included, so no recipe is out of reach at home.
constexpr Reserves kHomeReserves = {7000, 1200, 1100, 1700, 1000};
// What a sector other than home starts with of each resource it has (none
// of the others): more than home.
constexpr Reserves kSectorReserves = {10'500, 1800, 1650, 2550, 1500};
