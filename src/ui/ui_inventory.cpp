// ui_inventory.cpp — slot inventories on screen: the inventory window (the
// player's slots beside hand-crafting); in a bridge's or cargo hold's
// inspector, its slots beside the player's, to move stacks across; and in a
// machine's or collector's, its output buffer, to take from (see
// ui_internal.h).
#include "ui/ui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace ui {

namespace {

// One slot's worth: up to stack_size() of one item.
struct SlotStack {
    ItemKind kind;
    int count;
};

// What `inv` holds as it fills its slots: each item in ItemKind order
// (buildings, raw resources, materials, components), its full stacks first,
// then what's left over.
std::vector<SlotStack> SlotStacks(const Inventory& inv) {
    std::vector<SlotStack> out;
    for (const ItemStack& s : inv.stacks()) {
        const int stack = stack_size(s.kind);
        for (int left = s.count; left > 0; left -= stack)
            out.push_back({s.kind, std::min(left, stack)});
    }
    return out;
}

float Gap() {
    return std::max(2.0f, theme::PixelScale() * 2.0f);
}

float GridWidth(int cols, float size) {
    return static_cast<float>(cols) * size + static_cast<float>(cols - 1) * Gap();
}

// One slot `size` across: an inset well when empty; otherwise the item on a
// card, its count in the bottom right corner and, for a partial stack, a
// thin bar along the bottom saying how full. Returns whether it was hovered.
bool DrawSlot(const char* id, const SlotStack* s, float size, bool selected) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + size, min.y + size);
    ImGui::InvisibleButton(id, ImVec2(size, size), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float px = theme::PixelScale();
    const theme::Frame frame = !s        ? theme::Frame::Inset
                               : selected ? theme::Frame::CardSelected
                               : hovered  ? theme::Frame::CardHover
                                          : theme::Frame::Card;
    theme::DrawFrame(draw, min, max, frame);
    if (!s)
        return hovered;
    const float pad = std::max(size * 0.12f, px * 2.0f);
    DrawIcon(draw, ItemIcon(s->kind), ImVec2(min.x + pad, min.y + pad), ImVec2(max.x - pad, max.y - pad));
    const int stack = stack_size(s->kind);
    if (s->count < stack) {
        const float x0 = min.x + px * 3.0f;
        const float x1 = max.x - px * 3.0f;
        const float y1 = max.y - px * 3.0f;
        const float y0 = y1 - px;
        draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), theme::U32(theme::kBevelDark));
        draw->AddRectFilled(ImVec2(x0, y0),
                            ImVec2(x0 + (x1 - x0) * static_cast<float>(s->count) / static_cast<float>(stack), y1),
                            theme::U32(theme::kSteelHover));
    }
    theme::PushMono(theme::kFontSmall);
    const std::string count = ShortCount(s->count);
    const ImVec2 ts = ImGui::CalcTextSize(count.c_str());
    theme::DrawHaloText(draw, ImVec2(max.x - ts.x - px * 2.0f, max.y - ts.y - px * 3.0f), theme::U32(theme::kText),
                        theme::U32(theme::kBevelDark), count.c_str());
    theme::PopMono();
    return hovered;
}

// A meter, `width` across: "Slots 20 / 40" over one pip per
// slot, the used ones lit (amber when nearly full, red when over).
void SlotMeter(const Inventory& inv, float width) {
    const int used = inv.slots_used();
    const int total = inv.slots();
    const bool over = used > total;
    const bool nearly = used * 10 >= total * 9;
    ImGui::TextColored(theme::kTextDim, "Slots");
    ImGui::SameLine();
    theme::PushMono(theme::kFontSmall);
    ImGui::TextColored(over ? theme::kBad : nearly ? theme::kWarn : theme::kText, "%d / %d", used, total);
    theme::PopMono();
    if (over) {
        ImGui::SameLine();
        ImGui::TextColored(theme::kBad, "(over full: it takes nothing more)");
    }
    const float px = theme::PixelScale();
    const float h = std::floor(ImGui::GetFrameHeight() * 0.45f);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, h));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    theme::DrawFrame(draw, min, ImVec2(min.x + width, min.y + h), theme::Frame::Inset);
    const float x0 = min.x + px * 2.0f;
    const float x1 = min.x + width - px * 2.0f;
    const float step = (x1 - x0 + 1.0f) / static_cast<float>(std::max(total, 1));
    const ImVec4 on = over ? theme::kBad : nearly ? theme::kWarn : theme::kSteelHover;
    for (int i = 0; i < total; ++i) {
        const float a = std::floor(x0 + step * static_cast<float>(i));
        const float b = std::floor(x0 + step * static_cast<float>(i + 1)) - std::max(1.0f, std::floor(px * 0.5f));
        draw->AddRectFilled(ImVec2(a, min.y + px * 2.0f), ImVec2(b, min.y + h - px * 2.0f),
                            theme::U32(i < used ? on : theme::kFrameHover));
    }
}

