// building.h — everything that stands on the hull, as a class hierarchy,
// plus the bridge's Inventory and hand-crafting queue.
// Pure simulation layer: no imgui/SDL/OpenGL headers (see game_types.h).
//
//   Building (abstract)
//   ├── Bridge       the ship's command center; owns the inventory and the
//   │                item requests, follows the fleet's delivery progress,
//   │                hand-crafts
//   ├── Collector    gathers from space: asteroid collector, tractor array
//   ├── Conveyor     moves items along: belts
//   │   └── Tunnel   the belt tunnel: two of them carry items underground
//   ├── Sorter       routes items by kind (filter and reverse sorters)
//   ├── Junction     lets two belt lines cross
//   ├── Router       spreads items out to its neighbors
//   ├── Unloader     takes items out of the bridge or a cargo hold
//   ├── CargoHold    item storage
//   ├── Provider     belted items in, sends them to requesters in the sector
//   ├── Requester    pulls its filter's item from providers in the sector
//   ├── Machine      runs recipes: furnace, refinery, fabricators
//   ├── Thruster     ion thruster (part of the ship's layout): charged with
//   │                fuel cells for a jump
//   ├── Weapon       lasers, missiles, ...: fire at enemy ships, on the fuel
//   │                cells and ammunition belts bring
//   └── ShieldProjector  one shield layer round the ship
//
// One class per family, not per building: each building's footprint and
// whether it rotates is data (footprint_of, is_rotatable), looked up by item
// kind before one exists. A building doesn't know where it is: the Ship
// stores it at its footprint's top-left cell.
//
// There are no inserters: as in Mindustry, belts feed straight into the
// building they point at, and buildings put their output straight onto the
// belts (or into the buildings) next to them. A building takes items in
// through accepts() / receive() and offers what it makes from its
// output_buffer(); the Ship moves them between neighbors each tick (see
// Ship::tick).
//
// The bridge's item requests say how many of an item the player wants kept
// in its inventory. A collector or machine set to run only while the bridge
// requests its product (product_of) is on standby while that request is met,
// or there is none; the Ship sets it each tick.
#pragma once

#include "sim/game_types.h"
#include "sim/deliveries.h"
#include "sim/recipes.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// Counts of each item: the bridge's inventory, and the buffers inside
// buildings.
class Inventory {
private:
    std::array<int, kItemKindCount> counts{};

public:
    int count(ItemKind kind) const { return counts[static_cast<std::size_t>(kind)]; }
    // All items, of every kind.
    int total() const;
    // One stack per kind held, in ItemKind order.
    std::vector<ItemStack> stacks() const;
    void add(ItemKind kind, int n = 1);
    void add(const std::vector<ItemStack>& stacks);
    // Removes n; false (and no change) if there are fewer.
    bool take(ItemKind kind, int n = 1);
    bool has(const std::vector<ItemStack>& stacks) const;
    // Removes every stack; false (and no change) unless all are there.
    bool take(const std::vector<ItemStack>& stacks);
};

// The footprint a building of this kind will have when facing `facing`.
// Rotatable buildings that aren't square turn with it: a 2x1 one facing north
// or south would be 1x2 facing east or west.
GridSize footprint_of(ItemKind kind, Direction facing = Direction::North);
// Whether the player picks a direction when placing it (belts).
bool is_rotatable(ItemKind kind);
// The damage a building of this kind takes before it's destroyed (nullopt:
// the bridge).
int max_hp_of(std::optional<ItemKind> kind);

class Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::optional<ItemKind> placed_by;
    Direction dir;
    GridSize size;
    int hp;      // 0 to max_hp(): at 0, destroyed
    int max;     // max_hp_of(placed_by), unless set (an enemy's bridge)

