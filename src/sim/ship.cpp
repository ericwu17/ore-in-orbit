// ship.cpp — placement rules, the starting ship and moving items between
// buildings (see ship.h).
#include "sim/ship.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>

namespace {

// What the bridge inventory starts with (design: just enough for a first
// line: collectors feeding furnaces, belts back to the bridge, and a few
// plates to hand-craft the first gears and circuits; the rest is built).
constexpr ItemStack kStartInventory[] = {
    {ItemKind::TransportBelt, 60},
    {ItemKind::CargoHold, 1},
    {ItemKind::AsteroidCollector, 2},
    {ItemKind::SolarFurnace, 2},
    {ItemKind::FabricatorMk1, 1},
    {ItemKind::IronPlate, 20},
    {ItemKind::CopperPlate, 10},
    {ItemKind::BurstLaser, 1},
    // One provider, to make the first delivery with.
    {ItemKind::Provider, 1},
    // Fuel for the thrusters, which draw it from here: four jumps of the
    // skiff's two thrusters (a full charge, and three more here).
    {ItemKind::FuelCell, 4 * kThrusterCharge * 2},
};

}  // namespace

const char* describe(BuildResult result) {
    switch (result) {
    case BuildResult::Ok:               return "Ok";
    case BuildResult::OutOfBounds:      return "Outside the build grid";
    case BuildResult::NoHull:           return "Needs hull under every tile";
    case BuildResult::Occupied:         return "Something is already built there";
    case BuildResult::NoneInInventory:  return "None left in the bridge inventory";
    case BuildResult::NothingThere:     return "Nothing to remove there";
    case BuildResult::NotRemovable:     return "Part of the ship's layout: it can't be removed";
    case BuildResult::NoWeaponPort:     return "Weapons go over a free weapon port (the marked tiles)";
    case BuildResult::NoShieldPort:     return "Shield projectors go over a free shield port (the marked tiles)";
    case BuildResult::OnWeaponPort:     return "That's a weapon port: only a weapon goes over it";
    case BuildResult::OnShieldPort:     return "That's a shield port: only a shield projector goes over it";
    }
    return "?";
}

namespace {

constexpr std::size_t kGridSize = static_cast<std::size_t>(kShipGridSize);

// grid[y][x] for an in-bounds position.
template <typename Grid>
auto& at(Grid& grid, GridPos p) {
    return grid[static_cast<std::size_t>(p.y)][static_cast<std::size_t>(p.x)];
}

}  // namespace

Ship::Ship()
    : hull(kGridSize, std::vector<char>(kGridSize)),
      buildings(kGridSize),
      anchor(kGridSize, std::vector<std::optional<GridPos>>(kGridSize)) {
    // unique_ptr rows can't be copied from a prototype row like the others.
    for (auto& row : buildings)
        row.resize(kGridSize);
}

void Ship::set_hull(const ShipLayout& ship_layout) {
    layout = &ship_layout;
    const GridPos origin = layout_origin(ship_layout);
    const GridSize size = layout_bounds(ship_layout);
    for (int y = 0; y < size.h; ++y)
        for (int x = 0; x < size.w; ++x)
            if (layout_has_hull(ship_layout, {x, y}))
                at(hull, {origin.x + x, origin.y + y}) = 1;
}

Ship Ship::from_layout(const ShipLayout& ship_layout) {
    Ship ship;
    ship.set_hull(ship_layout);
    auto bridge = std::make_unique<Bridge>();
    ship.bridge = bridge.get();
    ship.add_building(layout_to_grid(ship_layout, ship_layout.bridge), std::move(bridge));
    for (const GridPos e : ship_layout.engines)
        ship.add_building(layout_to_grid(ship_layout, e), make_building(ItemKind::IonThruster, Direction::North));
    return ship;
}

Ship Ship::new_game() {
    Ship ship = from_layout(starter_layout());
    for (const ItemStack& s : kStartInventory)
        ship.inventory().add(s.kind, s.count);
    ship.refuel_thrusters();
    return ship;
}

bool Ship::in_bounds(GridPos p) const {
    return p.x >= 0 && p.y >= 0 && p.x < kShipGridSize && p.y < kShipGridSize;
}

bool Ship::has_hull(GridPos p) const {
    return in_bounds(p) && at(hull, p);
}

std::optional<GridPos> Ship::anchor_of(GridPos p) const {
    return in_bounds(p) ? at(anchor, p) : std::nullopt;
}

