# Steam store screenshots

Full-resolution (1920x1080) captures of the game, for the Steam store page.
Steam asks for at least five, 16:9, 1920x1080 or larger.

| File | What it shows |
| --- | --- |
| `01-frigate-factory.png` | A Frigate docked to the Flagship at Home, its deck covered in production lines: tractor arrays and glass furnaces up top, iron and copper into circuits, silica and carbon into silicon, plastic refineries, fuel cell and gear fabricators. |
| `02-factory-closeup.png` | The same factory, zoomed in round the Frigate's bridge: plates, glass, silica and plastic on the belts. |
| `03-in-transit.png` | Ship 3, an iridium hauler, mid-jump to Lyson Gate on its freight route, thrusters firing. |
| `04-star-map.png` | The star map, with Lyson Gate's details open and Ship 3 on its way there. |
| `05-tech-tree.png` | The Shop's tech tree, with the Frigate hull picked. |
| `06-flagship-deck.png` | The player's drone on the Flagship's deck. |

## How they were taken

All six come from one save: the 2h50m `balance-v2` playtest, played to the
war effort's victory. The game ran a plain Linux build (`make OPTFLAGS=-O2`)
in a 1920x1080 Xvfb display, and each screenshot was taken of that display.

Before the screenshots were taken, the save was changed in these ways:

- The debug menu granted the Frigate hull. The player was then given the
  items to build one, and the Frigate was built and docked through the
  Fleet panel's Build a new ship.
- The Frigate's factory (shots 01 and 02) was laid out by a script that
  wrote its buildings into the save. The game then ran it for a few minutes
  until the belts filled.
- Home's ore fields, which the playtest had mined out, were refilled, so the
  collectors aren't flagged as out of ore.

Everything else is as the playtest left it: the Flagship, the other ships
and their routes, the map and the techs.