public:
    // `placed_by` is nullopt for buildings that never came from the inventory
    // (the bridge).
    Building(std::optional<ItemKind> k, Direction facing, GridSize s);
    virtual ~Building() = default;
    Building(const Building&) = delete;
    Building& operator=(const Building&) = delete;

    GridSize footprint() const { return size; }
    // The item that placed this building, refunded when it is removed.
    std::optional<ItemKind> item_kind() const { return placed_by; }
    Direction facing() const { return dir; }
    bool rotatable() const { return placed_by && is_rotatable(*placed_by); }
    virtual bool removable() const { return true; }

    // Health: enemies wear it down (see combat.h), and it mends while no
    // enemy is near.
    int get_hp() const { return hp; }
    int max_hp() const { return max; }
    // Makes its full health `full` (from max_hp_of(item_kind())), its
    // health no more than that: an enemy's bridge, whose class says how
    // tough it is.
    void set_max_hp(int full);
    bool damaged() const { return hp < max_hp(); }
    // Takes `amount` of damage, down to 0; true if that destroyed it.
    bool take_damage(int amount);
    // Mends `amount`, up to max_hp().
    void repair(int amount);
    // The tick it was last hit, for the UI to flash it (not saved).
    Tick hit_at = 0;
    // One simulation step.
    virtual void tick() {}
    // The items held inside it (buffers), refunded to the bridge when it is
    // removed.
    virtual std::vector<ItemStack> contents() const { return {}; }

    // Item input: whether it takes one `kind` from a neighbor now, and
    // taking it (only after accepts() said yes). Belts are the exception:
    // where an item comes from matters to them (see Ship::insert_item).
    virtual bool accepts(ItemKind) const { return false; }
    virtual void receive(ItemKind) {}
    // Item output: what it has made, waiting to go to its neighbors (any
    // kind in it, one item per tick); null if it makes nothing.
    virtual Inventory* output_buffer() { return nullptr; }
    // Storage an unloader can take items out of (the bridge, cargo holds);
    // null if it isn't storage. unload() takes one `kind` out of it, which
    // it must hold.
    virtual const Inventory* storage() const { return nullptr; }
    virtual void unload(ItemKind) {}
    // Which neighbor gets offered output next (round robin, kept by the Ship).
    std::size_t next_output_side = 0;
};

// A recipe the bridge is hand-crafting. Its inputs left the inventory when
// it was queued.
struct CraftJob {
    const Recipe* recipe = nullptr;
    Tick elapsed = 0;
};

// The most of one item the bridge can be asked to keep.
constexpr int kMaxRequest = 1'000'000;

// The bridge's footprint is kBridgeSize square.
constexpr int kBridgeSize = 6;

class Bridge : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Inventory inventory;
    std::deque<CraftJob> queue;  // front is in progress
    // How many of each item the player wants kept in the inventory, in the
    // order they were asked for; at most one per kind (a count may be 0).
    std::vector<ItemStack> requests;
    // The deliveries are the fleet's: every ship's bridge shares one
    // Progress (see Fleet), and what any of them unlocks is unlocked on
    // all. A bridge on its own (a lone Ship) has one of its own.
    std::shared_ptr<Progress> progress = std::make_shared<Progress>();

public:
    Bridge();

    bool removable() const override { return false; }
    // Advances the front craft job; a finished one puts its outputs in the
    // inventory.
    void tick() override;
    // The ship's core: belts deliver anything into the inventory.
    bool accepts(ItemKind) const override { return true; }
    void receive(ItemKind kind) override;
    const Inventory* storage() const override { return &inventory; }
    void unload(ItemKind kind) override;

    Inventory& get_inventory() { return inventory; }
    const Inventory& get_inventory() const { return inventory; }
    Progress& get_progress() { return *progress; }
    const Progress& get_progress() const { return *progress; }
    // Follows `shared` from now on, instead of the progress it had.
    void share_progress(std::shared_ptr<Progress> shared) { progress = std::move(shared); }

    // Whether queue_craft(recipe) would succeed now.
    bool can_hand_craft(const Recipe& recipe) const;
    // Takes the recipe's inputs from the inventory and queues it; false (and
    // no change) if it isn't hand-craftable, isn't unlocked yet or the inputs
    // aren't there.
    bool queue_craft(const Recipe& recipe);
    // Drops queued job `index`, refunding its inputs; false if there is none.
    bool cancel_craft(std::size_t index);
    const std::deque<CraftJob>& craft_queue() const { return queue; }

    // Item requests (see the top of this file).
    const std::vector<ItemStack>& get_requests() const { return requests; }
    // The count asked for of `kind`, if any.
    std::optional<int> request_for(ItemKind kind) const;
    // Asks for `count` (0 to kMaxRequest) of `kind`, or changes the count already
    // asked for.
    void set_request(ItemKind kind, int count);
    void remove_request(ItemKind kind);
    // Whether `kind` is asked for and the inventory holds fewer.
    bool request_unmet(ItemKind kind) const;
};

// How a collector gathers: one catch every `interval` ticks into its
// buffer, which holds up to `capacity`; it stalls while the buffer is full.
// A catch is one of the raw resource it is aimed at, one of `targets`.
struct CollectorSpec {
    Tick interval = 0;
    int capacity = 0;  // items
    std::vector<ItemKind> targets;  // the first is what a new one aims at
};

