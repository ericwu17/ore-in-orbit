"""Raw resources and processed materials (16x16 items)."""

from colors import OUTLINE
from kit import ramp, shade
from registry import item
from shapes import lump, slab

# --- raw resources -----------------------------------------------------------

IRON_ROCK = [(38, 36, 44), (62, 58, 68), (92, 86, 94), (124, 116, 120), (160, 152, 150)]
IRON_RUST = [(132, 70, 44), (176, 98, 60)]
IRON_GLINT = (206, 216, 228)


@item("IronOre")
def iron_ore(c):
    # A chunky rock: a big lump with a smaller one on its right shoulder.
    lump(c, [(7.0, 9.0, 5.6), (10.6, 7.6, 4.2), (5.0, 11.0, 3.6), (10.0, 11.4, 3.4)], IRON_ROCK, seed=3)
    # Rusty iron-bearing veins and metal glints.
    for x, y, k in ((5, 8, 1), (6, 8, 0), (9, 11, 0), (10, 11, 1), (11, 6, 0), (4, 11, 0), (8, 13, 0)):
        if c.opaque(x, y):
            c.set(x, y, IRON_RUST[k])
    for x, y in ((7, 6), (11, 9), (4, 9)):
        if c.opaque(x, y):
            c.set(x, y, IRON_GLINT)
    c.outline(OUTLINE)


# --- processed materials -----------------------------------------------------

IRON_PLATE = (150, 160, 174)


@item("IronPlate")
def iron_plate(c):
    # A rolled plate in three-quarter view, with a stamped edge line.
    slab(c, 2, 5, 13, 10, 2, IRON_PLATE)
    c.hline(4, 11, 7, shade(IRON_PLATE, 0.12))
    c.hline(4, 11, 8, shade(IRON_PLATE, -0.16))
    c.set(3, 6, shade(IRON_PLATE, 0.55))
    c.set(4, 6, shade(IRON_PLATE, 0.4))


# --- batch 4: more raw resources -----------------------------------------------

def flecks(c, points, colors):
    for i, (x, y) in enumerate(points):
        if c.opaque(x, y):
            c.set(x, y, colors[i % len(colors)])


COPPER_ROCK = [(52, 36, 32), (88, 58, 46), (128, 84, 58), (168, 112, 72), (204, 150, 104)]


@item("CopperOre")
def copper_ore(c):
    # A wide, flat lump: copper-brown rock with green malachite and bright
    # copper.
    lump(c, [(6.0, 9.6, 4.8), (10.4, 9.2, 4.6), (8.0, 7.6, 4.2), (12.6, 11.0, 2.8)], COPPER_ROCK, seed=5)
    flecks(c, [(5, 8), (10, 11), (12, 8), (7, 12)], [(86, 170, 120), (60, 130, 96)])
    flecks(c, [(8, 6), (4, 11), (11, 7)], [(240, 160, 90)])
    c.outline(OUTLINE)


@item("Silica")
def silica(c):
    # A heap of pale quartz shards.
    sand = [(150, 130, 96), (196, 176, 132), (228, 210, 166), (246, 236, 206)]
    rows = [
        "................",
        "................",
        "........d.......",
        ".......dbl......",
        "......dbbl......",
        "...d..dbbbl.....",
        "..dbl.dbbbl..d..",
        "..dbbldbbbbldbl.",
        ".dbbbbdbbbbbdbl.",
        ".dbbbbbmbbbbbbl.",
        ".mmbbbbmmbbbbbbl",
        ".mmmmbbmmmbbbmml",
        "..mmmmmmmmmmmmm.",
        "...mmmmmmmmmmm..",
        "................",
        "................",
    ]
    c.grid(rows, {"d": sand[1], "b": sand[2], "l": sand[3], "m": sand[0]})
    flecks(c, [(8, 3), (13, 7), (4, 7), (9, 6)], [(255, 255, 248)])
    c.outline(OUTLINE)


