"""Collectors and machines (32 art px per cell)."""

import math

from colors import AMBER, AMBER_DARK, OUTLINE
from kit import band_pick, ramp, shade
from registry import building
from shapes import flange_h, flange_v, pipe_h, pipe_v, tank

HOUSING = (60, 66, 76)        # dark gunmetal base plates
INDUSTRIAL = (204, 152, 54)   # collector yellow
STEEL = [(60, 66, 78), (98, 106, 120), (140, 150, 164), (184, 194, 206), (222, 228, 236)]


def base_plate(c, base=HOUSING, rivet_inset=3):
    """The footprint's own plate: bevelled, outlined, riveted at the corners."""
    c.plate(0, 0, c.w - 1, c.h - 1, base, edge=2)
    c.speckle(3, 3, c.w - 4, c.h - 4, [shade(base, -0.05), shade(base, 0.04)], 0.12, seed=c.w * 7 + c.h)
    for x, y in ((rivet_inset, rivet_inset), (c.w - rivet_inset - 2, rivet_inset),
                 (rivet_inset, c.h - rivet_inset - 2), (c.w - rivet_inset - 2, c.h - rivet_inset - 2)):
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
    for sx, sy in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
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


# --- batch 2 -----------------------------------------------------------------

def radial_glow(c, cx, cy, r, colors):
    """A disc glowing brightest in the middle, banded into colors (dark to
    light), dithered between bands."""
    from kit import dither_pick
    for y in range(int(cy - r) - 1, int(cy + r) + 2):
        for x in range(int(cx - r) - 1, int(cx + r) + 2):
            d = math.hypot(x + 0.5 - cx, y + 0.5 - cy) / r
            if d <= 1.0:
                c.set(x, y, dither_pick(colors, 1.0 - d, x, y))


SOLAR_CELL = (38, 64, 112)
HOT = [(120, 30, 16), (200, 70, 24), (250, 140, 40), (255, 210, 110), (255, 246, 210)]


