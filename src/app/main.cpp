// main.cpp — application bootstrap and frame loop (SDL3 + OpenGL3).
//
// Structure copied from imgui/examples/example_sdl3_opengl3, with the
// simulation and UI calls plugged into the frame loop:
//   1. poll events          (SDL -> ImGui backends)
//   2. advance simulation   (while playing; fixed timestep: exactly
//                            kTicksPerSecond per second)
//   3. build UI             (immediate mode: re-describe every frame),
//                            then play its sounds (ui.h, audio/audio.h)
//   4. render               (ImGui draw data -> OpenGL)
//
// The game being played is saved to its file (persistence/save_slots.h)
// when leaving it for the menu, when the window closes, and every
// kAutosaveSeconds of play; but never once its fleet is lost, so the last
// save is still there to try again from.
//
// This file is shared by all platforms (macOS, Linux, Windows). The only
// platform-specific piece is the macOS key press-and-hold tweak, which lives
// in platform_macos.mm behind ApplyMacOSTweaks().

#ifdef __APPLE__
#include "app/platform_macos.h"
#endif

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"

#include "app/app_icon.h"
#include "audio/audio.h"
#include "persistence/save_slots.h"
#include "persistence/settings_file.h"
#include "sim/game_types.h"
#include "sim/world.h"
#include "ui/sprites.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <utility>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>  // in the file with main(): SDL's entry point where a platform needs one (Windows)
#include <SDL3/SDL_opengl.h>

#ifdef _WIN32
#include <windows.h>  // SetProcessDPIAware()
#endif

// Advance the simulation at a FIXED timestep: the game ticks 60 times per
// second no matter what the display refresh rate is (60/120/144 Hz all work).
// Real time since the last frame goes into an accumulator; whole ticks are
// drained from it.
static void step_world(World& world, float delta_time, float& tick_accumulator)
{
    constexpr float kSecondsPerTick = 1.0f / (float)kTicksPerSecond;
    tick_accumulator += delta_time;
    // After a long hitch, don't try to catch up forever.
    if (tick_accumulator > 0.25f)
        tick_accumulator = 0.25f;
    while (tick_accumulator >= kSecondsPerTick)
    {
        world.advance_tick();
        tick_accumulator -= kSecondsPerTick;
    }
}

// The volumes the settings file holds.
static audio::Volumes volumes_of(const Settings& settings)
{
    return {.effects = settings.effects_volume, .music = settings.music_volume};
}

// Seconds of play between autosaves.
constexpr float kAutosaveSeconds = 60.0f;

// The game being played, and the save file it goes to.
struct Session
{
    World world;
    std::filesystem::path save_path;
    std::string name;
    float unsaved_seconds = 0.0f;  // of play since the last save
};

static void save_session(Session& session)
{
    std::string error;
    if (!write_save_file(session.save_path, session.name, session.world, error))
        printf("Error: saving \"%s\": %s\n", session.name.c_str(), error.c_str());
    session.unsaved_seconds = 0.0f;
}

// Starts the game the save list (or the main menu) asked for: a new one
// (saved at once, so it is in the list from now on) or a saved one; or a
// new tutorial (saved at once in `tutorial_path`, in place of the one in
// progress) or the one in progress. On failure, `error` says why and
// `session` is unchanged.
static bool start_session(Session& session, const SaveSelectResult& request, const std::filesystem::path& saves_dir,
                          const std::filesystem::path& tutorial_path, std::string& error)
{
    if (request.action == SaveSelectResult::Action::StartTutorial)
    {
        Session fresh{World::tutorial_game(), tutorial_path, "Tutorial"};
        if (!write_save_file(fresh.save_path, fresh.name, fresh.world, error))
        {
            error = "Couldn't start the tutorial: " + error;
            return false;
        }
        session = std::move(fresh);
        return true;
    }
    const std::filesystem::path& load_path =
        request.action == SaveSelectResult::Action::ContinueTutorial ? tutorial_path : request.path;
    if (request.action == SaveSelectResult::Action::NewGame)
    {
        const std::optional<std::filesystem::path> path = new_save_path(saves_dir, error);
        if (!path)
            return false;
        // Each new game gets its own star map.
        const std::uint64_t map_seed = (static_cast<std::uint64_t>(std::random_device{}()) << 32) ^ std::random_device{}();
        const std::string name = request.name.empty() ? next_default_name(list_saves(saves_dir)) : request.name;
        Session fresh{World{map_seed}, *path, name};
        if (!write_save_file(fresh.save_path, fresh.name, fresh.world, error))
            return false;
        session = std::move(fresh);
        return true;
    }
    std::optional<LoadedSave> loaded = load_save_file(load_path, error);
    if (!loaded)
    {
        error = "Couldn't load " + load_path.filename().string() + ": " + error;
        return false;
    }
    session = Session{std::move(loaded->world), load_path, std::move(loaded->header.name)};
    return true;
}

