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

#include "persistence/blueprint_file.h"
#include "persistence/json_io.h"
#include "sim/building.h"
#include "sim/fleet.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"
#include "sim/sector.h"
#include "sim/war.h"
#include "sim/ship.h"
#include "sim/ship_layout.h"
#include "sim/tutorial.h"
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

const char* port_mode_id(PortMode m) {
    switch (m) {
    case PortMode::Off: return "off";
    case PortMode::Out: return "out";
    case PortMode::In:  return "in";
    }
    return "off";
}

PortMode load_port_mode(const Json& j) {
    const std::string id = load_string(j, "a docking lane's mode");
    for (const PortMode m : {PortMode::Off, PortMode::Out, PortMode::In})
        if (id == port_mode_id(m))
            return m;
    throw LoadError("unknown docking lane mode \"" + id + "\"");
}

const char* lane_id(Lane l) {
    switch (l) {
    case Lane::Off:  return "off";
    case Lane::AToB: return "a_to_b";
    case Lane::BToA: return "b_to_a";
    }
    return "off";
}

// A dock's lane; also as version 15 had it, a dock's left ship its `a`
// ("to_right", "to_left").
Lane load_lane(const Json& j) {
    const std::string id = load_string(j, "a dock lane");
    for (const Lane l : {Lane::Off, Lane::AToB, Lane::BToA})
        if (id == lane_id(l))
            return l;
    if (id == "to_right")
        return Lane::AToB;
    if (id == "to_left")
        return Lane::BToA;
    throw LoadError("unknown dock lane \"" + id + "\"");
}

const char* dock_side_id(DockSide side) {
    switch (side) {
    case DockSide::Left:   return "left";
    case DockSide::Right:  return "right";
    case DockSide::Top:    return "top";
    case DockSide::Bottom: return "bottom";
    }
    return "left";
}

