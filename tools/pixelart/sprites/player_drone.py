"""The player: a little light-yellow quadcopter drone (32 art px square),
seen from above, level or tilted toward each of the eight ways it can fly.

Each sprite is rendered from one small 3D model: a rounded body with a teal
canopy, four arms on the diagonals, and a yellow-guarded rotor at the end of
each. Flying a way tips the drone toward it (that side dips and shrinks, the
far side rises and grows, and the body's far flank shows), lit from the top
left like every sprite, so a tilt toward the light brightens the top and a
tilt away darkens it.
"""

import math

from colors import OUTLINE, TEAL
from kit import mix, shade
from registry import player

SIZE = 32
TILT = math.radians(30)   # how far it tips when flying
FOCAL = 66.0              # perspective: art px from the eye to the drone
LIGHT = (-0.45, -0.55, 0.70)

YELLOW = (255, 234, 150)  # the light yellow shell
FLANK = (196, 160, 74)    # the shell's sides
ARM = (78, 82, 92)
HUB = (46, 48, 56)
BLADE = (214, 220, 228)
CANOPY = TEAL
GLINT = (210, 246, 250)

# Ways to fly: file name suffix -> unit step on screen (y down).
WAYS = {
    "Level": (0, 0),
    "North": (0, -1), "NorthEast": (1, -1), "East": (1, 0), "SouthEast": (1, 1),
    "South": (0, 1), "SouthWest": (-1, 1), "West": (-1, 0), "NorthWest": (-1, -1),
}


def _norm(v):
    n = math.sqrt(sum(a * a for a in v)) or 1.0
    return tuple(a / n for a in v)


def _rotation(dx, dy):
    """The tilt toward (dx, dy): a function turning local points (z up)."""
    if dx == 0 and dy == 0:
        return lambda p: p
    d = _norm((dx, dy, 0.0))
    k = (-d[1], d[0], 0.0)  # the axis: k x d points down, so that side dips
    c, s = math.cos(TILT), math.sin(TILT)

    def turn(p):
        kxp = (k[1] * p[2] - k[2] * p[1], k[2] * p[0] - k[0] * p[2], k[0] * p[1] - k[1] * p[0])
        kp = k[0] * p[0] + k[1] * p[1] + k[2] * p[2]
        return tuple(p[i] * c + kxp[i] * s + k[i] * kp * (1 - c) for i in range(3))
    return turn


def render(c, dx, dy):
    turn = _rotation(dx, dy)
    light = _norm(LIGHT)
    top_n = turn((0.0, 0.0, 1.0))
    # How lit the top is, 0..1 (0.5 level).
    top_lit = 0.5 + 1.7 * (sum(a * b for a, b in zip(top_n, light)) - light[2])

    zbuf = {}
    color = {}

    def splat(local, col, bias=0.0):
        x, y, z = turn(local)
        k = FOCAL / (FOCAL - z)
        px = int(math.floor(SIZE / 2 + x * k))
        py = int(math.floor(SIZE / 2 + y * k))
        if not (0 <= px < SIZE and 0 <= py < SIZE):
            return
        if z + bias >= zbuf.get((px, py), -1e9):
            zbuf[(px, py)] = z + bias
            color[(px, py)] = col

    def fill(x0, x1, y0, y1, z, inside, paint, step=0.12, bias=0.0):
        y = y0
        while y <= y1:
            x = x0
            while x <= x1:
                if inside(x, y):
                    splat((x, y, z), paint(x, y), bias)
                x += step
            y += step

    # The body: a rounded square, its flanks in slices, then the lit top.
    B, R = 5.0, 2.2

    def in_body(x, y, grow=0.0):
        ax, ay = abs(x) - (B - R), abs(y) - (B - R)
        return math.hypot(max(ax, 0.0), max(ay, 0.0)) + min(max(ax, ay), 0.0) <= R + grow

    # Arms on the diagonals, out to the rotors, under the body's top.
    A = 8.6
    for sx in (-1, 1):
        for sy in (-1, 1):
            def in_arm(x, y, sx=sx, sy=sy):
                t = (x * sx + y * sy) / 2.0  # along the arm (per axis)
                off = abs(x * sx - y * sy) / math.sqrt(2.0)
                return 0.0 <= t <= A and off <= 1.3
            fill(-A - 2, A + 2, -A - 2, A + 2, 1.2, in_arm,
                 lambda x, y, sx=sx, sy=sy: shade(ARM, 0.25) if (x * sx - y * sy) * (sx - sy) < 0 else ARM)

    z = 0.0
    while z < 3.0:
        fill(-B, B, -B, B, z, in_body, lambda x, y: shade(FLANK, -0.25 if x + y > 0 else 0.0))
        z += 0.35

    def top_color(x, y):
        v = top_lit
        if not in_body(x, y, -1.0):
            v += 0.22 if x + y < 0 else -0.25  # bevel: lit edge top left
        if abs(x - y) < 0.5 and abs(x) > 2.8:
            v -= 0.18  # panel seam
        if v >= 0.5:
            return shade(YELLOW, min(0.55, (v - 0.5) * 0.7))
        return mix(YELLOW, FLANK, min(1.0, (0.5 - v) * 1.6))
    fill(-B, B, -B, B, 3.0, in_body, top_color)

    # The canopy: a teal dome, lit from the top left.
    def canopy(x, y):
        r = 2.6
        h = math.sqrt(max(0.0, 1.0 - (x * x + y * y) / (r * r)))
        n = turn(_norm((x / r, y / r, h + 0.2)))
        lit = sum(a * b for a, b in zip(n, light))
        if lit > 0.93:
            return GLINT
        return shade(CANOPY, max(-0.5, min(0.35, (lit - 0.65) * 1.4)))
    fill(-2.6, 2.6, -2.6, 2.6, 4.2, lambda x, y: x * x + y * y <= 6.76, canopy)

    # The rotors: a blurred disc of blades inside a yellow guard ring, and
    # the motor's hub on top.
    RR = 4.0
    for sx in (-1, 1):
        for sy in (-1, 1):
            cx, cy = sx * A, sy * A

            def in_rotor(x, y, cx=cx, cy=cy):
                return (x - cx) ** 2 + (y - cy) ** 2 <= RR * RR

            def rotor_color(x, y, cx=cx, cy=cy, sx=sx, sy=sy):
                rx, ry = x - cx, y - cy
                r = math.hypot(rx, ry)
                if r > RR - 0.9:
                    lit = top_lit + (0.2 if rx + ry < 0 else -0.2)
                    return shade(YELLOW, -0.05) if lit >= 0.5 else mix(YELLOW, FLANK, 0.6)
                if r <= 1.3:
                    return shade(YELLOW, -0.15)
                # Two blades caught mid-spin, over the blur.
                ang = math.atan2(ry, rx) + (0.7 if sx * sy > 0 else -0.7)
                if abs(math.sin(ang)) < 0.2 and r > 2.2:
                    return BLADE
                return mix(HUB, BLADE, 0.12)
            fill(cx - RR, cx + RR, cy - RR, cy + RR, 2.4, in_rotor, rotor_color, bias=0.6)

    for (x, y), col in color.items():
        c.set(x, y, col)
    c.outline(OUTLINE)


def _register(name, way):
    @player("Drone" + name)
    def draw(c, way=way):
        render(c, *way)
    return draw


for _name, _way in WAYS.items():
    _register(_name, _way)
