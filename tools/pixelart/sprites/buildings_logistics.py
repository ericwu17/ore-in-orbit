"""The hull, belts and other logistics buildings (32 art px per cell).

Belts face North and rotate, so their lighting is even from left to right.
"""

import math

from colors import AMBER, OUTLINE, RED, TEAL, WARN
from kit import band_pick, ramp, shade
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
#
# A belt is drawn pixel by pixel from its segments: the straight run from the
# back edge, and a quarter-circle curve in from the left or right edge (round
# the front corner on that side, as items ride it: DrawBeltItems). Each
# segment gives a pixel a sideways offset u from its centerline and a
# distance v along it (0 at the front edge, 32 at the entry), and the belt's
# cross-section turns u into belt or rail. Belt wins over rail, so a side
# feed cuts an opening in the main line's rail.

BELT_RUBBER = (36, 38, 44)
TRANSPORT_RAIL = (104, 112, 126)
TRANSPORT_MARK = (150, 112, 46)
EXPRESS_RAIL = (176, 126, 44)
EXPRESS_MARK = (255, 190, 70)
EXPRESS_RUBBER = (40, 36, 34)

# Which edges feed each shape (the file name suffix; "" is straight).
BELT_SHAPES = {
    "": ("back",),
    "CurveLeft": ("left",),
    "CurveRight": ("right",),
    "SideLeft": ("back", "left"),
    "SideRight": ("back", "right"),
    "SideBoth": ("back", "left", "right"),
    "Merge": ("left", "right"),
}


def _segment(feed, x, y):
    """(u, v) of pixel center (x, y) on the segment fed from `feed`."""
    if feed == "back":
        return x - 16.0, y
    cx = 0.0 if feed == "left" else 32.0
    r = math.hypot(x - cx, y)
    phi = math.atan2(y, abs(x - cx))  # 0 at the front edge, pi/2 at the side
    # Left of travel is toward the corner on a left curve, away on a right.
    u = (r - 16.0) if feed == "left" else (16.0 - r)
    return u, phi / (math.pi / 2) * 32.0


def _cross_section(u, v, rubber, rail):
    """The color at sideways offset u, distance v along: belt in the middle,
    a rail at each side (lit evenly: the belt rotates)."""
    a = abs(u)
    if a < 11:
        k = int(math.floor(v)) % 4
        return {0: shade(rubber, -0.35), 1: shade(rubber, 0.14)}.get(k, rubber), True
    if a < 12:
        return shade(rubber, -0.5), False
    if a < 13:
        return shade(rail, -0.3), False
    if a < 14:
        return rail, False
    if a < 15:
        lit = shade(rail, 0.28)
        if int(math.floor(v)) in (4, 20):
            return shade(rail, 0.5), False
        return lit, False
    return OUTLINE, False


def belt_shape(c, feeds, rubber, rail, mark):
    for y in range(32):
        for x in range(32):
            best = None
            for rank, feed in enumerate(f for f in ("back", "left", "right") if f in feeds):
                u, v = _segment(feed, x + 0.5, y + 0.5)
                if abs(u) > 16:
                    continue
                col, is_belt = _cross_section(u, v, rubber, rail)
                score = (is_belt, -rank)
                if best is None or score > best[0]:
                    best = (score, col)
            if best:
                c.set(x, y, best[1])
    # A direction mark near the front: a chevron pointing North.
    for i in range(5):
        for x in (15 - i, 16 + i):
            c.set(x, 6 + i, mark)
            c.set(x, 7 + i, shade(mark, -0.35))


def _register_belts(name, rubber, rail, mark):
    for shape, feeds in BELT_SHAPES.items():
        building(name + shape)(lambda c, feeds=feeds: belt_shape(c, feeds, rubber, rail, mark))


_register_belts("TransportBelt", BELT_RUBBER, TRANSPORT_RAIL, TRANSPORT_MARK)
_register_belts("ExpressBelt", EXPRESS_RUBBER, EXPRESS_RAIL, EXPRESS_MARK)


# --- belt tunnels ------------------------------------------------------------

def tunnel(c, mouth_at_back):
    """A tunnel end: a straight express-speed belt running into an armored
    housing. An exit's items come up at its back (South) edge, an entrance's
    go down at its front (North) edge."""
    belt_shape(c, ("back",), EXPRESS_RUBBER, EXPRESS_RAIL, EXPRESS_MARK)
    hood = (60, 66, 76)
    y0, y1 = (18, 31) if mouth_at_back else (0, 13)
    c.plate(0, y0, 31, y1, hood, edge=1)
    # Hazard band on the far side of the housing.
    hy = (y1 - 4, y1 - 2) if mouth_at_back else (y0 + 2, y0 + 4)
    c.hazard(3, hy[0], 28, hy[1], AMBER, (26, 24, 22), period=4)
    # The dark opening, deepening into the housing.
    my = range(y0 + 1, y0 + 7) if mouth_at_back else range(y1 - 1, y1 - 7, -1)
    for i, y in enumerate(my):
        c.hline(6, 25, y, shade((40, 40, 48), -0.25 * i) if i else shade(hood, -0.45))
    for y in my:
        c.set(5, y, OUTLINE)
        c.set(26, y, OUTLINE)
    for x, y in ((2, hy[0] - 3 if mouth_at_back else hy[1] + 2), (28, hy[0] - 3 if mouth_at_back else hy[1] + 2)):
        c.bolt(x, y, hood)