DockSide load_dock_side(const Json& j) {
    const std::string id = load_string(j, "a docking port side");
    for (const DockSide side : kDockSides)
        if (id == dock_side_id(side))
            return side;
    throw LoadError("unknown docking port side " + id);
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
        // A docking port's lane: which way is out of the hull, and its mode
        // (its facing follows from them); its items as a belt's, below.
        if (const auto* port = dynamic_cast<const DockPort*>(&b)) {
            j["outward"] = direction_id(port->get_outward());
            j["mode"] = port_mode_id(port->get_mode());
        }
        if (const auto* bridge = dynamic_cast<const Bridge*>(&b)) {
            j["inventory"] = save_inventory(bridge->inventory);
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
        } else if (const auto* thruster = dynamic_cast<const Thruster*>(&b)) {
            j["fuel"] = thruster->fuel;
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

    // The fleet's progress: every delivery posted so far, in order (an
    // act's requisition by its act and place in it, a quota by its line and
    // number, with what it wants and pays; complete, and what has been
    // delivered toward it), the good picked for each quota line, the points
    // to spend and earned all game, and the techs bought, by name.
    static Json save_progress(const Progress& progress) {
        Json deliveries = Json::array();
        for (std::size_t d = 0; d < progress.deliveries_.size(); ++d) {
            const Delivery& delivery = progress.deliveries_[d];
            Json jd = Json::object();
            if (delivery.quota()) {
                Json wants = Json::array();
                for (const ItemStack& want : delivery.wants)
                    wants.push_back({{"item", item_id(want.kind)}, {"count", want.count}});
                jd = {{"line", quota_lines()[static_cast<std::size_t>(delivery.line)].name},
                      {"number", delivery.number},
                      {"wants", std::move(wants)},
                      {"points", delivery.points}};
            } else {
                jd = {{"act", delivery.act}, {"requisition", delivery.req}};
            }
            jd["done"] = static_cast<bool>(progress.complete_[d]);
            Json delivered = Json::object();
            for (const ItemStack& want : delivery.wants)
                if (const int n = progress.delivered(d, want.kind); n > 0 && !progress.complete_[d])
                    delivered[item_id(want.kind)] = n;
            if (!delivered.empty())
                jd["delivered"] = std::move(delivered);
            deliveries.push_back(std::move(jd));
        }
        Json line_goods = Json::object();
        for (int line = 0; line < quota_line_count(); ++line)
            if (const std::optional<ItemKind> kind = progress.chosen_goods(line))
                line_goods[quota_lines()[static_cast<std::size_t>(line)].name] = item_id(*kind);
        Json techs = Json::array();
        for (std::size_t t = 0; t < all_techs().size(); ++t)
            if (progress.bought_[t])
                techs.push_back(all_techs()[t].name);
        Json j = {{"deliveries", std::move(deliveries)},
                  {"line_goods", std::move(line_goods)},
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
        return j;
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

    // The deliveries as saved, in order: an act's requisition from the act
    // table, a quota as saved. A quota wanting only items no longer known is
    // left out, as is what it wants of one.
    static void load_deliveries(const Json& deliveries, Progress& progress) {
        progress.deliveries_.clear();
        progress.complete_.clear();
        progress.delivered_.clear();
        for (const Json& jd : load_array(deliveries, "deliveries")) {
            Delivery delivery;
            if (const auto line = jd.find("line"); line != jd.end()) {
                const std::string name = load_string(*line, "a quota line");
                const std::vector<QuotaLine>& lines = quota_lines();
                const auto known =
                    std::find_if(lines.begin(), lines.end(), [&](const QuotaLine& l) { return name == l.name; });
                if (known == lines.end())
                    throw LoadError("an unknown quota line: " + name);
                delivery.line = static_cast<int>(known - lines.begin());
                delivery.number = static_cast<int>(load_int(jd.at("number"), 1, 1'000'000'000));
                delivery.name = name + " quota #" + std::to_string(delivery.number);
                for (const Json& jw : load_array(jd.at("wants"), "a quota's wants")) {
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
                if (delivery.wants.empty())
                    continue;
            } else {
                delivery.act = static_cast<int>(load_int(jd.at("act"), 0, war_act_count() - 1));
                const std::vector<Requisition>& reqs = war_acts()[static_cast<std::size_t>(delivery.act)].requisitions;
                delivery.req = static_cast<int>(load_int(jd.at("requisition"), 0, static_cast<std::int64_t>(reqs.size()) - 1));
                const Requisition& req = reqs[static_cast<std::size_t>(delivery.req)];
                delivery.name = req.name;
                delivery.wants = req.wants;
                delivery.points = delivery_points(req.wants);
            }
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
    static Progress load_progress_of(const Json& j, const Reserves& left) {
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
        load_deliveries(j.at("deliveries"), progress);
        // Each act's requisitions all posted, once, and only once the act
        // before is done; at most one quota to make per line, and only on an
        // open line; something delivered only toward open deliveries, and
        // none with everything in but not complete.
        for (int a = 0; a < war_act_count(); ++a) {
            const std::vector<std::size_t> reqs = progress.act_requisitions(a);
            if (reqs.empty())
                continue;
            const std::size_t want = war_acts()[static_cast<std::size_t>(a)].requisitions.size();
            std::vector<bool> seen(want, false);
            for (const std::size_t d : reqs) {
                const auto r = static_cast<std::size_t>(progress.deliveries_[d].req);
                if (seen[r])
                    throw LoadError(progress.deliveries_[d].name + " posted twice");
                seen[r] = true;
            }
            if (reqs.size() != want)
                throw LoadError(std::string("only some of the requisitions of ") + war_acts()[static_cast<std::size_t>(a)].name);
            if (a > 0 && !progress.act_done(a - 1))
                throw LoadError(std::string(war_acts()[static_cast<std::size_t>(a)].name) + " under way before " +
                                war_acts()[static_cast<std::size_t>(a - 1)].name + " is done");
        }
        for (int line = 0; line < quota_line_count(); ++line) {
            int to_make = 0;
            for (std::size_t d = 0; d < progress.deliveries_.size(); ++d)
                to_make += progress.deliveries_[d].line == line && !progress.complete_[d] ? 1 : 0;
            if (to_make > 1)
                throw LoadError(std::string("two quotas to make for ") + quota_lines()[static_cast<std::size_t>(line)].name);
            if (to_make + progress.quotas_made(line) > 0 && !progress.line_open(line))
                throw LoadError(std::string("quotas for ") + quota_lines()[static_cast<std::size_t>(line)].name +
                                ", which isn't open");
        }
        for (std::size_t d = 0; d < progress.deliveries_.size(); ++d) {
            const Delivery& delivery = progress.deliveries_[d];
            if (progress.complete_[d]) {
                for (const ItemStack& want : delivery.wants)
                    progress.delivered_[d][static_cast<std::size_t>(want.kind)] = want.count;
                continue;
            }
            if (progress.delivered_total(d) > 0 && !progress.open(d))
                throw LoadError("something delivered toward " + delivery.name + ", which isn't open");
            // A delivery completes as soon as everything it wants is in.
            if (std::all_of(delivery.wants.begin(), delivery.wants.end(),
                            [&](const ItemStack& w) { return progress.delivered(d, w.kind) >= w.count; }))
                throw LoadError("everything " + delivery.name + " wants delivered, but not complete");
        }
        // The good picked for each quota line (one no longer known, or the
        // line's, left out).
        const Json& line_goods = j.at("line_goods");
        if (!line_goods.is_object())
            throw LoadError("expected an object of quota goods, not " + line_goods.dump());
        for (const auto& [name, item] : line_goods.items()) {
            const std::vector<QuotaLine>& lines = quota_lines();
            const auto known = std::find_if(lines.begin(), lines.end(), [&](const QuotaLine& l) { return name == l.name; });
            const std::optional<ItemKind> kind = load_item(item);
            if (known == lines.end() || !kind)
                continue;
            const auto line = static_cast<std::size_t>(known - lines.begin());
            if (std::find(known->goods.begin(), known->goods.end(), *kind) == known->goods.end())
                throw LoadError(std::string(item_id(*kind)) + " picked for " + name + ", which doesn't take it");
            progress.line_goods_[line] = kind;
        }
        progress.earned_ = load_int(j.at("earned"), 0, 1'000'000'000'000'000);
        // What's due and missing (a line whose quota held only items no
        // longer known): posted.
        progress.post_due();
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
        if (auto* port = dynamic_cast<DockPort*>(&b))
            port->set_mode(load_port_mode(j.at("mode")));
        if (auto* bridge = dynamic_cast<Bridge*>(&b)) {
            // Over its slots, if the save is from before it had any: it
            // then takes nothing more until it's emptied (see Inventory).
            bridge->inventory = Inventory(kBridgeSlots);
            bridge->inventory.add(load_inventory(j.at("inventory")).stacks());
            // Saves from before the player hand-crafted: a bridge's crafts
            // under way are dropped, their ingredients back in its
            // inventory (those of a recipe the game no longer knows lost).
            if (const auto jobs = j.find("queue"); jobs != j.end()) {
                const Json& queued = load_array(*jobs, "crafts");
                if (queued.size() > kMaxSavedQueue)
                    throw LoadError("too many crafts queued");
                for (const Json& job : queued)
                    if (const Recipe* recipe = load_recipe(job.at("recipe")))
                        bridge->inventory.add(recipe->inputs);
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
            // Over its slots, if the save is from before it had any (see
            // Inventory).
            hold->stored = Inventory(kCargoSlots);
            hold->stored.add(load_inventory(j.at("stored")).stacks());
        } else if (auto* provider = dynamic_cast<Provider*>(&b)) {
            // What it held, in saves from before it passed items straight
            // on, goes to its ship's bridge (see load_building).
            provider->cooldown = load_tick(j.at("cooldown"), kLinkTicks);
        } else if (auto* thruster = dynamic_cast<Thruster*>(&b)) {
            thruster->fuel = static_cast<int>(load_int(j.at("fuel"), 0, kThrusterCharge));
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
        // A save from before ships had bow and stern ports has none there:
        // they go in, every lane Off (their cells were outside the hull).
        bool bow_or_stern_port = false;
        for (const DockSide side : {DockSide::Top, DockSide::Bottom})
            for (int lane = 0; lane < kDockLanes; ++lane)
                bow_or_stern_port |= ship.building_anchored_at(ship.port_cell(side, lane)) != nullptr;
        if (!bow_or_stern_port)
            ship.add_ports();
        int ports = 0;
        for (const GridPos p : ship.placed)
            ports += dynamic_cast<const DockPort*>(ship.building_anchored_at(p)) != nullptr;
        for (const DockSide side : kDockSides)
            for (int lane = 0; lane < kDockLanes; ++lane) {
                const auto* port = dynamic_cast<const DockPort*>(ship.building_anchored_at(ship.port_cell(side, lane)));
                if (!port || port->get_outward() != outward_of(side))
                    throw LoadError("a docking port missing from where the ship's layout has it");
            }
        if (ports != 4 * kDockLanes)
            throw LoadError("more docking ports than the ship's layout has");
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
            // A docking port faces the way its items go: it's made facing out.
            b = make_building(kind, load_direction(j.at(kind == ItemKind::DockingPort ? "outward" : "facing")));
        }
        // push_output keeps it below the number of cells around the footprint.
        b->next_output_side = static_cast<std::size_t>(load_int(j.at("output_side"), 0, 1'000));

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

        load_state(j, *b);
        if (dynamic_cast<const Provider*>(b.get()))
            if (const auto stored = j.find("stored"); stored != j.end())
                held.add(load_inventory(*stored).stacks());
        if (auto* bridge = dynamic_cast<Bridge*>(b.get()))
            ship.bridge = bridge;
        ship.add_building(p, std::move(b));
    }

    // The ships, oldest first, and the cargo in flight between them.
    // The player's pack: what's in it, and their crafts queued (the front
    // one under way).
    static Json save_pack(const Pack& pack) {
        Json jobs = Json::array();
        for (const CraftJob& job : pack.queue)
            jobs.push_back({{"recipe", save_recipe(job.recipe)}, {"elapsed", job.elapsed}});
        return {{"inventory", save_inventory(pack.inventory)}, {"queue", std::move(jobs)}};
    }

    // The pack's crafts may only be of unlocked recipes, so `progress` comes
    // first.
    static void load_pack(const Json& j, Pack& pack, const Progress& progress) {
        pack.inventory = Inventory(kPlayerSlots);
        pack.inventory.add(load_inventory(j.at("inventory")).stacks());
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
                throw LoadError("the player can't craft " + job.at("recipe").dump());
            // A job finishes (and leaves the queue) when it reaches the
            // recipe's ticks and what it makes fits; one saved waiting for
            // room is a tick short of done.
            pack.queue.push_back({recipe, load_progress(job.at("elapsed"), recipe->ticks)});
        }
    }

    static Json save_fleet(const Fleet& fleet) {
        Json ships = Json::array();
        for (const std::unique_ptr<FleetShip>& s : fleet.ships) {
            Json ship = {{"id", s->id},
                         {"name", s->name},
                         {"sector", s->sector},
                         {"ship", save_ship(s->ship)}};
            // Only with ghosts or removal marks (see ghosts.h).
            if (!s->plans.get_ghosts().empty()) {
                Blueprint ghosts;
                ghosts.size = {kShipGridSize, kShipGridSize};
                for (const auto& [k, g] : s->plans.get_ghosts())
                    ghosts.buildings.push_back(g);
                ship["ghosts"] = blueprint_to_json(ghosts);
            }
            if (!s->plans.get_marks().empty()) {
                Json marks = Json::array();
                for (const int k : s->plans.get_marks()) {
                    const GridPos at = Plans::cell_of(k);
                    marks.push_back({at.x, at.y});
                }
                ship["marks"] = std::move(marks);
            }
            // Only while in transit.
            if (s->transit)
                ship["transit"] = {{"from", s->transit->from},
                                   {"to", s->transit->to},
                                   {"departed", s->transit->departed},
                                   {"arrives", s->transit->arrives}};
            // Only with a route.
            if (!s->route.stops.empty()) {
                Json stops = Json::array();
                for (const RouteStop& stop : s->route.stops) {
                    Json js = {{"sector", stop.sector}};
                    switch (stop.depart) {
                    case Depart::Wait:    js["wait"] = stop.seconds; break;
                    case Depart::Holds:   js["holds"] = stop.count; break;
                    case Depart::Emptied: js["emptied"] = stop.count; break;
                    case Depart::Full:    js["full"] = true; break;
                    case Depart::Empty:   js["empty"] = true; break;
                    case Depart::Idle:    js["idle"] = stop.seconds; break;
                    }
                    if (stop.item)
                        js["item"] = item_id(*stop.item);
                    // Only with a time limit.
                    if (stop.limit)
                        js["limit"] = *stop.limit;
                    // Only for a docking stop.
                    if (stop.dock_with) {
                        js["dock_with"] = *stop.dock_with;
                        js["port"] = dock_side_id(stop.port);
                        js["their_port"] = dock_side_id(stop.their_port);
                        Json lanes = Json::array();
                        for (const PortMode m : stop.lanes)
                            lanes.push_back(port_mode_id(m));
                        js["lanes"] = std::move(lanes);
                    }
                    stops.push_back(std::move(js));
                }
                Json route = {{"stops", std::move(stops)}, {"running", s->route.running}, {"next", s->route.next}};
                if (s->route.arrived)
                    route["arrived"] = *s->route.arrived;
                ship["route"] = std::move(route);
            }
            ships.push_back(std::move(ship));
        }
        Json docks = Json::array();
        for (const Dock& d : fleet.docks) {
            Json lanes = Json::array();
            for (const Lane l : d.lanes)
                lanes.push_back(lane_id(l));
            docks.push_back({{"a", d.a},
                             {"a_side", dock_side_id(d.a_side)},
                             {"b", d.b},
                             {"b_side", dock_side_id(d.b_side)},
                             {"lanes", std::move(lanes)}});
        }
        Json j = {
            {"next_ship_id", fleet.next_id},
            {"progress", save_progress(*fleet.progress)},
            {"ships", std::move(ships)},
            {"docks", std::move(docks)},
            {"pack", save_pack(*fleet.pack)},
        };
        return j;
    }

    // `now`: the World's tick, which cargo in flight lands after; ships are
    // in one of `map`'s visited sectors.
    static Fleet load_fleet(const Json& j, Tick now, const StarMap& map) {
        Fleet fleet;
        fleet.next_id = static_cast<int>(load_int(j.at("next_ship_id"), 2, 1'000'000));
        *fleet.progress = load_progress_of(j.at("progress"), map.total_left());
        for (const Json& s : load_array(j.at("ships"), "ships")) {
            const int id = static_cast<int>(load_int(s.at("id"), 1, fleet.next_id - 1));
            if (fleet.find(id))
                throw LoadError("two ships with id " + std::to_string(id));
            std::string name = load_string(s.at("name"), "a ship name");
            const int sector = static_cast<int>(load_int(s.at("sector"), 0, map.size() - 1));
            if (!map.at(sector).visited)
                throw LoadError("a ship in a sector never visited");
            auto loaded = std::make_unique<FleetShip>();
            loaded->id = id;
            loaded->name = std::move(name);
            loaded->ship = load_ship(s.at("ship"), fleet.progress);
            loaded->sector = sector;
            // Its plans, from saves since there were any: marks first, so
            // ghosts can wait on them. One that no longer fits is dropped.
            if (const auto marks = s.find("marks"); marks != s.end())
                for (const Json& m : load_array(*marks, "removal marks"))
                    loaded->plans.mark(loaded->ship, {static_cast<int>(load_int(m.at(0), 0, kShipGridSize - 1)),
                                                      static_cast<int>(load_int(m.at(1), 0, kShipGridSize - 1))});
            if (const auto ghosts = s.find("ghosts"); ghosts != s.end())
                for (const BlueprintBuilding& g : blueprint_from_json(*ghosts).buildings)
                    loaded->plans.plan(loaded->ship, g);
            fleet.ships.push_back(std::move(loaded));
            // Docked, with no route, in saves from before travel took time.
            if (const auto transit = s.find("transit"); transit != s.end()) {
                Transit t;
                t.from = static_cast<int>(load_int(transit->at("from"), 0, map.size() - 1));
                t.to = static_cast<int>(load_int(transit->at("to"), 0, map.size() - 1));
                if (t.from != sector || !map.linked(t.from, t.to))
                    throw LoadError("a ship in transit between sectors not linked");
                t.departed = load_tick(transit->at("departed"), now);
                t.arrives = load_tick(transit->at("arrives"),
                                      now + static_cast<Tick>(static_cast<double>(map.travel_ticks(t.from, t.to)) * kMaxJumpTimeFactor));
                if (t.arrives <= now)
                    throw LoadError("a ship that should have arrived already");
                fleet.ships.back()->transit = t;
            }
            if (const auto route = s.find("route"); route != s.end()) {
                Route r;
                for (const Json& js : load_array(route->at("stops"), "route stops")) {
                    RouteStop stop;
                    stop.sector = static_cast<int>(load_int(js.at("sector"), 0, map.size() - 1));
                    if (const auto wait = js.find("wait"); wait != js.end()) {
                        stop.depart = Depart::Wait;
                        stop.seconds = static_cast<int>(load_int(*wait, 0, 1'000'000));
                    } else if (const auto holds = js.find("holds"); holds != js.end()) {
                        stop.depart = Depart::Holds;
                        stop.count = static_cast<int>(load_int(*holds, 0, 100'000'000));
                    } else if (js.contains("full")) {
                        stop.depart = Depart::Full;
                    } else if (js.contains("empty")) {
                        stop.depart = Depart::Empty;
                    } else if (const auto idle = js.find("idle"); idle != js.end()) {
                        stop.depart = Depart::Idle;
                        stop.seconds = static_cast<int>(load_int(*idle, 0, 1'000'000));
                    } else {
                        stop.depart = Depart::Emptied;
                        stop.count = static_cast<int>(load_int(js.at("emptied"), 0, 100'000'000));
                    }
                    if (const auto item = js.find("item"); item != js.end())
                        stop.item = load_item(*item);
                    if (const auto limit = js.find("limit"); limit != js.end())
                        stop.limit = static_cast<int>(load_int(*limit, 0, 1'000'000));
                    if (const auto dock = js.find("dock_with"); dock != js.end()) {
                        stop.dock_with = static_cast<int>(load_int(*dock, 1, fleet.next_id - 1));
                        stop.port = load_dock_side(js.at("port"));
                        // Version 15 docked only left to right.
                        if (const auto theirs = js.find("their_port"); theirs != js.end())
                            stop.their_port = load_dock_side(*theirs);
                        else if (stop.port == DockSide::Left || stop.port == DockSide::Right)
                            stop.their_port = stop.port == DockSide::Left ? DockSide::Right : DockSide::Left;
                        else
                            throw LoadError("a route stop docking by a bow or stern port to no port");
                        const Json& lanes = load_array(js.at("lanes"), "route stop lanes");
                        if (lanes.size() != stop.lanes.size())
                            throw LoadError("a route stop without a mode for each docking lane");
                        for (std::size_t i = 0; i < stop.lanes.size(); ++i)
                            stop.lanes[i] = load_port_mode(lanes[i]);
                    }
                    // A stop counting an item the game no longer knows
                    // waits a while instead.
                    if (counts_item(stop.depart) && !stop.item)
                        stop.depart = Depart::Wait;
                    r.stops.push_back(stop);
                }
                if (r.stops.size() > static_cast<std::size_t>(kMaxRouteStops))
                    throw LoadError("a route with too many stops");
                r.running = route->at("running").get<bool>() && r.stops.size() >= 2;
                r.next = static_cast<int>(load_int(route->at("next"), 0, std::max<std::int64_t>(0, static_cast<std::int64_t>(r.stops.size()) - 1)));
                if (const auto arrived = route->find("arrived"); arrived != route->end())
                    r.arrived = load_tick(*arrived, now);
                fleet.ships.back()->route = std::move(r);
            }
        }
        if (fleet.ships.empty())
            throw LoadError("the fleet has no ships");
        // The docks, as docking them again would make them: each lane's
        // ends already in their saved modes (so nothing is refunded).
        for (const Json& d : load_array(j.at("docks"), "docks")) {
            Dock dock;
            // Version 15 named the ship on the left and the one on the right.
            if (d.contains("left")) {
                dock.a = static_cast<int>(load_int(d.at("left"), 1, fleet.next_id - 1));
                dock.b = static_cast<int>(load_int(d.at("right"), 1, fleet.next_id - 1));
            } else {
                dock.a = static_cast<int>(load_int(d.at("a"), 1, fleet.next_id - 1));
                dock.a_side = load_dock_side(d.at("a_side"));
                dock.b = static_cast<int>(load_int(d.at("b"), 1, fleet.next_id - 1));
                dock.b_side = load_dock_side(d.at("b_side"));
            }
            const Json& lanes_json = load_array(d.at("lanes"), "dock lanes");
            if (lanes_json.size() != dock.lanes.size())
                throw LoadError("a dock without a mode for each lane");
            for (std::size_t i = 0; i < dock.lanes.size(); ++i)
                dock.lanes[i] = load_lane(lanes_json[i]);
            // One docking where it could, or one closing a ring of ships
            // whose ports already face each other (docked with the rest).
            FleetResult docked = fleet.can_dock(dock.a, dock.a_side, dock.b, dock.b_side);
            if (docked == FleetResult::SameGroup && !fleet.dock_on(dock.a, dock.a_side) &&
                !fleet.dock_on(dock.b, dock.b_side)) {
                const std::vector<GroupMember> view = fleet.group_view(dock.a);
                const auto at = [&](int id) {
                    return std::find_if(view.begin(), view.end(), [&](const GroupMember& m) { return m.id == id; })->at;
                };
                for (const GroupMember& m : fleet.mated_view(dock.a, dock.a_side, dock.b, dock.b_side))
                    if (m.id == dock.b && m.at == at(dock.b))
                        docked = FleetResult::Ok;
            }
            if (docked != FleetResult::Ok)
                throw LoadError(std::string("a dock that can't be: ") + describe(docked));
            fleet.add_dock(dock);
            fleet.settle_groups();
        }
        // No two ports of a group face each other undocked (older games
        // could leave them so): docked, closed.
        for (const std::unique_ptr<FleetShip>& s : fleet.ships)
            fleet.dock_facing(s->id);
        // The player's pack. Saves from before it built from the bridges:
        // every building in them goes into it, to build with.
        if (const auto pack = j.find("pack"); pack != j.end()) {
            load_pack(*pack, *fleet.pack, *fleet.progress);
        } else {
            for (const std::unique_ptr<FleetShip>& s : fleet.ships) {
                Inventory& bridge = s->ship.get_bridge().get_inventory();
                for (const ItemStack& st : bridge.stacks())
                    if (is_placeable(st.kind)) {
                        bridge.take(st.kind, st.count);
                        fleet.pack->inventory.add(st.kind, st.count);
                    }
            }
        }
        fleet.settle_groups();
        // Every lane as its dock has it, and every port undocked closed.
        for (const std::unique_ptr<FleetShip>& s : fleet.ships)
            for (const DockSide side : kDockSides)
                for (int lane = 0; lane < kDockLanes; ++lane)
                    if (s->ship.port(side, lane).get_mode() != fleet.port_lane(s->id, side, lane))
                        throw LoadError("a docking lane not as its dock has it");
        return fleet;
    }

    // Every sector, home first: where it is on the map, its links (by
    // index), what's left to gather (by raw resource), and
    // what the player knows of it.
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
                {"visited", s.visited},
            });
            // Only where there's one.
            if (s.field)
                sectors.back()["field"] = item_id(*s.field);
        }
        return {{"sectors", std::move(sectors)}};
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
            s.visited = js.at("visited").get<bool>();
            // None in saves from before fields.
            if (const auto field = js.find("field"); field != js.end()) {
                s.field = load_item(*field);
                if (s.field && !raw_resource_index(*s.field))
                    throw LoadError("a field of something that isn't a raw resource");
            }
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
        return map;
    }

    // The tutorial: its step and the tasks of it done (by id), the counts
    // its checks compare, the sector it picked, whether it's finished, and
    // the hints shown (by id). The counters the checks follow aren't saved
    // (nor are the buildings'): a loaded game starts them afresh. (Earlier
    // saves also have "route_stops_seen", from a task since dropped: it's
    // ignored.)
    static Json save_tutorial(const Tutorial& t) {
        const TutorialStep& step = tutorial_steps()[t.step];
        Json tasks = Json::array();
        for (std::size_t i = 0; i < step.tasks.size(); ++i)
            if (t.task_done(i))
                tasks.push_back(step.tasks[i].id);
        Json counts = Json::object();
        for (const ItemStack& c : t.counts)
            counts[item_id(c.kind)] = c.count;
        return {
            {"step", step.id},
            {"tasks_done", std::move(tasks)},
            {"counts", std::move(counts)},
            {"target_sector", t.target ? Json(*t.target) : Json(nullptr)},
            {"finished", t.finished_},
            {"hints_shown", t.hints_shown},
        };
    }

    static Tutorial load_tutorial(const Json& j, const StarMap& map) {
        Tutorial t;
        const std::string id = load_string(j.at("step"), "a tutorial step");
        const std::optional<std::size_t> step = tutorial_step_index(id);
        if (!step)
            throw LoadError("an unknown tutorial step: " + id);
        t.step = *step;
        const TutorialStep& s = tutorial_steps()[t.step];
        t.done.assign(s.tasks.size(), false);
        for (const Json& task : load_array(j.at("tasks_done"), "tutorial tasks")) {
            const std::string name = load_string(task, "a tutorial task");
            const auto it = std::find_if(s.tasks.begin(), s.tasks.end(),
                                         [&](const TutorialTask& k) { return k.id == name; });
            if (it == s.tasks.end())
                throw LoadError("a tutorial task not of its step: " + name);
            t.done[static_cast<std::size_t>(it - s.tasks.begin())] = true;
        }
        const Json& counts = j.at("counts");
        if (!counts.is_object())
            throw LoadError("expected an object of item counts, not " + counts.dump());
        for (const auto& [item, count] : counts.items())
            if (const std::optional<ItemKind> kind = load_item(Json(item)))
                t.counts.push_back({*kind, static_cast<int>(load_int(count, 0, kMaxSavedCount))});
        if (const Json& target = j.at("target_sector"); !target.is_null())
            t.target = static_cast<int>(load_int(target, 0, map.size() - 1));
        t.finished_ = j.at("finished").get<bool>();
        for (const Json& hint : load_array(j.at("hints_shown"), "tutorial hints")) {
            const std::string name = load_string(hint, "a tutorial hint");
            const std::vector<const char*>& ids = tutorial_hint_ids();
            if (std::find_if(ids.begin(), ids.end(), [&](const char* h) { return name == h; }) == ids.end())
                throw LoadError("an unknown tutorial hint: " + name);
            t.hints_shown.push_back(name);
        }
        return t;
    }

    // The player: the ship they stand on, where on its grid (in
    // kPlayerUnits per cell) and which way they face.
    static Json save_player(const Player& p) {
        return {{"ship", p.ship}, {"x", p.at.x}, {"y", p.at.y}, {"facing", direction_id(p.facing)}};
    }

    // Saves from before the player have none: they start beside the
    // flagship's bridge. So does one standing on a ship not in the fleet,
    // or off its hull.
    static Player load_player(const Json* j, const Fleet& fleet) {
        const Player spawned = spawn_player(fleet, fleet.flagship().id);
        if (!j)
            return spawned;
        constexpr std::int64_t kMax = static_cast<std::int64_t>(kShipGridSize) * kPlayerUnits;
        Player p;
        p.ship = static_cast<int>(load_int(j->at("ship"), 0, std::numeric_limits<int>::max()));
        p.at.x = static_cast<int>(load_int(j->at("x"), 0, kMax));
        p.at.y = static_cast<int>(load_int(j->at("y"), 0, kMax));
        p.facing = load_direction(j->at("facing"));
        if (!fleet.find(p.ship))
            return spawned;
        const std::optional<UnitPos> in_group = player_on(p, fleet, fleet.group(p.ship).front());
        if (!in_group || !can_stand(fleet, fleet.group_view(p.ship), *in_group))
            return spawned;
        return p;
    }

    static Json save_world(const World& world) {
        Json j = {{"tick", world.current_tick},
                  {"star_map", save_map(world.map)},
                  {"fleet", save_fleet(world.fleet)},
                  {"player", save_player(world.player)}};
        // Only in a tutorial world.
        if (world.tutorial)
            j["tutorial"] = save_tutorial(*world.tutorial);
        return j;
    }

    static World load_world(const Json& j) {
        World world;
        // Far enough from the end that adding a delay to it can't overflow.
        world.current_tick = load_tick(j.at("tick"), std::numeric_limits<Tick>::max() / 2);
        world.map = load_map(j.at("star_map"));
        world.fleet = load_fleet(j.at("fleet"), world.current_tick, world.map);
        const auto player = j.find("player");
        world.player = load_player(player != j.end() ? &*player : nullptr, world.fleet);
        // None in a normal game, nor in saves from before the tutorial.
        if (const auto tutorial = j.find("tutorial"); tutorial != j.end())
            world.tutorial = load_tutorial(*tutorial, world.map);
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

// Reads a save's top-level values up to its "world", without the world:
// write_save() puts the header's keys first (Json keeps keys in the order
// written), so the save list reads a few lines of each file instead of all
// of it. Values inside a top-level object or array aren't kept; the header
// has none (load_header() refuses an empty one where it wants a value).
class HeaderReader : public nlohmann::json_sax<Json> {
public:
    Json top = Json::object();
    bool reached_world = false;
    std::string error;  // why parsing failed, if it did

    bool null() override { return keep(nullptr); }
    bool boolean(bool value) override { return keep(value); }
    bool number_integer(number_integer_t value) override { return keep(value); }
    bool number_unsigned(number_unsigned_t value) override { return keep(value); }
    bool number_float(number_float_t value, const string_t&) override { return keep(value); }
    bool string(string_t& value) override { return keep(value); }
    bool binary(binary_t&) override { return true; }
    bool start_object(std::size_t) override {
        keep(Json::object());
        ++depth_;
        return true;
    }
    bool end_object() override {
        --depth_;
        return true;
    }
    bool start_array(std::size_t) override {
        keep(Json::array());
        ++depth_;
        return true;
    }
    bool end_array() override {
        --depth_;
        return true;
    }
    bool key(string_t& name) override {
        if (depth_ != 1)
            return true;
        if (name == "world") {
            reached_world = true;
            return false;  // stop: the header is all read
        }
        key_ = name;
        return true;
    }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception& e) override {
        error = e.what();
        return false;
    }

private:
    int depth_ = 0;  // 1 inside the top-level object
    std::string key_;

    // A value of the top-level object; others are left out.
    bool keep(Json value) {
        if (depth_ == 1)
            top[key_] = std::move(value);
        return true;
    }
};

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
        HeaderReader reader;
        // Returns false both when it stops at the world and on bad JSON.
        if (!Json::sax_parse(in, &reader) && !reader.reached_world) {
            error = reader.error.empty() ? "not an Ore in Orbit save" : reader.error;
            return std::nullopt;
        }
        return load_header(reader.top);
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