const Building* Ship::building_at(GridPos p) const {
    const std::optional<GridPos> a = anchor_of(p);
    return a ? at(buildings, *a).get() : nullptr;
}

const Building* Ship::building_anchored_at(GridPos p) const {
    return in_bounds(p) ? at(buildings, p).get() : nullptr;
}

Building* Ship::building_anchored_at(GridPos p) {
    return in_bounds(p) ? at(buildings, p).get() : nullptr;
}

void Ship::add_building(GridPos p, std::unique_ptr<Building> building) {
    const GridSize size = building->footprint();
    for (int y = p.y; y < p.y + size.h; ++y)
        for (int x = p.x; x < p.x + size.w; ++x) {
            std::optional<GridPos>& cell = at(anchor, {x, y});
            assert(!cell);
            cell = p;
        }
    const bool tunnel = dynamic_cast<const Tunnel*>(building.get()) != nullptr;
    at(buildings, p) = std::move(building);
    placed.push_back(p);
    if (tunnel)
        link_tunnels();
}

std::optional<GridPos> Ship::tunnel_along(GridPos p, Direction way, Direction facing) const {
    for (int i = 0; i < kTunnelRange; ++i) {
        p = neighbor(p, way);
        const auto* tunnel = dynamic_cast<const Tunnel*>(building_at(p));
        if (tunnel && tunnel->facing() == facing)
            return p;
    }
    return std::nullopt;
}

void Ship::link_tunnels() {
    std::vector<GridPos> tunnels;
    for (const GridPos p : placed)
        if (auto* tunnel = dynamic_cast<Tunnel*>(at(buildings, p).get())) {
            tunnel->unlink();
            tunnels.push_back(p);
        }
    // Rearmost first: how far along its own direction each one stands.
    const auto along = [&](GridPos p) {
        const GridPos step = neighbor({0, 0}, at(buildings, p)->facing());
        return p.x * step.x + p.y * step.y;
    };
    std::sort(tunnels.begin(), tunnels.end(), [&](GridPos a, GridPos b) { return along(a) < along(b); });
    for (const GridPos p : tunnels) {
        auto& entrance = dynamic_cast<Tunnel&>(*at(buildings, p));
        if (entrance.is_exit())
            continue;
        if (const std::optional<GridPos> ahead = tunnel_along(p, entrance.facing(), entrance.facing())) {
            const int cells = std::abs(ahead->x - p.x) + std::abs(ahead->y - p.y);
            entrance.link_exit(*ahead, cells);
            dynamic_cast<Tunnel&>(*at(buildings, *ahead)).link_entrance(p, cells);
        }
    }
}

TunnelPreview Ship::tunnel_preview(GridPos p, Direction facing) const {
    const Direction back = rotated_cw(rotated_cw(facing));
    if (const std::optional<GridPos> behind = tunnel_along(p, back, facing))
        if (!dynamic_cast<const Tunnel&>(*building_at(*behind)).is_exit())
            return {behind, true};
    return {tunnel_along(p, facing, facing), false};
}

int Ship::hull_count() const {
    int n = 0;
    for (const auto& row : hull)
        for (const char tile : row)
            n += tile ? 1 : 0;
    return n;
}

std::pair<GridPos, GridSize> Ship::hull_bounds() const {
    GridPos lo{kShipGridSize, kShipGridSize};
    GridPos hi{-1, -1};
    for (int y = 0; y < kShipGridSize; ++y)
        for (int x = 0; x < kShipGridSize; ++x)
            if (at(hull, {x, y})) {
                lo = {std::min(lo.x, x), std::min(lo.y, y)};
                hi = {std::max(hi.x, x), std::max(hi.y, y)};
            }
    if (hi.x < 0)
        return {{0, 0}, {0, 0}};
    return {lo, {hi.x - lo.x + 1, hi.y - lo.y + 1}};
}

std::vector<const Thruster*> Ship::thrusters() const {
    std::vector<const Thruster*> list;
    for (const GridPos p : placed)
        if (const auto* t = dynamic_cast<const Thruster*>(at(buildings, p).get()))
            list.push_back(t);
    return list;
}

void Ship::burn_thrusters() {
    for (const GridPos p : placed)
        if (auto* t = dynamic_cast<Thruster*>(at(buildings, p).get()))
            t->burn();
}

