# Controls, undo and blueprints

## Controls

- **Escape**: back to the main menu (from the save list or the credits). In
  the game it first puts away the copy / paste tool, then closes what's
  open, one at a time (in the Shop, the encyclopedia looked up from there,
  then the Shop; then Build a new ship,
  the encyclopedia, the inspector, the keys
  overlay, the star map, the
  Blueprints window), then leaves remote view, and then opens the pause menu, whose Main menu saves
  the game. The pause menu's settings set the effects and music volumes and
  rebind the keys.
- **W A S D** (hold): walk the player (see [The player](design.md#the-player));
  in remote view, and on the star map, pan instead.
- **V**: remote view (see [Remote view](design.md#remote-view)), of the
  ship shown; again, back to the player. In remote view, building plans
  ghosts and right click marks buildings for removal.
- **Left click / drag**: build the selected item on the grid, within the
  player's reach and from their inventory; otherwise it's planned as a
  ghost, built when they come (see [Ghosts](design.md#ghosts-and-removal-marks)). A quick drag
  leaves no gaps, and belts drawn by dragging face the way the drag goes,
  turning at corners. Belt tunnels go down one per click, showing what they
  would link to.
- **Left click a building**: inspect it (in a window that keeps where you
  move it and how you size it); pick a machine's recipe, a collector's target or a sorter's,
  unloader's item, a docking port's lane, and whether a machine or collector runs only while the
  bridge requests it. Inspecting the bridge shows only its slots and the
  player's (see below), under which ships it's docked with, and three
  buttons over them: Copy buildings, and Requests and Freight route, each
  opening its own screen in the same window (its item requests, to change,
  remove or add to; its ship's route), with Back to return to the slots.
  New machines, collectors, sorters,
  unloaders start with the settings last picked for their kind (but always run, not
  only on request).
- **Right click / drag**: remove buildings within the player's reach and refund them (not the bridge
  or the engines, which are part of the ship's layout); out of reach, mark them for removal
  (right click a marked one to clear its mark). Takes ghosts away anywhere.
- **Shift + right click a building**: copy its settings (recipe, target or
  filter, and running only on request). **Shift + left click / drag**: paste them onto each building
  that can take them.
- **Right click an item in the build palette**, or click it under
  Hand-craft in the inventory window (E): hand-craft one (Shift: 5), from
  the player's inventory. The craft queue is always at the bottom of the
  left panel.
- **Inspecting a bridge or cargo hold within reach**: its slots beside the
  player's, always at full size (the window grows to fit them). Click a stack to move it across (Shift: every one of that
  item; right click: half the stack); Take every building, Take all and
  Put all in move everything that fits.
- **Inspecting a machine or collector within reach**: click a stack of its
  output to take it (Shift, right click and Take all as above); nothing
  can be put in.
- **Mouse wheel**: zoom the grid (about the cursor; on the player's
  group, about the point the view follows, which eases after the
  player's drone).
- **Left drag with nothing selected to build**: pan the grid, in remote
  view and on the star map (the player's own view stays on them). With
  an item selected, a left drag builds.
- **M**: the star map; click a sector for its details, and to jump the
  ship shown there; hover a ship's marker for its name, and click it to
  close the map and show that ship in remote view. W A S D or drag to
  pan, mouse wheel to zoom.
- **, / .**: turn the view of the ship (or docked group) shown a quarter
  left / right (or the arrow buttons at the grid's top-right corner); it
  swings round in a quick animation.
- **[ / ]**: show the previous / next ship of the fleet in remote view (or
  click its row in the fleet panel; double-click a row to rename the ship).
- **1–9**: pick the item to build. The palette lists every building
  unlocked, plus any the player carries that isn't, in a fixed order
  (faded when the player has none), so the keys stay put: what a bridge
  holds never adds or moves one. **R** / **Shift+R**: turn what's being built (or a
  blueprint being pasted) clockwise / back.
- **Q** over a building: pick it to build, facing the same way and with its
  settings for new ones. **Q** anywhere else, or the selected item's key or
  icon again: build nothing, so left clicks only inspect.
- **?** (the / key), or Keys in the top bar: every control, in a list. The
  bar under the grid shows the keys that do something right now.
- **Ctrl+C** (Cmd+C on macOS): copy; drag a box over what to copy, and the
  copy is picked up to paste. **Ctrl+V** (Cmd+V): pick up the last copy.
  While pasting: **left click** pastes, **R** turns it, **right click**,
  **Escape** or **Q** puts it away (see Blueprints).
- **Ctrl+Z** (Cmd+Z): undo the last build action on the ship shown (see
  Undo).
- **B**, or Blueprints in the top bar: the Blueprints window (saved
  blueprints, the clipboard, import and export).
- **E**, or Inventory in the top bar: the inventory window, the player's
  slots and hand-crafting; clicking a building in it picks it to build.
  While a building is inspected, E closes the inspector instead.
- **L**: the encyclopedia; over a building on the grid, its entry.
- **Accent Grave**: the debug menu, while playing: pause and single-step the
  simulation, give the bridge items, charge the thrusters,
  nearly run the sector out (20 of each left), complete any open delivery, give currency, grant any
  tech for sale, and the Dear ImGui demo
  window (widget reference).
- **F2**: the ImPlot demo window.

  These two developer windows are only in development builds: a plain
  `make` has them, release builds (`make app`, the `macOS app` workflow's
  `.dmg`) leave them out, through `DEV_TOOLS=0` in `Makefile.common`.

## Undo

Ctrl+Z (Cmd+Z on macOS) undoes the last build action on the ship shown,
and again for the one before (up to 200 of them a ship, kept until the game
is left; not saved). An action is one gesture: a click or a drag that built,
removed, planned ghosts or marked buildings (belts turned round corners
included), a blueprint paste, a Shift-drag of settings, or one change in
the inspector (a recipe, a collector's target, a filter, running only on
request, the bridge's item requests).

Undoing puts the setup back, not the items, and never waits on the player.
What it built comes down where they reach it (refunded, with what it held,
as a removal is) and is marked for removal where they don't. What it removed
goes back where they reach it and have it (paid for again from their
inventory, empty, with its settings), and as a ghost elsewhere. The ghosts
it planned go (and those built since come down or are marked, as above),
and its marks are cleared. The message says what's left to walk to. Only
while the ship still stands as the action left it: if a building it touched
has been destroyed or changed since, or something now stands in the way,
nothing changes, the message says why, and that action is skipped, so the
next Ctrl+Z goes on to the one before.

## Blueprints

Copy part of the ship (Ctrl+C, or Cmd+C on macOS, then drag a box over it)
and paste it elsewhere (click; Ctrl/Cmd+V picks the last copy up again).
A copy holds the buildings in the box with their settings — machine
recipes, collector targets, sorter and unloader filters and whether machines
and collectors run only on request — but never the
items in them, nor the hull (the ship's layout fixes that). A building
partly inside the box comes whole; the bridge and the engines never come. R
turns a copy while pasting.

"Copy buildings" (in a bridge's inspector) copies the whole of a ship: every building on it. Pasted, it
goes where it was, on whichever ship is under the mouse (every layout sits
centered on the grid alike), so a hauler set up once can be laid out again
on an empty one; it doesn't turn. Saved in the Blueprints window, it keeps
its place ("ship_x" and "ship_y" in its text).

Pasting plans every building as a ghost (see
[Ghosts](design.md#ghosts-and-removal-marks)), which the player builds as
they reach them, from anywhere and with nothing in hand. It's all or
nothing: the ghosts go down only if every one fits, on hull and clear of
buildings and other ghosts; otherwise nothing changes, the pieces in the
way show red, and the message says why. An identical building or ghost
already in place counts as done. A recipe not unlocked yet is left unset
when the ghost is built.

The Blueprints window (B) keeps copies by name, in a library every game
shares, in the `blueprints/` folder next to `saves/` (see [Saves](saves.md)). Each
blueprint can be copied to the system clipboard as text — one line of JSON,
in the save format's style — to share, and "Import text" adds one from the
clipboard. A library file holds exactly that text.
