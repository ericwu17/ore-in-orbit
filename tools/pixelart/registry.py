"""Where the sprite modules register their drawing functions.

    @building("Refinery", 3, 3)      # file name, footprint in cells
    def refinery(c): ...             # c: a Canvas, 32 art px per cell

    @item("IronOre")
    def iron_ore(c): ...             # c: a 16x16 Canvas

    @player("DroneNorth")
    def drone_north(c): ...          # c: a 32x32 Canvas
"""

BUILDINGS = {}  # file name (no .png) -> (width, height in cells, function)
ITEMS = {}      # file name (no .png) -> function
PLAYER = {}     # file name (no .png) -> function: the player's drone


def building(name, w=1, h=1):
    def register(fn):
        BUILDINGS[name] = (w, h, fn)
        return fn
    return register


def item(name):
    def register(fn):
        ITEMS[name] = fn
        return fn
    return register


def player(name):
    def register(fn):
        PLAYER[name] = fn
        return fn
    return register