void Ship::refuel_thrusters() {
    for (const GridPos p : placed)
        if (auto* t = dynamic_cast<Thruster*>(at(buildings, p).get())) {
            const int n = std::min(t->room(), inventory().count(ItemKind::FuelCell));
            if (n > 0 && inventory().take(ItemKind::FuelCell, n))
                t->refuel(n);
        }
}

bool Ship::has_building(ItemKind kind) const {
    return std::any_of(placed.begin(), placed.end(),
                       [&](GridPos p) { return at(buildings, p)->item_kind() == kind; });
}

Building* Ship::building_at_mut(GridPos p) {
    const std::optional<GridPos> a = anchor_of(p);
    return a ? at(buildings, *a).get() : nullptr;
}

BuildResult Ship::can_place(ItemKind kind, GridPos p, Direction facing) const {
    return can_place(kind, p, facing, PlannedChanges{{}, inventory()});
}

BuildResult Ship::can_place(ItemKind kind, GridPos p, Direction facing, const PlannedChanges& planned) const {
    assert(is_placeable(kind));
    // The grid as it will be once the planned changes are made.
    const auto occupied = [&](GridPos q) {
        return anchor_of(q).has_value() || planned.occupied.contains(PlannedChanges::cell_key(q));
    };

    const GridSize size = footprint_of(kind, facing);
    if (!in_bounds(p) || !in_bounds({p.x + size.w - 1, p.y + size.h - 1}))
        return BuildResult::OutOfBounds;
    // Missing hull is reported before overlap: it's the first rule.
    for (int y = p.y; y < p.y + size.h; ++y)
        for (int x = p.x; x < p.x + size.w; ++x)
            if (!has_hull({x, y}))
                return BuildResult::NoHull;
    for (int y = p.y; y < p.y + size.h; ++y)
        for (int x = p.x; x < p.x + size.w; ++x)
            if (occupied({x, y}))
                return BuildResult::Occupied;
    if (const BuildResult ports_ok = check_ports(kind, p, size); ports_ok != BuildResult::Ok)
        return ports_ok;
    if (planned.inventory.count(kind) <= 0)
        return BuildResult::NoneInInventory;
    return BuildResult::Ok;
}

int Ship::ports(Port port) const {
    return layout ? static_cast<int>(layout_ports(*layout, port).size()) : 0;
}

int Ship::ports_taken(Port port) const {
    int n = 0;
    if (layout)
        for (const GridPos q : layout_ports(*layout, port))
            n += anchor_of(layout_to_grid(*layout, q)) ? 1 : 0;
    return n;
}

std::optional<Port> Ship::port_at(GridPos p) const {
    if (!layout)
        return std::nullopt;
    for (const Port port : {Port::Weapon, Port::Shield})
        for (const GridPos q : layout_ports(*layout, port))
            if (layout_to_grid(*layout, q) == p)
                return port;
    return std::nullopt;
}

BuildResult Ship::check_ports(ItemKind kind, GridPos p, GridSize size) const {
    const std::optional<Port> needs = port_of(kind);
    bool over = false;
    for (int y = p.y; y < p.y + size.h; ++y)
        for (int x = p.x; x < p.x + size.w; ++x)
            if (const std::optional<Port> port = port_at({x, y})) {
                if (port != needs)
                    return *port == Port::Weapon ? BuildResult::OnWeaponPort : BuildResult::OnShieldPort;
                over = true;
            }
    if (needs && !over)
        return *needs == Port::Weapon ? BuildResult::NoWeaponPort : BuildResult::NoShieldPort;
    return BuildResult::Ok;
}

BuildResult Ship::place(ItemKind kind, GridPos p, Direction facing) {
    const BuildResult result = can_place(kind, p, facing);
    if (result != BuildResult::Ok)
        return result;
    const bool taken = inventory().take(kind);
    assert(taken);
    (void)taken;
    add_building(p, make_building(kind, facing));
    return BuildResult::Ok;
}

std::unique_ptr<Building> Ship::take_building(GridPos a) {
    std::unique_ptr<Building> building = std::move(at(buildings, a));
    assert(building);
    const GridSize size = building->footprint();
    for (int y = a.y; y < a.y + size.h; ++y)
        for (int x = a.x; x < a.x + size.w; ++x)
            at(anchor, {x, y}).reset();
    placed.erase(std::find(placed.begin(), placed.end(), a));
    if (dynamic_cast<const Tunnel*>(building.get()))
        link_tunnels();
    return building;
}

