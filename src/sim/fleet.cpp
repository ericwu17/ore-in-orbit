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
    case FleetResult::NotEnoughToCopy: return "Not everything the copy costs (hull and buildings) is in the active bridge";
    case FleetResult::InTransit:      return "Not while in transit between sectors";
    case FleetResult::PortTaken:      return "That docking port is taken";
    case FleetResult::SameGroup:      return "Already docked together";
    case FleetResult::Collides:       return "The ships would overlap";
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

namespace {

// The direction opposite `d`.
Direction opposite(Direction d) {
    return rotated_cw(rotated_cw(d));
}

int wrap_turns(int turns) {
    return ((turns % 4) + 4) % 4;
}

GridPos plus(GridPos p, GridPos q) {
    return {p.x + q.x, p.y + q.y};
}

GridPos minus(GridPos p, GridPos q) {
    return {p.x - q.x, p.y - q.y};
}

// How many quarters clockwise turn `from` into `to`.
int turns_between(Direction from, Direction to) {
    return wrap_turns(static_cast<int>(to) - static_cast<int>(from));
}

// Where ship `b` goes (its port on `b_side` facing ship `a`'s on `a_side`,
// lane to lane), `a` placed at `pa`.
Placement mate(const Placement& pa, const Ship& a, DockSide a_side, const Ship& b, DockSide b_side) {
    const Direction out_a = pa.direction(outward_of(a_side));
    Placement pb;
    pb.turns = turns_between(outward_of(b_side), opposite(out_a));
    const int across = dock_lane_across(a_side, b_side, 0);
    const GridPos target = neighbor(pa.cell(a.port_cell(a_side, 0)), out_a);
    pb.offset = minus(target, turn_cell(b.port_cell(b_side, across), pb.turns));
    return pb;
}

}  // namespace

int dock_lane_across(DockSide from, DockSide to, int lane) {
    const int turns = turns_between(outward_of(to), opposite(outward_of(from)));
    const bool same = turn_step(port_lane_step(to), turns) == port_lane_step(from);
    return same ? lane : kDockLanes - 1 - lane;
}

GridPos turn_cell(GridPos p, int turns) {
    switch (wrap_turns(turns)) {
    case 1:  return {-1 - p.y, p.x};
    case 2:  return {-1 - p.x, -1 - p.y};
    case 3:  return {p.y, -1 - p.x};
    default: return p;
    }
}

GridPos turn_step(GridPos v, int turns) {
    switch (wrap_turns(turns)) {
    case 1:  return {-v.y, v.x};
    case 2:  return {-v.x, -v.y};
    case 3:  return {v.y, -v.x};
    default: return v;
    }
}

Direction turn_direction(Direction d, int turns) {
    return static_cast<Direction>(wrap_turns(static_cast<int>(d) + turns));
}

GridPos Placement::cell(GridPos p) const {
    return plus(turn_cell(p, turns), offset);
}

GridPos Placement::local(GridPos v) const {
    return turn_cell(minus(v, offset), 4 - turns);
}

Placement Placement::then(const Placement& next) const {
    return {wrap_turns(turns + next.turns), plus(turn_step(offset, next.turns), next.offset)};
}

namespace {

// The box holding `ship`'s hull, on its grid: its layout's, without looking
// at every cell where it has one.
std::pair<GridPos, GridSize> hull_box(const Ship& ship) {
    if (const ShipLayout* layout = ship.get_layout())
        return {layout_origin(*layout), layout_bounds(*layout)};
    return ship.hull_bounds();
}

// The box `hull_box` covers in a frame, the ship placed at `at`: its
// lowest and highest cells.
std::pair<GridPos, GridPos> framed_box(const Ship& ship, const Placement& at) {
    const auto [min, size] = hull_box(ship);
    const GridPos c1 = at.cell(min);
    const GridPos c2 = at.cell({min.x + size.w - 1, min.y + size.h - 1});
    return {{std::min(c1.x, c2.x), std::min(c1.y, c2.y)}, {std::max(c1.x, c2.x), std::max(c1.y, c2.y)}};
}

}  // namespace

