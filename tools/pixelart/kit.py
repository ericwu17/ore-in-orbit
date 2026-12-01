"""Shared drawing parts for the pixel art sprites.

Every sprite is drawn at art resolution on a Canvas (32 px per building
cell, 16 px per item), and build.py scales it up with nearest neighbor
(2x for buildings, 4x for items) into assets/sprites/.

Conventions (see STYLE.md):
- Buildings are seen straight down; items in a slight three-quarter view.
- Light comes from the top left, like the UI's bevels. Belts and other
  buildings that rotate keep their lighting even from left to right.
- Coordinates are art pixels, (0, 0) at the top left; rectangles include
  both corners.
"""

import math
import random

from PIL import Image

from colors import OUTLINE

Color = tuple  # (r, g, b) or (r, g, b, a)


def rgba(c):
    return c if len(c) == 4 else (c[0], c[1], c[2], 255)


def mix(a, b, t):
    """a blended toward b by t (0..1)."""
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def shade(c, k):
    """Darker (k < 0, down to -1 = black) or lighter (k > 0, up to 1 = white),
    with a slight hue shift: shadows go cool, highlights go warm."""
    if k < 0:
        return mix(c, (8, 10, 22), -k)
    return mix(c, (255, 246, 222), k)


def ramp(base, steps=(-0.55, -0.28, 0.0, 0.25, 0.5)):
    """A dark-to-light list of shades of base."""
    return [shade(base, k) for k in steps]


# 4x4 Bayer matrix, for ordered dithering.
_BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def dither_pick(colors, value, x, y):
    """Picks from colors (dark to light) for value in 0..1, dithering between
    neighboring steps."""
    value = min(max(value, 0.0), 1.0) * (len(colors) - 1)
    lo = int(math.floor(value))
    frac = value - lo
    if lo >= len(colors) - 1:
        return colors[-1]
    threshold = (_BAYER[y % 4][x % 4] + 0.5) / 16.0
    return colors[lo + 1] if frac > threshold else colors[lo]


def band_pick(colors, value):
    """Picks from colors (dark to light) for value in 0..1, no dithering."""
    value = min(max(value, 0.0), 1.0)
    return colors[min(len(colors) - 1, int(value * len(colors)))]


