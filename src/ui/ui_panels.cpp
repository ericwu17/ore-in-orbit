// ui_panels.cpp — the game screen's bridge panel (left: build, craft and
// cargo, over the craft queue), the war effort's tracker and window, the
// Shop, and the inspector window (see ui_internal.h).
#include "ui/ui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <deque>
#include <utility>
#include <cstdio>

namespace ui {

namespace {

void RecipeDetails(const Recipe& recipe, const Inventory* inv);

// While pasting, in the Build tab: what's held, and what it costs on bare
// space, marked where the bridge is short.
void DrawHeldBlueprint(const Ship& ship) {
    const BlueprintUiState& bp = g_blueprints;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(bp.held->name.empty() ? (bp.held->at ? "Pasting a whole ship" : "Pasting the clipboard")
                                                 : bp.held->name.c_str());
    if (bp.held->at)
        ImGui::TextColored(theme::kTextDim, "It goes where it was, on the ship under the mouse");
    ImGui::PopTextWrapPos();
    const float icon = ImGui::GetFrameHeight() * 1.4f;
    IconFlow flow;
    flow.Start(icon);
    for (const ItemStack& s : BlueprintCost(*bp.held).stacks()) {
        const int have = ship.inventory().count(s.kind);
        const std::string amount = ShortCount(s.count);
        flow.Next();
        ImGui::PushID(static_cast<int>(s.kind));
        IconTile(ItemIcon(s.kind), icon, {have < s.count ? "!" : nullptr, amount.c_str()});
        ImGui::SetItemTooltip("%s: %d (%d in the bridge)", item_name(s.kind), s.count, have);
        ImGui::PopID();
    }
}

// The Build tab: the build list, then what's selected (or held to paste).
void DrawBuildTab(Ship& ship) {
    Bridge& bridge = ship.get_bridge();
    const float icon = ImGui::GetFrameHeight() * 1.9f;
    const std::vector<ItemKind> list = BuildList(ship);
    IconFlow flow;
    flow.Start(icon);
    for (std::size_t i = 0; i < list.size(); ++i) {
        const ItemKind kind = list[i];
        const int count = ship.inventory().count(kind);
        const char* key =
            i < 9 ? KeyName(static_cast<Action>(static_cast<int>(Action::Build1) + static_cast<int>(i))) : nullptr;
        const std::string amount = ShortCount(count);
        flow.Next();
        ImGui::PushID(static_cast<int>(kind));
        if (IconButton("##build", ItemIcon(kind), icon, g_build.selected == kind,
                       {key, amount.c_str()}, count == 0 ? 0.4f : 1.0f))
            ToggleSelected(kind);
        const Recipe* hand = HandRecipeFor(kind);
        if (hand && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            const int n = ImGui::GetIO().KeyShift ? 5 : 1;
            int queued = 0;
            while (queued < n && bridge.queue_craft(*hand))
                ++queued;
            if (queued > 0)
                PlayUi(audio::Sound::GameCraftQueued);
            else
                SetMessage(std::string("Can't hand-craft ") + item_name(kind) + " now: see its recipe");
        }
        if (ImGui::BeginItemTooltip()) {
            ImGui::TextUnformatted(item_name(kind));
            const GridSize footprint = footprint_of(kind);
            ImGui::TextColored(theme::kTextDim, "%d in the bridge, %dx%d", count, footprint.w, footprint.h);
            if (key)
                ImGui::TextColored(theme::kTextDim, "Key %s", key);
            if (hand) {
                ImGui::TextColored(theme::kTextDim, "Right click: hand-craft 1 (Shift: 5)");
                RecipeDetails(*hand, &bridge.get_inventory());
            } else {
                ImGui::TextColored(theme::kTextDim, "Made in machines");
            }
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    const BlueprintUiState& bp = g_blueprints;
    if (bp.tool == Tool::Paste && bp.held) {
        DrawHeldBlueprint(ship);
    } else if (bp.tool == Tool::Copy) {
        ImGui::TextColored(theme::kTextDim, "Copying: drag a box over what to copy");
    } else if (g_build.selected) {
        ImGui::TextUnformatted(item_name(*g_build.selected));
        if (is_rotatable(*g_build.selected)) {
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "facing %s", DirectionName(g_build.facing));
        }
        const auto last = g_settings.last.find(static_cast<int>(*g_build.selected));
        if (last != g_settings.last.end())
            if (const char* name = SettingsName(last->second)) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(theme::kTextDim, "New ones:");
                ImGui::SameLine();
                const BuildingSettings& s = last->second;
                const Icon setting = s.recipe ? RecipeIcon(*s.recipe) : ItemIcon(s.target ? *s.target : *s.filter);
                AmountLine(setting, name, theme::kText, false);
            }
    } else {
        ImGui::TextColored(theme::kTextDim, "Nothing selected: clicks inspect");
    }
}

// The Cargo tab: everything in the inventory that isn't built.
void DrawCargoTab(const Ship& ship) {
    const float cargo_icon = ImGui::GetFrameHeight() * 1.6f;
    IconFlow cargo;
    cargo.Start(cargo_icon);
    bool any = false;
    for (int i = 0; i < kItemKindCount; ++i) {
        const ItemKind kind = static_cast<ItemKind>(i);
        const int count = ship.inventory().count(kind);
        if (is_placeable(kind) || count == 0)
            continue;
        any = true;
        const std::string amount = ShortCount(count);
        cargo.Next();
        IconTile(ItemIcon(kind), cargo_icon, {nullptr, amount.c_str()});
        ImGui::SetItemTooltip("%s: %d", item_name(kind), count);
    }
    if (!any)
        ImGui::TextColored(theme::kTextDim, "Empty");
}

void DrawHandCraftButtons(Bridge& bridge, ItemCategory category);

// The Craft tab: hand-crafting, by what it makes.
void DrawCraftTab(Bridge& bridge) {
    ImGui::TextColored(theme::kTextDim, "Click: 1   Shift-click: 5");
    ImGui::SeparatorText("Materials");
    DrawHandCraftButtons(bridge, ItemCategory::Material);
    ImGui::SeparatorText("Components");
    DrawHandCraftButtons(bridge, ItemCategory::Component);
    ImGui::SeparatorText("Buildings");
    DrawHandCraftButtons(bridge, ItemCategory::Placeable);
}

// How tall the craft queue is under the tabs: a heading and two rows of
// jobs, `icon` across.
float CraftQueueHeight(float icon) {
    const ImGuiStyle& style = ImGui::GetStyle();
    return ImGui::GetFrameHeight() + style.ItemSpacing.y * 3.0f + 4.0f + icon * 2.0f + style.ItemSpacing.y * 2.0f;
}

// The bridge's craft queue: the job being crafted first, with its progress
// along the bottom; clicking a job cancels it (a right click, the first).
void DrawCraftQueue(Bridge& bridge, float icon) {
    const std::deque<CraftJob>& queue = bridge.craft_queue();
    const std::string heading =
        queue.empty() ? std::string("Crafting") : "Crafting (" + std::to_string(queue.size()) + ")";
    theme::SectionHeading((heading + "###craft_queue").c_str());
    if (queue.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kTextDim, "Idle: right-click a build icon, or use the Craft tab");
        ImGui::PopTextWrapPos();
        return;
    }
    // Two rows' worth; the last place says how many more.
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    const auto per_row = static_cast<std::size_t>(
        std::max(1.0f, std::floor((ImGui::GetContentRegionAvail().x + spacing) / (icon + spacing))));
    const std::size_t shown = queue.size() <= per_row * 2 ? queue.size() : per_row * 2 - 1;
    std::optional<std::size_t> cancel;
    IconFlow flow;
    flow.Start(icon);
    for (std::size_t i = 0; i < shown; ++i) {
        const CraftJob& job = queue[i];
        flow.Next();
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 job_min = ImGui::GetCursorScreenPos();
        const bool clicked = IconButton("##job", RecipeIcon(*job.recipe), icon, i == 0);
        if (i == 0) {
            const float progress = static_cast<float>(job.elapsed) / static_cast<float>(job.recipe->ticks);
            const float h = std::max(3.0f, icon * 0.1f);
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2(job_min.x + 2.0f, job_min.y + icon - h - 2.0f),
                ImVec2(job_min.x + 2.0f + (icon - 4.0f) * progress, job_min.y + icon - 2.0f),
                theme::U32(theme::kAccent));
        }
        if ((clicked && i > 0) || ImGui::IsItemClicked(ImGuiMouseButton_Right))
            cancel = i;
        ImGui::SetItemTooltip("%s\n%s", recipe_name(*job.recipe),
                              i == 0 ? "Crafting: right click to cancel and refund" : "Click to cancel and refund");
        ImGui::PopID();
    }
    if (shown < queue.size()) {
        flow.Next();
        const std::string more = "+" + std::to_string(queue.size() - shown);
        ImGui::Button(more.c_str(), ImVec2(icon, icon));
        ImGui::SetItemTooltip("%zu more queued", queue.size() - shown);
    }
    if (cancel)
        bridge.cancel_craft(*cancel);
}

}  // namespace

