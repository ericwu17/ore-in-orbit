# Sprites and sounds

## Sprites

Every building and item is drawn from a PNG in `assets/sprites/`:

- `items/<ItemId>.png` — the icon of every item, buildings included
  (square), shown in the palette, cargo, crafting panels and pickers.
- `buildings/<ItemId>.png` — how each building looks built on the grid,
  plus `buildings/Bridge.png`, `buildings/Hull.png` (one cell of hull) and
  `buildings/BeltTunnelEntrance.png` (`BeltTunnel.png` is a tunnel's exit).
- `buildings/<Belt><Shape>.png` — a transport or express belt as the belts
  feeding it shape it, facing North like the straight one: `CurveLeft` /
  `CurveRight` (fed from that side only: it turns the corner), `SideLeft` /
  `SideRight` / `SideBoth` (fed from behind and that side, or both) and
  `Merge` (from both sides, not behind), e.g. `TransportBeltCurveLeft.png`.
  The shape comes from every neighbor that can send items in (belts,
  unloaders, machines, collectors, routers, fed junctions and
  sorters).
  Items on them follow the shape: round the corner, or in from the side.
  A side's items always start at the back edge and ride the curve in, so
  they take as long to cross whatever feeds the belt from behind.
  Its shape is the building's footprint (2:3 for the 2x3 ion thruster, 1:1
  for a 2x2 collector), drawn facing **North**; the game turns belts to face
  the way they point.
- `buildings/<ItemId>Sideways.png`, `<ItemId>SidewaysWest.png` and
  `<ItemId>UpsideDown.png` — a building that isn't square, as it looks with
  its ship turned a quarter (its bow pointing East or West: 3:2 for the ion
  thruster) or half way round (its bow pointing South: 2:3), so the
  thruster's bells always flare toward the stern.
  The game never turns the sprite of a building that doesn't face a way
  (only belts, tunnels, unloaders and docking lanes turn), so a turned view
  shows the same art, and a non-square one needs these drawings (lit from
  the top left like every sprite, not turned or mirrored copies).
- `player/Drone<Tilt>.png` — the player's drone, square: level
  (`DroneLevel.png`) or tilted toward one of the eight ways it can fly on
  screen (`DroneNorth`, `DroneNorthEast`, `DroneEast`, ... `DroneNorthWest`).
  The game picks the one nearest the way the drone is gliding, and draws
  its shadow and hover in code.

`<ItemId>` is the item's enumerator in `src/sim/game_types.h`, as saves
write it (`IronPlate`, `AsteroidCollector`). Any resolution works as long
as the shape is right; the placeholders are 64 px per cell.

The PNGs are embedded into the executable, like the logo and the font: to
try new art, replace the file and run `make` again (adding or deleting a
sprite also triggers a rebuild). A sprite that is missing or misshapen is
reported at startup and drawn as a plain stand-in shape, and `make test`
names it.

The pixel art is drawn by code in `tools/pixelart/` (Python 3, Pillow and
numpy): `python3 tools/pixelart/build.py` renders every sprite into
`assets/sprites/`, buildings at 32 art px per cell, items at 16x16 and the
drone at 32x32, scaled up with nearest neighbor to 64 px per cell and 64x64. A building's item icon
is its built sprite shrunk to fit. `tools/pixelart/STYLE.md` describes the
style and how to add a sprite. For a new item or building with no art yet,
`tools/make_placeholder_sprites.py` (Python 3 and Pillow) writes a lettered
placeholder; it only writes the sprites that are missing, so it never
overwrites real art (`--force` regenerates them all, art included).

## Sounds

`assets/sounds/` holds the game's sound effects and background music, as
16-bit mono WAV, embedded into the executable like the sprites (add, change
or delete one and run `make` again).

- `sfx/<name>.wav` (44.1 kHz) — one per event that wants audio feedback,
  named by group: `ui_*` (clicks, toggles, panels, errors), `build_*`
  (placing, removing, rotating, can't-place, blueprints), `game_*` (crafting,
  deliveries, new ships, jumps, the star map).
- `music/<name>.wav` (32 kHz) — four calm tracks, each a seamless loop:
  `cold_orbit` (A minor, 96 bpm, cold and steady), `ice_drift`
  (E minor, 84 bpm, chiming bells, the quietest), `deep_core` (D Dorian,
  104 bpm, plucked and busy) and `far_beacon` (C minor, 88 bpm, a lonely
  beacon pinging into echo). `src/audio/sounds.h` gives each how many
  times its loop plays as one song (twice: about a minute and a half).

All of them are synthesized from scratch by `tools/make_sounds.py` (Python 3
and NumPy), in the sprites' cold, hard, retro style: pulse and saw
oscillators, chip noise, pitch sweeps, resonant filters and bit crushing.
Effects are leveled by loudness, quieter for the ones heard constantly. Like
the sprite script it only writes the files that are missing, so it never
overwrites real audio; `--force` regenerates them all, and `--only NAME...`
regenerates just the ones named. Its output is the same on every run.

What plays when:

- The music plays on every screen, shuffled (each plays once before
  any repeats, never the same twice in a row): each song fades in over
  three seconds and fades out over its last six, and the next follows
  straight away.
- The player's own actions have their sounds: placing (belts more lightly),
  removing and turning buildings, a click that can't build, pasting a
  blueprint, opening the star map, switching ships, sending cargo, building
  a ship, queueing a hand-craft, the
  pause menu, and any message saying something failed. Any other button or
  widget pressed just clicks, and typing in a text field ticks.
- What happens in the game is heard as it happens: the business of the
  ship on screen (cargo landing, its engines charged, its jumps) and,
  wherever it happens, a delivery complete.

A sound started again within 45 ms is dropped, so a belt dragged across the
grid sounds once rather than as a roar. The effects and
music volumes (in the pause menu) are kept in `settings.json`, next to
`saves/`. Without an audio device the game runs silent.

To add a sound: add it to `tools/make_sounds.py`, run it, list it in
`src/audio/sounds.h` (`make test` fails until the two agree), and play it
with `ui::PlayUi()` for a player's action, or from `CueFor()` in
`src/ui/ui_sound.cpp` for a new simulation event (`src/sim/events.h`).

## Store screenshots

`steam/screenshots/` holds the Steam store page's screenshots (1920x1080
PNGs). Its `README.md` says what each one shows and how they were taken.
They aren't built into the game.
