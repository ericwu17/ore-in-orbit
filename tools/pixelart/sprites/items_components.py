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


# --- batch 5: ammunition -----------------------------------------------------------

@item("FocusCrystal")
def focus_crystal(c):
    # Basic ammo: an open box of rounds, red-tipped (the lasers' color).
    draw(c, [
        "................",
        "...r.r.r.r......",
        "..rRrRrRrRr.....",
        "..bBbBbBbBb.....",
        "..bBbBbBbBb.....",
        "..LLLLLLLLLLLL..",
        "..LgggggggggGD..",
        "..LgggggggggGD..",
        "..LgyyyyyyygGD..",
        "..LgggggggggGD..",
        "..LgggggggggGD..",
        "..DDDDDDDDDDDD..",
        "..ffffffffffff..",
        "................",
        "................",
        "................",
    ], {"r": (250, 110, 90), "R": (190, 50, 40), "b": (236, 196, 110), "B": (176, 132, 56),
        "L": (130, 142, 96), "g": (96, 108, 70), "G": (76, 86, 56), "D": (58, 66, 42),
        "f": (40, 46, 30), "y": (242, 163, 43)})


@item("Missile")
def missile(c):
    # Pointing up and to the right, red nose, white body, fins.
    draw(c, [
        "................",
        "............rr..",
        "...........rRR..",
        "..........wwR...",
        ".........wwg....",
        "........wwg.....",
        ".......wwg......",
        "......wwg.......",
        "..f..wwg........",
        "..ffwwg.........",
        "...fwg..........",
        "..oowff.........",
        ".oyo.f..........",
        ".yo.............",
        "................",
        "................",
    ], {"r": (240, 80, 60), "R": (170, 40, 32), "w": (226, 230, 236), "g": (130, 136, 148),
        "f": (70, 76, 88), "o": (255, 150, 50), "y": (255, 230, 120)})


@item("IonCell")
def ion_cell(c):
    # A battery cell with a blue ion core glowing through its window.
    draw(c, [
        "................",
        "......gggg......",
        ".....GSSSSg.....",
        "....kSllllSk....",
        "....kSbbbbSk....",
        "....kSbBBbSk....",
        "....kSbWBbSk....",
        "....kSbBBbSk....",
        "....kSbBBbSk....",
        "....kSbBBbSk....",
        "....kSbbbbSk....",
        "....kSssssSk....",
        "....kSSSSSSk....",
        ".....kkkkkk.....",
        "................",
        "................",
    ], {"g": (170, 178, 190), "G": (120, 128, 140), "S": (92, 100, 116), "l": (150, 160, 176),
        "s": (60, 66, 78), "k": (40, 44, 52), "b": (30, 80, 170), "B": (90, 170, 250), "W": (230, 246, 255)})


@item("FlakShell")
def flak_shell(c):
    # A brass shell casing with a grey fused tip.
    draw(c, [
        "................",
        ".......gg.......",
        "......gGGg......",
        "......gGGd......",
        ".....rrrrrr.....",
        ".....lbbbbd.....",
        ".....lbbbbd.....",
        ".....lbbbbd.....",
        ".....lbbbbd.....",
        ".....lbbbbd.....",
        ".....lbbbbd.....",
        ".....lbbbbd.....",
        "....LLLLLLDD....",
        "....dddddddd....",
        "................",
        "................",
    ], {"g": (190, 196, 206), "G": (130, 138, 150), "d": (110, 80, 34), "r": (200, 60, 44),
        "l": (250, 214, 130), "b": (214, 168, 74), "L": (232, 190, 100), "D": (150, 110, 46)})


@item("IridiumLens")
def iridium_lens(c):
    # A plum lens in a steel ring, tilted toward the viewer.
    draw(c, [
        "................",
        "................",
        "......ssss......",
        "....ssLLLLss....",
        "...sLwllmmdSs...",
        "..sLwllmmmddSs..",
        "..sLllmmmmddSs..",
        "..sLlmmmmmddSs..",
        "..sLmmmmmddDSs..",
        "..sLmmmmddDDSs..",
        "...sSmmddDDSs...",
        "....ssSSSSss....",
        "......ssss......",
        "................",
        "................",
        "................",
    ], {"s": (110, 118, 132), "L": (190, 198, 210), "S": (70, 76, 88),
        "w": (252, 232, 252), "l": (220, 170, 226), "m": (170, 104, 176), "d": (120, 64, 130), "D": (80, 40, 90)})