@item("Carbon")
def carbon(c):
    coal = [(16, 16, 20), (30, 30, 36), (48, 48, 56), (74, 74, 84), (110, 110, 124)]
    lump(c, [(7.6, 9.0, 5.4), (10.8, 8.4, 3.8), (5.0, 10.6, 3.4)], coal, seed=9)
    # Angular facets: flat bands across the lump, and glints.
    for x, y in ((6, 6), (7, 6), (11, 7), (5, 9)):
        if c.opaque(x, y):
            c.set(x, y, (150, 156, 170))
    c.outline((60, 64, 74))


@item("IridiumOre")
def iridium_ore(c):
    rock = [(30, 28, 36), (52, 48, 60), (76, 70, 86), (104, 96, 114), (136, 128, 146)]
    lump(c, [(7.0, 10.0, 5.0), (10.6, 10.6, 3.8), (5.0, 11.4, 3.0)], rock, seed=13)
    # Plum crystals growing out of the top.
    crystal = {"d": (110, 56, 120), "m": (170, 100, 180), "l": (224, 170, 232), "w": (250, 230, 252)}
    c.grid([
        "......l.........",
        ".....lm....w....",
        ".....lmd..lm....",
        ".....lmd.lmd....",
        "..w..lmd.lmd....",
        "..lm.lmd.lmd....",
        "..lmdlmd.lmd....",
    ], crystal)
    c.outline(OUTLINE)


# --- batch 4: processed materials ----------------------------------------------

def ingot(c, top, x0=2, x1=13, y0=6, y1=9, depth=3):
    """A bar narrower on top than at its base, in three-quarter view."""
    front = shade(top, -0.38)
    side = shade(top, -0.2)
    for i, y in enumerate(range(y0, y1 + 1)):
        c.hline(x0 + 1, x1 - 1, y, top)
    c.hline(x0 + 1, x1 - 1, y0, shade(top, 0.3))
    c.vline(x0, y0 + 1, y1 + depth, side)
    c.vline(x1, y0 + 1, y1 + depth, shade(top, -0.5))
    c.rect(x0 + 1, y1 + 1, x1 - 1, y1 + depth, front)
    c.hline(x0 + 1, x1 - 1, y1 + depth, shade(front, -0.3))
    c.outline(OUTLINE)


COPPER_PLATE = (214, 128, 72)


@item("CopperPlate")
def copper_plate(c):
    slab(c, 2, 5, 13, 10, 2, COPPER_PLATE)
    c.hline(4, 11, 7, shade(COPPER_PLATE, 0.12))
    c.hline(4, 11, 8, shade(COPPER_PLATE, -0.16))
    c.set(3, 6, shade(COPPER_PLATE, 0.55))
    c.set(4, 6, shade(COPPER_PLATE, 0.4))


@item("Steel")
def steel(c):
    # A coil of rolled steel, seen end on: blue-grey wraps round a hole.
    import math
    wraps = [(70, 82, 100), (104, 120, 142), (140, 156, 178), (186, 200, 218)]
    for y in range(16):
        for x in range(16):
            dx, dy = x + 0.5 - 8, y + 0.5 - 8
            r = math.hypot(dx, dy)
            if r > 6.8 or r < 2.2:
                continue
            lit = -(dx * 0.6 + dy * 0.75) / max(r, 0.01)
            k = 1 + (1 if lit > 0.3 else 0) - (1 if lit < -0.4 else 0)
            if int(r * 1.5) % 2 == 0:
                k = max(0, k - 1)  # the seams between wraps
            c.set(x, y, wraps[k])
    c.set(5, 4, wraps[3])
    c.set(6, 3, wraps[3])
    c.outline(OUTLINE)


