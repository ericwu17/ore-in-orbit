// ship_layout.cpp — the layout table (see ship_layout.h).
#include "sim/ship_layout.h"

#include "sim/ship.h"

#include <algorithm>

namespace {

// The column a bow or stern port's leftmost lane stands on, centered on the
// layout `width` cells wide (the layouts are symmetric), `shift` cells right.
int centered_port_x(int width, int shift) {
    return (width - kDockLanes) / 2 + shift;
}

// `layouts` as drawn, each moved down a row to make room for a row of hull
// kDockLanes wide jutting out above its bow, and given another below its
// stern: where its bow and stern ports stand.
std::vector<ShipLayout> with_bow_and_stern_ports(std::vector<ShipLayout> layouts) {
    for (ShipLayout& layout : layouts) {
        const GridSize drawn = layout_bounds(layout);
        for (HullRect& r : layout.hull)
            ++r.at.y;
        layout.bridge.y += 1;
        for (GridPos& e : layout.engines)
            ++e.y;
        layout.hull.push_back({{centered_port_x(drawn.w, 0), 0}, {kDockLanes, 1}});
        layout.hull.push_back({{centered_port_x(drawn.w, layout.stern_port_shift), drawn.h + 1}, {kDockLanes, 1}});
    }
    return layouts;
}

}  // namespace

const std::vector<ShipLayout>& all_layouts() {
    using enum ItemKind;
    // Each one: a bow tapering to the top, a wide body with the bridge in
    // its middle, and the engines along the stern, symmetric about the
    // middle. A column of hull kDockLanes high juts out from each side,
    // level with the bridge, for a docking port. (with_bow_and_stern_ports
    // adds the row of hull jutting out from the bow and the stern for the
    // other two.)
    static const std::vector<ShipLayout> layouts = with_bow_and_stern_ports({
        {"skiff",
         "Skiff",
         "A small, simple hull: room for a first factory.",
         {{{15, 0}, {12, 4}}, {{9, 4}, {24, 4}}, {{1, 8}, {40, 24}}, {{5, 32}, {32, 4}},
          {{0, 16}, {1, 4}}, {{41, 16}, {1, 4}}},
         {18, 15},
         {{11, 33}, {29, 33}},
         {{IronPlate, 100}, {CopperPlate, 40}, {Gear, 20}, {Circuit, 10}},
         std::nullopt,
         0},
        {"hauler",
         "Hauler",
         "Long and roomy, for long production lines.",
         {{{17, 0}, {16, 6}}, {{9, 6}, {32, 8}}, {{1, 14}, {48, 58}}, {{7, 72}, {36, 8}},
          {{0, 25}, {1, 4}}, {{49, 25}, {1, 4}}},
         {22, 24},
         {{12, 77}, {24, 77}, {36, 77}},
         {{IronPlate, 200}, {Steel, 60}, {Gear, 40}, {Circuit, 20}},
         tech_index("Hauler hull"),
         // Its middle engine stands where a centered stern port would: the
         // port goes between it and the right one instead.
         6},
        {"frigate",
         "Frigate",
         "A broad arrowhead with room for a big factory.",
         {{{31, 0}, {12, 8}}, {{23, 8}, {28, 10}}, {{13, 18}, {48, 12}}, {{1, 30}, {72, 30}}, {{9, 60}, {56, 12}},
          {{0, 37}, {1, 4}}, {{73, 37}, {1, 4}}},
         {34, 36},
         {{15, 69}, {27, 69}, {45, 69}, {57, 69}},
         {{Steel, 150}, {Circuit, 40}, {StructuralFrame, 30}, {AdvancedCircuit, 15}},
         tech_index("Frigate hull"),
         0},
        {"carrier",
         "Carrier",
         "A capital ship: nearly the whole build grid.",
         {{{37, 0}, {40, 10}}, {{17, 10}, {80, 14}}, {{1, 24}, {112, 60}}, {{13, 84}, {88, 12}},
          {{0, 45}, {1, 4}}, {{113, 45}, {1, 4}}},
         {54, 44},
         {{19, 93}, {35, 93}, {51, 93}, {61, 93}, {77, 93}, {93, 93}},
         {{Steel, 250}, {StructuralFrame, 60}, {IridiumPlate, 40}, {Processor, 10}},
         tech_index("Carrier hull"),
         0},
    });
    return layouts;
}

GridPos layout_port(const ShipLayout& layout, DockSide side) {
    const GridSize size = layout_bounds(layout);
    const int y = layout.bridge.y + (kBridgeSize - kDockLanes) / 2;
    switch (side) {
    case DockSide::Left:   return {0, y};
    case DockSide::Right:  return {size.w - 1, y};
    case DockSide::Top:    return {centered_port_x(size.w, 0), 0};
    case DockSide::Bottom: return {centered_port_x(size.w, layout.stern_port_shift), size.h - 1};
    }
    return {0, y};
}

Direction outward_of(DockSide side) {
    switch (side) {
    case DockSide::Left:   return Direction::West;
    case DockSide::Right:  return Direction::East;
    case DockSide::Top:    return Direction::North;
    case DockSide::Bottom: return Direction::South;
    }
    return Direction::West;
}

DockSide dock_side_facing(Direction outward) {
    for (const DockSide side : kDockSides)
        if (outward_of(side) == outward)
            return side;
    return DockSide::Left;
}

GridPos port_lane_step(DockSide side) {
    return side == DockSide::Left || side == DockSide::Right ? GridPos{0, 1} : GridPos{1, 0};
}

const ShipLayout& starter_layout() {
    return all_layouts().front();
}

const ShipLayout* find_layout(std::string_view id) {
    for (const ShipLayout& layout : all_layouts())
        if (layout.id == id)
            return &layout;
    return nullptr;
}

GridSize layout_bounds(const ShipLayout& layout) {
    GridSize size{0, 0};
    for (const HullRect& r : layout.hull)
        size = {std::max(size.w, r.at.x + r.size.w), std::max(size.h, r.at.y + r.size.h)};
    return size;
}

bool layout_has_hull(const ShipLayout& layout, GridPos p) {
    return std::any_of(layout.hull.begin(), layout.hull.end(), [&](const HullRect& r) {
        return p.x >= r.at.x && p.y >= r.at.y && p.x < r.at.x + r.size.w && p.y < r.at.y + r.size.h;
    });
}

int layout_hull_count(const ShipLayout& layout) {
    const GridSize size = layout_bounds(layout);
    int n = 0;
    for (int y = 0; y < size.h; ++y)
        for (int x = 0; x < size.w; ++x)
            n += layout_has_hull(layout, {x, y}) ? 1 : 0;
    return n;
}

GridPos layout_origin(const ShipLayout& layout) {
    const GridSize size = layout_bounds(layout);
    return {(kShipGridSize - size.w) / 2, (kShipGridSize - size.h) / 2};
}

GridPos layout_to_grid(const ShipLayout& layout, GridPos p) {
    const GridPos origin = layout_origin(layout);
    return {origin.x + p.x, origin.y + p.y};
}

bool layout_unlocked(const ShipLayout& layout, const Progress& progress) {
    return !layout.tech || progress.bought(*layout.tech);
}
