"""Components (16x16 items)."""

import math

from colors import GOLD, OUTLINE, PCB
from kit import band_pick, shade
from registry import item

GEAR_STEEL = [(56, 62, 74), (92, 100, 114), (132, 142, 156), (176, 186, 198), (214, 222, 230)]


@item("Gear")
def gear(c):
    cx = cy = 8.0
    teeth = 8
    for y in range(16):
        for x in range(16):
            dx, dy = x + 0.5 - cx, y + 0.5 - cy
            r = math.hypot(dx, dy)
            a = math.atan2(dy, dx)
            # Square-ish teeth: full radius where the cosine of the tooth
            # phase is high.
            tooth = math.cos(a * teeth) > 0.1
            outer = 7.1 if tooth else 5.3
            if r > outer or r < 1.6:
                continue
            # Lit from the top left: brighter where the surface faces it.
            facing = -(dx * 0.6 + dy * 0.75) / max(r, 0.01)
            v = 0.55 + 0.35 * facing
            if r < 3.2:  # the hub, a step down
                v = 0.5 - 0.35 * facing
            if r > 5.3:  # tooth tops, a little darker
                v -= 0.08
            c.set(x, y, band_pick(GEAR_STEEL, v))
    # The hub ring.
    for y in range(16):
        for x in range(16):
            r = math.hypot(x + 0.5 - cx, y + 0.5 - cy)
            if 2.9 < r < 3.6:
                c.set(x, y, GEAR_STEEL[0])
    c.outline(OUTLINE)


@item("Circuit")
def circuit(c):
    board = PCB
    dark = shade(board, -0.4)
    light = shade(board, 0.25)
    trace = GOLD
    rows = [
        "................",
        "................",
        "..LLLLLLLLLLLL..",
        "..LBBtBBBBtBBD..",
        "..LBBtBBBBtBBD..",
        "..LttpppppptBD..",
        "..LBBkkkkkkBBD..",
        "..LBpkkkkkkpBD..",
        "..LBpkkkkkkpBD..",
        "..LBBkkkkkkBBD..",
        "..LBBpppppptBD..",
        "..LtttBBBBtttD..",
        "..DDDDDDDDDDDD..",
        "..FFFFFFFFFFFF..",
        "................",
        "................",
    ]
    c.grid(rows, {
        "L": light, "B": board, "D": dark, "F": shade(board, -0.62),
        "t": trace, "p": (196, 202, 210), "k": (30, 32, 38),
    })
    # A glint on the chip.
    c.set(6, 6, (78, 82, 94))
    c.set(7, 6, (60, 64, 74))
    c.outline(OUTLINE)
