// save_file.cpp — the save format: the World as JSON (vendored
// nlohmann::json, third_party/nlohmann/), and reading it back (see
// save_file.h).
//
// Everything about saving lives here, not in the simulation: SaveAccess, at
// the bottom, is the one struct the simulation classes open their private
// state to (their `friend struct SaveAccess`).
//
// Items, directions and recipes are written by name (see json_io.h, which
// holds the reading and writing pieces shared with blueprints).
//
// Reading checks everything that could break the simulation's invariants
// (ranges, known names, bounds, hull under buildings, overlaps, the bridge
// and engines where the ship's layout has them).
// A problem throws LoadError, or nlohmann's json::exception for a missing
// key or a value of the wrong type; read_save() turns either into `error`.
// A bad save never asserts.
#include "persistence/save_file.h"

#include "persistence/json_io.h"
#include "sim/building.h"
#include "sim/combat.h"
#include "sim/fleet.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/sector.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/world.h"

#include <algorithm>
#include <cmath>
#include <istream>
#include <limits>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

using namespace json_io;

namespace {

constexpr const char* kFormat = "ore-in-orbit-save";
// What a save calls the bridge, which has no ItemKind.
constexpr const char* kBridgeId = "Bridge";

// The most of one item a saved inventory may hold: little enough that a
// whole inventory's total() can't overflow.
constexpr int kMaxSavedCount = std::numeric_limits<int>::max() / kItemKindCount;
// The longest saved craft queue: far beyond play, but it keeps a damaged
// save from asking for an absurd amount.
constexpr std::size_t kMaxSavedQueue = 100'000;
// The longest a saved weapon or shield projector may be stunned for:
// longer than any weapon stuns it.
constexpr Tick kMaxStun = 60 * kTicksPerSecond;
// The furthest off a saved shot may land: longer than any flies.
constexpr Tick kMaxFlight = 10 * kTicksPerSecond;

// ---------------------------------------------------------------------------
// Checked reading (the rest is in json_io.h)
// ---------------------------------------------------------------------------

Tick load_tick(const Json& j, Tick hi = std::numeric_limits<Tick>::max()) {
    if (!j.is_number_unsigned() || j.get<std::uint64_t>() > hi)
        throw LoadError("expected a tick count up to " + std::to_string(hi) + ", not " + j.dump());
    return j.get<Tick>();
}

// A tick count that a counter resets from when it reaches `ticks` (so at
// most ticks - 1).
Tick load_progress(const Json& j, Tick ticks) {
    return load_tick(j, ticks > 0 ? ticks - 1 : 0);
}

int load_coord(const Json& j) {
    return static_cast<int>(load_int(j, 0, kShipGridSize - 1));
}

// A number from -limit to limit.
float load_float(const Json& j, float limit) {
    if (!j.is_number() || !std::isfinite(j.get<double>()) || std::abs(j.get<double>()) > limit)
        throw LoadError("expected a number up to " + std::to_string(limit) + " either way, not " + j.dump());
    return j.get<float>();
}

// An inventory: an object of counts by item, {"IronPlate": 200, ...}.
Json save_inventory(const Inventory& inv) {
    Json j = Json::object();
    for (const ItemStack& s : inv.stacks())
        j[item_id(s.kind)] = s.count;
    return j;
}

Inventory load_inventory(const Json& j) {
    if (!j.is_object())
        throw LoadError("expected an object of item counts, not " + j.dump());
    Inventory inv;
    for (const auto& [id, count] : j.items())
        if (const std::optional<ItemKind> kind = load_item(Json(id)))
            inv.add(*kind, static_cast<int>(load_int(count, 0, kMaxSavedCount)));
    return inv;
}

// The deliveries every game had before they were made up per game, chain
// by chain, each chain in order: what saves from then name theirs by (their
// progress, and the sector each was taken in).
std::vector<Delivery> table_deliveries() {
    using enum ItemKind;
    struct Row {
        const char* name;
        int chain;
        std::vector<ItemStack> wants;
    };
    static const std::vector<Row> rows = {
        {"Hull plating", 0, {{IronPlate, 60}, {Gear, 30}}},
        {"Girders", 0, {{Steel, 40}, {Gear, 40}}},
        {"Frame order", 0, {{StructuralFrame, 30}, {Steel, 40}}},
        {"Armored keel", 0, {{StructuralFrame, 60}, {IridiumPlate, 60}}},
        {"Wiring loom", 1, {{CopperPlate, 40}, {Circuit, 40}}},
        {"Control boards", 1, {{Circuit, 100}, {Glass, 30}}},
        {"Guidance cores", 1, {{AdvancedCircuit, 50}, {Plastic, 30}}},
        {"Mainframe", 1, {{Processor, 30}, {AdvancedCircuit, 40}}},
        {"Fuel run", 2, {{FuelCell, 40}, {IronPlate, 40}}},
        {"Tanker contract", 2, {{FuelCell, 80}, {Steel, 20}}},
        {"Reactor feed", 2, {{FuelCell, 120}, {Silicon, 40}, {Steel, 20}}},
        {"Picket resupply", 2, {{FuelCell, 150}, {FocusCrystal, 30}}},
        {"Lens blanks", 3, {{Glass, 50}, {CopperPlate, 30}}},
        {"Telescope mounts", 3, {{Glass, 80}, {Steel, 30}}},
        {"Sensor array", 3, {{Silicon, 80}, {Glass, 100}, {AdvancedCircuit, 20}}},
        {"Deep-field optics", 3, {{FocusCrystal, 40}, {Glass, 120}}},
        {"Outpost kit", 4, {{Steel, 30}, {Circuit, 50}}},
        {"Habitat ring", 4, {{StructuralFrame, 20}, {AdvancedCircuit, 20}}},
        {"Iridium bulkheads", 4, {{IridiumPlate, 100}, {StructuralFrame, 40}}},
        {"Command spire", 4, {{Processor, 40}, {IridiumPlate, 80}, {FocusCrystal, 20}}},
    };
    std::vector<Delivery> table;
    for (const Row& row : rows)
        table.push_back({row.name, row.chain, row.wants, delivery_points(row.wants)});
    return table;
}

}  // namespace

// ---------------------------------------------------------------------------
// The simulation's state
// ---------------------------------------------------------------------------