@building("BeltTunnel")
def belt_tunnel_exit(c):
    tunnel(c, mouth_at_back=True)


@building("BeltTunnelEntrance")
def belt_tunnel_entrance(c):
    tunnel(c, mouth_at_back=False)


# --- sorting -----------------------------------------------------------------
#
# Sorters, junctions and routers don't rotate, so they look the same from
# every side. The game draws a sorter's (and unloader's, requester's) picked
# item over the middle, about 16 art px across: those get a socket there.

HOUSING = (60, 66, 76)


def housing(c, base=HOUSING):
    c.plate(0, 0, 31, 31, base, edge=1)
    for x, y in ((2, 2), (28, 2), (2, 28), (28, 28)):
        c.bolt(x, y, base)


def socket(c, glow):
    """A round recess in the middle with a lit ring round it."""
    c.disc(16, 16, 10, OUTLINE)
    c.ring(16, 16, 8, 9.6, glow)
    c.ring(16, 16, 8.6, 9.6, shade(glow, -0.35))
    c.disc(16, 16, 8, (22, 24, 30))
    c.ring(16, 16, 6.8, 8, (32, 34, 42))


def side_marks(c, col, outward=True):
    """A chevron at the middle of each side, pointing out (or in)."""
    dark = shade(col, -0.45)
    for side in range(4):
        pts = []
        for i in range(3):
            y = 1 + i if outward else 3 - i
            pts += [(15 - i, y, col), (16 + i, y, col), (15 - i, y + 1, dark), (16 + i, y + 1, dark)]
        for x, y, k in pts:
            for _ in range(side):  # turn the North one round the middle
                x, y = 31 - y, x
            c.set(x, y, k)


def sorter(c, accent):
    housing(c)
    # A belt runs through each way, under the sorting drum.
    for y in range(4, 28):
        for x in (4, 27):
            c.set(x, y, shade(HOUSING, -0.4))
    c.rect(5, 0, 26, 31, BELT_RUBBER)
    c.rect(0, 5, 31, 26, BELT_RUBBER)
    for t in range(0, 32, 4):
        c.hline(5, 26, t, shade(BELT_RUBBER, -0.35))
        c.vline(t, 5, 26, shade(BELT_RUBBER, -0.35))
    for x0, y0 in ((0, 0), (27, 0), (0, 27), (27, 27)):
        c.plate(x0, y0, x0 + 4, y0 + 4, HOUSING, edge=1)
    c.frame(0, 0, 31, 31, OUTLINE)
    socket(c, accent)
    side_marks(c, accent)


@building("FilterSorter")
def filter_sorter(c):
    sorter(c, WARN)


@building("ReverseSorter")
def reverse_sorter(c):
    sorter(c, RED)
    # Hazard corners: this one turns the picked item aside.
    for x0, y0 in ((0, 0), (27, 0), (0, 27), (27, 27)):
        c.hazard(x0 + 1, y0 + 1, x0 + 3, y0 + 3, RED, (26, 24, 22), period=2)


@building("Junction")
def junction(c):
    # Two belts crossing: rubber in a plus, rails only in the corners, and a
    # small cover plate where they cross.
    c.rect(0, 0, 31, 31, BELT_RUBBER)
    for t in range(0, 32, 4):
        c.hline(5, 26, t, shade(BELT_RUBBER, -0.35))
        c.hline(5, 26, t + 1, shade(BELT_RUBBER, 0.14))
        c.vline(t, 5, 26, shade(BELT_RUBBER, -0.35))
        c.vline(t + 1, 5, 26, shade(BELT_RUBBER, 0.14))
    for x0, y0 in ((0, 0), (27, 0), (0, 27), (27, 27)):
        c.plate(x0, y0, x0 + 4, y0 + 4, TRANSPORT_RAIL, edge=1)
    c.frame(0, 0, 31, 31, OUTLINE)
    c.rect(11, 11, 20, 20, OUTLINE)
    c.plate(12, 12, 19, 19, TRANSPORT_RAIL, edge=1, outline=None)
    c.rect(15, 13, 16, 18, shade(TRANSPORT_RAIL, -0.4))
    c.rect(13, 15, 18, 16, shade(TRANSPORT_RAIL, -0.4))
    side_marks(c, (150, 156, 166))