std::optional<Placement> Fleet::spot_placement(const std::vector<GroupMember>& view, const Ship& ship,
                                               const LaunchSpot& spot) const {
    const FleetShip* to = find(spot.to);
    if (!to)
        return std::nullopt;
    for (const GroupMember& m : view)
        if (m.id == spot.to)
            return mate(m.at, to->ship, spot.to_side, ship, spot.side);
    return std::nullopt;
}

bool Fleet::overlaps(const std::vector<GroupMember>& view, const Ship& ship, const Placement& at) const {
    const auto [lo, hi] = framed_box(ship, at);
    for (const GroupMember& m : view) {
        const Ship& other = find(m.id)->ship;
        const auto [olo, ohi] = framed_box(other, m.at);
        const GridPos a{std::max(lo.x, olo.x), std::max(lo.y, olo.y)};
        const GridPos b{std::min(hi.x, ohi.x), std::min(hi.y, ohi.y)};
        for (int vy = a.y; vy <= b.y; ++vy)
            for (int vx = a.x; vx <= b.x; ++vx)
                if (ship.has_hull(at.local({vx, vy})) && other.has_hull(m.at.local({vx, vy})))
                    return true;
    }
    return false;
}

FleetResult Fleet::can_place(const std::vector<GroupMember>& view, const Ship& ship, const LaunchSpot& spot) const {
    const std::optional<Placement> at = spot_placement(view, ship, spot);
    if (!at)
        return FleetResult::NoSuchShip;
    if (dock_on(spot.to, spot.to_side))
        return FleetResult::PortTaken;
    if (overlaps(view, ship, *at))
        return FleetResult::Collides;
    return FleetResult::Ok;
}

std::vector<LaunchSpot> Fleet::launch_spots(int from, const ShipLayout& layout) const {
    std::vector<LaunchSpot> spots;
    if (!find(from))
        return spots;
    const Ship ship = Ship::from_layout(layout);
    const std::vector<GroupMember> view = group_view(from);
    for (const GroupMember& m : view)
        for (const DockSide to_side : kDockSides)
            for (const DockSide side : kDockSides) {
                const LaunchSpot spot{m.id, to_side, side};
                if (can_place(view, ship, spot) == FleetResult::Ok)
                    spots.push_back(spot);
            }
    return spots;
}

std::optional<Placement> Fleet::launch_preview(int from, const ShipLayout& layout, const LaunchSpot& spot) const {
    return spot_placement(group_view(from), Ship::from_layout(layout), spot);
}

FleetResult Fleet::launch(int from, const ShipLayout& layout, int* launched, std::optional<LaunchSpot> at) {
    const FleetResult result = can_launch(from, layout);
    if (result != FleetResult::Ok)
        return result;
    if (at) {
        if (const FleetResult placed = can_place(group_view(from), Ship::from_layout(layout), *at);
            placed != FleetResult::Ok)
            return placed;
    }
    FleetShip& source = *find(from);
    const bool taken = source.ship.stock().take(layout.cost);
    assert(taken);
    (void)taken;
    const int sector = source.sector;
    const int builder = active_of(from);
    std::vector<int> beside = group(from);
    beside.erase(std::find(beside.begin(), beside.end(), from));
    beside.insert(beside.begin(), from);
    const int id = add("Ship " + std::to_string(next_id), Ship::from_layout(layout), sector).id;
    // Beside the ship that built it, upright, where it fits; else beside
    // another of its group.
    constexpr std::pair<DockSide, DockSide> kTries[] = {{DockSide::Right, DockSide::Left},
                                                        {DockSide::Left, DockSide::Right},
                                                        {DockSide::Bottom, DockSide::Top},
                                                        {DockSide::Top, DockSide::Bottom}};
    bool done = false;
    if (at)
        done = dock(at->to, at->to_side, id, at->side) == FleetResult::Ok;
    for (const int ship : beside)
        for (const auto& [side, theirs] : kTries)
            if (!done && dock(ship, side, id, theirs) == FleetResult::Ok)
                done = true;
    set_active(builder);
    if (launched)
        *launched = id;
    return FleetResult::Ok;
}

