// ui_internal.h — what the UI's files share, behind ui.h: the game screen's
// UI-only state, and the helpers and widgets more than one screen draws with.
// Only src/ui/ includes it.
//
// The UI is split by screen area, each file drawing one part:
//   ui.cpp             the game screen (DrawPlaying): the layout of its panels,
//                      the top bar, the keys, the hint bar, banners and
//                      toasts, the pause menu
//   ui_common.cpp      the state below, and the small widgets every part uses
//                      (icon buttons, amount lines, searchable combos)
//   ui_draw.cpp        drawing buildings, items and icons into a draw list
//   ui_grid.cpp        the ship build grid: camera, building, copy and paste
//   ui_panels.cpp      the left panel (the build palette and craft queue),
//                      hand-crafting, the war effort's deliveries dropdown;
//                      and the inspector window
//   ui_inventory.cpp   slot inventories: the inventory window (E), and moving
//                      stacks to and from a bridge or cargo hold, and out of a
//                      machine's or collector's output
//   ui_fleet.cpp       the fleet panel (right) and windows, and the star map
//   ui_blueprints.cpp  the Blueprints window (the library)
//   ui_war.cpp         the story screen when an act is done, and the
//                      tutorial's intro and outro
//   ui_tutorial.cpp    the tutorial's checklist panel, and the arrows and
//                      highlights pointing at the UI
//   ui_encyclopedia.cpp the encyclopedia window (L): every item, tech and
//                      ship, and their supply chains
//   ui_menus.cpp       the main menu, the save list, the settings page and
//                      the credits
//   ui_keys.cpp        the action keys, which the player can rebind, and the
//                      Settings menu's list of them
//   ui_debug.cpp       the developer windows (GraveAccent / F2)
//   ui_sound.cpp       the sounds of the player's actions and of the
//                      simulation's events, and the music
#pragma once

#include "ui/sprites.h"
#include "ui/ui_theme.h"

#include "audio/sounds.h"

#include "sim/blueprint.h"
#include "sim/build_history.h"
#include "sim/building.h"
#include "sim/deliveries.h"
#include "sim/fleet.h"
#include "sim/ship.h"
#include "sim/tutorial.h"
#include "sim/world.h"

#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ui {

// ---------------------------------------------------------------------------
// Pages and keys (ui_common.cpp)
// ---------------------------------------------------------------------------

// A borderless, transparent window covering the whole display, for a screen's
// contents, plus any `extra` window flags. Pair with ImGui::End().
void BeginFullscreenPage(const char* id, ImGuiWindowFlags extra = 0);
// Stars behind a full-screen page (the menus),
// across the whole display, under every window.
void DrawPageStarfield();

// A number in [0, 1) from `i` and `salt`, the same every frame: for
// effects drawn afresh each frame (star streaks, exhaust particles) that
// give each of their pieces its own place, length and speed.
float Hash01(std::uint32_t i, std::uint32_t salt);

// Text centered horizontally in the current window, at the cursor's height.
void CenteredText(const char* text, ImVec4 color);

// A shortcut key went down this frame, unless the player is typing in a text
// field. (Not WantCaptureKeyboard: with keyboard navigation on, that is set
// whenever any ImGui window has focus, and the screens are ImGui windows.)
bool ShortcutPressed(ImGuiKey key);

// The key that goes with C and V for copy and paste.
#ifdef __APPLE__
constexpr const char* kCtrlName = "Cmd";
#else
constexpr const char* kCtrlName = "Ctrl";
#endif

// ---------------------------------------------------------------------------
// Action keys (ui_keys.cpp)
// ---------------------------------------------------------------------------

// What the player does from the keyboard. Each has a key, which the
// Settings menu rebinds; the mouse and Shift (turn back, x5, building
// settings) stay as they are.
enum class Action {
    Pause,  // put the tool away, close what's open, then pause
    PreviousShip,
    NextShip,
    StarMap,
    Build1,  // the build palette's first nine slots: Build1 + i
    Build2,
    Build3,
    Build4,
    Build5,
    Build6,
    Build7,
    Build8,
    Build9,
    Pick,
    Rotate,
    Copy,
    Paste,
    Undo,
    Blueprints,
    Inventory,  // the player's inventory and hand-crafting
    Encyclopedia,
    KeysList,
    TurnViewLeft,  // the ship view a quarter turn
    TurnViewRight,
    RemoteView,  // look around the fleet away from the player, and back
    PanUp,  // the pan keys are held down
    PanLeft,
    PanDown,
    PanRight,
};
constexpr int kActionCount = static_cast<int>(Action::PanRight) + 1;

// The action's key went down this frame (ShortcutPressed()), with its Ctrl
// or Alt if it has one and not otherwise. Shift doesn't matter.
bool ActionPressed(Action action);
// The action's key is held down, with its Ctrl or Alt if it has one and
// not otherwise (so Ctrl+S, say, never pans). Shift doesn't matter.
bool ActionDown(Action action);
// How far the pan keys (W A S D unless rebound) move a view this frame, in
// screen pixels, to add to its offset: holding "up" brings what's above
// into view. Nothing while a popup (the pause menu, say) is open.
ImVec2 KeyPanDelta();
// The action's key as the player reads it: "M", "Ctrl+C" ("Cmd+C" on
// macOS), "Esc", "?".
const char* KeyName(Action action);