@building("Router")
def router(c):
    housing(c)
    # A rotor in the middle sends items out of each side in turn.
    c.disc(16, 16, 11, OUTLINE)
    c.shaded_disc(16, 16, 10, ramp((92, 100, 114)), dither=False, height=0.4)
    for i in range(4):
        a = i * math.pi / 2 + math.pi / 4
        for r10 in range(30, 95):
            r = r10 / 10
            x = int(16 + math.cos(a + r * 0.06) * r)
            y = int(16 + math.sin(a + r * 0.06) * r)
            c.set(x, y, shade((92, 100, 114), -0.5))
    c.disc(16, 16, 3, OUTLINE)
    c.disc(16, 16, 2, TEAL)
    c.set(15, 15, shade(TEAL, 0.5))
    side_marks(c, AMBER)


# --- storage and hand-over ---------------------------------------------------

def even_plate(c, x0, y0, x1, y1, base):
    """A plate with the same edge all round, for buildings that rotate."""
    c.rect(x0, y0, x1, y1, base)
    c.frame(x0 + 1, y0 + 1, x1 - 1, y1 - 1, shade(base, 0.14))
    c.frame(x0, y0, x1, y1, OUTLINE)


@building("Unloader")
def unloader(c):
    # Takes from the storage behind it (South) and puts out in front (North).
    even_plate(c, 0, 0, 31, 31, HOUSING)
    # The out belt stub at the front.
    c.rect(6, 1, 25, 9, BELT_RUBBER)
    for y in (2, 6):
        c.hline(6, 25, y, shade(BELT_RUBBER, -0.35))
    c.vline(5, 1, 9, OUTLINE)
    c.vline(26, 1, 9, OUTLINE)
    for i in range(3):
        c.set(15 - i, 3 + i, AMBER)
        c.set(16 + i, 3 + i, AMBER)
    # The intake at the back: a grille behind hazard stripes.
    c.hazard(2, 23, 29, 24, AMBER, (26, 24, 22), period=4)
    c.rect(4, 25, 27, 29, OUTLINE)
    c.grille(5, 26, 26, 28, HOUSING, step=2, vertical=True)
    # The socket the picked item shows in.
    c.disc(16, 16, 7.5, OUTLINE)
    c.ring(16, 16, 6, 7, AMBER)
    c.disc(16, 16, 6, (22, 24, 30))


def pad(c, glow):
    """A round transfer pad: rings that glow toward the middle."""
    c.disc(16, 16, 11, OUTLINE)
    c.disc(16, 16, 10, shade(HOUSING, -0.2))
    for r, k in ((9, -0.55), (7, -0.25), (5, 0.0), (3, 0.35)):
        c.ring(16, 16, r - 1, r, shade(glow, k))
    c.disc(16, 16, 1.5, shade(glow, 0.6))


@building("Provider")
def provider(c):
    housing(c)
    pad(c, TEAL)
    side_marks(c, TEAL, outward=True)


@building("Requester")
def requester(c):
    housing(c)
    # A socket for the picked item, inside a glowing pad.
    c.disc(16, 16, 11, OUTLINE)
    c.ring(16, 16, 8.5, 10, shade(TEAL, -0.3))
    c.ring(16, 16, 9, 10, TEAL)
    c.disc(16, 16, 8.5, (22, 24, 30))
    c.ring(16, 16, 7.2, 8.5, (32, 34, 42))
    side_marks(c, TEAL, outward=False)


CARGO = (92, 88, 72)


@building("CargoHold", 2, 2)
def cargo_hold(c):
    c.plate(0, 0, 63, 63, HOUSING, edge=2)
    for x, y in ((3, 3), (59, 3), (3, 59), (59, 59)):
        c.rivet(x, y, HOUSING)
    # Hazard stripes round the hatch.
    c.rect(6, 6, 57, 57, OUTLINE)
    c.hazard(7, 7, 56, 56, AMBER, (26, 24, 22), period=6)
    # Two corrugated hatch doors.
    for x0, x1 in ((10, 31), (32, 53)):
        c.plate(x0, 10, x1, 53, CARGO, edge=1)
        for x in range(x0 + 3, x1 - 1, 4):
            c.vline(x, 12, 51, shade(CARGO, 0.18))
            c.vline(x + 1, 12, 51, shade(CARGO, -0.12))
            c.vline(x + 2, 12, 51, shade(CARGO, -0.3))
    # The lock bar across them, with its handle.
    c.rect(8, 29, 55, 34, OUTLINE)
    c.plate(9, 30, 54, 33, (120, 128, 140), edge=1, outline=None)
    c.rect(27, 27, 36, 36, OUTLINE)
    c.plate(28, 28, 35, 35, AMBER, edge=1, outline=None)
    c.rect(30, 31, 33, 32, shade(AMBER, -0.5))
