# Saves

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
pods and suppliers out): saves from before it no longer load
(`kOldestSaveVersion` is 15). Format 16 docks any port to any port, and gave
every ship top and bottom ports; a format 15 save still loads, its docks all
left to right. Format 17 (the current one) added route stops that leave on
cargo full, cargo empty or idle, and time limits on stops; older saves load
with none. Items and recipes the game no longer knows don't
make a save or blueprint unreadable, though: they're simply left out, with
the buildings, crafts, filters and requests that name them (a craft of one
under way is dropped, its ingredients with it).

The player is saved in the `"world"`'s `"player"` key: the ship they stand
on (its id), where on its grid (`"x"`, `"y"`, in 240ths of a cell from its
top-left corner) and which way they face. A save without it, from before
the player, or with them off the hull or on a ship not in the fleet, starts
them just below the flagship's bridge, so it came without a format change.

A ship's ghosts and removal marks (see the design's "Ghosts and removal
marks") are saved with it, under the ship's entry in the `"fleet"`'s
`"ships"`: `"ghosts"` as a blueprint (the same JSON as a blueprint's text,
each building's `"x"` and `"y"` its cell on the ship's grid) and `"marks"`
as `[x, y]` cells of marked buildings. Each is left out when there are none.
One that no longer fits as it loads is dropped. Older saves have none, so
they came without a format change.

The player's inventory and craft queue are saved in the `"fleet"`'s
`"pack"` key (`"inventory"`, `"queue"`). A save without it, from when each
bridge kept its own craft queue and an "active" bridge was built from,
moves every building (every item that can be placed) out of every bridge
into the player's inventory as it loads; whatever else the bridges hold
stays there. A bridge's old craft queue is dropped, its ingredients back in
that bridge, and the old "active" key is ignored, so this too came without
a format change.

Inventories are saved as counts of each item, as before their slots, so
slots came without a format change either (cargo holds' too, which used to
take 100 items of any kind). A save holding more than an
inventory's slots (from before them) loads over full: it then takes
nothing more until it's emptied below its slots.

A tutorial's game carries a `"tutorial"` key in its `"world"`: the step under
way and its tasks done (by id, so reordering the steps doesn't break a
save), the counts its checks compare with, the target sector, whether it's
finished, and the hints shown. (Earlier tutorial saves also have the
"route_stops_seen" of a task since dropped: it's ignored.) A save without the key
has no tutorial, which is what every older save means, so it came without a
format change.
