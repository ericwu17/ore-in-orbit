// ghosts.cpp — ghosts and removal marks (see ghosts.h).
#include "sim/ghosts.h"

#include "sim/build_history.h"
#include "sim/building.h"

namespace {

int key(GridPos p) { return PlannedChanges::cell_key(p); }

// The building with top-left cell `at`, if it's one just like `piece` (kind
// and facing: its settings may differ).
bool built_like(const Ship& ship, GridPos at, const BlueprintBuilding& piece) {
    const Building* b = ship.in_bounds(at) ? ship.building_anchored_at(at) : nullptr;
    return b && b->item_kind() == piece.kind && b->facing() == piece.facing;
}

}  // namespace

const BlueprintBuilding* Plans::ghost_at(GridPos p) const {
    const auto c = cover.find(key(p));
    return c == cover.end() ? nullptr : &ghosts.at(c->second);
}

BuildResult Plans::can_plan(const Ship& ship, ItemKind kind, GridPos p, Direction facing) const {
    const GridSize size = footprint_of(kind, facing);
    if (!ship.in_bounds(p) || !ship.in_bounds({p.x + size.w - 1, p.y + size.h - 1}))
        return BuildResult::OutOfBounds;
    for (int y = p.y; y < p.y + size.h; ++y)
        for (int x = p.x; x < p.x + size.w; ++x)
            if (!ship.has_hull({x, y}))
                return BuildResult::NoHull;
    for (int y = p.y; y < p.y + size.h; ++y) {
        for (int x = p.x; x < p.x + size.w; ++x) {
            const GridPos cell{x, y};
            if (cover.contains(key(cell)))
                return BuildResult::Occupied;
            const std::optional<GridPos> a = ship.anchor_of(cell);
            if (a && !marked(*a))
                return BuildResult::Occupied;
        }
    }
    return BuildResult::Ok;
}

BuildResult Plans::plan(const Ship& ship, const BlueprintBuilding& piece) {
    if (built_like(ship, piece.offset, piece) && !marked(piece.offset))
        return BuildResult::Ok;
    const BuildResult result = can_plan(ship, piece.kind, piece.offset, piece.facing);
    if (result != BuildResult::Ok)
        return result;
    const int k = key(piece.offset);
    ghosts[k] = piece;
    const GridSize size = footprint_of(piece.kind, piece.facing);
    for (int y = piece.offset.y; y < piece.offset.y + size.h; ++y)
        for (int x = piece.offset.x; x < piece.offset.x + size.w; ++x)
            cover[key({x, y})] = k;
    return BuildResult::Ok;
}

std::optional<BlueprintBuilding> Plans::unplan(GridPos p) {
    const auto c = cover.find(key(p));
    if (c == cover.end())
        return std::nullopt;
    const auto g = ghosts.find(c->second);
    const BlueprintBuilding piece = g->second;
    ghosts.erase(g);
    const GridSize size = footprint_of(piece.kind, piece.facing);
    for (int y = piece.offset.y; y < piece.offset.y + size.h; ++y)
        for (int x = piece.offset.x; x < piece.offset.x + size.w; ++x)
            cover.erase(key({x, y}));
    return piece;
}

bool Plans::set_settings(GridPos p, const BlueprintBuilding& settings) {
    const auto c = cover.find(key(p));
    if (c == cover.end())
        return false;
    BlueprintBuilding& g = ghosts.at(c->second);
    g.recipe = settings.recipe;
    g.target = settings.target;
    g.filter = settings.filter;
    g.only_when_requested = settings.only_when_requested;
    return true;
}

bool Plans::mark(const Ship& ship, GridPos p) {
    if (!ship.in_bounds(p))
        return false;
    const std::optional<GridPos> a = ship.anchor_of(p);
    if (!a || !building_record(ship, *a))
        return false;
    return marks.insert(key(*a)).second;
}

bool Plans::unmark(const Ship& ship, GridPos p) {
    const std::optional<GridPos> a = ship.in_bounds(p) ? ship.anchor_of(p) : std::nullopt;
    return marks.erase(key(a.value_or(p))) > 0;
}

void Plans::tidy(const Ship& ship) {
    for (auto m = marks.begin(); m != marks.end();) {
        if (building_record(ship, cell_of(*m)))
            ++m;
        else
            m = marks.erase(m);
    }
    std::vector<GridPos> done;
    for (const auto& [k, g] : ghosts)
        if (built_like(ship, g.offset, g) && !marked(g.offset))
            done.push_back(g.offset);
    for (const GridPos at : done)
        unplan(at);
}

std::vector<ItemStack> Plans::lacking(const Inventory& pack, const Inventory& bridge) const {
    Inventory need;
    for (const auto& [k, g] : ghosts)
        need.add(g.kind);
    Inventory short_of;
    for (const ItemStack& s : need.stacks()) {
        const int have = pack.count(s.kind) + bridge.count(s.kind);
        if (have < s.count)
            short_of.add(s.kind, s.count - have);
    }
    return short_of.stacks();
}

void Plans::clear() {
    ghosts.clear();
    cover.clear();
    marks.clear();
}

PastePlan plan_ghost_paste(const Ship& ship, const Plans& plans, const Blueprint& blueprint, GridPos origin) {
    PastePlan plan;
    Plans trial = plans;
    for (std::size_t i = 0; i < blueprint.buildings.size(); ++i) {
        BlueprintBuilding b = blueprint.buildings[i];
        PasteEntry entry;
        entry.at = {origin.x + b.offset.x, origin.y + b.offset.y};
        entry.kind = b.kind;
        entry.building = i;
        entry.facing = b.facing;
        b.offset = entry.at;
        const BlueprintBuilding* ghost = trial.ghost_at(entry.at);
        entry.satisfied = (built_like(ship, entry.at, b) && !trial.marked(entry.at)) ||
                          (ghost && ghost->offset == entry.at && ghost->kind == b.kind && ghost->facing == b.facing);
        if (!entry.satisfied) {
            entry.result = trial.plan(ship, b);
            if (entry.result != BuildResult::Ok)
                ++plan.blocked;
        }
        plan.entries.push_back(entry);
    }
    return plan;
}

PastePlan paste_ghosts(const Ship& ship, Plans& plans, const Blueprint& blueprint, GridPos origin) {
    PastePlan plan = plan_ghost_paste(ship, plans, blueprint, origin);
    if (plan.blocked > 0)
        return plan;
    for (const PasteEntry& entry : plan.entries) {
        BlueprintBuilding b = blueprint.buildings[entry.building];
        b.offset = entry.at;
        if (entry.satisfied) {
            // A ghost just like it takes the blueprint's settings.
            if (const BlueprintBuilding* ghost = plans.ghost_at(entry.at); ghost && ghost->offset == entry.at)
                plans.set_settings(entry.at, b);
            continue;
        }
        plans.plan(ship, b);
    }
    return plan;
}