std::vector<GroupMember> Fleet::mated_view(int a, DockSide a_side, int b, DockSide b_side) const {
    const std::vector<GroupMember> view_a = group_view(a);
    const std::vector<GroupMember> view_b = group_view(b);
    const auto placed = [](const std::vector<GroupMember>& view, int id) {
        return std::find_if(view.begin(), view.end(), [&](const GroupMember& m) { return m.id == id; })->at;
    };
    const Placement pa = placed(view_a, a);
    const Placement pb = placed(view_b, b);
    const Placement want = mate(pa, find(a)->ship, a_side, find(b)->ship, b_side);
    // The move taking b's group frame into a's: pb, then it, is `want`.
    Placement move;
    move.turns = wrap_turns(want.turns - pb.turns);
    move.offset = minus(want.offset, turn_step(pb.offset, move.turns));
    std::vector<GroupMember> mated;
    for (const GroupMember& m : view_b)
        mated.push_back({m.id, m.at.then(move)});
    return mated;
}

bool Fleet::overlap(const std::vector<GroupMember>& one, const std::vector<GroupMember>& other) const {
    // Each ship's hull box in the frame.
    const auto box = [&](const GroupMember& m) {
        const auto [min, size] = find(m.id)->ship.hull_bounds();
        const GridPos c1 = m.at.cell(min);
        const GridPos c2 = m.at.cell({min.x + size.w - 1, min.y + size.h - 1});
        return std::pair<GridPos, GridPos>{{std::min(c1.x, c2.x), std::min(c1.y, c2.y)},
                                           {std::max(c1.x, c2.x), std::max(c1.y, c2.y)}};
    };
    for (const GroupMember& x : one) {
        const auto [xlo, xhi] = box(x);
        const Ship& xs = find(x.id)->ship;
        for (const GroupMember& y : other) {
            const auto [ylo, yhi] = box(y);
            const GridPos lo{std::max(xlo.x, ylo.x), std::max(xlo.y, ylo.y)};
            const GridPos hi{std::min(xhi.x, yhi.x), std::min(xhi.y, yhi.y)};
            if (lo.x > hi.x || lo.y > hi.y)
                continue;
            const Ship& ys = find(y.id)->ship;
            for (int vy = lo.y; vy <= hi.y; ++vy)
                for (int vx = lo.x; vx <= hi.x; ++vx)
                    if (xs.has_hull(x.at.local({vx, vy})) && ys.has_hull(y.at.local({vx, vy})))
                        return true;
        }
    }
    return false;
}

FleetResult Fleet::can_dock(int a, DockSide a_side, int b, DockSide b_side) const {
    const FleetShip* sa = find(a);
    const FleetShip* sb = find(b);
    if (!sa || !sb)
        return FleetResult::NoSuchShip;
    if (a == b)
        return FleetResult::SameShip;
    if (sa->in_transit() || sb->in_transit())
        return FleetResult::InTransit;
    if (sa->sector != sb->sector)
        return FleetResult::OtherSector;
    if (dock_on(a, a_side) || dock_on(b, b_side))
        return FleetResult::PortTaken;
    const std::vector<int> together = group(a);
    if (std::find(together.begin(), together.end(), b) != together.end())
        return FleetResult::SameGroup;
    if (overlap(group_view(a), mated_view(a, a_side, b, b_side)))
        return FleetResult::Collides;
    return FleetResult::Ok;
}

void Fleet::add_dock(const Dock& dock) {
    docks.push_back(dock);
    apply_lanes(docks.back());
}