void DrawBridgePanel(Ship& ship, float width) {
    const ImVec2 size(width, ImGui::GetContentRegionAvail().y);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    theme::DrawPlatePanel(ImGui::GetWindowDrawList(), min, ImVec2(min.x + size.x, min.y + size.y));

    ImGui::BeginChild("##bridge_panel", size, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    Bridge& bridge = ship.get_bridge();
    using Tab = BuildUiState::PanelTab;
    const struct {
        Tab tab;
        const char* label;
        const char* tip;
    } tabs[] = {
        {Tab::Build, "Build", "What to build, from the bridge's inventory"},
        {Tab::Craft, "Craft", "Hand-crafting in the bridge"},
        {Tab::Cargo, "Cargo", "Everything else in the bridge's inventory"},
    };
    const ImGuiStyle& style = ImGui::GetStyle();
    const float tab_w = (ImGui::GetContentRegionAvail().x - style.ItemInnerSpacing.x * 2.0f) / 3.0f;
    for (const auto& t : tabs) {
        if (t.tab != Tab::Build)
            ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
        if (theme::SegmentedButton(t.label, g_build.tab == t.tab, ImVec2(tab_w, 0.0f)) && g_build.tab != t.tab) {
            g_build.tab = t.tab;
            PlayUi(audio::Sound::UiPanelOpen);
        }
        ImGui::SetItemTooltip("%s", t.tip);
    }
    ImGui::Spacing();

    // The tab, scrolling over the craft queue, which stays at the bottom.
    const float icon = ImGui::GetFrameHeight() * 1.6f;
    const float queue_h = CraftQueueHeight(icon);
    const float tab_h = std::max(ImGui::GetFrameHeight(), ImGui::GetContentRegionAvail().y - queue_h);
    ImGui::BeginChild("##panel_tab", ImVec2(0.0f, tab_h));
    switch (g_build.tab) {
    case Tab::Build: DrawBuildTab(ship); break;
    case Tab::Craft: DrawCraftTab(bridge); break;
    case Tab::Cargo: DrawCargoTab(ship); break;
    }
    ImGui::EndChild();
    DrawCraftQueue(bridge, icon);
    ImGui::EndChild();
}

namespace {

// What goes into a recipe and what it makes, item by item, for its tooltip.
// `inv` colors inputs by whether the bridge has them; null leaves them plain.
void RecipeDetails(const Recipe& recipe, const Inventory* inv) {
    ImGui::TextColored(theme::kTextDim, "%s, %.1f s", craft_category_name(recipe.category),
                       static_cast<double>(recipe.ticks) / static_cast<double>(kTicksPerSecond));
    for (const ItemStack& s : recipe.inputs) {
        if (inv) {
            const int have = inv->count(s.kind);
            const std::string suffix = "  (have " + std::to_string(have) + ")";
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), have >= s.count ? theme::kText : theme::kBad, true,
                       suffix.c_str());
        } else {
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kText, true);
        }
    }
    ImGui::TextColored(theme::kTextDim, "Makes");
    for (const ItemStack& s : recipe.outputs)
        AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kGood, true);
}

// A recipe's tooltip, over the item just drawn: its name and details.
void RecipeTooltip(const Recipe& recipe, const Inventory* inv, const char* hint = nullptr) {
    if (!ImGui::BeginItemTooltip())
        return;
    ImGui::TextUnformatted(recipe_name(recipe));
    RecipeDetails(recipe, inv);
    if (hint)
        ImGui::TextColored(theme::kTextDim, "%s", hint);
    ImGui::EndTooltip();
}

// Which tech unlocks a recipe not unlocked yet ("Unlocks with the tech
// Refining, from the Shop"), for its tooltip; empty once it is.
std::string LockedHint(const Progress& progress, const Recipe& recipe) {
    if (progress.unlocked(recipe))
        return {};
    const std::size_t i = *tech_unlocking(recipe.outputs.front().kind);
    return std::string("Unlocks with the tech ") + all_techs()[i].name + ", from the Shop";
}

// The corner badge on a locked recipe's icon ("T2"); empty once unlocked.
std::string LockedBadge(const Progress& progress, const Recipe& recipe) {
    if (progress.unlocked(recipe))
        return {};
    return "T" + std::to_string(*tech_unlocking(recipe.outputs.front().kind) + 1);
}

// One icon button per hand-craftable recipe whose main output is in
// `category`; the locked ones faded, with the tech that unlocks them.
void DrawHandCraftButtons(Bridge& bridge, ItemCategory category) {
    const float size = ImGui::GetFrameHeight() * 1.9f;
    IconFlow flow;
    flow.Start(size);
    const std::vector<Recipe>& recipes = all_recipes();
    for (std::size_t i = 0; i < recipes.size(); ++i) {
        const Recipe& r = recipes[i];
        if (!r.hand_craftable || item_category(r.outputs.front().kind) != category)
            continue;
        const bool craftable = bridge.can_hand_craft(r);
        const int makes = r.outputs.front().count;
        const std::string badge = "x" + std::to_string(makes);
        const std::string locked = LockedBadge(bridge.get_progress(), r);
        flow.Next();
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginDisabled(!craftable);
        if (IconButton("##craft", RecipeIcon(r), size, false,
                       {locked.empty() ? nullptr : locked.c_str(), makes > 1 ? badge.c_str() : nullptr},
                       locked.empty() ? 1.0f : 0.35f)) {
            const int n = ImGui::GetIO().KeyShift ? 5 : 1;
            int queued = 0;
            while (queued < n && bridge.queue_craft(r))
                ++queued;
            if (queued > 0)
                PlayUi(audio::Sound::GameCraftQueued);
        }
        ImGui::EndDisabled();
        const std::string hint = LockedHint(bridge.get_progress(), r);
        RecipeTooltip(r, &bridge.get_inventory(), hint.empty() ? nullptr : hint.c_str());
        ImGui::PopID();
    }
}

}  // namespace

