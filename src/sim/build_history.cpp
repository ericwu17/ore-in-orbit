// build_history.cpp — undoing build actions (see build_history.h).
#include "sim/build_history.h"

#include "sim/building.h"

#include <algorithm>
#include <cassert>

namespace {

// Whether the change takes a building away or puts one down (rather than
// only changing the settings of one that stays).
bool structural(const BuildChange& c) {
    return !c.before || !c.after || c.before->kind != c.after->kind || c.before->facing != c.after->facing;
}

std::string count_of(int n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// The ghost with its top-left cell at `at`, if there is one.
std::optional<BlueprintBuilding> ghost_record(const Plans& plans, GridPos at) {
    const BlueprintBuilding* g = plans.ghost_at(at);
    if (!g || g->offset != at)
        return std::nullopt;
    return *g;
}

bool same_requests(const std::vector<ItemStack>& a, const std::vector<ItemStack>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](const ItemStack& x, const ItemStack& y) { return x.kind == y.kind && x.count == y.count; });
}

void restore_requests(Bridge& bridge, const std::vector<ItemStack>& requests) {
    const std::vector<ItemStack> now = bridge.get_requests();
    for (const ItemStack& r : now)
        bridge.remove_request(r.kind);
    for (const ItemStack& r : requests)
        bridge.set_request(r.kind, r.count);
}

}  // namespace

std::string describe(const BuildAction& action) {
    int placed = 0, removed = 0, rebuilt = 0, settings = 0;
    for (const BuildChange& c : action.changes) {
        if (!c.before)
            ++placed;
        else if (!c.after)
            ++removed;
        else if (structural(c))
            ++rebuilt;
        else
            ++settings;
    }
    std::vector<std::string> parts;
    if (placed > 0)
        parts.push_back("placing " + count_of(placed, "building", "buildings"));
    if (removed > 0)
        parts.push_back("removing " + count_of(removed, "building", "buildings"));
    if (rebuilt > 0)
        parts.push_back("rebuilding " + count_of(rebuilt, "building", "buildings"));
    if (settings > 0)
        parts.push_back("the settings of " + count_of(settings, "building", "buildings"));
    int planned = 0, unplanned = 0, marked = 0, unmarked = 0;
    for (const GhostChange& g : action.ghosts) {
        planned += g.after ? 1 : 0;
        unplanned += g.before && !g.after ? 1 : 0;
    }
    for (const MarkChange& m : action.marks) {
        marked += m.after && !m.before ? 1 : 0;
        unmarked += m.before && !m.after ? 1 : 0;
    }
    if (planned > 0)
        parts.push_back("planning " + count_of(planned, "ghost", "ghosts"));
    if (unplanned > 0)
        parts.push_back("clearing " + count_of(unplanned, "ghost", "ghosts"));
    if (marked > 0)
        parts.push_back("marking " + count_of(marked, "building", "buildings") + " for removal");
    if (unmarked > 0)
        parts.push_back("unmarking " + count_of(unmarked, "building", "buildings"));
    if (action.requests_changed)
        parts.push_back("the bridge's requests");
    if (parts.empty())
        return "nothing";
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i)
        text += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    return text;
}

std::string describe(const UndoOutcome& outcome) {
    const std::string what = describe(outcome.action);
    switch (outcome.result) {
    case UndoResult::Ok: {
        std::string text = "Undone: " + what;
        if (outcome.ghosts > 0 || outcome.marks > 0) {
            text += " (";
            if (outcome.ghosts > 0)
                text += count_of(outcome.ghosts, "ghost", "ghosts") + " to build";
            if (outcome.marks > 0)
                text += (outcome.ghosts > 0 ? ", " : "") + count_of(outcome.marks, "building", "buildings") +
                        " marked for removal";
            text += ": walk there to finish)";
        }
        return text;
    }
    case UndoResult::NothingToUndo:
        return "Nothing to undo";
    case UndoResult::Changed:
        return "Can't undo " + what + ": the ship has changed there since. Skipped it";
    case UndoResult::Blocked:
        return "Can't undo " + what + ": something is built in the way. Skipped it";
    case UndoResult::NoneInInventory: {
        std::string text = "Can't undo " + what + ": missing ";
        for (std::size_t i = 0; i < outcome.missing.size(); ++i)
            text += (i > 0 ? ", " : "") + std::to_string(outcome.missing[i].count) + " " +
                    item_name(outcome.missing[i].kind);
        return text + ". Skipped it";
    }
    }
    return what;
}

std::optional<BlueprintBuilding> building_record(const Ship& ship, GridPos at) {
    const Building* b = ship.in_bounds(at) ? ship.building_anchored_at(at) : nullptr;
    if (!b || !b->removable() || !b->item_kind())
        return std::nullopt;
    return blueprint_building(*b, at);
}

void BuildHistory::touch(const Ship& ship, GridPos cell) {
    if (!ship.in_bounds(cell))
        return;
    const GridPos at = ship.anchor_of(cell).value_or(cell);
    if (const Building* b = ship.building_anchored_at(at); b && !b->removable())
        return;  // the bridge or an engine: nothing the player can change there
    is_open = true;
    const auto same = [&](const BuildChange& c) { return c.at == at; };
    if (std::none_of(open.changes.begin(), open.changes.end(), same))
        open.changes.push_back({at, building_record(ship, at), std::nullopt});
}