@item("Glass")
def glass(c):
    # A pane of pale blue glass, light showing through.
    pane = (150, 210, 222, 255)
    c.rect(3, 3, 12, 12, (110, 170, 190))
    for y in range(4, 12):
        for x in range(4, 12):
            c.set(x, y, (160, 214, 226) if (x + y) % 7 else (196, 236, 242))
    c.hline(3, 12, 3, (220, 248, 252))
    c.vline(3, 3, 12, (200, 240, 248))
    c.hline(3, 12, 12, (90, 140, 160))
    c.vline(12, 3, 12, (90, 140, 160))
    # Reflections.
    for i in range(4):
        c.set(5 + i, 9 - i, (250, 255, 255))
    c.set(9, 10, (250, 255, 255))
    c.set(10, 9, (250, 255, 255))
    c.outline(OUTLINE)


@item("Silicon")
def silicon(c):
    # A wafer lying flat: a violet-blue ellipse ruled into dies, with a thin
    # edge below.
    top = [(70, 78, 130), (100, 110, 176), (136, 146, 214), (196, 204, 246)]
    for y in range(16):
        for x in range(16):
            dx, dy = (x + 0.5 - 8) / 7.0, (y + 0.5 - 7.5) / 4.6
            if dx * dx + dy * dy > 1:
                continue
            v = 0.45 - 0.35 * dx - 0.3 * dy
            col = top[min(3, max(0, int(v * 4)))]
            if (x % 3 == 1) or (y % 3 == 0):
                col = shade(col, -0.14)
            c.set(x, y, col)
    for x in range(2, 14):
        for y in range(15, 2, -1):
            if c.opaque(x, y):
                c.set(x, y + 1, (30, 32, 52))
                break
    c.set(4, 5, (230, 234, 255))
    c.set(5, 4, (230, 234, 255))
    c.outline(OUTLINE)


IRIDIUM_PLATE = (176, 118, 172)


@item("IridiumPlate")
def iridium_plate(c):
    slab(c, 2, 5, 13, 10, 2, IRIDIUM_PLATE)
    # A brushed sheen across it.
    for i in range(0, 10, 3):
        c.set(3 + i, 6, shade(IRIDIUM_PLATE, 0.5))
        c.set(4 + i, 7, shade(IRIDIUM_PLATE, 0.3))
    c.hline(4, 11, 9, shade(IRIDIUM_PLATE, -0.18))


PLASTIC = (86, 186, 108)


@item("Plastic")
def plastic(c):
    # Two rounded sheets, one on the other.
    for (x0, y0) in ((2, 7), (4, 3)):
        c.rect(x0 + 1, y0, x0 + 9, y0 + 4, PLASTIC)
        c.vline(x0, y0 + 1, y0 + 3, PLASTIC)
        c.vline(x0 + 10, y0 + 1, y0 + 3, PLASTIC)
        c.hline(x0 + 1, x0 + 9, y0, shade(PLASTIC, 0.35))
        c.rect(x0 + 1, y0 + 5, x0 + 9, y0 + 6, shade(PLASTIC, -0.38))
        c.set(x0 + 2, y0 + 1, shade(PLASTIC, 0.6))
        c.set(x0 + 3, y0 + 1, shade(PLASTIC, 0.45))
    c.outline(OUTLINE)


@item("FuelCell")
def fuel_cell(c):
    # A yellow canister with a hazard band and a glowing window.
    body = (240, 190, 50)
    rows = [
        "................",
        "......kkkk......",
        ".....kgggGk.....",
        "....kwyyyyyk....",
        "....kwyyyyYk....",
        "....kHhHhHhk....",
        "....khHhHhHk....",
        "....kwyyyyYk....",
        "....kwyccyYk....",
        "....kwyccyYk....",
        "....kwyyyyYk....",
        "....kHhHhHhk....",
        "....khHhHhHk....",
        "....kwyyyyYk....",
        ".....kYYYYk.....",
        "......kkkk......",
    ]
    c.grid(rows, {
        "k": OUTLINE, "g": (150, 158, 170), "G": (90, 96, 108),
        "w": shade(body, 0.45), "y": body, "Y": shade(body, -0.35),
        "H": (30, 28, 24), "h": body, "c": (120, 240, 200),
    })