// The app takes no command-line arguments, but main keeps this signature:
// where SDL_main.h supplies the entry point (Windows), it renames main to
// SDL_main(int, char*[]) and calls that, so a parameterless main would not
// build there.
int main(int, char**)
{
    // Setup SDL
#ifdef _WIN32
    ::SetProcessDPIAware();
#endif
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        printf("Error: SDL_Init(): %s\n", SDL_GetError());
        return 1;
    }

    // Select GL version + let the backend select a GLSL version
#if defined(__APPLE__)
    // GL 3.2 Core + GLSL 150
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);  // always required on Mac
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
    // GL 3.0 + GLSL 130
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

    // Create window with graphics context
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    float main_scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (main_scale <= 0.0f)  // 0 on failure
        main_scale = 1.0f;
    // Created hidden and shown once centered, so it never flashes elsewhere.
    const SDL_WindowFlags window_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_Window* window = SDL_CreateWindow("Ore in Orbit", (int)(1280 * main_scale), (int)(800 * main_scale), window_flags);
    if (window == nullptr)
    {
        printf("Error: SDL_CreateWindow(): %s\n", SDL_GetError());
        return 1;
    }
    SetAppIcon(window);

#ifdef __APPLE__
    ApplyMacOSTweaks();  // disable the press-and-hold accent popup
