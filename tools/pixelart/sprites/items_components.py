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


# --- batch 5: components ---------------------------------------------------------

def draw(c, rows, palette):
    c.grid(rows, palette)
    c.outline(OUTLINE)


FRAME = {"l": (176, 196, 218), "m": (118, 146, 178), "d": (70, 92, 120), "s": (44, 58, 80)}


@item("StructuralFrame")
def structural_frame(c):
    # A square truss with cross bracing.
    draw(c, [
        "................",
        "................",
        "..llllllllllll..",
        "..lmmmmmmmmmmd..",
        "..lmm......mmd..",
        "..lm.m....m.md..",
        "..lm..m..m..md..",
        "..lm...mm...md..",
        "..lm...mm...md..",
        "..lm..m..m..md..",
        "..lm.m....m.md..",
        "..lmm......mmd..",
        "..lmmmmmmmmmmd..",
        "..dddddddddddd..",
        "..ssssssssssss..",
        "................",
    ], FRAME)


@item("AdvancedCircuit")
def advanced_circuit(c):
    board = (46, 82, 150)
    draw(c, [
        "................",
        "................",
        "..LLLLLLLLLLLL..",
        "..LBtBBBBBBtBD..",
        "..LBkkkBtkkkBD..",
        "..LpkkkptkkkpD..",
        "..LBkkkBtkkkBD..",
        "..LBtBBBtBBtBD..",
        "..LBttttttttBD..",
        "..LBtBrBBBBtBD..",
        "..LBttBBttttBD..",
        "..LBBBBBBBBBBD..",
        "..DDDDDDDDDDDD..",
        "..FFFFFFFFFFFF..",
        "................",
        "................",
    ], {"L": shade(board, 0.25), "B": board, "D": shade(board, -0.4), "F": shade(board, -0.62),
        "t": GOLD, "k": (30, 32, 38), "p": (196, 202, 210), "r": (255, 80, 60)})


@item("Processor")
def processor(c):
    draw(c, [
        "................",
        "....p.p.p.p.....",
        "...kkkkkkkkkk...",
        "..pkSSSSSSSSkp..",
        "...kSllllllsk...",
        "..pkSlggggsskp..",
        "...kSlgttgssk...",
        "..pkSlgttgsskp..",
        "...kSlggggssk...",
        "..pkSssssssskp..",
        "...kSsssssssk...",
        "..pkkkkkkkkkkp..",
        "...dddddddddd...",
        "....p.p.p.p.....",
        "................",
        "................",
    ], {"p": GOLD, "k": (24, 26, 32), "S": (90, 96, 108), "l": (196, 204, 214), "s": (150, 158, 170),
        "g": (60, 66, 78), "t": (72, 200, 200), "d": (16, 18, 22)})


# --- batch 5: fleet ----------------------------------------------------------------

@item("ShipStarterPack")
def ship_starter_pack(c):
    # A crate stencilled with a ship.
    draw(c, [
        "................",
        "................",
        "..LLLLLLLLLLLL..",
        "..LAAAAAAAAAAD..",
        "..LAAAAwwAAAAD..",
        "..LAAAAwwAAAAD..",
        "..LAAAwwwwAAAD..",
        "..LAAwwwwwwAAD..",
        "..LAAwwAAwwAAD..",
        "..LAwwAAAAwwAD..",
        "..LAAAAAAAAAAD..",
        "..DhHhHhHhHhHD..",
        "..DHhHhHhHhHhD..",
        "..FFFFFFFFFFFF..",
        "................",
        "................",
    ], {"L": (255, 200, 110), "A": (232, 150, 42), "D": (170, 100, 24), "F": (110, 62, 16),
        "w": (246, 240, 228), "h": (30, 28, 24), "H": (232, 150, 42)})


@item("CargoPod")
def cargo_pod(c):
    # A capsule lying on its side, with banding.
    draw(c, [
        "................",
        "................",
        "................",
        "....llllllll....",
        "..llmmmmmmmmll..",
        ".lmmbmmmmmmbmml.",
        ".lmmbmmmmmmbmmd.",
        ".mmmbmmyymmbmmd.",
        ".mmmbmmyymmbmmd.",
        ".dmmbmmmmmmbmdd.",
        ".ddddbdddddbddd.",
        "..ddssssssssdd..",
        "....ssssssss....",
        "................",
        "................",
        "................",
    ], {"l": (196, 190, 156), "m": (146, 140, 108), "d": (100, 96, 72), "s": (64, 60, 46),
        "b": (60, 64, 74), "y": (242, 163, 43)})