BuildResult Ship::remove_building(GridPos p) {
    if (!in_bounds(p))
        return BuildResult::OutOfBounds;
    const std::optional<GridPos> a = at(anchor, p);
    if (!a)
        return BuildResult::NothingThere;
    if (!at(buildings, *a)->removable())
        return BuildResult::NotRemovable;
    const std::unique_ptr<Building> building = take_building(*a);
    if (const auto kind = building->item_kind())
        inventory().add(*kind);
    inventory().add(building->contents());
    return BuildResult::Ok;
}

void Ship::destroy_building(GridPos a) {
    assert(at(buildings, a)->removable());
    take_building(a);
}

void Ship::repair_all(int percent) {
    for (const GridPos p : placed) {
        Building& b = *at(buildings, p);
        if (b.damaged())
            b.repair(std::max(1, b.max_hp() * percent / 100));
    }
}

bool Ship::insert_item(GridPos to, GridPos from, ItemKind kind) {
    return insert_item(to, from, building_at(from), kind);
}

bool Ship::insert_item(GridPos to, GridPos from, const Building* source, ItemKind kind) {
    Building* target = building_at_mut(to);
    if (!target)
        return false;
    if (auto* sorter = dynamic_cast<Sorter*>(target))
        return sort_item(to, from, source, *sorter, kind);
    if (auto* junction = dynamic_cast<Junction*>(target)) {
        const Direction travel = direction_to(from, to);
        if (!junction->has_room(travel) || !building_at(neighbor(to, travel)))
            return false;  // full that way, or nothing to cross to
        junction->insert(kind, travel);
        return true;
    }
    if (auto* router = dynamic_cast<Router*>(target)) {
        if (!router->empty())
            return false;
        router->insert(kind, direction_to(to, from));
        return true;
    }
    auto* belt = dynamic_cast<Conveyor*>(target);
    if (!belt) {
        if (!target->accepts(kind))
            return false;
        target->receive(kind);
        return true;
    }
    if (const auto* tunnel = dynamic_cast<const Tunnel*>(belt); tunnel && tunnel->is_exit())
        return false;  // only from its entrance, underground (see tick)
    const Direction facing = belt->facing();
    if (from == neighbor(to, facing))
        return false;  // the cell it feeds
    if (source && building_at(neighbor(to, facing)) == source)
        return false;  // back where it came from, through a sorter
    // From behind or the side, at the back edge: a side's items take as long
    // round as a corner's, whatever feeds it from behind.
    if (!belt->has_room_at(0))
        return false;
    const GridPos back = neighbor(to, rotated_cw(rotated_cw(facing)));
    const BeltSide side = from == back                             ? BeltSide::Back
                          : from == neighbor(to, rotated_ccw(facing)) ? BeltSide::Left
                                                                       : BeltSide::Right;
    belt->insert(kind, 0, side);
    return true;
}

bool Ship::set_recipe(GridPos p, const Recipe* recipe) {
    auto* machine = dynamic_cast<Machine*>(building_at_mut(p));
    if (!machine || (recipe && (!machine->can_run(*recipe) || !bridge->get_progress().unlocked(*recipe))))
        return false;
    inventory().add(machine->set_recipe(recipe));
    return true;
}

bool Ship::sort_item(GridPos at, GridPos from, const Building* source, Sorter& sorter, ItemKind kind) {
    // Sorter to sorter to anything is as far as an item goes in one step
    // (Mindustry's rule): a third would let a ring of them pass it round
    // forever.
    const bool from_sorter = dynamic_cast<const Sorter*>(building_at(from)) != nullptr;
    auto pass = [&](Direction out) {
        const GridPos to = neighbor(at, out);
        if (from_sorter && dynamic_cast<const Sorter*>(building_at(to)))
            return false;
        return insert_item(to, at, source, kind);
    };
    const Direction d = direction_to(from, at);
    if (sorter.passes_straight(kind))
        return pass(d);
    const Direction right = rotated_cw(d);
    const Direction left = rotated_ccw(d);
    const bool first_right = sorter.next_right;
    if (pass(first_right ? right : left)) {
        sorter.next_right = !first_right;
        return true;
    }
    if (pass(first_right ? left : right)) {
        sorter.next_right = first_right;
        return true;
    }
    return false;
}

bool Ship::set_filter(GridPos p, std::optional<ItemKind> item) {
    Building* b = building_at_mut(p);
    if (auto* sorter = dynamic_cast<Sorter*>(b))
        sorter->set_filter(item);
    else if (auto* unloader = dynamic_cast<Unloader*>(b))
        unloader->set_filter(item);
    else if (auto* requester = dynamic_cast<Requester*>(b))
        inventory().add(requester->set_filter(item));
    else
        return false;
    return true;
}

