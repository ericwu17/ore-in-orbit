// tutorial.h — the tutorial: a guided game, started from the main menu,
// that plays the real game from a normal start, with a list of steps saying
// what to do next. Pure simulation layer: no imgui/SDL/OpenGL headers (see
// game_types.h). How it looks (the checklist panel, the arrows pointing at
// the UI) is the UI's business (ui/ui_tutorial.cpp).
//
// A tutorial world (World::tutorial_game) is an ordinary game on a fixed
// map (kTutorialMapSeed) that carries a Tutorial: the step under way, and
// which of its tasks are done. Each task completes by one of two kinds of
// check:
//
// - a simulation check, a look at the World (the flagship has an asteroid
//   collector, the bridge holds more iron plates than when the step
//   began, a delivery came in...);
// - a signal, something only the UI sees the player do (zoom, open the
//   Shop): the UI reports it (World::signal_tutorial).
//
// Nothing is locked: the player can do anything, in any order. A task done
// stays done; a task already done when its step starts (the player got
// ahead) ticks at once. Once every task of a step is done, the next step
// starts, putting its grant (if any) into the flagship's stock. Skipping a
// step starts the next one all the same. After the last, the tutorial is
// finished, and the world goes on as an ordinary game.
//
// Steps and tasks are named by stable ids, which saves use, so reordering
// the steps doesn't break a save.
//
// Beside the steps, the tutorial gives one-off hints, each at most once:
// a machine with no recipe, a collector with nothing to gather, a jump that
// couldn't be made... (TutorialHint).
#pragma once

#include "sim/events.h"
#include "sim/game_types.h"
#include "sim/recipes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class World;
// world.h and ship.h, which include this file.
enum class JumpResult;
enum class BuildResult;

// The star map a tutorial is played on: every player, and the tests, get
// the same one, with a carbon field one jump from Home.
constexpr std::uint64_t kTutorialMapSeed = 18;

// The text of every step, and of the intro and outro, until the real text
// is written (with the war's story: see war.h).
constexpr const char* kTutorialPlaceholder =
    "Placeholder text. This explains what the step teaches, in the War Office's voice, once it's written.";

// What only the UI can see the player do, reported to the tutorial with
// World::signal_tutorial.
enum class TutorialSignal {
    Zoomed,                // zoomed the ship view in or out
    Panned,                // panned the ship view
    TurnedView,            // turned the ship view a quarter
    OpenedCargo,           // the bridge panel's Cargo tab
    InspectedBridge,       // clicked a bridge, opening its inspector
    OpenedCraftTab,        // the bridge panel's Craft tab
    OpenedDeliveries,      // dropped the deliveries list down
    OpenedShop,
    OpenedMap,
    HoveredSector,         // a sector on the star map, showing its reserves
    SelectedTargetSector,  // clicked the sector the tutorial picked
    OpenedBuildShip,       // the Build a new ship window
    PastedSettings,        // Shift+left-click pasted a building's settings
    CopiedBlueprint,       // copied part of a ship
    PastedBlueprint,       // pasted a copy
};

struct TutorialContext;  // what a check looks at (tutorial.cpp)
// Whether a task is done, by the look of the World.
using TutorialCheck = bool (*)(const TutorialContext&);

// One thing to do: done by any of `signals`, or by `check`.
struct TutorialTask {
    const char* id;     // stable: saves name it
    const char* label;  // what to do ("Place an asteroid collector")
    std::vector<TutorialSignal> signals;
    TutorialCheck check = nullptr;
};

struct TutorialStep {
    const char* id;  // stable: saves name it
    const char* title;
    const char* text;
    std::vector<TutorialTask> tasks;
    // The items whose count in the flagship's bridge its checks compare
    // with the count when it started.
    std::vector<ItemKind> counts;
    // Put into the flagship's stock when the step starts.
    std::vector<ItemStack> grant;
    // And whatever it lacks of a Skiff's cost (starter_layout), to build one.
    bool grant_skiff = false;
};

// Every step, in order.
const std::vector<TutorialStep>& tutorial_steps();
int tutorial_step_count();
// The index of the step with id `id`, if there's one.
std::optional<std::size_t> tutorial_step_index(std::string_view id);

