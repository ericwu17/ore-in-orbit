# How Ore in Orbit plays

So far there is a main menu (Play, Tutorial, Settings, Credits); Play opens the list of saved
games, to start a new one or carry on with one.

## The tutorial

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
sound, and its grant, if it has one, lands in the player's inventory; the
panel says what it gave ("In your inventory for this step: 20 x transport
belt..."). Tasks tick on what works, not on a setting alone: an unloader
set to one item (one with none takes everything, fuel cells too), a
machine or collector on request whose own product the bridge requests, a
fuel cell actually made, the fuel for a jump in the second ship's bridge,
and its route started with the player not aboard.

The 18 steps: finding your way around (flying the player's drone); the
player's inventory and the bridge; placing and removing (click to place,
right-click to remove, and a ghost beyond reach); a first
collector and belts; smelting; hand-crafting (taking plates from the
bridge by hand first); assembly (a fabricator set to
circuits, fed by two belts); hand-crafting more machines (two collectors, a
solar furnace and a fabricator); the first delivery; the Shop (the tech
tree: buying Unloading); unloaders; keeping a factory under control; the
star map; jumping (to the carbon field and back, making fuel cells from
its carbon through an unloader and a fabricator); a second ship (flying
across to build on it, and remote view); docking (an item unloaded from
the flagship's bridge across a lane); freight routes (fuel in the ship's
own bridge, started from the flagship; starting one is enough); and
scaling up (copying and pasting, as ghosts). The texts also teach which
way belts carry and how a line turns corners, that the provider can't be
filled by hand (so the first delivery is belted from the lines), the
standing quotas, how to clear a jammed belt, that a settings paste brings
the recipe or ore along, why Home's ore runs out and the fields matter,
and what a jump costs. Along the way, the
panel gives one-off hints when something goes wrong: a machine with no
recipe, a collector with a full buffer or nothing to gather, an unloader
with no storage behind it, a provider away from Home, a jump without the
fuel for it or while docked, a building off the hull, or one placed in
reach that went down as a ghost for want of it.
After the last step, an outro says what comes next (including that Home's ore is a starter stock, and freight from the fields takes over), then offers the main
menu or keeping on playing: the world goes on as an ordinary game.

## The ship

A game is a ship built on a 128x128 square grid. Every ship has a layout,
which fixes its hull's shape and size, its 6x6 bridge and its ion thrusters
(engines), all centered on the grid; a game starts with a Skiff, the
smallest. Every building (asteroid collectors, transport belts, machines)
needs hull under it, and the hull never grows. Everything placed comes out of
the player's inventory (below), and removing it gives it back (with anything
stored inside it), as long as it all fits there.

### The player

The player is a little light-yellow quadcopter drone that hovers over the
fleet's hulls, and every building placed or removed is placed or removed
by it. A new game starts it just below the flagship's bridge. W A S D fly
it, 8 cells a second, the way the keys point on screen (whichever way the
view is turned). It's drawn gliding: it eases into a flight and drifts a
touch past where it stops, tilts the way it's flying (and keeps leaning
the way it's flown while held against the edge of a hull), and bobs as it
hovers; the view eases after it, a little behind and looking ahead (it
zooms about the point it looks at). The glide is only drawn: where it builds from, and its reach,
go by where it really is. They walk anywhere on a ship's hull, its docking ports included, and
over every building; never off the hull into space. A docked port is a
gangway: they walk across it onto the other ship. They're always aboard
one ship and go where it goes: on its jumps, off with it when it undocks
(standing on a lane tile, they stay with the ship whose port it is), and
the view goes with them when their ship leaves the group on screen.

They reach 10 cells, from their middle to the nearest cell of a building:
only what's in reach is built or removed by hand. Building and removing
are instant, and the drone shows it: blue beams sweep over what it just
built, red beams over what it just took apart. While there's something
to build or paste, or the right button is down, a ring shows how far they
reach. Everything else works from anywhere: inspecting, recipes, requests,
docking, routes and jumps.

### Remote view

The grid always shows the player's group, following them, except in
remote view: V (again, or Esc, to come back), clicking a ship's row in the
fleet panel or its marker on the star map, or `[` and `]`. Remote view shows
any ship's group, the player's own included, wherever it is, with a blue
frame round the grid and a banner naming the ship and where it is. The
player stands still, W A S D and a left drag pan, and nothing is in reach:
building and pasting plan ghosts, and right click marks buildings for
removal (or takes ghosts away), for the player to carry out once they get
there. Everything else works as ever: inspecting, recipes, requests,
docking, routes and jumps. The fleet panel says which ship the player is
aboard.

### Ghosts and removal marks

What can't be built by hand at once is planned instead. A building placed
out of reach, or one the player has none of, goes down as a ghost: the
building drawn faint and tinted blue, with its settings (the last picked
for its kind), costing nothing, doing nothing, and ignored by items. Every
paste is all ghosts, and so is every building of a ship's copy (see The
fleet). A ghost needs hull and no building or other ghost under it; a
building put down by hand over one replaces it. Right click takes a ghost
away, from anywhere.

