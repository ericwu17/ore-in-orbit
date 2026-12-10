// deliveries.h — the game's goals: deliveries of goods to Home, for the
// war effort (see war.h, for the story they tell and what they ask for),
// which pay out points, and the tech tree those points buy, unlocking
// recipes and bigger ship layouts (see ship_layout.h).
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
// Every delivery is taken at Home (kHomeSector). There are two kinds:
//
// - Requisitions, the acts' (war_acts): every requisition of the act
//   under way is posted at once, to make in any order; one asking for
//   something whose recipe is locked waits on its tech. Once all of them
//   are made, the act is done, and the next act's are posted.
// - Quotas, the standing lines' (quota_lines): each open line asks for one
//   quota at a time, the next posted as soon as the last is made, for good.
//   A quota asks for its line's most advanced good the player can make and
//   the map isn't short of, with the one before it in the line beside it,
//   unless the player picked the line's goods (Progress::choose_goods). It
//   aims to pay quota_target_points, growing with every point earned all
//   game, but takes no more than a share of what a fresh sector holds, or
//   of what the map has left (StarMap::total_left, which the fleet keeps
//   Progress told of), of any raw resource.
//
// The fleet's providers (see building.h) at Home hand over what they hold
// of what the deliveries want, and what's delivered is used up (see
// Fleet::tick). Completing one pays out its points, in proportion to the
// raw resources it took (delivery_points).
//
// Points buy techs, at the shop (no sector to visit): each tech has a price
// and comes after others (a wide tree: several to choose from at each
// step), and unlocks the recipes making the items it lists, or a ship
// layout. A recipe no tech lists is unlocked from the start, unless it makes
// the ammunition of a weapon the fleet has yet to find.
//
// Weapons have no recipes at all: they are found, salvaged from beaten enemy
// ships (see combat.h), and a new game starts with a burst laser. Finding a
// weapon unlocks its ammunition's recipe (the burst laser's focus crystals
// come with a tech instead).
#pragma once

#include "sim/game_types.h"
#include "sim/recipes.h"
#include "sim/reserves.h"
#include "sim/war.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What deliveries pay in, and the shop takes: a placeholder name, in one
// place so it's easy to change.
constexpr const char* kPointsName = "currency";
constexpr const char* kPointsShort = "currency";

// One delivery Home has asked for: an act's requisition, or a quota.
struct Delivery {
    std::string name;
    int act = -1;     // a requisition's act (a war_acts index); -1 for a quota
    int req = 0;      // a requisition's place in its act
    int line = -1;    // a quota's line (a quota_lines index); -1 for a requisition
    int number = 0;   // a quota's number in its line, from 1
    std::vector<ItemStack> wants;  // what to deliver
    int points = 0;                // what it pays (delivery_points of `wants`)

    bool quota() const { return line >= 0; }
    // What it's for, in a few words: a requisition's brief, a quota's line's.
    const char* brief() const;
};

struct Tech {
    const char* name;
    int cost;                             // in points
    std::vector<std::string_view> after;  // the techs it comes after, by name
    std::vector<ItemKind> unlocks;        // the items whose recipes it unlocks
    const char* blurb;                    // what it's good for, in a few words
};

// Every tech, each after the ones it comes after.
const std::vector<Tech>& all_techs();
// The index of the tech named `name`, which must be one (asserted; without
// asserts, the table's size).
std::size_t tech_index(std::string_view name);

// Raw resources a delivery's goods take for each point it pays.
constexpr double kRawPerPoint = 25.0;
// What a delivery asking for `wants` pays out: one point for every
// kRawPerPoint raw resources its goods take, rounded (at least one).
int delivery_points(const std::vector<ItemStack>& wants);
// What `count` of `kind` take in raw resources, all kinds together.
double raw_resources_in(ItemKind kind, double count);

// What a quota aims to pay: a base, growing with the square root of every
// point earned so far (so quotas keep up with the factory without running
// away from it), up to a most. And however big, none takes more than
// kQuotaMaxSectorShare of what a fresh sector holds of any raw resource
// (fewer goods, paying less, if it would).
constexpr int kQuotaBasePoints = 6;
constexpr double kQuotaGrowth = 2.0;
constexpr int kQuotaMaxPoints = 60;
constexpr double kQuotaMaxSectorShare = 0.25;
// Nor more than this share of what the whole map has left of it (so quotas
// shrink as the map runs low, rather than wanting what isn't there)...
constexpr double kQuotaMaxLeftShare = 0.1;
// ...but a quota may always take this many points' worth of an ore, as long
// as the map has it (so quotas don't dwindle to nothing).
constexpr double kQuotaLeastPoints = 10.0;
// A good is short on the map once less than this many quotas' worth (at
// kQuotaMaxSectorShare of a sector) of a raw resource it takes is left:
// quotas left to pick their own goods then turn to others.
constexpr double kScarceQuotas = 4.0;
// The fewest of a good a quota asks for, and what its counts are rounded to.
constexpr int kQuotaLeastCount = 5;
int quota_target_points(long long earned);