// The private state of the simulation classes, which they open to this one
// struct (see their `friend struct SaveAccess`).
struct SaveAccess {
    // A building's own state, added to its object `j` (after its kind and
    // position).
    static void save_state(Json& j, const Building& b) {
        if (const auto* bridge = dynamic_cast<const Bridge*>(&b)) {
            j["inventory"] = save_inventory(bridge->inventory);
            Json jobs = Json::array();
            for (const CraftJob& job : bridge->queue)
                jobs.push_back({{"recipe", save_recipe(job.recipe)}, {"elapsed", job.elapsed}});
            j["queue"] = std::move(jobs);
            // Item requests, in the order they were asked for; only when
            // there are any.
            if (!bridge->requests.empty()) {
                Json requests = Json::array();
                for (const ItemStack& r : bridge->requests)
                    requests.push_back({{"item", item_id(r.kind)}, {"count", r.count}});
                j["requests"] = std::move(requests);
            }
        } else if (const auto* c = dynamic_cast<const Collector*>(&b)) {
            j["progress"] = c->progress;
            j["target"] = item_id(c->target);
            j["caught"] = save_inventory(c->caught);
            // Running only on request, only when it does.
            if (c->only_when_requested)
                j["only_when_requested"] = true;
        } else if (const auto* belt = dynamic_cast<const Conveyor*>(&b)) {
            Json items = Json::array();
            for (const BeltItem& item : belt->get_items()) {
                Json saved = {{"item", item_id(item.kind)}, {"pos", item.pos}};
                // Which side it came on by, for drawing it on its way in
                // (see BeltSide); only for the sides.
                if (item.from != BeltSide::Back)
                    saved["from"] = item.from == BeltSide::Left ? "left" : "right";
                items.push_back(std::move(saved));
            }
            j["items"] = std::move(items);
        } else if (const auto* sorter = dynamic_cast<const Sorter*>(&b)) {
            j["filter"] = save_optional_item(sorter->get_filter());
            j["next_right"] = sorter->next_right;
        } else if (const auto* junction = dynamic_cast<const Junction*>(&b)) {
            // The items crossing each way, front first.
            Json lanes = Json::object();
            for (int d = 0; d < 4; ++d) {
                Json lane = Json::array();
                for (const JunctionItem& item : junction->lanes[static_cast<std::size_t>(d)])
                    lane.push_back({{"item", item_id(item.kind)}, {"elapsed", item.elapsed}});
                lanes[direction_id(static_cast<Direction>(d))] = std::move(lane);
            }
            j["lanes"] = std::move(lanes);
        } else if (const auto* unloader = dynamic_cast<const Unloader*>(&b)) {
            j["filter"] = save_optional_item(unloader->filter);
            j["cooldown"] = unloader->cooldown;
            j["next_kind"] = unloader->next_kind;
        } else if (const auto* router = dynamic_cast<const Router*>(&b)) {
            j["held"] = save_optional_item(router->held);
            j["came_from"] = direction_id(router->came_from);
            j["elapsed"] = router->elapsed;
            j["next_out"] = direction_id(router->next_out);
        } else if (const auto* hold = dynamic_cast<const CargoHold*>(&b)) {
            j["stored"] = save_inventory(hold->stored);
        } else if (const auto* provider = dynamic_cast<const Provider*>(&b)) {
            // Nothing it took: that's passed on by the end of each tick.
            j["cooldown"] = provider->cooldown;
        } else if (const auto* requester = dynamic_cast<const Requester*>(&b)) {
            j["filter"] = save_optional_item(requester->filter);
            j["buffer"] = save_inventory(requester->buffer);
            j["cooldown"] = requester->cooldown;
            j["last_received"] = requester->last_received;
        } else if (const auto* thruster = dynamic_cast<const Thruster*>(&b)) {
            j["fuel"] = thruster->fuel;
        } else if (const auto* weapon = dynamic_cast<const Weapon*>(&b)) {
            j["fuel"] = weapon->fuel;
            j["ammo"] = weapon->ammo;
            j["charge"] = weapon->charge;
            j["stun"] = weapon->stun;
        } else if (const auto* shield = dynamic_cast<const ShieldProjector*>(&b)) {
            j["recharge"] = shield->recharge;
            j["stun"] = shield->stun;
        } else if (const auto* m = dynamic_cast<const Machine*>(&b)) {
            j["recipe"] = save_recipe(m->recipe);
            // How far along the craft under way is, or null when idle.
            j["work"] = m->work ? Json(*m->work) : Json(nullptr);
            j["input"] = save_inventory(m->input);
            j["output"] = save_inventory(m->output);
            if (m->only_when_requested)
                j["only_when_requested"] = true;
        }
    }

    // The fleet's progress: the seed its deliveries are made up from, and
    // every delivery made up so far, in order (name, chain, what it wants,
    // what it pays, complete, and what has been delivered toward it); the
    // points to spend and earned all game; and the techs bought, by name.
    static Json save_progress(const Progress& progress) {
        Json deliveries = Json::array();
        for (std::size_t d = 0; d < progress.deliveries_.size(); ++d) {
            const Delivery& delivery = progress.deliveries_[d];
            Json wants = Json::array();
            Json delivered = Json::object();
            for (const ItemStack& want : delivery.wants) {
                wants.push_back({{"item", item_id(want.kind)}, {"count", want.count}});
                if (const int n = progress.delivered(d, want.kind); n > 0 && !progress.complete_[d])
                    delivered[item_id(want.kind)] = n;
            }
            Json jd = {{"name", delivery.name},
                       {"chain", delivery.chain},
                       {"wants", std::move(wants)},
                       {"points", delivery.points},
                       {"standing", delivery.standing},
                       {"known", delivery.known},
                       {"done", static_cast<bool>(progress.complete_[d])}};
            if (!delivered.empty())
                jd["delivered"] = std::move(delivered);
            deliveries.push_back(std::move(jd));
        }
        Json techs = Json::array();
        for (std::size_t t = 0; t < all_techs().size(); ++t)
            if (progress.bought_[t])
                techs.push_back(all_techs()[t].name);
        Json j = {{"delivery_seed", progress.seed_},
                  {"deliveries", std::move(deliveries)},
                  {"points", progress.points_},
                  {"earned", progress.earned_},
                  {"techs", std::move(techs)}};
        // The levels of research bought, by line (none, in saves from before
        // there was any).
        Json research = Json::object();
        for (int r = 0; r < kResearchCount; ++r)
            if (const int level = progress.research_[static_cast<std::size_t>(r)]; level > 0)
                research[research_line(static_cast<Research>(r)).name] = level;
        if (!research.empty())
            j["research"] = std::move(research);
        // The kinds of weapon found.
        Json found = Json::array();
        for (const ItemKind w : progress.found)
            found.push_back(item_id(w));
        j["found_weapons"] = std::move(found);
        return j;
    }