// The Settings menu's list of actions and their keys: click one, then press
// its new key (Escape cancels). `height` tall, scrolling.
void DrawKeyBindings(float height);
// Whether the list is waiting for a new key: Escape is its, then.
bool CapturingKey();

// The Settings menu's pages, the main menu's and the pause menu's alike:
// the first has the volumes and a button to the second, the keyboard
// controls (DrawKeyBindings). Going back is the caller's.
enum class SettingsPage { Main, Keys };
// The heading over `page`.
const char* SettingsHeading(SettingsPage page);
// Draws `page`: its sliders and buttons `button_size.x` wide, the key list
// at most `keys_height` tall. The Keyboard controls button turns to Keys.
void DrawSettingsPage(SettingsPage& page, ImVec2 button_size, float keys_height);

// ---------------------------------------------------------------------------
// The game screen's state (ui_common.cpp). UI-only: the simulation never
// sees any of it.
// ---------------------------------------------------------------------------

// What the player is about to build.
struct BuildUiState {
    std::optional<ItemKind> selected;     // nullopt: nothing, clicks only inspect
    Direction facing = Direction::North;  // for rotatable buildings
    std::string message;                  // why the last click did nothing
    ImVec4 message_color = theme::kBad;
    double message_time = -1.0e9;         // ImGui::GetTime() when it was set
    // The building shown in the inspector (clicked on the grid): the ship
    // it's on (one of a docked group's), its top-left cell, and the building
    // itself, to notice it went away.
    int inspected_ship = 0;
    std::optional<GridPos> inspected;
    const Building* inspected_building = nullptr;
    // The grid cell under the mouse last frame (Q picks what's there), and
    // the ship it's on (of a docked group).
    std::optional<GridPos> hover_cell;
    int hover_ship = 0;
    // How many quarters clockwise that ship is turned on screen (`facing` is
    // as seen on screen: a building placed there faces it turned back).
    int hover_turns = 0;
    // The current left drag: the last cell it went over, and the cells it
    // built on, which a belt drawn round a corner turns to face the new way.
    std::optional<GridPos> drag_last;
    std::vector<GridPos> drag_placed;
    int drag_ship = 0;  // the ship the drag is on (of a docked group)
    bool show_keys = false;  // the keys overlay (?)
    bool show_inventory = false;  // the inventory window (E)
};
extern BuildUiState g_build;

// Docking by clicking ports: the free port clicked first (armed), and the
// port of another ship the mouse is on in the picker, whose ship's group
// shows where it would go.
struct DockUiState {
    std::optional<int> ship;  // armed: this ship's port on `side`
    DockSide side = DockSide::Left;
    std::optional<std::pair<int, DockSide>> preview;  // set each frame by the picker
};
extern DockUiState g_dock;

// Each ship's undo history (Ctrl/Cmd+Z), by ship id; not saved. A change
// the player makes to a ship's buildings touch()es its history first (see
// build_history.h); the game screen commits the open action once nothing is
// held down any more, so a drag, or typing in a field, is one action.
extern std::unordered_map<int, BuildHistory> g_undo;
// Ship `ship_id`'s history.
BuildHistory& History(int ship_id);
// Commits every ship's open action (forgetting the histories of ships no
// longer in the fleet).
void CommitBuildActions(const Fleet& fleet);
// Undoes the last action on ship `ship_id`, saying what was undone,
// or why it couldn't be: what the player doesn't reach through ghosts and
// removal marks.
void UndoBuildAction(World& world, int ship_id);

// How long a message (SetMessage) shows.
constexpr double kMessageSeconds = 3.0;

// A machine's recipe, a collector's target or a sorter's or unloader's
// filter, and whether a machine or collector runs only on the bridge's
// request: what a building of that kind is set to do.
struct BuildingSettings {
    ItemKind kind = ItemKind::TransportBelt;  // the building they came from
    const Recipe* recipe = nullptr;
    std::optional<ItemKind> target;
    std::optional<ItemKind> filter;
    bool has_filter = false;  // a sorter's or unloader's (whose filter may be none)
    bool only_when_requested = false;  // a machine's or collector's
};

// The settings last picked for each kind of building, which new ones of that
// kind start with, and the ones Shift+right-click copied (Shift+left-click
// pastes them).
struct SettingsUiState {
    std::unordered_map<int, BuildingSettings> last;  // by ItemKind
    std::optional<BuildingSettings> copied;
};
extern SettingsUiState g_settings;

