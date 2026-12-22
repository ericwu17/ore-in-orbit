// building.cpp — the inventory, building data (footprints, rotation,
// machine categories), what each kind of building does, the bridge's
// hand-crafting and the building factory (see building.h).
#include "sim/building.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <utility>

void Inventory::add(ItemKind kind, int n) {
    assert(n >= 0);
    counts[static_cast<std::size_t>(kind)] += n;
}

void Inventory::add(const std::vector<ItemStack>& stacks) {
    for (const ItemStack& s : stacks)
        add(s.kind, s.count);
}

bool Inventory::take(ItemKind kind, int n) {
    assert(n >= 0);
    int& have = counts[static_cast<std::size_t>(kind)];
    if (have < n)
        return false;
    have -= n;
    return true;
}

namespace {

int slots_for(int count, ItemKind kind) {
    const int stack = stack_size(kind);
    return (count + stack - 1) / stack;
}

}  // namespace

int Inventory::slots_used() const {
    int used = 0;
    for (std::size_t i = 0; i < counts.size(); ++i)
        used += slots_for(counts[i], static_cast<ItemKind>(i));
    return used;
}

int Inventory::room_for(ItemKind kind) const {
    if (slot_limit <= 0)
        return 1 << 28;
    const int used = slots_used();
    if (used > slot_limit)
        return 0;
    const int stack = stack_size(kind);
    const int partial = (stack - count(kind) % stack) % stack;
    return partial + (slot_limit - used) * stack;
}

bool Inventory::fits(const std::vector<ItemStack>& stacks) const {
    if (slot_limit <= 0)
        return true;
    Inventory after = *this;
    after.add(stacks);
    return after.slots_used() <= slot_limit;
}

bool Inventory::full() const {
    if (slot_limit <= 0)
        return false;
    const int used = slots_used();
    if (used > slot_limit)
        return true;
    if (used < slot_limit)
        return false;
    for (std::size_t i = 0; i < counts.size(); ++i)
        if (counts[i] % stack_size(static_cast<ItemKind>(i)) != 0)
            return false;
    return true;
}

int Inventory::total() const {
    int sum = 0;
    for (const int n : counts)
        sum += n;
    return sum;
}

std::vector<ItemStack> Inventory::stacks() const {
    std::vector<ItemStack> out;
    for (std::size_t i = 0; i < counts.size(); ++i)
        if (counts[i] > 0)
            out.push_back({static_cast<ItemKind>(i), counts[i]});
    return out;
}

bool Inventory::has(const std::vector<ItemStack>& stacks) const {
    // Totals per kind, in case a kind is listed twice.
    std::array<int, kItemKindCount> need{};
    for (const ItemStack& s : stacks)
        need[static_cast<std::size_t>(s.kind)] += s.count;
    for (std::size_t i = 0; i < need.size(); ++i)
        if (need[i] > counts[i])
            return false;
    return true;
}

bool Inventory::take(const std::vector<ItemStack>& stacks) {
    if (!has(stacks))
        return false;
    for (const ItemStack& s : stacks)
        counts[static_cast<std::size_t>(s.kind)] -= s.count;
    return true;
}

GridSize footprint_of(ItemKind kind, Direction facing) {
    GridSize size{1, 1};
    switch (kind) {
    case ItemKind::CargoHold:
    case ItemKind::AsteroidCollector:
    case ItemKind::SolarFurnace:
        size = {2, 2};
        break;
    case ItemKind::TractorArray:
    case ItemKind::Refinery:
    case ItemKind::FabricatorMk1:
    case ItemKind::FabricatorMk2:
    case ItemKind::FabricatorMk3:
        size = {3, 3};
        break;
    case ItemKind::IonThruster:
        size = {2, 3};
        break;
    default:
        break;
    }
    if (is_rotatable(kind) && (facing == Direction::East || facing == Direction::West))
        std::swap(size.w, size.h);
    return size;
}

bool is_rotatable(ItemKind kind) {
    switch (kind) {
    case ItemKind::TransportBelt:
    case ItemKind::ExpressBelt:
    case ItemKind::BeltTunnel:
    case ItemKind::Unloader:
        return true;
    default:
        return false;
    }
}