// Levelled research: lines of upgrades bought in the shop like techs, but
// again and again, each level dearer than the last (so there's always
// something to spend on). Each opens once a tech is bought, and each level
// adds kResearchStepPercent to what it improves.
enum class Research {
    Mining,    // collectors and tractor arrays gather faster
    Assembly,  // machines (furnaces, fabricators, refineries) craft faster
    Gunnery,   // the fleet's weapons do more damage
    Count,     // not a line: the number of them
};
constexpr int kResearchCount = static_cast<int>(Research::Count);

struct ResearchLine {
    const char* name;
    const char* after;  // the tech that opens it, by name
    int base_cost;      // the first level's, in points
    const char* blurb;  // what each level does
};

// What each level adds, in percent, and the most levels a line has.
constexpr int kResearchStepPercent = 10;
constexpr int kResearchMaxLevel = 30;
// Each level costs this many times the last.
constexpr double kResearchCostGrowth = 1.5;

const ResearchLine& research_line(Research r);
// The cost of line `r`'s level `level` (from 1).
int research_cost(Research r, int level);
// Its stable id, as saves write it ("Mining yield", ...): its name.
std::optional<Research> research_from_name(std::string_view name);

// The indices of the techs that tech `t` comes after.
std::vector<std::size_t> tech_prerequisites(std::size_t t);
// How deep tech `t` is in the tree: 1 with none before it, otherwise one
// more than the deepest it comes after.
int tech_tier(std::size_t t);

// The index of the tech that unlocks the recipe making `kind`, or nullopt
// if it is unlocked from the start.
std::optional<std::size_t> tech_unlocking(ItemKind kind);

// The weapon whose finding unlocks the recipe making `kind` (the
// ammunition only it fires), or nullopt.
std::optional<ItemKind> weapon_unlocking(ItemKind kind);

// How far the player is: the deliveries posted so far and how far along
// each is, the points to spend and earned all game, the techs bought and
// research levels, and the weapons found.
class Progress {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    // Every delivery posted so far, in the order it was (so an index stays
    // put once given out); per delivery, complete, and what has been
    // delivered toward it, per item kind.
    std::vector<Delivery> deliveries_;
    std::vector<bool> complete_;
    std::vector<std::array<int, kItemKindCount>> delivered_;
    // The good the player picked for each quota line to ask for, if any.
    std::vector<std::optional<ItemKind>> line_goods_;
    int points_ = 0;          // to spend
    long long earned_ = 0;    // every point deliveries ever paid out
    std::vector<bool> bought_;  // per tech
    std::array<int, kResearchCount> research_{};  // the level of each line
    // The kinds of weapon the fleet has found, in the order it did.
    std::vector<ItemKind> found;

    // What the map has left of each raw resource (StarMap::total_left), as
    // last told: quotas are made up to fit it. Unknown (a Progress on its
    // own, in tests): every sector as fresh.
    std::optional<Reserves> supply_;

    void post(Delivery delivery);
    // Posts what's due: the act under way's requisitions, if they aren't
    // yet, and a quota for each open line with none to make.
    void post_due();
    // Quota number `number` of line `line`, made up now.
    Delivery make_quota(int line, int number) const;
    // Delivery `d` complete: pays out, and posts what's due.
    void finish(std::size_t d);

public:
    // A new game's progress: the first act's requisitions, and a quota for
    // each line open from the start.
    Progress();

    // --- Deliveries ---
    const std::vector<Delivery>& deliveries() const { return deliveries_; }
    const Delivery& delivery(std::size_t d) const { return deliveries_[d]; }
    std::size_t delivery_count() const { return deliveries_.size(); }
    // Whether delivery `d` is complete.
    bool done(std::size_t d) const { return d < complete_.size() && complete_[d]; }
    // Whether it can be worked on: not complete, and everything it asks for
    // unlocked.
    bool open(std::size_t d) const;
    // The open deliveries, in order.
    std::vector<std::size_t> open_deliveries() const;
    // Those not complete nor open: waiting on a tech.
    std::vector<std::size_t> waiting_deliveries() const;
    // How many are complete.
    std::size_t done_count() const;
    // How many of `kind` have been delivered toward delivery `d`.
    int delivered(std::size_t d, ItemKind kind) const;
    // Everything delivered toward delivery `d`, all kinds together.
    int delivered_total(std::size_t d) const;
    // How many more of `kind` delivery `d` wants: 0 unless it's open and
    // asks for it.
    int wanted(std::size_t d, ItemKind kind) const;
    // Counts `count` of `kind` delivered toward delivery `d` (no more than
    // it still wants); true if that completed it, paying out its points.
    // Nothing happens unless it's open.
    bool deliver(std::size_t d, ItemKind kind, int count = 1);
    // Completes open delivery `d` at once, paying out (the debug menu);
    // false if it isn't open.
    bool complete(std::size_t d);
    // The deliveries not yet made asking for something tech `t` unlocks
    // (which wait for it).
    std::vector<std::size_t> deliveries_opened_by(std::size_t t) const;