// The view onto the build grid: how far in it is zoomed and where it has
// been panned to.
struct Camera {
    bool placed = false;  // false: center on the bridge at the default zoom, next frame
    float cell = 0.0f;    // screen pixels per grid cell
    ImVec2 offset;        // the grid's top-left corner, relative to the canvas's
    bool left_pans = false;   // the current left press, with nothing to build, turned into a drag: it pans
    int turns = 0;        // the view turned this many quarters clockwise (not saved)
    int turn_request = 0; // quarters clockwise to turn it by next frame (keys, buttons)
    // The turn's animation: the view is drawn turned back by `turn_from`
    // (radians, clockwise on screen) when it turns, at `turn_at`
    // (ImGui::GetTime()), easing to where it now is over kTurnSeconds.
    float turn_from = 0.0f;
    double turn_at = -1.0e9;
    // The stars behind the ships: how many quarters clockwise they're
    // turned (as `turns`, but only the player's turns: when docking turns
    // the group's frame under the view, the ships look the same and so do
    // the stars), and how far they've been panned, in pixels in their own
    // (unturned) frame: by the player's panning only, not zooming (which
    // moves `offset` too, to keep the point under the mouse put).
    int sky_turns = 0;
    ImVec2 sky_pan;
    // The ships in view last frame, where they were in it (cells, with the
    // view's shift), and when (ImGui::GetTime()). When ships dock or undock,
    // the group's frame can move or turn under the camera: the next frame
    // keeps one of these ships where it was on screen, and the same way up.
    std::vector<GroupMember> seen;
    double seen_at = -1.0e9;
    // Until then (ImGui::GetTime()), after the group changed, the view eases
    // back over the grid, if it's off it, rather than snapping there.
    double settle_until = -1.0e9;
    // Ships that just left the group in view, drawn drifting away from it
    // and fading out: each one where it was in the view (as `seen` has it,
    // moved into this frame's view), which way it drifts (a unit step, in
    // cells), and when it left.
    struct Departing {
        int id = 0;
        Placement at;
        ImVec2 dir;
        double since = 0.0;
    };
    std::vector<Departing> departing;
};
extern Camera g_camera;

// Mouse-wheel zoom steps multiply the cell size (or the star map's scale) by
// this.
constexpr float kZoomStep = 1.2f;
// How far (in pixels) a left press moves before it pans rather than clicks.
constexpr float kPanDragThreshold = 2.0f;

// What a left click on the grid does: build (the selected item), or copy and
// paste with blueprints.
enum class Tool {
    Build,
    Copy,   // drag a box to copy what's in it
    Paste,  // click to paste the held blueprint
};

// Copying and pasting. The clipboard outlives the game, so copies go from
// one save to another.
struct BlueprintUiState {
    Tool tool = Tool::Build;
    std::optional<GridPos> copy_start;   // where the copy drag started
    int copy_ship = 0;                   // on which ship (of a docked group)
    std::optional<Blueprint> clipboard;  // the last copy
    std::optional<Blueprint> held;       // what Paste pastes, turned as the player turns it
    std::string paste_status;            // why it can't be pasted where the mouse is; empty if it can
    bool show_library = false;           // the Blueprints window
};
extern BlueprintUiState g_blueprints;

// Which ship the game screen shows, and the views onto the others, kept
// while the player looks at another. A docked group shows as one: `current`
// is whichever of its ships was picked.
struct FleetUiState {
    int current = 0;  // ship id; one that isn't there (a new or loaded game): the flagship
    std::unordered_map<int, Camera> cameras;  // by ship id, for the ships not shown
    std::optional<int> renaming;               // the ship whose tab is a name field
    char rename[64] = {};
    bool focus_rename = false;
    // The freight route in a bridge's inspector: the stops as edited (set
    // on the ship whenever they make a route), whose ship they are, and why
    // they don't make one, if they don't.
    std::vector<RouteStop> route_draft;
    int route_draft_ship = 0;
    std::optional<RouteResult> route_error;
    // The Build a new ship window, and the layout picked in it (an index
    // into all_layouts()).
    bool show_build = false;
    std::size_t build_layout = 0;
    // Or a copy of this ship (an id): its layout, its buildings, and with
    // `build_copy_route`, its freight route.
    std::optional<int> build_copy;
    bool build_copy_route = true;
    // Placing the new ship on the grid (the window's "Place it"), like a
    // building: the layout (an index into all_layouts()), the ship building
    // it, and how many times the turn key has turned it at the port the
    // mouse is nearest (0: upright, as its group is seen).
    std::optional<std::size_t> placing;
    int placing_from = 0;
    int placing_turn = 0;
    // A copy of this ship (an id), and whether its route comes too.
    std::optional<int> placing_copy;
    bool placing_copy_route = false;
    // The Shop, where points buy techs and research: a full-screen page in
    // place of the game, which is paused while it's open. What's picked in
    // it, for its details: a tech, or a research line (a Research) and one
    // of its levels.
    bool show_shop = false;
    std::optional<std::size_t> shop_tech;
    std::optional<int> shop_research;
    int shop_level = 0;
    // The ship last scrolled into view in the fleet list (a group's first
    // ship): the one shown scrolls into view when it changes.
    std::optional<int> list_in_view;
    // Remote view: the grid shows `current`'s group however far the player
    // is, panned freely, and building there plans ghosts and removal marks
    // (see ghosts.h). Otherwise it always shows the player's group,
    // following them (see FollowPlayer).
    bool remote = false;
};
extern FleetUiState g_fleet;

// The star map view (M), shown instead of the grid: whether it's up, the
// sector picked on it, and the view onto it.
struct MapUiState {
    bool shown = false;
    std::optional<int> selected;  // a sector index
    bool placed = false;          // false: fit the map in, next frame
    float scale = 1.0f;           // screen pixels per map unit
    ImVec2 offset;                // where home is, relative to the canvas
    bool dragged = false;         // the press on the map became a pan, not a click
    // How far the stars behind the map have been panned, in pixels: by the
    // player's panning only, so zooming (which moves `offset` too, to keep
    // the point under the mouse put) leaves them be.
    ImVec2 sky_pan;
};
extern MapUiState g_map;
// Shows or hides the star map, with a sound when that changes it.
void ShowStarMap(bool shown);