void BuildingDetails(const Building& b, bool in_tooltip) {
    const std::optional<ItemKind> kind = b.item_kind();
    // Its picture and its name beside it (the inspector window has its own
    // heading with them).
    if (in_tooltip) {
        const float picture = ImGui::GetFrameHeight() * 1.6f;
        const ImVec2 picture_min = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(picture, picture));
        DrawIcon(ImGui::GetWindowDrawList(), BuildingIcon(b), picture_min,
                 ImVec2(picture_min.x + picture, picture_min.y + picture));
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (picture - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::TextUnformatted(kind ? item_name(*kind) : "Bridge");
    }

    // Across the inspector window's column; a set width in the tooltip,
    // which fits itself to what's in it.
    const float bar_w = in_tooltip ? ImGui::GetFrameHeight() * 8.0f : -FLT_MIN;
    if (const auto* machine = dynamic_cast<const Machine*>(&b)) {
        std::string crafts;
        for (int c = 0; c < kCraftCategoryCount; ++c)
            if (machine->crafts(static_cast<CraftCategory>(c)))
                crafts += std::string(crafts.empty() ? "" : ", ") + craft_category_name(static_cast<CraftCategory>(c));
        ImGui::TextColored(theme::kTextDim, "%s, speed x%d", crafts.c_str(), machine->crafting_speed());
        const Recipe* recipe = machine->get_recipe();
        if (!recipe) {
            ImGui::TextColored(theme::kWarnText, "No recipe: click it to pick one");
        } else {
            char rate[32];
            std::snprintf(rate, sizeof(rate), "  (%.1f / min)", machine->crafts_per_minute());
            AmountLine(RecipeIcon(*recipe), recipe_name(*recipe), theme::kText, false, rate);
            ImGui::ProgressBar(machine->craft_progress(), ImVec2(bar_w, 0.0f), machine->crafting() ? "" : "Waiting");
            ImGui::TextColored(theme::kTextDim, "Ingredients (per craft)");
            for (const ItemStack& s : recipe->inputs) {
                const int have = machine->get_input().count(s.kind);
                AmountLine(ItemIcon(s.kind), Fraction(have, s.count), have >= s.count ? theme::kText : theme::kTextDim,
                           in_tooltip);
            }
            ImGui::TextColored(theme::kTextDim, "Waiting to go out");
            bool any = false;
            for (const ItemStack& s : machine->get_output().stacks()) {
                AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kGood, in_tooltip);
                any = true;
            }
            if (!any)
                ImGui::TextColored(theme::kTextDim, "  -");
        }
    }
    if (const auto* collector = dynamic_cast<const Collector*>(&b)) {
        const CollectorSpec& spec = collector->get_spec();
        const double seconds = static_cast<double>(spec.interval) / static_cast<double>(kTicksPerSecond);
        if (collector->is_exhausted()) {
            ImGui::TextColored(theme::kWarnText,
                               "No %s left in this sector: aim it at something else, or take the ship elsewhere",
                               LowerItemName(collector->get_target()).c_str());
        } else {
            ImGui::TextColored(theme::kTextDim, "Gathers %s: %.0f / min (1 every %.1f s)",
                               item_name(collector->get_target()), collector->rate_per_second() * 60.0, seconds);
        }
        const bool full = collector->full();
        ImGui::ProgressBar(full ? 1.0f : collector->catch_progress(), ImVec2(bar_w, 0.0f), full ? "Buffer full" : "");
        ImGui::Text("Buffer: %d / %d", collector->stored(), collector->capacity());
        for (const ItemStack& s : collector->items().stacks())
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kText, in_tooltip);
    }
    if (const auto* belt = dynamic_cast<const Conveyor*>(&b)) {
        ImGui::TextColored(theme::kTextDim, "%.0f cells / s",
                           static_cast<double>(belt->speed() * static_cast<int>(kTicksPerSecond)) / kBeltLength);
        if (const auto* tunnel = dynamic_cast<const Tunnel*>(belt)) {
            const int cells = tunnel->get_distance();
            if (tunnel->is_exit())
                ImGui::TextColored(theme::kTextDim, "Exit: items come up from the entrance %d cell%s back", cells,
                                   cells == 1 ? "" : "s");
            else if (tunnel->linked())
                ImGui::TextColored(theme::kTextDim, "Entrance: items go under to the exit %d cell%s ahead", cells,
                                   cells == 1 ? "" : "s");
            else
                ImGui::TextColored(theme::kWarnText,
                                   "No exit: place a belt tunnel facing the same way, up to %d cells ahead",
                                   kTunnelRange);
        }
        Inventory carried;
        for (const BeltItem& item : belt->get_items())
            carried.add(item.kind);
        for (const ItemStack& s : carried.stacks())
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kText, in_tooltip);
    }
    if (const auto* unloader = dynamic_cast<const Unloader*>(&b)) {
        const std::optional<ItemKind> filter = unloader->get_filter();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Filter:");
        ImGui::SameLine();
        AmountLine(filter ? ItemIcon(*filter) : Icon{}, filter ? item_name(*filter) : "none", theme::kText, false);
        ImGui::TextColored(theme::kTextDim,
                           "Takes %s out of the bridge or cargo hold behind it, onto what's in front: "
                           "up to %d a second",
                           filter ? item_name(*filter) : "every item, in turn,",
                           static_cast<int>(kTicksPerSecond / kUnloaderTicks));
    }
    if (const auto* sorter = dynamic_cast<const Sorter*>(&b)) {
        const std::optional<ItemKind> filter = sorter->get_filter();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Filter:");
        ImGui::SameLine();
        AmountLine(filter ? ItemIcon(*filter) : Icon{}, filter ? item_name(*filter) : "none", theme::kText, false);
        if (sorter->inverted())
            ImGui::TextColored(theme::kTextDim, "Matching items turn left or right; others go straight through");
        else
            ImGui::TextColored(theme::kTextDim, "Matching items go straight through; others turn left or right");
    }
    if (const auto* junction = dynamic_cast<const Junction*>(&b)) {
        ImGui::TextColored(theme::kTextDim, "Items cross straight over, out the opposite side");
        Inventory crossing;
        for (const Direction travel : {Direction::North, Direction::East, Direction::South, Direction::West})
            for (const JunctionItem& item : junction->lane(travel))
                crossing.add(item.kind);
        for (const ItemStack& s : crossing.stacks())
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kText, in_tooltip);
    }
    if (const auto* router = dynamic_cast<const Router*>(&b)) {
        ImGui::TextColored(theme::kTextDim, "Passes items to its other three sides in turn");
        if (const std::optional<ItemKind> held = router->get_held())
            AmountLine(ItemIcon(*held), item_name(*held), theme::kText, in_tooltip);
    }
    if (const auto* thruster = dynamic_cast<const Thruster*>(&b)) {
        const std::string fuel = Fraction(thruster->get_fuel(), kThrusterCharge) + " fuel cells";
        ImGui::ProgressBar(static_cast<float>(thruster->get_fuel()) / static_cast<float>(kThrusterCharge),
                           ImVec2(bar_w, 0.0f), fuel.c_str());
        if (thruster->charged())
            ImGui::TextColored(theme::kGood, "Charged: ready to jump (see the map, %s)", KeyName(Action::StarMap));
        else
            ImGui::TextColored(theme::kTextDim, "It draws fuel cells from the bridge to charge");
        ImGui::TextColored(theme::kTextDim, "Part of the ship's layout: it can't be removed");
    }
    if (const auto* hold = dynamic_cast<const CargoHold*>(&b)) {
        ImGui::Text("Stored: %d / %d", hold->get_stored().total(), kCargoCapacity);
        for (const ItemStack& s : hold->get_stored().stacks())
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kText, in_tooltip);
    }
    if (dynamic_cast<const Provider*>(&b)) {
        ImGui::TextColored(theme::kTextDim,
                           "Belt items into it: at Home, it passes them straight on to the deliveries, up "
                           "to %d a second",
                           static_cast<int>(kTicksPerSecond / kLinkTicks));
        ImGui::TextColored(theme::kTextDim,
                           "It holds nothing, so it only takes what a delivery still wants, and nothing "
                           "away from Home; the rest waits on the belts");
    }
    if (const auto* port = dynamic_cast<const DockPort*>(&b)) {
        switch (port->get_mode()) {
        case PortMode::Off:
            ImGui::TextColored(theme::kTextDim, "Closed: docked, click it to open it");
            break;
        case PortMode::Out:
            ImGui::TextColored(theme::kGood, "Open, outward: belt items into it, and they cross to the docked ship");
            break;
        case PortMode::In:
            ImGui::TextColored(theme::kGood, "Open, inward: items from the docked ship come out of it");
            break;
        }
        ImGui::TextColored(theme::kTextDim, "A lane of a docking port: part of the ship's layout, it can't be removed");
    }
    const auto* producer_collector = dynamic_cast<const Collector*>(&b);
    const auto* producer_machine = dynamic_cast<const Machine*>(&b);
    if ((producer_collector && producer_collector->on_standby()) ||
        (producer_machine && producer_machine->on_standby()))
        ImGui::TextColored(theme::kTextDim, "On standby: the bridge has what it requests");
    if (!kind)
        ImGui::TextColored(theme::kTextDim, "Belts deliver into its inventory");
    if (in_tooltip && b.rotatable())
        ImGui::TextColored(theme::kTextDim, "Facing %s", DirectionName(b.facing()));
}