// The spec of a collector kind (asteroid collector, tractor array).
const CollectorSpec& collector_spec(ItemKind kind);

class Collector : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    const CollectorSpec* spec;
    // Ticks toward the next catch (a catch at spec->interval).
    Tick progress = 0;
    Inventory caught;   // raw resources
    ItemKind target;    // what it catches, one of spec->targets
    bool only_when_requested = false;
    bool standby = false;  // kept by the Ship (not saved)
    // Its target has run out where the ship is (not saved: the next
    // gather() finds out again).
    bool exhausted = false;
    // How much faster it gathers, in percent (the fleet's Mining yield
    // research: kept by the Ship, not saved), and the hundredths of a tick
    // that has gained it toward the next catch.
    int boost = 0;
    int boost_carry = 0;

public:
    explicit Collector(ItemKind k);

    const CollectorSpec& get_spec() const { return *spec; }
    ItemKind get_target() const { return target; }
    // Whether it can be aimed at `kind` (one of its spec's targets).
    bool can_target(ItemKind kind) const;
    // Aims it at `kind`, which can_target() must allow. Returns what it
    // had caught, emptying the buffer, for the caller to refund (nothing if
    // `kind` is already its target).
    std::vector<ItemStack> set_target(ItemKind kind);
    // Whether it runs only while the bridge requests its target (see the
    // top of this file); new ones always run.
    bool get_only_when_requested() const { return only_when_requested; }
    void set_only_when_requested(bool on) { only_when_requested = on; }
    // On standby, it gathers nothing (its buffer still empties).
    bool on_standby() const { return standby; }
    void set_standby(bool on) { standby = on; }
    // Gathers one every spec->interval ticks, unless the buffer is full or it's on
    // standby, from an endless supply (a ship on its own; Ship::tick gives
    // a fleet's ships their sector's reserves, see gather()).
    void tick() override { gather(nullptr); }
    // tick(), drawing on `left`, how many of its target are left to gather
    // where the ship is (null: no end to them): each catch takes one, and
    // with none left it stalls, exhausted.
    void gather(int* left);
    // Its target ran out where the ship is, when it last tried to gather.
    bool is_exhausted() const { return exhausted; }
    // Gathers `percent` faster than its spec says (0: as it says).
    void set_boost(int percent) { boost = std::max(0, percent); }
    int get_boost() const { return boost; }
    std::vector<ItemStack> contents() const override { return caught.stacks(); }
    Inventory* output_buffer() override { return &caught; }

    const Inventory& items() const { return caught; }
    Inventory& items() { return caught; }
    // How many items the buffer holds, out of capacity().
    int stored() const { return caught.total(); }
    int capacity() const { return spec->capacity; }
    bool full() const { return stored() >= capacity(); }
    // Items gathered per second while not full.
    double rate_per_second() const;
    // Whether it's working toward a catch: not full, on standby or
    // exhausted.
    bool gathering() const { return !full() && !standby && !exhausted; }
    // How far along the next catch is, 0 to 1.
    float catch_progress() const;
};

// Positions along a belt run from 0 (its back edge) to kBeltLength (its
// front edge); items on it keep at least kBeltSpacing apart, so a full belt
// holds kBeltLength / kBeltSpacing + 1 of them.
constexpr int kBeltLength = 60;
constexpr int kBeltSpacing = 20;

// Belt speed in positions per tick (a cell is kBeltLength).
int belt_speed(ItemKind kind);

// Which side of a belt an item came on by, as it travels: in at the back
// edge, or from the cell to its left or right. Only the UI reads it, to draw
// the item coming round a corner or in from the side along the way it came
// (see ui::DrawBeltItems); it never changes where the item goes.
enum class BeltSide : std::uint8_t { Back, Left, Right };

struct BeltItem {
    ItemKind kind;
    int pos = 0;
    BeltSide from = BeltSide::Back;  // it came on at the back edge (pos 0) either way
};

class Conveyor : public Building {
private:
    std::vector<BeltItem> items;  // front (highest pos) first

public:
    Conveyor(ItemKind k, Direction facing) : Building(k, facing, footprint_of(k, facing)) {}

    int speed() const { return belt_speed(*item_kind()); }
    // Where its front edge is, in positions.
    virtual int length() const { return kBeltLength; }
    // Moves every item forward, up to the front edge or the item ahead.
    void tick() override;
    std::vector<ItemStack> contents() const override;

