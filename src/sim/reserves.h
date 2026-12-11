// reserves.h — the raw resources sectors hold, and how much of each a
// sector starts with (see sector.h, where they're gathered from, and
// deliveries.h, whose quotas are sized to what's left).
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

// What home starts with: a starter stock, enough for the first acts'
// requisitions, a small fleet of Skiffs built at home (to learn the game on
// before any ship leaves) and the fuel for the first jumps, and no
// iridium. Home is the fleet's harbor, where every delivery is taken, not
// its mine: past the first acts, ore comes from the sectors around it (see
// sector.h), each with its own field.
constexpr Reserves kHomeReserves = {7500, 1750, 1600, 2500, 0};
// What a sector other than home holds of an ore it has as its minor one.
// Its field (its main ore) holds kFieldReserveFactor times as much.
constexpr Reserves kSectorReserves = {10'500, 1800, 1650, 2550, 1500};
constexpr int kFieldReserveFactor = 4;