namespace {

// What a new request asks for.
constexpr int kNewRequest = 100;

// The bridge's item requests, in its inspector: one row per item asked for,
// with its count to change and how many it has, and a picker to ask for
// another.
void DrawRequests(Bridge& bridge, int ship_id) {
    ImGui::SeparatorText("Requests");
    ImGui::TextColored(theme::kTextDim,
                       "How many of each item to keep in the bridge. Machines and collectors set to run only on "
                       "request stop once it has them.");
    // A copy: a row can remove its request.
    const std::vector<ItemStack> requests = bridge.get_requests();
    if (requests.empty())
        ImGui::TextColored(theme::kTextDim, "None");
    for (const ItemStack& r : requests) {
        ImGui::PushID(static_cast<int>(r.kind));
        ImGui::AlignTextToFramePadding();
        IconImage(ItemIcon(r.kind), ImGui::GetFrameHeight());
        ImGui::SetItemTooltip("%s", item_name(r.kind));
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        int count = r.count;
        ImGui::SetNextItemWidth(ImGui::GetFrameHeight() * 5.0f);
        if (ImGui::InputInt("##count", &count, 1, 10)) {
            History(ship_id).touch_requests(bridge);
            bridge.set_request(r.kind, std::clamp(count, 0, kMaxRequest));
        }
        ImGui::SetItemTooltip("How many %s to keep in the bridge", item_name(r.kind));
        const int have = bridge.get_inventory().count(r.kind);
        ImGui::SameLine();
        ImGui::TextColored(have >= r.count ? theme::kGood : theme::kTextDim, "have %s", ShortCount(have).c_str());
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f);
        if (theme::CloseButton("##remove")) {
            History(ship_id).touch_requests(bridge);
            bridge.remove_request(r.kind);
        }
        ImGui::SetItemTooltip("Stop requesting %s", item_name(r.kind));
        ImGui::PopID();
    }
    ImGui::SetNextItemWidth(-1.0f);
    if (BeginIconCombo("##add_request", Icon{}, "Request an item")) {
        BeginComboSearch();
        if (const std::optional<ItemKind> picked = ComboSearchItemOptions(std::nullopt))
            if (!bridge.request_for(*picked)) {
                History(ship_id).touch_requests(bridge);
                bridge.set_request(*picked, kNewRequest);
            }
        EndComboSearch();
        ImGui::EndCombo();
    }
}

// For a machine or collector, in its inspector: whether it runs only while
// the bridge requests what it makes, and how that request stands. Not one
// of the settings new ones start with: they always run.
void DrawOnRequest(Ship& ship, BuildHistory& history, const Building& b) {
    const auto* collector = dynamic_cast<const Collector*>(&b);
    const auto* machine = dynamic_cast<const Machine*>(&b);
    if (!collector && !machine)
        return;
    bool on = collector ? collector->get_only_when_requested() : machine->get_only_when_requested();
    if (SoundCheckbox("Only while the bridge requests it", &on)) {
        history.touch(ship, *g_build.inspected);
        ship.set_only_when_requested(*g_build.inspected, on);
    }
    ImGui::SetItemTooltip("Runs only while the bridge has fewer of what it makes than\nit requests (click the bridge to request items)");
    const std::optional<ItemKind> product = product_of(b);
    if (!on || !product)
        return;
    const Bridge& bridge = ship.get_bridge();
    const std::optional<int> wanted = bridge.request_for(*product);
    if (!wanted) {
        ImGui::TextColored(theme::kWarnText, "The bridge requests no %s: it stays off (click the bridge to request some)",
                           item_name(*product));
        return;
    }
    const int have = bridge.get_inventory().count(*product);
    AmountLine(ItemIcon(*product), Fraction(have, *wanted), have >= *wanted ? theme::kGood : theme::kText, false,
               have >= *wanted ? "  in the bridge: on standby" : "  in the bridge: running");
}

// Whether the inspector window has a settings column for `b`: the bridge
// (its requests), a machine, a collector, or anything with a filter.
bool HasSettings(const Building& b) {
    if (dynamic_cast<const Bridge*>(&b) || dynamic_cast<const Machine*>(&b) || dynamic_cast<const Collector*>(&b))
        return true;
    const std::optional<BuildingSettings> settings = SettingsOf(b);
    return settings && settings->has_filter;
}

// Which way `d` points on screen, as an arrow: >, <, v or ^.
char ArrowOf(Direction d) {
    switch (d) {
    case Direction::North: return '^';
    case Direction::East:  return '>';
    case Direction::South: return 'v';
    case Direction::West:  return '<';
    }
    return '>';
}

}  // namespace

LaneUiState g_lane;

void OpenLanePopover(int ship_id, DockSide side, int lane) {
    g_lane = {ship_id, side, lane, {}};
    ImGui::OpenPopup(kLanePopover);
    PlayUi(audio::Sound::UiPanelOpen);
}