// What was clicked in a grid: the stack, and how.
struct SlotClick {
    SlotStack stack;
    bool right = false;
    bool shift = false;
};

// The slots of `inv`, `cols` across and `size` each: `shown` of them, or
// more if it holds more stacks (an over full inventory). Each stack's
// tooltip names it, says how full it is and how much of it `where` holds,
// then the `hints`. `selected` outlines the stacks of that item.
std::optional<SlotClick> SlotGrid(const char* id, const Inventory& inv, int shown, int cols, float size,
                                  const char* where, const std::vector<const char*>& hints,
                                  std::optional<ItemKind> selected = std::nullopt) {
    const std::vector<SlotStack> stacks = SlotStacks(inv);
    const int n = std::max(shown, static_cast<int>(stacks.size()));
    const float gap = Gap();
    std::optional<SlotClick> clicked;
    ImGui::PushID(id);
    for (int i = 0; i < n; ++i) {
        if (i % cols != 0)
            ImGui::SameLine(0.0f, gap);
        else if (i > 0)
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + gap);
        ImGui::PushID(i);
        const SlotStack* s = i < static_cast<int>(stacks.size()) ? &stacks[static_cast<std::size_t>(i)] : nullptr;
        DrawSlot("##slot", s, size, s && selected == s->kind);
        if (s) {
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right))
                clicked = SlotClick{*s, ImGui::IsItemClicked(ImGuiMouseButton_Right), ImGui::GetIO().KeyShift};
            if (ImGui::BeginItemTooltip()) {
                ImGui::TextUnformatted(item_name(s->kind));
                ImGui::Text("This stack: %d / %d", s->count, stack_size(s->kind));
                const int total = inv.count(s->kind);
                const int slots = (total + stack_size(s->kind) - 1) / stack_size(s->kind);
                ImGui::TextColored(theme::kTextDim, "%s: %d in %d slot%s", where, total, slots, slots == 1 ? "" : "s");
                if (!hints.empty())
                    ImGui::Spacing();
                for (const char* h : hints)
                    ImGui::TextColored(theme::kTextDim, "%s", h);
                ImGui::EndTooltip();
            }
        }
        ImGui::PopID();
    }
    ImGui::PopID();
    return clicked;
}

// How many of a clicked stack to move: the stack, every one of its item
// (Shift), or half the stack (right click).
int ClickedCount(const SlotClick& c, const Inventory& from) {
    if (c.shift)
        return from.count(c.stack.kind);
    if (c.right)
        return std::max(1, c.stack.count / 2);
    return c.stack.count;
}

void Moved(int n) {
    PlayUi(n > 0 ? audio::Sound::UiConfirm : audio::Sound::UiError);
    if (n <= 0)
        SetMessage("No room for it there");
}

constexpr int kPlayerColumns = 10;
constexpr int kStorageColumns = 6;
// A slot of the storage inspector's grids, in frame heights.
constexpr float kStorageSlotSize = 1.7f;

}  // namespace

void ToggleInventory() {
    g_build.show_inventory = !g_build.show_inventory;
    PlayUi(g_build.show_inventory ? audio::Sound::UiPanelOpen : audio::Sound::UiPanelClose);
}