    const std::vector<BeltItem>& get_items() const { return items; }
    // Whether an item fits at `pos` (kBeltSpacing clear on both sides).
    bool has_room_at(int pos) const;
    // Puts an item at `pos`, come on from `from`; has_room_at(pos) must hold.
    void insert(ItemKind kind, int pos, BeltSide from = BeltSide::Back);
    // The front item, once it has reached the front edge.
    std::optional<ItemKind> item_at_front() const;
    void pop_front();
};

// The two ends of a tunnel stand up to kTunnelRange cells apart.
constexpr int kTunnelRange = 5;

// The belt tunnel: one end of an underground stretch of belt, which passes
// under whatever stands between the ends. The Ship links each tunnel to the
// nearest one ahead facing the same way, in range (see Ship::link_tunnels),
// from where they stand alone: the one behind is the entrance, the one ahead
// the exit, whichever was placed first.
//
// An entrance's belt runs on underground to its exit, so the items on their
// way belong to it, and its length() reaches the exit's back edge. Without an
// exit it holds them, passing nothing on to the cell it points at. An exit
// is a plain belt whose back is the tunnel's mouth; it takes items only
// from its entrance, none from its neighbors (see Ship::insert_item).
class Tunnel : public Conveyor {
private:
    std::optional<GridPos> exit_cell;      // an entrance's exit, once linked
    std::optional<GridPos> entrance_cell;  // an exit's entrance
    int distance = 0;                      // cells to the other end, once linked

public:
    explicit Tunnel(Direction facing) : Conveyor(ItemKind::BeltTunnel, facing) {}

    // An item past length() (its exit went, or a nearer one came) stays where
    // it is until it can go on.
    int length() const override { return exit_cell ? kBeltLength * distance : kBeltLength; }
    bool is_exit() const { return entrance_cell.has_value(); }
    bool linked() const { return exit_cell || entrance_cell; }
    std::optional<GridPos> get_exit() const { return exit_cell; }
    std::optional<GridPos> get_entrance() const { return entrance_cell; }
    // Cells to the other end (0 when not linked).
    int get_distance() const { return distance; }

    // Kept by the Ship.
    void unlink();
    void link_exit(GridPos exit, int cells);
    void link_entrance(GridPos entrance, int cells);
};

// The filter sorter, as in Mindustry: an item matching its filter carries
// straight on through, out the side opposite the one it came in by; any
// other item turns left or right, alternating when both sides would take it.
// It holds nothing: it takes an item only if where it would go takes it at
// once (see Ship::insert_item). With no filter, every item turns.
//
// The reverse sorter (Mindustry's inverted sorter) is the same the other way
// round: matching items turn, the rest go straight; with no filter, every
// item goes straight.
class Sorter : public Building {
private:
    std::optional<ItemKind> filter;

public:
    // `k` is FilterSorter or ReverseSorter.
    explicit Sorter(ItemKind k) : Building(k, Direction::North, footprint_of(k)) {}

    // Whether it's a reverse sorter.
    bool inverted() const { return item_kind() == ItemKind::ReverseSorter; }
    // Whether `kind` goes straight through (else it turns).
    bool passes_straight(ItemKind kind) const { return (filter == kind) != inverted(); }
    std::optional<ItemKind> get_filter() const { return filter; }
    void set_filter(std::optional<ItemKind> item) { filter = item; }
    // Which side an item that turns tries first: right of its travel
    // direction, or left. Kept by the Ship, which flips it after each turn.
    bool next_right = false;
};

// A junction's queue for each way across holds up to kJunctionCapacity
// items, and each takes kJunctionTicks to cross.
constexpr int kJunctionCapacity = 6;
constexpr Tick kJunctionTicks = kTicksPerSecond / 3;

struct JunctionItem {
    ItemKind kind;
    Tick elapsed = 0;  // ticks since it came in, up to kJunctionTicks
};

// The junction, as in Mindustry: items cross it straight, out the side
// opposite the one they came in by, so two belt lines can cross without
// mixing. Each of the four ways across is its own queue: it takes an item
// coming in one way while that queue has room and something stands on the
// far side, and hands its front item on once it has crossed (see
// Ship::insert_item and Ship::tick). One way jamming doesn't hold up the
// others.
class Junction : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    // Indexed by the Direction the items travel; front first.
    std::array<std::deque<JunctionItem>, 4> lanes;