// The pop-over of one lane of a docked port (OpenLanePopover): which way that
// lane carries items, as arrows seen on screen, or closed; and undocking the
// port's ship (and those docked on through it: Fleet::undock_from) from the
// ship across it.
void DrawLanePopover(Fleet& fleet) {
    g_lane.would_leave.clear();
    if (!ImGui::BeginPopup(kLanePopover))
        return;
    const LaneUiState lane = g_lane;
    const FleetShip* ship = fleet.find(lane.ship);
    const Dock* dock = ship ? fleet.dock_on(ship->id, lane.side) : nullptr;
    if (!dock) {  // undocked meanwhile (by its route, say)
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const FleetShip& other = *fleet.find(dock->other(ship->id));
    const Direction outward = ship->ship.port(lane.side, lane.lane).get_outward();
    // The ship turned as it's seen on screen (its place in its group's
    // view, turned as the camera is), and so which way Out and In go there.
    int turns = 0;
    for (const GroupMember& m : fleet.group_view(ship->id))
        if (m.id == ship->id)
            turns = m.at.then(Placement{g_camera.turns, {0, 0}}).turns;
    const Direction out_way = turn_direction(outward, turns);
    const char out_arrow[2] = {ArrowOf(out_way), '\0'};
    const char in_arrow[2] = {ArrowOf(rotated_cw(rotated_cw(out_way))), '\0'};
    ImGui::Text("Lane %d of %s's %s port", lane.lane + 1, ship->name.c_str(), PortName(lane.side));
    ImGui::TextColored(theme::kTextDim, "Docked with %s", other.name.c_str());
    ImGui::Separator();
    const PortMode now = fleet.port_lane(ship->id, lane.side, lane.lane);
    const std::string out_label = std::string(out_arrow) + "  Out: onto " + other.name;
    const std::string in_label = std::string(in_arrow) + "  In: from " + other.name;
    const std::pair<PortMode, const char*> choices[] = {
        {PortMode::Out, out_label.c_str()}, {PortMode::In, in_label.c_str()}, {PortMode::Off, "Closed"}};
    for (const auto& [m, label] : choices)
        if (ImGui::Selectable(label, m == now, ImGuiSelectableFlags_DontClosePopups) && m != now) {
            fleet.set_port_lane(ship->id, lane.side, lane.lane, m);
            PlayUi(audio::Sound::UiConfirm);
        }
    ImGui::Separator();
    if (ImGui::Button(("Undock " + ship->name).c_str(), ImVec2(-FLT_MIN, 0.0f))) {
        fleet.undock_from(ship->id, other.id);
        PlayUi(audio::Sound::GameCargoLaunch);
        ImGui::CloseCurrentPopup();
    } else if (ImGui::IsItemHovered()) {
        g_lane.would_leave = fleet.undocking_with(ship->id, other.id);
    }
    ImGui::SetItemTooltip("Undocks %s from %s, taking along every ship docked on through it: what's on the "
                          "lanes between them goes back to each one's bridge",
                          ship->name.c_str(), other.name.c_str());
    ImGui::EndPopup();
}

namespace {

// The inspector window's settings column (HasSettings): for the bridge,
// docking (see DrawDocking), and its item requests; for a machine, the
// recipe picker; for a collector, what it gathers (for both, whether they run
// only on request); for a sorter or an unloader, the filter
// picker.
void DrawSettings(Fleet& fleet, FleetShip& shown, const Building& b) {
    Ship& ship = shown.ship;
    if (dynamic_cast<const Bridge*>(&b)) {
        DrawDocking(fleet, shown);
        DrawRequests(ship.get_bridge(), shown.id);
        return;
    }
    ImGui::SeparatorText("Settings");
    // Each change is an action to undo: noted before it's made.
    BuildHistory& history = History(shown.id);
    const auto touch = [&] {
        history.touch(ship, *g_build.inspected);
        return true;
    };
    // Whatever is picked below is what new ones of its kind start with.
    const auto remember = [&] {
        if (const Building* changed = ship.building_at(*g_build.inspected))
            if (const std::optional<BuildingSettings> settings = SettingsOf(*changed))
                RememberSettings(*settings);
    };
    if (const auto* machine = dynamic_cast<const Machine*>(&b)) {
        const Progress& progress = ship.get_bridge().get_progress();
        const Recipe* current = machine->get_recipe();
        ImGui::TextColored(theme::kTextDim, "Recipe");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (BeginIconCombo("##recipe", current ? RecipeIcon(*current) : Icon{},
                           current ? recipe_name(*current) : "Pick a recipe")) {
            BeginComboSearch();
            if (ComboSearchShows("None")) {
                if (ComboSearchOption(Icon{}, current == nullptr) && touch() && ship.set_recipe(*g_build.inspected, nullptr))
                    remember();
                ImGui::SetItemTooltip("None");
            }
            const std::vector<const Recipe*> recipes = machine_recipes(*machine->item_kind());
            for (std::size_t i = 0; i < recipes.size(); ++i) {
                const Recipe* r = recipes[i];
                if (!ComboSearchShows(recipe_name(*r)))
                    continue;
                ImGui::PushID(static_cast<int>(i));
                const std::string hint = LockedHint(progress, *r);
                ImGui::BeginDisabled(!hint.empty());
                if (ComboSearchOption(RecipeIcon(*r), r == current) && r != current && touch() &&
                    ship.set_recipe(*g_build.inspected, r))
                    remember();
                ImGui::EndDisabled();
                RecipeTooltip(*r, nullptr, hint.empty() ? nullptr : hint.c_str());
                ImGui::PopID();
            }
            EndComboSearch();
            ImGui::EndCombo();
        }
        ImGui::TextColored(theme::kTextDim, "Changing it returns everything it holds to the bridge.");
        ImGui::Spacing();
    }
    if (const auto* collector = dynamic_cast<const Collector*>(&b)) {
        const ItemKind current = collector->get_target();
        ImGui::TextColored(theme::kTextDim, "Gathers");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (BeginIconCombo("##target", ItemIcon(current), item_name(current))) {
            BeginComboSearch();
            for (const ItemKind kind : collector->get_spec().targets) {
                if (!ComboSearchShows(item_name(kind)))
                    continue;
                ImGui::PushID(static_cast<int>(kind));
                if (ComboSearchOption(ItemIcon(kind), kind == current) && kind != current && touch() &&
                    ship.set_collector_target(*g_build.inspected, kind))
                    remember();
                ImGui::SetItemTooltip("%s", item_name(kind));
                ImGui::PopID();
            }
            EndComboSearch();
            ImGui::EndCombo();
        }
        ImGui::Spacing();
    }
    DrawOnRequest(ship, history, b);
    if (const std::optional<BuildingSettings> settings = SettingsOf(b); settings && settings->has_filter) {
        const std::optional<ItemKind> current = settings->filter;
        ImGui::TextColored(theme::kTextDim, "Filter");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (BeginIconCombo("##filter", current ? ItemIcon(*current) : Icon{},
                           current ? item_name(*current) : "Pick a filter")) {
            BeginComboSearch();
            if (ComboSearchShows("None")) {
                if (ComboSearchOption(Icon{}, !current) && touch() && ship.set_filter(*g_build.inspected, std::nullopt))
                    remember();
                ImGui::SetItemTooltip("None");
            }
            if (const std::optional<ItemKind> picked = ComboSearchItemOptions(current))
                if (touch() && ship.set_filter(*g_build.inspected, *picked))
                    remember();
            EndComboSearch();
            ImGui::EndCombo();
        }
    }
    if (dynamic_cast<const Unloader*>(&b) && !ship.unload_source(*g_build.inspected))
        ImGui::TextColored(theme::kWarnText, "Nothing to unload: put the bridge or a cargo hold behind it");
}

// The top of the inspector window: a sunk strip with an amber stripe down
// its left edge, the building's picture, and beside it its name and which
// way it faces.
void DrawInspectorHeader(const Building& b) {
    const std::optional<ItemKind> kind = b.item_kind();
    const float fh = ImGui::GetFrameHeight();
    const float pad = ImGui::GetStyle().WindowPadding.y;
    const float stripe = std::max(3.0f, fh * 0.15f);
    const float picture = fh * 2.6f;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    // The strip goes behind what's on it, whose height it takes: draw that
    // first, on top, then the strip under it.
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->ChannelsSplit(2);
    draw->ChannelsSetCurrent(1);
    const ImVec2 picture_min(min.x + stripe + pad, min.y + pad);
    ImGui::SetCursorScreenPos(picture_min);
    ImGui::Dummy(ImVec2(picture, picture));
    DrawIcon(draw, BuildingIcon(b), picture_min, ImVec2(picture_min.x + picture, picture_min.y + picture));
    ImGui::SameLine(0.0f, pad);
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, theme::kFontTitle);
    ImGui::TextUnformatted(kind ? item_name(*kind) : "Bridge");
    ImGui::PopFont();
    if (kind) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Look up"))
            OpenEncyclopedia(*kind);
        ImGui::SetItemTooltip("Its entry in the encyclopedia: what it does, what it costs, what it's used in");
    }
    if (b.rotatable())
        ImGui::TextColored(theme::kTextDim, "Facing %s", DirectionName(b.facing()));
    ImGui::EndGroup();
    const ImVec2 max(min.x + width, std::max(picture_min.y + picture, ImGui::GetItemRectMax().y) + pad);
    draw->ChannelsSetCurrent(0);
    draw->AddRectFilled(min, max, theme::U32(theme::kInset));
    draw->AddRect(min, max, theme::U32(theme::kBevelDark));
    draw->AddRectFilled(min, ImVec2(min.x + stripe, max.y), theme::U32(theme::kAccent));
    draw->ChannelsMerge();
    ImGui::SetCursorScreenPos(min);
    ImGui::Dummy(ImVec2(width, max.y - min.y));
}

}  // namespace

