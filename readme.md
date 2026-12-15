# Ore in Orbit

A new game, in early development: a factory built on the hull of a ship,
then a fleet of them, out across a star map, supplying a war fought far
away.

C++20, SDL3, Dear ImGui (OpenGL3), ImPlot, and nlohmann::json (vendored in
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
brew install cmake
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

On every platform, SDL3 and (on Linux and Windows) the C++ runtime are
linked statically, so the game needs no SDL installed and no compiler
runtime beside it: the first `make` downloads SDL3 and builds it from source
(`tools/build_sdl.sh`, a few minutes, hence cmake) into `deps/`, where it
stays across `make clean`. Every macOS build targets macOS 11 and later.

`make app` packages it as `build/Ore in Orbit.app`
(`tools/macos/make_app.sh`). Unlike a plain `make`, which is a lightly optimized
(`-O1`) build for debugging, the app is an `-O2` build (made separately in `build/release/`)
without the debug menu; `make app APP_DEV_TOOLS=1` keeps it in, for playtesting. With SDL
inside the binary, the bundle runs on any Apple Silicon Mac with macOS 11 or
later. The `macOS app` GitHub Actions workflow builds it on every push and
uploads it as `Ore-in-Orbit.dmg` (`make dmg` locally): download it from the
run's Artifacts, open it, and drag the app to Applications. It's ad-hoc signed, not notarized, so macOS blocks the first
launch: allow it in System Settings > Privacy & Security > Open Anyway.

Linux:

```sh
# Debian / Ubuntu (Makefile.linux lists Fedora's and Arch's packages):
sudo apt install build-essential pkg-config cmake ninja-build curl \
  libgl-dev libegl-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
  libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
  libwayland-dev libdecor-0-dev libasound2-dev libpulse-dev \
  libpipewire-0.3-dev libudev-dev libdbus-1-dev libibus-1.0-dev
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

SDL loads X11, Wayland and the audio systems at runtime, so the game links
none of them, but building SDL needs their headers (the `-dev` packages):
`tools/build_sdl.sh` stops if X11, Wayland, GL or an audio system would be
left out. The binary itself depends only on the C library and the GL driver.

On NixOS, run `nix-shell` first instead of installing the packages:
`shell.nix` provides the tools and headers to build SDL3, and the GL / X11 /
Wayland / audio libraries SDL loads at runtime.

Windows (MSYS2, from the "MSYS2 MinGW 64-bit" shell — not plain cmd):

```sh
pacman -S mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-make curl
git submodule update --init   # Dear ImGui, ImPlot
mingw32-make && ./ore-in-orbit.exe
```

The `.exe` needs only DLLs that come with Windows, so it runs on any PC as
a single file, with no MSYS2 DLLs beside it. It's a GUI program
(SDL's `-mwindows`): started from Explorer, it opens no console window.

Downloadable builds: on pushes to `main`, on version tags (`v*`) and on
demand, the `Windows build` and `Linux build` GitHub Actions workflows make
release builds (`-O2`, no debug menu, stripped) and upload them to the run's
Artifacts: `ore-in-orbit.exe`, and `ore-in-orbit-linux.tar.gz`
(`tar xzf ore-in-orbit-linux.tar.gz && ./ore-in-orbit`). The Linux one is
built in Valve's Steam Runtime 3 ("sniper") SDK container with its g++-14,
so it runs on distros with glibc 2.31 or later (Ubuntu 20.04, Debian 11 and
newer) and inside Steam's Linux runtime. The Windows `.exe` isn't code-signed,
so SmartScreen warns on first launch: More info > Run anyway.

## How it plays

So far there is a main menu (Play, Tutorial, Settings, Credits); Play opens the list of saved
games, to start a new one or carry on with one.

### The tutorial

Tutorial, on the main menu, starts a guided game: the real game from a
normal start, on a fixed star map (`kTutorialMapSeed`, with a carbon field
one jump from Home), with a checklist saying what to do next. With a
tutorial in progress, the button asks whether to continue it ("step 7 of
18") or start over (which asks first). It opens on an intro screen, then
the first act's briefing, as a new game does.

The checklist panel sits over the grid's top-left corner, under any
banners: the step's title and text, its tasks (each ticks itself when done,
in any order; the one under way in amber, those to come dim), Skip step
(which asks first), and a button folding it to its title. Each step's text
says plainly what to do to pass it, and the good habits that go with it
(belt a collector's output away, build machines in fabricators, keep
enough fuel to jump home...). A pulsing amber outline marks a part of the
UI the task under way introduces, the first time it's needed: a tab, a
top-bar button, an inspector setting, a sector on the map, a tech in the
Shop. Nothing on the ship view itself is outlined, and nothing points at
the outline. Nothing is locked: anything the game allows can be done, in
any order, and tasks already done tick at once. A step done plays a short
sound, and its grant, if it has one, lands in the flagship's bridge.

The 18 steps: finding your way around; the bridge and the starting kit;
placing and removing (click to place, right-click to remove); a first
collector and belts; smelting; hand-crafting; assembly (a fabricator set to
circuits, fed by two belts); hand-crafting more machines (two collectors, a
solar furnace and a fabricator); the first delivery; the Shop (the tech
tree: buying Unloading); unloaders; keeping a factory under control; the
star map; jumping (to the carbon field and back); a second ship; docking;
freight routes (starting one is enough); and scaling up (copying and
pasting). Along the way, the
panel gives one-off hints when something goes wrong: a machine with no
recipe, a collector with a full buffer or nothing to gather, an unloader
with no storage behind it, a provider away from Home, a jump without the
fuel for it or while docked, a building off the hull or none left to place.
After the last step, an outro says what comes next, then offers the main
menu or keeping on playing: the world goes on as an ordinary game.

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
is in front of it (a belt, a machine, another hold), one every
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

Home is at war, at a front far beyond the star map, and its War Office
turns to the factory-ship for everything the Navy needs out there. No
fighting ever reaches the map. Every delivery is taken at Home, and every
one is shipped on to the front; Home is
marked on the star map with a green diamond while it has a delivery open (a
hollow one while every one there waits on a tech). Click it on the map to
see what it asks for, how much is in, and what it pays. Mining elsewhere
means hauling the goods home.

There are two kinds of delivery, both listed in the war effort's tracker
over the grid's top-left corner, headed with the act under way (click its
heading to fold it). It lists every requisition of the act and each
standing quota, what they want and how much is in, where to pick the
quotas' goods, and the currency to spend:

- Requisitions, told in six acts, written out by hand: The call-up,
  Convoys, Forward depots, The drydocks, Iridium and The flagship. The war
  itself is fought at a distant front, never seen: home's part is to keep
  the Navy supplied. A new game opens on a full-screen story screen with
  the first act's briefing (the game waits while it's up; Begin, or Enter,
  Space or Escape, starts it). Each act opens with a briefing from the War Office and
  posts its two or three requisitions at once (transport plating, convoy
  hulls, lane beacons, drydock frames, iridium plating, the flagship's
  keel...), to make
  in any order. Each act asks for more, and for parts needing later techs,
  than the one before (about 5, 10, 16, 24, 35 and 50 currency a
  requisition); one asking for something locked waits for its tech. Once
  every requisition of an act is made, its report comes in and
  the next act opens, told on a full-screen story screen (the game waits
  while it's up): the act's after-action report, then the next act's
  briefing. The last act's screen is the victory screen: the game is won,
  with the War Office's last word, and the
  quotas go on for as long as the player keeps playing.
- Standing quotas, from the start and for good: each line of goods asks for
  one quota at a time, the next posted as soon as the last is made. Fleet
  yards takes iron and what's made from it (plates, gears, steel, frames)
  and iridium plates; Stores copper plates, glass, silicon and plastic;
  Signals corps (from when Convoys is done) circuits, advanced circuits and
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

Bring a ship home, belt the goods into a provider on it, and the provider
hands them straight over, 12 a second, and they're used up. A provider
holds nothing: it only takes what the deliveries still want, so a surplus
of one part waits on the belts and can't keep out another. Providers only
feed deliveries, and only at home: away from home they take nothing.

Each delivery made pays out currency (a placeholder name, set in one place
in `deliveries.h`): one for every 25 raw resources its goods take. Currency
buys techs and research in the Shop (in the top bar, or from the war effort's tracker;
no sector to visit), and techs unlock recipes and bigger ship layouts.
Locked recipes show greyed out, marked with the tech that unlocks them
("T2"), and a delivery asking for something locked waits for its tech.

Fuel cells (pressed from carbon in a fabricator) and providers are there
from the start (a new game has one provider ready to place, and more can
be hand-crafted), so the first deliveries can be made at home from the
start, and the first jump is for ore home runs short of.

The techs are a wide tree of cheap ones (5 to 50 currency each), so there's
a choice at every step. The Shop takes the whole screen (the game is paused
while it's open) and shows the whole tree as a graph: a card per tech in
its tier's column, left to right, and an arrow from each to the techs that
come after it, routed so no two arrows run along each other. Owned techs
are marked green, the ones for sale show their price (amber when there's
enough to buy them), and the locked ones are greyed out. Clicking one shows
its details beside the tree: what it's for, what it unlocks, what it needs
and leads to, the deliveries waiting on it, and its Buy button (Enter buys
it too); a locked one's way to it is drawn in amber. The tree scrolls (drag,
or the wheel) where the window is too small for it.

- Tier 1, open from the start: Steelworks (steel), Sorting (filter and
  reverse sorters, routers) and Unloading (unloaders, belt tunnels).
- Tier 2: Refining (the refinery, plastic, silicon) and Structures
  (structural frames), after Steelworks; Logistics (express belts), after
  Steelworks and Sorting; Hauler hull, after Steelworks.
- Tier 3: Microelectronics (advanced circuits), after Refining.
- Tier 4: Fabrication (Fabricator Mk2), Tractor beams (tractor arrays) and
  Frigate hull, each after Structures and Microelectronics.
- Tier 5: Iridium refining (iridium plates, from the ore only tractor arrays
  gather), after Tractor beams.
- Tier 6: Processors, after Microelectronics and Iridium refining; Carrier
  hull, after Frigate hull and Iridium refining.
- Tier 7, the capstone: Starforge (Fabricator Mk3), after Fabrication and
  Processors.

Every tech costs 342 currency in all. The acts' requisitions pay 341 in
all; the quotas the rest, and keep paying after, up to 60 a quota, until
the map's ore is gone. A player who makes every delivery they can, and buys
the cheapest tech they can afford, has made every act and bought the whole
tree after about 18 rounds of them.

What's left goes on levelled research, under the tree in the Shop: lines
bought level by level, shown as a chain of 20, each level 10% better and half again as dear as
the last (from 40 currency, up to level 20), each opened by a tech:

- Mining yield (after Tractor beams): collectors and tractor arrays
  gather faster.
- Assembly (after Fabrication): furnaces, fabricators and refineries
  craft faster.

A player who buys the cheapest research they can has about ten levels of
each by the time the map runs dry.

### The fleet

The player commands a fleet. "Build a new ship...", at the top of the fleet
panel (right), opens a window to pick a layout and build a ship in it from
the active bridge of the ship on screen, for the layout's cost in plates
and parts. The layouts, smallest first: Skiff (from the start: 100 iron
plates, 40 copper plates, 20 gears, 10 circuits, so the second ship is
built at home), Hauler ("Hauler hull"), Frigate ("Frigate hull") and
Carrier ("Carrier hull"); bigger ones have more engines. A new ship is
named "Ship N". "Place it..." puts it on the grid to place, like a
building: it snaps to the free docking port of the ship's group nearest
the mouse (every port it fits on is outlined), docked port to port, and
R / Shift+R turns it through the ways it fits there, upright first. A click
launches it there; right click or Esc puts it away. Where no free port
fits it, it's launched undocked.

The same window builds a copy of any ship of the fleet ("Or a copy of"):
a new ship in its layout with every building it has, where it has it, and
their settings (never what they hold), and, ticked, the same freight route
(stopped, to start from its bridge's inspector). It costs the layout's cost and one
of each of its buildings, all from the active bridge, and is placed the same
way.

Every ship keeps running while another is on screen; the fleet panel on the
right has a row per ship, with where it is and how its route stands (amber
when it's stuck). Clicking a row (or `[` and `]`) switches between them,
and double-clicking one renames that ship. Deliveries are the fleet's: what any ship's providers deliver counts,
the currency is shared, and a recipe unlocked is unlocked on every ship.

#### Docking

Items only move between ships through docking ports. Every ship has four,
fixed like its engines and bridge: on its left and right sides, level with
the bridge, and on its top (bow) and bottom (stern), each 4 tiles across,
jutting one tile out from the hull. Any port can dock to any port of
another ship in the same sector, as long as the ships then fit: the two
ports face each other, lane to lane, so the second ship turns a quarter or
half way round unless the ports are on opposite sides (left to right, top
to bottom), and no hull of one ship (or of the ships docked to it) may
overlap another's. Ships differ in size, so docked ships don't form a grid.
Docked ships form a group that shows as one row ("Flagship + Ship 2") and
is drawn together on the grid. Two ships of one group never dock to each
other again: when two groups dock, any other free ports that end up face to
face across them dock too, with their lanes closed, so no two ports of a
group ever face each other undocked. Undocking splits a group in two at
once: the ship undocked leaves, taking along every ship docked on through it
(with ships A, B and C docked in a line, undocking B from A takes C too). A
ship leaving on its route undocks from every ship. Docked ships can't jump:
undock first.

To dock, click a free docking port on the grid (with nothing picked to
build): it pulses, and a picker lists every other docked group in the
sector (a ship on its own is a group of one), drawn small as it's laid out
with its free ports, green where it fits and red where it doesn't (hover
one for why). Hovering a port shows where that group would go; clicking
it docks. Right-click or Esc lets
go of the port. Docking and undocking (by hand or on a route) leave the
view where it was: the ships on screen stay put, the same way up, and a
ship that undocks drifts off from the group and fades away.

Each of the dock's 4 lanes is closed, or an express belt running one way
or the other: click a docked port's lane tile for a small pop-over that
sets that one lane (out of that ship, or into it, shown as an arrow, >, <,
v or ^, the way items go as the view is turned), and has an Undock button
for the ship whose port it is (and those docked on through it), which
leaves the ship across the port; hovering it shows what would leave in red. A lane takes items belted into the port
tile on one ship
and puts them out of the facing tile on the other. Lane settings belong to
the dock and are forgotten on undocking.

Each bridge keeps its own contents (inspect one to see them). The active
bridge is the one hand-crafting and building take from, on any ship of the
group: that's how a new ship gets its first buildings. Clicking a bridge
makes it the active one; on the grid it's outlined in yellow.

Zoomed out, each ship's name shows over its bridge (the active one's in
yellow). A docking port's tile points the way its lane carries items, and
out of the hull while the lane is closed.

The view of a ship or docked group turns a quarter either way with `,` and
`.` (or the arrow buttons at the grid's top-right corner). Only the view
turns: building, copying and pasting work as seen on screen, and a
blueprint copied from a turned ship pastes the way it looked. Sprites don't
turn with the view, except for the buildings that face a way (belts,
tunnels, unloaders, docking lanes); a building that isn't square (the ion
thruster) has a sprite for each other way its ship's bow can point: two
sideways and one upside down.

#### Freight routes

A ship's freight route is set in its bridge's inspector (click the
bridge), under the docking and request settings; "Add to this ship's
route" on a sector's map card adds a stop and opens it. A route has up to 8
stops in sectors on the map, each with a condition for leaving it:

- **Wait**: so many seconds.
- **Until it holds**: at least so many of an item.
- **Until it holds at most**: so many of an item (0: until it has none).
- **Until cargo full**: every cargo hold aboard is full. A ship with no
  cargo holds never leaves such a stop, and its route says it's stuck.
- **Until cargo empty**: every cargo hold aboard is empty.
- **Until idle for**: nothing has come aboard or gone off for so many
  seconds, so loading or unloading has stopped, however much it got.

What it holds is counted in its bridge and cargo holds (the cargo
conditions count only the cargo holds). Every condition but Wait can also
have a time limit ("Or leave after"): the ship leaves once it has been at
the stop that long, condition met or not. A stop with a time limit is never
shown as stuck. A stop can also dock: pick a ship to dock with there, which
of this ship's ports to use and which of the other ship's ports it docks
to, and how each of the 4 lanes runs (out, in or closed). On arriving, the ship docks before it starts waiting out the
stop, and undocks when it leaves. If it can't dock (the other ship isn't
there, a port is taken, or the ships wouldn't fit), it waits, and after 5 seconds its route
shows amber and says so. Started, it runs round them on its own: it waits
out each stop, then heads for the next, jump by jump through the sectors
between (the fewest jumps), each as soon as its thrusters are charged, on
the fuel cells in its bridge. The map draws its route in teal with the
stops numbered, and the bridge's inspector and its row in the fleet panel
say where it's at ("at Tauos Expanse, 120
Iron ore aboard, till 500 Iron ore aboard"). Jumping it by hand stops it.

The play button (▶) by a stop sends the ship to that stop now, leaving
the one it's at or heading for, without starting or stopping the route.
On a running route it undocks (if it's docked at a stop) and heads for
that stop at once, finishing a jump already under way first. Pressing it on
the stop it's already at restarts that stop's wait. On a stopped route it
picks the stop the route starts from when it's started; the ship stays put
until then. The `>` marks the stop it's at or heading for.

A route can get stuck at a stop waiting on a count that won't move: a ship
waiting to fill up with an ore its stop's sector has run out of, or one
whose count hasn't changed for a minute (nothing aboard to take its cargo
off, say). Then its status turns amber and says why ("Route stuck at Tauos
Expanse: it has run out of iron ore..."), and the game says so once, over
the grid, with a sound. It goes on waiting: move the stop, or change its
count.

The route only moves the ship: what it carries is loaded and unloaded by
the buildings on board, as for any ship. A miner can be its own hauler
(collectors belting into its bridge, then unloaders into a provider at
home), or a hauler can dock with a miner on its route and take its ore
over the lanes, then dock at home to unload. More haulers on the same
route move more: copy the ship (see The fleet), route and all. The bridge's
inspector can also copy another ship's route onto its ship ("Copy the
route of..."), replacing its stops; a route with a stop docking with that
ship can't be copied onto it.

### The star map

Beyond home lies a star map of sectors (M, or the Map button above the grid),
a new one for each game. Every sector is safe: there are no enemies
anywhere. The whole map shows from the start, every sector with its
resources, so jumps and routes can be planned from the first minute. Each
sector's dot shows its field's ore (home's is plain green), and a sector a
ship has been to is ringed brighter as visited.

#### Ore geography

Home is the fleet's harbor, not its mine: it holds a starter stock (7,500
iron ore, 1,750 copper ore, 1,600 silica, 2,500 carbon, no iridium), enough
for the first acts, a small fleet built at home and the first jumps, and
no more. Every other sector has one
field: a rich deposit of one raw resource, holding four times a sector's
usual reserves (42,000 iron ore, 7,200 copper ore, 6,600 silica, 10,200
carbon or 6,000 iridium ore), which collectors gather 50% faster there. Now and then
it has a minor ore beside it, at the usual reserves (10,500, 1,800, 1,650,
2,550 or 1,500). Nothing else: a collector aimed at what a sector lacks
stalls there. Iron and copper never share a sector, so a circuit takes ore
from two places.

Every map deals out the same fields: of its 23 sectors besides home, 4 are
iron, 5 copper, 5 silica, 5 carbon and 4 iridium, so no ore is scarce on
one map and plentiful on the next, and each holds roughly as many acts'
worth as the others. They're spread out, not clumped: no two fields of the
same ore are ever linked, and from almost any sector every common ore is
within two jumps. Minor deposits go where their ore is otherwise furthest
away. The six sectors nearest home (its neighbors, then theirs) have a
field each of iron, copper, silica and carbon between them; iridium fields
lie further out. The map card names its field.
Hovering a sector on the map shows its name and how much is left of each
raw resource there (leaving out those it has none of).

So a factory has to bring ore together from several places, and the way to
do that, and to grow it, is freight: ships that run routes between the
fields and the factory (see Freight routes, under The fleet).

#### Running out

Every sector's resources run out. Each holds so many of each raw resource
(the map shows how many are left, in amber once under a fifth), and every
catch a collector makes there takes one; ships in the same sector share
them. When one is gone it's gone for good: collectors aimed at it there
stall (outlined in amber), and the game says so. When a field runs dry, it's
the miners that move, not the factory.

(`tools/home_reserves_model.py` modelled home's old amounts, from when home
had every ore; it hasn't been redone for the starter stock.)

#### Jumps

Travel itself costs little: a skiff's jump takes 20 fuel cells, 40 carbon.
Fuel cells take nothing but carbon (2 each).

Ships jump to a linked sector when every ion thruster their layout has is
charged (10 fuel cells each). Thrusters draw their fuel cells straight from
the bridge's inventory, every tick, until full (belts can't feed them), so
fuel stockpiled in the bridge recharges them after each jump. The jump burns
all their fuel. A new game starts charged, with fuel for three more jumps in
the bridge: four in all.

A jump takes time: a second for every unit of distance on the map between
the two sectors, ten seconds at least (most are 15 to 50), and longer the
more is built on the ship: half a percent more for every building on it
besides its bridge and engines, up to four times as long. A lean miner or
hauler jumps at the map's pace; a factory of 200 buildings takes twice as
long. The map's Jump button says how long. A ship in transit shows where it's bound and how long
till it gets there, in its row of the fleet panel, on the map (moving along the link) and in a
banner over its grid, where stars stream past behind it, bow to stern, and
its ion thrusters trail plumes of glowing exhaust. In transit it gathers nothing, trades with no other
ship and makes no deliveries, but its machines and belts run on what it
carries.

### The encyclopedia

The encyclopedia (E, or the button beside the Shop) looks up anything in
the game: every item and building, every tech and the ship layouts, by tab or by searching all of them at once (Enter opens the
first match). Each entry says what it is and where it sits in the supply
chain: what makes it (its recipes, with their times and the machines that
run them, or the collectors that gather it), the deliveries that want it,
what it goes into (recipes, the ships that cost it) and the tech that
unlocks it. A building's entry adds its numbers (size, crafting speed,
gathering pace or belt speed); a tech's, what it
unlocks, what it comes after and leads to, and the deliveries waiting on
it; a ship's, its hull and cost. Every icon and name in an entry links to its own, with back and
forward (or the mouse's back button) between them. E over a building on
the grid opens its entry; so do the inspector's Look up button, the
Shop's Look it up (or E there, for the tech picked), and clicking an item under a delivery.

## Controls

- **Escape**: back to the main menu (from the save list or the credits). In
  the game it first puts away the copy / paste tool, then closes what's
  open, one at a time (in the Shop, the encyclopedia looked up from there,
  then the Shop; then Build a new ship,
  the encyclopedia, the inspector, the keys
  overlay, the star map, the
  Blueprints window), and then opens the pause menu, whose Main menu saves
  the game. The pause menu's settings set the effects and music volumes and
  rebind the keys.
- **Left click / drag**: build the selected item on the grid. A quick drag
  leaves no gaps, and belts drawn by dragging face the way the drag goes,
  turning at corners. Belt tunnels go down one per click, showing what they
  would link to.
- **Left click a building**: inspect it (in a window that keeps where you
  move it and how you size it); pick a machine's recipe, a collector's target or a sorter's,
  unloader's item, a docking port's lane, and whether a machine or collector runs only while the
  bridge requests it. Inspecting the bridge lists its item requests, to
  change, remove or add to, and on a docked ship, which bridge is active.
  New machines, collectors, sorters,
  unloaders start with the settings last picked for their kind (but always run, not
  only on request).
- **Right click / drag**: remove buildings and refund them (not the bridge
  or the engines, which are part of the ship's layout).
- **Shift + right click a building**: copy its settings (recipe, target or
  filter, and running only on request). **Shift + left click / drag**: paste them onto each building
  that can take them.
- **Right click an item in the build palette**, or click it in the left
  panel's Craft tab: hand-craft one (Shift: 5). The craft queue is at the
  bottom of the left panel, whichever tab is open.
- **Mouse wheel**: zoom the grid (about the cursor).
- **W A S D** (hold), **middle drag**, or **left drag with nothing selected
  to build**: pan the grid. With an item selected, a left drag builds.
- **M**: the star map; click a sector for its details, and to jump the
  ship shown there; hover a ship's marker for its name, and click it to
  switch to that ship. W A S D or drag to pan, mouse wheel to zoom.
- **, / .**: turn the view of the ship (or docked group) shown a quarter
  left / right (or the arrow buttons at the grid's top-right corner); it
  swings round in a quick animation.
- **[ / ]**: show the previous / next ship of the fleet (or click its row
  in the fleet panel; double-click a row to rename the ship).
- **1–9**: pick the item to build. The palette lists every building
  unlocked, in a fixed order (faded when there are none in the bridge), so
  the keys stay put. **R** / **Shift+R**: turn what's being built (or a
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
- **E**: the encyclopedia; over a building on the grid, its entry.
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
recipes, collector targets, sorter and unloader filters and whether machines
and collectors run only on request — but never the
items in them, nor the hull (the ship's layout fixes that). A building
partly inside the box comes whole; the bridge and the engines never come. R
turns a copy while pasting.

"Copy this ship's buildings" (in a bridge's inspector) copies the whole of a ship: every building on it. Pasted, it
goes where it was, on whichever ship is under the mouse (every layout sits
centered on the grid alike), so a hauler set up once can be laid out again
on an empty one; it doesn't turn. Saved in the Blueprints window, it keeps
its place ("ship_x" and "ship_y" in its text).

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
per-user data directory (the tutorial's in `tutorial.json`, beside the
folder and not in the save list):

- macOS: `~/Library/Application Support/OreInOrbit/OreInOrbit/saves/`
- Linux: `~/.local/share/OreInOrbit/OreInOrbit/saves/`
- Windows: `%APPDATA%\OreInOrbit\OreInOrbit\saves\`

The game saves when you leave it for the menu, when you close the window,
and every minute while you play. The save list (Play) starts a new game
(New game asks for the world's name first, "New World" to begin with),
loads a save (Load, or double-click it), renames it (Rename), copies it,
or deletes it (after asking). Saves are JSON, so you can read them; one the game can't
read stays in the list, greyed out, with the reason in its tooltip. That
goes for saves from an older save format too (`kSaveVersion`): format 13
came with the war effort, format 14 took enemies, weapons and combat
out of the game, and format 15 brought docking (and took requesters, cargo
pods and suppliers out): saves from before it no longer load. Format 16
docks any port to any port, and gave every ship top and bottom ports; a
format 15 save still loads, its docks all left to right. Items and recipes the game no longer knows don't
make a save or blueprint unreadable, though: they're simply left out, with
the buildings, crafts, filters and requests that name them (a craft of one
under way is dropped, its ingredients with it).

A tutorial's game carries a `"tutorial"` key in its `"world"`: the step under
way and its tasks done (by id, so reordering the steps doesn't break a
save), the counts its checks compare with, the target sector, whether it's
finished, and the hints shown. (Earlier tutorial saves also have the
"route_stops_seen" of a task since dropped: it's ignored.) A save without the key
has no tutorial, which is what every older save means, so it came without a
format change.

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
    storage they take from, providers, docking ports, machines and which recipes they run, the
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
    gather, what the player knows of each), generating it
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
    their lanes (`dock`, `cross_docks`), docked groups and their active
    bridge (`group`, `settle_groups`), what providers take
    (`limit_providers`), and their passing it straight on to deliveries
    (`link`).
  - `world.h/.cpp` — `World`: owns all state (the star map and the
    fleet), `advance_tick()` steps it; jumping between sectors and what the
    map shows.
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
    ship): building, removing, copying and pasting with the mouse.
  - `ui_panels.cpp` — the bridge panel (left: Build, Craft and Cargo tabs
    over the craft queue), the war effort's tracker, and the inspector window.
  - `ui_shop.cpp` — the Shop: the full-screen tech tree, the research
    chains under it, and the details of what's picked.
  - `ui_war.cpp` — the story screens: a new game's opening briefing, and
    each act done; the tutorial's intro and outro.
  - `ui_tutorial.cpp` — the tutorial's checklist panel, and the outline
    round the part of the UI its task under way introduces (widgets report
    where they are each frame as anchors).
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
  - `sprites.h/.cpp` — the embedded sprites (see Sprites), packed into
    one atlas texture at startup and looked up by item or building.
  - `ui_sound.cpp` — what plays when (see Sounds): the player's actions'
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
- `tools/` — `make_placeholder_sprites.py` (see Sprites),
  `make_sounds.py` (see Sounds) and `home_reserves_model.py` (see Running
  out).
- `imgui/`, `implot/` — Dear ImGui and ImPlot, as git submodules.
- `third_party/` — vendored single headers: nlohmann::json (saves,
  blueprints and settings) and stb_image (decoding the icon and sprites).
