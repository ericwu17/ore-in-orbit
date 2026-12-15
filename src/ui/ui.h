// ui.h — the screens main.cpp draws. src/ui/ is the only code that knows
// Dear ImGui exists; what its files share among themselves is in
// ui_internal.h.
//
// These functions draw one screen each, once per frame. The simulation layer
// knows nothing about them.
#pragma once

#include <filesystem>
#include <map>
#include <string>

class World;

// Which screen the app is showing. main.cpp owns it; the screens switch it.
enum class Screen {
    MainMenu,
    SaveSelect,
    Playing,
    Credits,
    Settings,
};

// What the save list, or the main menu, asks main.cpp to do: it owns the
// World, so it starts the game (and switches to Screen::Playing) itself.
struct SaveSelectResult {
    enum class Action {
        None,
        NewGame,
        Load,
        StartTutorial,     // a new tutorial, in place of the one in progress
        ContinueTutorial,  // the one in progress
    };
    Action action = Action::None;
    std::filesystem::path path;  // Load: the save to load
    std::string name;            // NewGame: what the player named it
};

// The title screen: the game's name and the Play / Tutorial / Settings /
// Credits buttons. Play opens the save list. Tutorial starts the tutorial,
// saved in `tutorial_path`, or, with one in progress there, opens a page
// offering to continue it or start it over. `message` is shown under the
// buttons (why starting the tutorial failed: main.cpp puts it there).
SaveSelectResult DrawMainMenu(Screen& screen, const std::filesystem::path& tutorial_path, std::string& message);

// The save list: New game, and per save Load (or double-click), Rename,
// Copy and Delete; Back or Escape returns to the menu. New game opens a page
// asking for the new world's name (Start begins it, Back returns to the
// list). Rename, copy and delete happen here, in the saves folder
// `saves_dir`. `message` is shown under the buttons (why the last action
// failed): main.cpp puts load and new-game errors in it, and it is cleared
// each time the screen opens.
SaveSelectResult DrawSaveSelect(Screen& screen, const std::filesystem::path& saves_dir, std::string& message);

// The credits page: the libraries and fonts the game is built with. Back or
// Escape returns to the menu.
void DrawCredits(Screen& screen);

// The settings page: rebinding the action keys (the pause menu has the same
// list). Back or Escape returns to the menu.
void DrawSettings(Screen& screen);

// The action keys the player rebound, as settings.json keeps them (action
// name -> key; see persistence/settings_file.h). Load them once, at start;
// after a frame where TakeKeyBindingsChanged() says they changed, save
// KeyBindingsToSave(), which leaves out the keys still at their defaults.
void LoadKeyBindings(const std::map<std::string, std::string>& saved);
std::map<std::string, std::string> KeyBindingsToSave();
bool TakeKeyBindingsChanged();

// The game itself: the ship build grid and the build palette, copying and
// pasting, and the blueprint library (kept in the folder `blueprints_dir`).
// Escape opens the pause menu (Resume, Settings, or Main menu), and sets
// `paused` while it is open: main.cpp doesn't step the simulation then.
void DrawPlaying(Screen& screen, World& world, bool& paused, const std::filesystem::path& blueprints_dir);

// Whether the game screen is showing a full-screen story screen (the
// opening briefing, an act done, or the game won): main.cpp doesn't step
// the simulation then, as while paused.
bool StoryScreenShowing();
// Whether the Shop is open: it takes the whole game screen, and main.cpp
// doesn't step the simulation then, as while paused.
bool ShopShowing();
// A new game has just started: its first frame opens on the story screen
// with the first act's briefing.
void ShowOpeningBriefing();
// A new tutorial has just started: before the first act's briefing, the
// tutorial's own intro.
void ShowTutorialIntro();

// What the debug menu asks of the frame loop, which steps the simulation.
struct DebugControls {
    bool sim_paused = false;  // don't step the simulation in real time
    int ticks_to_step = 0;    // step this many ticks next frame, paused or not
};

// The frame's own sounds (ui_sound.cpp): the music, a click for a press on
// any widget that played no sound of its own, and typing ticks. Call once a
// frame, after drawing the screen.
void PlayFrameSounds();

// The developer windows, on any screen (development builds only: does nothing
// when ORE_DEV_TOOLS is 0, as in release builds): GraveAccent toggles the debug menu (shown
// while playing: pause and single-step the simulation, give yourself items,
// charge the thrusters, complete deliveries, and the ImGui demo window), F2 the ImPlot demo window.
void DrawDevWindows(Screen screen, World& world, DebugControls& debug);