// A one-off hint: what it's about, and where, if it's about a building:
// ship `ship`'s building whose top-left cell is `cell`.
struct TutorialHint {
    const char* id;  // stable: saves name it
    std::string text;
    int ship = 0;  // 0: no building
    GridPos cell;
};

// Every hint's id, as saves name them.
const std::vector<const char*>& tutorial_hint_ids();

// How long a machine without a recipe, or a collector with a full buffer,
// waits before the hint about it shows.
constexpr Tick kTutorialHintTicks = 10 * kTicksPerSecond;

class Tutorial {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    // The step under way (the last one, once finished), and which of its
    // tasks are done.
    std::size_t step = 0;
    std::vector<bool> done;
    bool finished_ = false;
    // What the flagship's bridge held of the items the step's checks
    // watch, when it started (or, for carbon, when the flagship last
    // arrived at the target sector).
    std::vector<ItemStack> counts;
    // The stops of a ship's route it has been seen at during the freight
    // route step, in the order it got to them (indices into its stops).
    std::vector<int> route_stops_seen;
    int route_ship = 0;  // whose (not saved: the first one seen running again)
    // The sector the star map step picked: the carbon field nearest Home.
    std::optional<int> target;
    // The hints shown so far (by id), and the one showing.
    std::vector<std::string> hints_shown;
    std::optional<TutorialHint> hint_;
    // The counters (unloaders' items moved, providers' items handed
    // over...) the checks compare: what each added up to at the last
    // update, and how much each has gone up since the step started. Not
    // saved: the counters aren't, so a loaded game starts both afresh.
    std::vector<long long> tally_last;
    std::vector<long long> tally_gained;
    // Since when (tick) each building in trouble has been so, for the
    // hints that wait (kTutorialHintTicks): by ship id and top-left cell.
    struct Trouble {
        int ship = 0;
        GridPos cell;
        Tick since = 0;
    };
    std::vector<Trouble> trouble;

    friend struct TutorialContext;
    // Starts step `step`: no task done yet, its counts taken, its grant
    // put into the flagship's stock.
    void start_step(World& world);
    // On to the next step, or finished after the last.
    void advance(World& world);
    // Takes the counts the step's checks watch.
    void take_counts(const World& world);
    void update_tallies(const World& world);
    void watch_route(const World& world);
    void watch_hints(const World& world);
    // Shows `hint`, unless it has been shown already or another is showing.
    void offer_hint(TutorialHint hint);
    // How much counter `tally` (a Tally, tutorial.cpp) has gone up since the
    // step started.
    long long gained(int tally) const;

public:
    // At the first step, not started yet: begin() starts it.
    Tutorial() = default;

    // Starts the first step (World::tutorial_game does).
    void begin(World& world);
    // Runs the checks against `world` and the events that just happened
    // there, ticking off what's done; a step whose every task is done ends,
    // and the next one starts. Also watches for the hints. Returns how many
    // steps ended.
    int update(World& world, const std::vector<Event>& events);
    // The UI saw the player do `signal`: the current step's tasks done by
    // it are done (World::signal_tutorial runs the checks after).
    void signal(TutorialSignal signal);
    // Ends the current step undone, starting the next one (with its grant).
    void skip_step(World& world);

    // The step under way (null once finished).
    const TutorialStep* current_step() const;
    // Its index in tutorial_steps() (the last one's, once finished).
    std::size_t step_index() const { return step; }
    // Whether the current step's task `i` is done.
    bool task_done(std::size_t i) const { return i < done.size() && done[i]; }
    bool finished() const { return finished_; }
    // The sector the tutorial sends the flagship to (the carbon field
    // nearest Home), once the star map step has picked it.
    std::optional<int> target_sector() const { return target; }
    // What the flagship's bridge held of `kind` as the step started (0 if
    // the step doesn't watch it).
    int count_at_start(ItemKind kind) const;
    // The stops of its route a ship has been seen at in the freight route
    // step, in the order it got to them (indices into its stops).
    const std::vector<int>& stops_seen() const { return route_stops_seen; }

    // The hint showing, if any.
    const std::optional<TutorialHint>& hint() const { return hint_; }
    void dismiss_hint() { hint_.reset(); }
    // A jump the player tried, which failed with `result`; a placement
    // that failed with `result`. Each may bring up a hint.
    void jump_failed(JumpResult result);
    void build_failed(BuildResult result);
};
