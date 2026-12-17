// blueprint.cpp — copying, turning and pasting blueprints (see blueprint.h).
#include "sim/blueprint.h"

#include "sim/building.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace {

// Whether two rectangles, each given by its top-left cell and size, share a
// cell.
bool overlaps(GridPos a, GridSize as, GridPos b, GridSize bs) {
    return a.x < b.x + bs.w && b.x < a.x + as.w && a.y < b.y + bs.h && b.y < a.y + as.h;
}

}  // namespace

BlueprintBuilding blueprint_building(const Building& b, GridPos offset) {
    BlueprintBuilding copy;
    copy.kind = *b.item_kind();
    copy.offset = offset;
    copy.facing = b.facing();
    if (const auto* machine = dynamic_cast<const Machine*>(&b)) {
        copy.recipe = machine->get_recipe();
        copy.only_when_requested = machine->get_only_when_requested();
    }
    if (const auto* collector = dynamic_cast<const Collector*>(&b)) {
        copy.target = collector->get_target();
        copy.only_when_requested = collector->get_only_when_requested();
    }
    if (const auto* sorter = dynamic_cast<const Sorter*>(&b))
        copy.filter = sorter->get_filter();
    if (const auto* unloader = dynamic_cast<const Unloader*>(&b))
        copy.filter = unloader->get_filter();
    return copy;
}

namespace {

// copy_region(), and the cell of the ship its top-left was at.
std::optional<std::pair<Blueprint, GridPos>> copy_region_at(const Ship& ship, GridPos a, GridPos b) {
    const int last = ship.size() - 1;
    const GridPos lo{std::clamp(std::min(a.x, b.x), 0, last), std::clamp(std::min(a.y, b.y), 0, last)};
    const GridPos hi{std::clamp(std::max(a.x, b.x), 0, last), std::clamp(std::max(a.y, b.y), 0, last)};
    const GridSize box{hi.x - lo.x + 1, hi.y - lo.y + 1};

    // The buildings touching the box (never the layout's own: the bridge
    // and engines).
    struct Taken {
        GridPos at;
        const Building* building;
    };
    std::vector<Taken> taken;
    for (const GridPos p : ship.placement_order()) {
        const Building* building = ship.building_anchored_at(p);
        if (building->removable() && overlaps(p, building->footprint(), lo, box))
            taken.push_back({p, building});
    }

    // Trimmed to what is taken.
    GridPos min{ship.size(), ship.size()};
    GridPos max{-1, -1};
    const auto include = [&](GridPos p) {
        min = {std::min(min.x, p.x), std::min(min.y, p.y)};
        max = {std::max(max.x, p.x), std::max(max.y, p.y)};
    };
    for (const Taken& t : taken) {
        const GridSize size = t.building->footprint();
        include(t.at);
        include({t.at.x + size.w - 1, t.at.y + size.h - 1});
    }
    if (max.x < 0)
        return std::nullopt;

    Blueprint blueprint;
    blueprint.size = {max.x - min.x + 1, max.y - min.y + 1};
    for (const Taken& t : taken)
        blueprint.buildings.push_back(blueprint_building(*t.building, {t.at.x - min.x, t.at.y - min.y}));
    return std::pair{std::move(blueprint), min};
}

}  // namespace

std::optional<Blueprint> copy_region(const Ship& ship, GridPos a, GridPos b) {
    if (auto copy = copy_region_at(ship, a, b))
        return std::move(copy->first);
    return std::nullopt;
}

std::optional<Blueprint> copy_ship(const Ship& ship) {
    auto copy = copy_region_at(ship, {0, 0}, {ship.size() - 1, ship.size() - 1});
    if (!copy)
        return std::nullopt;
    copy->first.at = copy->second;
    return std::move(copy->first);
}

int apply_settings(Ship& ship, GridPos at, const BlueprintBuilding& want) {
    const Building* b = ship.building_anchored_at(at);
    assert(b);
    const BlueprintBuilding now = blueprint_building(*b, at);
    int skipped = 0;
    if (want.recipe != now.recipe && !ship.set_recipe(at, want.recipe))
        ++skipped;
    if (want.target && want.target != now.target)
        ship.set_collector_target(at, *want.target);
    if (want.filter != now.filter)
        ship.set_filter(at, want.filter);
    if (want.only_when_requested != now.only_when_requested)
        ship.set_only_when_requested(at, want.only_when_requested);
    return skipped;
}

Inventory blueprint_cost(const Blueprint& blueprint) {
    Inventory cost;
    for (const BlueprintBuilding& b : blueprint.buildings)
        cost.add(b.kind);
    return cost;
}

