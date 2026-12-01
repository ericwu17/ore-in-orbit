"""Ship systems and weapons (32 art px per cell).

Weapons are turrets on a gunmetal base, barrels pointing North, told apart
by their barrels. Red is the weapons' accent; teal is shields and blue ions.
"""

import math

from colors import AMBER, OUTLINE
from kit import dither_pick, ramp, shade
from registry import building
from sprites.buildings_production import STEEL, base_plate, radial_glow

GUNMETAL = (52, 56, 64)
TURRET = [(40, 44, 52), (62, 68, 80), (88, 96, 110), (120, 130, 146), (160, 170, 184)]
LASER = [(110, 20, 20), (190, 40, 36), (240, 90, 70), (255, 170, 150), (255, 236, 226)]
ION = [(16, 36, 90), (30, 80, 170), (70, 150, 240), (150, 210, 255), (230, 246, 255)]
SHIELD = [(14, 60, 70), (30, 110, 124), (72, 168, 178), (140, 220, 226), (226, 252, 252)]


def turret_ring(c, cx, cy, r):
    """The fixed ring a turret turns on, with bolts, and the turret's round
    housing on it."""
    c.disc(cx, cy, r + 2, OUTLINE)
    c.disc(cx, cy, r + 1, shade(GUNMETAL, -0.35))
    n = max(8, int(r))
    for i in range(n):
        a = i * 2 * math.pi / n
        c.set(int(cx + math.cos(a) * (r + 0.4)), int(cy + math.sin(a) * (r + 0.4)), shade(GUNMETAL, 0.3))
    c.disc(cx, cy, r - 1, OUTLINE)
    c.shaded_disc(cx, cy, r - 2, TURRET, dither=False, height=0.5)


def barrel(c, x0, x1, y0, y1, col=None, tip=None):
    """A barrel running North from y1 up to y0, lit from the left."""
    col = col or TURRET
    c.rect(x0 - 1, y0 - 1, x1 + 1, y1, OUTLINE)
    w = x1 - x0
    for x in range(x0, x1 + 1):
        t = (x - x0) / max(1, w)
        c.vline(x, y0, y1, col[3] if t < 0.25 else col[2] if t < 0.6 else col[1])
    if tip:
        c.rect(x0, y0, x1, y0 + 1, tip)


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


