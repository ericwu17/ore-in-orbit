// fleet.cpp — launching ships, docking them and ticking the fleet (see
// fleet.h).
#include "sim/fleet.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <map>
#include <memory>
#include <utility>

const char* describe(FleetResult result) {
    switch (result) {
    case FleetResult::Ok:             return "Ok";
    case FleetResult::NoSuchShip:     return "No such ship";
    case FleetResult::SameShip:       return "A ship can't dock to itself";
    case FleetResult::OtherSector:    return "Ships can only dock within a sector";
    case FleetResult::LayoutLocked:   return "Not unlocked yet";
    case FleetResult::NotEnoughForLayout: return "Not everything it costs is in the active bridge";
    case FleetResult::InTransit:      return "Not while in transit between sectors";
    case FleetResult::PortTaken:      return "That docking port is taken";
    case FleetResult::SameGroup:      return "Already docked together";
    }
    return "?";
}

Fleet Fleet::new_game() {
    Fleet fleet;
    fleet.add("Flagship", Ship::new_game(), 0);
    return fleet;
}

FleetShip& Fleet::add(std::string name, Ship ship, int sector) {
    ship.get_bridge().share_progress(progress);
    auto added = std::make_unique<FleetShip>();
    added->id = next_id++;
    added->name = std::move(name);
    added->ship = std::move(ship);
    added->sector = sector;
    ships.push_back(std::move(added));
    return *ships.back();
}

FleetShip* Fleet::find(int id) {
    for (const std::unique_ptr<FleetShip>& s : ships)
        if (s->id == id)
            return s.get();
    return nullptr;
}

const FleetShip* Fleet::find(int id) const {
    return const_cast<Fleet*>(this)->find(id);
}

FleetResult Fleet::can_launch(int from, const ShipLayout& layout) const {
    const FleetShip* source = find(from);
    if (!source)
        return FleetResult::NoSuchShip;
    if (source->in_transit())
        return FleetResult::InTransit;
    if (!layout_unlocked(layout, *progress))
        return FleetResult::LayoutLocked;
    if (!source->ship.stock().has(layout.cost))
        return FleetResult::NotEnoughForLayout;
    return FleetResult::Ok;
}

FleetResult Fleet::launch(int from, const ShipLayout& layout, int* launched) {
    const FleetResult result = can_launch(from, layout);
    if (result != FleetResult::Ok)
        return result;
    FleetShip& source = *find(from);
    const bool taken = source.ship.stock().take(layout.cost);
    assert(taken);
    (void)taken;
    const int sector = source.sector;
    const int builder = active_of(from);
    const int id = add("Ship " + std::to_string(next_id), Ship::from_layout(layout), sector).id;
    // Beside the ship that built it, or at the right end of its group.
    if (!dock_on(from, DockSide::Right))
        dock(from, id);
    else if (!dock_on(from, DockSide::Left))
        dock(id, from);
    else
        dock(group(from).back(), id);
    set_active(builder);
    if (launched)
        *launched = id;
    return FleetResult::Ok;
}

FleetResult Fleet::can_dock(int left, int right) const {
    const FleetShip* a = find(left);
    const FleetShip* b = find(right);
    if (!a || !b)
        return FleetResult::NoSuchShip;
    if (left == right)
        return FleetResult::SameShip;
    if (a->in_transit() || b->in_transit())
        return FleetResult::InTransit;
    if (a->sector != b->sector)
        return FleetResult::OtherSector;
    if (dock_on(left, DockSide::Right) || dock_on(right, DockSide::Left))
        return FleetResult::PortTaken;
    const std::vector<int> together = group(left);
    if (std::find(together.begin(), together.end(), right) != together.end())
        return FleetResult::SameGroup;
    return FleetResult::Ok;
}

FleetResult Fleet::dock(int left, int right, std::array<Lane, kDockLanes> lanes) {
    const FleetResult result = can_dock(left, right);
    if (result != FleetResult::Ok)
        return result;
    // The two groups become one: the left one's active bridge stays so.
    const int keep = active_of(left);
    docks.push_back({left, right, lanes});
    for (const int id : group(left))
        find(id)->active = id == keep;
    apply_lanes(docks.back());
    settle_groups();
    return FleetResult::Ok;
}

