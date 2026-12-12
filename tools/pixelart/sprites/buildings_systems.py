"""Ship systems (32 art px per cell): the ion thruster, on a gunmetal base,
with blue ion exhaust, and the docking port's lanes.
"""

from colors import OUTLINE
from kit import dither_pick, shade
from registry import building
from sprites.buildings_production import STEEL, base_plate

GUNMETAL = (52, 56, 64)
ION = [(16, 36, 90), (30, 80, 170), (70, 150, 240), (150, 210, 255), (230, 246, 255)]


# --- ship systems ------------------------------------------------------------

@building("IonThruster", 2, 3)
def ion_thruster(c):
    base_plate(c, GUNMETAL)
    # Fuel feed and coils up top.
    c.rect(10, 8, 53, 33, OUTLINE)
    c.plate(11, 9, 52, 32, (70, 78, 92), edge=1, outline=None)
    for x in range(14, 50, 4):
        c.rect(x, 12, x + 2, 29, (176, 110, 60))
        c.vline(x, 12, 29, (220, 160, 100))
        c.vline(x + 2, 12, 29, (120, 66, 36))
    c.rect(28, 34, 35, 44, OUTLINE)
    c.rect(29, 34, 34, 44, STEEL[2])
    # Two engine bells seen from the side, flaring toward the back (South),
    # with blue ion exhaust in their mouths.
    for cx in (18.5, 45.5):
        top, bottom = 44, 88
        # The combustion chamber the bell hangs from.
        c.rect(int(cx) - 6, 38, int(cx) + 7, 45, OUTLINE)
        c.plate(int(cx) - 5, 39, int(cx) + 6, 44, (110, 120, 136), edge=1, outline=None)
        for y in range(top, bottom + 1):
            t = (y - top) / (bottom - top)
            half = 4 + 9 * t ** 1.6
            x0, x1 = int(round(cx - half)), int(round(cx + half)) - 1
            c.set(x0 - 1, y, OUTLINE)
            c.set(x1 + 1, y, OUTLINE)
            for x in range(x0, x1 + 1):
                u = (x + 0.5 - (cx - half)) / (2 * half)  # 0 left .. 1 right
                v = 0.85 - 0.75 * u
                if (y - top) % 9 == 8:
                    v -= 0.25  # cooling bands
                c.set(x, y, dither_pick(STEEL, v, x, y))
        # The mouth, seen from slightly above, glowing.
        for y in range(bottom - 3, bottom + 3):
            for x in range(int(cx) - 14, int(cx) + 15):
                dx, dy = (x + 0.5 - cx) / 12.5, (y + 0.5 - bottom) / 2.6
                if dx * dx + dy * dy <= 1:
                    c.set(x, y, dither_pick(ION, 1 - (dx * dx + dy * dy), x, y))
        c.hline(int(cx) - 10, int(cx) + 10, bottom + 3, ION[1])


# The same thruster seen with its ship turned a quarter (the game never turns
# a sprite that isn't square): 3 cells wide, 2 high, the bells flaring West.
# Lit from the top left like every sprite, so it's drawn, not rotated.
@building("IonThrusterSideways", 3, 2)
def ion_thruster_sideways(c):
    base_plate(c, GUNMETAL)
    # Fuel feed and coils at the East end.
    c.rect(62, 10, 87, 53, OUTLINE)
    c.plate(63, 11, 86, 52, (70, 78, 92), edge=1, outline=None)
    for y in range(14, 50, 4):
        c.rect(66, y, 83, y + 2, (176, 110, 60))
        c.hline(66, 83, y, (220, 160, 100))
        c.hline(66, 83, y + 2, (120, 66, 36))
    c.rect(51, 28, 61, 35, OUTLINE)
    c.rect(51, 29, 61, 34, STEEL[2])
    for cy in (18.5, 45.5):
        top, bottom = 51, 7  # the bell's narrow end, and its mouth
        c.rect(50, int(cy) - 6, 57, int(cy) + 7, OUTLINE)
        c.plate(51, int(cy) - 5, 56, int(cy) + 6, (110, 120, 136), edge=1, outline=None)
        for x in range(bottom, top + 1):
            t = (top - x) / (top - bottom)
            half = 4 + 9 * t ** 1.6
            y0, y1 = int(round(cy - half)), int(round(cy + half)) - 1
            c.set(x, y0 - 1, OUTLINE)
            c.set(x, y1 + 1, OUTLINE)
            for y in range(y0, y1 + 1):
                u = (y + 0.5 - (cy - half)) / (2 * half)  # 0 top .. 1 bottom
                v = 0.85 - 0.75 * u
                if (top - x) % 9 == 8:
                    v -= 0.25  # cooling bands
                c.set(x, y, dither_pick(STEEL, v, x, y))
        # The mouth, glowing.
        for x in range(bottom - 3, bottom + 3):
            for y in range(int(cy) - 14, int(cy) + 15):
                dx, dy = (x + 0.5 - bottom) / 2.6, (y + 0.5 - cy) / 12.5
                if dx * dx + dy * dy <= 1:
                    c.set(x, y, dither_pick(ION, 1 - (dx * dx + dy * dy), x, y))
        c.vline(bottom - 3, int(cy) - 10, int(cy) + 10, ION[1])


DOCK_AMBER = (232, 176, 52)


# One lane of a docking port, facing North: the way its items go when open
# (out of the hull when closed). Clamp jaws along both sides, a hazard-striped
# lip on the North edge (where it meets the other ship), and a chevron down
# the middle.
@building("DockingPort")
def docking_port(c):
    base_plate(c, GUNMETAL)
    c.rect(1, 1, 30, 4, OUTLINE)
    c.hazard(2, 2, 29, 3, DOCK_AMBER, (26, 24, 22), period=4)
    for x0 in (2, 26):
        c.rect(x0, 6, x0 + 3, 29, OUTLINE)
        c.rect(x0 + 1, 7, x0 + 2, 28, STEEL[2])
    c.rect(7, 6, 24, 29, (36, 40, 48))
    for row in range(3):
        top = 9 + row * 7
        for i in range(5):
            c.set(15 - i, top + i, DOCK_AMBER)
            c.set(16 + i, top + i, DOCK_AMBER)
            c.set(15 - i, top + i + 1, shade_dark(DOCK_AMBER))
            c.set(16 + i, top + i + 1, shade_dark(DOCK_AMBER))


def shade_dark(col):
    return shade(col, -0.45)