void BuildHistory::touch_requests(const Bridge& bridge) {
    is_open = true;
    if (!open.requests_changed) {
        open.requests_changed = true;
        open.requests_before = bridge.get_requests();
    }
}

void BuildHistory::touch_ghost(const Plans& plans, GridPos cell) {
    const BlueprintBuilding* ghost = plans.ghost_at(cell);
    const GridPos at = ghost ? ghost->offset : cell;
    is_open = true;
    const auto same = [&](const GhostChange& g) { return g.at == at; };
    if (std::none_of(open.ghosts.begin(), open.ghosts.end(), same))
        open.ghosts.push_back({at, ghost_record(plans, at), std::nullopt});
}

void BuildHistory::touch_mark(const Ship& ship, const Plans& plans, GridPos cell) {
    if (!ship.in_bounds(cell))
        return;
    const GridPos at = ship.anchor_of(cell).value_or(cell);
    is_open = true;
    const auto same = [&](const MarkChange& m) { return m.at == at; };
    if (std::none_of(open.marks.begin(), open.marks.end(), same))
        open.marks.push_back({at, plans.marked(at), false});
}

bool BuildHistory::commit(const Ship& ship, const Plans* plans) {
    if (!is_open)
        return false;
    BuildAction action;
    for (BuildChange& c : open.changes) {
        c.after = building_record(ship, c.at);
        if (c.before != c.after)
            action.changes.push_back(std::move(c));
    }
    if (plans) {
        for (GhostChange& g : open.ghosts) {
            g.after = ghost_record(*plans, g.at);
            if (g.before != g.after)
                action.ghosts.push_back(std::move(g));
        }
        for (MarkChange& m : open.marks) {
            m.after = plans->marked(m.at);
            if (m.before != m.after)
                action.marks.push_back(m);
        }
    }
    if (open.requests_changed && !same_requests(open.requests_before, ship.get_bridge().get_requests())) {
        action.requests_changed = true;
        action.requests_before = std::move(open.requests_before);
        action.requests_after = ship.get_bridge().get_requests();
    }
    open = {};
    is_open = false;
    if (action.changes.empty() && action.ghosts.empty() && action.marks.empty() && !action.requests_changed)
        return false;
    done.push_back(std::move(action));
    if (done.size() > kMaxActions)
        done.erase(done.begin());
    return true;
}

UndoOutcome BuildHistory::undo(Ship& ship) {
    commit(ship);
    UndoOutcome outcome;
    if (done.empty())
        return outcome;
    outcome.action = std::move(done.back());
    done.pop_back();
    const BuildAction& action = outcome.action;

    // The ship must still stand as the action left it.
    for (const BuildChange& c : action.changes) {
        if (building_record(ship, c.at) != c.after) {
            outcome.result = UndoResult::Changed;
            return outcome;
        }
    }

    // What goes back must fit, once what the action built is gone...
    std::vector<GridPos> going;
    for (const BuildChange& c : action.changes)
        if (structural(c) && c.after)
            going.push_back(c.at);
    for (const BuildChange& c : action.changes) {
        if (!structural(c) || !c.before)
            continue;
        const GridSize size = footprint_of(c.before->kind, c.before->facing);
        for (int y = c.at.y; y < c.at.y + size.h; ++y) {
            for (int x = c.at.x; x < c.at.x + size.w; ++x) {
                const GridPos cell{x, y};
                if (!ship.in_bounds(cell) || !ship.has_hull(cell)) {
                    outcome.result = UndoResult::Blocked;
                    return outcome;
                }
                const std::optional<GridPos> there = ship.anchor_of(cell);
                if (there && std::find(going.begin(), going.end(), *there) == going.end()) {
                    outcome.result = UndoResult::Blocked;
                    return outcome;
                }
            }
        }
    }
    // ...and be paid for, with what taking that away refunds.
    Inventory left = ship.stock();
    Inventory short_of;
    for (const BuildChange& c : action.changes)
        if (structural(c) && c.after)
            left.add(c.after->kind);
    for (const BuildChange& c : action.changes)
        if (structural(c) && c.before && !left.take(c.before->kind))
            short_of.add(c.before->kind);
    if (short_of.total() > 0) {
        outcome.result = UndoResult::NoneInInventory;
        outcome.missing = short_of.stacks();
        return outcome;
    }

    // Take away what it built, then put back what it removed, then the
    // settings.
    for (auto c = action.changes.rbegin(); c != action.changes.rend(); ++c) {
        if (structural(*c) && c->after) {
            const BuildResult removed = ship.remove_building(c->at, true);
            assert(removed == BuildResult::Ok);
            (void)removed;
        }
    }
    for (const BuildChange& c : action.changes) {
        if (structural(c) && c.before) {
            const BuildResult placed = ship.place(c.before->kind, c.at, c.before->facing);
            assert(placed == BuildResult::Ok && "the undo checks and Ship::place disagree");
            (void)placed;
        }
    }
    for (const BuildChange& c : action.changes)
        if (c.before)
            outcome.settings_skipped += apply_settings(ship, c.at, *c.before);
    if (action.requests_changed)
        restore_requests(ship.get_bridge(), action.requests_before);
    outcome.result = UndoResult::Ok;
    return outcome;
}