public:
    Junction() : Building(ItemKind::Junction, Direction::North, footprint_of(ItemKind::Junction)) {}

    // Moves every item on across.
    void tick() override;
    std::vector<ItemStack> contents() const override;

    // The items crossing toward `travel`, front first.
    const std::deque<JunctionItem>& lane(Direction travel) const {
        return lanes[static_cast<std::size_t>(travel)];
    }
    bool has_room(Direction travel) const { return lane(travel).size() < kJunctionCapacity; }
    // Adds an item crossing toward `travel`; has_room(travel) must hold.
    void insert(ItemKind kind, Direction travel);
    // The front item crossing toward `travel`, once it has crossed.
    std::optional<ItemKind> item_ready(Direction travel) const;
    void pop(Direction travel);
};

// Ticks a router holds an item before it can pass it on.
constexpr Tick kRouterTicks = 4;

// The router, as in Mindustry: it takes one item at a time, from any side,
// and after kRouterTicks hands it on to one of its other three neighbors,
// never back the way it came, taking turns among those that will take it
// (see Ship::insert_item and Ship::tick).
class Router : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::optional<ItemKind> held;
    Direction came_from = Direction::North;  // the side `held` came in by
    Tick elapsed = 0;                         // ticks `held` has been here, up to kRouterTicks

public:
    Router() : Building(ItemKind::Router, Direction::North, footprint_of(ItemKind::Router)) {}

    void tick() override;
    std::vector<ItemStack> contents() const override;

    std::optional<ItemKind> get_held() const { return held; }
    Direction get_came_from() const { return came_from; }
    bool empty() const { return !held; }
    // Takes an item that came in by side `from`; empty() must hold.
    void insert(ItemKind kind, Direction from);
    // The held item, once it may go on.
    std::optional<ItemKind> item_ready() const;
    void pop();
    // Which way the next item goes first (round robin, kept by the Ship).
    Direction next_out = Direction::North;
};

// Ticks an unloader waits after taking an item before it takes the next:
// 6 a second, all a transport belt carries.
constexpr Tick kUnloaderTicks = 10;

// The unloader, the way items leave storage: it faces a way, as belts do,
// and takes items out of the bridge or cargo hold behind it into whatever is
// in front, one every kUnloaderTicks (see Ship::unload). It takes only the
// kind its filter picks, or with no filter every kind the storage holds, in
// turn. It holds nothing itself: it takes an item only if the cell in front
// takes it at once, and belts can't feed it.
class Unloader : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::optional<ItemKind> filter;
    Tick cooldown = 0;  // ticks until it can take an item

public:
    explicit Unloader(Direction facing)
        : Building(ItemKind::Unloader, facing, footprint_of(ItemKind::Unloader, facing)) {}

    std::optional<ItemKind> get_filter() const { return filter; }
    void set_filter(std::optional<ItemKind> item) { filter = item; }
    void tick() override;
    bool ready() const { return cooldown == 0; }
    // It took one `kind`: wait, and with no filter try the kinds after it
    // first next time.
    void unloaded(ItemKind kind);
    // The kind an unfiltered one tries first (round robin, kept with
    // unloaded()).
    std::size_t next_kind = 0;
};

// Storage: takes any item until it holds kCargoCapacity.
constexpr int kCargoCapacity = 100;

class CargoHold : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Inventory stored;

public:
    CargoHold() : Building(ItemKind::CargoHold, Direction::North, footprint_of(ItemKind::CargoHold)) {}

    const Inventory& get_stored() const { return stored; }
    std::vector<ItemStack> contents() const override { return stored.stacks(); }
    bool accepts(ItemKind) const override { return stored.total() < kCargoCapacity; }
    void receive(ItemKind kind) override { stored.add(kind); }
    const Inventory* storage() const override { return &stored; }
    void unload(ItemKind kind) override { stored.take(kind); }
};

// What a requester holds waiting to go out.
constexpr int kRequesterBuffer = 20;
// Ticks a provider or requester waits after an item before the next: 12 a
// second, all an express belt carries.
constexpr Tick kLinkTicks = 5;

// How many more of each kind the providers in a sector take this tick,
// shared by them all (see Fleet::limit_providers).
using ProviderRoom = std::array<int, kItemKindCount>;

// The provider: it holds nothing, passing each item a belt feeds it
// straight on, the same tick, to a requester in its sector on any ship of
// the fleet (its own included), or failing that to an open delivery taken
// there (see Fleet::link). It takes one item every kLinkTicks, and only one
// something there asks for: a requester ready for it, or a delivery that
// still wants it (the fleet works out what each tick,
// Fleet::limit_providers). So what nothing asks for backs up on the belts,
// and a surplus of one kind can't keep out another. It puts nothing out
// onto its own neighbors.
class Provider : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Tick cooldown = 0;  // ticks until it can take an item
    // The item it took this tick, for the fleet to hand on before the tick
    // is out. Not saved: it's always gone by then.
    std::optional<ItemKind> passing;
    // What it, and the other providers in its sector, take this tick (null:
    // nothing yet). Not saved: the fleet sets it again every tick.
    std::shared_ptr<ProviderRoom> room;