void DrawInspectorWindow(World& world, FleetShip& shown_group) {
    Fleet& fleet = world.get_fleet();
    // The ship it's on: the one shown, or one docked with it.
    FleetShip* on = fleet.find(g_build.inspected_ship);
    if (!on) {
        g_build.inspected.reset();
        return;
    }
    FleetShip& shown_ship = *on;
    (void)shown_group;
    Ship& ship = shown_ship.ship;
    const Building* b = InspectedBuilding(ship, shown_ship.id);
    if (!b)
        return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float fh = ImGui::GetFrameHeight();
    // In the middle of the screen the first time it opens; after that, where
    // it was last moved to and at the size it was last resized to (ImGui
    // keeps both, in imgui.ini too), up to most of the screen; what doesn't
    // fit scrolls.
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fh * 32.0f, fh * 20.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(fh * 22.0f, fh * 8.0f),
                                        ImVec2(viewport->WorkSize.x * 0.9f, viewport->WorkSize.y * 0.8f));
    bool open = true;
    const bool shown = ImGui::Begin("Inspect###inspector", &open, ImGuiWindowFlags_NoCollapse);
    if (!open) {
        g_build.inspected.reset();
        g_build.inspected_building = nullptr;
    }
    if (!shown || !open) {
        ImGui::End();
        return;
    }
    ImGui::PushTextWrapPos(0.0f);
    DrawInspectorHeader(*b);
    // What it's doing on the left and what can be set on the right, or just
    // what it's doing, across the window, when nothing can be.
    if (HasSettings(*b) &&
        ImGui::BeginTable("##inspector", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        ImGui::SeparatorText("Status");
        BuildingDetails(*b, false);
        ImGui::TableNextColumn();
        DrawSettings(fleet, shown_ship, *b);
        ImGui::EndTable();
    } else {
        ImGui::SeparatorText("Status");
        BuildingDetails(*b, false);
    }
    // A bridge: its ship's freight route, across the window.
    if (dynamic_cast<const Bridge*>(b))
        DrawRouteEditor(world, shown_ship);
    ImGui::PopTextWrapPos();
    ImGui::End();
}

