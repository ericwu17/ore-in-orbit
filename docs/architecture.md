# Code layout

One directory per layer under `src/`; includes name their layer
(`#include "sim/world.h"`).

- `src/sim/` — pure simulation, no SDL/imgui/OpenGL, so the tests can link
  it headless.
  - `game_types.h` — `Tick` and the tick rate (60 per real second),
    `GridPos`, `GridSize`, `Direction`, and `ItemKind` (what the inventory
    holds) with each item's name and id (`items.cpp`).
  - `building.h/.cpp` — the `Building` class hierarchy (`Bridge`,
    `Collector`, `Conveyor`, `Machine`, ...), the bridge's item requests
    and running only on them (`product_of`), each kind's footprint
    (`footprint_of`, e.g. 2x2 collectors), the collectors' rates and buffers
    (`CollectorSpec`), belts (`Conveyor`, `Tunnel`), unloaders and the
    storage they take from, providers, docking ports, machines and which recipes they run, the
    `make_building` factory and `Inventory` (the bridges', the cargo
    holds' and the player's, in slots of `stack_size` each, and building
    buffers, with no limit).
  - `recipes.h/.cpp` — every `Recipe` (inputs, outputs, time, the
    `CraftCategory` of machine that makes it, and whether the player can
    hand-craft it); a building's cost is the recipe that makes its item.
  - `ship.h/.cpp` — `Ship`: the build grid (its layout's hull, and
    buildings stored at their top-left cell), placement / removal rules,
    the starting ship, linking belt tunnels, and moving items between
    neighboring buildings each tick; its collectors take what they catch
    out of the reserves of the sector it's in.
  - `player.h/.cpp` — `Player`: the ship they stand on and where, in
    `kPlayerUnits` per cell; walking (across docked ports, never off the
    hull) and how far they reach (`reaches`). `World` owns one, and walks
    it each tick the way the UI last asked (`set_walk`), and moves items by
    hand between their pack and a bridge or cargo hold in reach
    (`take_items`, `put_items`), or out of a machine's or collector's
    output buffer (`take_items`).
  - `ghosts.h/.cpp` — `Plans`: a ship's ghosts (planned buildings, as
    blueprint pieces) and removal marks, where they can go, pasting a
    blueprint as ghosts (`paste_ghosts`), and what they lack. Each
    `FleetShip` keeps one; `World::carry_out_plans` builds and removes
    them where the player reaches, every `kPlanTicks`.
  - `pack.h/.cpp` — `Pack`: the player's inventory (`kPlayerSlots`), which
    every ship builds from (`Ship::stock`), and their hand-crafting queue.
    `Fleet` owns it.
  - `ship_layout.h/.cpp` — the `ShipLayout`s a ship is built in: each one's
    hull, bridge and engines, its cost, and the tech that unlocks it.
  - `sector.h/.cpp` — the `StarMap` of `Sector`s (links, what's left to
    gather, what the player knows of each), generating it
    from a seed (with the safe sectors around home), and how much of each resource home and the other sectors
    start with.
  - `reserves.h` — the raw resources, and how much of each home and the
    other sectors start with (`kHomeReserves`, `kSectorReserves`).
  - `rng.h` — `Rng`: a small random number generator whose whole state is
    one number, so saves keep it.
  - `blueprint.h/.cpp` — `Blueprint`: copying part of a ship (buildings
    and their settings), turning it, and pasting it all or nothing (each
    piece checked by `Ship::can_place` against the ones before it,
    `PlannedChanges`).
  - `build_history.h/.cpp` — `BuildHistory`: a ship's undo history, each
    action kept as what it changed at each building's top-left cell
    (before and after, as blueprint pieces, with the ghosts and removal
    marks it changed), and undoing the last one, all or nothing: with the
    ship's `Plans` and the player's reach, what they don't reach through
    ghosts and marks.
  - `war.h/.cpp` — the war effort's story and tables: the acts (briefing,
    report, requisitions) and the quota lines.
  - `tutorial.h/.cpp` — the tutorial (`Tutorial`, which a tutorial
    `World` carries): its steps and their tasks, each done by a check on
    the world or by a signal from the UI (`TutorialSignal`), the step under
    way, grants, the target sector, and the one-off hints.
  - `deliveries.h/.cpp` — the deliveries Home asks for (the acts'
    requisitions, and the quotas, sized to what's earned and what the map
    has left), the techs (price, what each comes after, what it unlocks), the
    levelled research lines, and
    `Progress`, the fleet's way through them (the deliveries posted so far
    and how far along each is, the goods picked for each quota line, currency to spend and earned all game, techs
    bought, research levels; every bridge shares one), which gates hand-crafting and machine
    recipes.
  - `tech_tree_layout.h/.cpp` — where the Shop draws the tech tree: each
    tech's card in its tier's column, and each "comes after" an arrow
    routed through the gaps on tracks of its own, so no two run along each
    other or through a card (pure geometry, tested headless).
  - `fleet.h/.cpp` — `Fleet`: the player's ships (`FleetShip`: an id, a
    name, a `Ship` and the sector it's in), the `Progress` they share,
    building a new ship in a layout (`launch`), docks between ships and
    their lanes (`dock`, `cross_docks`), docked groups (`group`,
    `settle_groups`, which also points every ship's stock at the pack), what providers take
    (`limit_providers`), and their passing it straight on to deliveries
    (`link`).
  - `world.h/.cpp` — `World`: owns all state (the star map and the
    fleet), `advance_tick()` steps it; jumping between sectors and what the
    map shows.
  - `encyclopedia.h/.cpp` — the encyclopedia's entries: for each item,
    building, tech and ship layout, where it sits in the supply chain.
  - `events.h` — what just happened (`Event`: cargo landed,
    a delivery complete...), which `World` records in an `EventLog` each tick for
    the UI to take (`take_events()`) and play sounds for.
- `src/persistence/` — save files, also headless (the tests link it). The
  simulation knows nothing about saving beyond a `friend struct SaveAccess`
  in each class with private state to save.
  - `save_file.h/.cpp` — the save format, a JSON document: a header (name,
    when, play time) and the whole `World` (the star map, every ship of the
    fleet, the shared delivery progress and the cargo in
    flight), with items, directions and recipes written by name, and loading
    that checks everything (a bad save is refused with a reason, never
    trusted).
  - `save_slots.h/.cpp` — the saves folder: listing, writing (atomically,
    via a temporary file), loading, renaming, copying and deleting saves.
  - `blueprint_file.h/.cpp` — blueprints as one-line JSON strings (checked
    like saves) and the blueprint library folder.
  - `json_io.h/.cpp` — the JSON pieces saves and blueprints share: items,
    directions and recipes by name, and checked reading.
  - `files.h/.cpp` — atomic writes, numbered file names and deleting, for
    both folders.
  - `settings_file.h/.cpp` — the player's settings (the volumes and key bindings), kept in
    `settings.json`.
- `src/ui/` — the only code that knows Dear ImGui exists.
  - `ui.h` — the `Screen` enum and the per-screen draw functions
    `main.cpp` calls each frame.
  - `ui_internal.h` — what the UI files share behind `ui.h`: the game
    screen's UI-only state (what's selected, the camera, the clipboard,
    the ship shown, the star map view) and the common helpers and widgets.
  - `ui.cpp` — the game screen (`DrawPlaying`): the top bar and its panels
    laid out, the hint bar, banners and message toasts, the Keys window and the pause
    menu.
  - `ui_grid.cpp` — the build grid, with its zoom / pan camera (one per
    ship, easing after the player's drone on their group, free in remote view), the drone
    (gliding after the player, tilted the way it flies), its build and removal beams and its
    reach: building, removing, copying and pasting with the mouse,
    and the ghosts and removal marks it plans (drawn over the buildings, and counted in a corner).
  - `ui_panels.cpp` — the left panel (the build palette over the craft
    queue, both the player's), hand-crafting, the war effort's tracker, and
    the inspector window (a bridge's: its slots, or its Requests or
    Freight route screen).
  - `ui_inventory.cpp` — slot inventories on screen: the inventory window
    (E: the player's slots beside hand-crafting), a bridge's or cargo
    hold's slots beside the player's in its inspector, to move stacks, and
    a machine's or collector's output there, to take from.
  - `ui_shop.cpp` — the Shop: the full-screen tech tree, the research
    chains under it, and the details of what's picked.
  - `ui_war.cpp` — the story screens: a new game's opening briefing, and
    each act done; the tutorial's intro and outro.
  - `ui_tutorial.cpp` — the tutorial's checklist panel, and the outline
    round the part of the UI its task under way introduces (widgets report
    where they are each frame as anchors).
  - `ui_encyclopedia.cpp` — the encyclopedia window.
  - `ui_keys.cpp` — the action keys the player rebinds, and the Settings
    menu's list of them.
  - `ui_fleet.cpp` — the fleet panel (right), the Docking part, the Build a new ship window, and the star map.
  - `ui_blueprints.cpp` — the Blueprints window.
  - `ui_menus.cpp` — the main menu (and its tutorial page), save list and credits.
  - `ui_debug.cpp` — the debug menu (Accent Grave) and the ImPlot demo window (F2).
  - `ui_common.cpp`, `ui_draw.cpp` — the shared state and widgets, and
    drawing buildings, items and icons (from their sprites, or stand-ins).
  - `ui_theme.h/.cpp` — the dark, industrial look: the palette, ImGui /
    ImPlot styles, the embedded fonts (Chakra Petch, and Silkscreen for
    headings and numbers) and the widget kit: pixel-art frames, buttons and
    icons drawn in code (no textures), window decoration, framed panels,
    progress bars, key caps and collapsible headings. Every color comes from
    here.
  - `sprites.h/.cpp` — the embedded sprites (see [Sprites](assets.md#sprites)), packed into
    one atlas texture at startup and looked up by item or building.
  - `ui_sound.cpp` — what plays when (see [Sounds](assets.md#sounds)): the player's actions'
    sounds (`PlayUi`), the simulation's events as heard from the ship on
    screen, the generic click, the music and the volume sliders.
- `src/audio/` — playing sounds through an SDL audio stream on the default device.
  - `sounds.h` — every sound effect and music track, by name (header-only
    and headless: the tests check each has its file).
  - `playlist.h` — the music's shuffle (header-only, tested headless).
  - `audio.h/.cpp` — a small mixer: decoding the embedded WAVs, the music
    (songs fading in and out) under any
    number of effects, the volumes.
  - `embedded_sounds.h/.cpp` — the embedded WAV files, by path (in their
    own file: they're large).
- `src/app/` — `main.cpp` (window, GL context, screen switching,
  fixed-timestep loop, the game being played and when it is saved), the
  embedded app icon, and the macOS-only startup tweak.
- `tests/` — the headless tests, one binary per `test_*.cpp` (`make
  test`), linked against `src/sim/` and `src/persistence/` only (and the
  header-only `src/audio/sounds.h`).
- `assets/` — the app icon (`logo.png`), the sprites and the sounds.
- `tools/` — `build_sdl.sh` (see [Building](building.md)), `macos/make_app.sh` (the
  `.app`), `pixelart/` and `make_placeholder_sprites.py` (see
  [Sprites](assets.md#sprites)),
  `make_sounds.py` (see [Sounds](assets.md#sounds)), `home_reserves_model.py` (see
  [Running out](design.md#running-out)), `balance/` (the balance analysis: tables from the
  game's data, ground truth from the real `World`, a whole-game model and
  sensitivity sweeps, linked against `src/sim/` and built into `build-balance/`
  by `make balance`, never by the default build; see `tools/balance/README.md`)
  and `delete-claude-branches.sh` (deletes local `claude/*` branches;
  `--dry-run` lists them first).
- `imgui/`, `implot/` — Dear ImGui and ImPlot, as git submodules.
- `third_party/` — vendored single headers: nlohmann::json (saves,
  blueprints and settings) and stb_image (decoding the icon and sprites).
