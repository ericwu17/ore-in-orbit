# Balance analysis tools

Headless tools that measure the game's balance and pacing from its own data
and simulation. They link against `src/sim/` (no SDL, no UI) and read every
number from it (recipes, items, acts, techs, research, quota logic, layouts,
collector and machine specs, the star map generator), so they can be rerun
unchanged when content changes, for example when production chains get
longer.

## Build

    make balance              # or: tools/balance/build.sh

Builds `tables`, `groundtruth` and `model` into `build-balance/base/bin/`
(gitignored), never into the game's own build dirs and never as part of the
default build. A variant of the game, with one constant patched in a copy of
`src/sim/`, builds with

    tools/balance/build.sh NAME 'file-in-src/sim:perl-substitution' ...

into `build-balance/NAME/`; a patch that matches nothing is an error.

## Run

| tool | what it does | how long | output |
|---|---|---|---|
| `build-balance/base/bin/tables [seeds]` | Tables straight from the game's data, no model: every item's raw content and machine-seconds, each act's requisitions in raw, machine time and currency, techs and research against the currency there is, the quota pay curve, buildings, ship layouts (cost, hull, engines, fuel per jump), star-map geography over many seeds (ore per type against what the story needs, distance from home to each field type, minor deposits), and fuel per ore hauled by layout and batch size. | seconds | `tables.out.md` |
| `build-balance/base/bin/groundtruth [seeds] [hours]` | Ground truth from the real `World`, tick by tick: collector rates and how soon a bridge fills, machines' crafts per minute, the starting kit run by a small bot (first deliveries), a skiff miner hauling its own ore field to home (docking with the factory and unloading over the lanes) by batch size, and a hauler docking with a parked miner. | ~15 min at 6 seeds x 1.5 h | `groundtruth.out.md` |
| `build-balance/base/bin/model [--seeds=N] [--hours=H] [--strategies=a,b] [--chain=K]` | A whole-game model over many seeds and five player strategies (`hopper`, `freight`, `pin`, `nojump`, `sprawl`; see the top of `model.cpp`): milestones (acts, techs, ships, research levels, the map running dry), currency over time, how games end, and what held production back before and after victory. `--chain=K` makes every delivered good of craft depth 2+ K tiers deeper (`--chain-raw`, `--chain-time`: the multipliers per tier). `--trace=SEED` prints one game's timeline to stderr. | ~1 min at 20 seeds | `model.out.md` |
| `tools/balance/sweep.py [--seeds=N] [--hours=H] [--only=a,b]` | Sensitivity sweeps: builds each variant in its `VARIANTS` list (one knob patched in the game's source: fuel cell carbon, cells per jump, field size, sector carbon, act size, quota growth and cap, research growth, layout costs, ...) and the `--chain` rows, and tabulates the model's summary for each. | ~25 min | `sweep.out.md` |

## How far to trust each

- `tables` is arithmetic on the game's data: exact.
- `groundtruth` is the game itself, with hand-built layouts and a bot
  where a player would be: exact for what it measures, but a real player's
  layouts differ.
- `model` abstracts the player and the factory layout: machines are pooled
  speed per craft category, the hull is a budget of cells, the player places
  a few buildings a minute and decides by simple rules. Its freight trip is
  calibrated against `groundtruth` (G4) and prints the comparison. Read its
  times as a near-perfect player's lower bounds; its rankings and the
  directions of the sweeps are more robust than its absolute numbers. The
  `hopper` and `sprawl` strategies depend most on its rules.

## Adding to it

New items, recipes, acts, techs and layouts need no change here. A new
craft category or research line shows up in the tables by itself; the model
pools machines per category in `Game::cat_speed` and places them in
`Game::grow_factory`, which need a line for a new machine kind. A new knob to
sweep is one line in `VARIANTS` in `sweep.py`.