// One page of the encyclopedia: an item (by ItemKind), a tech (an index into
// all_techs()) or a ship layout (into all_layouts()).
struct EncyclopediaEntry {
    enum class Type {
        Item,
        Tech,
        Ship,
    };
    Type type = Type::Item;
    int index = static_cast<int>(ItemKind::IronOre);

    bool operator==(const EncyclopediaEntry&) const = default;
};

// The encyclopedia window (L): the entry on show, the ones seen before and
// after it (back and forward), the list's tab and the search.
struct EncyclopediaUiState {
    enum class Tab {
        Items,
        Techs,
        Ships,
    };
    bool shown = false;
    EncyclopediaEntry entry;
    std::vector<EncyclopediaEntry> back;
    std::vector<EncyclopediaEntry> forward;
    Tab tab = Tab::Items;
    char search[64] = {};
    bool focus_search = false;
    bool scroll_to_top = false;
};
extern EncyclopediaUiState g_encyclopedia;
// Shows the encyclopedia at `entry` (the one on show goes into its history).
void OpenEncyclopedia(const EncyclopediaEntry& entry);
void OpenEncyclopedia(ItemKind kind);
void OpenEncyclopediaTech(std::size_t tech);
// Shows or hides the encyclopedia where it was, with a sound.
void ToggleEncyclopedia();
// The E key: over a building on `ship`'s grid, shows its entry; anywhere
// else, ToggleEncyclopedia().
void LookUpOrToggleEncyclopedia(const Ship& ship);

// The building in the inspector, if it's on `ship` (ship `ship_id`), or null
// (forgetting it if it was removed).
const Building* InspectedBuilding(const Ship& ship, int ship_id);
// Inspects the building covering `p` on ship `ship_id`.
void Inspect(const Ship& ship, int ship_id, GridPos p);
// Inspects ship `s`'s bridge.
void InspectBridge(const FleetShip& s);
// Inspects ship `s`'s bridge, open on its freight route.
void InspectBridgeRoute(const FleetShip& s);

// Back to building (from copying or pasting).
void LeaveBlueprintTool();
// Picks up `blueprint` to paste.
void HoldBlueprint(const Blueprint& blueprint);
// Pick `kind` to build, or put it away if it is already picked.
void ToggleSelected(ItemKind kind);

// Shows ship `id` (its own camera, nothing inspected), with a sound. One in
// the same docked group as the ship shown (`same_view`) keeps the view.
void SwitchToShip(int id, bool same_view = false);
// Shows ship `id` in remote view (the fleet list, [ and ], the star map).
void ViewRemotely(int id);
// Leaves remote view, back to the player.
void LeaveRemoteView();
// Whether the player reaches the cells from `min`, `size` across, of ship
// `ship`: never in remote view, where building plans ghosts.
bool InReach(const World& world, int ship, GridPos min, GridSize size);
// Starts placing a new ship in layout `layout` (an index into
// all_layouts()), built by ship `from`, on the grid (see FleetUiState):
// closes the Build a new ship window and the star map, and puts away what
// was in hand. With `copy`, the ship is a copy of that ship (World::copy_ship),
// given its route too if `copy_route`.
void StartPlacingShip(int from, std::size_t layout, std::optional<int> copy = std::nullopt, bool copy_route = false);
// Picks up a copy of every building on ship `s` (copy_ship) to paste, where
// it was, onto any ship; it goes on the clipboard too.
void CopyWholeShip(const FleetShip& s);
// The ship the game screen shows: the one picked, or the flagship; of a
// docked group, the one whose bridge is active.
FleetShip& CurrentShip(Fleet& fleet);

// Shows `message` over the grid for kMessageSeconds. One in theme::kBad
// (the default) says something failed, and buzzes (audio::Sound::UiError).
void SetMessage(std::string message, ImVec4 color = theme::kBad);
// An item's name in the middle of a sentence: "iron ore".
std::string LowerItemName(ItemKind kind);
// A count with thousands separated: "12,500".
std::string Thousands(int n);
// SetMessage() with why a build or removal didn't happen, and its own buzz
// (audio::Sound::BuildInvalid).
void SetBuildMessage(BuildResult result);

// What the building `b` is set to do, if it has settings (a machine, a
// collector or a sorter).
std::optional<BuildingSettings> SettingsOf(const Building& b);
// Remembers `s` as what new buildings of its kind start with.
void RememberSettings(const BuildingSettings& s);
// Sets the building covering `p` to `s` where it can take them; whether
// anything changed.
bool ApplySettings(Ship& ship, GridPos p, const BuildingSettings& s);
bool SameSettings(const BuildingSettings& a, const BuildingSettings& b);
// The name of what settings set a building to ("Iron plate"), or null for
// none.
const char* SettingsName(const BuildingSettings& s);

// "6x4, 5 buildings".
std::string BlueprintSummary(const Blueprint& blueprint);
// Everything pasting it takes from the inventory, on bare space.
Inventory BlueprintCost(const Blueprint& blueprint);

// ---------------------------------------------------------------------------
// Drawing buildings, items and icons (ui_draw.cpp)
// ---------------------------------------------------------------------------