namespace {

// The icons of `kinds`, in a flow, each with its name as a tooltip.
void ItemIcons(const std::vector<ItemKind>& kinds) {
    const float icon = ImGui::GetFrameHeight() * 1.4f;
    IconFlow flow;
    flow.Start(icon);
    for (const ItemKind kind : kinds) {
        flow.Next();
        ImGui::PushID(static_cast<int>(kind));
        if (IconButton("##item", ItemIcon(kind), icon, false))
            OpenEncyclopedia(kind);
        ImGui::SetItemTooltip("%s\nClick to look it up", item_name(kind));
        ImGui::PopID();
    }
}

// The quota line the "Pick goods" window is for.
int g_pick_goods_line = -1;

// The "Pick goods" window (opened by the button beside a quota): what the
// line's quotas could ask for (left to pick their own, or one good the
// line takes that can be made). Picking remakes its quota now if nothing
// has been delivered toward it, otherwise the next.
void DrawPickGoods(Progress& progress) {
    const int line = g_pick_goods_line;
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 26.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Pick goods", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    if (line < 0 || line >= quota_line_count()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25.0f);
    const QuotaLine& info = quota_lines()[static_cast<std::size_t>(line)];
    ImGui::Text("What the %s quotas ask for", info.name);
    const std::optional<std::size_t> now = progress.quota_current(line);
    ImGui::TextColored(theme::kTextDim, "%s",
                       now && progress.delivered_total(*now) > 0
                           ? "Something is delivered toward the quota now, so it stays as it is: the next quota "
                             "asks for what you pick."
                           : "The quota now changes at once to what you pick.");
    const std::optional<ItemKind> chosen = progress.chosen_goods(line);
    bool picked = false;
    ImGui::Spacing();
    if (ImGui::RadioButton("Let them pick", !chosen)) {
        picked = progress.choose_goods(line, std::nullopt);
    }
    ImGui::SameLine();
    ImGui::TextColored(theme::kTextDim, "(the most advanced good the map has plenty of)");
    for (const ItemKind kind : progress.goods_options(line)) {
        ImGui::PushID(static_cast<int>(kind));
        if (ImGui::RadioButton(item_name(kind), chosen == kind))
            picked = progress.choose_goods(line, kind);
        if (progress.short_on_map(kind)) {
            ImGui::SameLine();
            ImGui::TextColored(theme::kWarnText, "(the map is running out of what it takes)");
        }
        ImGui::PopID();
    }
    if (picked)
        PlayUi(audio::Sound::UiPanelOpen);
    ImGui::Spacing();
    if (ImGui::Button("Done") || ShortcutPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
}

// The goods of delivery `d`: a bar for each, how many are in of how many,
// when it's open; otherwise their icons, and the techs it waits on.
void DeliveryGoods(const Progress& progress, std::size_t d) {
    const Delivery& delivery = progress.delivery(d);
    if (!progress.open(d)) {
        std::vector<ItemKind> kinds;
        for (const ItemStack& s : delivery.wants)
            kinds.push_back(s.kind);
        ItemIcons(kinds);
        std::vector<std::size_t> techs;  // each once
        for (const ItemStack& s : delivery.wants)
            if (const std::optional<std::size_t> t = tech_unlocking(s.kind);
                t && !progress.bought(*t) && std::find(techs.begin(), techs.end(), *t) == techs.end())
                techs.push_back(*t);
        for (const std::size_t t : techs)
            ImGui::TextColored(theme::kWarnText, "Waiting on the tech %s (Shop)", all_techs()[t].name);
        return;
    }
    for (const ItemStack& s : delivery.wants) {
        const int have = progress.delivered(d, s.kind);
        const std::string overlay = std::to_string(have) + " / " + std::to_string(s.count);
        ImGui::AlignTextToFramePadding();
        IconImage(ItemIcon(s.kind), ImGui::GetFrameHeight());
        ImGui::SetItemTooltip("%s", item_name(s.kind));
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::ProgressBar(static_cast<float>(have) / static_cast<float>(s.count), ImVec2(-1.0f, 0.0f),
                           overlay.c_str());
    }
}

// The war effort's deliveries, all taken at home: the act under way and
// its requisitions (open, or waiting on a tech), then each quota line's
// quota now; the points to spend, and the Shop.
void DrawDeliveries(World& world, const FleetShip& current) {
    Progress& progress = world.get_fleet().get_progress();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(theme::kTextDim, "%zu deliver%s made", progress.done_count(),
                       progress.done_count() == 1 ? "y" : "ies");
    ImGui::Text("%d %s to spend", progress.points(), kPointsName);
    ImGui::SameLine();
    if (ImGui::SmallButton("Shop")) {
        g_fleet.show_shop = true;
        PlayUi(audio::Sound::UiPanelOpen);
    }
    // Where they're taken.
    const StarMap& map = world.get_map();
    const char* home = map.at(kHomeSector).name.c_str();
    if (current.sector != kHomeSector)
        ImGui::TextColored(theme::kTextDim, "Every delivery is taken at %s: bring the goods there (see the map, %s)",
                           home, KeyName(Action::StarMap));
    else if (!current.ship.has_building(ItemKind::Provider))
        ImGui::TextColored(theme::kWarnText, "Belt the goods into a provider on this ship to deliver them");
    if (progress.open_deliveries().empty())
        ImGui::TextColored(theme::kWarnText, "No delivery can be made yet: buy a tech in the Shop");

    // The act under way, and its requisitions: the open ones first.
    const int act = progress.act();
    if (act < war_act_count()) {
        const std::string heading = "Act " + std::to_string(act + 1) + " of " + std::to_string(war_act_count()) +
                                    ": " + war_acts()[static_cast<std::size_t>(act)].name;
        ImGui::SeparatorText(heading.c_str());
        std::vector<std::size_t> reqs;
        for (const std::size_t d : progress.act_requisitions(act))
            if (progress.open(d))
                reqs.push_back(d);
        for (const std::size_t d : progress.act_requisitions(act))
            if (!progress.done(d) && !progress.open(d))
                reqs.push_back(d);
        int made = 0;
        for (const std::size_t d : progress.act_requisitions(act))
            made += progress.done(d) ? 1 : 0;
        if (made > 0)
            ImGui::TextColored(theme::kTextDim, "%d of %zu requisitions made", made,
                               progress.act_requisitions(act).size());
        for (const std::size_t d : reqs) {
            const Delivery& delivery = progress.delivery(d);
            ImGui::PushID(static_cast<int>(d));
            const bool open = progress.open(d);
            ImGui::TextColored(open ? theme::kText : theme::kTextDim, "%s", delivery.name.c_str());
            ImGui::TextColored(open ? theme::kGood : theme::kTextDim, "+%d %s", delivery.points, kPointsShort);
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "%s", delivery.brief());
            DeliveryGoods(progress, d);
            ImGui::PopID();
        }
    } else {
        ImGui::SeparatorText("Every act is done");
        ImGui::TextColored(theme::kTextDim, "The war goes on through the quotas.");
    }

    // The quotas, line by line.
    ImGui::SeparatorText("Standing quotas");
    for (int line = 0; line < quota_line_count(); ++line) {
        const QuotaLine& info = quota_lines()[static_cast<std::size_t>(line)];
        ImGui::PushID(1'000'000 + line);
        const std::optional<std::size_t> now = progress.quota_current(line);
        if (!progress.line_open(line) || !now) {
            ImGui::TextColored(theme::kTextDim, "%s: opens once act %d (%s) is done", info.name, info.opens_after + 1,
                               war_acts()[static_cast<std::size_t>(info.opens_after)].name);
            ImGui::PopID();
            continue;
        }
        const std::size_t d = *now;
        const Delivery& delivery = progress.delivery(d);
        ImGui::Separator();
        ImGui::Text("%s", delivery.name.c_str());
        ImGui::TextColored(theme::kGood, "+%d %s", delivery.points, kPointsShort);
        ImGui::SetItemTooltip("%s.\nThe %s keeps asking: another quota after each one, bigger the more\n"
                              "%s you've earned (up to %d %s a quota).",
                              info.blurb, info.name, kPointsName, kQuotaMaxPoints, kPointsShort);
        ImGui::SameLine();
        ImGui::TextColored(theme::kTextDim, "%s", info.blurb);
        DeliveryGoods(progress, d);
        if (!progress.map_can_fill(d))
            ImGui::TextColored(theme::kWarnText, "The map hasn't the ore left to fill this quota: pick other goods?");
        else
            for (const ItemStack& s : delivery.wants)
                if (progress.short_on_map(s.kind) && progress.delivered(d, s.kind) < s.count)
                    ImGui::TextColored(theme::kWarnText, "The map is running out of what %s takes",
                                       item_name(s.kind));
        // What the next quota will want, so a line can be ready for it.
        std::vector<ItemKind> kinds;
        for (const ItemStack& s : delivery.wants)
            kinds.push_back(s.kind);
        const std::vector<ItemKind> next = progress.next_goods(line);
        std::string names;
        for (const ItemKind k : next)
            names += (names.empty() ? "" : ", ") + std::string(item_name(k));
        const bool same = next == kinds;
        ImGui::TextColored(same ? theme::kTextDim : theme::kWarnText, "Next quota: %s%s", names.c_str(),
                           same ? "" : " (new goods)");
        if (ImGui::SmallButton("Pick goods...")) {
            g_pick_goods_line = line;
            ImGui::OpenPopup("Pick goods");
        }
        ImGui::SetItemTooltip("Pick what the %s quotas ask for, of the goods it takes that you can make;\n"
                              "or let them pick the most advanced one the map has plenty of.",
                              info.name);
        if (const std::optional<ItemKind> chosen = progress.chosen_goods(line)) {
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "(%s, picked)", item_name(*chosen));
        }
        DrawPickGoods(progress);
        ImGui::PopID();
    }
    ImGui::PopTextWrapPos();
}

// What delivery `d` has in of what it wants, over all its goods.
std::pair<int, int> DeliveredTotal(const Progress& progress, std::size_t d) {
    int have = 0;
    int need = 0;
    for (const ItemStack& s : progress.delivery(d).wants) {
        have += std::min(progress.delivered(d, s.kind), s.count);
        need += s.count;
    }
    return {have, need};
}

}  // namespace