bool Fleet::undock(int a, int b) {
    const auto it = std::find_if(docks.begin(), docks.end(), [&](const Dock& d) {
        return (d.left == a && d.right == b) || (d.left == b && d.right == a);
    });
    if (it == docks.end())
        return false;
    Dock closed = *it;
    closed.lanes.fill(Lane::Off);
    apply_lanes(closed);
    docks.erase(it);
    settle_groups();
    return true;
}

void Fleet::undock_all(int id) {
    while (const Dock* d = dock_on(id, DockSide::Left))
        undock(d->left, d->right);
    while (const Dock* d = dock_on(id, DockSide::Right))
        undock(d->left, d->right);
}

bool Fleet::set_lane(int left, int right, int lane, Lane mode) {
    if (lane < 0 || lane >= kDockLanes)
        return false;
    for (Dock& d : docks)
        if (d.left == left && d.right == right) {
            d.lanes[static_cast<std::size_t>(lane)] = mode;
            apply_lanes(d);
            return true;
        }
    return false;
}

const Dock* Fleet::dock_on(int id, DockSide side) const {
    for (const Dock& d : docks)
        if ((side == DockSide::Right ? d.left : d.right) == id)
            return &d;
    return nullptr;
}

bool Fleet::docked(int id) const {
    return dock_on(id, DockSide::Left) || dock_on(id, DockSide::Right);
}

std::vector<int> Fleet::group(int id) const {
    if (!find(id))
        return {};
    int first = id;
    for (const Dock* d = dock_on(first, DockSide::Left); d; d = dock_on(first, DockSide::Left))
        first = d->left;
    std::vector<int> row{first};
    for (const Dock* d = dock_on(first, DockSide::Right); d; d = dock_on(row.back(), DockSide::Right))
        row.push_back(d->right);
    return row;
}

std::vector<GroupMember> Fleet::group_view(int id) const {
    std::vector<GroupMember> view;
    for (const int member : group(id)) {
        GridPos offset{0, 0};
        if (!view.empty()) {
            // Its left port's top lane just right of the last one's right
            // port's top lane.
            const Ship& last = find(view.back().id)->ship;
            const GridPos from = last.port_cell(DockSide::Right, 0);
            const GridPos to = find(member)->ship.port_cell(DockSide::Left, 0);
            offset = {view.back().offset.x + from.x + 1 - to.x, view.back().offset.y + from.y - to.y};
        }
        view.push_back({member, offset});
    }
    return view;
}

int Fleet::active_of(int id) const {
    for (const int member : group(id))
        if (find(member)->active)
            return member;
    return id;
}

bool Fleet::set_active(int id) {
    if (!find(id))
        return false;
    for (const int member : group(id))
        find(member)->active = member == id;
    settle_groups();
    return true;
}

void Fleet::apply_lanes(const Dock& dock) {
    Ship& left = find(dock.left)->ship;
    Ship& right = find(dock.right)->ship;
    for (int lane = 0; lane < kDockLanes; ++lane) {
        const Lane mode = dock.lanes[static_cast<std::size_t>(lane)];
        left.set_port_mode(DockSide::Right, lane,
                           mode == Lane::ToRight ? PortMode::Out : mode == Lane::ToLeft ? PortMode::In : PortMode::Off);
        right.set_port_mode(DockSide::Left, lane,
                            mode == Lane::ToLeft ? PortMode::Out : mode == Lane::ToRight ? PortMode::In : PortMode::Off);
    }
}

void Fleet::cross_docks() {
    for (const Dock& d : docks)
        for (int lane = 0; lane < kDockLanes; ++lane) {
            const Lane mode = d.lanes[static_cast<std::size_t>(lane)];
            if (mode == Lane::Off)
                continue;
            const bool to_right = mode == Lane::ToRight;
            DockPort& from = find(to_right ? d.left : d.right)->ship.port(to_right ? DockSide::Right : DockSide::Left, lane);
            DockPort& to = find(to_right ? d.right : d.left)->ship.port(to_right ? DockSide::Left : DockSide::Right, lane);
            const std::optional<ItemKind> item = from.item_at_front();
            if (item && to.has_room_at(0)) {
                to.insert(*item, 0);
                from.pop_front();
            }
        }
}