const char* DirectionName(Direction d);

// Screen-space top-left corner of a grid cell.
ImVec2 CellMin(ImVec2 origin, float cell, GridPos p);
// Screen-space bottom-right corner of a footprint whose top-left cell is at `min`.
ImVec2 FootprintMax(ImVec2 min, float cell, GridSize size);

// A sprite stretched over `min`..`max`, turned from North (as drawn) to
// face `facing`, and faded by `alpha`.
void DrawSprite(ImDrawList* draw, const sprites::Sprite& sprite, ImVec2 min, ImVec2 max,
                Direction facing = Direction::North, float alpha = 1.0f);

// Draws one building over its footprint, whose top-left cell is at `min`
// (cells of side `cell`): its sprite, or a stand-in when it has none. `kind`
// is nullopt for the bridge. `alpha` fades the placement ghost. A belt tunnel
// looks like its entrance unless `tunnel_exit`; a transport or express belt
// takes `belt_shape`. `size` and `facing` are as seen on screen: a building
// that isn't square, its size swapped (its ship's view turned a quarter),
// takes its sideways sprite for its bow pointing `facing` (East or West), and
// one whose bow points South (`facing`), its upside-down sprite.
void DrawBuilding(ImDrawList* draw, ImVec2 min, float cell, GridSize size,
                  std::optional<ItemKind> kind, Direction facing, float alpha, bool tunnel_exit = false,
                  sprites::BeltShape belt_shape = sprites::BeltShape::Straight);

// The shape of a belt at `p` facing `facing` (built there or not), from its
// neighbors: which sides something can send items into it from (see
// Ship::can_send), and whether something does from behind. Whatever the shape, a side's items start at the back edge and
// ride a quarter circle in (see DrawBeltItems), from the middle of that
// side to the middle of the front.
sprites::BeltShape BeltShapeAt(const Ship& ship, GridPos p, Direction facing);

// A thin gauge along the bottom of a building's footprint (`min`..`max`),
// filled to `fraction`; warning-colored when full.
void DrawBufferGauge(ImDrawList* draw, ImVec2 min, ImVec2 max, float cell, float fraction);

// One item, centered on `c`, about `r` across: its sprite, or without one,
// raw resources as round lumps, everything made from them as squares.
void DrawItem(ImDrawList* draw, ImVec2 c, float r, ItemKind kind);

// The items riding a belt whose cell's top-left corner is `min`: position 0
// is its back edge, kBeltLength its front edge. One in from behind rides
// down the middle; one in from the side (at the back edge, as every item
// comes on) along a quarter circle, from the middle of that side to the
// middle of the front. Each starts where it left the cell it came from, so none jumps.
// `facing`: the belt's, as seen on screen.
void DrawBeltItems(ImDrawList* draw, const Conveyor& belt, ImVec2 min, float cell, Direction facing);
// One item in the top-right corner of a building's footprint: the setting
// the building is working to. Skipped when too far out to read.
void DrawCornerItem(ImDrawList* draw, ImVec2 min, ImVec2 max, float cell, ItemKind kind);
// A machine's recipe (its main product, in the top-right corner) and its
// craft progress (a gauge along the bottom).
void DrawMachineStatus(ImDrawList* draw, const Machine& machine, ImVec2 min, ImVec2 max, float cell);
// A collector's target (in the top-right corner) and, while it's gathering,
// how far along its next catch is (a gauge along the bottom).
void DrawCollectorStatus(ImDrawList* draw, const Collector& collector, ImVec2 min, ImVec2 max, float cell);
// The items crossing a junction whose cell's top-left corner is `min`, each
// as far across as it has got.
// `turns`: its ship's turned that many quarters clockwise on screen.
void DrawJunctionItems(ImDrawList* draw, const Junction& junction, ImVec2 min, float cell, int turns);
// The item a router holds, in the middle of its tile.
void DrawRouterItem(ImDrawList* draw, const Router& router, ImVec2 min, float cell);
// A sorter's or unloader's filter item (if any), in the middle of its tile.
void DrawFilterIcon(ImDrawList* draw, std::optional<ItemKind> filter, ImVec2 min, float cell);

// What an icon in a panel shows: an item, a building as built, or
// nothing ("None" in a picker).
struct Icon {
    enum class Type {
        None,
        Item,
        Building,
        Bridge,
    };
    Type type = Type::None;
    ItemKind item = ItemKind::TransportBelt;
};

Icon ItemIcon(ItemKind kind);
// A building as it looks built (the bridge has no item kind).
Icon BuildingIcon(const Building& b);
// What a recipe is shown as: what it makes or, for the recipes named after
// what they do, what goes in.
Icon RecipeIcon(const Recipe& r);
const char* IconName(const Icon& icon);
const char* CategoryName(ItemCategory category);

// An icon filling the square `min`..`max`: its sprite, or a stand-in when
// that is missing.
void DrawIcon(ImDrawList* draw, const Icon& icon, ImVec2 min, ImVec2 max, float alpha = 1.0f);

// ---------------------------------------------------------------------------
// Widgets (ui_common.cpp)
// ---------------------------------------------------------------------------

// Small labels over an icon's corners (null: none).
struct Badges {
    const char* top_left = nullptr;
    const char* bottom_right = nullptr;
};

