# Ore in Orbit

A new game, in early development: a factory built on the hull of a ship,
then a fleet of them, out across a hostile star map.

C++20, SDL2, Dear ImGui (OpenGL3), ImPlot, and nlohmann::json (vendored in
`third_party/nlohmann/`, for save files): a fixed-timestep simulation driven
from the frame loop, with a themed UI. Runs on macOS, Linux and Windows.

## Build & run

The top-level `Makefile` detects the host OS and includes the matching
per-platform makefile (`Makefile.macos` / `Makefile.linux` /
`Makefile.windows`), so a bare `make` works everywhere. Those only set the
platform's compiler, libraries and extra sources; the source lists and every
rule live in `Makefile.common`. `make test` builds and runs the headless
tests (one binary per `tests/test_*.cpp`).

macOS:

```sh
brew install sdl2
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

`make app` packages it as `build/Ore in Orbit.app`, with SDL bundled inside
(`tools/macos/make_app.sh`). Unlike a plain `make`, which stays unoptimized
for debugging, the app is an `-O2` build (made separately in `build/release/`). Built against Homebrew's SDL, that bundle only
runs on your macOS version or newer. The `macOS app` GitHub Actions workflow
builds SDL from source (`tools/macos/build_sdl.sh`) to make an app for macOS
11 and later on Apple Silicon, and uploads it as `Ore-in-Orbit.dmg` (`make dmg`
locally): download it from the run's Artifacts, open it, and drag the app to
Applications. It's ad-hoc signed, not notarized, so macOS blocks the first
launch: allow it in System Settings > Privacy & Security > Open Anyway.

Linux:

```sh
sudo apt install build-essential libsdl2-dev libgl-dev   # (or your distro's equivalent)
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

On NixOS, run `nix-shell` first instead of installing the packages:
`shell.nix` provides SDL2 and the GL / X11 / Wayland libraries SDL loads at
runtime.

Windows (MSYS2, from the "MSYS2 MinGW 64-bit" shell — not plain cmd):

```sh
pacman -S mingw-w64-x86_64-toolchain mingw-w64-x86_64-SDL2 mingw-w64-x86_64-make
git submodule update --init   # Dear ImGui, ImPlot
mingw32-make && ./ore-in-orbit.exe
```

## How it plays

So far there is a main menu (Play, Credits); Play opens the list of saved
games, to start a new one or carry on with one.

### The ship

A game is a ship built on a 128x128 square grid. Every ship has a layout,
which fixes its hull's shape and size, its 6x6 bridge and its ion thrusters
(engines), all centered on the grid; a game starts with a Skiff, the
smallest. Every building (asteroid collectors, transport belts, machines)
needs hull under it, and the hull never grows. Everything placed comes out of
the bridge's inventory, and removing it gives it back (with anything stored
inside it). The bridge can hand-craft the simpler items, to get started.

### Belts and machines

Each collector is aimed at one raw resource (iron ore, copper ore, silica or
carbon; the tractor array can also gather iridium ore) and gathers it at a set rate into an internal buffer, stalling when it
is full, or when what it's aimed at has run out in its sector (see Running
out, under the star map). As in Mindustry
there are no inserters: buildings put their output straight onto neighboring
belts (or into neighboring buildings that take it), and belts carry items
into whatever they point at, the bridge included. Machines craft the recipe
the player picks for them, and collectors gather what the player aims them
at (click one on the grid).