Blueprint rotated_cw(const Blueprint& blueprint) {
    // Cell (x, y) goes to (h - 1 - y, x).
    const GridSize old = blueprint.size;
    Blueprint turned;
    turned.name = blueprint.name;
    turned.at = std::nullopt;
    turned.size = {old.h, old.w};
    for (BlueprintBuilding b : blueprint.buildings) {
        // Its footprint's bottom-left cell becomes the new top-left one.
        const GridSize size = footprint_of(b.kind, b.facing);
        b.offset = {old.h - b.offset.y - size.h, b.offset.x};
        if (is_rotatable(b.kind))
            b.facing = rotated_cw(b.facing);
        turned.buildings.push_back(b);
    }
    return turned;
}

PastePlan plan_paste(const Ship& ship, const Blueprint& blueprint, GridPos origin) {
    PastePlan plan;
    // Whether each piece fits is checked with an inventory that never runs
    // out; what it costs is tallied separately, in placing order, so a
    // shortfall is reported in full rather than as the first piece missing.
    PlannedChanges planned;
    for (int i = 0; i < kItemKindCount; ++i)
        planned.inventory.add(static_cast<ItemKind>(i), 1 << 24);
    Inventory left = ship.stock();
    Inventory short_of;

    const auto add = [&](PasteEntry entry) {
        if (!entry.satisfied && entry.result == BuildResult::Ok) {
            if (!left.take(entry.kind)) {
                short_of.add(entry.kind);
                entry.result = BuildResult::NoneInInventory;
            }
        } else if (!entry.satisfied) {
            ++plan.blocked;
        }
        plan.entries.push_back(entry);
    };

    for (std::size_t i = 0; i < blueprint.buildings.size(); ++i) {
        const BlueprintBuilding& b = blueprint.buildings[i];
        PasteEntry entry;
        entry.at = {origin.x + b.offset.x, origin.y + b.offset.y};
        entry.kind = b.kind;
        entry.building = i;
        entry.facing = b.facing;
        const Building* there = ship.building_anchored_at(entry.at);
        entry.satisfied = there && there->item_kind() == b.kind && there->facing() == b.facing;
        if (!entry.satisfied) {
            entry.result = ship.can_place(b.kind, entry.at, b.facing, planned);
            if (entry.result == BuildResult::Ok) {
                const GridSize size = footprint_of(b.kind, b.facing);
                for (int y = entry.at.y; y < entry.at.y + size.h; ++y)
                    for (int x = entry.at.x; x < entry.at.x + size.w; ++x)
                        planned.occupied.insert(PlannedChanges::cell_key({x, y}));
            }
        }
        add(entry);
    }
    plan.missing = short_of.stacks();
    return plan;
}

std::string describe(const PastePlan& plan) {
    if (plan.ok())
        return "Ok";
    std::string text;
    if (plan.blocked > 0) {
        const auto first = std::find_if(plan.entries.begin(), plan.entries.end(), [](const PasteEntry& e) {
            return !e.satisfied && e.result != BuildResult::Ok && e.result != BuildResult::NoneInInventory;
        });
        text = describe(first->result);
        if (plan.blocked > 1)
            text += " (" + std::to_string(plan.blocked) + " in the way)";
    }
    if (!plan.missing.empty()) {
        text += text.empty() ? "Missing " : "; missing ";
        for (std::size_t i = 0; i < plan.missing.size(); ++i)
            text += (i > 0 ? ", " : "") + std::to_string(plan.missing[i].count) + " " + item_name(plan.missing[i].kind);
    }
    return text;
}

PasteResult paste(Ship& ship, const Blueprint& blueprint, GridPos origin) {
    PasteResult result{plan_paste(ship, blueprint, origin), false, 0};
    if (!result.plan.ok())
        return result;
    for (const PasteEntry& entry : result.plan.entries) {
        if (entry.satisfied)
            continue;
        const BuildResult placed = ship.place(entry.kind, entry.at, entry.facing);
        assert(placed == BuildResult::Ok && "plan_paste and Ship::place disagree");
        (void)placed;
        const BlueprintBuilding& b = blueprint.buildings[entry.building];
        if (b.recipe && !ship.set_recipe(entry.at, b.recipe))
            ++result.settings_skipped;
        if (b.target)
            ship.set_collector_target(entry.at, *b.target);
        if (b.filter)
            ship.set_filter(entry.at, *b.filter);
        if (b.only_when_requested)
            ship.set_only_when_requested(entry.at, true);
    }
    result.pasted = true;
    return result;
}
