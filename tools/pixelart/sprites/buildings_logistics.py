"""The hull, belts and other logistics buildings (32 art px per cell).

Belts face North and rotate, so their lighting is even from left to right.
"""

from colors import OUTLINE
from kit import shade
from registry import building

DECK = (64, 70, 80)


@building("Hull")
def hull(c):
    # One deck plate per cell: lit top and left seams, shaded bottom and
    # right, so neighboring cells read as separate plates. Low contrast, so
    # buildings stand out on it.
    c.rect(0, 0, 31, 31, DECK)
    c.speckle(1, 1, 30, 30, [shade(DECK, -0.06), shade(DECK, 0.05)], 0.18, seed=11)
    c.hline(0, 31, 0, shade(DECK, 0.16))
    c.vline(0, 0, 31, shade(DECK, 0.16))
    c.hline(0, 31, 31, shade(DECK, -0.34))
    c.vline(31, 0, 31, shade(DECK, -0.34))
    c.hline(1, 30, 30, shade(DECK, -0.12))
    c.vline(30, 1, 30, shade(DECK, -0.12))
    for x, y in ((3, 3), (27, 3), (3, 27), (27, 27)):
        c.bolt(x, y, DECK)
    # A faint stamped panel line.
    c.hline(6, 25, 15, shade(DECK, -0.1))
    c.hline(6, 25, 16, shade(DECK, 0.06))


# --- belts -------------------------------------------------------------------

BELT_RUBBER = (36, 38, 44)
TRANSPORT_RAIL = (104, 112, 126)
TRANSPORT_MARK = (128, 98, 46)


def belt_straight(c, rail, mark, x0=0, y0=0):
    """A belt cell running North: side rails and a ridged belt between."""
    # The belt, with a ridge every 4 rows (tiles across cells).
    for y in range(32):
        k = (y % 4)
        col = {0: shade(BELT_RUBBER, -0.35), 1: shade(BELT_RUBBER, 0.14)}.get(k, BELT_RUBBER)
        c.hline(x0 + 5, x0 + 26, y0 + y, col)
    # A direction mark in the middle: a chevron pointing North.
    for i in range(5):
        for x in (15 - i, 16 + i):
            c.set(x0 + x, y0 + 12 + i, mark)
            c.set(x0 + x, y0 + 13 + i, shade(mark, -0.3))
    # Rails, mirrored: outline, lit top, face, shadow onto the belt.
    for side in (0, 1):
        xs = [0, 1, 2, 3, 4] if side == 0 else [31, 30, 29, 28, 27]
        cols = [OUTLINE, shade(rail, 0.28), rail, shade(rail, -0.3), shade(BELT_RUBBER, -0.5)]
        for x, col in zip(xs, cols):
            c.vline(x0 + x, y0, y0 + 31, col)
        for y in (4, 20):
            c.bolt(x0 + xs[1], y0 + y, rail)


@building("TransportBelt")
def transport_belt(c):
    belt_straight(c, TRANSPORT_RAIL, TRANSPORT_MARK)
