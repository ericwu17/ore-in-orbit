// ui_panels.cpp — the game screen's side panels: the build palette (left)
// and the craft panel (right), with the deliveries and hand-crafting; and the
// inspector window (see ui_internal.h).
#include "ui/ui_internal.h"

#include <algorithm>
#include <cstdio>

namespace ui {

namespace {

void RecipeDetails(const Recipe& recipe, const Inventory* inv);

// Copying and pasting, in the left panel: what's on the clipboard, the
// tools, and while pasting, what the blueprint costs.
void DrawBlueprintSection(const Ship& ship) {
    if (!theme::CollapsingSection("Blueprints"))
        return;
    BlueprintUiState& bp = g_blueprints;
    if (bp.clipboard)
        ImGui::Text("Clipboard: %s", BlueprintSummary(*bp.clipboard).c_str());
    else
        ImGui::TextColored(theme::kTextDim, "Clipboard empty");

    const float third = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.0f) / 3.0f;
    if (theme::SegmentedButton("Copy", bp.tool == Tool::Copy, ImVec2(third, 0.0f))) {
        if (bp.tool == Tool::Copy) {
            LeaveBlueprintTool();
        } else {
            LeaveBlueprintTool();
            bp.tool = Tool::Copy;
        }
    }
    ImGui::SetItemTooltip("Drag a box over what to copy (%s)", KeyName(Action::Copy));
    ImGui::SameLine();
    ImGui::BeginDisabled(!bp.clipboard && bp.tool != Tool::Paste);
    if (theme::SegmentedButton("Paste", bp.tool == Tool::Paste, ImVec2(third, 0.0f))) {
        if (bp.tool == Tool::Paste)
            LeaveBlueprintTool();
        else
            HoldBlueprint(*bp.clipboard);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Paste the clipboard (%s)", KeyName(Action::Paste));
    ImGui::SameLine();
    if (theme::SegmentedButton("Library", bp.show_library, ImVec2(third, 0.0f)))
        bp.show_library = !bp.show_library;
    ImGui::SetItemTooltip("Saved blueprints, import and export (%s)", KeyName(Action::Blueprints));

    if (bp.tool == Tool::Paste && bp.held) {
        ImGui::TextUnformatted(bp.held->name.empty() ? "Pasting the clipboard" : bp.held->name.c_str());
        // What it costs on bare space, marked where the bridge is short.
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
}

}  // namespace

void DrawBuildPalette(Ship& ship, float width) {
    const ImVec2 size(width, ImGui::GetContentRegionAvail().y);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    theme::DrawPlatePanel(ImGui::GetWindowDrawList(), min, ImVec2(min.x + size.x, min.y + size.y));

    ImGui::BeginChild("##build_palette", size, ImGuiChildFlags_AlwaysUseWindowPadding);
    theme::SectionHeading("Build");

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
            if (const std::optional<Port> port = port_of(kind))
                ImGui::TextColored(ship.ports_taken(*port) < ship.ports(*port) ? theme::kTextDim : theme::kBad,
                                   "%d of %d %s ports taken", ship.ports_taken(*port), ship.ports(*port),
                                   port_name(*port));
            if (key)
                ImGui::TextColored(theme::kTextDim, "Key %s", key);
            if (hand) {
                ImGui::TextColored(theme::kTextDim, "Right click: hand-craft 1 (Shift: 5)");
                RecipeDetails(*hand, &bridge.get_inventory());
            } else if (is_weapon(kind)) {
                ImGui::TextColored(theme::kTextDim, "Found on beaten enemy ships, never made");
            } else {
                ImGui::TextColored(theme::kTextDim, "Made in machines");
            }
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    if (g_build.selected) {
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

    DrawBlueprintSection(ship);

    if (theme::CollapsingSection("Cargo")) {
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
    if (const std::optional<ItemKind> w = weapon_unlocking(recipe.outputs.front().kind))
        return std::string("Unlocks once the fleet finds a ") + item_name(*w) +
               ": salvage one from a beaten enemy ship";
    const std::size_t i = *tech_unlocking(recipe.outputs.front().kind);
    return std::string("Unlocks with the tech ") + all_techs()[i].name + ", from the Shop";
}

// The corner badge on a locked recipe's icon ("T2"); empty once unlocked.
std::string LockedBadge(const Progress& progress, const Recipe& recipe) {
    if (progress.unlocked(recipe))
        return {};
    if (weapon_unlocking(recipe.outputs.front().kind))
        return "W";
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
    // Its picture, its name beside it, and its health (the inspector window
    // has its own heading with them).
    if (in_tooltip) {
        const float picture = ImGui::GetFrameHeight() * 1.6f;
        const ImVec2 picture_min = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(picture, picture));
        DrawIcon(ImGui::GetWindowDrawList(), BuildingIcon(b), picture_min,
                 ImVec2(picture_min.x + picture, picture_min.y + picture));
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (picture - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::TextUnformatted(kind ? item_name(*kind) : "Bridge");
        ImGui::TextColored(b.damaged() ? theme::kBad : theme::kTextDim, "Health %d / %d", b.get_hp(), b.max_hp());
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
        if (thruster->offline())
            ImGui::TextColored(theme::kBad, "Knocked offline: it takes no fuel until it mends");
        else if (thruster->charged())
            ImGui::TextColored(theme::kGood, "Charged: ready to jump (see the map, %s)", KeyName(Action::StarMap));
        else
            ImGui::TextColored(theme::kTextDim, "It draws fuel cells from the bridge to charge");
        ImGui::TextColored(theme::kTextDim, "Part of the ship's layout: it can't be removed");
    }
    if (const auto* weapon = dynamic_cast<const Weapon*>(&b)) {
        const WeaponSpec& spec = weapon->get_spec();
        ImGui::TextColored(theme::kTextDim, "%s", spec.blurb);
        if (spec.family == WeaponFamily::Beam)
            ImGui::TextColored(theme::kTextDim, "Each shield layer up takes %d off each hit.", kBeamShieldReduction);
        if (spec.family == WeaponFamily::Beam)
            ImGui::TextColored(theme::kTextDim, "%d damage to each building it crosses, every %.0f s", spec.damage,
                               static_cast<double>(spec.charge) / static_cast<double>(kTicksPerSecond));
        else
            ImGui::TextColored(theme::kTextDim, "%d x %d damage, every %.0f s", spec.shots, spec.damage,
                               static_cast<double>(spec.charge) / static_cast<double>(kTicksPerSecond));
        AmountLine(ItemIcon(ItemKind::FuelCell), Fraction(weapon->get_fuel(), kWeaponFuelCapacity),
                   weapon->get_fuel() > 0 ? theme::kText : theme::kBad, in_tooltip, " power");
        AmountLine(ItemIcon(spec.ammo), Fraction(weapon->get_ammo(), kWeaponAmmoCapacity),
                   weapon->get_ammo() > 0 ? theme::kText : theme::kBad, in_tooltip, " ammo");
        const std::string charge = std::to_string(static_cast<int>(weapon->charge_fraction() * 100.0f)) + "% charged";
        ImGui::ProgressBar(weapon->charge_fraction(), ImVec2(bar_w, 0.0f), charge.c_str());
        if (weapon->get_stun() > 0)
            ImGui::TextColored(theme::kBad, "Stunned by an ion hit: %d s", static_cast<int>((weapon->get_stun() + kTicksPerSecond - 1) / kTicksPerSecond));
        else if (weapon->get_fuel() == 0)
            ImGui::TextColored(theme::kBad, "No power: belt fuel cells into it");
        else if (weapon->get_ammo() == 0)
            ImGui::TextColored(theme::kBad, "No ammunition: belt %s into it", item_name(spec.ammo));
        else
            ImGui::TextColored(theme::kTextDim, "Each volley burns a fuel cell and a round. It charges and fires "
                                                "while an enemy ship is in the sector.");
    }
    if (const auto* shield = dynamic_cast<const ShieldProjector*>(&b)) {
        ImGui::TextColored(theme::kTextDim,
                           "One shield layer round the ship: it stops a laser shot or flak pellet, then "
                           "recharges in %.1f s, in turn with the ship's other projectors. Missiles go through.",
                           static_cast<double>(kShieldRecharge) / static_cast<double>(kTicksPerSecond));
        if (shield->get_stun() > 0)
            ImGui::TextColored(theme::kBad, "Stunned by an ion hit: %d s", static_cast<int>((shield->get_stun() + kTicksPerSecond - 1) / kTicksPerSecond));
        else if (shield->up())
            ImGui::TextColored(theme::kGood, "Layer up");
        else
            ImGui::TextColored(theme::kWarnText, "Down: %d%% recharged",
                               static_cast<int>(100 * (kShieldRecharge - shield->get_recharge()) / kShieldRecharge));
    }
    if (const auto* hold = dynamic_cast<const CargoHold*>(&b)) {
        ImGui::Text("Stored: %d / %d", hold->get_stored().total(), kCargoCapacity);
        for (const ItemStack& s : hold->get_stored().stacks())
            AmountLine(ItemIcon(s.kind), std::to_string(s.count), theme::kText, in_tooltip);
    }
    if (dynamic_cast<const Provider*>(&b)) {
        ImGui::TextColored(theme::kTextDim,
                           "Belt items into it: it passes them straight on to requesters on any ship in "
                           "this sector, this one included, or to a delivery taken here, up to %d a second",
                           static_cast<int>(kTicksPerSecond / kLinkTicks));
        ImGui::TextColored(theme::kTextDim,
                           "It holds nothing, so it only takes what a requester here is ready for or a "
                           "delivery here still wants; the rest waits on the belts");
    }
    if (const auto* requester = dynamic_cast<const Requester*>(&b)) {
        const std::optional<ItemKind> filter = requester->get_filter();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Filter:");
        ImGui::SameLine();
        AmountLine(filter ? ItemIcon(*filter) : Icon{}, filter ? item_name(*filter) : "none", theme::kText, false);
        if (filter)
            ImGui::TextColored(theme::kTextDim,
                               "Pulls %s from providers on any ship in this sector, up to %d a second, "
                               "and puts it out to its neighbors",
                               item_name(*filter), static_cast<int>(kTicksPerSecond / kLinkTicks));
        else
            ImGui::TextColored(theme::kWarnText, "No filter: pick the item it pulls from providers");
        ImGui::Text("Waiting to go out: %d / %d", requester->get_buffer().total(), kRequesterBuffer);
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
// with its count to change and how many are on their way (from suppliers,
// or sent), and a picker to ask for another.
void DrawRequests(Bridge& bridge, const Fleet& fleet, int ship_id) {
    ImGui::SeparatorText("Requests");
    ImGui::TextColored(theme::kTextDim,
                       "How many of each item to keep in the bridge. Machines and collectors set to run only on "
                       "request stop once it has them, and supplier ships in this sector send what's missing.");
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
        if (const int incoming = fleet.in_flight_to(ship_id, r.kind); incoming > 0) {
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "+%s incoming", ShortCount(incoming).c_str());
            ImGui::SetItemTooltip("%d %s on their way in cargo pods", incoming, item_name(r.kind));
        }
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

// The bridge's supplier setting (FleetShip::provides), in its inspector:
// whether this ship sends other ships in its sector what their bridges
// request, and whether it's short of cargo pods to. Players know it as
// supplying, not providing, so it isn't mistaken for the Provider building.
void DrawSupplier(Fleet& fleet, const FleetShip& shown) {
    ImGui::SeparatorText("Supplier");
    bool provides = shown.provides;
    if (SoundCheckbox("Supply ships in this sector", &provides))
        fleet.set_provides(shown.id, provides);
    ImGui::SetItemTooltip("Send other ships in this sector what their bridges request, from what this\n"
                          "bridge holds beyond its own requests, in cargo pods (%d items a pod)",
                          kPodCapacity);
    if (shown.provides && fleet.short_of_pods(shown.id))
        ImGui::TextColored(theme::kWarnText, "Short of cargo pods: requests here are waiting");
}

// The inspector window's settings column (HasSettings): for the bridge,
// whether its ship is a supplier and its item requests; for a machine, the
// recipe picker; for a collector, what it gathers (for both, whether they run
// only on request); for a sorter, an unloader or a requester, the filter
// picker.
void DrawSettings(Fleet& fleet, FleetShip& shown, const Building& b) {
    Ship& ship = shown.ship;
    if (dynamic_cast<const Bridge*>(&b)) {
        DrawSupplier(fleet, shown);
        DrawRequests(ship.get_bridge(), fleet, shown.id);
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
// its left edge, the building's picture, and beside it its name, its health
// and which way it faces.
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
    const std::string health = "Health " + Fraction(b.get_hp(), b.max_hp());
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, b.damaged() ? theme::kBad : theme::kGood);
    ImGui::ProgressBar(static_cast<float>(b.get_hp()) / static_cast<float>(std::max(1, b.max_hp())),
                       ImVec2(min.x + width - pad - ImGui::GetCursorScreenPos().x, 0.0f), health.c_str());
    ImGui::PopStyleColor();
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

void DrawInspectorWindow(Fleet& fleet, FleetShip& shown_ship) {
    Ship& ship = shown_ship.ship;
    const Building* b = InspectedBuilding(ship);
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

// The endless chain whose standing order the "Change goods" window is for.
int g_change_goods_chain = -1;

// The "Change goods" window (opened by the button beside standing order
// `d`): each order it could become, its goods and pay, and how much of
// what's delivered toward it would be kept; picking one swaps it. True if
// it did.
bool DrawChangeGoods(Progress& progress, std::size_t d) {
    const int chain = g_change_goods_chain;
    bool changed = false;
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 26.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Change goods", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return false;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25.0f);
    const std::vector<Delivery> options = chain >= 0 ? progress.order_options(chain) : std::vector<Delivery>{};
    const Delivery& now = progress.delivery(d);
    ImGui::Text("%s now asks for:", now.name.c_str());
    for (const ItemStack& s : now.wants)
        ImGui::BulletText("%d %s (%d in)", s.count, item_name(s.kind), progress.delivered(d, s.kind));
    ImGui::TextColored(theme::kGood, "Pays %d %s", now.points, kPointsShort);
    ImGui::SeparatorText("It could ask for instead");
    const int in = progress.delivered_total(d);
    // The options scroll, rather than run off a small screen.
    const float most_height = ImGui::GetMainViewport()->Size.y * 0.55f;
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, most_height));
    ImGui::BeginChild("##options", ImVec2(ImGui::GetFontSize() * 25.0f, 0.0f), ImGuiChildFlags_AutoResizeY);
    for (std::size_t o = 0; o < options.size(); ++o) {
        ImGui::PushID(static_cast<int>(o));
        std::string goods;
        for (const ItemStack& s : options[o].wants)
            goods += (goods.empty() ? "" : " + ") + std::to_string(s.count) + " " + item_name(s.kind);
        if (ImGui::Button("Pick")) {
            changed = progress.change_order(chain, o);
            PlayUi(audio::Sound::UiPanelOpen);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        ImGui::Text("%s", goods.c_str());
        ImGui::TextColored(theme::kGood, "Pays %d %s", options[o].points, kPointsShort);
        if (in > 0) {
            const int kept = progress.kept_on_change(chain, o);
            ImGui::SameLine();
            ImGui::TextColored(kept < in ? theme::kWarnText : theme::kTextDim, "keeps %d of the %d delivered", kept, in);
        }
        for (const ItemStack& s : options[o].wants)
            if (progress.short_on_map(s.kind))
                ImGui::TextColored(theme::kWarnText, "The map is running out of what %s takes", item_name(s.kind));
        ImGui::PopID();
        if (changed)
            break;
    }
    if (options.empty())
        ImGui::TextColored(theme::kTextDim, "Nothing else it takes can be made now");
    ImGui::EndChild();
    ImGui::Spacing();
    if (ImGui::Button("Keep it as it is") || ShortcutPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
    return changed;
}

// Each sector's current request: the open ones (where each is taken, what
// it wants, how much has been delivered, and what it pays), then those
// waiting on a tech (and which); the points to spend, and the Shop.
void DrawDeliveries(World& world, const FleetShip& current) {
    Progress& progress = world.get_fleet().get_progress();
    const std::string label = "Deliveries (" + std::to_string(progress.done_count()) + " made)###deliveries";
    if (!theme::CollapsingSection(label.c_str()))
        return;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::Text("%d %s to spend", progress.points(), kPointsName);
    ImGui::SameLine();
    if (ImGui::SmallButton("Shop")) {
        g_fleet.show_shop = true;
        PlayUi(audio::Sound::UiPanelOpen);
    }
    const std::vector<std::size_t> open = progress.open_deliveries();
    if (open.empty())
        ImGui::TextColored(theme::kWarnText, "No delivery can be made yet: buy a tech in the Shop");
    std::vector<std::size_t> waiting;
    for (int chain = 0; chain < kDeliveryChains; ++chain)
        if (const std::optional<std::size_t> d = progress.chain_current(chain); d && !progress.open(*d))
            waiting.push_back(*d);
    const StarMap& map = world.get_map();
    const bool has_provider = current.ship.has_building(ItemKind::Provider);
    for (const std::size_t d : open) {
        const Delivery& delivery = progress.delivery(d);
        const int sector = map.delivery_sector(delivery);
        const bool here = sector == current.sector;
        ImGui::Separator();
        ImGui::PushID(static_cast<int>(d));
        const bool endless = delivery.standing;
        // The name on a line of its own, and what it pays under it (each
        // wrapping as a whole, so neither is squeezed beside the other).
        ImGui::Text("%s", delivery.name.c_str());
        if (endless) {
            ImGui::TextColored(theme::kGood, "+%d %s, %s standing order", delivery.points, kPointsShort,
                               chain_role(delivery.chain));
            ImGui::SetItemTooltip("The %s keeps ordering: another after each one, bigger the more %s you've earned "
                                  "(up to %d %s an order).\nEach keeps the same goods, unless a tech you buy\n"
                                  "brings better ones (then, every %dth order, it moves on to them),\n"
                                  "or the map runs short of their ore.",
                                  chain_role(delivery.chain), kPointsName, kEndlessMaxPoints, kPointsShort,
                                  kEndlessGoodsRun);
        } else {
            ImGui::TextColored(theme::kGood, "+%d %s, %s", delivery.points, kPointsShort, chain_role(delivery.chain));
        }
        const std::string see_map = std::string(" (see the map, ") + KeyName(Action::StarMap) + ")";
        ImGui::TextColored(here ? theme::kGood : theme::kTextDim, "%s %s%s", here ? "Here, in" : "To",
                           sector >= 0 ? map.at(sector).name.c_str() : "?", here ? "" : see_map.c_str());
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
        if (here && !has_provider)
            ImGui::TextColored(theme::kWarnText, "Belt the goods into a provider on this ship to deliver them");
        if (endless) {
            // Goods whose ore the map is running out of: a reason to change,
            // if there's something better to change to.
            bool better = false;
            for (const Delivery& option : progress.order_options(delivery.chain))
                better = better || std::none_of(option.wants.begin(), option.wants.end(), [&](const ItemStack& s) {
                             return progress.short_on_map(s.kind);
                         });
            const char* ask = better ? ": change goods?" : "";
            if (!progress.map_can_fill(d))
                ImGui::TextColored(theme::kWarnText, "The map hasn't the ore left to fill this order%s", ask);
            else
                for (const ItemStack& s : delivery.wants)
                    if (progress.short_on_map(s.kind) && progress.delivered(d, s.kind) < s.count)
                        ImGui::TextColored(theme::kWarnText, "The map is running out of what %s takes%s",
                                           item_name(s.kind), ask);
            // What the next order will want, so a line can be ready for it.
            if (const std::optional<std::vector<ItemKind>> next = progress.next_goods(delivery.chain)) {
                std::vector<ItemKind> now;
                for (const ItemStack& s : delivery.wants)
                    now.push_back(s.kind);
                std::string names;
                for (const ItemKind k : *next)
                    names += (names.empty() ? "" : ", ") + std::string(item_name(k));
                const bool same = *next == now;
                ImGui::TextColored(same ? theme::kTextDim : theme::kWarnText, "Next order: %s%s", names.c_str(),
                                   same ? "" : " (new goods)");
            }
            ImGui::BeginDisabled(!progress.can_change_order(delivery.chain));
            if (ImGui::SmallButton("Change goods...")) {
                g_change_goods_chain = delivery.chain;
                ImGui::OpenPopup("Change goods");
            }
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Pick other goods for this standing order, from what the %s takes\n"
                                  "that you can make now. The next orders keep them, until a tech\n"
                                  "you buy brings better goods.",
                                  chain_role(delivery.chain));
            if (DrawChangeGoods(progress, d)) {
                ImGui::PopID();
                break;  // the list changed under it
            }
        }
        ImGui::PopID();
    }
    for (const std::size_t d : waiting) {
        const Delivery& delivery = progress.delivery(d);
        const int sector = map.delivery_sector(delivery);
        ImGui::Separator();
        ImGui::PushID(static_cast<int>(d));
        ImGui::TextColored(theme::kTextDim, "%s", delivery.name.c_str());
        ImGui::TextColored(theme::kTextDim, "+%d %s, %s", delivery.points, kPointsShort, chain_role(delivery.chain));
        ImGui::TextColored(theme::kTextDim, "%s %s", sector == current.sector ? "Here, in" : "To",
                           sector >= 0 ? map.at(sector).name.c_str() : "?");
        ItemIcons([&] {
            std::vector<ItemKind> kinds;
            for (const ItemStack& s : delivery.wants)
                kinds.push_back(s.kind);
            return kinds;
        }());
        // The techs it waits on, each once.
        std::vector<std::size_t> techs;
        for (const ItemStack& s : delivery.wants)
            if (const std::optional<std::size_t> t = tech_unlocking(s.kind);
                t && !progress.bought(*t) && std::find(techs.begin(), techs.end(), *t) == techs.end())
                techs.push_back(*t);
        for (const std::size_t t : techs)
            ImGui::TextColored(theme::kWarnText, "Waiting on the tech %s (Shop)", all_techs()[t].name);
        ImGui::PopID();
    }
    ImGui::PopTextWrapPos();
}

}  // namespace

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

namespace {

}  // namespace

void DrawCraftPanel(World& world, FleetShip& current, float width) {
    Ship& ship = current.ship;
    const ImVec2 size(width, ImGui::GetContentRegionAvail().y);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    theme::DrawPlatePanel(ImGui::GetWindowDrawList(), min, ImVec2(min.x + size.x, min.y + size.y));

    ImGui::BeginChild("##craft_panel", size, ImGuiChildFlags_AlwaysUseWindowPadding);
    Bridge& bridge = ship.get_bridge();
    DrawDeliveries(world, current);
    ImGui::PushTextWrapPos(0.0f);
    DrawFleetSection(world, current);
    ImGui::PopTextWrapPos();

    const float icon = ImGui::GetFrameHeight() * 1.6f;
    const std::deque<CraftJob>& queue = bridge.craft_queue();
    if (!theme::CollapsingSection("Craft queue")) {
    } else if (queue.empty()) {
        ImGui::TextColored(theme::kTextDim, "Idle");
    } else {
        constexpr std::size_t kShown = 8;
        std::optional<std::size_t> cancel;
        IconFlow flow;
        flow.Start(icon);
        for (std::size_t i = 0; i < std::min(queue.size(), kShown); ++i) {
            const CraftJob& job = queue[i];
            flow.Next();
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 job_min = ImGui::GetCursorScreenPos();
            // The first one is being crafted: highlighted, with its progress
            // along the bottom, and only a right click cancels it.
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
        if (queue.size() > kShown)
            ImGui::TextColored(theme::kTextDim, "... and %zu more", queue.size() - kShown);
        if (cancel)
            bridge.cancel_craft(*cancel);
    }

    if (theme::CollapsingSection("Hand-craft")) {
        ImGui::TextColored(theme::kTextDim, "Click: 1   Shift-click: 5");
        ImGui::SeparatorText("Materials");
        DrawHandCraftButtons(bridge, ItemCategory::Material);
        ImGui::SeparatorText("Components");
        DrawHandCraftButtons(bridge, ItemCategory::Component);
        ImGui::SeparatorText("Buildings");
        DrawHandCraftButtons(bridge, ItemCategory::Placeable);
    }

    if (!theme::CollapsingSection("Recipe book", false)) {
        ImGui::EndChild();
        return;
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(theme::kTextDim, "Made in machines: click one on the grid to pick its recipe.");
    ImGui::PopTextWrapPos();
    const std::vector<Recipe>& recipes = all_recipes();
    for (int c = 0; c < kCraftCategoryCount; ++c) {
        const CraftCategory category = static_cast<CraftCategory>(c);
        if (!ImGui::TreeNode(craft_category_name(category)))
            continue;
        IconFlow flow;
        flow.Start(icon);
        for (std::size_t i = 0; i < recipes.size(); ++i) {
            const Recipe& r = recipes[i];
            if (r.category != category || r.hand_craftable)
                continue;
            flow.Next();
            const std::string locked = LockedBadge(bridge.get_progress(), r);
            IconTile(RecipeIcon(r), icon, {locked.empty() ? nullptr : locked.c_str()});
            if (ImGui::IsItemClicked())
                OpenEncyclopedia(r.outputs.front().kind);
            const std::string hint = LockedHint(bridge.get_progress(), r);
            RecipeTooltip(r, &bridge.get_inventory(), hint.empty() ? "Click to look it up" : hint.c_str());
        }
        ImGui::TreePop();
    }
    ImGui::EndChild();
}

}  // namespace ui
