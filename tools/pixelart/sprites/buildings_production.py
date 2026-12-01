"""Collectors and machines (32 art px per cell)."""

import math

from colors import AMBER, OUTLINE
from kit import band_pick, ramp, shade
from registry import building
from shapes import flange_h, flange_v, pipe_h, pipe_v, tank

HOUSING = (60, 66, 76)        # dark gunmetal base plates
INDUSTRIAL = (204, 152, 54)   # collector yellow
STEEL = [(60, 66, 78), (98, 106, 120), (140, 150, 164), (184, 194, 206), (222, 228, 236)]


def base_plate(c, base=HOUSING, rivet_inset=3):
    """The footprint's own plate: bevelled, outlined, riveted at the corners
    (leaving the top-right corner plain, under the status badge)."""
    c.plate(0, 0, c.w - 1, c.h - 1, base, edge=2)
    c.speckle(3, 3, c.w - 4, c.h - 4, [shade(base, -0.05), shade(base, 0.04)], 0.12, seed=c.w * 7 + c.h)
    for x, y in ((rivet_inset, rivet_inset), (rivet_inset, c.h - rivet_inset - 2),
                 (c.w - rivet_inset - 2, c.h - rivet_inset - 2)):
        c.rivet(x, y, base)


@building("AsteroidCollector", 2, 2)
def asteroid_collector(c):
    base_plate(c)
    cx = cy = 32.0
    # Hazard stripes around the intake, then its yellow housing ring.
    for y in range(64):
        for x in range(64):
            r = math.hypot(x + 0.5 - cx, y + 0.5 - cy)
            if 23.5 <= r < 27:
                c.set(x, y, AMBER if ((x + y) // 3) % 2 == 0 else (26, 24, 22))
    c.ring(cx, cy, 27, 28, OUTLINE)
    ring = ramp(INDUSTRIAL, (-0.5, -0.25, 0.0, 0.22, 0.42))
    for y in range(64):
        for x in range(64):
            dx, dy = x + 0.5 - cx, y + 0.5 - cy
            r = math.hypot(dx, dy)
            if 16 <= r < 23.5:
                # A rounded ring: lit on its outer top left and inner bottom
                # right.
                facing = -(dx * 0.6 + dy * 0.75) / r
                bulge = (r - 19.75) / 3.75  # -1 inner edge .. 1 outer edge
                v = 0.5 + 0.38 * facing * bulge + 0.12 * (1 - abs(bulge))
                c.set(x, y, band_pick(ring, v))
    c.ring(cx, cy, 15, 16, OUTLINE)
    c.ring(cx, cy, 23, 23.6, shade(INDUSTRIAL, -0.55))
    # Bolts around the ring.
    for i in range(12):
        a = i * math.pi / 6
        c.bolt(int(cx + math.cos(a) * 21.5), int(cy + math.sin(a) * 21.5), INDUSTRIAL)
    # The dark throat, lit on its far (bottom right) wall.
    for y in range(64):
        for x in range(64):
            dx, dy = x + 0.5 - cx, y + 0.5 - cy
            r = math.hypot(dx, dy)
            if r < 15:
                facing = (dx * 0.6 + dy * 0.75) / max(r, 0.01)
                v = 0.12 + 0.22 * facing * (r / 15)
                c.set(x, y, band_pick([(14, 14, 18), (26, 26, 32), (40, 40, 48), (58, 58, 68)], v))
    # Three cutter blades round a hub.
    for i in range(3):
        a0 = i * 2 * math.pi / 3 + 0.3
        for t in range(40):
            rr = 3 + t * 0.28
            a = a0 + t * 0.022
            for w in (-1, 0, 1):
                x = cx + math.cos(a) * rr - math.sin(a) * w * 0.9
                y = cy + math.sin(a) * rr + math.cos(a) * w * 0.9
                shade_k = 0.3 if w < 0 else (0.0 if w == 0 else -0.3)
                c.set(int(x), int(y), shade(STEEL[2], shade_k))
    c.shaded_disc(cx, cy, 4, STEEL, dither=False)
    c.ring(cx, cy, 4, 5, OUTLINE)
    c.set(31, 31, STEEL[0])
    # Hydraulic braces from three corners to the ring.
    for sx, sy in ((1, 1), (1, -1), (-1, 1)):
        for t in range(0, 6):
            x = int(cx + sx * (21 + t)) if sx > 0 else int(cx - (21 + t)) - 1
            y = int(cy + sy * (21 + t)) if sy > 0 else int(cy - (21 + t)) - 1
            c.rect(x - 2, y - 2, x + 2, y + 2, OUTLINE)
            c.rect(x - 1, y - 1, x + 1, y + 1, STEEL[1])
            c.set(x - 1, y - 1, STEEL[3])
            c.set(x + 1, y + 1, STEEL[0])
    c.ring(cx, cy, 27, 28, OUTLINE)


REFINERY_BASE = (54, 64, 78)
TANK = [(52, 60, 72), (82, 92, 108), (112, 124, 140), (146, 158, 172), (182, 192, 204)]
PIPE = (150, 120, 78)
CHEM = [(20, 70, 56), (38, 130, 92), (84, 196, 132), (170, 240, 190)]


@building("Refinery", 3, 3)
def refinery(c):
    base_plate(c, REFINERY_BASE)
    # Floor grating along the bottom (a walkway).
    c.inset(4, 80, 91, 91, shade(REFINERY_BASE, -0.25))
    for x in range(6, 90, 3):
        c.vline(x, 81, 90, shade(REFINERY_BASE, -0.5))
    # Pipes first, so tanks sit over their ends.
    pipe_h(c, 20, 74, 22, PIPE)
    pipe_h(c, 20, 74, 58, PIPE)
    pipe_v(c, 46, 22, 62, PIPE)
    for x in (34, 60):
        flange_h(c, x, 22, PIPE)
        flange_h(c, x, 58, PIPE)
    flange_v(c, 46, 40, PIPE)
    # Two storage tanks on the left, a still on the right.
    tank(c, 22, 24, 16, TANK)
    tank(c, 22, 60, 14, TANK)
    tank(c, 72, 40, 17, TANK)
    # The still's sight glass: glowing chemicals.
    c.disc(72, 40, 8, OUTLINE)
    c.shaded_disc(72, 40, 7, CHEM, light=(0.5, 0.6), dither=False, height=0.4)
    c.set(69, 37, CHEM[3])
    c.set(70, 37, CHEM[3])
    c.set(69, 38, CHEM[3])
    # Bolts round each tank's rim.
    for tx, ty, tr in ((22, 24, 16), (22, 60, 14), (72, 40, 17)):
        n = 10 if tr > 15 else 8
        for i in range(n):
            a = i * 2 * math.pi / n + 0.3
            c.set(int(tx + math.cos(a) * (tr - 0.8)), int(ty + math.sin(a) * (tr - 0.8)), TANK[4])
    # A pump on the outlet line, and a control console with status lights.
    pipe_v(c, 70, 57, 66, PIPE)
    c.plate(40, 64, 58, 76, (70, 78, 92), edge=1)
    c.grille(42, 66, 56, 74, (70, 78, 92), step=2)
    c.plate(64, 64, 86, 76, (44, 50, 60), edge=1)
    c.inset(66, 66, 84, 70, (24, 30, 34))
    for i, col in enumerate(((84, 196, 132), (84, 196, 132), (242, 163, 43), (40, 60, 52))):
        c.set(68 + i * 4, 68, col)
        c.set(69 + i * 4, 68, shade(col, -0.3))
    for x in (67, 72, 77, 82):
        c.rect(x, 73, x + 2, 74, AMBER if x == 67 else (110, 118, 130))