void DrawWarEffortWindow(World& world, const FleetShip& current) {
    FleetUiState& f = g_fleet;
    if (!f.show_war_effort)
        return;
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetNextWindowSize(ImVec2(fh * 20.0f, fh * 26.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("War effort", &f.show_war_effort, ImGuiWindowFlags_NoCollapse))
        DrawDeliveries(world, current);
    ImGui::End();
}

void DrawWarTracker(World& world, ImVec2 min) {
    Progress& progress = world.get_fleet().get_progress();
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetCursorScreenPos(min);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::Rgb(31, 35, 40, 235));
    ImGui::BeginChild("##war_tracker", ImVec2(fh * 12.0f, 0.0f),
                      ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    const int act = progress.act();
    const std::string heading =
        act < war_act_count()
            ? "Act " + std::to_string(act + 1) + ": " + war_acts()[static_cast<std::size_t>(act)].name + "###tracker"
            : std::string("War effort###tracker");
    if (theme::CollapsingSection(heading.c_str())) {
        ImGui::PushTextWrapPos(0.0f);
        if (progress.open_deliveries().empty())
            ImGui::TextColored(theme::kWarnText, "No delivery can be made yet: buy a tech in the Shop");
        // The act's open requisitions, with their goods.
        if (act < war_act_count())
            for (const std::size_t d : progress.act_requisitions(act)) {
                if (!progress.open(d))
                    continue;
                const Delivery& delivery = progress.delivery(d);
                ImGui::PushID(static_cast<int>(d));
                ImGui::TextUnformatted(delivery.name.c_str());
                ImGui::SameLine();
                ImGui::TextColored(theme::kGood, "+%d %s", delivery.points, kPointsShort);
                DeliveryGoods(progress, d);
                ImGui::PopID();
            }
        // A line per open quota: how much of it is in.
        for (int line = 0; line < quota_line_count(); ++line) {
            const std::optional<std::size_t> now = progress.quota_current(line);
            if (!progress.line_open(line) || !now)
                continue;
            const Delivery& delivery = progress.delivery(*now);
            const auto [have, need] = DeliveredTotal(progress, *now);
            ImGui::PushID(1'000'000 + line);
            ImGui::TextColored(theme::kTextDim, "%s", delivery.name.c_str());
            const std::string amount = Fraction(have, need);
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(amount.c_str()).x);
            ImGui::TextColored(have >= need ? theme::kGood : theme::kText, "%s", amount.c_str());
            if (ImGui::BeginItemTooltip()) {
                ImGui::Text("%s: +%d %s", delivery.name.c_str(), delivery.points, kPointsShort);
                for (const ItemStack& s : delivery.wants)
                    AmountLine(ItemIcon(s.kind), Fraction(progress.delivered(*now, s.kind), s.count), theme::kText,
                               true);
                ImGui::EndTooltip();
            }
            ImGui::PopID();
        }
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        const std::string open = std::string("War effort (") + KeyName(Action::WarEffort) + ")";
        if (ImGui::Button(open.c_str(), ImVec2(-FLT_MIN, 0.0f))) {
            g_fleet.show_war_effort = !g_fleet.show_war_effort;
            PlayUi(g_fleet.show_war_effort ? audio::Sound::UiPanelOpen : audio::Sound::UiPanelClose);
        }
        ImGui::SetItemTooltip("Every delivery, the standing quotas, and picking what they ask for");
    }
    ImGui::EndChild();
}

void DrawShopWindow(World& world) {
    FleetUiState& f = g_fleet;
    if (!f.show_shop)
        return;
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetNextWindowSize(ImVec2(fh * 22.0f, fh * 24.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Shop", &f.show_shop, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    Progress& progress = world.get_fleet().get_progress();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::Text("%d %s to spend", progress.points(), kPointsName);
    ImGui::TextColored(theme::kTextDim,
                       "Deliveries earn %s. Each tech unlocks new recipes; research can be bought again and again.",
                       kPointsName);
    // Levelled research first: what's left to buy once the techs are owned.
    ImGui::SeparatorText("Research (levels)");
    for (int i = 0; i < kResearchCount; ++i) {
        const auto r = static_cast<Research>(i);
        const ResearchLine& line = research_line(r);
        const int level = progress.research_level(r);
        ImGui::PushID(1000 + i);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(line.name);
        ImGui::SameLine();
        ImGui::TextColored(level > 0 ? theme::kGood : theme::kTextDim, "Level %d (+%d%%)", level,
                           progress.research_bonus(r));
        ImGui::SameLine();
        if (level >= kResearchMaxLevel) {
            ImGui::TextColored(theme::kGood, "Done");
        } else {
            ImGui::BeginDisabled(!progress.can_research(r));
            const std::string buy = "Level " + std::to_string(level + 1) + ": " +
                                    std::to_string(progress.next_research_cost(r)) + " " + kPointsShort;
            if (theme::PrimaryButton(buy.c_str())) {
                progress.research(r);
                PlayUi(audio::Sound::UiConfirm);
            }
            ImGui::EndDisabled();
        }
        ImGui::TextColored(theme::kTextDim, "%s: +%d%% a level", line.blurb, kResearchStepPercent);
        if (!progress.bought(tech_index(line.after)))
            ImGui::TextColored(theme::kWarnText, "Needs %s first", line.after);
        ImGui::Spacing();
        ImGui::PopID();
    }
    // Tier by tier, so the choices open at each step sit together.
    const std::vector<Tech>& techs = all_techs();
    int deepest = 1;
    for (std::size_t t = 0; t < techs.size(); ++t)
        deepest = std::max(deepest, tech_tier(t));
    for (int tier = 1; tier <= deepest; ++tier) {
        ImGui::SeparatorText(("Tier " + std::to_string(tier)).c_str());
        for (std::size_t t = 0; t < techs.size(); ++t) {
            if (tech_tier(t) != tier)
                continue;
            const Tech& tech = techs[t];
            ImGui::PushID(static_cast<int>(t));
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(progress.bought(t) ? theme::kTextDim : theme::kText, "T%zu: %s", t + 1, tech.name);
            ImGui::SameLine();
            if (ImGui::SmallButton("?"))
                OpenEncyclopediaTech(t);
            ImGui::SetItemTooltip("Look it up in the encyclopedia: what it leads to, and what it unlocks");
            ImGui::SameLine();
            if (progress.bought(t)) {
                ImGui::TextColored(theme::kGood, "Owned");
            } else {
                ImGui::BeginDisabled(!progress.can_buy(t));
                const std::string buy = "Buy: " + std::to_string(tech.cost) + " " + kPointsShort;
                if (theme::PrimaryButton(buy.c_str())) {
                    progress.buy(t);
                    PlayUi(audio::Sound::UiConfirm);
                }
                ImGui::EndDisabled();
            }
            ImGui::TextColored(theme::kTextDim, "%s", tech.blurb);
            if (!progress.bought(t)) {
                if (!progress.for_sale(t)) {
                    std::string needs;
                    for (const std::size_t p : tech_prerequisites(t))
                        if (!progress.bought(p))
                            needs += (needs.empty() ? "" : ", ") + std::string(techs[p].name);
                    ImGui::TextColored(theme::kWarnText, "Needs %s first", needs.c_str());
                } else if (!progress.can_buy(t)) {
                    ImGui::TextColored(theme::kTextDim, "%d more %s needed", tech.cost - progress.points(),
                                       kPointsName);
                }
            }
            if (!tech.unlocks.empty())
                ItemIcons(tech.unlocks);
            for (const ShipLayout& layout : all_layouts())
                if (layout.tech == t)
                    ImGui::TextColored(theme::kTextDim, "Unlocks the %s", layout.name);
            // The deliveries waiting on it: a reason to pick it.
            std::string opens;
            for (const std::size_t d : progress.deliveries_opened_by(t))
                opens += (opens.empty() ? "" : ", ") + progress.delivery(d).name;
            if (!opens.empty() && !progress.bought(t))
                ImGui::TextColored(theme::kGood, "Deliveries needing it: %s", opens.c_str());
            ImGui::Spacing();
            ImGui::PopID();
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

}  // namespace ui
