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