void Fleet::dock_facing(int id) {
    const std::vector<GroupMember> view = group_view(id);
    for (std::size_t i = 0; i < view.size(); ++i)
        for (std::size_t j = i + 1; j < view.size(); ++j) {
            const GroupMember& x = view[i];
            const GroupMember& y = view[j];
            for (const DockSide xs : kDockSides)
                for (const DockSide ys : kDockSides) {
                    if (dock_on(x.id, xs) || dock_on(y.id, ys))
                        continue;
                    if (mate(x.at, find(x.id)->ship, xs, find(y.id)->ship, ys) == y.at)
                        add_dock({x.id, xs, y.id, ys, {}});
                }
        }
}

FleetResult Fleet::dock(int a, DockSide a_side, int b, DockSide b_side, std::array<Lane, kDockLanes> lanes) {
    const FleetResult result = can_dock(a, a_side, b, b_side);
    if (result != FleetResult::Ok)
        return result;
    // The two groups become one: a's group's active bridge stays so.
    const int keep = active_of(a);
    add_dock({a, a_side, b, b_side, lanes});
    // Every other pair of free ports now face to face across them, closed.
    dock_facing(a);
    for (const int id : group(a))
        find(id)->active = id == keep;
    settle_groups();
    return FleetResult::Ok;
}

bool Fleet::undock(int id) {
    bool any = false;
    for (auto it = docks.begin(); it != docks.end();) {
        if (it->a != id && it->b != id) {
            ++it;
            continue;
        }
        Dock closed = *it;
        closed.lanes.fill(Lane::Off);
        apply_lanes(closed);
        it = docks.erase(it);
        any = true;
    }
    settle_groups();
    return any;
}

std::vector<int> Fleet::undocking_with(int id, int from) const {
    if (id == from || std::none_of(docks.begin(), docks.end(), [&](const Dock& d) {
            return (d.a == id && d.b == from) || (d.a == from && d.b == id);
        }))
        return {};
    // The ships that stay: joined to `from` without going through `id`.
    std::vector<int> stays{from};
    for (std::size_t i = 0; i < stays.size(); ++i)
        for (const Dock& d : docks)
            if (d.a == stays[i] || d.b == stays[i]) {
                const int other = d.other(stays[i]);
                if (other != id && std::find(stays.begin(), stays.end(), other) == stays.end())
                    stays.push_back(other);
            }
    std::vector<int> leaving{id};
    for (const int member : group(id))
        if (member != id && std::find(stays.begin(), stays.end(), member) == stays.end())
            leaving.push_back(member);
    return leaving;
}

bool Fleet::undock_from(int id, int from) {
    const std::vector<int> leaving = undocking_with(id, from);
    if (leaving.empty())
        return false;
    const auto goes = [&](int ship) { return std::find(leaving.begin(), leaving.end(), ship) != leaving.end(); };
    // Every dock between the two parts (each one `id`'s).
    for (auto it = docks.begin(); it != docks.end();) {
        if (goes(it->a) == goes(it->b)) {
            ++it;
            continue;
        }
        Dock closed = *it;
        closed.lanes.fill(Lane::Off);
        apply_lanes(closed);
        it = docks.erase(it);
    }
    settle_groups();
    return true;
}

bool Fleet::set_lane(int a, int b, int lane, Lane mode) {
    if (lane < 0 || lane >= kDockLanes)
        return false;
    for (Dock& d : docks)
        if (d.a == a && d.b == b) {
            d.lanes[static_cast<std::size_t>(lane)] = mode;
            apply_lanes(d);
            return true;
        }
    return false;
}

bool Fleet::set_port_lane(int id, DockSide side, int lane, PortMode mode) {
    if (lane < 0 || lane >= kDockLanes)
        return false;
    for (Dock& d : docks) {
        if (!d.on(id, side))
            continue;
        const bool is_a = d.a == id && d.a_side == side;
        const int index = is_a ? lane : dock_lane_across(d.b_side, d.a_side, lane);
        const Lane out = is_a ? Lane::AToB : Lane::BToA;
        const Lane in = is_a ? Lane::BToA : Lane::AToB;
        d.lanes[static_cast<std::size_t>(index)] = mode == PortMode::Off ? Lane::Off : mode == PortMode::Out ? out : in;
        apply_lanes(d);
        return true;
    }
    return false;
}

