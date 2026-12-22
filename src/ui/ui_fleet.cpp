// ui_fleet.cpp — the fleet: the fleet panel (right) with a row per ship,
// what a bridge's inspector shows of docking, the Route and Build a new ship windows,
// and the star map (see ui_internal.h).
#include "ui/ui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ui {

std::string WhereLabel(const World& world, const FleetShip& s) {
    const StarMap& map = world.get_map();
    if (!s.transit)
        return map.at(s.sector).name;
    const Tick now = world.get_tick();
    const Tick left = s.transit->arrives > now ? s.transit->arrives - now : 0;
    return "to " + map.at(s.transit->to).name + " (" +
           std::to_string((left + kTicksPerSecond - 1) / kTicksPerSecond) + " s)";
}

namespace {

// A route stop's condition, in a few words ("till 500 Iron ore aboard"),
// without its time limit.
std::string DepartLabel(const RouteStop& stop) {
    switch (stop.depart) {
    case Depart::Wait:
        return "wait " + std::to_string(stop.seconds) + " s";
    case Depart::Holds:
        return "till " + std::to_string(stop.count) + " " + (stop.item ? item_name(*stop.item) : "?") + " aboard";
    case Depart::Emptied:
        return "till " + (stop.count == 0 ? std::string("no") : "at most " + std::to_string(stop.count)) + " " +
               (stop.item ? item_name(*stop.item) : "?") + " aboard";
    case Depart::Full:
        return "till its cargo holds are full";
    case Depart::Empty:
        return "till its cargo holds are empty";
    case Depart::Idle:
        return "till nothing comes aboard or goes off for " + std::to_string(stop.seconds) + " s";
    }
    return "";
}

// The conditions' names, in Depart's order, and what each means.
constexpr const char* kDepartNames[kDepartCount] = {
    "Wait", "Until it holds", "Until it holds at most", "Until cargo full", "Until cargo empty", "Until idle for",
};
constexpr const char* kDepartTips[kDepartCount] = {
    "Leave after so many seconds here",
    "Leave once it holds at least so many of an item (in its bridge and cargo holds)",
    "Leave once it holds at most so many of an item (in its bridge and cargo holds)",
    "Leave once every cargo hold aboard is full",
    "Leave once every cargo hold aboard is empty",
    "Leave once nothing has come aboard or gone off (in its bridge and cargo holds) for so many seconds",
};

// How many fuel cells ship `ship` lacks, in its bridge, to charge every
// thruster for a jump (0: enough).
int FuelShort(const Ship& ship) {
    int room = 0;
    for (const Thruster* t : ship.thrusters())
        room += t->room();
    return std::max(0, room - ship.inventory().count(ItemKind::FuelCell));
}

// How ship `s`'s route stands, in a line.
std::string RouteStatus(const World& world, const FleetShip& s) {
    const Route& route = s.route;
    if (route.stops.empty())
        return "No route";
    if (!route.running)
        return "Route stopped (" + std::to_string(route.stops.size()) + " stops" +
               (route.next > 0 ? ", starts at stop " + std::to_string(route.next + 1) : std::string()) + ")";
    const RouteStop& stop = route.stops[static_cast<std::size_t>(
        std::clamp(route.next, 0, static_cast<int>(route.stops.size()) - 1))];
    const std::string name = world.get_map().at(stop.sector).name;
    if (s.in_transit())
        return "Route: on the way to " + name;
    if (s.sector != stop.sector) {
        const JumpResult can = world.can_jump(s.id, world.get_map().next_hop(s.sector, stop.sector).value_or(-1));
        if (can == JumpResult::NotCharged && FuelShort(s.ship) > 0)
            return "Route stuck: bound for " + name + ", but " + std::to_string(FuelShort(s.ship)) +
                   " fuel cells short of a jump. Put some in its bridge";
        return "Route: bound for " + name + (can == JumpResult::NotCharged ? ", charging thrusters" : "");
    }
    const std::optional<int> at = world.route_progress(s.id);
    const bool in_holds = stop.depart == Depart::Full || stop.depart == Depart::Empty;
    const std::string what = in_holds ? std::string("its cargo holds") : stop.item ? LowerItemName(*stop.item) : "?";
    const FleetShip* dock = stop.dock_with ? world.get_fleet().find(*stop.dock_with) : nullptr;
    if (const std::optional<RouteStall> stall = world.route_stall(s.id)) {
        if (*stall == RouteStall::CantDock)
            return "Route stuck at " + name + ": it can't dock with " + (dock ? dock->name : "?") +
                   ". Is it here, with a docking port free?";
        if (*stall == RouteStall::NoHolds)
            return "Route stuck at " + name + ": it's waiting to fill its cargo holds, but has none. Build cargo "
                   "holds on it, or change the stop";
        if (*stall == RouteStall::FieldRunOut)
            return "Route stuck at " + name + ": it has run out of " + what +
                   ", so the ship can't fill up. Move the stop, or lower its count";
        return "Route stuck at " + name + ": no change in " + what + (in_holds ? "" : " aboard") + " for " +
               std::to_string(kRouteStallTicks / kTicksPerSecond) + " s or more" +
               (stop.depart == Depart::Emptied || stop.depart == Depart::Empty ? ". Is anything here taking it off?"
                                                                               : "");
    }
    if (dock && s.route.undocked_since)
        return "Route: at " + name + ", docking with " + dock->name;
    if (stop.depart == Depart::Wait)
        return "Route: at " + name + ", leaving in " + std::to_string(at.value_or(stop.seconds)) + " s";
    // A time limit: when it leaves at the latest.
    std::string limit;
    if (stop.limit && route.arrived) {
        const Tick there = world.get_tick() - *route.arrived;
        const Tick left = std::max<Tick>(0, static_cast<Tick>(*stop.limit) * kTicksPerSecond - there);
        limit = ", or in " + std::to_string((left + kTicksPerSecond - 1) / kTicksPerSecond) + " s";
    }
    if (stop.depart == Depart::Idle)
        return "Route: at " + name + ", leaving in " + std::to_string(at.value_or(stop.seconds)) +
               " s if nothing more comes aboard or goes off" + limit;
    if (in_holds) {
        const CargoFill fill = cargo_fill(s.ship);
        return "Route: at " + name + ", " + std::to_string(fill.slots_used) + " / " + std::to_string(fill.slots) +
               " cargo slots used, " + DepartLabel(stop) + limit;
    }
    return "Route: at " + name + ", " + std::to_string(at.value_or(0)) + " " +
           (stop.item ? item_name(*stop.item) : "?") + " aboard, " + DepartLabel(stop) + limit;
}

// The color to show it in: amber if it's stuck.
ImVec4 RouteStatusColor(const World& world, const FleetShip& s) {
    if (!s.route.running)
        return theme::kTextDim;
    // Stalled at a stop, or short of the fuel to leave.
    return world.route_stall(s.id) || RouteStatus(world, s).starts_with("Route stuck") ? theme::kWarnText
                                                                                       : theme::kGood;
}

}  // namespace