bool machine_crafts(ItemKind kind, CraftCategory category) {
    switch (kind) {
    case ItemKind::SolarFurnace:    return category == CraftCategory::Smelting;
    case ItemKind::Refinery:
        return category == CraftCategory::Smelting || category == CraftCategory::Refining;
    case ItemKind::FabricatorMk1:
    case ItemKind::FabricatorMk2:
    case ItemKind::FabricatorMk3:   return category == CraftCategory::Assembly;
    default:                        return false;
    }
}

int machine_crafting_speed(ItemKind kind) {
    switch (kind) {
    case ItemKind::Refinery:
    case ItemKind::FabricatorMk2: return 2;
    case ItemKind::FabricatorMk3: return 4;
    default:                      return 1;
    }
}

Building::Building(std::optional<ItemKind> k, Direction facing, GridSize s)
    : placed_by(k), dir(facing), size(s) {}

Bridge::Bridge()
    : Building(std::nullopt, Direction::North, GridSize{kBridgeSize, kBridgeSize}), inventory(kBridgeSlots) {}

void Bridge::receive(ItemKind kind) {
    inventory.add(kind);
    received.add(kind);
}

void Bridge::unload(ItemKind kind) {
    const bool taken = inventory.take(kind);
    assert(taken);
    (void)taken;
}

std::optional<int> Bridge::request_for(ItemKind kind) const {
    const auto it = std::find_if(requests.begin(), requests.end(), [&](const ItemStack& r) { return r.kind == kind; });
    return it == requests.end() ? std::nullopt : std::optional<int>(it->count);
}

void Bridge::set_request(ItemKind kind, int count) {
    assert(count >= 0 && count <= kMaxRequest);
    const auto it = std::find_if(requests.begin(), requests.end(), [&](const ItemStack& r) { return r.kind == kind; });
    if (it == requests.end())
        requests.push_back({kind, count});
    else
        it->count = count;
}

void Bridge::remove_request(ItemKind kind) {
    std::erase_if(requests, [&](const ItemStack& r) { return r.kind == kind; });
}

bool Bridge::request_unmet(ItemKind kind) const {
    const std::optional<int> wanted = request_for(kind);
    return wanted && inventory.count(kind) < *wanted;
}

const CollectorSpec& collector_spec(ItemKind kind) {
    using enum ItemKind;
    static const CollectorSpec asteroid{
        .interval = 2 * kTicksPerSecond, .capacity = 10, .targets = {IronOre, CopperOre, Silica, Carbon}};
    // The only source of iridium.
    static const CollectorSpec tractor{
        .interval = kTicksPerSecond / 2,
        .capacity = 20,
        .targets = {IronOre, CopperOre, Silica, Carbon, IridiumOre}};
    switch (kind) {
    case AsteroidCollector: return asteroid;
    case TractorArray:      return tractor;
    default:                break;
    }
    assert(false && "collector_spec: not a collector");
    return asteroid;
}

Collector::Collector(ItemKind k)
    : Building(k, Direction::North, footprint_of(k)), spec(&collector_spec(k)), target(spec->targets.front()) {}

bool Collector::can_target(ItemKind kind) const {
    return std::find(spec->targets.begin(), spec->targets.end(), kind) != spec->targets.end();
}

std::vector<ItemStack> Collector::set_target(ItemKind kind) {
    assert(can_target(kind));
    if (kind == target)
        return {};
    std::vector<ItemStack> refund = caught.stacks();
    caught = Inventory{};
    target = kind;
    return refund;
}

void Collector::gather(int* left) {
    exhausted = left && *left <= 0;
    if (full() || standby || exhausted)
        return;
    ++progress;
    // A boost gains a tick's worth more every 100 / boost ticks.
    for (boost_carry += boost; boost_carry >= 100; boost_carry -= 100)
        ++progress;
    if (progress < spec->interval)
        return;
    progress = 0;
    caught.add(target);
    if (left)
        --*left;
}

double Collector::rate_per_second() const {
    return static_cast<double>(kTicksPerSecond) * (100.0 + boost) / 100.0 / static_cast<double>(spec->interval);
}

float Collector::catch_progress() const {
    return static_cast<float>(progress) / static_cast<float>(spec->interval);
}

std::vector<ItemStack> Thruster::contents() const {
    if (fuel == 0)
        return {};
    return {{ItemKind::FuelCell, fuel}};
}

int belt_speed(ItemKind kind) {
    switch (kind) {
    case ItemKind::TransportBelt: return 2;  // 2 cells per second
    case ItemKind::ExpressBelt:
    case ItemKind::BeltTunnel:
    case ItemKind::DockingPort:   return 4;  // one tier: it never holds up a line
    default:                      return 0;
    }
}