public:
    Provider() : Building(ItemKind::Provider, Direction::North, footprint_of(ItemKind::Provider)) {}

    void tick() override;
    std::vector<ItemStack> contents() const override {
        return passing ? std::vector<ItemStack>{{*passing, 1}} : std::vector<ItemStack>{};
    }
    bool accepts(ItemKind kind) const override {
        return ready() && !passing && room && (*room)[static_cast<std::size_t>(kind)] > 0;
    }
    // Takes `kind` to pass on, and waits kLinkTicks for the next.
    void receive(ItemKind kind) override;
    // Takes what `shared` has room for from now on, using it up as it does.
    void limit(std::shared_ptr<ProviderRoom> shared) { room = std::move(shared); }
    bool ready() const { return cooldown == 0; }
    // The item it took this tick, if any, still to be handed on.
    std::optional<ItemKind> get_passing() const { return passing; }
    // Hands the fleet the item it took this tick, if any, to pass on.
    std::optional<ItemKind> pass_on() { return std::exchange(passing, std::nullopt); }
};

// The requester: set to an item (its filter), it takes that item from the
// providers in its sector, as fast as they're fed it, up to one every
// kLinkTicks (see Fleet::link), and puts them out to its neighbors as a
// machine does its products. Without a filter it takes nothing; while
// kRequesterBuffer of them wait to go out, it takes no more. Belts can't
// feed it.
class Requester : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    std::optional<ItemKind> filter;
    Inventory buffer;   // pulled, waiting to go out
    Tick cooldown = 0;  // ticks until it can pull an item
    Tick last_received = 0;  // the tick it last pulled an item (0: never)

public:
    Requester() : Building(ItemKind::Requester, Direction::North, footprint_of(ItemKind::Requester)) {}

    std::optional<ItemKind> get_filter() const { return filter; }
    // Sets the filter. Returns what was waiting to go out, emptying the
    // buffer, for the caller to refund (nothing if `item` is already its
    // filter).
    std::vector<ItemStack> set_filter(std::optional<ItemKind> item);
    const Inventory& get_buffer() const { return buffer; }
    void tick() override;
    std::vector<ItemStack> contents() const override { return buffer.stacks(); }
    Inventory* output_buffer() override { return &buffer; }
    bool ready() const { return cooldown == 0; }
    // Whether it takes an item now: it has a filter, is ready, and has room.
    bool wants() const { return filter && ready() && buffer.total() < kRequesterBuffer; }
    // Whether it will once it has ticked this tick: what the providers in
    // its sector make room for before the ships tick (see
    // Fleet::limit_providers).
    bool wants_after_tick() const { return filter && cooldown <= 1 && buffer.total() < kRequesterBuffer; }
    // The tick it last pulled an item (0: never): the one that has waited
    // longest goes first (see Fleet::link).
    Tick get_last_received() const { return last_received; }
    // It pulled one `kind` from a provider at tick `now`: hold it to go out,
    // and wait.
    void received(ItemKind kind, Tick now);
};

// A machine's buffers, in crafts of its recipe: it takes ingredients until
// it holds kInputCrafts crafts' worth, and stops crafting while a product
// has kOutputCrafts crafts' worth waiting to leave.
constexpr int kInputCrafts = 2;
constexpr int kOutputCrafts = 4;

// Runs the recipe the player picked (one of the categories it handles), at
// its crafting speed: ingredients come in from belts and neighbors, a craft
// starts once all of them are there and there's room for
// the products, which then wait in the output buffer to go out.
class Machine : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    const Recipe* recipe = nullptr;
    Inventory input;
    Inventory output;
    std::optional<Tick> work;  // while crafting: progress, in ticks at speed 1
    bool only_when_requested = false;
    bool standby = false;  // kept by the Ship (not saved)
    // How much faster it crafts, in percent (the fleet's Assembly research:
    // kept by the Ship, not saved), and the hundredths of a tick of work
    // that has gained it toward the next.
    int boost = 0;
    int boost_carry = 0;

    bool can_start() const;

