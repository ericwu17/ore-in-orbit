#include "sim/player.h"

#include <algorithm>
#include <cstdint>

namespace {

// Turns `p` (a point, not a cell) `turns` quarters clockwise about the
// origin: as turn_cell does for the cells' corners.
UnitPos turn_point(UnitPos p, int turns) {
    switch (((turns % 4) + 4) % 4) {
    case 1:  return {-p.y, p.x};
    case 2:  return {-p.x, -p.y};
    case 3:  return {p.y, -p.x};
    default: return p;
    }
}

// Rounds `a / b` down (b > 0).
int floor_div(int a, int b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

const GroupMember* member_of(const std::vector<GroupMember>& view, int id) {
    for (const GroupMember& m : view)
        if (m.id == id)
            return &m;
    return nullptr;
}

// The ship of `view` with hull under frame point `v`, if any.
const GroupMember* ship_under(const Fleet& fleet, const std::vector<GroupMember>& view, UnitPos v) {
    for (const GroupMember& m : view) {
        const FleetShip* s = fleet.find(m.id);
        if (s && s->ship.has_hull(cell_of(local_point(m.at, v))))
            return &m;
    }
    return nullptr;
}

}  // namespace

UnitPos place_point(const Placement& at, UnitPos p) {
    const UnitPos turned = turn_point(p, at.turns);
    return {turned.x + at.offset.x * kPlayerUnits, turned.y + at.offset.y * kPlayerUnits};
}

UnitPos local_point(const Placement& at, UnitPos v) {
    return turn_point({v.x - at.offset.x * kPlayerUnits, v.y - at.offset.y * kPlayerUnits}, 4 - at.turns);
}

GridPos cell_of(UnitPos p) {
    return {floor_div(p.x, kPlayerUnits), floor_div(p.y, kPlayerUnits)};
}

Player spawn_player(const Fleet& fleet, int ship) {
    Player player;
    player.ship = ship;
    const FleetShip* s = fleet.find(ship);
    if (!s || !s->ship.get_layout())
        return player;
    const GridPos bridge = layout_to_grid(*s->ship.get_layout(), s->ship.get_layout()->bridge);
    // The middle of the bridge's bottom edge, half a cell below it; or the
    // bridge's middle.
    const UnitPos below{(bridge.x + kBridgeSize / 2) * kPlayerUnits, (bridge.y + kBridgeSize) * kPlayerUnits + kPlayerUnits / 2};
    const UnitPos middle{(bridge.x + kBridgeSize / 2) * kPlayerUnits, (bridge.y + kBridgeSize / 2) * kPlayerUnits};
    const std::vector<GroupMember> alone{{ship, Placement{}}};
    player.at = can_stand(fleet, alone, below) ? below : middle;
    return player;
}

bool can_stand(const Fleet& fleet, const std::vector<GroupMember>& view, UnitPos v) {
    const int h = kPlayerHalfSize;
    for (const UnitPos corner : {UnitPos{v.x - h, v.y - h}, UnitPos{v.x + h, v.y - h}, UnitPos{v.x - h, v.y + h},
                                 UnitPos{v.x + h, v.y + h}})
        if (!ship_under(fleet, view, corner))
            return false;
    return true;
}

void walk(Player& player, const Fleet& fleet, int dx, int dy) {
    dx = std::clamp(dx, -1, 1);
    dy = std::clamp(dy, -1, 1);
    if (dx == 0 && dy == 0)
        return;
    if (!fleet.find(player.ship))
        return;
    const std::vector<GroupMember> view = fleet.group_view(player.ship);
    const GroupMember* own = member_of(view, player.ship);
    if (!own)
        return;
    const int speed = dx != 0 && dy != 0 ? kPlayerDiagonalSpeed : kPlayerSpeed;
    UnitPos v = place_point(own->at, player.at);
    // Each way on its own, so a slant into an edge slides along it; a step
    // that would leave the hull goes as far as it can.
    const auto try_step = [&](UnitPos step) {
        for (int k = speed; k > 0; k = k / 2) {
            const UnitPos to{v.x + step.x * k, v.y + step.y * k};
            if (can_stand(fleet, view, to)) {
                v = to;
                return;
            }
        }
    };
    if (dx != 0)
        try_step({dx, 0});
    if (dy != 0)
        try_step({0, dy});

    const GroupMember* under = ship_under(fleet, view, v);
    if (!under)
        under = own;
    player.ship = under->id;
    player.at = local_point(under->at, v);
    // Facing: the way walked (the larger part, on a diagonal: down or up),
    // turned into the ship's own frame.
    const Direction way = dy < 0 ? Direction::North : dy > 0 ? Direction::South : dx > 0 ? Direction::East : Direction::West;
    player.facing = turn_direction(way, 4 - under->at.turns);
}

std::optional<UnitPos> player_on(const Player& player, const Fleet& fleet, int ship) {
    if (!fleet.find(player.ship))
        return std::nullopt;
    const std::vector<GroupMember> view = fleet.group_view(player.ship);
    const GroupMember* own = member_of(view, player.ship);
    const GroupMember* target = member_of(view, ship);
    if (!own || !target)
        return std::nullopt;
    return local_point(target->at, place_point(own->at, player.at));
}

bool reaches(const Player& player, const Fleet& fleet, int ship, GridPos min, GridSize size) {
    return reach_distance(player, fleet, ship, min, size).has_value();
}

std::optional<std::int64_t> reach_distance(const Player& player, const Fleet& fleet, int ship, GridPos min,
                                           GridSize size) {
    const std::optional<UnitPos> p = player_on(player, fleet, ship);
    if (!p)
        return std::nullopt;
    const std::int64_t nx = std::clamp(p->x, min.x * kPlayerUnits, (min.x + size.w) * kPlayerUnits);
    const std::int64_t ny = std::clamp(p->y, min.y * kPlayerUnits, (min.y + size.h) * kPlayerUnits);
    const std::int64_t ddx = nx - p->x;
    const std::int64_t ddy = ny - p->y;
    const std::int64_t reach = static_cast<std::int64_t>(kPlayerReach) * kPlayerUnits;
    const std::int64_t d2 = ddx * ddx + ddy * ddy;
    if (d2 > reach * reach)
        return std::nullopt;
    return d2;
}