    // The deliveries of a save from before they were made up per game (an
    // object of them by name, from the one table every game had): that
    // table's, as it was, with the complete ones ({"done": true}) and those
    // with something delivered toward them ({"done": false, "delivered":
    // {item counts}}) as saved. One no longer known is left out.
    static void load_table_deliveries(const Json& deliveries, Progress& progress) {
        const std::vector<Delivery> table = table_deliveries();
        progress.deliveries_ = table;
        progress.complete_.assign(table.size(), false);
        progress.delivered_.assign(table.size(), std::array<int, kItemKindCount>{});
        std::vector<std::pair<std::size_t, const Json*>> partial;
        for (const auto& [name, jd] : deliveries.items()) {
            const auto known = std::find_if(table.begin(), table.end(), [&](const Delivery& d) { return name == d.name; });
            if (known == table.end())
                continue;
            const auto d = static_cast<std::size_t>(known - table.begin());
            if (jd.at("done").get<bool>())
                progress.complete_[d] = true;
            else
                partial.emplace_back(d, &jd);
        }
        for (const auto& [d, jd] : partial)
            if (const auto delivered = jd->find("delivered"); delivered != jd->end())
                load_delivered(*delivered, d, progress);
    }

    // What was delivered toward delivery `d` (not complete), by item.
    static void load_delivered(const Json& delivered, std::size_t d, Progress& progress) {
        const Delivery& delivery = progress.deliveries_[d];
        if (!delivered.is_object())
            throw LoadError("expected an object of item counts, not " + delivered.dump());
        for (const auto& [id, count] : delivered.items()) {
            const std::optional<ItemKind> kind = load_item(Json(id));
            if (!kind)
                continue;
            const std::vector<ItemStack>& wants = delivery.wants;
            const auto want = std::find_if(wants.begin(), wants.end(), [&](const ItemStack& w) { return w.kind == *kind; });
            if (want == wants.end())
                throw LoadError(std::string(id) + " delivered toward " + delivery.name + ", which doesn't want it");
            progress.delivered_[d][static_cast<std::size_t>(*kind)] = static_cast<int>(load_int(count, 0, want->count));
        }
    }