void Fleet::settle_groups() {
    std::vector<int> seen;
    for (const std::unique_ptr<FleetShip>& s : ships) {
        if (std::find(seen.begin(), seen.end(), s->id) != seen.end())
            continue;
        const std::vector<int> members = group(s->id);
        seen.insert(seen.end(), members.begin(), members.end());
        // The first active one stays so; with none, the first in the row.
        const auto first_active =
            std::find_if(members.begin(), members.end(), [&](int id) { return find(id)->active; });
        const int keep = first_active != members.end() ? *first_active : members.front();
        Inventory& stock = find(keep)->ship.inventory();
        for (const int id : members) {
            FleetShip& m = *find(id);
            m.active = id == keep;
            m.ship.set_stock(&stock);
        }
    }
}

bool Fleet::rename(int id, std::string name) {
    FleetShip* s = find(id);
    if (!s)
        return false;
    s->name = std::move(name);
    return true;
}

void Fleet::link(EventLog& events, const StarMap* map) {
    for (const std::unique_ptr<FleetShip>& s : ships)
        for (const GridPos p : s->ship.placement_order()) {
            auto* provider = dynamic_cast<Provider*>(s->ship.building_anchored_at(p));
            if (!provider)
                continue;
            const std::optional<ItemKind> kind = provider->pass_on();
            if (!kind)
                continue;
            const auto delivery = [&]() -> std::optional<std::size_t> {
                if (map && !s->in_transit() && s->sector == kHomeSector)
                    for (const std::size_t d : progress->open_deliveries())
                        if (progress->wanted(d, *kind) > 0)
                            return d;
                return std::nullopt;
            }();
            if (delivery) {
                if (progress->deliver(*delivery, *kind))
                    events.push({.kind = EventKind::DeliveryComplete,
                                 .ship = s->id,
                                 .sector = s->sector,
                                 .delivery = static_cast<int>(*delivery)});
                continue;
            }
            // Nothing asks for it after all (it was fed it between ticks,
            // or its ship moved): to its bridge, not lost.
            s->ship.inventory().add(*kind);
        }
}

void Fleet::limit_providers(const StarMap* map) {
    ProviderRoom room{};
    std::vector<Provider*> home;
    for (const std::unique_ptr<FleetShip>& s : ships) {
        const bool at_home = map && !s->in_transit() && s->sector == kHomeSector;
        for (const GridPos p : s->ship.placement_order())
            if (auto* provider = dynamic_cast<Provider*>(s->ship.building_anchored_at(p))) {
                if (at_home)
                    home.push_back(provider);
                else
                    provider->limit(std::make_shared<ProviderRoom>());
            }
    }
    if (home.empty())
        return;
    // What open deliveries still want.
    for (const std::size_t d : progress->open_deliveries())
        for (const ItemStack& want : progress->delivery(d).wants)
            room[static_cast<std::size_t>(want.kind)] += progress->wanted(d, want.kind);
    // Less what the providers took already, still to pass on.
    for (const Provider* provider : home)
        if (const std::optional<ItemKind> kind = provider->get_passing())
            --room[static_cast<std::size_t>(*kind)];
    for (int& left : room)
        left = std::max(0, left);
    const auto shared = std::make_shared<ProviderRoom>(room);
    for (Provider* provider : home)
        provider->limit(shared);
}

void Fleet::tick(Tick now, EventLog& events, StarMap* map) {
    (void)now;
    // Quotas made up this tick fit what the map has left.
    if (map)
        progress->set_supply(map->total_left());
    settle_groups();
    limit_providers(map);
    for (const std::unique_ptr<FleetShip>& s : ships) {
        if (!map) {
            s->ship.tick(nullptr);
        } else if (s->in_transit()) {
            // Nothing to gather between sectors.
            Reserves none{};
            s->ship.tick(&none);
        } else {
            Sector& here = map->at(s->sector);
            s->ship.tick(&here.reserves, here.field);
        }
    }
    link(events, map);
    cross_docks();
}
