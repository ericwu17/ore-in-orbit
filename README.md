# Ore in Orbit

A factory game on ships in space. Build a production line on your
ship's deck, grow it into a fleet, and manage freight routes across a star map
to keep on growing your factory.

## Goals

- To publish something playable on Steam by May 2027.
- To experiment with building a game with generative AI. Currently, Claude Opus is used to generate the source code and assets.

## What the game has to offer

- Build a factory with collectors, belts, sorters, tunnels, furnaces and
  fabricators on a fixed hull. There are no inserters (unlike Factorio): machines feed belts
  directly, like in Mindustry.
- You deliver goods to the home sector, which gives you currency, used in the shop to unlock new technologies.
- Ships can dock to each other to join multiple ships into a "bigger factory" entity.
- A star map with 24 sectors, so ore can be brought from other sectors to home for processing.
- A tutorial, an in-game encyclopedia, and blueprints.

This is in early development. It's playable from start to finish of the war effort "storyline",
but the balance, art and sounds are all still changing. Builds for mac, linux, and windows.

## Quick start

C++20, SDL3 (built from source and linked statically), Dear ImGui and
ImPlot. On macOS:

```sh
brew install cmake
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

`make test` runs the headless tests. 

For Linux, Windows and release builds,
see [Building](docs/building.md).

## Documentation

- [Building](docs/building.md): every platform, release builds and the CI
  artifacts.
- [Design](docs/design.md): how the game plays, in detail. It covers the
  ship, belts, the war effort and Shop, the fleet, docking, freight routes
  and the star map.
- [Controls](docs/controls.md): every key, plus undo and blueprints.
- [Saves](docs/saves.md): where saves live, and the save format's versions.
- [Sprites and sounds](docs/assets.md): the asset files, and the scripts
  that generate them.
- [Code layout](docs/architecture.md): the source tree, layer by layer.