    // The deliveries as saved, each made up for the game it was saved from.
    // A delivery wanting only items no longer known is left out, as is
    // what it wants of one.
    static void load_made_up_deliveries(const Json& deliveries, Progress& progress) {
        progress.deliveries_.clear();
        progress.complete_.clear();
        progress.delivered_.clear();
        for (const Json& jd : load_array(deliveries, "deliveries")) {
            Delivery delivery;
            delivery.name = load_string(jd.at("name"), "a delivery name");
            delivery.chain = static_cast<int>(load_int(jd.at("chain"), 0, kDeliveryChains - 1));
            for (const Json& jw : load_array(jd.at("wants"), "a delivery's wants")) {
                const std::optional<ItemKind> kind = load_item(jw.at("item"));
                if (!kind)
                    continue;
                if (item_category(*kind) == ItemCategory::Placeable)
                    throw LoadError(delivery.name + " wants a building");
                if (std::any_of(delivery.wants.begin(), delivery.wants.end(),
                                [&](const ItemStack& w) { return w.kind == *kind; }))
                    throw LoadError(delivery.name + " wants " + item_id(*kind) + " twice");
                delivery.wants.push_back({*kind, static_cast<int>(load_int(jw.at("count"), 1, 100'000'000))});
            }
            delivery.points = static_cast<int>(load_int(jd.at("points"), 1, 1'000'000'000));
            // Saved since standing orders were told from older saves' table
            // orders; before then, every delivery of an endless chain named
            // with its number ("... #3") was one, and the table's weren't.
            const auto standing = jd.find("standing");
            delivery.standing = standing != jd.end()
                                    ? standing->get<bool>()
                                    : chain_endless(delivery.chain) && delivery.name.find(" #") != std::string::npos;
            // Saved since orders moved on to better goods only once a tech
            // brought one; before then, as if the goods were picked now.
            const auto known = jd.find("known");
            delivery.known = known != jd.end() ? static_cast<int>(load_int(*known, 0, 1000))
                                               : progress.goods_known(delivery.chain);
            if (delivery.wants.empty())
                continue;
            progress.deliveries_.push_back(std::move(delivery));
            progress.complete_.push_back(jd.at("done").get<bool>());
            progress.delivered_.push_back({});
            if (const auto delivered = jd.find("delivered"); delivered != jd.end()) {
                if (progress.complete_.back())
                    throw LoadError(progress.deliveries_.back().name + " complete, with some delivered toward it");
                load_delivered(*delivered, progress.deliveries_.size() - 1, progress);
            }
        }
    }

    // A delivery or tech no longer known is left out, and what was delivered
    // of an item no longer known with it.
    static Progress load_progress_of(const Json& j, std::uint64_t fallback_seed, const Reserves& left) {
        Progress progress;
        progress.supply_ = left;
        progress.points_ = static_cast<int>(load_int(j.at("points"), 0, 1'000'000'000));
        const std::vector<Tech>& techs = all_techs();
        for (const Json& jt : load_array(j.at("techs"), "techs")) {
            const std::string name = load_string(jt, "a tech");
            const auto known = std::find_if(techs.begin(), techs.end(), [&](const Tech& t) { return name == t.name; });
            if (known == techs.end())
                continue;
            const auto t = static_cast<std::size_t>(known - techs.begin());
            if (progress.bought_[t])
                throw LoadError(name + " bought twice");
            progress.bought_[t] = true;
        }
        for (std::size_t t = 0; t < techs.size(); ++t)
            if (progress.bought_[t])
                for (const std::size_t before : tech_prerequisites(t))
                    if (!progress.bought_[before])
                        throw LoadError(std::string(techs[t].name) + " bought before " + techs[before].name);
        // The levels of research bought (none, without them); a line no
        // longer known is left out.
        if (const auto research = j.find("research"); research != j.end()) {
            if (!research->is_object())
                throw LoadError("expected an object of research levels, not " + research->dump());
            for (const auto& [name, level] : research->items())
                if (const std::optional<Research> r = research_from_name(name)) {
                    progress.research_[static_cast<std::size_t>(*r)] =
                        static_cast<int>(load_int(level, 0, kResearchMaxLevel));
                    if (progress.research_level(*r) > 0 && !progress.bought(tech_index(research_line(*r).after)))
                        throw LoadError(name + " researched before " + research_line(*r).after);
                }
        }
        // The weapons found (none, without the list): before the
        // deliveries, which check what is open.
        if (const auto found = j.find("found_weapons"); found != j.end())
            for (const Json& w : load_array(*found, "found weapons")) {
                const std::optional<ItemKind> weapon = load_item(w);
                if (!weapon)
                    continue;  // an item no longer known
                if (!is_weapon(*weapon))
                    throw LoadError(std::string(item_id(*weapon)) + " found as a weapon, which it isn't");
                if (!progress.add_found(*weapon))
                    throw LoadError(std::string(item_id(*weapon)) + " found twice");
            }
        // Saved with the seed since deliveries were made up per game; before
        // then, the one table every game had, and the standing orders after
        // it are made up from `fallback_seed` (the game's own).
        progress.seed_ = fallback_seed;
        if (const auto seed = j.find("delivery_seed"); seed != j.end()) {
            if (!seed->is_number_unsigned())
                throw LoadError("expected the delivery seed, not " + seed->dump());
            progress.seed_ = seed->get<std::uint64_t>();
        }
        const Json& deliveries = j.at("deliveries");
        if (deliveries.is_object())
            load_table_deliveries(deliveries, progress);
        else
            load_made_up_deliveries(deliveries, progress);
        // No endless chain's order still to make wants fuel cells (the
        // fleet's jump fuel, which a provider fed from the bridge would hand
        // over), as older saves' did: they're struck from it (with what was
        // delivered of them), and one with everything else in is made,
        // paying what it pays now.
        long long made_on_load = 0;
        for (std::size_t d = 0; d < progress.deliveries_.size(); ++d) {
            Delivery& delivery = progress.deliveries_[d];
            if (progress.complete_[d] || !chain_endless(delivery.chain))
                continue;
            std::vector<ItemStack>& wants = delivery.wants;
            const auto cells = std::find_if(wants.begin(), wants.end(),
                                            [](const ItemStack& w) { return w.kind == ItemKind::FuelCell; });
            if (cells == wants.end() || wants.size() == 1)
                continue;
            wants.erase(cells);
            progress.delivered_[d][static_cast<std::size_t>(ItemKind::FuelCell)] = 0;
            delivery.points = delivery_points(wants);
            if (std::all_of(wants.begin(), wants.end(),
                            [&](const ItemStack& w) { return progress.delivered(d, w.kind) >= w.count; })) {
                progress.complete_[d] = true;
                progress.points_ += delivery.points;
                made_on_load += delivery.points;
            }
        }
        // Each chain's complete ones before the rest, something delivered
        // only toward open ones, and none with everything in but not complete.
        for (std::size_t d = 0; d < progress.deliveries_.size(); ++d) {
            const Delivery& delivery = progress.deliveries_[d];
            if (progress.complete_[d]) {
                if (const std::optional<std::size_t> before = progress.delivery_before(d);
                    before && !progress.complete_[*before])
                    throw LoadError(delivery.name + " complete before " + progress.deliveries_[*before].name);
                for (const ItemStack& want : delivery.wants)
                    progress.delivered_[d][static_cast<std::size_t>(want.kind)] = want.count;
                continue;
            }
            const bool any_in = std::any_of(delivery.wants.begin(), delivery.wants.end(),
                                            [&](const ItemStack& w) { return progress.delivered(d, w.kind) > 0; });
            if (any_in && !progress.open(d))
                throw LoadError("something delivered toward " + delivery.name + ", which isn't open");
            // A delivery completes as soon as everything it wants is in.
            if (std::all_of(delivery.wants.begin(), delivery.wants.end(),
                            [&](const ItemStack& w) { return progress.delivered(d, w.kind) >= w.count; }))
                throw LoadError("everything " + delivery.name + " wants delivered, but not complete");
        }
        // Earned all game: saved since endless deliveries; before then, what
        // the deliveries made paid (the only way to earn: currency the debug
        // menu gave, and techs it granted, don't count).
        long long paid = 0;
        for (std::size_t d = 0; d < progress.deliveries_.size(); ++d)
            paid += progress.complete_[d] ? progress.deliveries_[d].points : 0;
        if (const auto earned = j.find("earned"); earned != j.end())
            progress.earned_ = load_int(*earned, 0, 1'000'000'000'000'000) + made_on_load;
        else
            progress.earned_ = paid;
        // An endless chain with nothing left to make (an older save's, its
        // table done) gets its next.
        progress.extend_endless();
        return progress;
    }

    // Whether a machine or collector runs only on request: not, in saves
    // from before it could.
    static bool load_on_request(const Json& j) {
        const auto on = j.find("only_when_requested");
        return on != j.end() && on->get<bool>();
    }

    // Reads a building's own state from `j` into the new building `b`. A
    // bridge already follows the fleet's progress (loaded first: the craft
    // queue may only hold unlocked recipes).
    static void load_state(const Json& j, Building& b) {
        if (auto* bridge = dynamic_cast<Bridge*>(&b)) {
            bridge->inventory = load_inventory(j.at("inventory"));
            const Progress& progress = *bridge->progress;
            const Json& jobs = load_array(j.at("queue"), "crafts");
            if (jobs.size() > kMaxSavedQueue)
                throw LoadError("too many crafts queued");
            for (const Json& job : jobs) {
                // A craft of an unknown recipe is dropped, its ingredients
                // (taken when it was queued) with it.
                const Recipe* recipe = load_recipe(job.at("recipe"));
                if (!recipe)
                    continue;
                if (!recipe->hand_craftable || !progress.unlocked(*recipe))
                    throw LoadError("the bridge can't craft " + job.at("recipe").dump());
                // A job finishes (and leaves the queue) when it reaches the
                // recipe's ticks.
                bridge->queue.push_back({recipe, load_progress(job.at("elapsed"), recipe->ticks)});
            }
            // None in saves from before there were requests.
            const auto requests = j.find("requests");
            for (const Json& r : requests == j.end() ? Json::array() : load_array(*requests, "requests")) {
                const std::optional<ItemKind> requested = load_item(r.at("item"));
                if (!requested)
                    continue;
                const ItemKind kind = *requested;
                if (is_layout_part(kind))
                    throw LoadError(std::string("a request for ") + item_id(kind) + ", which only comes with a layout");
                if (bridge->request_for(kind))
                    throw LoadError(std::string("two requests for ") + item_id(kind));
                bridge->requests.push_back({kind, static_cast<int>(load_int(r.at("count"), 0, kMaxRequest))});
            }
        } else if (auto* c = dynamic_cast<Collector*>(&b)) {
            // A catch takes progress back down when it reaches the
            // interval; any more than that is taken as a catch about due.
            c->progress = std::min(load_tick(j.at("progress")), c->spec->interval - 1);
            if (const std::optional<ItemKind> target = load_item(j.at("target"))) {
                if (!c->can_target(*target))
                    throw LoadError(std::string(item_id(*c->item_kind())) + " can't gather " + item_id(*target));
                c->target = *target;
            }
            c->caught = load_inventory(j.at("caught"));
            c->only_when_requested = load_on_request(j);
        } else if (auto* belt = dynamic_cast<Conveyor*>(&b)) {
            for (const Json& item : load_array(j.at("items"), "belt items")) {
                const std::optional<ItemKind> kind = load_item(item.at("item"));
                if (!kind)
                    continue;  // gone, leaving a gap
                // A tunnel's items may be on their way underground.
                const int furthest = dynamic_cast<const Tunnel*>(belt) ? kBeltLength * kTunnelRange : kBeltLength;
                const int pos = static_cast<int>(load_int(item.at("pos"), 0, furthest));
                if (!belt->has_room_at(pos))
                    throw LoadError("belt items too close together");
                // Older saves (and items in at the back) have no side.
                BeltSide from = BeltSide::Back;
                if (item.contains("from")) {
                    const std::string side = load_string(item.at("from"), "a belt side");
                    if (side != "left" && side != "right")
                        throw LoadError("unknown belt side " + side);
                    from = side == "left" ? BeltSide::Left : BeltSide::Right;
                }
                belt->insert(*kind, pos, from);
            }
        } else if (auto* sorter = dynamic_cast<Sorter*>(&b)) {
            sorter->set_filter(load_item(j.at("filter")));
            sorter->next_right = j.at("next_right").get<bool>();
        } else if (auto* junction = dynamic_cast<Junction*>(&b)) {
            const Json& lanes = j.at("lanes");
            for (int d = 0; d < 4; ++d) {
                const Json& lane = load_array(lanes.at(direction_id(static_cast<Direction>(d))), "junction items");
                if (lane.size() > kJunctionCapacity)
                    throw LoadError("too many items in a junction");
                for (const Json& item : lane)
                    if (const std::optional<ItemKind> kind = load_item(item.at("item")))
                        junction->lanes[static_cast<std::size_t>(d)].push_back(
                            {*kind, load_tick(item.at("elapsed"), kJunctionTicks)});
            }
        } else if (auto* unloader = dynamic_cast<Unloader*>(&b)) {
            unloader->filter = load_item(j.at("filter"));
            unloader->cooldown = load_tick(j.at("cooldown"), kUnloaderTicks);
            // Only where it starts looking next: a save from when there were
            // other items may point past the end, which wraps round.
            unloader->next_kind = static_cast<std::size_t>(load_int(j.at("next_kind"), 0, INT32_MAX)) %
                                  static_cast<std::size_t>(kItemKindCount);
        } else if (auto* router = dynamic_cast<Router*>(&b)) {
            router->held = load_item(j.at("held"));
            router->came_from = load_direction(j.at("came_from"));
            router->elapsed = load_tick(j.at("elapsed"), kRouterTicks);
            router->next_out = load_direction(j.at("next_out"));
        } else if (auto* hold = dynamic_cast<CargoHold*>(&b)) {
            hold->stored = load_inventory(j.at("stored"));
        } else if (auto* provider = dynamic_cast<Provider*>(&b)) {
            // What it held, in saves from before it passed items straight
            // on, goes to its ship's bridge (see load_building).
            provider->cooldown = load_tick(j.at("cooldown"), kLinkTicks);
        } else if (auto* requester = dynamic_cast<Requester*>(&b)) {
            requester->filter = load_item(j.at("filter"));
            requester->buffer = load_inventory(j.at("buffer"));
            if (requester->buffer.total() > kRequesterBuffer)
                throw LoadError("too many items in a requester");
            requester->cooldown = load_tick(j.at("cooldown"), kLinkTicks);
            // Saves from before requesters took turns by how long they'd
            // waited have none: never, as for a new one.
            if (const auto last = j.find("last_received"); last != j.end())
                requester->last_received = load_tick(*last);
        } else if (auto* thruster = dynamic_cast<Thruster*>(&b)) {
            thruster->fuel = static_cast<int>(load_int(j.at("fuel"), 0, kThrusterCharge));
        } else if (auto* weapon = dynamic_cast<Weapon*>(&b)) {
            weapon->fuel = static_cast<int>(load_int(j.at("fuel"), 0, kWeaponFuelCapacity));
            weapon->ammo = static_cast<int>(load_int(j.at("ammo"), 0, kWeaponAmmoCapacity));
            weapon->charge =
                static_cast<int>(load_int(j.at("charge"), 0, static_cast<std::int64_t>(weapon->spec->charge) * kChargeScale));
            weapon->stun = load_tick(j.at("stun"), kMaxStun);
        } else if (auto* shield = dynamic_cast<ShieldProjector*>(&b)) {
            shield->recharge = load_tick(j.at("recharge"), kShieldRecharge);
            shield->stun = load_tick(j.at("stun"), kMaxStun);
        } else if (auto* m = dynamic_cast<Machine*>(&b)) {
            // An unknown recipe: none now, and a craft of it under way
            // dropped, its ingredients with it.
            const Recipe* recipe = load_recipe(j.at("recipe"));
            if (recipe && !m->can_run(*recipe))
                throw LoadError(std::string(item_id(*m->item_kind())) + " can't run " + recipe_name(*recipe));
            m->recipe = recipe;
            if (const Json& work = j.at("work"); recipe && !work.is_null()) {
                // A craft finishes (and work resets) when it reaches the
                // recipe's ticks.
                m->work = load_progress(work, recipe->ticks);
            }
            m->input = load_inventory(j.at("input"));
            m->output = load_inventory(j.at("output"));
            m->only_when_requested = load_on_request(j);
        }
    }

    // The layout (which the hull is), then every building in placement order
    // (which is also the order they tick in), its bridge and engines included.
    static Json save_ship(const Ship& ship) {
        Json buildings = Json::array();
        for (const GridPos p : ship.placed) {
            const Building& b = *ship.building_anchored_at(p);
            const std::optional<ItemKind> kind = b.item_kind();
            Json j = {
                {"kind", kind ? item_id(*kind) : kBridgeId},
                {"x", p.x},
                {"y", p.y},
                {"facing", direction_id(b.facing())},
                {"output_side", b.next_output_side},
            };
            // Health only when it isn't full.
            if (b.damaged())
                j["hp"] = b.hp;
            save_state(j, b);
            buildings.push_back(std::move(j));
        }
        return {{"layout", ship.layout->id}, {"buildings", std::move(buildings)}};
    }

    // Rebuilds the grids through Ship::add_building, so the anchor and
    // placement order come out as placing them would make them, checking the
    // placement rules a game can't break. Its bridge follows `progress`.
    static Ship load_ship(const Json& j, const std::shared_ptr<Progress>& progress) {
        Ship ship;
        const std::string id = load_string(j.at("layout"), "a ship layout");
        const ShipLayout* layout = find_layout(id);
        if (!layout)
            throw LoadError("unknown ship layout: " + id);
        ship.set_hull(*layout);
        Inventory held;  // by providers, in older saves
        for (const Json& b : load_array(j.at("buildings"), "buildings"))
            load_building(b, ship, progress, held);

        // The bridge and every engine where the layout has them, and no others.
        if (!ship.bridge || ship.building_anchored_at(layout_to_grid(*layout, layout->bridge)) != ship.bridge)
            throw LoadError("the ship has no bridge where its layout has it");
        for (const GridPos e : layout->engines)
            if (!dynamic_cast<const Thruster*>(ship.building_anchored_at(layout_to_grid(*layout, e))))
                throw LoadError("an engine missing from where the ship's layout has it");
        if (ship.thrusters().size() != layout->engines.size())
            throw LoadError("more engines than the ship's layout has");
        ship.inventory().add(held.stacks());
        return ship;
    }

    // What a provider held, in a save from before providers passed items
    // straight on, is added to `held`, for the ship's bridge.
    static void load_building(const Json& j, Ship& ship, const std::shared_ptr<Progress>& progress, Inventory& held) {
        const Json& kind_json = j.at("kind");
        std::unique_ptr<Building> b;
        if (kind_json == kBridgeId) {
            if (ship.bridge)
                throw LoadError("more than one bridge");
            auto bridge = std::make_unique<Bridge>();
            bridge->share_progress(progress);
            b = std::move(bridge);
        } else {
            const std::optional<ItemKind> known = load_item(kind_json);
            if (!known)
                return;  // never there
            const ItemKind kind = *known;
            if (!is_building(kind))
                throw LoadError(std::string("not a building: ") + item_id(kind));
            b = make_building(kind, load_direction(j.at("facing")));
        }
        // push_output keeps it below the number of cells around the footprint.
        b->next_output_side = static_cast<std::size_t>(load_int(j.at("output_side"), 0, 1'000));
        // Only an engine stays at 0 (knocked offline): anything else is
        // destroyed, and the bridge's ship lost.
        if (const auto hp = j.find("hp"); hp != j.end())
            b->hp = static_cast<int>(load_int(*hp, dynamic_cast<const Thruster*>(b.get()) ? 0 : 1, b->max_hp()));

        const GridPos p{load_coord(j.at("x")), load_coord(j.at("y"))};
        const GridSize size = b->footprint();
        if (!ship.in_bounds({p.x + size.w - 1, p.y + size.h - 1}))
            throw LoadError("a building sticks out of the grid");
        for (int y = p.y; y < p.y + size.h; ++y)
            for (int x = p.x; x < p.x + size.w; ++x) {
                if (!ship.has_hull({x, y}))
                    throw LoadError("a building without the hull it needs under it");
                if (ship.anchor_of({x, y}))
                    throw LoadError("buildings overlap");
            }

        if (const std::optional<ItemKind> kind = b->item_kind())
            if (const BuildResult ports = ship.check_ports(*kind, p, size); ports != BuildResult::Ok)
                throw LoadError(std::string("a ") + item_id(*kind) + " not where the ports allow: " + describe(ports));

        load_state(j, *b);
        if (dynamic_cast<const Provider*>(b.get()))
            if (const auto stored = j.find("stored"); stored != j.end())
                held.add(load_inventory(*stored).stacks());
        if (auto* bridge = dynamic_cast<Bridge*>(b.get()))
            ship.bridge = bridge;
        ship.add_building(p, std::move(b));
    }

    // A fight: the sector, the enemy's class and ship, and the shots on
    // their way.
    static Json save_engagement(const Engagement& e) {
        Json shots = Json::array();
        for (const Shot& shot : e.shots)
            shots.push_back({
                {"at_enemy", shot.at_enemy},
                {"ship", shot.ship},
                {"weapon", item_id(shot.weapon)},
                {"x", shot.cell.x},
                {"y", shot.cell.y},
                {"sweep", direction_id(shot.sweep)},
                {"fired", shot.fired},
                {"lands", shot.lands},
            });
        return {{"sector", e.sector},
                {"enemy", enemy_id(e.enemy)},
                {"ship", save_ship(e.ship)},
                {"shots", std::move(shots)}};
    }

    // `now`: the World's tick, which shots land after; the fight is in one
    // of `map`'s sectors that has its enemy waiting, and some of `fleet`'s
    // ships are there.
    static Engagement load_engagement(const Json& j, Tick now, const StarMap& map, const Fleet& fleet) {
        Engagement e;
        e.sector = static_cast<int>(load_int(j.at("sector"), 0, map.size() - 1));
        const std::optional<EnemyClass> enemy = enemy_from_id(load_string(j.at("enemy"), "an enemy class"));
        if (!enemy)
            throw LoadError("an unknown enemy: " + j.at("enemy").dump());
        e.enemy = *enemy;
        if (map.at(e.sector).enemy != e.enemy)
            throw LoadError("a fight with an enemy that isn't in its sector");
        if (std::none_of(fleet.ships.begin(), fleet.ships.end(),
                         [&](const std::unique_ptr<FleetShip>& s) { return s->sector == e.sector; }))
            throw LoadError("a fight with none of the fleet's ships there");
        // The enemy's bridge follows a progress of its own: it crafts nothing.
        e.ship = load_ship(j.at("ship"), std::make_shared<Progress>());
        // Its health is saved only when hurt, so a full one reads as any
        // bridge's full health.
        if (const Bridge& b = e.ship.get_bridge(); b.damaged() && b.get_hp() > e.design().hull)
            throw LoadError("an enemy's bridge tougher than its class");
        e.ship.get_bridge().set_max_hp(e.design().hull);
        if (e.ship.get_layout()->id != std::string_view(e.design().layout))
            throw LoadError("an enemy ship in another class's layout");
        if (e.ship.bridge_destroyed())
            throw LoadError("an enemy beaten but still fighting");
        const Json& shots = load_array(j.at("shots"), "shots");
        if (shots.size() > 10'000)
            throw LoadError("too many shots");
        for (const Json& js : shots) {
            Shot shot;
            shot.at_enemy = js.at("at_enemy").get<bool>();
            shot.ship = static_cast<int>(load_int(js.at("ship"), 1, fleet.next_id - 1));
            const std::optional<ItemKind> weapon = load_item(js.at("weapon"));
            if (!weapon)
                continue;  // a weapon no longer known: its shot is lost
            if (!is_weapon(*weapon))
                throw LoadError(std::string("a shot from ") + item_id(*weapon) + ", which isn't a weapon");
            shot.weapon = *weapon;
            shot.cell = {load_coord(js.at("x")), load_coord(js.at("y"))};
            shot.sweep = load_direction(js.at("sweep"));
            shot.lands = load_tick(js.at("lands"), now + kMaxFlight);
            if (shot.lands <= now)
                throw LoadError("a shot that should have landed already");
            shot.fired = load_tick(js.at("fired"), shot.lands);
            e.shots.push_back(shot);
        }
        return e;
    }

    // The ships, oldest first, and the cargo in flight between them.
    static Json save_fleet(const Fleet& fleet) {
        Json ships = Json::array();
        for (const std::unique_ptr<FleetShip>& s : fleet.ships) {
            Json ship = {{"id", s->id},
                         {"name", s->name},
                         {"sector", s->sector},
                         {"ship", save_ship(s->ship)}};
            // Only while it has a target.
            if (s->target)
                ship["target"] = {{"x", s->target->x}, {"y", s->target->y}};
            // Only for a provider.
            if (s->provides)
                ship["provides"] = true;
            ships.push_back(std::move(ship));
        }
        Json transfers = Json::array();
        for (const Transfer& t : fleet.transfers) {
            Inventory items;
            items.add(t.items);
            Json transfer = {{"from", t.from}, {"to", t.to}, {"items", save_inventory(items)}, {"arrives", t.arrives}};
            // Only for cargo a provider sent.
            if (t.automatic)
                transfer["automatic"] = true;
            transfers.push_back(std::move(transfer));
        }
        Json j = {
            {"next_ship_id", fleet.next_id},
            {"progress", save_progress(*fleet.progress)},
            {"ships", std::move(ships)},
            {"transfers", std::move(transfers)},
        };
        // Part-filled pods providers are holding back, and since when; only
        // when there are some.
        if (!fleet.partial_since.empty()) {
            Json waiting = Json::array();
            for (const auto& [pair, since] : fleet.partial_since)
                waiting.push_back({{"from", pair.first}, {"to", pair.second}, {"since", since}});
            j["waiting"] = std::move(waiting);
        }
        return j;
    }

    // A number particular to `map` (from its sectors' names and places): a
    // game's own seed, for what a save from before seeds were saved lacks.
    static std::uint64_t map_fingerprint(const StarMap& map) {
        std::uint64_t h = 0xCBF29CE484222325ull;  // FNV-1a
        const auto mix = [&](std::string_view bytes) {
            for (const char c : bytes) {
                h ^= static_cast<unsigned char>(c);
                h *= 0x100000001B3ull;
            }
        };
        for (const Sector& s : map.sectors) {
            mix(s.name);
            mix(std::to_string(s.x) + "," + std::to_string(s.y) + ";");
        }
        return h;
    }

    // `now`: the World's tick, which cargo in flight lands after; ships are
    // in one of `map`'s visited sectors.
    static Fleet load_fleet(const Json& j, Tick now, const StarMap& map) {
        Fleet fleet;
        fleet.next_id = static_cast<int>(load_int(j.at("next_ship_id"), 2, 1'000'000));
        *fleet.progress = load_progress_of(j.at("progress"), map_fingerprint(map), map.total_left());
        for (const Json& s : load_array(j.at("ships"), "ships")) {
            const int id = static_cast<int>(load_int(s.at("id"), 1, fleet.next_id - 1));
            if (fleet.find(id))
                throw LoadError("two ships with id " + std::to_string(id));
            std::string name = load_string(s.at("name"), "a ship name");
            const int sector = static_cast<int>(load_int(s.at("sector"), 0, map.size() - 1));
            if (!map.at(sector).visited)
                throw LoadError("a ship in a sector never visited");
            fleet.ships.push_back(std::make_unique<FleetShip>(FleetShip{
                id, std::move(name), load_ship(s.at("ship"), fleet.progress), sector, std::nullopt}));
            if (const auto target = s.find("target"); target != s.end())
                fleet.ships.back()->target = GridPos{load_coord(target->at("x")), load_coord(target->at("y"))};
            // Not a provider in saves from before there were providers.
            if (const auto provides = s.find("provides"); provides != s.end())
                fleet.ships.back()->provides = provides->get<bool>();
        }
        if (fleet.ships.empty())
            throw LoadError("the fleet has no ships");
        for (const Json& t : load_array(j.at("transfers"), "transfers")) {
            // The ships either end may be gone (the cargo is lost when it lands).
            Transfer transfer;
            transfer.from = static_cast<int>(load_int(t.at("from"), 1, fleet.next_id - 1));
            transfer.to = static_cast<int>(load_int(t.at("to"), 1, fleet.next_id - 1));
            transfer.items = load_inventory(t.at("items")).stacks();
            transfer.arrives = load_tick(t.at("arrives"), now + kTransferTicks);
            if (transfer.arrives <= now)
                throw LoadError("cargo that should have landed already");
            if (const auto automatic = t.find("automatic"); automatic != t.end())
                transfer.automatic = automatic->get<bool>();
            fleet.transfers.push_back(std::move(transfer));
        }
        // None in saves from before there were providers.
        if (const auto waiting = j.find("waiting"); waiting != j.end())
            for (const Json& w : load_array(*waiting, "waiting")) {
                const int from = static_cast<int>(load_int(w.at("from"), 1, fleet.next_id - 1));
                const int to = static_cast<int>(load_int(w.at("to"), 1, fleet.next_id - 1));
                const Tick since = load_tick(w.at("since"), now);
                fleet.partial_since.push_back({{from, to}, since});
            }
        return fleet;
    }

    // Every sector, home first: where it is on the map, its links (by
    // index), what's left to gather (by raw resource), its
    // threat, and what the player knows of it.
    static Json save_map(const StarMap& map) {
        Json sectors = Json::array();
        for (const Sector& s : map.sectors) {
            Json reserves = Json::object();
            for (int r = 0; r < kRawResourceCount; ++r)
                reserves[item_id(kRawResources[r])] = s.reserves[static_cast<std::size_t>(r)];
            sectors.push_back({
                {"name", s.name},
                {"x", s.x},
                {"y", s.y},
                {"neighbors", s.neighbors},
                {"reserves", std::move(reserves)},
                {"threat", s.threat},
                {"enemy", s.enemy ? Json(enemy_id(*s.enemy)) : Json(nullptr)},
                {"beaten", s.beaten},
                {"visited", s.visited},
            });
        }
        // Where each delivery chain is taken, chain by chain.
        return {{"sectors", std::move(sectors)}, {"delivery_chains", map.chain_sectors}};
    }

    // Checks the links: both ways, none to itself or twice, and every
    // sector reachable from home.
    static StarMap load_map(const Json& j) {
        StarMap map;
        const Json& sectors = load_array(j.at("sectors"), "sectors");
        if (sectors.empty() || sectors.size() > 1'000)
            throw LoadError("expected 1 to 1000 sectors");
        const auto n = static_cast<std::int64_t>(sectors.size());
        for (const Json& js : sectors) {
            Sector s;
            s.name = load_string(js.at("name"), "a sector name");
            s.x = load_float(js.at("x"), 10'000.0f);
            s.y = load_float(js.at("y"), 10'000.0f);
            for (const Json& link : load_array(js.at("neighbors"), "sector links"))
                s.neighbors.push_back(static_cast<int>(load_int(link, 0, n - 1)));
            const Json& reserves = js.at("reserves");
            for (int r = 0; r < kRawResourceCount; ++r) {
                const Json& left = reserves.at(item_id(kRawResources[r]));
                s.reserves[static_cast<std::size_t>(r)] = static_cast<int>(load_int(left, 0, 100'000'000));
            }
            if (reserves.size() != static_cast<std::size_t>(kRawResourceCount))
                throw LoadError("reserves of something that isn't a raw resource");
            s.threat = static_cast<int>(load_int(js.at("threat"), 0, kMaxThreat));
            if (const Json& enemy = js.at("enemy"); !enemy.is_null()) {
                s.enemy = enemy_from_id(load_string(enemy, "an enemy class"));
                if (!s.enemy)
                    throw LoadError("an unknown enemy: " + enemy.dump());
            }
            s.beaten = js.at("beaten").get<bool>();
            s.visited = js.at("visited").get<bool>();
            map.sectors.push_back(std::move(s));
        }
        std::vector<bool> reached(map.sectors.size(), false);
        std::vector<int> stack{0};
        reached[0] = true;
        for (int i = 0; i < map.size(); ++i) {
            const std::vector<int>& links = map.at(i).neighbors;
            for (std::size_t k = 0; k < links.size(); ++k) {
                if (links[k] == i || std::find(links.begin(), links.begin() + static_cast<std::ptrdiff_t>(k),
                                               links[k]) != links.begin() + static_cast<std::ptrdiff_t>(k))
                    throw LoadError("a sector linked to itself, or twice to another");
                if (!map.linked(links[k], i))
                    throw LoadError("a sector link only one way");
            }
        }
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            for (const int k : map.at(i).neighbors)
                if (!reached[static_cast<std::size_t>(k)]) {
                    reached[static_cast<std::size_t>(k)] = true;
                    stack.push_back(k);
                }
        }
        if (std::find(reached.begin(), reached.end(), false) != reached.end())
            throw LoadError("a sector out of reach of home");
        // Where each delivery chain is taken: saved by chain since
        // deliveries were made up per game; before then, by the name of
        // each delivery of the one table (a chain's sector is its
        // deliveries', and one no longer known is left out).
        map.chain_sectors.assign(kDeliveryChains, -1);
        if (const auto chains = j.find("delivery_chains"); chains != j.end()) {
            const Json& list = load_array(*chains, "delivery chain sectors");
            if (list.size() != static_cast<std::size_t>(kDeliveryChains))
                throw LoadError("expected a sector for each of " + std::to_string(kDeliveryChains) +
                                " delivery chains");
            for (std::size_t c = 0; c < list.size(); ++c)
                map.chain_sectors[c] = static_cast<int>(load_int(list[c], 0, n - 1));
        } else {
            const Json& deliveries = j.at("deliveries");
            if (!deliveries.is_object())
                throw LoadError("expected an object of delivery sectors, not " + deliveries.dump());
            const std::vector<Delivery> table = table_deliveries();
            for (const auto& [name, sector] : deliveries.items()) {
                const auto known =
                    std::find_if(table.begin(), table.end(), [&](const Delivery& d) { return name == d.name; });
                if (known != table.end())
                    map.chain_sectors[static_cast<std::size_t>(known->chain)] =
                        static_cast<int>(load_int(sector, 0, n - 1));
            }
        }
        for (int c = 0; c < kDeliveryChains; ++c)
            if (map.chain_sectors[static_cast<std::size_t>(c)] < 0)
                throw LoadError(std::string("no sector for the ") + chain_role(c) + "'s deliveries");
        return map;
    }

    static Json save_world(const World& world) {
        return {{"tick", world.current_tick},
                {"rng", world.rng.state},
                {"star_map", save_map(world.map)},
                {"fleet", save_fleet(world.fleet)},
                {"engagements", [&] {
                     Json fights = Json::array();
                     for (const Engagement& e : world.engagements)
                         fights.push_back(save_engagement(e));
                     return fights;
                 }()}};
    }

    static World load_world(const Json& j) {
        World world;
        // Far enough from the end that adding a delay to it can't overflow.
        world.current_tick = load_tick(j.at("tick"), std::numeric_limits<Tick>::max() / 2);
        if (!j.at("rng").is_number_unsigned())
            throw LoadError("expected the random number state, not " + j.at("rng").dump());
        world.rng.state = j.at("rng").get<std::uint64_t>();
        world.map = load_map(j.at("star_map"));
        world.fleet = load_fleet(j.at("fleet"), world.current_tick, world.map);
        for (const Json& e : load_array(j.at("engagements"), "fights")) {
            Engagement fight = load_engagement(e, world.current_tick, world.map, world.fleet);
            if (world.engagement_in(fight.sector))
                throw LoadError("two fights in one sector");
            world.engagements.push_back(std::move(fight));
        }
        // Targets on the enemy there, if there's a fight (else none).
        for (const std::unique_ptr<FleetShip>& s : world.fleet.ships)
            if (s->target) {
                const Engagement* fight = world.engagement_in(s->sector);
                if (!fight || !fight->ship.building_anchored_at(*s->target))
                    throw LoadError("a ship targeting nothing there");
            }
        return world;
    }
};

// ---------------------------------------------------------------------------
// The file
// ---------------------------------------------------------------------------

namespace {

SaveHeader load_header(const Json& j) {
    if (!j.is_object())
        throw LoadError("not an Ore in Orbit save");
    const auto format = j.find("format");
    if (format == j.end() || *format != kFormat)
        throw LoadError("not an Ore in Orbit save");
    const Json& version = j.at("version");
    if (!version.is_number_integer() || version.get<std::int64_t>() < kOldestSaveVersion ||
        version.get<std::int64_t>() > kSaveVersion)
        throw LoadError("saved by another version of the game (format " + version.dump() + ")");
    SaveHeader header;
    header.name = load_string(j.at("name"), "a name");
    header.saved_at = load_int(j.at("saved_at"), std::numeric_limits<std::int64_t>::min(),
                               std::numeric_limits<std::int64_t>::max());
    header.played = load_tick(j.at("played"));
    return header;
}

}  // namespace

void write_save(std::ostream& out, const std::string& name, std::int64_t saved_at, const World& world) {
    const Json j = {
        {"format", kFormat},
        {"version", kSaveVersion},
        {"name", name},
        {"saved_at", saved_at},
        {"played", world.get_tick()},
        {"world", SaveAccess::save_world(world)},
    };
    // A name that isn't valid UTF-8 is written with replacement characters
    // rather than failing.
    out << j.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
}

std::optional<SaveHeader> read_save_header(std::istream& in, std::string& error) {
    try {
        return load_header(Json::parse(in));
    } catch (const LoadError& e) {
        error = e.what();
    } catch (const nlohmann::json::exception& e) {
        error = e.what();
    }
    return std::nullopt;
}

std::optional<LoadedSave> read_save(std::istream& in, std::string& error) {
    try {
        const Json j = Json::parse(in);
        SaveHeader header = load_header(j);
        return LoadedSave{std::move(header), SaveAccess::load_world(j.at("world"))};
    } catch (const LoadError& e) {
        error = e.what();
    } catch (const nlohmann::json::exception& e) {
        error = e.what();
    }
    return std::nullopt;
}