    // --- The acts ---
    // The act under way (a war_acts index): the first not done, or
    // war_act_count() once every one is.
    int act() const;
    // Whether every requisition of act `a` is made.
    bool act_done(int a) const;
    // The requisitions of act `a` posted so far (all of them, once it's
    // under way), in order.
    std::vector<std::size_t> act_requisitions(int a) const;

    // --- Quotas ---
    // Whether line `line` asks for quotas (its act done, if it waits on one).
    bool line_open(int line) const;
    // The quota line `line` asks for now, if it's open.
    std::optional<std::size_t> quota_current(int line) const;
    // How many quotas of line `line` are made.
    int quotas_made(int line) const;
    // The goods line `line` could ask for now: those it takes that can be
    // made, least advanced first.
    std::vector<ItemKind> goods_options(int line) const;
    // The good the player picked for the line, if any (nullopt: its quotas
    // pick their own).
    std::optional<ItemKind> chosen_goods(int line) const;
    // Picks the good line `line` asks for (nullopt: let its quotas pick
    // their own). Its quota now is made up again for it, if nothing has been
    // delivered toward it; otherwise the next is. False (no change) for a
    // good the line doesn't take, or can't be made yet.
    bool choose_goods(int line, std::optional<ItemKind> kind);
    // The goods line `line`'s next quota would ask for, were it made up now
    // (its quota now made, its points earned).
    std::vector<ItemKind> next_goods(int line) const;
    // Whether `kind` takes an ore the map is short of (see kScarceQuotas).
    bool short_on_map(ItemKind kind) const;
    // Whether the map has left (as last told) the raw resources that what
    // delivery `d` still wants takes (true when not told).
    bool map_can_fill(std::size_t d) const;
    // Tells it what the map has left (StarMap::total_left), which quotas
    // made up from now on fit. A quota with nothing delivered toward it that
    // the map can no longer fill is made up again.
    void set_supply(const Reserves& left);

    // --- Points and the shop ---
    int points() const { return points_; }
    // Every point deliveries have paid out all game, spent or not: what
    // quotas grow with.
    long long earned() const { return earned_; }
    // Adds `n` points to spend (the debug menu): not earned, so quotas
    // don't grow with them.
    void add_points(int n) { points_ += n; }
    // Whether tech `t` has been bought.
    bool bought(std::size_t t) const { return t < bought_.size() && bought_[t]; }
    // Whether it's for sale: not bought, and every one it comes after is.
    bool for_sale(std::size_t t) const;
    // For sale, and there are the points to pay for it.
    bool can_buy(std::size_t t) const;
    // Buys tech `t`, paying its cost; false (and no change) unless
    // can_buy(t).
    bool buy(std::size_t t);
    // Buys tech `t` without paying (tests, the debug menu); false if it
    // isn't for sale.
    bool grant(std::size_t t);
    std::size_t bought_count() const;

    // --- Levelled research ---
    // The level line `r` is at (0: none bought).
    int research_level(Research r) const { return research_[static_cast<std::size_t>(r)]; }
    // What it adds now, in percent (kResearchStepPercent a level).
    int research_bonus(Research r) const { return research_level(r) * kResearchStepPercent; }
    // What its next level costs.
    int next_research_cost(Research r) const { return research_cost(r, research_level(r) + 1); }
    // Whether it's open (its tech bought) and below kResearchMaxLevel.
    bool research_open(Research r) const;
    // Open, and there are the points for its next level.
    bool can_research(Research r) const;
    // Buys its next level, paying for it; false (and no change) unless
    // can_research(r).
    bool research(Research r);
    // Sets its level, without paying (saves, tests, the debug menu).
    void set_research_level(Research r, int level);

    // --- Weapons ---
    // Whether the fleet has found a weapon of kind `weapon`.
    bool has_found(ItemKind weapon) const;
    const std::vector<ItemKind>& found_weapons() const { return found; }
    // Finds a weapon of kind `weapon`, unlocking its ammunition; false if
    // it's no weapon, or one already found.
    bool add_found(ItemKind weapon);

    // Whether the recipe making `kind` (and so the recipe itself, by its
    // main output) has been unlocked; for a weapon, which has none, whether
    // it has been found.
    bool unlocked(ItemKind kind) const;
    bool unlocked(const Recipe& recipe) const { return unlocked(recipe.outputs.front().kind); }
};