class Canvas:
    def __init__(self, w, h):
        self.w = w
        self.h = h
        self.img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        self.px = self.img.load()

    # --- single pixels -------------------------------------------------

    def inside(self, x, y):
        return 0 <= x < self.w and 0 <= y < self.h

    def set(self, x, y, c):
        if self.inside(x, y):
            self.px[x, y] = rgba(c)

    def get(self, x, y):
        return self.px[x, y] if self.inside(x, y) else (0, 0, 0, 0)

    def opaque(self, x, y):
        return self.get(x, y)[3] > 0

    def clear(self, x, y):
        if self.inside(x, y):
            self.px[x, y] = (0, 0, 0, 0)

    # --- shapes ----------------------------------------------------------

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, c)

    def frame(self, x0, y0, x1, y1, c):
        self.hline(x0, x1, y0, c)
        self.hline(x0, x1, y1, c)
        self.vline(x0, y0, y1, c)
        self.vline(x1, y0, y1, c)

    def hline(self, x0, x1, y, c):
        for x in range(min(x0, x1), max(x0, x1) + 1):
            self.set(x, y, c)

    def vline(self, x, y0, y1, c):
        for y in range(min(y0, y1), max(y0, y1) + 1):
            self.set(x, y, c)

    def line(self, x0, y0, x1, y1, c):
        """A one pixel line (Bresenham)."""
        dx, dy = abs(x1 - x0), -abs(y1 - y0)
        sx, sy = (1 if x0 < x1 else -1), (1 if y0 < y1 else -1)
        err = dx + dy
        while True:
            self.set(x0, y0, c)
            if x0 == x1 and y0 == y1:
                return
            e2 = 2 * err
            if e2 >= dy:
                err += dy
                x0 += sx
            if e2 <= dx:
                err += dx
                y0 += sy

    def disc(self, cx, cy, r, c):
        """A filled circle about (cx, cy), which may be on a pixel corner
        (x.0) or a pixel center (x.5)."""
        for y in range(int(cy - r) - 1, int(cy + r) + 2):
            for x in range(int(cx - r) - 1, int(cx + r) + 2):
                if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= r * r:
                    self.set(x, y, c)

    def ring(self, cx, cy, r0, r1, c):
        for y in range(int(cy - r1) - 1, int(cy + r1) + 2):
            for x in range(int(cx - r1) - 1, int(cx + r1) + 2):
                d = (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2
                if r0 * r0 <= d <= r1 * r1:
                    self.set(x, y, c)

    def shaded_disc(self, cx, cy, r, colors, light=(-0.6, -0.7), dither=True, height=1.0):
        """A dome (or ball) lit from the top left, picked from colors (dark to
        light). height flattens it (0.3: a shallow cap)."""
        lx, ly = light
        lz = math.sqrt(max(0.0, 1.0 - lx * lx - ly * ly))
        for y in range(int(cy - r) - 1, int(cy + r) + 2):
            for x in range(int(cx - r) - 1, int(cx + r) + 2):
                nx = (x + 0.5 - cx) / r
                ny = (y + 0.5 - cy) / r
                d = nx * nx + ny * ny
                if d > 1.0:
                    continue
                nz = math.sqrt(1.0 - d) * height
                n = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                lit = (nx * lx + ny * ly + nz * lz) / n
                v = 0.5 + 0.5 * lit
                self.set(x, y, dither_pick(colors, v, x, y) if dither else band_pick(colors, v))

    def plate(self, x0, y0, x1, y1, base, edge=1, outline=OUTLINE, bevel=0.22):
        """A flat plate lit along its top and left edges, shaded along its
        bottom and right, outlined dark."""
        self.rect(x0, y0, x1, y1, base)
        hi, lo = shade(base, bevel), shade(base, -bevel * 1.4)
        for i in range(edge):
            self.hline(x0 + i, x1 - i, y0 + i, hi)
            self.vline(x0 + i, y0 + i, y1 - i, hi)
            self.hline(x0 + i, x1 - i, y1 - i, lo)
            self.vline(x1 - i, y0 + i, y1 - i, lo)
        if outline:
            self.frame(x0, y0, x1, y1, outline)

    def inset(self, x0, y0, x1, y1, base, outline=None):
        """A recess: shaded along its top and left, lit along its bottom and
        right (the opposite of a plate)."""
        self.rect(x0, y0, x1, y1, base)
        self.hline(x0, x1, y0, shade(base, -0.35))
        self.vline(x0, y0, y1, shade(base, -0.35))
        self.hline(x0 + 1, x1, y1, shade(base, 0.16))
        self.vline(x1, y0 + 1, y1, shade(base, 0.16))
        if outline:
            self.frame(x0 - 1, y0 - 1, x1 + 1, y1 + 1, outline)

    def rivet(self, x, y, base):
        """A 2x2 rivet: a glint at its top left, shadow at its bottom right."""
        self.set(x, y, shade(base, 0.45))
        self.set(x + 1, y, shade(base, 0.05))
        self.set(x, y + 1, shade(base, 0.05))
        self.set(x + 1, y + 1, shade(base, -0.5))

    def bolt(self, x, y, base):
        """A one pixel bolt with a shadow below and to the right."""
        self.set(x, y, shade(base, 0.4))
        self.set(x + 1, y + 1, shade(base, -0.35))

    def hazard(self, x0, y0, x1, y1, a, b, period=4, slope=1):
        """Diagonal stripes of a and b over the box."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, a if ((x + slope * y) // (period // 2)) % 2 == 0 else b)

    def grille(self, x0, y0, x1, y1, base, step=2, vertical=False):
        """Vent slots: dark lines every `step` pixels with a lit edge."""
        self.rect(x0, y0, x1, y1, shade(base, -0.15))
        if vertical:
            for x in range(x0, x1 + 1, step):
                self.vline(x, y0, y1, shade(base, -0.6))
                if x + 1 <= x1:
                    self.vline(x + 1, y0, y1, shade(base, 0.1))
        else:
            for y in range(y0, y1 + 1, step):
                self.hline(x0, x1, y, shade(base, -0.6))
                if y + 1 <= y1:
                    self.hline(x0, x1, y + 1, shade(base, 0.1))

    def speckle(self, x0, y0, x1, y1, colors, chance, seed, only_on=None):
        """Scatters random pixels from colors over the box (deterministic for
        a seed), optionally only over pixels that are only_on."""
        rng = random.Random(seed)
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if rng.random() < chance:
                    if only_on is None or self.get(x, y)[:3] == tuple(only_on[:3]):
                        self.set(x, y, rng.choice(colors))

    # --- whole-canvas passes ----------------------------------------------

    def outline(self, c=OUTLINE, diagonal=False):
        """Paints c on every transparent pixel next to an opaque one."""
        marks = []
        for y in range(self.h):
            for x in range(self.w):
                if self.opaque(x, y):
                    continue
                n = [(1, 0), (-1, 0), (0, 1), (0, -1)]
                if diagonal:
                    n += [(1, 1), (-1, -1), (1, -1), (-1, 1)]
                if any(self.opaque(x + dx, y + dy) for dx, dy in n):
                    marks.append((x, y))
        for x, y in marks:
            self.set(x, y, c)

    def mirror_x(self):
        """Copies the left half onto the right half, mirrored."""
        for y in range(self.h):
            for x in range(self.w // 2):
                self.px[self.w - 1 - x, y] = self.px[x, y]

    def blit(self, other, ox, oy):
        """Draws other's opaque pixels at (ox, oy)."""
        for y in range(other.h):
            for x in range(other.w):
                p = other.px[x, y]
                if p[3]:
                    self.set(ox + x, oy + y, p)

    def grid(self, rows, palette, ox=0, oy=0):
        """Paints a character grid: each character is a key of palette
        ('.' and ' ' are transparent)."""
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch in ". ":
                    continue
                self.set(ox + x, oy + y, palette[ch])

    def scaled(self, k):
        return self.img.resize((self.w * k, self.h * k), Image.NEAREST)