The bridge keeps item requests (click it on the grid): how many of an item
to keep in its inventory. Any machine or collector can be set to run only
while the bridge requests what it makes (a collector's target, a machine's
recipe's product): while the bridge has fewer than it asks for, it runs, and
once it has them it goes on standby (dimmed on the grid), finishing the craft
under way but starting no other; with nothing requested, it stays off. It
still takes ingredients and hands on what it made. Only the bridge's own
inventory counts, not cargo holds or what's on the belts. It's off unless
set: new machines and collectors always run.

The belt blocks work as in Mindustry too: filter sorters route items by kind
(the one picked for it goes straight through, the rest turn left or right),
and reverse sorters the other way round (the one picked turns, the rest go
straight); junctions let two belt lines cross, each item leaving by the side
opposite the one it came in by; routers pass each item on to their other
three sides in turn.

Unloaders are how items leave storage: an unloader faces a way, like a belt,
and takes items out of the bridge or the cargo hold behind it into whatever
is in front of it (a belt, a machine, a weapon, another hold), one every
1/6 of a second, as fast as a transport belt carries them. It takes only the
item picked for it, or with none every item the storage holds, in turn,
skipping those the front won't take. One with no bridge or hold behind it is
outlined in amber.

Belt tunnels work as in Factorio: they carry a line underground, under
anything, and come in pairs. A tunnel links up by itself with the nearest one
ahead of it facing the same way, up to 5 cells off (4 between them), so a row
of them pairs off from the back; whichever is behind is the entrance. They run
as fast as an express belt. An exit takes no items of its own (not from its
sides, nor through its mouth): it only puts out what comes through the
tunnel, onto the cell in front of it. A tunnel with no exit (outlined in
amber) takes items and holds on to them, and those on their way when an exit
goes wait for the next.

### The war effort: deliveries, currency and the shop

Home is at war. The pirate clans are pushing in from the outer sectors, and
Home's War Office turns to the factory-ship for everything its guard needs.
Every delivery is taken at Home, and every one goes to the front; Home is
marked on the star map with a green diamond while it has a delivery open (a
hollow one while every one there waits on a tech). Hover it on the map to
see what it asks for, how much is in, and what it pays. Mining elsewhere
means hauling the goods home.

There are two kinds of delivery, both listed in the War effort section of
the right panel:

- Requisitions, told in six acts, written out by hand: First pickets,
  Raider season, Holding the line, The drydocks, Iridium and The flagship.
  Each act opens with a briefing from the War Office and posts its two or
  three requisitions at once (picket hull plating, armor plate, gun
  platforms, fire control, iridium armor, the flagship's keel...), to make
  in any order. Each act asks for more, and for parts needing later techs,
  than the one before (about 5, 10, 16, 24, 35 and 50 currency a
  requisition); one asking for something locked waits for its tech. Once
  every requisition of an act is made, its after-action report comes in and
  the next act opens, announced in a banner over the grid.
- Standing quotas, from the start and for good: each line of goods asks for
  one quota at a time, the next posted as soon as the last is made. Fleet
  yards takes iron and what's made from it (plates, gears, steel, frames)
  and iridium plates; Munitions copper, glass, focus crystals, silicon,
  plastic and the ammunition of weapons the fleet has found; Signals corps
  (from when Raider season is done) circuits, advanced circuits and
  processors. Never fuel cells, the fleet's jump fuel. Each quota aims to
  pay 6 currency plus twice the square root of all the currency deliveries
  have paid so far, up to 60 (1,500 raw resources). The quotas keep
  currency coming between acts, and once the last act is done the war goes
  on through them.
  - Goods: left to pick its own, a quota asks for its line's most advanced
    good you can make, with the one before it in the line beside it (so the
    yards go from gears and plates to steel, frames, then iridium, as the
    techs come). The list shows the next quota's goods ("Next quota: ...",
    marked "new goods" when they change), so there's time to get a line
    ready. "Pick goods..." keeps a line on one good of your choosing
    instead (or lets it pick again): the quota now changes at once if
    nothing has been delivered toward it, otherwise the next one does.
  - Running out: no quota takes more than a quarter of a fresh sector's
    reserves of any ore, nor more than a tenth of what the whole map has
    left of it (though always up to 10 currency's worth, while it lasts, so
    the last quotas aren't tiny). Once the map is down to a few quotas'
    worth of an ore, quotas picking their own goods turn to goods made from
    others, and one of goods from it says so; once every good is short, to
    the one with the most left. A quota the map can no longer fill is made
    up again, if nothing was delivered toward it yet; otherwise it says so.

The War log (L, or the button above the grid) keeps the War Office's
briefings and after-action reports, the latest first, and marks what's new.

Bring a ship home, belt the goods into a provider on it, and the provider
hands them straight over, 12 a second, and they're used up. A provider
holds nothing: it only takes what the deliveries still want, and what
requesters there are ready for, so a surplus of one part waits on the belts
and can't keep out another.

Each delivery made pays out currency (a placeholder name, set in one place
in `deliveries.h`): one for every 25 raw resources its goods take. Currency
buys techs and research in the Shop (the button beside Map, or from the deliveries list;
no sector to visit), and techs unlock recipes and bigger ship layouts.
Locked recipes show greyed out, marked with the tech that unlocks them
("T2"), and a delivery asking for something locked waits for its tech.

Fuel cells (pressed from carbon in a fabricator) and providers are there
from the start (a new game has one provider ready to place, and more can
be hand-crafted), so the first deliveries can be made at home from the
start, and the first jump is for ore home runs short of.

The techs are a wide tree of cheap ones (5 to 50 currency each), so there's
a choice at every step; the Shop lists them tier by tier, with what each
is for and the deliveries waiting on it.

- Tier 1, open from the start: Steelworks (steel), Sorting (filter and
  reverse sorters, routers), Unloading (unloaders, belt tunnels) and Optics
  (focus crystals, the burst laser's ammunition).
- Tier 2: Refining (the refinery, plastic, silicon) and Structures
  (structural frames), after Steelworks; Logistics (express belts, cargo
  pods), after Steelworks and Sorting.
- Tier 3: Microelectronics (advanced circuits), after Refining.
- Tier 4: Shipwright (ship starter packs, the Hauler), Fabrication
  (Fabricator Mk2), Tractor beams (tractor arrays), Shielding (shield
  projectors) and Requesters (also after Logistics), each after Structures
  and Microelectronics.
- Tier 5: Iridium refining (iridium plates, from the ore only tractor arrays
  gather), after Tractor beams; Frigate hull, after Shipwright and
  Shielding.
- Tier 6: Processors, after Microelectronics and Iridium refining.
- Tier 7, the capstones: Starforge (Fabricator Mk3), after Fabrication and
  Processors; Carrier hull, after Frigate hull and Processors.

Every tech costs 375 currency in all. The acts' requisitions pay 360 in
all; the quotas the rest, and keep paying after, up to 60 a quota, until
the map's ore is gone. A player who makes every delivery they can, and buys
the cheapest tech they can afford, has made every act and bought the whole
tree after about 18 rounds of them.

What's left goes on levelled research, listed first in the Shop: lines
bought again and again, each level 10% better and half again as dear as
the last (from 40 currency, up to level 30), each opened by a tech:

- Mining yield (after Tractor beams): collectors and tractor arrays
  gather faster.
- Assembly (after Fabrication): furnaces, fabricators and refineries
  craft faster.
- Gunnery (after Shielding): the fleet's weapons do more damage.

A player who buys the cheapest research they can has about ten levels of
each by the time the map runs dry.

### The fleet

The player commands a fleet. "Build a new ship...", in the right panel's
Fleet section, opens a window to pick a layout and build a ship in it from
the bridge of the ship on screen: it takes a ship starter pack (unlocked by
the "Shipwright" tech) and the layout's cost, in raw and processed
resources. The layouts, smallest first: Skiff (from the start), Hauler (from
"Shipwright"), Frigate ("Frigate hull") and Carrier ("Carrier hull"); bigger
ones have more engines.

Every ship keeps running while another is on screen; the tabs above the grid
(or `[` and `]`) switch between them, and double-clicking a tab renames that
ship. Deliveries are the fleet's: what any ship's providers deliver counts,
the currency is shared, and a recipe unlocked is unlocked on every ship. "Send cargo..." moves items
from one bridge's inventory to another's, between ships in the same sector:
each 50 items use up a cargo pod, and they land 5 seconds later.

For bulk, providers and requesters (the Requesters tech) link ships with no pods:
set a requester to an item, and belt that item into a provider: the
provider passes it straight on to a requester for it in its sector, on any
ship of the fleet, its own included, which puts it out to its neighbors as
a machine does. A provider holds nothing: it takes an item only when a
requester in its sector is ready for it (each holds up to 20 waiting to go
out) or a delivery there still wants it, and the rest waits on the belts. Each moves 12 items a second, as fast as an
express belt carries them; more pairs move more. A requester with no item
set is outlined in amber.

A ship can also be a supplier (inspect its bridge and tick "Supply ships
in this sector"; its tab then shows "(S)"): once a second, it sends
the other ships in its sector what their bridges request and don't have,
from what its own bridge holds beyond its own requests, in cargo pods of
its own, as above. Cargo already on its
way counts toward a request, so it isn't sent twice, and the bridge's
inspector shows it as incoming. With more than one supplier there, the one
with the most of an item to spare sends it (the oldest, on a tie). Pods go
full: a part-filled one goes only once it covers everything asked for, or
after waiting 10 seconds for more. A supplier short of pods says so, and
sends only what the pods it has can carry.

#### Freight routes

A ship can be given a freight route ("Freight route..." in the Fleet
section, or "Add to this ship's route" on a sector's map card): up to 8
stops in sectors on the map, each with a condition for leaving it: wait so
many seconds, wait until the ship holds at least so many of an item, or
until it holds at most so many. What it holds is counted in its bridge and
cargo holds. Started, it runs round them on its own, like a train: it waits
out each stop, then heads for the next, jump by jump through the sectors
between (the fewest jumps), each as soon as its thrusters are charged, on
the fuel cells in its bridge. It doesn't jump out of a fight. Its tab shows
"(R)", the map draws its route in teal with the stops numbered, and the
Route window and Fleet section say where it's at ("at Tauos Expanse, 120
Iron ore aboard, till 500 Iron ore aboard"). Jumping it by hand stops it.

The route only moves the ship: what it carries is loaded and unloaded by
the buildings on board, as for any ship. A miner can be its own hauler
(collectors belting into its bridge, then unloaders into a provider at
home), or a hauler can stand by a miner and pull from its providers with
requesters. More haulers on the same route move more: copy the ship.

### The star map

Beyond home lies a star map of sectors (M, or the Map button above the grid),
a new one for each game, each with a threat, growing with the distance from
home. Home and the six sectors nearest it (its neighbors, then theirs) are
safe: no threat and no enemy ships. A sector a ship has been to is visited;
it and its neighbors show on the map, with their resources and threat.

#### Ore geography

Home is the fleet's harbor, not its mine: it holds a starter stock (2,500
iron ore, 600 copper ore, 500 silica, 1,000 carbon, no iridium), enough for
the first acts and the first jumps, and no more. Every other sector has one
field: a rich deposit of one raw resource, holding twice a sector's usual
reserves (21,000 iron ore, 3,600 copper ore, 3,300 silica, 5,100 carbon or
3,000 iridium ore), which collectors gather 50% faster there. Now and then
it has a minor ore beside it, at the usual reserves (10,500, 1,800, 1,650,
2,550 or 1,500). Nothing else: a collector aimed at what a sector lacks
stalls there. Iron and copper never share a sector, so a circuit takes ore
from two places. The safe sectors have a field each of iron, copper, silica
and carbon between them (and a second iron and carbon); iridium fields lie
out among the threatened sectors, two at least on every map. The map card
and the sector's tooltip name its field.

So a factory has to bring ore together from several places, and the way to
do that, and to grow it, is freight: ships that run routes between the
fields and the factory, like trains (see Freight routes, under The fleet).

#### Running out

Every sector's resources run out. Each holds so many of each raw resource
(the map shows how many are left, in amber once under a fifth), and every
catch a collector makes there takes one; ships in the same sector share
them. When one is gone it's gone for good: collectors aimed at it there
stall (outlined in amber), and the game says so. When a field runs dry, it's
the miners that move, not the factory.

(`tools/home_reserves_model.py` modelled home's old amounts, from when home
had every ore; it hasn't been redone for the starter stock.)

Travel itself costs little: a skiff's jump takes 20 fuel cells, 80 carbon.
Fuel cells take nothing but carbon.

#### Jumps

Ships jump to a linked sector when every ion thruster their layout has is
charged (10 fuel cells each). Thrusters draw their fuel cells straight from
the bridge's inventory, every tick, until full (belts can't feed them), so
fuel stockpiled in the bridge recharges them after each jump. The jump burns
all their fuel. A new game starts charged, with fuel for three more jumps in
the bridge: four in all.

A jump takes time: a second for every unit of distance on the map between
the two sectors, ten seconds at least (most are 15 to 40; the map's Jump
button says how long). A ship in transit shows where it's bound and how long
till it gets there, on its tab, on the map (moving along the link) and in a
banner over its grid. In transit it gathers nothing, trades with no other
ship and makes no deliveries, but its machines and belts run on what it
carries. It fights nothing on the way; it meets what waits where it arrives.

### Combat

Fights are ship to ship. A sector may hold an enemy ship (the higher its
threat, the likelier and the tougher: scouts, raiders, gunships, corsairs,
dreadnoughts). While any of your ships is in its sector, the two fight; leave
and it's left as it was, to fight afresh another time. The enemy panel beside
your grid shows its ship, its bridge, shields and evasion: click one of its
buildings to have your weapons fire at it (right click to clear), or they
pick its shields, then its weapons, then its bridge.

Weapons are the only buildings that need power: each charges while it holds
fuel cells and ammunition (delivered by belt), then fires a volley, burning
one of each. Ammunition is dear, each round a volley's worth of refined
parts, so a ship's guns need a factory behind them. Weapons can't be made:
they are found, salvaged from beaten enemy ships, and finding one unlocks
its ammunition's recipe. A new game starts with a burst laser, which fires
focus crystals (from "Optics"); the others are the heavy laser
(focus crystals too), the missile launcher (through shields), the ion
blaster (knocks shields down and stuns what it hits), the flak cannon (a
spread of pellets) and the beam emitter (sweeps a line, weakened by every
shield layer up). Shield projectors (from the "Shielding" tech) each put up a layer
that stops one laser shot or flak pellet, then recharges: a ship puts its
layers back one at a time, a second each, so a volley can still break
through; ion thrusters dodge 5% of shots each, up to 30%. Each ship layout
has ports, marked tiles on its hull: a weapon goes only over a free weapon
port (red, a crosshair), a shield projector only over a free shield port
(teal, a ring), and nothing else over either. The skiff has 2 weapon ports
and 1 shield port, the hauler 2 and 2, the frigate 3 and 2 and the carrier
4 and 3.

Enemy weapons shoot at your buildings by their design's priorities (its
weapons, its shields, its engines, its bridge...), now and then at anything.
A building shot to pieces is gone, with nothing refunded, except an engine,
which is knocked offline (taking no fuel, and keeping the ship from jumping)
until it mends. A ship whose bridge falls is lost, and with every ship, the
game: the last save stays as it was, to try again from. Shoot the enemy's
bridge down and its sector is cleared, for good, and your ship gets its
salvage: materials and fuel, ammunition, some of its weapons, and maybe a
weapon from its hold, one the fleet hasn't found. Jumping discharges every
weapon. Buildings mend slowly while no enemy is near.

### The encyclopedia

The encyclopedia (E, or the button beside the Shop) looks up anything in
the game: every item and building, every tech, the ship layouts and the
enemy ships, by tab or by searching all of them at once (Enter opens the
first match). Each entry says what it is and where it sits in the supply
chain: what makes it (its recipes, with their times and the machines that
run them, or the collectors that gather it, or the enemies that carry it,
for a weapon), the deliveries that want it, what it goes into (recipes,
the weapons it's ammunition for, the ships that cost it) and the tech
that unlocks it. A building's entry adds its numbers (size, health,
crafting speed, gathering pace, belt speed or volley); a tech's, what it
unlocks, what it comes after and leads to, and the deliveries waiting on
it; a ship's, its hull, ports and cost; an enemy's, its arms, targets and
salvage. Every icon and name in an entry links to its own, with back and
forward (or the mouse's back button) between them. E over a building on
the grid opens its entry; so do the inspector's Look up button, the
Shop's ? beside each tech, and clicking an item under a delivery or in
the recipe book.

## Controls

- **Escape**: back to the main menu (from the save list or the credits). In
  the game it first puts away the copy / paste tool, then closes what's
  open, one at a time (Send cargo, Build a new ship, the Shop, the
  encyclopedia, the inspector, the keys
  overlay, the star map, the Blueprints window), and then opens the pause
  menu, whose Main menu saves the game. The pause menu also sets the
  effects and music volumes.
- **Left click / drag**: build the selected item on the grid. A quick drag
  leaves no gaps, and belts drawn by dragging face the way the drag goes,
  turning at corners. Belt tunnels go down one per click, showing what they
  would link to.
- **Left click a building**: inspect it (in a window that keeps where you
  move it and how you size it); pick a machine's recipe, a collector's target or a sorter's,
  unloader's or requester's item, and whether a machine or collector runs only while the
  bridge requests it. Inspecting the bridge sets whether its ship is a
  supplier, and lists its item requests, to change, remove or add to, with
  what's on its way in cargo pods. New machines, collectors, sorters,
  unloaders and requesters start with the settings last picked for their kind (but always run, not
  only on request).
- **Right click / drag**: remove buildings and refund them (not the bridge
  or the engines, which are part of the ship's layout).
- **Shift + right click a building**: copy its settings (recipe, target or
  filter, and running only on request). **Shift + left click / drag**: paste them onto each building
  that can take them.
- **Right click an item in the build palette**, or click it under Hand-craft
  in the right panel: hand-craft one (Shift: 5).
- **Mouse wheel**: zoom the grid (about the cursor).
- **W A S D** (hold), **middle drag**, or **left drag with nothing selected
  to build**: pan the grid. With an item selected, a left drag builds.
- **M**: the star map; click a sector for its details, and to jump the
  ship shown there. W A S D or drag to pan, mouse wheel to zoom.
- **[ / ]**: show the previous / next ship of the fleet (or click its tab
  above the grid; double-click a tab to rename the ship).
- **1–9**: pick the item to build. The palette lists every building
  unlocked, in a fixed order (faded when there are none in the bridge), so
  the keys stay put. **R** / **Shift+R**: turn what's being built (or a
  blueprint being pasted) clockwise / back.
- **Q** over a building: pick it to build, facing the same way and with its
  settings for new ones. **Q** anywhere else, or the selected item's key or
  icon again: build nothing, so left clicks only inspect.
- **?** (the / key), or Keys under the grid: every control, in a list. The
  bar under the grid shows the keys that do something right now.
- **Ctrl+C** (Cmd+C on macOS): copy; drag a box over what to copy, and the
  copy is picked up to paste. **Ctrl+V** (Cmd+V): pick up the last copy.
  While pasting: **left click** pastes, **R** turns it, **right click**,
  **Escape** or **Q** puts it away (see Blueprints).
- **Ctrl+Z** (Cmd+Z): undo the last build action on the ship shown (see
  Undo).
- **B**: the Blueprints window (saved blueprints, import and export).
- **E**: the encyclopedia; over a building on the grid, its entry.
- **L**: the War log: the War Office's briefings and after-action reports.
- **Accent Grave**: the debug menu, while playing: pause and single-step the
  simulation, give the bridge items, reveal the map, charge the thrusters,
  nearly run the sector out (20 of each left), spawn or beat an enemy ship,
  give every weapon, complete any open delivery, give currency, grant any
  tech for sale, and the Dear ImGui demo
  window (widget reference).
- **F2**: the ImPlot demo window.

## Undo

Ctrl+Z (Cmd+Z on macOS) undoes the last build action on the ship shown,
and again for the one before (up to 200 of them a ship, kept until the game
is left; not saved). An action is one gesture: a click or a drag that built
or removed (belts turned round corners included), a blueprint paste, a
Shift-drag of settings, or one change in the inspector (a recipe, a
collector's target, a filter, running only on request, the bridge's item
requests).

Undoing puts the setup back, not the items: what it takes away is
refunded, with what it held, as a removal is; what it puts back is paid for
again from the bridge, as placing is, and comes back empty, with its
settings (whatever it held when removed stays in the bridge). It's all or
nothing, and only while the ship still stands as the action left it: if a
building it touched has been destroyed or changed since, something now
stands in the way, or the bridge no longer has the buildings to put back,
nothing changes, the message says why, and that action is skipped, so the
next Ctrl+Z goes on to the one before.

## Blueprints

Copy part of the ship (Ctrl+C, or Cmd+C on macOS, then drag a box over it)
and paste it elsewhere (click; Ctrl/Cmd+V picks the last copy up again).
A copy holds the buildings in the box with their settings — machine
recipes, collector targets, sorter, unloader and requester filters and whether machines
and collectors run only on request — but never the
items in them, nor the hull (the ship's layout fixes that). A building
partly inside the box comes whole; the bridge and the engines never come. R
turns a copy while pasting.

Pasting is all or nothing: the buildings go down only if every one fits,
on hull, and the bridge has everything it takes; otherwise nothing
changes, the pieces in the way show red, and the message says what's
missing. An identical building already in place counts as done and costs
nothing. A recipe not unlocked yet is left unset.

The Blueprints window (B) keeps copies by name, in a library every game
shares, in the `blueprints/` folder next to `saves/` (see Saves). Each
blueprint can be copied to the system clipboard as text — one line of JSON,
in the save format's style — to share, and "Import text" adds one from the
clipboard. A library file holds exactly that text.

## Saves

Every game is saved in its own file, in the `saves/` folder of the game's
per-user data directory:

- macOS: `~/Library/Application Support/OreInOrbit/OreInOrbit/saves/`
- Linux: `~/.local/share/OreInOrbit/OreInOrbit/saves/`
- Windows: `%APPDATA%\OreInOrbit\OreInOrbit\saves\`

The game saves when you leave it for the menu, when you close the window,
and every minute while you play. The save list (Play) loads a save (Load,
or double-click it), renames it (the pencil), copies it, or deletes it
(after asking). Saves are JSON, so you can read them; one the game can't
read stays in the list, greyed out, with the reason in its tooltip. That
goes for saves from an older save format too (`kSaveVersion`): format 13
came with the war effort, and saves from before it (with deliveries taken
around the map) no longer load. Items and recipes the game no longer knows don't
make a save or blueprint unreadable, though: they're simply left out, with
the buildings, crafts, filters and requests that name them (a craft of one
under way is dropped, its ingredients with it).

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
  unloaders, machines, collectors, requesters, routers, fed junctions and
  sorters).
  Items on them follow the shape: round the corner, or in from the side.
  A side's items always start at the back edge and ride the curve in, so
  they take as long to cross whatever feeds the belt from behind.
  Its shape is the building's footprint (2:3 for the 2x3 ion thruster, 1:1
  for a 2x2 collector), drawn facing **North**; the game turns belts to face
  the way they point.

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
`assets/sprites/`, buildings at 32 art px per cell and items at 16x16, scaled
up with nearest neighbor to 64 px per cell and 64x64. A building's item icon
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
  deliveries, cargo pods, new ships, jumps, the star map, the enemy
  klaxon, game over) and `combat_*` (each weapon firing, hits on hull and
  shields, shields breaking and recharging, misses, buildings and ships
  destroyed, targeting, salvage, weapons found).
- `music/<name>.wav` (32 kHz) — eight tracks, each a seamless loop, in two
  sets. Calm: `cold_orbit` (A minor, 96 bpm, cold and steady), `ice_drift`
  (E minor, 84 bpm, chiming bells, the quietest), `deep_core` (D Dorian,
  104 bpm, plucked and busy) and `far_beacon` (C minor, 88 bpm, a lonely
  beacon pinging into echo). Combat: `red_alert` (D minor, 132 bpm),
  `broadside` (E Phrygian, 140 bpm, chord stabs), `hard_burn` (G minor,
  126 bpm, a galloping bass) and `hull_breach` (B minor, 150 bpm, the most
  frantic). `src/audio/sounds.h` gives each its set and how many times its
  loop plays as one song (twice for the calm ones, three times for the
  combat ones: about a minute and a half either way).

All of them are synthesized from scratch by `tools/make_sounds.py` (Python 3
and NumPy), in the sprites' cold, hard, retro style: pulse and saw
oscillators, chip noise, pitch sweeps, resonant filters and bit crushing.
Effects are leveled by loudness, quieter for the ones heard constantly. Like
the sprite script it only writes the files that are missing, so it never
overwrites real audio; `--force` regenerates them all, and `--only NAME...`
regenerates just the ones named. Its output is the same on every run.

What plays when:

- The calm tracks play on every screen, shuffled (each plays once before
  any repeats, never the same twice in a row): each song fades in over
  three seconds and fades out over its last six, and the next follows
  straight away. While the ship on screen is in a fight, the
  combat tracks take over the same way, except that the change doesn't
  wait: the calm song crossfades straight into a combat one over two
  seconds, and back again when the fight ends. Over a lost fleet the music
  fades out, leaving the game-over sound alone.
- The player's own actions have their sounds: placing (belts more lightly),
  removing and turning buildings, a click that can't build, pasting a
  blueprint, opening the star map, switching ships, sending cargo, building
  a ship, queueing a hand-craft, picking a target, taking salvage, the
  pause menu, and any message saying something failed. Any other button or
  widget pressed just clicks, and typing in a text field ticks.
- What happens in the game is heard as it happens: a fight in the sector
  of the ship on screen (each weapon firing, shots hitting, blocked by a
  shield or dodged, shields falling and coming back, buildings destroyed,
  engines knocked out); that ship's own business (cargo
  landing, its engines charged, its jumps); and, wherever they happen, the
  fleet's big moments (a delivery complete, an enemy met or beaten, a ship
  lost, the game over).

A sound started again within 45 ms is dropped, so a flak volley or a belt
dragged across the grid sounds once rather than as a roar. The effects and
music volumes (in the pause menu) are kept in `settings.json`, next to
`saves/`. Without an audio device the game runs silent.

To add a sound: add it to `tools/make_sounds.py`, run it, list it in
`src/audio/sounds.h` (`make test` fails until the two agree), and play it
with `ui::PlayUi()` for a player's action, or from `CueFor()` in
`src/ui/ui_sound.cpp` for a new simulation event (`src/sim/events.h`).

## Code layout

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
    storage they take from, providers and requesters, machines and which recipes they run, the
    `make_building` factory and `Inventory` (the bridge's, and building
    buffers).
  - `recipes.h/.cpp` — every `Recipe` (inputs, outputs, time, the
    `CraftCategory` of machine that makes it, and whether the bridge can
    hand-craft it); a building's cost is the recipe that makes its item.
  - `ship.h/.cpp` — `Ship`: the build grid (its layout's hull, and
    buildings stored at their top-left cell), placement / removal rules,
    the starting ship, linking belt tunnels, and moving items between
    neighboring buildings each tick; its collectors take what they catch
    out of the reserves of the sector it's in.
  - `ship_layout.h/.cpp` — the `ShipLayout`s a ship is built in: each one's
    hull, bridge and engines, its cost, and the tech that unlocks it.
  - `sector.h/.cpp` — the `StarMap` of `Sector`s (links, what's left to
    gather, threat, what the player knows of each), generating it
    from a seed (with the safe sectors around home), and how much of each resource home and the other sectors
    start with.
  - `rng.h` — `Rng`: a small random number generator whose whole state is
    one number, so saves keep it.
  - `blueprint.h/.cpp` — `Blueprint`: copying part of a ship (buildings
    and their settings), turning it, and pasting it all or nothing (each
    piece checked by `Ship::can_place` against the ones before it,
    `PlannedChanges`).
  - `build_history.h/.cpp` — `BuildHistory`: a ship's undo history, each
    action kept as what it changed at each building's top-left cell
    (before and after, as blueprint pieces), and undoing the last one, all
    or nothing.
  - `war.h/.cpp` — the war effort's story and tables: the acts (briefing,
    report, requisitions), the quota lines, and the war log, worked out from
    the deliveries made.
  - `deliveries.h/.cpp` — the deliveries Home asks for (the acts'
    requisitions, and the quotas, sized to what's earned and what the map
    has left), the techs (price, what each comes after, what it unlocks), the
    levelled research lines, and
    `Progress`, the fleet's way through them (the deliveries posted so far
    and how far along each is, the goods picked for each quota line, currency to spend and earned all game, techs
    bought, research levels; every bridge shares one), which gates hand-crafting and machine
    recipes.
  - `fleet.h/.cpp` — `Fleet`: the player's ships (`FleetShip`: an id, a
    name, a `Ship` and the sector it's in), the `Progress` they share,
    building a new ship in a layout, cargo pods in flight between ships
    (`Transfer`), supplier ships topping up requests (`dispatch`, the
    code's `provides`), what providers take (`limit_providers`), and
    their passing it straight on to requesters and deliveries (`link`).
  - `enemies.h/.cpp` — the enemy ships' designs (`EnemyClass`,
    `EnemyDesign`: layout, weapons, shields, targeting priorities, threats,
    weapons they may carry).
  - `combat.h/.cpp` — ship-to-ship fights (`Engagement`, `combat_tick`):
    shots in flight, shields, evasion, targeting, and a beaten enemy's
    `Salvage`.
  - `world.h/.cpp` — `World`: owns all state (the star map, the fleet and
    the fights' random numbers), `advance_tick()` steps it; jumping between
    sectors, what the map shows, losing ships, and buildings mending.
  - `events.h` — what just happened (`Event`: a weapon fired, cargo landed,
    a delivery complete...), which `World` records in an `EventLog` each tick for
    the UI to take (`take_events()`) and play sounds for.
- `src/persistence/` — save files, also headless (the tests link it). The
  simulation knows nothing about saving beyond a `friend struct SaveAccess`
  in each class with private state to save.
  - `save_file.h/.cpp` — the save format, a JSON document: a header (name,
    when, play time) and the whole `World` (the star map, every ship of the
    fleet and its fight, the shared delivery progress and the cargo in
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
  - `settings_file.h/.cpp` — the player's settings (the volumes), kept in
    `settings.json`.
- `src/ui/` — the only code that knows Dear ImGui exists.
  - `ui.h` — the `Screen` enum and the per-screen draw functions
    `main.cpp` calls each frame.
  - `ui_internal.h` — what the UI files share behind `ui.h`: the game
    screen's UI-only state (what's selected, the camera, the clipboard,
    the ship shown, the star map view) and the common helpers and widgets.
  - `ui.cpp` — the game screen (`DrawPlaying`): its panels laid out, the
    hint bar, banners and message toasts, the Keys window, the pause menu
    and the fleet-lost screen.
  - `ui_grid.cpp` — the build grid, with its zoom / pan camera (one per
    ship): building, removing, copying and pasting with the mouse.
  - `ui_combat.cpp` — the fight: the enemy panel (its ship, to target),
    shots and shields over both grids, and the fight's status.
  - `ui_panels.cpp` — the build palette (left) and the craft panel
    (right): the war effort's deliveries, hand-crafting; the Shop window;
    and the inspector window.
  - `ui_war.cpp` — the War log window.
  - `ui_fleet.cpp` — the fleet's tabs and its section of the right panel,
    the Send cargo and Build a new ship windows, and the star map.
  - `ui_blueprints.cpp` — the Blueprints window.
  - `ui_menus.cpp` — the main menu, save list and credits.
  - `ui_debug.cpp` — the debug menu (Accent Grave) and the ImPlot demo window (F2).
  - `ui_common.cpp`, `ui_draw.cpp` — the shared state and widgets, and
    drawing buildings, items and icons (from their sprites, or stand-ins).
  - `ui_theme.h/.cpp` — the dark, industrial look: the palette, ImGui /
    ImPlot styles, the embedded fonts (Roboto, and Cousine for headings and
    numbers) and a few styled widgets (bevelled plates, hazard stripes, key
    caps, collapsible headings). Every color comes from here.
  - `sprites.h/.cpp` — the embedded sprites (see Sprites), packed into
    one atlas texture at startup and looked up by item or building.
  - `ui_sound.cpp` — what plays when (see Sounds): the player's actions'
    sounds (`PlayUi`), the simulation's events as heard from the ship on
    screen, the generic click, the music and the volume sliders.
- `src/audio/` — playing sounds through SDL's audio device.
  - `sounds.h` — every sound effect and music track, by name (header-only
    and headless: the tests check each has its file).
  - `playlist.h` — the music's shuffle (header-only, tested headless).
  - `audio.h/.cpp` — a small mixer: decoding the embedded WAVs, the music
    (songs fading in and out, crossfading on a change of mood) under any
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
- `tools/` — `make_placeholder_sprites.py` (see Sprites),
  `make_sounds.py` (see Sounds) and `home_reserves_model.py` (see Running
  out).
- `imgui/`, `implot/` — Dear ImGui and ImPlot, as git submodules.
- `third_party/` — vendored single headers: nlohmann::json (saves,
  blueprints and settings) and stb_image (decoding the icon and sprites).