void Conveyor::tick() {
    int limit = length();
    for (BeltItem& item : items) {
        item.pos = std::max(item.pos, std::min(item.pos + speed(), limit));
        limit = item.pos - kBeltSpacing;
    }
}

std::vector<ItemStack> Conveyor::contents() const {
    Inventory held;
    for (const BeltItem& item : items)
        held.add(item.kind);
    return held.stacks();
}

bool Conveyor::has_room_at(int pos) const {
    for (const BeltItem& item : items)
        if (std::abs(item.pos - pos) < kBeltSpacing)
            return false;
    return true;
}

void Conveyor::insert(ItemKind kind, int pos, BeltSide from) {
    assert(has_room_at(pos));
    auto it = items.begin();
    while (it != items.end() && it->pos > pos)
        ++it;
    items.insert(it, BeltItem{kind, pos, from});
}

std::optional<ItemKind> Conveyor::item_at_front() const {
    if (items.empty() || items.front().pos < length())
        return std::nullopt;
    return items.front().kind;
}

void Conveyor::pop_front() {
    assert(!items.empty());
    items.erase(items.begin());
}

void Tunnel::unlink() {
    exit_cell.reset();
    entrance_cell.reset();
    distance = 0;
}

void Tunnel::link_exit(GridPos exit, int cells) {
    exit_cell = exit;
    distance = cells;
}

void Tunnel::link_entrance(GridPos entrance, int cells) {
    entrance_cell = entrance;
    distance = cells;
}

void Junction::tick() {
    for (std::deque<JunctionItem>& lane : lanes)
        for (JunctionItem& item : lane)
            item.elapsed = std::min(item.elapsed + 1, kJunctionTicks);
}

std::vector<ItemStack> Junction::contents() const {
    Inventory held;
    for (const std::deque<JunctionItem>& lane : lanes)
        for (const JunctionItem& item : lane)
            held.add(item.kind);
    return held.stacks();
}

void Junction::insert(ItemKind kind, Direction travel) {
    assert(has_room(travel));
    lanes[static_cast<std::size_t>(travel)].push_back({kind, 0});
}

std::optional<ItemKind> Junction::item_ready(Direction travel) const {
    const std::deque<JunctionItem>& l = lane(travel);
    if (l.empty() || l.front().elapsed < kJunctionTicks)
        return std::nullopt;
    return l.front().kind;
}

void Junction::pop(Direction travel) {
    std::deque<JunctionItem>& l = lanes[static_cast<std::size_t>(travel)];
    assert(!l.empty());
    l.pop_front();
}

void Router::tick() {
    if (held)
        elapsed = std::min(elapsed + 1, kRouterTicks);
}

std::vector<ItemStack> Router::contents() const {
    if (!held)
        return {};
    return {{*held, 1}};
}

void Router::insert(ItemKind kind, Direction from) {
    assert(empty());
    held = kind;
    came_from = from;
    elapsed = 0;
}

std::optional<ItemKind> Router::item_ready() const {
    return elapsed >= kRouterTicks ? held : std::nullopt;
}

void Router::pop() {
    assert(held);
    held.reset();
    elapsed = 0;
}

void Unloader::tick() {
    if (cooldown > 0)
        --cooldown;
}

void Unloader::unloaded(ItemKind kind) {
    cooldown = kUnloaderTicks;
    ++moved;
    next_kind = (static_cast<std::size_t>(kind) + 1) % static_cast<std::size_t>(kItemKindCount);
}

void Provider::tick() {
    if (cooldown > 0)
        --cooldown;
}

void Provider::receive(ItemKind kind) {
    assert(!passing);
    passing = kind;
    cooldown = kLinkTicks;
    ++handed;
    if (room) {
        int& left = (*room)[static_cast<std::size_t>(kind)];
        left = std::max(0, left - 1);
    }
}

std::vector<ItemStack> DockPort::set_mode(PortMode m) {
    if (m == mode)
        return {};
    mode = m;
    std::vector<ItemStack> refund = contents();
    clear();
    set_facing(m == PortMode::In ? rotated_cw(rotated_cw(outward)) : outward);
    return refund;
}

bool Machine::crafts(CraftCategory category) const {
    return machine_crafts(*item_kind(), category);
}