def solar_panel(c, x0, y0, x1, y1):
    c.rect(x0 - 1, y0 - 1, x1 + 1, y1 + 1, OUTLINE)
    c.rect(x0, y0, x1, y1, SOLAR_CELL)
    for x in range(x0, x1 + 1, 4):
        c.vline(x, y0, y1, shade(SOLAR_CELL, -0.4))
    for y in range(y0, y1 + 1, 4):
        c.hline(x0, x1, y, shade(SOLAR_CELL, -0.4))
    # A glint across the glass, top left to bottom right.
    for i in range(0, min(x1 - x0, y1 - y0)):
        if (i // 2) % 3 == 0:
            c.set(x0 + 1 + i, y0 + 1 + i // 2, shade(SOLAR_CELL, 0.45))
    c.hline(x0, x1, y0, shade(SOLAR_CELL, 0.25))


@building("SolarFurnace", 2, 2)
def solar_furnace(c):
    base_plate(c)
    # Four mirror panels focus sunlight on the crucible.
    solar_panel(c, 6, 6, 25, 25)
    solar_panel(c, 38, 6, 57, 25)
    solar_panel(c, 6, 38, 25, 57)
    solar_panel(c, 38, 38, 57, 57)
    # Struts from the panels to the crucible.
    for x0, y0 in ((25, 25), (38, 25), (25, 38), (38, 38)):
        c.rect(x0 - 1, y0 - 1, x0 + 1, y0 + 1, (120, 130, 142))
    # The crucible: a steel ring round molten metal.
    c.disc(32, 32, 13, OUTLINE)
    c.shaded_disc(32, 32, 12, STEEL, dither=False, height=0.5)
    c.disc(32, 32, 8.5, OUTLINE)
    radial_glow(c, 32, 32, 8, HOT)
    for i in range(8):
        a = i * math.pi / 4 + 0.39
        c.bolt(int(32 + math.cos(a) * 10.4), int(32 + math.sin(a) * 10.4), STEEL[2])


COIL = [(90, 44, 24), (150, 80, 40), (200, 120, 60), (236, 170, 100)]
BEAM = [(46, 24, 70), (96, 52, 140), (156, 100, 220), (210, 170, 255), (246, 232, 255)]


@building("TractorArray", 3, 3)
def tractor_array(c):
    base_plate(c)
    cx = cy = 48.0
    # A slewing ring the booms turn on, hazard-striped.
    for y in range(96):
        for x in range(96):
            r = math.hypot(x + 0.5 - cx, y + 0.5 - cy)
            if 37 <= r < 40:
                c.set(x, y, AMBER if (int((math.atan2(y + 0.5 - cy, x + 0.5 - cx) + math.pi) * 38.5 / 4) % 2) else (26, 24, 22))
            elif 36 <= r < 37 or 40 <= r < 41:
                c.set(x, y, OUTLINE)
    # Capacitor banks in three corners (the top right stays clear).
    for x0, y0 in ((6, 6), (6, 74), (74, 74)):
        c.rect(x0, y0, x0 + 15, y0 + 15, OUTLINE)
        for i in range(3):
            c.plate(x0 + 1 + i * 5, y0 + 1, x0 + 4 + i * 5, y0 + 14, (70, 80, 96), edge=1, outline=None)
            c.set(x0 + 2 + i * 5, y0 + 3, BEAM[3])
    # Three emitter arms, each a copper coil on a steel boom, round the lens.
    for k in range(3):
        a = -math.pi / 2 + k * 2 * math.pi / 3
        dx, dy = math.cos(a), math.sin(a)
        for t in range(16, 42):
            for w in range(-4, 5):
                x = int(cx + dx * t - dy * w)
                y = int(cy + dy * t + dx * w)
                if abs(w) == 4:
                    c.set(x, y, OUTLINE)
                elif t % 3 == 0:
                    c.set(x, y, COIL[0])
                else:
                    c.set(x, y, COIL[1 + (1 if w < 0 else 0) + (1 if w < -2 else 0)])
        # The emitter head at the end of the boom.
        hx, hy = cx + dx * 42, cy + dy * 42
        c.disc(hx, hy, 5.5, OUTLINE)
        c.shaded_disc(hx, hy, 4.5, STEEL, dither=False)
        c.disc(hx, hy, 2, BEAM[3])
    # The lens: a steel collar round a violet tractor field.
    c.disc(cx, cy, 19, OUTLINE)
    c.shaded_disc(cx, cy, 18, STEEL, dither=False, height=0.45)
    for i in range(12):
        a = i * math.pi / 6
        c.bolt(int(cx + math.cos(a) * 16), int(cy + math.sin(a) * 16), STEEL[2])
    c.disc(cx, cy, 13.5, OUTLINE)
    radial_glow(c, cx, cy, 13, BEAM)
    for r in (5, 9):
        c.ring(cx, cy, r - 0.5, r + 0.3, BEAM[1])


FAB_BASE = (58, 70, 86)
FAB_TRIM = {1: (120, 128, 140), 2: (91, 140, 190), 3: (72, 190, 200)}


def robot_arm(c, bx, by, angles, base_col):
    """A top-down robot arm: a turret at (bx, by), two links, a gripper."""
    c.disc(bx, by, 6, OUTLINE)
    c.shaded_disc(bx, by, 5, ramp(base_col), dither=False)
    x, y = bx, by
    for length, a in zip((16, 12), angles):
        nx, ny = x + math.cos(a) * length, y + math.sin(a) * length
        steps = int(length * 2)
        for s in range(steps + 1):
            px = x + (nx - x) * s / steps
            py = y + (ny - y) * s / steps
            c.rect(int(px) - 2, int(py) - 2, int(px) + 2, int(py) + 2, OUTLINE)
        for s in range(steps + 1):
            px = x + (nx - x) * s / steps
            py = y + (ny - y) * s / steps
            c.rect(int(px) - 1, int(py) - 1, int(px) + 1, int(py) + 1, AMBER)
            c.set(int(px) - 1, int(py) - 1, shade(AMBER, 0.35))
        c.disc(nx, ny, 3, OUTLINE)
        c.disc(nx, ny, 2, (150, 158, 170))
        x, y = nx, ny
    # Gripper jaws.
    a = angles[-1]
    for side in (-1, 1):
        jx = x + math.cos(a) * 3 - math.sin(a) * side * 3
        jy = y + math.sin(a) * 3 + math.cos(a) * side * 3
        c.rect(int(jx) - 1, int(jy) - 1, int(jx) + 1, int(jy) + 1, (190, 198, 208))


def fabricator(c, tier):
    trim = FAB_TRIM[tier]
    base_plate(c, FAB_BASE)
    # The work bed, with a part being made on it.
    c.inset(14, 14, 71, 71, (34, 40, 50), outline=OUTLINE)
    for x in range(18, 70, 6):
        c.vline(x, 16, 69, (42, 50, 62))
    for y in range(18, 70, 6):
        c.hline(16, 69, y, (42, 50, 62))
    c.rect(36, 36, 51, 51, OUTLINE)
    c.plate(37, 37, 50, 50, (150, 160, 174), edge=1, outline=None)
    c.rect(41, 41, 46, 46, shade((150, 160, 174), -0.4))
    # An in-feed roller conveyor down the right side.
    c.rect(76, 8, 88, 87, OUTLINE)
    for y in range(9, 87, 3):
        c.hline(77, 87, y, (110, 118, 130))
        c.hline(77, 87, y + 1, (70, 76, 88))
        c.hline(77, 87, y + 2, (40, 44, 52))
    # Arms: one more per tier above the first.
    robot_arm(c, 20, 76, (-1.0, -0.2), trim)
    if tier >= 2:
        robot_arm(c, 66, 20, (2.1, 2.8), trim)
    if tier >= 3:
        robot_arm(c, 20, 20, (0.6, 1.3), trim)
    # Tier stripes, bottom middle.
    c.rect(34, 78, 62, 88, OUTLINE)
    c.rect(35, 79, 61, 87, (30, 34, 40))
    for i in range(tier):
        c.rect(38 + i * 8, 81, 42 + i * 8, 85, AMBER)
        c.hline(38 + i * 8, 42 + i * 8, 81, shade(AMBER, 0.35))
    # Trim lights along the top edge.
    for x in range(30, 66, 6):
        c.rect(x, 5, x + 2, 6, trim if tier > 1 else (90, 96, 108))


@building("FabricatorMk1", 3, 3)
def fabricator_mk1(c):
    fabricator(c, 1)


@building("FabricatorMk2", 3, 3)
def fabricator_mk2(c):
    fabricator(c, 2)


@building("FabricatorMk3", 3, 3)
def fabricator_mk3(c):
    fabricator(c, 3)


BRIDGE_BASE = (54, 60, 70)
GLASS = [(10, 30, 44), (18, 56, 76), (32, 96, 120), (70, 150, 170), (150, 214, 226)]


@building("Bridge", 6, 6)
def bridge(c):
    n = 192
    c.plate(0, 0, n - 1, n - 1, BRIDGE_BASE, edge=2)
    # Panel seams, one plate per cell.
    for t in range(32, n, 32):
        c.hline(3, n - 4, t, shade(BRIDGE_BASE, -0.22))
        c.hline(3, n - 4, t + 1, shade(BRIDGE_BASE, 0.08))
        c.vline(t, 3, n - 4, shade(BRIDGE_BASE, -0.22))
        c.vline(t + 1, 3, n - 4, shade(BRIDGE_BASE, 0.08))
    # Hazard bands, top and bottom.
    for y0 in (4, n - 15):
        c.rect(3, y0 - 1, n - 4, y0 + 11, OUTLINE)
        c.hazard(4, y0, n - 5, y0 + 10, AMBER, (26, 24, 22), period=10)
    # An amber trim ring round the deck.
    c.frame(20, 22, n - 21, n - 23, OUTLINE)
    c.frame(21, 23, n - 22, n - 24, AMBER_DARK)
    c.frame(22, 24, n - 23, n - 25, OUTLINE)
    cx = cy = 96.0
    # Consoles in a ring round the dome, with lit screens.
    for i in range(12):
        a = i * math.pi / 6 + math.pi / 12
        x, y = cx + math.cos(a) * 58, cy + math.sin(a) * 58
        c.rect(int(x) - 7, int(y) - 7, int(x) + 7, int(y) + 7, OUTLINE)
        c.plate(int(x) - 6, int(y) - 6, int(x) + 6, int(y) + 6, (70, 78, 92), edge=1, outline=None)
        c.rect(int(x) - 4, int(y) - 4, int(x) + 4, int(y) + 1, (16, 40, 46))
        c.hline(int(x) - 3, int(x) + 2, int(y) - 2, (90, 200, 190))
        c.hline(int(x) - 3, int(x), int(y), (242, 163, 43) if i % 3 == 0 else (90, 200, 190))
    # The command dome: a steel collar, then glass.
    c.disc(cx, cy, 47, OUTLINE)
    c.shaded_disc(cx, cy, 46, STEEL, dither=False, height=0.4)
    for i in range(16):
        a = i * math.pi / 8
        c.bolt(int(cx + math.cos(a) * 43), int(cy + math.sin(a) * 43), STEEL[2])
    c.disc(cx, cy, 39, OUTLINE)
    c.shaded_disc(cx, cy, 38, GLASS, dither=True, height=0.8)
    # Glazing bars, and a curved glint on the glass.
    for k in range(4):
        a = k * math.pi / 4
        for r in range(-37, 38):
            x, y = int(cx + math.cos(a) * r), int(cy + math.sin(a) * r)
            c.set(x, y, shade(GLASS[0], -0.3))
    c.ring(cx, cy, 18, 19, shade(GLASS[0], -0.3))
    for t in range(40):
        a = math.pi * 1.05 + t * 0.012
        for r in (30, 31):
            c.set(int(cx + math.cos(a) * r), int(cy + math.sin(a) * r), GLASS[4])
    # Sensor dishes in the four corners of the deck.
    for x, y in ((40, 44), (n - 41, 44), (40, n - 45), (n - 41, n - 45)):
        c.disc(x, y, 10, OUTLINE)
        c.shaded_disc(x, y, 9, STEEL, dither=False, height=0.35)
        c.disc(x, y, 3, OUTLINE)
        c.disc(x, y, 2, (255, 90, 60))
