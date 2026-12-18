#!/usr/bin/env python3
"""Renders the pixel art sprites into assets/sprites/.

    python3 tools/pixelart/build.py                    # every sprite
    python3 tools/pixelart/build.py --only Hull,Gear   # just these
    python3 tools/pixelart/build.py --preview DIR      # also write previews

Needs Pillow and numpy. Each sprite is a function in tools/pixelart/sprites/
(see registry.py) that draws at art resolution: 32 px per building cell,
16 px per item, 32 px for the player's drone. This scales buildings 2x and items 4x with nearest neighbor,
so a building cell is 64 px and an item 64 px, like the placeholders; the
drone 2x, into player/ (64 px). Each
building's item icon (items/<ItemId>.png) is its built sprite shrunk to fit
64x64, unless sprites/ draws one of its own with @item.

Previews (with --preview):
    sheet.png   every sprite built, at file size, on the UI's panel color
    zoom.png    a small factory on the hull at 24, 48 and 72 px per cell,
                filtered like the game does it (bilinear, no mipmaps)
    items.png   every item at the sizes the game shows them: on a belt
                (10 px), in a panel (40 px), and the art at 4x
"""

import argparse
import importlib
import os
import pkgutil
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from kit import Canvas  # noqa: E402
import registry  # noqa: E402
import sprites  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(ROOT, "assets", "sprites")

CELL_ART = 32   # art pixels per building cell
CELL_SCALE = 2  # file pixels per art pixel, buildings
ITEM_ART = 16   # art pixels per item side
ITEM_SCALE = 4  # file pixels per art pixel, items
PLAYER_ART = 32   # art pixels per side of the player's drone
PLAYER_SCALE = 2  # file pixels per art pixel, the drone


def load_modules():
    for info in pkgutil.iter_modules(sprites.__path__):
        importlib.import_module("sprites." + info.name)


def render_building(name):
    w, h, fn = registry.BUILDINGS[name]
    c = Canvas(w * CELL_ART, h * CELL_ART)
    fn(c)
    return c.scaled(CELL_SCALE)


def render_player(name):
    c = Canvas(PLAYER_ART, PLAYER_ART)
    registry.PLAYER[name](c)
    return c.scaled(PLAYER_SCALE)


def render_item(name):
    c = Canvas(ITEM_ART, ITEM_ART)
    registry.ITEMS[name](c)
    return c.scaled(ITEM_SCALE)


# Building files that aren't an item's (everything else in BUILDINGS is also
# an item, and gets an icon made from it).
NOT_ITEMS = {"Hull", "Bridge", "BeltTunnelEntrance", "IonThrusterSideways", "IonThrusterSidewaysWest", "IonThrusterUpsideDown"}
BELT_SHAPE_SUFFIXES = ("CurveLeft", "CurveRight", "SideLeft", "SideRight", "SideBoth", "Merge")


