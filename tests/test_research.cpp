// test_research.cpp — headless tests for levelled research (see
// deliveries.h): each line opening with its tech, levels costing more each
// time, buying them with points, the cap, collectors and machines working
// faster with the levels their fleet has, and saves keeping the levels.
#include "persistence/save_file.h"
#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <memory>
#include <sstream>
#include <string>

namespace {

template <typename T>
std::unique_ptr<T> make(ItemKind kind) {
    std::unique_ptr<Building> b = make_building(kind, Direction::North);
    auto* t = dynamic_cast<T*>(b.get());
    assert(t);
    b.release();
    return std::unique_ptr<T>(t);
}

void test_lines() {
    for (int i = 0; i < kResearchCount; ++i) {
        const auto r = static_cast<Research>(i);
        const ResearchLine& line = research_line(r);
        // Opened by a tech there is, found again by its name.
        assert(tech_index(line.after) < all_techs().size());
        assert(research_from_name(line.name) == r);
        // Each level dearer than the last.
        for (int level = 1; level < kResearchMaxLevel; ++level)
            assert(research_cost(r, level + 1) > research_cost(r, level));
        assert(research_cost(r, 1) == line.base_cost);
    }
    assert(!research_from_name("No such research"));
}

void test_buying() {
    Progress progress;
    const Research r = Research::Mining;
    // Not open before its tech.
    progress.add_points(1'000'000);
    assert(!progress.research_open(r));
    assert(!progress.research(r));
    assert(progress.research_level(r) == 0 && progress.research_bonus(r) == 0);
    // Open once it's bought (the tree granted up to it).
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
    assert(progress.research_open(r));
    // Each level paid for, at its price.
    const int points = progress.points();
    assert(progress.research(r));
    assert(progress.points() == points - research_cost(r, 1));
    assert(progress.research_level(r) == 1);
    assert(progress.research_bonus(r) == kResearchStepPercent);
    assert(progress.next_research_cost(r) == research_cost(r, 2));
    // Not without the points.
    Progress poor;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        poor.grant(t);
    assert(poor.research_open(r) && !poor.can_research(r));
    assert(!poor.research(r));
    // Up to the cap, and no further.
    progress.set_research_level(r, kResearchMaxLevel - 1);
    progress.add_points(research_cost(r, kResearchMaxLevel));
    assert(progress.research(r));
    assert(progress.research_level(r) == kResearchMaxLevel);
    assert(!progress.research_open(r) && !progress.research(r));
    // The other lines untouched.
    assert(progress.research_level(Research::Assembly) == 0);
}

void test_collector_boost() {
    const auto plain = make<Collector>(ItemKind::AsteroidCollector);
    const auto boosted = make<Collector>(ItemKind::AsteroidCollector);
    boosted->set_boost(50);
    assert(boosted->rate_per_second() == plain->rate_per_second() * 1.5);
    const Tick interval = plain->get_spec().interval;
    for (Tick t = 0; t < interval * 4; ++t) {
        plain->tick();
        boosted->tick();
    }
    assert(plain->stored() == 4);
    assert(boosted->stored() == 6);
}

void test_machine_boost() {
    const Recipe* gear = recipe_for(ItemKind::Gear);
    assert(gear);
    const auto plain = make<Machine>(ItemKind::FabricatorMk1);
    const auto boosted = make<Machine>(ItemKind::FabricatorMk1);
    plain->set_recipe(gear);
    boosted->set_recipe(gear);
    boosted->set_boost(100);
    assert(boosted->crafts_per_minute() == plain->crafts_per_minute() * 2.0);
    // Kept fed, and emptied, for the time of four plain crafts.
    const Tick span = 4 * gear->ticks / static_cast<Tick>(plain->crafting_speed());
    std::array<int, 2> made = {0, 0};
    for (Tick t = 0; t < span; ++t)
        for (int k = 0; k < 2; ++k) {
            Machine& m = k == 0 ? *plain : *boosted;
            for (const ItemStack& in : gear->inputs)
                while (m.get_input().count(in.kind) < in.count * 2)
                    m.receive(in.kind);
            m.tick();
            while (m.output_buffer()->take(ItemKind::Gear))
                ++made[static_cast<std::size_t>(k)];
        }
    const int per = gear->outputs.front().count;
    assert(made[0] == 4 * per);
    assert(made[1] == 8 * per);
}

// The fleet's levels reach the buildings on its ships.
void test_ship_applies_levels() {
    World world;
    Ship& ship = world.flagship();
    Progress& progress = world.get_fleet().get_progress();
    progress.set_research_level(Research::Mining, 3);
    progress.set_research_level(Research::Assembly, 2);
    world.advance_tick();
    bool collector = false;
    bool machine = false;
    for (const GridPos p : ship.placement_order()) {
        const Building* b = ship.building_anchored_at(p);
        if (const auto* c = dynamic_cast<const Collector*>(b)) {
            assert(c->get_boost() == 3 * kResearchStepPercent);
            collector = true;
        } else if (const auto* m = dynamic_cast<const Machine*>(b)) {
            assert(m->get_boost() == 2 * kResearchStepPercent);
            machine = true;
        }
    }
    (void)collector;
    (void)machine;
}

void test_save() {
    World world;
    Progress& progress = world.get_fleet().get_progress();
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        progress.grant(t);
    progress.set_research_level(Research::Gunnery, 4);
    progress.set_research_level(Research::Mining, 1);
    std::ostringstream out;
    write_save(out, "Research", 1'700'000'000, world);
    const std::string text = out.str();
    assert(text.find("\"research\"") != std::string::npos);
    std::istringstream in(text);
    std::string error;
    const std::optional<LoadedSave> loaded = read_save(in, error);
    assert(loaded);
    const Progress& back = loaded->world.get_fleet().get_progress();
    assert(back.research_level(Research::Gunnery) == 4);
    assert(back.research_level(Research::Mining) == 1);
    assert(back.research_level(Research::Assembly) == 0);

    // None saved at all with no levels (as older saves have none).
    World fresh;
    std::ostringstream plain;
    write_save(plain, "Fresh", 1'700'000'000, fresh);
    assert(plain.str().find("\"research\"") == std::string::npos);

    // A level of a line whose tech isn't bought won't load.
    World early;
    early.get_fleet().get_progress().set_research_level(Research::Gunnery, 1);
    std::ostringstream bad;
    write_save(bad, "Early", 1'700'000'000, early);
    std::istringstream bad_in(bad.str());
    assert(!read_save(bad_in, error));
}

}  // namespace

int main() {
    test_lines();
    test_buying();
    test_collector_boost();
    test_machine_boost();
    test_ship_applies_levels();
    test_save();
    std::puts("test_research: all passed");
    return 0;
}