void DrawInventoryWindow(World& world) {
    if (!g_build.show_inventory)
        return;
    Pack& pack = world.get_fleet().get_pack();
    const Inventory& inv = pack.get_inventory();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float fh = ImGui::GetFrameHeight();
    const float size = fh * 1.7f;
    const float grid_w = GridWidth(kPlayerColumns, size);
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(grid_w + fh * 16.0f, fh * 18.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(grid_w + fh * 8.0f, fh * 12.0f),
                                        ImVec2(viewport->WorkSize.x * 0.9f, viewport->WorkSize.y * 0.85f));
    bool open = true;
    const bool shown = ImGui::Begin("Inventory###inventory", &open, ImGuiWindowFlags_NoCollapse);
    if (!open)
        g_build.show_inventory = false;
    if (!shown || !open) {
        ImGui::End();
        return;
    }
    theme::DecorateWindow();
    if (ImGui::BeginTable("##inventory", 2, ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("you", ImGuiTableColumnFlags_WidthFixed, grid_w + ImGui::GetStyle().CellPadding.x);
        ImGui::TableSetupColumn("craft", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextColumn();
        theme::SubHeading("You carry");
        SlotMeter(inv, grid_w);
        ImGui::Spacing();
        if (const std::optional<SlotClick> c =
                SlotGrid("##you", inv, inv.slots(), kPlayerColumns, size, "You carry",
                         {"Click a building: pick it to build"},
                         g_build.selected);
            c && is_placeable(c->stack.kind))
            ToggleSelected(c->stack.kind);
        ImGui::TableNextColumn();
        theme::SubHeading("Hand-craft");
        ImGui::BeginChild("##craft", ImVec2(0.0f, 0.0f));
        ImGui::PushTextWrapPos(0.0f);
        DrawHandCrafting(pack);
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        ImGui::EndTable();
    }
    ImGui::End();
}

float StorageTransferWidth() {
    const float size = ImGui::GetFrameHeight() * kStorageSlotSize;
    // Both grids, the table's cell padding on each side of each, and its
    // border between them.
    return GridWidth(kPlayerColumns, size) + GridWidth(kStorageColumns, size) +
           ImGui::GetStyle().CellPadding.x * 4.0f + 2.0f;
}

void DrawStorageTransfer(World& world, int ship, GridPos p, const Building& storage) {
    const Inventory& held = *storage.storage();
    const bool hold = dynamic_cast<const CargoHold*>(&storage) != nullptr;
    const char* name = hold ? "Cargo hold" : "Bridge";
    const float fh = ImGui::GetFrameHeight();
    const int storage_slots = held.slots();
    const auto storage_heading = [&](float width) {
        theme::SubHeading(name);
        SlotMeter(held, width);
        ImGui::Spacing();
    };

    Building* reached = world.storage_in_reach(ship, p);
    // Always at full size: the inspector is made wide and tall enough for
    // them (StorageTransferWidth), never shrunk to fit.
    const float size = fh * kStorageSlotSize;
    if (!reached) {
        storage_heading(GridWidth(kStorageColumns, size));
        SlotGrid("##storage", held, storage_slots, kStorageColumns, size, name, {});
        ImGui::TextColored(theme::kTextDim, "Walk within reach to take items from it, or put yours in");
        return;
    }

    Inventory& pack = world.get_fleet().get_pack().get_inventory();
    // Both grids side by side.
    const float you_w = GridWidth(kPlayerColumns, size);
    const float it_w = GridWidth(kStorageColumns, size);
    if (!ImGui::BeginTable("##transfer", 2, ImGuiTableFlags_BordersInnerV))
        return;
    ImGui::TableSetupColumn("you", ImGuiTableColumnFlags_WidthFixed, you_w + ImGui::GetStyle().CellPadding.x);
    ImGui::TableSetupColumn("it", ImGuiTableColumnFlags_WidthFixed, it_w + ImGui::GetStyle().CellPadding.x);
    ImGui::TableNextColumn();
    theme::SubHeading("You");
    SlotMeter(pack, you_w);
    ImGui::Spacing();
    const std::string put_hint = std::string("Click: move this stack to the ") + (hold ? "cargo hold" : "bridge");
    if (const std::optional<SlotClick> c =
            SlotGrid("##you", pack, pack.slots(), kPlayerColumns, size, "You carry",
                     {put_hint.c_str(), "Shift-click: every one of it", "Right-click: half the stack"})) {
        Moved(world.put_items(ship, p, c->stack.kind, ClickedCount(*c, pack)));
    }
    // Everything at once, under the player's slots.
    ImGui::Spacing();
    bool any_building = false;
    for (const ItemStack& s : held.stacks())
        any_building = any_building || is_placeable(s.kind);
    int moved = -1;
    bool took = false;
    ImGui::BeginDisabled(!any_building);
    if (theme::Button("Take every building")) {
        moved = 0;
        for (const ItemStack& s : held.stacks())
            if (is_placeable(s.kind))
                moved += world.take_items(ship, p, s.kind, s.count);
        took = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Every building it holds, as many as you have room for");
    ImGui::SameLine();
    ImGui::BeginDisabled(held.total() == 0);
    if (theme::Button("Take all")) {
        moved = 0;
        for (const ItemStack& s : held.stacks())
            moved += world.take_items(ship, p, s.kind, s.count);
        took = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Everything it holds, as much as you have room for");
    ImGui::SameLine();
    ImGui::BeginDisabled(pack.total() == 0);
    if (theme::Button("Put all in")) {
        moved = 0;
        for (const ItemStack& s : Inventory(pack).stacks())
            moved += world.put_items(ship, p, s.kind, s.count);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Everything you carry, as much as it has room for");
    ImGui::TableNextColumn();
    storage_heading(it_w);
    const Inventory before = held;  // a copy: taking changes it
    if (const std::optional<SlotClick> c =
            SlotGrid("##storage", before, storage_slots, kStorageColumns, size, name,
                     {"Click: take this stack", "Shift-click: every one of it", "Right-click: half the stack"})) {
        const int n = world.take_items(ship, p, c->stack.kind, ClickedCount(*c, before));
        Moved(n);
        if (n > 0)
            TutorialSignalUi(TutorialSignal::TookItems);
    }
    ImGui::EndTable();

    if (moved >= 0) {
        Moved(moved);
        if (took && moved > 0)
            TutorialSignalUi(TutorialSignal::TookItems);
    }
}

void DrawOutputTransfer(World& world, int ship, GridPos p, const Building& b) {
    const Inventory* buffer = nullptr;
    if (const auto* machine = dynamic_cast<const Machine*>(&b))
        buffer = &machine->get_output();
    else if (const auto* collector = dynamic_cast<const Collector*>(&b))
        buffer = &collector->items();
    if (!buffer)
        return;
    const float fh = ImGui::GetFrameHeight();
    const float size = fh * 1.5f;
    const int cols = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + Gap()) / (size + Gap())));
    const bool reached = world.output_in_reach(ship, p) != nullptr;
    theme::SubHeading("Output");
    const Inventory before = *buffer;  // a copy: taking changes it
    // One row at least, so an empty buffer still shows where its items go.
    const int shown = std::max(1, static_cast<int>(SlotStacks(before).size()));
    std::vector<const char*> hints;
    if (reached)
        hints = {"Click: take this stack", "Shift-click: every one of it", "Right-click: half the stack"};
    if (const std::optional<SlotClick> c = SlotGrid("##output", before, shown, std::min(cols, shown), size,
                                                    "Its output", hints);
        c && reached)
        Moved(world.take_items(ship, p, c->stack.kind, ClickedCount(*c, before)));
    if (!reached) {
        ImGui::TextColored(theme::kTextDim, "Walk within reach to take what it has made");
        ImGui::Spacing();
        return;
    }
    ImGui::BeginDisabled(before.total() == 0);
    if (theme::Button("Take all##output")) {
        int moved = 0;
        for (const ItemStack& s : before.stacks())
            moved += world.take_items(ship, p, s.kind, s.count);
        Moved(moved);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Everything waiting to go out, as much as you have room for");
    ImGui::SameLine();
    const Inventory& pack = world.get_fleet().get_pack().get_inventory();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(theme::kTextDim, "You carry %d / %d slots", pack.slots_used(), pack.slots());
    ImGui::Spacing();
}

}  // namespace ui