@building("ShieldProjector", 2, 2)
def shield_projector(c):
    base_plate(c, GUNMETAL)
    cx = cy = 32.0
    # Four emitter pylons pointing at the dome.
    for a in (math.pi / 4, 3 * math.pi / 4, 5 * math.pi / 4, 7 * math.pi / 4):
        x, y = cx + math.cos(a) * 22, cy + math.sin(a) * 22
        c.disc(x, y, 5, OUTLINE)
        c.shaded_disc(x, y, 4, STEEL, dither=False)
        c.disc(x, y, 1.5, SHIELD[3])
    # The dome: a hex-patterned field over a steel collar.
    c.disc(cx, cy, 18, OUTLINE)
    c.shaded_disc(cx, cy, 17, STEEL, dither=False, height=0.4)
    c.disc(cx, cy, 14, OUTLINE)
    for y in range(64):
        for x in range(64):
            dx, dy = x + 0.5 - cx, y + 0.5 - cy
            d = math.hypot(dx, dy)
            if d > 13:
                continue
            v = 0.35 + 0.45 * (1 - d / 13) - 0.2 * (dx + dy) / 26
            col = dither_pick(SHIELD, v, x, y)
            # Hex lines.
            hx = (x + (y // 4) % 2 * 3) % 6
            if y % 4 == 0 or hx == 0:
                col = shade(col, 0.25)
            c.set(x, y, col)
    c.set(26, 25, SHIELD[4])
    c.set(27, 25, SHIELD[4])
    c.set(26, 26, SHIELD[4])


# --- 2x2 weapons -------------------------------------------------------------

@building("BurstLaser", 2, 2)
def burst_laser(c):
    base_plate(c, GUNMETAL)
    turret_ring(c, 32, 36, 16)
    barrel(c, 24, 28, 6, 30, tip=LASER[2])
    barrel(c, 36, 40, 6, 30, tip=LASER[2])
    c.disc(32, 36, 5, OUTLINE)
    radial_glow(c, 32, 36, 4, LASER)


@building("HeavyLaser", 2, 2)
def heavy_laser(c):
    base_plate(c, GUNMETAL)
    turret_ring(c, 32, 38, 17)
    barrel(c, 27, 37, 4, 30)
    # Cooling fins along the barrel, and a big lens.
    for y in range(9, 27, 4):
        c.rect(24, y, 40, y + 1, OUTLINE)
        c.hline(25, 39, y, TURRET[3])
    c.rect(28, 3, 36, 6, LASER[3])
    c.hline(28, 36, 3, LASER[4])
    c.rect(26, 40, 38, 48, OUTLINE)
    c.rect(27, 41, 37, 47, (30, 16, 16))
    radial_glow(c, 32, 44, 3.5, LASER)


@building("MissileLauncher", 2, 2)
def missile_launcher(c):
    base_plate(c, GUNMETAL)
    turret_ring(c, 32, 34, 18)
    # A box of six tubes, missile noses showing.
    c.rect(16, 14, 47, 49, OUTLINE)
    c.plate(17, 15, 46, 48, (78, 86, 74), edge=1, outline=None)
    for row in range(3):
        for col in range(2):
            x, y = 24 + col * 16, 21 + row * 11
            c.disc(x, y, 5, OUTLINE)
            c.disc(x, y, 4, (24, 26, 30))
            c.disc(x - 0.5, y - 0.5, 2.5, LASER[1])
            c.set(x - 2, y - 2, LASER[3])
    c.hazard(17, 15, 46, 16, AMBER, (26, 24, 22), period=4)


@building("IonBlaster", 2, 2)
def ion_blaster(c):
    base_plate(c, GUNMETAL)
    turret_ring(c, 32, 38, 16)
    barrel(c, 28, 36, 8, 30)
    # Accelerator coils round the stubby barrel.
    for y in (10, 16, 22):
        c.rect(24, y, 40, y + 3, OUTLINE)
        c.rect(25, y + 1, 39, y + 2, ION[2])
        c.hline(25, 39, y + 1, ION[3])
    c.disc(32, 7, 4.5, OUTLINE)
    radial_glow(c, 32, 7, 3.5, ION)
    c.disc(32, 38, 6, OUTLINE)
    radial_glow(c, 32, 38, 5, ION)


# --- 3x3 weapons -------------------------------------------------------------

@building("FlakCannon", 3, 3)
def flak_cannon(c):
    base_plate(c, GUNMETAL)
    turret_ring(c, 48, 56, 24)
    # A boxy mantlet with four barrels.
    c.rect(28, 36, 67, 70, OUTLINE)
    c.plate(29, 37, 66, 69, (84, 92, 106), edge=2, outline=None)
    for x in (32, 41, 50, 59):
        barrel(c, x, x + 4, 6, 36, tip=(30, 30, 34))
        c.rect(x - 1, 14, x + 5, 16, OUTLINE)
        c.hline(x, x + 4, 15, TURRET[3])
    c.hazard(30, 60, 65, 66, AMBER, (26, 24, 22), period=6)
    for x, y in ((32, 40), (61, 40)):
        c.rivet(x, y, (84, 92, 106))


BEAM = [(70, 10, 40), (150, 30, 90), (230, 70, 150), (255, 160, 210), (255, 240, 250)]


@building("BeamEmitter", 3, 3)
def beam_emitter(c):
    base_plate(c, GUNMETAL)
    turret_ring(c, 48, 54, 26)
    # Three focusing prongs reaching forward over a big crystal lens.
    for x0 in (30, 61):
        c.rect(x0, 10, x0 + 5, 48, OUTLINE)
        for x in range(x0 + 1, x0 + 5):
            c.vline(x, 11, 47, TURRET[3] if x == x0 + 1 else TURRET[2])
        c.rect(x0 - 1, 8, x0 + 6, 12, OUTLINE)
        c.rect(x0, 9, x0 + 5, 11, BEAM[2])
    c.rect(45, 4, 51, 40, OUTLINE)
    c.rect(46, 5, 50, 39, TURRET[2])
    c.vline(46, 5, 39, TURRET[3])
    c.rect(44, 2, 52, 7, OUTLINE)
    c.rect(45, 3, 51, 6, BEAM[3])
    c.disc(48, 54, 15, OUTLINE)
    c.shaded_disc(48, 54, 14, STEEL, dither=False, height=0.4)
    c.disc(48, 54, 10.5, OUTLINE)
    radial_glow(c, 48, 54, 10, BEAM)
    for i in range(6):
        a = i * math.pi / 3 + 0.5
        c.bolt(int(48 + math.cos(a) * 12.3), int(54 + math.sin(a) * 12.3), STEEL[2])