def icon_from_building(img):
    """A building's item icon: its built sprite, scaled down (box filter)
    to fit 64x64 and centered."""
    side = ITEM_ART * ITEM_SCALE
    k = side / max(img.width, img.height)
    w, h = max(1, round(img.width * k)), max(1, round(img.height * k))
    small = img if (w, h) == img.size else img.resize((w, h), Image.BOX)
    out = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    out.alpha_composite(small, ((side - w) // 2, (side - h) // 2))
    return out


def is_item_building(name):
    return name not in NOT_ITEMS and not name.endswith(BELT_SHAPE_SUFFIXES)


# --- previews ---------------------------------------------------------------

PANEL = (31, 35, 40, 255)
BACKDROP = (18, 20, 23, 255)


def gpu_resize(img, w, h):
    """img resized to w x h the way the game's GPU draws it: one bilinear
    sample per pixel, no mipmaps, edges clamped."""
    a = np.asarray(img.convert("RGBA")).astype(np.float32)
    # Premultiply, so transparent pixels don't bleed their color.
    a[..., :3] *= a[..., 3:4] / 255.0
    sh, sw = a.shape[:2]
    u = (np.arange(w) + 0.5) * sw / w - 0.5
    v = (np.arange(h) + 0.5) * sh / h - 0.5
    u0 = np.clip(np.floor(u).astype(int), 0, sw - 1)
    v0 = np.clip(np.floor(v).astype(int), 0, sh - 1)
    u1 = np.clip(u0 + 1, 0, sw - 1)
    v1 = np.clip(v0 + 1, 0, sh - 1)
    fu = np.clip(u - np.floor(u), 0, 1)[None, :, None]
    fv = np.clip(v - np.floor(v), 0, 1)[:, None, None]
    top = a[v0][:, u0] * (1 - fu) + a[v0][:, u1] * fu
    bot = a[v1][:, u0] * (1 - fu) + a[v1][:, u1] * fu
    out = top * (1 - fv) + bot * fv
    alpha = out[..., 3:4]
    out[..., :3] = np.where(alpha > 0, out[..., :3] * 255.0 / np.maximum(alpha, 1e-6), 0)
    return Image.fromarray(np.clip(out + 0.5, 0, 255).astype(np.uint8), "RGBA")


def sheet(buildings, items):
    tiles = [(n, buildings[n]) for n in sorted(buildings)] + [(n, items[n]) for n in sorted(items)]
    width = 1200
    x = y = 8
    row_h = 0
    placed = []
    for name, img in tiles:
        if x + img.width + 8 > width:
            x = 8
            y += row_h + 22
            row_h = 0
        placed.append((name, img, x, y))
        x += img.width + 12
        row_h = max(row_h, img.height)
    out = Image.new("RGBA", (width, y + row_h + 24), PANEL)
    d = ImageDraw.Draw(out)
    for name, img, px, py in placed:
        out.alpha_composite(img, (px, py))
        d.text((px, py + img.height + 3), name[:18], fill=(138, 145, 155, 255))
    return out


# A small factory for zoom.png: (file name, cell x, cell y). Missing sprites
# are skipped.
SCENE_W, SCENE_H = 9, 6
SCENE = [
    ("TransportBelt", 0, 0), ("TransportBelt", 0, 1), ("TransportBelt", 0, 2),
    ("TransportBelt", 0, 3), ("TransportBelt", 0, 4), ("TransportBelt", 0, 5),
    ("AsteroidCollector", 1, 0), ("AsteroidCollector", 1, 3),
    ("Refinery", 4, 1),
    ("TransportBelt", 7, 0), ("TransportBelt", 7, 1), ("TransportBelt", 7, 2),
    ("TransportBelt", 7, 3), ("TransportBelt", 7, 4), ("TransportBelt", 7, 5),
]
# Items on belts: (item, cell x, cell y + fraction along).
SCENE_ITEMS = [
    ("IronOre", 0, 0.25), ("IronOre", 0, 1.0), ("IronOre", 0, 1.75), ("IronOre", 0, 3.0),
    ("IronOre", 0, 4.5), ("IronPlate", 7, 0.5), ("Gear", 7, 1.5), ("Circuit", 7, 2.5),
    ("IronPlate", 7, 3.5), ("Gear", 7, 4.5), ("Circuit", 7, 5.25),
]


def zoom(buildings, items):
    shots = []
    for cell in (24, 48, 72):
        img = Image.new("RGBA", (SCENE_W * cell, SCENE_H * cell), BACKDROP)
        hull = buildings.get("Hull")
        if hull:
            tile = gpu_resize(hull, cell, cell)
            for y in range(SCENE_H):
                for x in range(SCENE_W):
                    img.alpha_composite(tile, (x * cell, y * cell))
        for name, x, y in SCENE:
            if name in buildings:
                b = buildings[name]
                w = b.width * cell // 64
                h = b.height * cell // 64
                img.alpha_composite(gpu_resize(b, w, h), (x * cell, y * cell))
        size = round(cell * 0.16 * 1.3 * 2)
        for name, x, y in SCENE_ITEMS:
            if name in items:
                cx = (x + 0.5) * cell
                cy = (SCENE_H - y) * cell  # items run North (up)
                img.alpha_composite(gpu_resize(items[name], size, size),
                                    (round(cx - size / 2), round(cy - size / 2)))
        shots.append(img)
    out = Image.new("RGBA", (sum(s.width for s in shots) + 16 * 4, max(s.height for s in shots) + 32), BACKDROP)
    d = ImageDraw.Draw(out)
    x = 16
    for cell, s in zip((24, 48, 72), shots):
        out.alpha_composite(s, (x, 24))
        d.text((x, 6), f"{cell} px per cell", fill=(216, 219, 224, 255))
        x += s.width + 16
    return out


def item_sizes(items):
    names = sorted(items)
    out = Image.new("RGBA", (16 + len(names) * 76, 150), PANEL)
    d = ImageDraw.Draw(out)
    belt = (64, 70, 79, 255)
    for i, n in enumerate(names):
        x = 16 + i * 76
        d.rectangle((x, 8, x + 23, 31), fill=belt)
        out.alpha_composite(gpu_resize(items[n], 10, 10), (x + 7, 15))
        out.alpha_composite(gpu_resize(items[n], 40, 40), (x + 26, 0))
        out.alpha_composite(items[n], (x, 44))
        d.text((x, 112), n[:11], fill=(138, 145, 155, 255))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", help="comma-separated file names to build")
    ap.add_argument("--preview", help="directory to write preview images to")
    args = ap.parse_args()
    load_modules()
    only = set(args.only.split(",")) if args.only else None

    built_b, built_i = {}, {}
    for name in registry.BUILDINGS:
        if only and name not in only:
            continue
        img = render_building(name)
        img.save(os.path.join(OUT, "buildings", name + ".png"))
        built_b[name] = img
    for name in registry.ITEMS:
        if only and name not in only:
            continue
        img = render_item(name)
        img.save(os.path.join(OUT, "items", name + ".png"))
        built_i[name] = img
    built_p = {}
    os.makedirs(os.path.join(OUT, "player"), exist_ok=True)
    for name in registry.PLAYER:
        if only and name not in only:
            continue
        img = render_player(name)
        img.save(os.path.join(OUT, "player", name + ".png"))
        built_p[name] = img
    icons = 0
    for name, img in built_b.items():
        if is_item_building(name) and name not in registry.ITEMS:
            icon_from_building(img).save(os.path.join(OUT, "items", name + ".png"))
            icons += 1
    print(f"wrote {len(built_b)} building, {len(built_i)} item, {len(built_p)} player and {icons} building icon sprites")

    if args.preview:
        os.makedirs(args.preview, exist_ok=True)
        # Previews show everything drawn so far, not just --only.
        all_b = {n: render_building(n) for n in registry.BUILDINGS}
        all_i = {n: render_item(n) for n in registry.ITEMS}
        all_p = {n: render_player(n) for n in registry.PLAYER}
        sheet({**all_b, **all_p}, all_i).save(os.path.join(args.preview, "sheet.png"))
        zoom(all_b, all_i).save(os.path.join(args.preview, "zoom.png"))
        if all_i:
            item_sizes(all_i).save(os.path.join(args.preview, "items.png"))
        print("previews in", args.preview)


if __name__ == "__main__":
    main()
