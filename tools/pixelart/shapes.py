"""Bigger reusable shapes built on the kit: lumps, tanks, pipes, slabs."""

import math
import random

from kit import band_pick, shade
from colors import OUTLINE


def lump(c, discs, colors, light=(-0.55, -0.65, 0.52), seed=0, rough=0.0):
    """An irregular rock: the union of discs [(cx, cy, r), ...] as domes,
    lit from the top left and banded into colors (dark to light). rough adds
    random dents to the height."""
    rng = random.Random(seed)
    dent = {}

    def height(x, y):
        best = -1.0
        for cx, cy, r in discs:
            d2 = (x - cx) ** 2 + (y - cy) ** 2
            if d2 < r * r:
                best = max(best, math.sqrt(r * r - d2))
        return best

    for y in range(c.h):
        for x in range(c.w):
            if rough:
                dent[(x, y)] = rng.uniform(-rough, rough)
    lx, ly, lz = light
    for y in range(c.h):
        for x in range(c.w):
            h = height(x + 0.5, y + 0.5)
            if h < 0:
                continue
            h += dent.get((x, y), 0)
            hx = height(x + 1.5, y + 0.5)
            hy = height(x + 0.5, y + 1.5)
            gx = (hx if hx >= 0 else 0) - h
            gy = (hy if hy >= 0 else 0) - h
            nx, ny, nz = -gx, -gy, 1.0
            n = math.sqrt(nx * nx + ny * ny + nz * nz)
            lit = (nx * lx + ny * ly + nz * lz) / n
            c.set(x, y, band_pick(colors, 0.5 + 0.6 * lit))


def tank(c, cx, cy, r, colors, rim=None, hatch=True):
    """A round tank seen from above: a dark rim, a domed lid lit from the top
    left, and a small hatch."""
    rim = rim or shade(colors[1], -0.4)
    c.disc(cx, cy, r + 1, OUTLINE)
    c.disc(cx, cy, r, rim)
    c.shaded_disc(cx, cy, r - 2, colors, height=0.55, dither=False)
    if hatch:
        hx, hy = int(cx - r * 0.25), int(cy - r * 0.25)
        c.disc(hx, hy, max(1.5, r * 0.18), shade(colors[2], -0.35))
        c.set(hx - 1, hy - 1, shade(colors[-1], 0.2))


def pipe_h(c, x0, x1, y, base, width=4):
    """A horizontal pipe, lit from above: rows y..y+width-1."""
    rows = [OUTLINE] + [shade(base, k) for k in (0.35, 0.0, -0.3, -0.5)[: width - 2]] + [OUTLINE]
    for i, col in enumerate(rows):
        c.hline(x0, x1, y + i, col)


def pipe_v(c, x, y0, y1, base, width=4):
    """A vertical pipe, lit from the left: columns x..x+width-1."""
    cols = [OUTLINE] + [shade(base, k) for k in (0.35, 0.0, -0.3, -0.5)[: width - 2]] + [OUTLINE]
    for i, col in enumerate(cols):
        c.vline(x + i, y0, y1, col)


def flange_v(c, x, y, base, width=4):
    """A collar around a vertical pipe at row y."""
    c.hline(x - 1, x + width, y, shade(base, 0.3))
    c.hline(x - 1, x + width, y + 1, shade(base, -0.4))


def flange_h(c, x, y, base, width=4):
    c.vline(x, y - 1, y + width, shade(base, 0.3))
    c.vline(x + 1, y - 1, y + width, shade(base, -0.4))


def slab(c, x0, y0, x1, y1, depth, top, front=None, outline=OUTLINE):
    """An item seen in three-quarter view: a flat top face over a front face
    `depth` rows tall, lit from the top left."""
    front = front or shade(top, -0.38)
    c.rect(x0, y0, x1, y1, top)
    c.rect(x0, y1 + 1, x1, y1 + depth, front)
    c.hline(x0, x1, y0, shade(top, 0.3))
    c.vline(x0, y0, y1, shade(top, 0.18))
    c.vline(x1, y0, y1, shade(top, -0.12))
    c.hline(x0, x1, y1 + depth, shade(front, -0.3))
    if outline:
        c.outline(outline)