int Machine::crafting_speed() const {
    return machine_crafting_speed(*item_kind());
}

std::vector<ItemStack> Machine::set_recipe(const Recipe* r) {
    assert(!r || can_run(*r));
    if (r == recipe)
        return {};
    std::vector<ItemStack> refund = contents();
    input = Inventory{};
    output = Inventory{};
    work.reset();
    recipe = r;
    crafts_done = 0;
    return refund;
}

bool Machine::can_start() const {
    return !standby && recipe && input.has(recipe->inputs) && !output_full();
}

bool Machine::output_full() const {
    if (work || !recipe)
        return false;
    for (const ItemStack& s : recipe->outputs)
        if (output.count(s.kind) + s.count > s.count * kOutputCrafts)
            return true;
    return false;
}

void Machine::tick() {
    if (!work) {
        if (!can_start())
            return;
        const bool taken = input.take(recipe->inputs);
        assert(taken);
        (void)taken;
        work = 0;
    }
    *work += static_cast<Tick>(crafting_speed());
    for (boost_carry += crafting_speed() * boost; boost_carry >= 100; boost_carry -= 100)
        ++*work;
    if (*work < recipe->ticks)
        return;
    output.add(recipe->outputs);
    work.reset();
    ++crafts_done;
}

std::vector<ItemStack> Machine::contents() const {
    std::vector<ItemStack> held = input.stacks();
    const std::vector<ItemStack> made = output.stacks();
    held.insert(held.end(), made.begin(), made.end());
    if (work)
        held.insert(held.end(), recipe->inputs.begin(), recipe->inputs.end());
    return held;
}

bool Machine::accepts(ItemKind kind) const {
    if (!recipe)
        return false;
    for (const ItemStack& s : recipe->inputs)
        if (s.kind == kind)
            return input.count(kind) < s.count * kInputCrafts;
    return false;
}

float Machine::craft_progress() const {
    return work ? static_cast<float>(*work) / static_cast<float>(recipe->ticks) : 0.0f;
}

double Machine::crafts_per_minute() const {
    if (!recipe)
        return 0.0;
    return 60.0 * static_cast<double>(kTicksPerSecond) * crafting_speed() * (100.0 + boost) / 100.0 /
           static_cast<double>(recipe->ticks);
}

std::optional<ItemKind> product_of(const Building& b) {
    if (const auto* collector = dynamic_cast<const Collector*>(&b))
        return collector->get_target();
    if (const auto* machine = dynamic_cast<const Machine*>(&b))
        if (const Recipe* recipe = machine->get_recipe())
            return recipe->outputs.front().kind;
    return std::nullopt;
}

std::vector<const Recipe*> machine_recipes(ItemKind kind) {
    std::vector<const Recipe*> list;
    for (const Recipe& r : all_recipes())
        if (machine_crafts(kind, r.category))
            list.push_back(&r);
    return list;
}

std::unique_ptr<Building> make_building(ItemKind kind, Direction facing) {
    switch (kind) {
    case ItemKind::AsteroidCollector:
    case ItemKind::TractorArray:
        return std::make_unique<Collector>(kind);
    case ItemKind::TransportBelt:
    case ItemKind::ExpressBelt:
        return std::make_unique<Conveyor>(kind, facing);
    case ItemKind::BeltTunnel:
        return std::make_unique<Tunnel>(facing);
    case ItemKind::FilterSorter:
    case ItemKind::ReverseSorter:
        return std::make_unique<Sorter>(kind);
    case ItemKind::Junction:
        return std::make_unique<Junction>();
    case ItemKind::Router:
        return std::make_unique<Router>();
    case ItemKind::Unloader:
        return std::make_unique<Unloader>(facing);
    case ItemKind::CargoHold:
        return std::make_unique<CargoHold>();
    case ItemKind::Provider:
        return std::make_unique<Provider>();
    case ItemKind::SolarFurnace:
    case ItemKind::Refinery:
    case ItemKind::FabricatorMk1:
    case ItemKind::FabricatorMk2:
    case ItemKind::FabricatorMk3:
        return std::make_unique<Machine>(kind);
    case ItemKind::IonThruster:
        return std::make_unique<Thruster>();
    case ItemKind::DockingPort:
        return std::make_unique<DockPort>(facing);
    default:
        break;
    }
    assert(false && "make_building: not a building kind");
    return nullptr;
}
