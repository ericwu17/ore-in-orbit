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

# The ion thruster, its bells flaring toward the stern: down (South) as its
# ship is drawn, or up on a ship seen half turned (IonThrusterUpsideDown).
# Lit from the top left either way, so the upside-down one is drawn, not
# flipped.
def ion_thruster_drawn(c, bells_south):
    H = 96

    def Y(y):
        return y if bells_south else H - 1 - y

    def rect(x0, y0, x1, y1, col):
        c.rect(x0, min(Y(y0), Y(y1)), x1, max(Y(y0), Y(y1)), col)

    def plate(x0, y0, x1, y1, base):
        c.plate(x0, min(Y(y0), Y(y1)), x1, max(Y(y0), Y(y1)), base, edge=1, outline=None)

    base_plate(c, GUNMETAL)
    # Fuel feed and coils at the bow end.
    rect(10, 8, 53, 33, OUTLINE)
    plate(11, 9, 52, 32, (70, 78, 92))
    for x in range(14, 50, 4):
        rect(x, 12, x + 2, 29, (176, 110, 60))
        c.vline(x, min(Y(12), Y(29)), max(Y(12), Y(29)), (220, 160, 100))
        c.vline(x + 2, min(Y(12), Y(29)), max(Y(12), Y(29)), (120, 66, 36))
    rect(28, 34, 35, 44, OUTLINE)
    rect(29, 34, 34, 44, STEEL[2])
    # Two engine bells seen from the side, flaring toward the stern, with
    # blue ion exhaust in their mouths.
    for cx in (18.5, 45.5):
        top, bottom = 44, 88
        # The combustion chamber the bell hangs from.
        rect(int(cx) - 6, 38, int(cx) + 7, 45, OUTLINE)
        plate(int(cx) - 5, 39, int(cx) + 6, 44, (110, 120, 136))
        for y in range(top, bottom + 1):
            t = (y - top) / (bottom - top)
            half = 4 + 9 * t ** 1.6
            x0, x1 = int(round(cx - half)), int(round(cx + half)) - 1
            c.set(x0 - 1, Y(y), OUTLINE)
            c.set(x1 + 1, Y(y), OUTLINE)
            for x in range(x0, x1 + 1):
                u = (x + 0.5 - (cx - half)) / (2 * half)  # 0 left .. 1 right
                v = 0.85 - 0.75 * u
                if (y - top) % 9 == 8:
                    v -= 0.25  # cooling bands
                c.set(x, Y(y), dither_pick(STEEL, v, x, Y(y)))
        # The mouth, glowing.
        for y in range(bottom - 3, bottom + 3):
            for x in range(int(cx) - 14, int(cx) + 15):
                dx, dy = (x + 0.5 - cx) / 12.5, (y + 0.5 - bottom) / 2.6
                if dx * dx + dy * dy <= 1:
                    c.set(x, Y(y), dither_pick(ION, 1 - (dx * dx + dy * dy), x, Y(y)))
        c.hline(int(cx) - 10, int(cx) + 10, Y(bottom + 3), ION[1])


@building("IonThruster", 2, 3)
def ion_thruster(c):
    ion_thruster_drawn(c, bells_south=True)


@building("IonThrusterUpsideDown", 2, 3)
def ion_thruster_upside_down(c):
    ion_thruster_drawn(c, bells_south=False)


# The same thruster seen with its ship turned a quarter (the game never turns
# a sprite that isn't square): 3 cells wide, 2 high, its bells flaring toward
# the stern. Lit from the top left like every sprite, so it's drawn, not
# rotated or mirrored. Sideways: the bow points East, the bells flare West;
# SidewaysWest: the bow points West, the bells flare East.
def ion_thruster_sideways(c, bells_west):
    # x as drawn for bells flaring West; mirrored about the middle otherwise.
    W = 96

    def X(x):
        return x if bells_west else W - 1 - x

    def rect(x0, y0, x1, y1, col):
        c.rect(min(X(x0), X(x1)), y0, max(X(x0), X(x1)), y1, col)

    base_plate(c, GUNMETAL)
    # Fuel feed and coils at the bow end.
    rect(62, 10, 87, 53, OUTLINE)
    c.plate(min(X(63), X(86)), 11, max(X(63), X(86)), 52, (70, 78, 92), edge=1, outline=None)
    for y in range(14, 50, 4):
        rect(66, y, 83, y + 2, (176, 110, 60))
        c.hline(min(X(66), X(83)), max(X(66), X(83)), y, (220, 160, 100))
        c.hline(min(X(66), X(83)), max(X(66), X(83)), y + 2, (120, 66, 36))
    rect(51, 28, 61, 35, OUTLINE)
    rect(51, 29, 61, 34, STEEL[2])
    for cy in (18.5, 45.5):
        top, bottom = 51, 7  # the bell's narrow end, and its mouth
        rect(50, int(cy) - 6, 57, int(cy) + 7, OUTLINE)
        c.plate(min(X(51), X(56)), int(cy) - 5, max(X(51), X(56)), int(cy) + 6, (110, 120, 136), edge=1,
                outline=None)
        for x in range(bottom, top + 1):
            t = (top - x) / (top - bottom)
            half = 4 + 9 * t ** 1.6
            y0, y1 = int(round(cy - half)), int(round(cy + half)) - 1
            c.set(X(x), y0 - 1, OUTLINE)
            c.set(X(x), y1 + 1, OUTLINE)
            for y in range(y0, y1 + 1):
                u = (y + 0.5 - (cy - half)) / (2 * half)  # 0 top .. 1 bottom: lit from above
                v = 0.85 - 0.75 * u
                if (top - x) % 9 == 8:
                    v -= 0.25  # cooling bands
                c.set(X(x), y, dither_pick(STEEL, v, X(x), y))
        # The mouth, glowing.
        for x in range(bottom - 3, bottom + 3):
            for y in range(int(cy) - 14, int(cy) + 15):
                dx, dy = (x + 0.5 - bottom) / 2.6, (y + 0.5 - cy) / 12.5
                if dx * dx + dy * dy <= 1:
                    c.set(X(x), y, dither_pick(ION, 1 - (dx * dx + dy * dy), X(x), y))
        c.vline(X(bottom - 3), int(cy) - 10, int(cy) + 10, ION[1])


@building("IonThrusterSideways", 3, 2)
def ion_thruster_sideways_east(c):
    ion_thruster_sideways(c, bells_west=True)


@building("IonThrusterSidewaysWest", 3, 2)
def ion_thruster_sideways_west(c):
    ion_thruster_sideways(c, bells_west=False)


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