#endif

    SDL_GLContext gl_context = SDL_GL_CreateContext(window);
    if (gl_context == nullptr)
    {
        printf("Error: SDL_GL_CreateContext(): %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_MakeCurrent(window, gl_context);
    SDL_GL_SetSwapInterval(1);  // enable vsync
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(window);

    // Persistence: the window layout (imgui.ini), the settings (settings.json:
    // the volumes, the UI scale and the rebound keys), the saves/ folder and the
    // blueprints/ folder (the blueprint library, shared by every game), and
    // the tutorial's game (tutorial.json, not in the save list) live
    // in SDL's per-user app-data directory (SDL_GetPrefPath takes an org and
    // an app name — created if needed):
    //   macOS:   ~/Library/Application Support/OreInOrbit/OreInOrbit/
    //   Linux:   ~/.local/share/OreInOrbit/OreInOrbit/
    //   Windows: %APPDATA%\OreInOrbit\OreInOrbit
    // ImGui's default IniFilename is relative to the working directory, which we don't want.
    char* pref_path = SDL_GetPrefPath("OreInOrbit", "OreInOrbit");
    const std::string pref_dir = pref_path ? pref_path : "";
    SDL_free(pref_path);
    const std::string ini_path = pref_dir + "imgui.ini";  // must outlive the ImGui context
    const std::filesystem::path saves_dir = std::filesystem::path(pref_dir) / "saves";
    const std::filesystem::path blueprints_dir = std::filesystem::path(pref_dir) / "blueprints";
    const std::filesystem::path settings_path = std::filesystem::path(pref_dir) / "settings.json";
    const std::filesystem::path tutorial_path = std::filesystem::path(pref_dir) / "tutorial.json";

    // Sound (audio/audio.h): without a device the game just runs silent.
    audio::Init();
    Settings settings = read_settings_file(settings_path);
    audio::SetVolumes(volumes_of(settings));
    audio::Volumes saved_volumes = audio::GetVolumes();
    LoadKeyBindings(settings.key_bindings);

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = ini_path.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    // Setup the font, Dear ImGui / ImPlot styles and DPI scaling, times the
    // player's UI scale (ui_theme.h)
    ui::theme::ApplyTheme(main_scale, settings.ui_scale);
    // The item and building sprites (ui/sprites.h)
    ui::sprites::Load();

    // Setup Platform/Renderer backends
    ImGui_ImplSDL3_InitForOpenGL(window, gl_context);
    ImGui_ImplOpenGL3_Init(nullptr);

    // Our state: which screen is up, and the game being played (the whole
    // simulation, which the frame loop below steps forward at a fixed tick
    // rate while playing, and its save file). The save list starts or loads
    // one.
    Screen screen = Screen::MainMenu;
    bool paused = false;  // the pause menu is open over the game
    DebugControls debug;  // the debug menu's own pause and single-stepping
    Session session;
    std::string save_list_message;  // why the last new game / load failed
    std::string main_menu_message;  // why starting or continuing the tutorial failed
    float tick_accumulator = 0.0f;
    const ImVec4 clear_color = ui::theme::kBackdrop;  // the dark steel behind every screen

    // Main loop
    bool done = false;
    while (!done)
    {
        // 1. Poll and handle events (inputs, window resize, etc.)
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT)
                done = true;
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window))
                done = true;
        }

        // Start the Dear ImGui frame, at the UI scale the Settings menu last
        // asked for.
        ui::theme::ApplyPendingUiScale();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        // 2. Advance the simulation (fixed timestep, see step_world), and
        //    autosave now and then. The debug menu can hold it still and
        //    step it a tick at a time instead. Not while the Shop is open:
        //    shopping pauses the game.
        if (screen == Screen::Playing && !paused && !StoryScreenShowing() && !ShopShowing())
        {
            if (!debug.sim_paused)
                step_world(session.world, io.DeltaTime, tick_accumulator);
            for (; debug.ticks_to_step > 0; --debug.ticks_to_step)
                session.world.advance_tick();
            session.unsaved_seconds += io.DeltaTime;
            if (session.unsaved_seconds >= kAutosaveSeconds)
                save_session(session);
        }

        // 3. Build this frame's UI: the current screen, then the developer
        //    windows on top.
        const Screen previous_screen = screen;
        switch (screen)
        {
        case Screen::MainMenu:
        case Screen::SaveSelect:
        {
            // Either screen may start a game: the main menu, the tutorial.
            std::string& message = screen == Screen::MainMenu ? main_menu_message : save_list_message;
            const SaveSelectResult request = screen == Screen::MainMenu
                                                 ? DrawMainMenu(screen, tutorial_path, message)
                                                 : DrawSaveSelect(screen, saves_dir, message);
            if (request.action != SaveSelectResult::Action::None)
            {
                if (start_session(session, request, saves_dir, tutorial_path, message))
                {
                    if (request.action == SaveSelectResult::Action::StartTutorial)
                        ShowTutorialIntro();
                    if (request.action == SaveSelectResult::Action::NewGame ||
                        request.action == SaveSelectResult::Action::StartTutorial)
                        ShowOpeningBriefing();
                    screen = Screen::Playing;
                    tick_accumulator = 0.0f;
                }
            }
            break;
        }
        case Screen::Playing:  DrawPlaying(screen, session.world, paused, blueprints_dir); break;
        case Screen::Credits:  DrawCredits(screen); break;
        case Screen::Settings: DrawSettings(screen); break;
        }
        DrawDevWindows(screen, session.world, debug);
        PlayFrameSounds();
        // The volumes changed (in the Settings menu): saved once the slider
        // is let go, not on every step of the drag. A key rebound or a new
        // UI scale (applied when its slider is let go): saved right away.
        const audio::Volumes v = audio::GetVolumes();
        const bool volumes_changed =
            (v.effects != saved_volumes.effects || v.music != saved_volumes.music) && !ImGui::IsAnyItemActive();
        const float ui_scale = ui::theme::UiScale();
        if (TakeKeyBindingsChanged() || volumes_changed || ui_scale != settings.ui_scale)
        {
            settings.effects_volume = v.effects;
            settings.music_volume = v.music;
            settings.ui_scale = ui_scale;
            settings.key_bindings = KeyBindingsToSave();
            std::string error;
            if (!write_settings_file(settings_path, settings, error))
                printf("Error: saving the settings: %s\n", error.c_str());
            saved_volumes = v;
        }
        if (previous_screen == Screen::Playing && screen != Screen::Playing)
        {
            save_session(session);
            debug = {};  // the next game starts running
        }

        // 4. Rendering
        ImGui::Render();
        int display_w, display_h;
        SDL_GetWindowSizeInPixels(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(clear_color.x * clear_color.w, clear_color.y * clear_color.w, clear_color.z * clear_color.w, clear_color.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    // Closing the window mid-game keeps it.
    if (screen == Screen::Playing)
        save_session(session);

    // Cleanup
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ui::sprites::Unload();  // after the renderer freed its texture
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    audio::Shutdown();

    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