UndoOutcome BuildHistory::undo(Ship& ship, Plans& plans, const ReachTest& reach) {
    commit(ship, &plans);
    UndoOutcome outcome;
    if (done.empty())
        return outcome;
    outcome.action = std::move(done.back());
    done.pop_back();
    const BuildAction& action = outcome.action;

    // The ship must still stand as the action left it.
    for (const BuildChange& c : action.changes) {
        if (building_record(ship, c.at) != c.after) {
            outcome.result = UndoResult::Changed;
            return outcome;
        }
    }

    // What goes back must fit once what the action built and planned is
    // gone (or marked to go: a ghost can wait on it).
    std::vector<GridPos> going;
    for (const BuildChange& c : action.changes)
        if (structural(c) && c.after)
            going.push_back(c.at);
    std::vector<GridPos> ghosts_going;
    for (const GhostChange& g : action.ghosts)
        if (g.after)
            ghosts_going.push_back(g.at);
    for (const BuildChange& c : action.changes) {
        if (!structural(c) || !c.before)
            continue;
        const GridSize size = footprint_of(c.before->kind, c.before->facing);
        for (int y = c.at.y; y < c.at.y + size.h; ++y) {
            for (int x = c.at.x; x < c.at.x + size.w; ++x) {
                const GridPos cell{x, y};
                if (!ship.in_bounds(cell) || !ship.has_hull(cell)) {
                    outcome.result = UndoResult::Blocked;
                    return outcome;
                }
                const std::optional<GridPos> there = ship.anchor_of(cell);
                const BlueprintBuilding* ghost = plans.ghost_at(cell);
                if ((there && std::find(going.begin(), going.end(), *there) == going.end()) ||
                    (ghost && std::find(ghosts_going.begin(), ghosts_going.end(), ghost->offset) ==
                                  ghosts_going.end())) {
                    outcome.result = UndoResult::Blocked;
                    return outcome;
                }
            }
        }
    }

    // Take away the ghosts it planned: those since built are taken away as
    // buildings are, below.
    std::vector<BlueprintBuilding> built_since;
    for (auto g = action.ghosts.rbegin(); g != action.ghosts.rend(); ++g) {
        if (!g->after)
            continue;
        if (ghost_record(plans, g->at) == g->after)
            plans.unplan(g->at);
        else if (const std::optional<BlueprintBuilding> b = building_record(ship, g->at);
                 b && b->kind == g->after->kind && b->facing == g->after->facing)
            built_since.push_back(*b);
    }
    // Take away what it built: where the player reaches, now; elsewhere,
    // marked to go.
    const auto take_away = [&](GridPos at) {
        const Building* b = ship.building_anchored_at(at);
        if (reach(at, b->footprint())) {
            const BuildResult removed = ship.remove_building(at, true);
            assert(removed == BuildResult::Ok);
            (void)removed;
        } else if (plans.mark(ship, at)) {
            ++outcome.marks;
        }
    };
    for (auto c = action.changes.rbegin(); c != action.changes.rend(); ++c)
        if (structural(*c) && c->after)
            take_away(c->at);
    for (const BlueprintBuilding& b : built_since)
        take_away(b.offset);
    // Put back what it removed: where the player reaches it and has it,
    // now; elsewhere, as a ghost.
    for (const BuildChange& c : action.changes) {
        if (!structural(c) || !c.before)
            continue;
        const BlueprintBuilding& b = *c.before;
        if (reach(c.at, footprint_of(b.kind, b.facing)) &&
            ship.place(b.kind, c.at, b.facing) == BuildResult::Ok) {
            outcome.settings_skipped += apply_settings(ship, c.at, b);
            continue;
        }
        BlueprintBuilding ghost = b;
        ghost.offset = c.at;
        if (plans.plan(ship, ghost) == BuildResult::Ok)
            ++outcome.ghosts;
    }
    // The ghosts it took away, back; the marks, as they were.
    for (const GhostChange& g : action.ghosts)
        if (g.before)
            plans.plan(ship, *g.before);
    for (const MarkChange& m : action.marks) {
        if (m.after && !m.before)
            plans.unmark(ship, m.at);
        else if (m.before && !m.after)
            plans.mark(ship, m.at);
    }
    // The settings of what stayed.
    for (const BuildChange& c : action.changes)
        if (c.before && !structural(c))
            outcome.settings_skipped += apply_settings(ship, c.at, *c.before);
    if (action.requests_changed)
        restore_requests(ship.get_bridge(), action.requests_before);
    outcome.result = UndoResult::Ok;
    return outcome;
}

void BuildHistory::clear() {
    done.clear();
    open = {};
    is_open = false;
}