Right click on a building out of reach marks it for removal instead: a red
cross over it (right click it again to clear the mark). A ghost may go over
a marked building: it waits for it to go.

Ten times a second, the nearest ghost or marked building the player
reaches, on any ship of their group, is carried out: a marked building is
removed into their inventory, with what it held (once there's room for it), and a ghost is built from
their inventory or, without one there, from the bridge of the ship it's
on. So walking down a pasted line builds it as they go, and a factory that
belts its own buildings into its bridge builds its own ghosts while they
stand by. A ghost whose building neither has stays, outlined amber. The
grid's top-left corner counts the ghosts and marks on the ships on screen,
and what the ghosts lack ("6 ghosts: need 4 Transport belt"), and when
removals wait for room in the player's inventory.

The player carries an inventory of their own, apart from every bridge:
the build palette's list and counts are theirs, and only they hand-craft, from what
they carry, anywhere. A new game starts it with the starting kit (the fuel
cells stay in the bridge).

### Inventories and stacks

The player's inventory and every bridge's are made of slots, each holding
a stack of one item, up to its stack size; what's held of an item fills as
many slots as its stacks take, the last one partly. The player has 40
slots; a bridge 36, one for each cell of its 6x6; a cargo hold 6, however
many items they hold (600 steel, but 300 ore). The sizes are fixed for
now.

| Items | Stack |
|---|---|
| Iron and copper ore, silica, carbon, iridium ore | 50 |
| Iron and copper plates, glass, steel, silicon, plastic | 100 |
| Iridium plates | 50 |
| Fuel cells (one stack is a skiff's jump) | 20 |
| Gears, circuits | 100 |
| Structural frames, advanced circuits | 50 |
| Processors | 20 |
| Transport and express belts | 100 |
| Belt tunnels, junctions, routers, filter and reverse sorters | 50 |
| Unloaders, cargo holds | 20 |
| Asteroid collectors, solar furnaces, providers, refineries, Mk1 and Mk2 fabricators | 10 |
| Tractor arrays, Mk3 fabricators | 5 |

When an inventory is full:

- A full bridge or cargo hold takes nothing more from belts (or
  unloaders, or a docked lane): they back up. One with every slot used
  still takes what tops up a partial stack.
- Taking and putting by hand move only what fits.
- A building is removed only if it and what it held all fit in the
  player's inventory ("Your inventory is full"); a marked one waits.
- A hand-craft that's done waits, its progress bar amber, until what it
  makes fits.
- A few refunds are given whatever the room: changing a machine's recipe or
  a collector's target, cancelling a craft, the tutorial's grants, and
  undo. An inventory past its slots (those, or a save from before the
  slots) takes nothing more until it's back within them.

E (or Inventory in the top bar) opens the inventory window: the player's
slots, and hand-crafting beside them (click a recipe: 1, Shift: 5; right
clicking a palette icon crafts one too). Clicking a building there picks
it to build. The left panel is the build palette, with the craft queue
always at its bottom.

Belts still deliver into bridges and cargo holds, so items reach the
player by hand: inspecting a bridge or cargo hold shows its slots, and
within reach the player's beside them. Clicking a stack moves it across
(Shift: every one of that item; right click: half the stack), and Take
every building, Take all and Put all in move everything they can.

Inspecting a machine or collector shows its output: what it has made (or
gathered) waiting to go out. Within reach, clicking a stack takes it into
the player's inventory the same way, and Take all takes everything that
fits; nothing goes back in by hand, and its ingredients stay put. A
machine stops once four crafts' worth waits to go out; its inspector then
says "Output full", and that nothing is taking what it made.

## Belts and machines

Each collector is aimed at one raw resource (iron ore, copper ore, silica or
carbon; the tractor array can also gather iridium ore) and gathers it at a set rate into an internal buffer, stalling when it
is full, or when what it's aimed at has run out in its sector (see Running
out, under the star map). As in Mindustry
there are no inserters: buildings put their output straight onto neighboring
belts (or into neighboring buildings that take it), and belts carry items
into whatever they point at, the bridge included. Machines craft the recipe
the player picks for them, and collectors gather what the player aims them
at (click one on the grid).

The bridge keeps item requests (click it on the grid, then Requests): how many of an item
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

## The war effort: deliveries, currency and the shop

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
  than the one before (about 5, 9, 16, 24, 33 and 47 currency a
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
of one part waits on the belts and can't keep out another. A good that both a
requisition and a quota want goes to the requisition first, so the quotas
never hold the story back. Providers only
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
tree after about 15 rounds of them.

What's left goes on levelled research, under the tree in the Shop: lines
bought level by level, shown as a chain of 20, each level 10% better and 30% dearer than
the last (from 40 currency, up to level 20), each opened by a tech:

- Mining yield (after Tractor beams): collectors and tractor arrays
  gather faster.
- Assembly (after Fabrication): furnaces, fabricators and refineries
  craft faster.

A player who buys the cheapest research they can has about a dozen levels
of each by the time the map runs dry.

## The fleet

The player commands a fleet. "Build a new ship...", at the top of the fleet
panel (right), opens a window to pick a layout and build a ship in it from
the player's inventory, for the layout's cost in plates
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
a new ship in its layout with every building it has planned as a ghost,
where it has it, with their settings (never what they hold), and, ticked,
the same freight route (stopped, to start from its bridge's inspector). It
costs only the layout's cost, from the player's inventory, and is placed
the same way; the player walks across the dock to build it.

Every ship keeps running while another is on screen; the fleet panel on the
right has a row per ship, with where it is and how its route stands (amber
when it's stuck). Clicking a row (or `[` and `]`) shows that ship in
remote view (see The player), and double-clicking one renames that ship. Deliveries are the fleet's: what any ship's providers deliver counts,
the currency is shared, and a recipe unlocked is unlocked on every ship.

### Docking

Items only move between ships through docking ports. Every ship has four,
fixed like its engines and bridge: on its left and right sides, level with
the bridge, and on its top (bow) and bottom (stern), each 4 tiles across,
jutting one tile out from the hull. Any port can dock to any port of
another ship in the same sector, as long as the ships then fit: the two
ports face each other, lane to lane, so the second ship turns a quarter or
half way round unless the ports are on opposite sides (left to right, top
to bottom), and no hull of one ship (or of the ships docked to it) may
overlap another's. Ships differ in size, so docked ships don't form a grid.
Docked ships form a group that shows as one row, under its oldest ship's
name ("Flagship +1 docked"), and is drawn together on the grid. Two ships of
one group never dock to each other again: when two groups dock, any other free ports that end up face to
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

Each bridge keeps its own contents (inspect one to see them). Building
takes from the player, on any ship: that's how a new ship gets its first
buildings.

Zoomed out, each ship's name shows over its bridge. A docking port's tile points the way its lane carries items, and
out of the hull while the lane is closed.

The view of a ship or docked group turns a quarter either way with `,` and
`.` (or the arrow buttons at the grid's top-right corner). Only the view
turns: building, copying and pasting work as seen on screen, and a
blueprint copied from a turned ship pastes the way it looked. Sprites don't
turn with the view, except for the buildings that face a way (belts,
tunnels, unloaders, docking lanes); a building that isn't square (the ion
thruster) has a sprite for each other way its ship's bow can point: two
sideways and one upside down.

### Freight routes

A ship's freight route is set in its bridge's inspector (click the
bridge, then Freight route, which opens it in the same window);
"Add to this ship's route" on a sector's map card adds a stop and opens
it there. A route has up to 8
stops in sectors on the map, each with a condition for leaving it:

- **Wait**: so many seconds.
- **Until it holds**: at least so many of an item. The route window warns
  when that's more than the ship could ever carry (every slot of its bridge
  and cargo holds full of it), since it would never leave.
- **Until it holds at most**: so many of an item (0: until it has none).
- **Until cargo full**: every cargo hold aboard is full, a full stack in
  every slot. A ship with no cargo holds never leaves such a stop, and its
  route says it's stuck.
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
the fuel cells in its bridge. Under Start the route, the route window
warns before it's started when the ship is short of the fuel cells for a
jump, and when the player is aboard (it takes them along). A running route
bound elsewhere whose bridge can't charge its thrusters turns amber and
says so ("Route stuck: bound for Eryis Reach, but 20 fuel cells short of a
jump"), where one merely charging stays green. The map draws its route in teal with the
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

## The star map

Beyond home lies a star map of sectors (M, or the Map button above the grid),
a new one for each game. Every sector is safe: there are no enemies
anywhere. The whole map shows from the start, every sector with its
resources, so jumps and routes can be planned from the first minute. Each
sector's dot shows its field's ore (home's is plain green), and a sector a
ship has been to is ringed brighter as visited.

### Ore geography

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

### Running out

Every sector's resources run out. Each holds so many of each raw resource
(the map shows how many are left, in amber once under a fifth), and every
catch a collector makes there takes one; ships in the same sector share
them. When one is gone it's gone for good: collectors aimed at it there
stall (outlined in amber). The game says so over the grid, with a sound,
twice: when a sector's ore falls under a fifth of what it started with
("Home is running low on copper ore: 340 left"), and when it runs out.
When a field runs dry, it's the miners that move, not the factory.

(`tools/home_reserves_model.py` modelled home's old amounts, from when home
had every ore; it hasn't been redone for the starter stock.)

### Jumps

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

## The encyclopedia

The encyclopedia (L, or the button beside the Shop) looks up anything in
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