// A square button `size` across showing `icon`, outlined amber when
// selected, with `badges` and the icon faded by `fade`. Returns true when
// clicked.
bool IconButton(const char* id, const Icon& icon, float size, bool selected, Badges badges = {},
                float fade = 1.0f);
// An icon framed like IconButton, only to look at (and hover).
void IconTile(const Icon& icon, float size, Badges badges = {});
// An unframed icon `size` across; hovering it shows its name.
void IconImage(const Icon& icon, float size);

// Lays icons `size` across out in rows, wrapping at the right edge of the
// space there was when Start() was called. Call Next() before each icon.
struct IconFlow {
    float size = 0.0f;
    float right = 0.0f;       // where rows end, in screen space
    float last_right = 0.0f;  // the previous icon's right edge
    int placed = 0;

    void Start(float icon_size) {
        size = icon_size;
        right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        placed = 0;
    }

    void Next() {
        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        if (placed++ > 0 && last_right + spacing + size <= right)
            ImGui::SameLine(0.0f, spacing);
        last_right = ImGui::GetCursorScreenPos().x + size;
    }
};

// A count short enough for a badge: 950, 12k, 3M.
std::string ShortCount(int n);
// "2 / 4".
std::string Fraction(int have, int need);

// One line about an amount of an item: its icon, then `text` ("3",
// "2 / 4") and `suffix`, in `color`. Hovering the icon shows its name;
// `named` writes the name out after the text too, for tooltips, where
// nothing can be hovered.
void AmountLine(const Icon& icon, const std::string& text, ImVec4 color, bool named, const char* suffix = "");

// The placeable items in the build list: every one unlocked, plus any the
// player carries in their pack and the selected one, in a fixed order, so
// that the first nine, which get the number keys, only move when a tech
// unlocks more or the player picks up a building they haven't unlocked.
std::vector<ItemKind> BuildList(const Pack& pack);

// The bridge's hand-crafting recipe for `kind`, or null if it's only made
// in machines.
const Recipe* HandRecipeFor(ItemKind kind);

// `s` without whitespace at either end.
std::string Trimmed(const std::string& s);
// Whether `text` contains `part`, ignoring case.
bool ContainsIgnoringCase(std::string_view text, std::string_view part);

// A combo box whose closed frame shows `icon` and `text` as its value. Same
// contract as ImGui::BeginCombo (EndCombo() when it returns true).
bool BeginIconCombo(const char* id, const Icon& icon, const char* text);

// Search for a combo's options: a box above them, emptied and focused as the
// popup opens, that hides the options not containing what's typed (ignoring
// case); once something is typed, Enter picks the first one left. The
// options are icon buttons in rows. Only one combo is open at a time, so they
// all share one search.
//
// Call BeginComboSearch() first thing once BeginIconCombo() returns true,
// and EndComboSearch() before EndCombo(). The options in between scroll
// under the box.
void BeginComboSearch();
// Whether the option `label` matches the search. Each one that does must
// then be drawn with ComboSearchOption().
bool ComboSearchShows(const char* label);
// An option the search shows, as an icon button: true, closing the combo,
// when it is clicked, or when it is the first one and Enter was pressed.
bool ComboSearchOption(const Icon& icon, bool selected);
void EndComboSearch();
// Every item as a search option, by category, each under a heading; the
// one picked, if any.
std::optional<ItemKind> ComboSearchItemOptions(std::optional<ItemKind> current);

// ---------------------------------------------------------------------------
// The game screen's parts, which DrawPlaying (ui.cpp) lays out
// ---------------------------------------------------------------------------

// ui_panels.cpp

// The left panel: the build palette (an icon per placeable item with its
// count in the player's inventory: click to build it, right click to
// hand-craft one; then what is selected, its facing and the settings new
// ones get, or while pasting, the blueprint and what it costs), and under
// it, always, the player's craft queue.
void DrawBridgePanel(Fleet& fleet, Ship& ship, float width);
// Hand-crafting: a button per hand-craftable recipe, by what it makes
// (Materials, Components, Buildings), for the inventory window.
void DrawHandCrafting(Pack& pack);
// The top bar's Deliveries button: it can't be clicked, but hovering it
// drops down the war effort's deliveries (scrolling past the screen's
// bottom), every one taken at home: the act's requisitions and the quota
// lines, with picking their goods, and the points to spend. The dropdown
// stays open while the mouse is over it or the button.
void DrawWarButton(World& world, const FleetShip& current);
// The inspector window, while a building is inspected (clicked on the grid;
// Esc, the inventory key or its cross closes it), where it was last moved to and at the size it
// was last resized to (at first, in the middle of the screen): a heading with its picture and name,
// then what it's doing and, in a second column, what can be set: for a
// machine, the recipe picker; for a collector, what it gathers (for both,
// whether they run only on request); for a sorter or an unloader, the filter
// picker; for the bridge, docking and its item requests, and under both
// columns its ship's freight route.
void DrawInspectorWindow(World& world, FleetShip& shown);

// ui_inventory.cpp