const Building* Ship::unload_source(GridPos p) const {
    const auto* unloader = dynamic_cast<const Unloader*>(building_at(p));
    if (!unloader)
        return nullptr;
    const Building* source = building_at(neighbor(p, rotated_cw(rotated_cw(unloader->facing()))));
    return source && source->storage() ? source : nullptr;
}

bool Ship::set_collector_target(GridPos p, ItemKind target) {
    auto* collector = dynamic_cast<Collector*>(building_at_mut(p));
    if (!collector || !collector->can_target(target))
        return false;
    inventory().add(collector->set_target(target));
    return true;
}

bool Ship::set_only_when_requested(GridPos p, bool on) {
    Building* b = building_at_mut(p);
    if (auto* collector = dynamic_cast<Collector*>(b))
        collector->set_only_when_requested(on);
    else if (auto* machine = dynamic_cast<Machine*>(b))
        machine->set_only_when_requested(on);
    else
        return false;
    return true;
}

namespace {

// Ship::can_send, looking back through at most `depth` more junctions and
// sorters.
bool can_send(const Ship& ship, GridPos from, Direction toward, int depth) {
    const Building* b = ship.building_at(from);
    if (!b)
        return false;
    if (const auto* tunnel = dynamic_cast<const Tunnel*>(b))
        return tunnel->is_exit() && tunnel->facing() == toward;
    if (dynamic_cast<const Conveyor*>(b) || dynamic_cast<const Unloader*>(b))
        return b->facing() == toward;
    if (dynamic_cast<const Machine*>(b) || dynamic_cast<const Collector*>(b) || dynamic_cast<const Router*>(b) ||
        dynamic_cast<const Requester*>(b))
        return true;
    if (depth <= 0)
        return false;
    const Direction back = rotated_cw(rotated_cw(toward));
    if (dynamic_cast<const Junction*>(b))
        return can_send(ship, neighbor(from, back), toward, depth - 1);
    if (dynamic_cast<const Sorter*>(b)) {
        // In by any side but `toward`'s, out straight across or turning:
        // never back the way it came.
        for (const Direction in : {Direction::North, Direction::East, Direction::South, Direction::West})
            if (in != toward && can_send(ship, neighbor(from, in), rotated_cw(rotated_cw(in)), depth - 1))
                return true;
    }
    return false;
}

}  // namespace

bool Ship::can_send(GridPos from, Direction toward) const {
    constexpr int kDepth = 3;
    return ::can_send(*this, from, toward, kDepth);
}

void Ship::pass_on(GridPos p, Building& b) {
    if (auto* junction = dynamic_cast<Junction*>(&b)) {
        for (const Direction travel : {Direction::North, Direction::East, Direction::South, Direction::West})
            if (const std::optional<ItemKind> item = junction->item_ready(travel))
                if (insert_item(neighbor(p, travel), p, *item))
                    junction->pop(travel);
    } else if (auto* router = dynamic_cast<Router*>(&b)) {
        const std::optional<ItemKind> item = router->item_ready();
        if (!item)
            return;
        // Clockwise from the side whose turn it is, skipping the way back.
        Direction out = router->next_out;
        for (int k = 0; k < 4; ++k, out = rotated_cw(out)) {
            if (out == router->get_came_from())
                continue;
            if (insert_item(neighbor(p, out), p, *item)) {
                router->pop();
                router->next_out = rotated_cw(out);
                return;
            }
        }
    }
}

void Ship::push_output(GridPos p, Building& b) {
    Inventory* out = b.output_buffer();
    if (!out || out->total() == 0)
        return;
    // The cells around the footprint, clockwise from the top-left one, each
    // with the footprint cell it touches.
    struct Side {
        GridPos to;
        GridPos from;
    };
    const GridSize size = b.footprint();
    std::vector<Side> sides;
    for (int x = 0; x < size.w; ++x)
        sides.push_back({{p.x + x, p.y - 1}, {p.x + x, p.y}});
    for (int y = 0; y < size.h; ++y)
        sides.push_back({{p.x + size.w, p.y + y}, {p.x + size.w - 1, p.y + y}});
    for (int x = size.w - 1; x >= 0; --x)
        sides.push_back({{p.x + x, p.y + size.h}, {p.x + x, p.y + size.h - 1}});
    for (int y = size.h - 1; y >= 0; --y)
        sides.push_back({{p.x - 1, p.y + y}, {p.x, p.y + y}});

    const std::vector<ItemStack> held = out->stacks();
    for (std::size_t k = 0; k < sides.size(); ++k) {
        const std::size_t i = (b.next_output_side + k) % sides.size();
        for (const ItemStack& s : held)
            if (insert_item(sides[i].to, sides[i].from, s.kind)) {
                out->take(s.kind);
                b.next_output_side = i + 1;
                return;
            }
    }
}