void DrawFleetPanel(World& world, float width) {
    Fleet& fleet = world.get_fleet();
    FleetUiState& f = g_fleet;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 size(width, ImGui::GetContentRegionAvail().y);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    theme::DrawPlatePanel(ImGui::GetWindowDrawList(), min, ImVec2(min.x + size.x, min.y + size.y));
    ImGui::BeginChild("##fleet_panel", size, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    std::size_t groups = 0;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        groups += fleet.group(s->id).front() == s->id ? 1u : 0u;
    const std::string heading = "Fleet (" + std::to_string(fleet.get_ships().size()) + ")###fleet";
    theme::SectionHeading(heading.c_str());
    if (theme::IconButton(theme::PixelIcon::Plus, "Build a new ship...", ImVec2(-FLT_MIN, 0.0f)))
        f.show_build = true;
    TutorialAnchor({.kind = AnchorId::Kind::FleetBuildShip});
    ImGui::SetItemTooltip("Pick a layout; it takes the layout's cost from your inventory, and comes out empty,\n"
                          "docked to this ship. Or build a copy of a ship: its buildings come as ghosts to build,\n"
                          "with their settings, and its route too");
    ImGui::Spacing();

    // The rows, scrolling, over the switch-ships hint.
    const float line = ImGui::GetTextLineHeight();
    const float hint_h = groups > 1 ? line + style.ItemSpacing.y * 2.0f : 0.0f;
    ImGui::BeginChild("##fleet_list", ImVec2(0.0f, std::max(line, ImGui::GetContentRegionAvail().y - hint_h)));
    const float row_w = ImGui::GetContentRegionAvail().x;
    const float pad = style.FramePadding.x;
    const float icon_w = 16.0f * theme::IconScale() + style.ItemInnerSpacing.x;
    const float wrap = row_w - pad * 2.0f - icon_w;
    std::optional<int> show;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
        // A docked group is one row, under its leftmost ship.
        const std::vector<int> group = fleet.group(s->id);
        if (group.front() != s->id)
            continue;
        const bool shown = std::find(group.begin(), group.end(), f.current) != group.end();
        const int active = s->id;
        ImGui::PushID(s->id);
        if (f.renaming && std::find(group.begin(), group.end(), *f.renaming) != group.end()) {
            if (f.focus_rename) {
                ImGui::SetKeyboardFocusHere();
                f.focus_rename = false;
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            const bool done = ImGui::InputText("##rename", f.rename, sizeof f.rename,
                                               ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            if (done || ImGui::IsItemDeactivated()) {
                if (!Trimmed(f.rename).empty())
                    fleet.rename(*f.renaming, Trimmed(f.rename));
                f.renaming.reset();
            }
            ImGui::PopID();
            continue;
        }
        // What the row says: the names, where they are, and each route.
        std::string names;
        for (const int id : group)
            names += (names.empty() ? "" : " + ") + fleet.find(id)->name;
        // A group's row names only its oldest ship, with how many others
        // are docked (the tooltip lists them all), so it fits the row.
        std::string label = fleet.find(active)->name;
        if (group.size() > 1)
            label += " +" + std::to_string(group.size() - 1) + " docked";
        const std::string where = WhereLabel(world, *s);
        struct Status {
            std::string text;
            ImVec4 color;
        };
        std::vector<Status> statuses;
        for (const int id : group) {
            const FleetShip& member = *fleet.find(id);
            if (member.route.stops.empty())
                continue;
            statuses.push_back({(group.size() > 1 ? member.name + ": " : std::string()) + RouteStatus(world, member),
                                RouteStatusColor(world, member)});
        }
        if (statuses.empty())
            statuses.push_back({"No route", theme::kTextDim});
        // Where the player is.
        if (std::find(group.begin(), group.end(), world.get_player().ship) != group.end())
            statuses.insert(statuses.begin(),
                            {"You're aboard" + (group.size() > 1 ? " " + fleet.find(world.get_player().ship)->name
                                                                  : std::string()),
                             theme::kGhost});
        float h = pad + line * 2.0f + pad;
        for (const Status& st : statuses)
            h += ImGui::CalcTextSize(st.text.c_str(), nullptr, false, wrap).y;

        const ImVec2 row_min = ImGui::GetCursorScreenPos();
        // A card per row: the frame is drawn below, so ImGui's own colors go.
        ImGui::PushStyleColor(ImGuiCol_Header, theme::Rgb(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, theme::Rgb(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, theme::Rgb(0, 0, 0, 0));
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::Selectable("##row", shown && !g_map.shown, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(row_w, h)))
            show = active;
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            f.renaming = active;
            std::snprintf(f.rename, sizeof f.rename, "%s", fleet.find(active)->name.c_str());
            f.focus_rename = true;
        }
        const ShipLayout* layout = s->ship.get_layout();
        if (group.size() > 1)
            ImGui::SetItemTooltip("%zu ships docked together: %s\nDouble-click to rename %s", group.size(),
                                  names.c_str(), fleet.find(active)->name.c_str());
        else
            ImGui::SetItemTooltip("%s, a %s\nDouble-click to rename", s->name.c_str(), layout ? layout->name : "ship");
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 row_max(row_min.x + row_w, row_min.y + h);
        theme::DrawFrame(draw, row_min, row_max,
                         shown ? theme::Frame::CardSelected
                               : ImGui::IsItemHovered() ? theme::Frame::CardHover : theme::Frame::Card);
        theme::DrawPixelIcon(draw, ImVec2(row_min.x + pad, row_min.y + pad + (line * 2.0f - 16.0f * theme::IconScale()) * 0.5f),
                             theme::PixelIcon::Ship, theme::IconScale());
        const float tx = row_min.x + pad + icon_w;
        float y = row_min.y + pad;
        draw->AddText(ImVec2(tx, y), theme::U32(theme::kText), label.c_str());
        y += line;
        draw->AddText(ImVec2(tx, y), theme::U32(theme::kTextDim), where.c_str());
        y += line;
        for (const Status& st : statuses) {
            draw->AddText(nullptr, 0.0f, ImVec2(tx, y), theme::U32(st.color), st.text.c_str(), nullptr,
                          wrap);
            y += ImGui::CalcTextSize(st.text.c_str(), nullptr, false, wrap).y;
        }
        // The shown ship's row scrolls into view when it becomes the one
        // shown (switched to, built, or the game loaded).
        if (shown && f.list_in_view != s->id) {
            f.list_in_view = s->id;
            ImGui::SetScrollHereY(0.5f);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (groups > 1) {
        ImGui::Spacing();
        theme::KeyCap(KeyName(Action::PreviousShip));
        ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
        theme::KeyCap(KeyName(Action::NextShip));
        ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
        ImGui::TextColored(theme::kTextDim, "previous / next ship");
    }
    ImGui::EndChild();
    // A ship's row shows that ship's grid: off the star map, too.
    if (show) {
        ViewRemotely(*show);
        ShowStarMap(false);
    }
}

void CycleShip(const Fleet& fleet, int step) {
    // One stop per docked group, under its leftmost ship.
    std::vector<int> tabs;
    for (const std::unique_ptr<FleetShip>& s : fleet.get_ships())
        if (fleet.group(s->id).front() == s->id)
            tabs.push_back(s->id);
    const auto n = static_cast<int>(tabs.size());
    const int here = fleet.group(g_fleet.current).front();
    for (int i = 0; i < n; ++i)
        if (tabs[static_cast<std::size_t>(i)] == here) {
            ViewRemotely(tabs[static_cast<std::size_t>((i + step + n) % n)]);
            return;
        }
}

const char* PortName(DockSide side) {
    switch (side) {
    case DockSide::Left:   return "left";
    case DockSide::Right:  return "right";
    case DockSide::Top:    return "top";
    case DockSide::Bottom: return "bottom";
    }
    return "left";
}

std::string DockedLabel(const Fleet& fleet, const FleetShip& ship) {
    const std::vector<int> group = fleet.group(ship.id);
    if (group.size() <= 1)
        return "Not docked";
    std::string names;
    for (const int id : group)
        names += (names.empty() ? "" : " + ") + fleet.find(id)->name;
    return "Docked: " + names;
}

void DrawRouteEditor(World& world, FleetShip& current) {
    FleetUiState& f = g_fleet;
    const StarMap& map = world.get_map();
    const float fh = ImGui::GetFrameHeight();
    // The draft follows the ship inspected, and the ship's route while the
    // draft makes one.
    if (f.route_draft_ship != current.id || (!f.route_error && f.route_draft != current.route.stops)) {
        f.route_draft = current.route.stops;
        f.route_draft_ship = current.id;
        f.route_error.reset();
    }
    // The next control on this line if it fits in what's left of it (`w`
    // wide), or else on the next.
    const auto next_to = [](float w) {
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < w)
            ImGui::NewLine();
    };
    ImGui::PushID("route_editor");
    theme::SubHeading("Freight route");
    TutorialAnchor({.kind = AnchorId::Kind::InspectorRoute});
    ImGui::TextColored(theme::kTextDim,
                       "The ship runs round these stops on its own, jumping as soon as its thrusters are "
                       "charged (keep fuel cells in its bridge). At each stop it waits until the condition is "
                       "met (or, if set, its time limit is up): what it carries is counted in its bridge and cargo "
                       "holds. A stop can dock with another ship first, its lanes open as set: load and unload it "
                       "over belts through the docking port, and with unloaders and providers on board. It undocks "
                       "to leave. The play button by a stop sends the ship there now.");
    // Another ship's stops, to start from.
    {
        const Fleet& fleet = world.get_fleet();
        const bool any = std::any_of(fleet.get_ships().begin(), fleet.get_ships().end(), [&](const auto& s) {
            return s->id != current.id && !s->route.stops.empty();
        });
        ImGui::BeginDisabled(!any);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##copy_route", any ? "Copy the route of..." : "No other ship has a route to copy")) {
            for (const std::unique_ptr<FleetShip>& other : fleet.get_ships()) {
                if (other->id == current.id || other->route.stops.empty())
                    continue;
                ImGui::PushID(other->id);
                const std::string label = other->name + "  (" + std::to_string(other->route.stops.size()) +
                                          (other->route.stops.size() == 1 ? " stop)" : " stops)");
                // A stop docking with this ship can't be one of its own.
                const bool docks_here = std::any_of(other->route.stops.begin(), other->route.stops.end(),
                                                    [&](const RouteStop& s) { return s.dock_with == current.id; });
                ImGui::BeginDisabled(docks_here);
                const bool picked = ImGui::Selectable(label.c_str());
                ImGui::EndDisabled();
                if (docks_here)
                    ImGui::SetItemTooltip("A stop of it docks with %s", current.name.c_str());
                if (picked) {
                    const RouteResult copied = world.copy_route(other->id, current.id);
                    if (copied == RouteResult::Ok) {
                        f.route_draft = current.route.stops;
                        f.route_error.reset();
                        PlayUi(audio::Sound::UiConfirm);
                        SetMessage("Copied " + other->name + "'s route to " + current.name, theme::kGood);
                    } else {
                        SetMessage(std::string("Can't copy ") + other->name + "'s route: " + describe(copied));
                    }
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Replaces this ship's stops with another ship's (docking stops included)");
    }
    ImGui::Separator();

    std::vector<RouteStop>& stops = f.route_draft;
    bool changed = false;
    std::optional<std::size_t> remove;
    std::optional<std::pair<std::size_t, std::size_t>> swap;
    const auto sector_name = [&](int i) { return map.at(i).name.c_str(); };
    for (std::size_t i = 0; i < stops.size(); ++i) {
        RouteStop& stop = stops[i];
        ImGui::PushID(static_cast<int>(i));
        // The stop it's at or heading for (or, stopped, starts from).
        const bool next = !f.route_error && static_cast<int>(i) == current.route.next;
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(next && current.route.running ? theme::kAccent : theme::kTextDim, "%s%zu.",
                           next ? ">" : " ", i + 1);
        ImGui::SameLine();
        // Sending it there now, the route running or not as it was.
        ImGui::BeginDisabled(f.route_error.has_value());
        if (theme::ArrowButton("##go", ImGuiDir_Right) && world.go_to_stop(current.id, static_cast<int>(i))) {
            PlayUi(audio::Sound::UiClick);
            SetMessage(current.route.running
                           ? current.name + " heads for stop " + std::to_string(i + 1) + " now"
                           : current.name + "'s route will start at stop " + std::to_string(i + 1),
                       theme::kGood);
        }
        ImGui::EndDisabled();
        if (f.route_error)
            ImGui::SetItemTooltip("Fix the route first");
        else if (current.route.running)
            ImGui::SetItemTooltip("Go to this stop now, leaving the one it's at or heading for "
                                  "(the route keeps running)");
        else
            ImGui::SetItemTooltip("Start the route from this stop (it stays stopped till you start it)");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(fh * 7.0f);
        if (ImGui::BeginCombo("##sector", sector_name(stop.sector))) {
            for (int k = 0; k < map.size(); ++k) {
                ImGui::PushID(k);
                if (ImGui::Selectable(sector_name(k), k == stop.sector)) {
                    stop.sector = k;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        next_to(fh * 7.0f);
        ImGui::SetNextItemWidth(fh * 7.0f);
        if (ImGui::BeginCombo("##depart", kDepartNames[static_cast<int>(stop.depart)])) {
            for (int k = 0; k < kDepartCount; ++k) {
                if (ImGui::Selectable(kDepartNames[k], k == static_cast<int>(stop.depart))) {
                    stop.depart = static_cast<Depart>(k);
                    // Something to count: what the sector's field gives.
                    if (counts_item(stop.depart) && !stop.item)
                        stop.item = map.at(stop.sector).field.value_or(ItemKind::IronOre);
                    if (stop.depart == Depart::Holds && stop.count == 0)
                        stop.count = 500;
                    if (stop.depart == Depart::Emptied)
                        stop.count = 0;
                    if (!watches_cargo(stop.depart))
                        stop.limit.reset();
                    changed = true;
                }
                ImGui::SetItemTooltip("%s", kDepartTips[k]);
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("%s", kDepartTips[static_cast<int>(stop.depart)]);
        next_to(fh * 5.0f);
        if (stop.depart == Depart::Full || stop.depart == Depart::Empty) {
            // Nothing to set: shown how it stands in the status below.
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(theme::kTextDim, "(cargo holds)");
        } else if (stop.depart == Depart::Wait || stop.depart == Depart::Idle) {
            ImGui::SetNextItemWidth(fh * 4.5f);
            if (ImGui::InputInt("s##seconds", &stop.seconds, 5, 30)) {
                stop.seconds = std::clamp(stop.seconds, 0, 3600);
                changed = true;
            }
        } else {
            ImGui::SetNextItemWidth(fh * 4.5f);
            if (ImGui::InputInt("##count", &stop.count, 50, 500)) {
                stop.count = std::clamp(stop.count, 0, 1'000'000);
                changed = true;
            }
            next_to(fh * 5.0f);
            ImGui::SetNextItemWidth(fh * 5.0f);
            if (BeginIconCombo("##item", stop.item ? ItemIcon(*stop.item) : Icon{},
                               stop.item ? item_name(*stop.item) : "Pick an item")) {
                BeginComboSearch();
                if (const std::optional<ItemKind> picked = ComboSearchItemOptions(stop.item)) {
                    stop.item = picked;
                    changed = true;
                }
                EndComboSearch();
                ImGui::EndCombo();
            }
        }
        next_to(fh * 5.5f);
        ImGui::BeginDisabled(i == 0);
        if (theme::ArrowButton("##up", ImGuiDir_Up))
            swap = {i - 1, i};
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::BeginDisabled(i + 1 == stops.size());
        if (theme::ArrowButton("##down", ImGuiDir_Down))
            swap = {i, i + 1};
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (theme::DangerSmallButton("Remove"))
            remove = i;
        ImGui::Indent(fh * 1.5f);
        // A time limit on a condition watching the cargo.
        if (watches_cargo(stop.depart)) {
            bool limited = stop.limit.has_value();
            if (ImGui::Checkbox("Or leave after", &limited)) {
                stop.limit = limited ? std::optional<int>(120) : std::nullopt;
                changed = true;
            }
            ImGui::SetItemTooltip("Leave anyway once it has been here this long, condition met or not");
            if (stop.limit) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(fh * 4.5f);
                int seconds = *stop.limit;
                if (ImGui::InputInt("s##limit", &seconds, 10, 60)) {
                    stop.limit = std::clamp(seconds, 0, 3600);
                    changed = true;
                }
            }
        }
        // Docking there: with which ship, and each lane's way, as this ship
        // sees it.
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::kTextDim, "Dock with");
        ImGui::SameLine();
        const FleetShip* with = stop.dock_with ? world.get_fleet().find(*stop.dock_with) : nullptr;
        ImGui::SetNextItemWidth(fh * 7.0f);
        if (ImGui::BeginCombo("##dock_with", with ? with->name.c_str() : "No docking")) {
            if (ImGui::Selectable("No docking", !with)) {
                stop.dock_with.reset();
                changed = true;
            }
            for (const std::unique_ptr<FleetShip>& other : world.get_fleet().get_ships()) {
                if (other->id == current.id)
                    continue;
                ImGui::PushID(other->id);
                if (ImGui::Selectable(other->name.c_str(), with == other.get())) {
                    stop.dock_with = other->id;
                    // Unloading at home and loading elsewhere, to start with.
                    if (std::all_of(stop.lanes.begin(), stop.lanes.end(), [](PortMode m) { return m == PortMode::Off; }))
                        stop.lanes.fill(stop.sector == kHomeSector ? PortMode::Out : PortMode::In);
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (with) {
            next_to(fh * 6.0f);
            ImGui::SetNextItemWidth(fh * 6.0f);
            if (ImGui::BeginCombo("##port", ("by its " + std::string(PortName(stop.port)) + " port").c_str())) {
                for (const DockSide side : kDockSides)
                    if (ImGui::Selectable(("by its " + std::string(PortName(side)) + " port").c_str(),
                                          side == stop.port)) {
                        stop.port = side;
                        changed = true;
                    }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("This ship's port that docks");
            next_to(fh * 6.0f);
            ImGui::SetNextItemWidth(fh * 6.0f);
            if (ImGui::BeginCombo("##their_port", ("to its " + std::string(PortName(stop.their_port)) + " port").c_str())) {
                for (const DockSide side : kDockSides)
                    if (ImGui::Selectable(("to its " + std::string(PortName(side)) + " port").c_str(),
                                          side == stop.their_port)) {
                        stop.their_port = side;
                        changed = true;
                    }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s's port it docks to", with->name.c_str());
            static constexpr const char* kLane[] = {"Closed", "Out", "In"};  // PortMode's order
            for (std::size_t lane = 0; lane < stop.lanes.size(); ++lane) {
                next_to(fh * 3.6f);
                ImGui::PushID(static_cast<int>(lane));
                ImGui::SetNextItemWidth(fh * 3.6f);
                PortMode& mode = stop.lanes[lane];
                if (ImGui::BeginCombo("##lane", kLane[static_cast<int>(mode)])) {
                    for (const PortMode m : {PortMode::Off, PortMode::Out, PortMode::In})
                        if (ImGui::Selectable(kLane[static_cast<int>(m)], m == mode)) {
                            mode = m;
                            changed = true;
                        }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip("Lane %zu: Out carries items off this ship, In onto it", lane + 1);
                ImGui::PopID();
            }
        }
        ImGui::Unindent(fh * 1.5f);
        ImGui::PopID();
    }
    if (swap) {
        std::swap(stops[swap->first], stops[swap->second]);
        changed = true;
    }
    if (remove) {
        stops.erase(stops.begin() + static_cast<std::ptrdiff_t>(*remove));
        changed = true;
    }
    if (stops.empty())
        ImGui::TextColored(theme::kTextDim, "No stops yet.");
    if (static_cast<int>(stops.size()) < kMaxRouteStops) {
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##add_stop", "Add a stop...")) {
            for (int k = 0; k < map.size(); ++k) {
                ImGui::PushID(k);
                std::string label = map.at(k).name;
                if (const std::optional<ItemKind> field = map.at(k).field)
                    label += std::string("  (") + item_name(*field) + " field)";
                else if (k == kHomeSector)
                    label += "  (deliveries)";
                if (ImGui::Selectable(label.c_str())) {
                    RouteStop stop;
                    stop.sector = k;
                    stops.push_back(stop);
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    }
    if (changed) {
        const RouteResult result = world.set_route(current.id, stops);
        f.route_error = result == RouteResult::Ok ? std::nullopt : std::optional<RouteResult>(result);
    }

    ImGui::Separator();
    // A stop it could never fill up enough to leave.
    ImGui::PushTextWrapPos(0.0f);
    for (std::size_t i = 0; i < current.route.stops.size(); ++i) {
        const RouteStop& stop = current.route.stops[i];
        if (stop.depart != Depart::Holds || !stop.item || stop.limit)
            continue;
        if (const int most = most_aboard(current.ship, *stop.item); stop.count > most)
            ImGui::TextColored(theme::kWarnText,
                               "Stop %d waits to hold %s %s, but %s has room for %s at most: it would never "
                               "leave. Lower the count, or build cargo holds",
                               static_cast<int>(i) + 1, Thousands(stop.count).c_str(),
                               LowerItemName(*stop.item).c_str(), current.name.c_str(), Thousands(most).c_str());
    }
    ImGui::PopTextWrapPos();
    if (f.route_error) {
        ImGui::TextColored(theme::kWarnText, "Not set yet: %s", describe(*f.route_error));
    } else {
        ImGui::TextColored(RouteStatusColor(world, current), "%s", RouteStatus(world, current).c_str());
        if (current.route.running) {
            if (theme::Button("Stop the route", ImVec2(-1.0f, 0.0f)))
                world.run_route(current.id, false);
        } else {
            ImGui::BeginDisabled(current.route.stops.size() < 2);
            if (theme::PrimaryButton("Start the route", ImVec2(-1.0f, 0.0f)))
                world.run_route(current.id, true);
            ImGui::EndDisabled();
            if (current.route.stops.size() < 2)
                ImGui::TextColored(theme::kTextDim, "A route needs two stops or more");
            // What starting it now would lead to, said before it does.
            ImGui::PushTextWrapPos(0.0f);
            if (const int short_by = FuelShort(current.ship); short_by > 0)
                ImGui::TextColored(theme::kWarnText,
                                   "It's %d fuel cells short of a jump: put some in its bridge, or it can't leave",
                                   short_by);
            if (world.get_player().ship == current.id)
                ImGui::TextColored(theme::kWarnText,
                                   "You're aboard: it takes you along. Fly to another ship first to stay behind");
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::PopID();
}

namespace {

// A small picture of `layout` filling `size` from the cursor: its hull, its
// bridge, its engines and its ports.
void DrawLayoutPreview(const ShipLayout& layout, ImVec2 size) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), theme::U32(theme::kInset));
    const GridSize bounds = layout_bounds(layout);
    const float cell = std::min(size.x / static_cast<float>(bounds.w + 2), size.y / static_cast<float>(bounds.h + 2));
    const ImVec2 origin(min.x + (size.x - cell * static_cast<float>(bounds.w)) * 0.5f,
                        min.y + (size.y - cell * static_cast<float>(bounds.h)) * 0.5f);
    const auto box = [&](GridPos at, GridSize s, ImVec4 color) {
        const ImVec2 a(origin.x + static_cast<float>(at.x) * cell, origin.y + static_cast<float>(at.y) * cell);
        draw->AddRectFilled(a, ImVec2(a.x + static_cast<float>(s.w) * cell, a.y + static_cast<float>(s.h) * cell),
                            theme::U32(color));
    };
    for (const HullRect& r : layout.hull)
        box(r.at, r.size, theme::kTileHull);
    box(layout.bridge, {kBridgeSize, kBridgeSize}, theme::kTileBridge);
    for (const GridPos e : layout.engines)
        box(e, footprint_of(ItemKind::IonThruster), theme::kTileSystem);
}

}  // namespace

void DrawBuildShipWindow(World& world, FleetShip& current) {
    FleetUiState& f = g_fleet;
    if (!f.show_build)
        return;
    Fleet& fleet = world.get_fleet();
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetNextWindowSize(ImVec2(fh * 20.0f, 0.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Build a new ship", &f.show_build, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    theme::DecorateWindow();
    const std::vector<ShipLayout>& layouts = all_layouts();
    const Progress& progress = fleet.get_progress();
    f.build_layout = std::min(f.build_layout, layouts.size() - 1);
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        const ShipLayout& l = layouts[i];
        const bool unlocked = layout_unlocked(l, progress);
        ImGui::PushID(static_cast<int>(i));
        if (!unlocked)
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        if (ImGui::Selectable(l.name, f.build_layout == i && !f.build_copy)) {
            f.build_layout = i;
            f.build_copy.reset();
        }
        if (!unlocked) {
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "(unlocks with the tech %s)", all_techs()[*l.tech].name);
        }
        ImGui::PopID();
    }
    // Or a copy of a ship: its layout, with its buildings (and route).
    if (f.build_copy && !fleet.find(*f.build_copy))
        f.build_copy.reset();
    const FleetShip* original = f.build_copy ? fleet.find(*f.build_copy) : nullptr;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Or a copy of");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##copy_of", original ? original->name.c_str() : "Pick a ship...")) {
        for (const std::unique_ptr<FleetShip>& s : fleet.get_ships()) {
            const ShipLayout* l = s->ship.get_layout();
            if (!l)
                continue;
            ImGui::PushID(s->id);
            const std::string label = s->name + "  (" + l->name + ")";
            if (ImGui::Selectable(label.c_str(), original == s.get())) {
                f.build_copy = s->id;
                f.build_layout = static_cast<std::size_t>(l - layouts.data());
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("A new ship in the same layout, with every building it has, where it has it, and their\n"
                          "settings (never what they hold): all paid for from your inventory");
    if (original) {
        f.build_layout = static_cast<std::size_t>(original->ship.get_layout() - layouts.data());
        ImGui::BeginDisabled(original->route.stops.empty());
        bool route = f.build_copy_route && !original->route.stops.empty();
        if (ImGui::Checkbox("Give it the same freight route", &route))
            f.build_copy_route = route;
        ImGui::EndDisabled();
        ImGui::SetItemTooltip(original->route.stops.empty() ? "%s has no route"
                                                            : "Its stops, stopped: start it from its bridge's inspector",
                              original->name.c_str());
    }
    ImGui::Separator();

    const ShipLayout& layout = layouts[f.build_layout];
    DrawLayoutPreview(layout, ImVec2(ImGui::GetContentRegionAvail().x, fh * 8.0f));
    const GridSize bounds = layout_bounds(layout);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(theme::kTextDim, "%s", layout.description);
    ImGui::PopTextWrapPos();
    ImGui::Text("%dx%d, %d hull tiles, %zu ion thrusters", bounds.w, bounds.h, layout_hull_count(layout),
                layout.engines.size());

    if (original) {
        const std::optional<Blueprint> buildings = copy_ship(original->ship);
        ImGui::Text("A copy of %s, with its %zu buildings as ghosts, to build", original->name.c_str(),
                    buildings ? buildings->buildings.size() : std::size_t{0});
    }

    // What it costs, against what the player has.
    const Inventory& inv = world.get_fleet().get_pack().get_inventory();
    ImGui::TextColored(theme::kTextDim, "Costs (from your inventory)");
    for (const ItemStack& s : original ? world.copy_cost(original->id) : layout.cost) {
        const int have = inv.count(s.kind);
        AmountLine(ItemIcon(s.kind), Fraction(have, s.count), have >= s.count ? theme::kText : theme::kBad, true);
    }

    // Placed on the grid, docked to a free port of this ship's group the
    // player picks; where none fits it, launched undocked at once.
    const FleetResult result =
        original ? world.can_copy_ship(current.id, original->id) : fleet.can_launch(current.id, layout);
    const bool fits = !fleet.launch_spots(current.id, layout).empty();
    const bool copy_route = original && f.build_copy_route && !original->route.stops.empty();
    ImGui::BeginDisabled(result != FleetResult::Ok);
    const bool build = theme::PrimaryButton(fits ? "Place it..." : "Build (undocked)", ImVec2(-1.0f, 0.0f));
    TutorialAnchor({.kind = AnchorId::Kind::BuildShipLaunch});
    if (build) {
        if (fits) {
            StartPlacingShip(current.id, f.build_layout, f.build_copy, copy_route);
        } else {
            int id = 0;
            const FleetResult launched = original ? world.copy_ship(current.id, original->id, copy_route, &id)
                                                  : fleet.launch(current.id, layout, &id);
            if (launched == FleetResult::Ok) {
                PlayUi(audio::Sound::GameShipBuilt);
                SetMessage("Built " + fleet.find(id)->name + ", a " +
                               (original ? "copy of " + original->name : std::string(layout.name)) +
                               ": no free docking port fits it, so it's undocked",
                           theme::kGood);
                f.show_build = false;
            }
        }
    }
    ImGui::EndDisabled();
    if (result != FleetResult::Ok)
        ImGui::TextColored(theme::kTextDim, "%s", describe(result));
    else if (fits)
        ImGui::TextColored(theme::kTextDim, "Then pick the docking port it goes on, on the grid (%s turns it)",
                           KeyName(Action::Rotate));
    else
        ImGui::TextColored(theme::kWarnText, "No free docking port of this ship's group fits it");
    ImGui::End();
}

namespace {

// The picked sector's details, over the map's top-left corner: what's
// known of it, the ships there, and for the ship shown, jumping there.
void DrawSectorPanel(World& world, const FleetShip& current, int index, ImVec2 min) {
    const StarMap& map = world.get_map();
    const Sector& s = map.at(index);
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetCursorScreenPos(min);
    theme::BeginFramedChild("##sector", ImVec2(fh * 13.0f, 0.0f),
                            ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::PushFont(nullptr, theme::kFontTitle);
    ImGui::TextUnformatted(s.name.c_str());
    ImGui::PopFont();
    if (index == 0)
        ImGui::TextColored(theme::kTextDim, "Home");
    {
        if (s.field)
            ImGui::TextColored(theme::kAccent, "Field: %s (gathered %d%% faster here)", item_name(*s.field),
                               kFieldBonus);
        else if (index == kHomeSector)
            ImGui::TextColored(theme::kTextDim, "No field: a starter stock only");
        ImGui::TextColored(theme::kTextDim, "What's left to gather");
        for (int r = 0; r < kRawResourceCount; ++r) {
            const auto i = static_cast<std::size_t>(r);
            const int left = s.reserves[i];
            if (left == 0) {
                AmountLine(ItemIcon(kRawResources[r]), "none", theme::kTextDim, false);
            } else {
                // Low once under a fifth of what it started with.
                const int full = index == kHomeSector       ? kHomeReserves[i]
                                 : s.field == kRawResources[r] ? kFieldReserveFactor * kSectorReserves[i]
                                                               : kSectorReserves[i];
                const bool low = left * 5 < full;
                AmountLine(ItemIcon(kRawResources[r]), Thousands(left), low ? theme::kWarnText : theme::kText, false,
                           s.field == kRawResources[r] ? " (field)" : "");
            }
        }
    }
    std::string here;
    std::string bound;
    for (const std::unique_ptr<FleetShip>& ship : world.get_fleet().get_ships()) {
        if (!ship->in_transit() && ship->sector == index)
            here += (here.empty() ? "" : ", ") + ship->name;
        else if (ship->transit && ship->transit->to == index)
            bound += (bound.empty() ? "" : ", ") + ship->name;
    }
    if (!here.empty())
        ImGui::Text("Here: %s", here.c_str());
    if (!bound.empty())
        ImGui::TextColored(theme::kTextDim, "On the way: %s", bound.c_str());

    // Adding it to the ship shown's route.
    if (static_cast<int>(current.route.stops.size()) < kMaxRouteStops &&
        (current.route.stops.empty() || current.route.stops.back().sector != index)) {
        const bool add = theme::Button("Add to this ship's route", ImVec2(-1.0f, 0.0f));
        TutorialAnchor({.kind = AnchorId::Kind::MapAddToRoute});
        if (add) {
            std::vector<RouteStop> stops = current.route.stops;
            RouteStop stop;
            stop.sector = index;
            stops.push_back(stop);
            world.set_route(current.id, stops);
            InspectBridgeRoute(current);
        }
        ImGui::SetItemTooltip("A stop at %s on %s's freight route (opens its bridge, to edit the route)",
                              s.name.c_str(), current.name.c_str());
    }

    // Jumping the ship shown here.
    if (current.in_transit()) {
        ImGui::Separator();
        ImGui::TextColored(theme::kTextDim, "%s is in transit: %s", current.name.c_str(),
                           WhereLabel(world, current).c_str());
    } else if (index != current.sector) {
        ImGui::Separator();
        const std::vector<const Thruster*> thrusters = current.ship.thrusters();
        const auto charged = std::count_if(thrusters.begin(), thrusters.end(),
                                           [](const Thruster* t) { return t->charged(); });
        ImGui::TextColored(theme::kTextDim, "%s's ion thrusters: %d of %zu charged", current.name.c_str(),
                           static_cast<int>(charged), thrusters.size());
        const JumpResult can = world.can_jump(current.id, index);
        ImGui::BeginDisabled(can != JumpResult::Ok);
        // The jump transition (ui.cpp) shows it arrived: once the travel time
        // is over it closes the map and names where the ship came out.
        const std::string jump_label =
            map.linked(current.sector, index)
                ? "Jump here (" + std::to_string(world.travel_ticks(current.id, index) / kTicksPerSecond) + " s)"
                : std::string("Jump here");
        if (theme::PrimaryButton(jump_label.c_str(), ImVec2(-1.0f, 0.0f))) {
            // Flown by hand: off its route.
            world.run_route(current.id, false);
            world.jump(current.id, index);
        }
        TutorialAnchor({.kind = AnchorId::Kind::MapJump, .index = index});
        // A click on it greyed out: why not, for the tutorial's hints.
        if (can != JumpResult::Ok && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            TutorialJumpFailed(can);
        ImGui::EndDisabled();
        if (can != JumpResult::Ok)
            ImGui::TextColored(theme::kWarnText, "%s", describe(can));
        if (const int built = current.ship.built_count(); built > 0 && map.linked(current.sector, index)) {
            const Tick base = map.travel_ticks(current.sector, index);
            const Tick loaded = world.travel_ticks(current.id, index);
            ImGui::TextColored(theme::kTextDim, "%d s at the map's pace, +%d s for the %d buildings aboard",
                               static_cast<int>(base / kTicksPerSecond),
                               static_cast<int>((loaded - base) / kTicksPerSecond), built);
        }
    }
    ImGui::PopTextWrapPos();
    theme::EndFramedChild();
}

}  // namespace

void DrawStarMap(World& world, const FleetShip& current, ImVec2 avail) {
    const StarMap& map = world.get_map();
    MapUiState& m = g_map;
    const ImVec2 canvas_min = ImGui::GetCursorScreenPos();
    const ImVec2 canvas_size(std::max(avail.x, 1.0f), std::max(avail.y, 1.0f));
    const ImVec2 canvas_max(canvas_min.x + canvas_size.x, canvas_min.y + canvas_size.y);
    ImGui::InvisibleButton("##star_map", canvas_size, ImGuiButtonFlags_MouseButtonLeft);
    const ImGuiIO& io = ImGui::GetIO();

    // The view: fit the whole map at first; the wheel zooms about the mouse,
    // and a left drag or the pan keys (W A S D unless rebound) pan.
    float extent = 1.0f;
    for (const Sector& s : map.all())
        extent = std::max({extent, std::abs(s.x), std::abs(s.y)});
    const float fit = std::min(canvas_size.x, canvas_size.y) * 0.5f / (extent * 1.15f);
    if (!m.placed) {
        m.scale = fit;
        m.offset = ImVec2(canvas_size.x * 0.5f, canvas_size.y * 0.5f);
        m.placed = true;
    }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) {
        const float new_scale = std::clamp(m.scale * std::pow(kZoomStep, io.MouseWheel), fit * 0.5f, fit * 5.0f);
        const ImVec2 p(io.MousePos.x - canvas_min.x, io.MousePos.y - canvas_min.y);
        const float k = new_scale / m.scale;
        m.offset = ImVec2(p.x - (p.x - m.offset.x) * k, p.y - (p.y - m.offset.y) * k);
        m.scale = new_scale;
    }
    const auto screen = [&](const Sector& s) {
        return ImVec2(canvas_min.x + m.offset.x + s.x * m.scale, canvas_min.y + m.offset.y + s.y * m.scale);
    };
    const float fh = ImGui::GetFrameHeight();
    const float r = std::max(fh * 0.35f, 6.0f);

    // Ships: a marker per docked group (drawn at its oldest ship;
    // a lone ship is its own), beside its sector, or along the link it's
    // jumping down, as far as it's come.
    struct Marker {
        int ship;  // the group's oldest
        ImVec2 at;
    };
    const float h = r * 1.5f;
    const Fleet& fleet = world.get_fleet();
    std::vector<Marker> markers;
    {
        std::vector<int> drawn(static_cast<std::size_t>(map.size()), 0);
        for (const std::unique_ptr<FleetShip>& ship : fleet.get_ships()) {
            if (fleet.group(ship->id).front() != ship->id)
                continue;  // another ship of its group stands for it
            ImVec2 p;
            if (ship->transit) {
                const Transit& t = *ship->transit;
                const ImVec2 a = screen(map.at(t.from)), b = screen(map.at(t.to));
                const float span = static_cast<float>(t.arrives - t.departed);
                const float u =
                    span > 0.0f ? std::clamp(static_cast<float>(world.get_tick() - t.departed) / span, 0.0f, 1.0f)
                                : 1.0f;
                p = ImVec2(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u - r * 0.6f);
            } else {
                const ImVec2 c = screen(map.at(ship->sector));
                int& k = drawn[static_cast<std::size_t>(ship->sector)];
                p = ImVec2(c.x + r + 4.0f + h * 0.5f + static_cast<float>(k) * h * 1.15f, c.y - r);
                ++k;
            }
            markers.push_back({ship->id, p});
        }
    }

    // The ship marker under the mouse, if any (they're drawn over the
    // sectors, so they come first); else the sector under it.
    std::optional<int> hovered_ship;
    std::optional<int> hovered;
    if (ImGui::IsItemHovered()) {
        float best = h * 0.75f;
        for (const Marker& mk : markers) {
            const float d = std::hypot(io.MousePos.x - mk.at.x, io.MousePos.y - mk.at.y);
            if (d <= best) {
                best = d;
                hovered_ship = mk.ship;
            }
        }
        if (!hovered_ship)
            for (int i = 0; i < map.size(); ++i) {
                const ImVec2 c = screen(map.at(i));
                if (std::hypot(io.MousePos.x - c.x, io.MousePos.y - c.y) <= r * 1.6f)
                    hovered = i;
            }
    }
    const ImVec2 keys = KeyPanDelta();
    m.offset.x += keys.x;
    m.offset.y += keys.y;
    m.sky_pan.x += keys.x;
    m.sky_pan.y += keys.y;
    if (ImGui::IsItemActivated())
        m.dragged = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, kPanDragThreshold)) {
        m.dragged = true;
        m.offset.x += io.MouseDelta.x;
        m.offset.y += io.MouseDelta.y;
        m.sky_pan.x += io.MouseDelta.x;
        m.sky_pan.y += io.MouseDelta.y;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (ImGui::IsItemDeactivated() && !m.dragged) {
        if (hovered_ship) {
            // A click on a ship: show it, remotely, off the star map.
            ViewRemotely(*hovered_ship);
            ShowStarMap(false);
        } else
            m.selected = hovered;  // a click: pick a sector, or nothing
    }
    if (hovered)
        TutorialSignalUi(TutorialSignal::HoveredSector);
    if (m.selected)
        TutorialSectorSelected(*m.selected);
    if (m.selected && (*m.selected >= map.size()))
        m.selected.reset();

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(canvas_min, canvas_max, true);
    draw->AddRectFilled(canvas_min, canvas_max, theme::U32(theme::kInset));
    // Stars behind the map, still but for moving with it (less than it
    // does) as it pans; not as it zooms.
    theme::DrawStarfield(draw, canvas_min, canvas_max, m.sky_pan, 0.8f, false);
    draw->AddRect(canvas_min, canvas_max, theme::U32(theme::kBevelDark));
    // Range rings round home, and cross hairs through it, like a plotting
    // table.
    const ImVec2 home(canvas_min.x + m.offset.x, canvas_min.y + m.offset.y);
    const ImU32 ring = theme::U32(theme::kGridLine);
    for (int k = 1; k <= 6; ++k)
        draw->AddCircle(home, extent * m.scale * static_cast<float>(k) / 3.0f, ring, 96, 1.0f);
    draw->AddLine(ImVec2(canvas_min.x, home.y), ImVec2(canvas_max.x, home.y), ring);
    draw->AddLine(ImVec2(home.x, canvas_min.y), ImVec2(home.x, canvas_max.y), ring);

    // Links between the sectors; those out of the shown ship's
    // sector, where it can jump, stand out.
    for (int i = 0; i < map.size(); ++i)
        for (const int j : map.at(i).neighbors) {
            if (j < i)
                continue;
            const bool reach = !current.in_transit() && (i == current.sector || j == current.sector);
            draw->AddLine(screen(map.at(i)), screen(map.at(j)),
                          theme::U32(reach ? theme::kAccent : theme::kFrameActive), reach ? 2.5f : 1.5f);
        }

    // Sectors: a dot showing its field's ore (home's plain green), with a
    // ring, brighter when visited, an amber one when
    // picked; a green diamond over home while it has an open delivery, a
    // hollow one while every one there waits on a tech.
    const ImU32 ink = theme::U32(theme::kText);
    const ImU32 halo = theme::U32(theme::kInset);
    const Progress& progress = world.get_fleet().get_progress();
    const auto takes_delivery = [&](int i) { return i == kHomeSector && !progress.open_deliveries().empty(); };
    const auto awaits_tech = [&](int i) { return i == kHomeSector && !progress.waiting_deliveries().empty(); };
    for (int i = 0; i < map.size(); ++i) {
        const Sector& s = map.at(i);
        const ImVec2 c = screen(s);
        if (s.field) {
            // Its field's ore, to plan jumps and routes by at a glance.
            draw->AddCircleFilled(c, r, halo);
            DrawItem(draw, c, r, *s.field);
        } else {
            draw->AddCircleFilled(c, r, theme::U32(theme::kGood));
        }
        draw->AddCircle(c, r, s.visited ? ink : theme::U32(theme::kTextDim), 0, s.visited ? 2.0f : 1.0f);
        if (const bool open = takes_delivery(i); open || awaits_tech(i)) {
            const ImVec2 d(c.x, c.y - r * 2.1f);
            const float dh = r * 0.6f;
            const ImVec2 top(d.x, d.y - dh), right(d.x + dh, d.y), bottom(d.x, d.y + dh), left(d.x - dh, d.y);
            if (open) {
                draw->AddQuadFilled(top, right, bottom, left, theme::U32(theme::kGood));
                draw->AddQuad(top, right, bottom, left, halo, 1.5f);
            } else {
                draw->AddQuadFilled(top, right, bottom, left, halo);
                draw->AddQuad(top, right, bottom, left, theme::U32(theme::kGood, 0.7f), 1.5f);
            }
        }
        TutorialAnchorRect({.kind = AnchorId::Kind::MapSector, .index = i}, ImVec2(c.x - r * 1.6f, c.y - r * 1.6f),
                           ImVec2(c.x + r * 1.6f, c.y + r * 1.6f));
        if (m.selected == i)
            draw->AddCircle(c, r + 4.0f, theme::U32(theme::kAccent), 0, 2.5f);
        else if (hovered == i)
            draw->AddCircle(c, r + 4.0f, theme::U32(theme::kAccent, 0.5f), 0, 1.5f);
        const char* label = s.name.c_str();
        const ImVec2 ts = ImGui::CalcTextSize(label);
        theme::DrawHaloText(draw, ImVec2(c.x - ts.x * 0.5f, c.y + r + 3.0f), ink, halo, label);
    }

    // Ships: a marker per docked group (or lone ship) beside its sector, the
    // shown ship's in amber.
    // The shown ship's route: a line through its stops, the way it flies.
    if (current.route.stops.size() >= 2) {
        const ImU32 color = theme::U32(theme::kTeal, current.route.running ? 0.9f : 0.45f);
        const std::vector<RouteStop>& stops = current.route.stops;
        for (std::size_t i = 0; i < stops.size(); ++i) {
            int at = stops[i].sector;
            const int to = stops[(i + 1) % stops.size()].sector;
            for (int guard = 0; at != to && guard < map.size(); ++guard) {
                const std::optional<int> hop = map.next_hop(at, to);
                if (!hop)
                    break;
                const ImVec2 a = screen(map.at(at)), b = screen(map.at(*hop));
                const ImVec2 off(4.0f, 4.0f);  // beside the link, not over it
                draw->AddLine(ImVec2(a.x + off.x, a.y + off.y), ImVec2(b.x + off.x, b.y + off.y), color, 3.0f);
                at = *hop;
            }
        }
        for (std::size_t i = 0; i < stops.size(); ++i) {
            const ImVec2 c = screen(map.at(stops[i].sector));
            const std::string n = std::to_string(i + 1);
            const ImVec2 ts = ImGui::CalcTextSize(n.c_str());
            theme::DrawHaloText(draw, ImVec2(c.x - r - ts.x - 4.0f, c.y - r - ts.y * 0.5f), theme::U32(theme::kTeal),
                                halo, n.c_str());
        }
    }

    // Ship markers: bigger than the sector dots, with a dark halo and a
    // light edge so they stand out from the dots, links and stars behind
    // them; the shown ship's in amber, the one under the mouse ringed.
    const int shown_group = fleet.group(current.id).front();
    for (const Marker& mk : markers) {
        const ImVec2 p = mk.at;
        const ImVec2 tip(p.x, p.y - h * 0.6f), right(p.x + h * 0.5f, p.y + h * 0.5f),
            left(p.x - h * 0.5f, p.y + h * 0.5f);
        const bool shown = mk.ship == shown_group;
        draw->AddTriangle(tip, right, left, halo, 4.0f);
        draw->AddTriangleFilled(tip, right, left, theme::U32(shown ? theme::kAccent : theme::kSteelHover));
        draw->AddTriangle(tip, right, left, theme::U32(theme::kText, shown ? 0.95f : 0.7f), 1.25f);
        if (hovered_ship == mk.ship)
            draw->AddCircle(ImVec2(p.x, p.y), h * 0.95f, theme::U32(theme::kAccent, 0.8f), 0, 1.5f);
    }
    if (hovered_ship) {
        // The ship's name (each of its group's, docked), and that a click
        // shows it.
        std::string names;
        for (const int id : fleet.group(*hovered_ship))
            names += (names.empty() ? "" : " + ") + fleet.find(id)->name;
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(names.c_str());
        if (const FleetShip* s = fleet.find(*hovered_ship); s && s->transit)
            ImGui::TextColored(theme::kTextDim, "%s", WhereLabel(world, *s).c_str());
        ImGui::EndTooltip();
    }
    if (hovered) {
        // The sector's name, and how much of each raw resource is left to
        // gather there (none of those run out).
        const Sector& s = map.at(*hovered);
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(s.name.c_str());
        bool any = false;
        for (int i = 0; i < kRawResourceCount; ++i)
            if (const int left = s.reserves[static_cast<std::size_t>(i)]; left > 0) {
                AmountLine(ItemIcon(kRawResources[i]), Thousands(left), theme::kText, true);
                any = true;
            }
        if (!any)
            ImGui::TextColored(theme::kTextDim, "Nothing left to gather");
        ImGui::EndTooltip();
    }
    draw->PopClipRect();

    const float pad = ImGui::GetStyle().WindowPadding.x;
    // The legend along the bottom, wrapped to the map's width.
    const char* legend = "Green diamond: Home, where deliveries are taken (hollow: waiting on a tech). Teal: this "
                         "ship's route. Click a sector for details, a ship to switch to it";
    const float legend_w = std::max(1.0f, canvas_max.x - canvas_min.x - pad * 2.0f);
    const float legend_h = ImGui::CalcTextSize(legend, nullptr, false, legend_w).y;
    ImGui::SetCursorScreenPos(ImVec2(canvas_min.x + pad, canvas_max.y - legend_h - pad));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + legend_w);
    ImGui::TextColored(theme::kTextDim, "%s", legend);
    ImGui::PopTextWrapPos();
    if (m.selected)
        DrawSectorPanel(world, current, *m.selected,
                        ImVec2(canvas_min.x + pad + TutorialPanelInset(), canvas_min.y + pad));
}

}  // namespace ui
