# Pixel art style guide

The sprites in `assets/sprites/` are drawn by the Python in this folder.
Read this before drawing a new one, and match the sprites already there.

## Running it

    python3 tools/pixelart/build.py --preview /tmp/pixelart     # all sprites
    python3 tools/pixelart/build.py --only Gear --preview /tmp/pixelart

It writes the PNGs into `assets/sprites/` and three previews: `sheet.png`
(every sprite), `zoom.png` (a small factory at 24, 48 and 72 px per cell,
filtered the way the game does) and `items.png` (each item on a belt, in a
panel and at 4x). Run `make` to embed the new PNGs, and `make test` to check
every sprite is there and the right shape.

## Sizes

- Buildings: 32 art px per cell, footprint from `footprint_of`
  (`src/sim/building.cpp`). Saved at 2x: 64 px per cell.
- Items: 16x16 art, saved at 4x: 64x64. Fill about 14x14, leaving at
  least a 1 px margin.
- On screen a cell is 24 px at default zoom and 72 px at most, with
  bilinear filtering and no mipmaps; an item on a belt is about 10 px.
  Judge every sprite in `zoom.png` and `items.png`, not only at 4x.

## Look

- Dark industrial sci-fi that matches the UI (`src/ui/ui_theme.h`):
  gunmetal plating, bevels, rivets, amber hazard accents, on a near-black
  backdrop. Any color is allowed if it sits well with the UI;
  `colors.py` has named colors to reuse.
- Light from the top left. Lit edges top and left, shadows bottom and
  right. Shadows go cool, highlights warm (`kit.shade` does this).
- Outlines: `OUTLINE` (the UI's `kBevelDark`), 1 art px, round every
  building footprint and every item.
- No letters or numbers in the art.

## Buildings

- Seen straight down. Each sits on its own bevelled, outlined base plate
  covering its footprint (`base_plate` in `buildings_production.py`).
- The game draws a status badge or the machine's output item over the
  top-right corner (about 10x10 art px), so put nothing there that the
  building needs to be recognized. Keep corner details symmetric anyway (all
  four rivets, all four braces): a missing one looks like a mistake. A machine's buffer gauge
  is drawn across the bottom, 0.1 to 0.2 of a cell up.
- One big signature shape that reads at 24 px per cell (the collector's
  yellow intake ring, the refinery's tanks and green sight glass), then
  smaller detail that only shows when zoomed in (bolts, grilles, lights).
- Belts, belt tunnels and unloaders rotate (`is_rotatable`), so they face
  North and are lit evenly left and right.
- Tiers share a body and differ in trim (for example Fabricator Mk1, Mk2,
  Mk3 with 1, 2, 3 amber stripes).

## Items

- A slight three-quarter view: a top face and a darker front face
  (`shapes.slab`), lit from the top left.
- A 1 px `OUTLINE` all round (`Canvas.outline`).
- At 10 px only the silhouette and main color survive, so each item needs a
  distinct shape and main color. Ores are lumps (`shapes.lump`), plates
  and bars are slabs, components are the object itself.

## Building icons

`build.py` makes each building's item icon (`items/<ItemId>.png`) from its
built sprite, shrunk to fit 64x64. To draw one by hand instead, register an
`@item` with the building's name: a drawn icon wins.

## Code

- One module per family in `sprites/`; register each sprite with
  `@building(name, w, h)`, `@item(name)` or `@player(name)` (the
  player's drone, 32x32 art, into `player/`; `registry.py`). The name is the
  file name: the item's `ItemKind` enumerator, or `Hull`, `Bridge`,
  `BeltTunnelEntrance`, `<Belt><Shape>`, `Drone<Tilt>` (see [Sprites](../../docs/assets.md#sprites)).
- Shared parts go in `kit.py` (pixels and passes) or `shapes.py` (bigger
  shapes) rather than being copied between sprites.
- Keep sprites deterministic: seed any randomness.