public:
    explicit Machine(ItemKind k) : Building(k, Direction::North, footprint_of(k)) {}

    bool crafts(CraftCategory category) const;
    bool can_run(const Recipe& r) const { return crafts(r.category); }
    // Recipe time multiplier: 2 runs a recipe in half its ticks (before any
    // boost).
    int crafting_speed() const;
    // Crafts `percent` faster than its crafting speed says (0: as it says).
    void set_boost(int percent) { boost = std::max(0, percent); }
    int get_boost() const { return boost; }

    const Recipe* get_recipe() const { return recipe; }
    // Switches to `r` (null: none), which it must be able to run. Returns
    // everything it was holding (ingredients delivered, those of a craft in
    // progress, which is dropped, and products waiting to go out), emptying
    // both buffers, for the caller to refund (nothing if `r` is already its
    // recipe).
    std::vector<ItemStack> set_recipe(const Recipe* r);

    // Whether it runs only while the bridge requests its recipe's product
    // (see the top of this file); new ones always run.
    bool get_only_when_requested() const { return only_when_requested; }
    void set_only_when_requested(bool on) { only_when_requested = on; }
    // On standby, it finishes the craft under way but starts no other (it
    // still takes ingredients, and its products still go out).
    bool on_standby() const { return standby; }
    void set_standby(bool on) { standby = on; }

    // Advances the craft under way, or starts one.
    void tick() override;
    std::vector<ItemStack> contents() const override;
    bool accepts(ItemKind kind) const override;
    void receive(ItemKind kind) override { input.add(kind); }
    Inventory* output_buffer() override { return &output; }

    const Inventory& get_input() const { return input; }
    const Inventory& get_output() const { return output; }
    bool crafting() const { return work.has_value(); }
    // How far along the current craft is, 0 to 1 (0 when idle).
    float craft_progress() const;
    // Crafts per minute while kept supplied (0 without a recipe).
    double crafts_per_minute() const;
};

// What a production building makes: a collector's target, or the main
// output of a machine's recipe; nullopt for anything else (or a machine with
// no recipe).
std::optional<ItemKind> product_of(const Building& b);

// The recipes a machine of this kind can run, in all_recipes() order.
std::vector<const Recipe*> machine_recipes(ItemKind kind);

// Fuel cells an ion thruster holds: full, it's charged for a jump.
constexpr int kThrusterCharge = 10;

// The ion thruster: draws fuel cells from its ship's bridge inventory
// (every tick, while it has room and the bridge has them; belts can't feed
// it), until charged. A jump
// needs every thruster on the ship charged, and uses it all (see
// World::jump). Thrusters come with the ship's layout: they can't be
// removed, and one shot down to 0 isn't destroyed but knocked offline,
// taking no fuel and not counting for a jump until it mends.
class Thruster : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    int fuel = 0;  // fuel cells, up to kThrusterCharge

public:
    Thruster() : Building(ItemKind::IonThruster, Direction::North, footprint_of(ItemKind::IonThruster)) {}

    bool removable() const override { return false; }
    int get_fuel() const { return fuel; }
    bool charged() const { return fuel >= kThrusterCharge; }
    bool offline() const { return get_hp() == 0; }
    // Burns all its fuel (a jump).
    void burn() { fuel = 0; }
    // How many more fuel cells it takes to be charged: none while offline.
    int room() const { return offline() ? 0 : kThrusterCharge - fuel; }
    // Takes `n` fuel cells (no more than room()) from the bridge (see
    // Ship::refuel_thrusters).
    void refuel(int n) { fuel += std::clamp(n, 0, room()); }
    std::vector<ItemStack> contents() const override;
    // Belts can't feed it: it draws its fuel from the bridge.
    bool accepts(ItemKind) const override { return false; }
};

// How a weapon's shots behave when they reach the ship they're aimed at
// (see combat.h).
enum class WeaponFamily {
    Laser,    // each shot is stopped by a shield layer, popping it
    Missile,  // goes through shields
    Ion,      // pops a shield layer and stuns its projector, or stuns a weapon it hits
    Flak,     // a spray of pellets around the aim, each stopped by a shield layer
    Beam,     // sweeps a line across the ship, hitting each building on it;
              // never misses, shields weaken it without popping
};

// What a weapon fires and how. Each volley burns one fuel cell (its power)
// and one round of `ammo`, and fires `shots` projectiles (a beam: one sweep)
// of `damage` each, once it has charged for `charge` ticks.
struct WeaponSpec {
    WeaponFamily family = WeaponFamily::Laser;
    ItemKind ammo = ItemKind::FocusCrystal;
    int shots = 1;
    int damage = 0;      // per projectile; a beam's, per building it crosses
    Tick charge = 0;     // ticks to charge a volley
    Tick flight = 0;     // ticks a shot takes to reach its target
    int spread = 0;      // flak: how far (cells) pellets land from the aim; beam: its length
    Tick stun = 0;       // ion: how long what it hits is stunned
    const char* blurb = "";  // a line for the inspector
};