// Opens or closes the inventory window.
void ToggleInventory();
// The inventory window, while open (E, or the top bar's button): the
// player's slots, and hand-crafting beside them. Clicking a building in it
// picks it to build.
void DrawInventoryWindow(World& world);
// In the inspector of a bridge or cargo hold, at cell `p` of ship `ship`:
// its slots, and while the player reaches it, theirs beside them, to move
// stacks across by clicking (Shift: every stack of the item; right click:
// half a stack). Its slots are always drawn at full size.
void DrawStorageTransfer(World& world, int ship, GridPos p, const Building& storage);
// How wide DrawStorageTransfer's two grids side by side are.
float StorageTransferWidth();
// In the inspector of a machine or collector, at cell `p` of ship `ship`
// (nothing for any other building): its output buffer's stacks and, while
// the player reaches it, taking them into their inventory by clicking
// (Shift: every one of the item; right click: half a stack) or Take all.
// Nothing goes the other way.
void DrawOutputTransfer(World& world, int ship, GridPos p, const Building& b);
// The lane of a docked port whose pop-over is open (clicking the lane on
// the grid opens it): which way that one lane carries items, and undocking
// its ship. While the mouse is on the Undock button, the ships that would
// leave (set each frame by the pop-over; the grid shows them in red).
struct LaneUiState {
    int ship = 0;
    DockSide side = DockSide::Left;
    int lane = 0;
    std::vector<int> would_leave;
};
extern LaneUiState g_lane;
inline constexpr const char* kLanePopover = "##dock_lane";
// Opens the pop-over for lane `lane` of ship `ship_id`'s port on `side`; it
// must be called where DrawLanePopover is (the ship grid), so ImGui finds it.
void OpenLanePopover(int ship_id, DockSide side, int lane);
// The lane pop-over, while it's open.
void DrawLanePopover(Fleet& fleet);
// What a building is and what it's doing: for the grid's hover tooltip
// (`in_tooltip`, which writes item names out and starts with its picture
// and name) and the inspector window (where hovering an icon shows
// its name, and which draws its own heading).
void BuildingDetails(const Building& b, bool in_tooltip);

// ui_fleet.cpp

// The right panel: building a new ship, then a row per ship (a docked
// group is one) with where it is and how its route stands: a click shows
// that ship, a double-click renames it. Scrolls when they don't all fit.
void DrawFleetPanel(World& world, float width);
// The ship before or after the one shown (`step` -1 or 1), going round.
void CycleShip(const Fleet& fleet, int step);
// Which ships ship `ship` is docked with, for its bridge inspector's
// heading: "Docked: A + B", or "Not docked".
std::string DockedLabel(const Fleet& fleet, const FleetShip& ship);
// A docking port's side, for the player: "left", "right", "top", "bottom".
const char* PortName(DockSide side);
// The freight route, in ship `current`'s bridge inspector: its stops, to
// edit, send it on to, start and stop.
void DrawRouteEditor(World& world, FleetShip& current);
// Where ship `s` is, in a few words: its sector, or where it's bound and
// how long till it gets there.
std::string WhereLabel(const World& world, const FleetShip& s);
// The Build a new ship window: every layout, the one picked drawn with what
// it costs, and building it from the bridge of the ship shown.
void DrawBuildShipWindow(World& world, FleetShip& current);

// ui_shop.cpp

// Opens the Shop (with a sound if it wasn't open), with tech `tech` picked
// if given.
void OpenShop(std::optional<std::size_t> tech = std::nullopt);
// Closes it, with a sound if it was open.
void CloseShop();
// The Shop, filling the game page in place of the game: the whole tech tree
// as a graph, tier by tier (scrolling where it doesn't fit), the research
// lines under it as chains of levels, and the details of what's picked
// beside it, with its Buy button (Enter buys it too).
void DrawShopScreen(World& world);
// The star map (M), filling `avail` in place of the grid.
void DrawStarMap(World& world, const FleetShip& current, ImVec2 avail);

// ui_encyclopedia.cpp

// The encyclopedia window, while it's open: a searchable list of every
// item, tech and ship layout, and the entry picked: what it is, and
// its supply chain (what makes it, what it's used in, what unlocks it, which
// deliveries want it), every icon and name a link to its own entry. `shown`
// is the ship on screen (whose bridge and sector it counts from).
void DrawEncyclopediaWindow(const World& world, const FleetShip& shown);

// ui_war.cpp

// The story screens not shown yet, oldest first: kOpeningStory for a new
// game's opening briefing, kTutorialIntro and kTutorialOutro for the
// tutorial's, otherwise the war_acts index of an act done; and the game
// they follow: a new or loaded game shows none for the acts done before it
// started.
constexpr int kOpeningStory = -1;
constexpr int kTutorialIntro = -2;
constexpr int kTutorialOutro = -3;
struct StoryUiState {
    const Progress* progress = nullptr;
    int seen_act = 0;  // Progress::act() as last seen
    std::vector<int> queue;
    double shown_at = 0.0;  // when the one at the front came up (ImGui::GetTime())
    bool opening = false;   // ShowOpeningBriefing(): queue it for the next game followed
    bool tutorial_intro = false;  // ShowTutorialIntro(): queue it, first, for the next game followed
};
extern StoryUiState g_story;
// Queues a story screen for each act just done (since last called), and
// for a new game, its opening briefing (after the tutorial's intro, in a
// new tutorial).
void FollowActs(const Progress& progress);
// Queues a story screen of its own (kTutorialOutro), after any queued.
void QueueStoryScreen(int screen);
// The story screen at the front of the queue, over the whole game screen
// (a modal: nothing else takes the mouse). The opening: the first act's
// name and briefing. An act done: ACT COMPLETE, its report, and the next
// act's briefing; after the last act, VICTORY, that the game is won, and
// the epilogue. The tutorial's intro, and its outro, which can also leave
// for the main menu. Its main button (or Enter, Space or Escape) takes it
// away. Returns whether the player asked for the main menu.
bool DrawStoryScreen();