void Ship::unload(GridPos p, Unloader& unloader) {
    if (!unloader.ready() || !unload_source(p))
        return;
    Building& source = *building_at_mut(neighbor(p, rotated_cw(rotated_cw(unloader.facing()))));
    const Inventory& stored = *source.storage();
    const GridPos front = neighbor(p, unloader.facing());
    const auto take = [&](ItemKind kind) {
        if (stored.count(kind) <= 0 || !insert_item(front, p, kind))
            return false;
        source.unload(kind);
        unloader.unloaded(kind);
        return true;
    };
    if (const std::optional<ItemKind> filter = unloader.get_filter()) {
        take(*filter);
        return;
    }
    // Every kind in turn, from the one after the last taken.
    constexpr auto kinds = static_cast<std::size_t>(kItemKindCount);
    for (std::size_t k = 0; k < kinds; ++k)
        if (take(static_cast<ItemKind>((unloader.next_kind + k) % kinds)))
            return;
}

void Ship::recharge_shields() {
    // The layer furthest along, so one started is finished first.
    ShieldProjector* next = nullptr;
    for (const GridPos p : placed)
        if (auto* shield = dynamic_cast<ShieldProjector*>(at(buildings, p).get());
            shield && shield->can_recharge() && (!next || shield->get_recharge() < next->get_recharge()))
            next = shield;
    if (next)
        next->recharge_step();
}

void Ship::tick(Reserves* reserves, std::optional<ItemKind> field) {
    refuel_thrusters();
    for (const GridPos p : placed) {
        Building& b = *at(buildings, p);
        const auto standby = [&](bool only_when_requested) {
            const std::optional<ItemKind> product = product_of(b);
            return only_when_requested && !(product && bridge->request_unmet(*product));
        };
        if (auto* collector = dynamic_cast<Collector*>(&b)) {
            collector->set_standby(standby(collector->get_only_when_requested()));
            collector->set_boost(bridge->get_progress().research_bonus(Research::Mining) +
                                (field && collector->get_target() == *field ? kFieldBonus : 0));
        } else if (auto* machine = dynamic_cast<Machine*>(&b)) {
            machine->set_standby(standby(machine->get_only_when_requested()));
            machine->set_boost(bridge->get_progress().research_bonus(Research::Assembly));
        }
    }
    for (const GridPos p : placed) {
        Building& b = *at(buildings, p);
        if (auto* collector = dynamic_cast<Collector*>(&b)) {
            const std::optional<int> i = raw_resource_index(collector->get_target());
            collector->gather(reserves && i ? &(*reserves)[static_cast<std::size_t>(*i)] : nullptr);
        } else {
            b.tick();
        }
    }
    recharge_shields();
    for (const GridPos p : placed)
        pass_on(p, *at(buildings, p));
    for (const GridPos p : placed) {
        auto* belt = dynamic_cast<Conveyor*>(at(buildings, p).get());
        if (!belt)
            continue;
        const std::optional<ItemKind> item = belt->item_at_front();
        if (!item)
            continue;
        if (const auto* tunnel = dynamic_cast<const Tunnel*>(belt); tunnel && !tunnel->is_exit()) {
            // Straight to its exit; with none, it holds on to it.
            if (const std::optional<GridPos> exit = tunnel->get_exit()) {
                auto& out = dynamic_cast<Tunnel&>(*at(buildings, *exit));
                if (out.has_room_at(0)) {
                    out.insert(*item, 0);
                    belt->pop_front();
                }
            }
        } else if (insert_item(neighbor(p, belt->facing()), p, *item)) {
            belt->pop_front();
        }
    }
    for (const GridPos p : placed) {
        Building& b = *at(buildings, p);
        push_output(p, b);
        if (auto* unloader = dynamic_cast<Unloader*>(&b))
            unload(p, *unloader);
    }
}