// The spec of a weapon kind (is_weapon).
const WeaponSpec& weapon_spec(ItemKind kind);

// What a weapon holds, waiting: fuel cells and rounds of ammunition.
constexpr int kWeaponFuelCapacity = 5;
constexpr int kWeaponAmmoCapacity = 10;
// A charge, in hundredths of a tick: an enemy's weapons charge at their
// design's pace, which needn't be a whole number of ticks.
constexpr int kChargeScale = 100;

// A weapon: takes fuel cells and its ammunition from belts and, while it
// has both and an enemy ship is in its sector, charges, then fires a volley
// at it (see combat.h). Stunned (an ion hit), it stops charging until the
// stun wears off.
class Weapon : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    const WeaponSpec* spec;
    int fuel = 0;     // fuel cells
    int ammo = 0;     // rounds
    int charge = 0;   // toward a volley, in kChargeScale-ths of a tick
    Tick stun = 0;    // ticks until it can charge again

public:
    explicit Weapon(ItemKind k);

    const WeaponSpec& get_spec() const { return *spec; }
    int get_fuel() const { return fuel; }
    int get_ammo() const { return ammo; }
    Tick get_stun() const { return stun; }
    // Fuel and ammunition for a volley.
    bool powered() const { return fuel > 0 && ammo > 0; }
    // How far charged, 0 to 1.
    float charge_fraction() const;
    bool charged() const { return charge >= static_cast<int>(spec->charge) * kChargeScale; }
    // One tick of charging, `pace` kChargeScale-ths of a tick (kChargeScale:
    // as fast as its spec), while it can: powered (or `free`: an enemy's,
    // which needs neither fuel nor ammunition) and not stunned.
    void charge_up(bool free, int pace = kChargeScale);
    // Fires the charged volley: burns a fuel cell and a round (unless
    // `free`), and starts charging the next.
    void fire(bool free);
    // Loses its charge (its ship's fight over: see World::stand_down).
    void discharge() { charge = 0; }
    void stun_for(Tick ticks) { stun = std::max(stun, ticks); }
    void tick() override;
    std::vector<ItemStack> contents() const override;
    bool accepts(ItemKind kind) const override;
    void receive(ItemKind kind) override;
};

// How long a shield layer knocked down takes to come back up. A ship puts
// its layers back one at a time, FTL-style (see Ship::tick): three knocked
// down take three times as long.
constexpr Tick kShieldRecharge = 1 * kTicksPerSecond;

// The shield projector: one shield layer around its whole ship, stopping
// one laser shot or flak pellet before it's knocked down; then it waits its
// turn to put it back up, taking kShieldRecharge (not while stunned). No
// power needed.
class ShieldProjector : public Building {
private:
    // Saving and loading (persistence/save_file.cpp) reads and restores
    // the private state.
    friend struct SaveAccess;

    Tick recharge = 0;  // ticks of recharging until its layer is up again; 0: up
    Tick stun = 0;      // ticks it's stunned for: no recharging

public:
    ShieldProjector() : Building(ItemKind::ShieldProjector, Direction::North, footprint_of(ItemKind::ShieldProjector)) {}

    bool up() const { return recharge == 0 && get_hp() > 0; }
    Tick get_recharge() const { return recharge; }
    Tick get_stun() const { return stun; }
    // Whether it could recharge this tick: down and not stunned.
    bool can_recharge() const { return recharge > 0 && stun == 0 && get_hp() > 0; }
    // One tick of recharging (its ship picks which of its projectors).
    void recharge_step() {
        if (can_recharge())
            --recharge;
    }
    void knock_down() { recharge = kShieldRecharge; }
    void stun_for(Tick ticks) { stun = std::max(stun, ticks); }
    void tick() override;
};

// Which building kinds handle a category (the machines; hand-crafting at the
// bridge, which isn't listed, takes any recipe marked hand_craftable).
bool machine_crafts(ItemKind kind, CraftCategory category);
int machine_crafting_speed(ItemKind kind);

// A new building of the given kind (any is_building kind, the layout parts
// included). `facing` only matters for rotatable kinds.
std::unique_ptr<Building> make_building(ItemKind kind, Direction facing);