// ui_tutorial.cpp: the tutorial's checklist panel, and the outline round
// the part of the UI that its current task introduces. The simulation
// (sim/tutorial.h) knows nothing of any of it.

// A part of the UI a task can outline: never anything on the ship view
// itself. Widgets report where they are each frame (TutorialAnchor);
// ui_tutorial.cpp picks, for the task under way, the first of a list of
// them (best first) that was reported.
struct AnchorId {
    enum class Kind {
        TopBarShop,
        TopBarMap,
        TopBarDeliveries,
        TopBarInventory,
        PaletteSlot,         // `item`
        CraftItem,           // `item`: its hand-craft button, in the inventory window
        InspectorRecipe,
        InspectorTarget,
        InspectorOnRequest,
        InspectorRequests,
        InspectorRoute,
        InspectorRequestsButton,  // the bridge inspector's button to its requests
        InspectorRouteButton,     // the bridge inspector's button to its freight route
        ShopTech,            // `index`: the tech
        ShopBuy,             // `index`: the tech picked
        MapSector,           // `index`: the sector
        MapJump,             // `index`: the sector picked
        MapAddToRoute,
        FleetBuildShip,
        BuildShipLaunch,
        HintBar,
    };
    Kind kind = Kind::HintBar;
    int index = -1;
    ItemKind item = ItemKind::Count;

    bool operator==(const AnchorId&) const = default;
};
// Records the last widget's rectangle (as much of it as isn't clipped) as
// where `id` is this frame.
void TutorialAnchor(const AnchorId& id);
// Records `min`..`max` (clipped to the window's clip rectangle) as where
// `id` is.
void TutorialAnchorRect(const AnchorId& id, ImVec2 min, ImVec2 max);
// Whether the tutorial outlines `id` this frame. In the anchors it wants,
// an index of -1 means any.
bool TutorialWants(const AnchorId& id);
// What the player did, which only the UI sees, for the tutorial (sent to
// the World at the end of the frame; nothing in a normal game).
void TutorialSignalUi(TutorialSignal signal);
// The player picked sector `sector` on the star map.
void TutorialSectorSelected(int sector);
// The player tried a jump, or a placement, that failed so.
void TutorialJumpFailed(JumpResult result);
void TutorialBuildFailed(BuildResult result);
// How far right of the grid's left edge what sits in its top-left corner
// (the star map's sector panel, the docking picker) starts, to keep clear
// of the checklist panel: 0 while it isn't shown.
float TutorialPanelInset();
// Once a frame, first thing while playing: follows the tutorial (queuing
// the outro once it's finished) and works out what to point at.
void BeginTutorialFrame(World& world);
// The checklist panel, over the grid's top-left corner (`grid_min`), under
// `banners_h` of banners there. Hidden in a normal game, and once finished.
void DrawTutorialPanel(World& world, ImVec2 grid_min, float banners_h);
// Once a frame, last thing while playing: sends the World what the player
// did and runs its checks, then, with `overlay`, draws the outline round
// what the task under way introduces, over everything.
void EndTutorialFrame(World& world, bool overlay);
// Leaving a game: the next starts afresh.
void ResetTutorialUi();

// ui_grid.cpp

// The build grid of ship `shown` and the ships docked with it, side by side
// (Fleet::group_view), filling `avail`: the hull and buildings, and building,
// removing, copying and pasting with the mouse, on whichever ship is under
// it.
void DrawShipGrid(World& world, int shown, ImVec2 avail);
// Plays the drone's beams over a building just built (blue) or removed
// (red): the footprint `size` at cell `at` of
// ship `ship`. Building and removing are instant; the beams only show it.
void AddBuildBeam(int ship, GridPos at, GridSize size, bool removal);

// ui_blueprints.cpp

// The Blueprints window (B, or Blueprints in the top bar): the blueprints
// saved in `dir`, to paste, rename, delete or copy as text, and saving the
// clipboard into it or importing a blueprint copied as text.
void DrawBlueprintLibrary(const std::filesystem::path& dir);

// ---------------------------------------------------------------------------
// Sounds (ui_sound.cpp)
// ---------------------------------------------------------------------------

// Plays `sound` for something the player just did (at `gain`, see
// audio::Play). The mouse press it came during (or ended) then plays no
// generic click (see PlayFrameSounds in ui.h), so a button that does
// something sounds as that, not a click as well.
void PlayUi(audio::Sound sound, float gain = 1.0f);
// ImGui::Checkbox, sounding the switch on or off.
bool SoundCheckbox(const char* label, bool* v);
// The effects and music volume sliders, each `width` wide (the settings).
void VolumeSliders(float width);
// Plays the sounds of `events`, what happened in `world` since the last
// frame (World::take_events), as heard from the ship on screen. Call once a
// frame while playing, the game over or not.
void PlayEventSounds(const World& world, const std::vector<Event>& events);

}  // namespace ui
