"""Ship systems (32 art px per cell): the ion thruster, on a gunmetal base,
with blue ion exhaust.
"""

from colors import OUTLINE
from kit import dither_pick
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