PortMode Fleet::port_lane(int id, DockSide side, int lane) const {
    const Dock* d = dock_on(id, side);
    if (!d || lane < 0 || lane >= kDockLanes)
        return PortMode::Off;
    const bool is_a = d->a == id && d->a_side == side;
    const int index = is_a ? lane : dock_lane_across(d->b_side, d->a_side, lane);
    const Lane l = d->lanes[static_cast<std::size_t>(index)];
    if (l == Lane::Off)
        return PortMode::Off;
    return (l == Lane::AToB) == is_a ? PortMode::Out : PortMode::In;
}

const Dock* Fleet::dock_on(int id, DockSide side) const {
    for (const Dock& d : docks)
        if (d.on(id, side))
            return &d;
    return nullptr;
}

bool Fleet::docked(int id) const {
    return std::any_of(docks.begin(), docks.end(), [&](const Dock& d) { return d.a == id || d.b == id; });
}

std::vector<int> Fleet::group(int id) const {
    std::vector<int> ids;
    for (const GroupMember& m : group_view(id))
        ids.push_back(m.id);
    return ids;
}

std::vector<GroupMember> Fleet::group_view(int id) const {
    if (!find(id))
        return {};
    // Every ship docked to it, through others.
    std::vector<int> members{id};
    for (std::size_t i = 0; i < members.size(); ++i)
        for (const Dock& d : docks)
            if (d.a == members[i] || d.b == members[i]) {
                const int other = d.other(members[i]);
                if (std::find(members.begin(), members.end(), other) == members.end())
                    members.push_back(other);
            }
    // From the oldest, upright, each next one docked to one before.
    int first = id;
    for (const std::unique_ptr<FleetShip>& s : ships)
        if (std::find(members.begin(), members.end(), s->id) != members.end()) {
            first = s->id;
            break;
        }
    std::vector<GroupMember> view{{first, {}}};
    for (std::size_t i = 0; i < view.size(); ++i)
        for (const Dock& d : docks) {
            const int at = view[i].id;
            if (d.a != at && d.b != at)
                continue;
            const int other = d.other(at);
            if (std::any_of(view.begin(), view.end(), [&](const GroupMember& m) { return m.id == other; }))
                continue;
            const DockSide mine = d.a == at ? d.a_side : d.b_side;
            const DockSide theirs = d.a == at ? d.b_side : d.a_side;
            view.push_back({other, mate(view[i].at, find(at)->ship, mine, find(other)->ship, theirs)});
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
    Ship& a = find(dock.a)->ship;
    Ship& b = find(dock.b)->ship;
    for (int lane = 0; lane < kDockLanes; ++lane) {
        const Lane mode = dock.lanes[static_cast<std::size_t>(lane)];
        a.set_port_mode(dock.a_side, lane,
                        mode == Lane::AToB ? PortMode::Out : mode == Lane::BToA ? PortMode::In : PortMode::Off);
        b.set_port_mode(dock.b_side, dock_lane_across(dock.a_side, dock.b_side, lane),
                        mode == Lane::BToA ? PortMode::Out : mode == Lane::AToB ? PortMode::In : PortMode::Off);
    }
}

void Fleet::cross_docks() {
    for (Dock& d : docks)
        for (int lane = 0; lane < kDockLanes; ++lane) {
            const Lane mode = d.lanes[static_cast<std::size_t>(lane)];
            if (mode == Lane::Off)
                continue;
            const int across = dock_lane_across(d.a_side, d.b_side, lane);
            DockPort& on_a = find(d.a)->ship.port(d.a_side, lane);
            DockPort& on_b = find(d.b)->ship.port(d.b_side, across);
            DockPort& from = mode == Lane::AToB ? on_a : on_b;
            DockPort& to = mode == Lane::AToB ? on_b : on_a;
            const std::optional<ItemKind> item = from.item_at_front();
            if (item && to.has_room_at(0)) {
                to.insert(*item, 0);
                from.pop_front();
                ++d.moved;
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
        // The first active one stays so; with none, the first listed.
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
