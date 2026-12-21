#!/usr/bin/env python3
"""mkhopper.py — makes the test game Hopper's pictures, tileset and map (tests/ui/game.txt).
Original art, drawn here pixel by pixel. Run from anywhere; writes into hopper.pda/ beside it."""
import base64, json, os, zlib
from PIL import Image, ImageDraw

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "hopper.pda")
T = 16
BLACK, WHITE = (0, 0, 0, 255), (255, 255, 255, 255)
GREEN, BROWN, YELLOW, RED = (40, 160, 60, 255), (150, 90, 40, 255), (250, 210, 40, 255), (200, 40, 40, 255)
CLEAR = (0, 0, 0, 0)


def tiles():
    im = Image.new("RGBA", (8 * T, 2 * T), CLEAR)
    d = ImageDraw.Draw(im)

    def at(i):
        return (i % 8) * T, (i // 8) * T

    x, y = at(0)  # grass on dirt
    d.rectangle([x, y, x + 15, y + 15], fill=BROWN)
    d.rectangle([x, y, x + 15, y + 4], fill=GREEN)
    for k in range(0, 16, 4):
        d.point([(x + k + 1, y + 9), (x + k + 3, y + 12)], fill=BLACK)
    x, y = at(1)  # dirt
    d.rectangle([x, y, x + 15, y + 15], fill=BROWN)
    for k in range(0, 16, 4):
        d.point([(x + k + 1, y + 3), (x + k + 3, y + 8), (x + k, y + 13)], fill=BLACK)
    x, y = at(2)  # brick
    d.rectangle([x, y, x + 15, y + 15], fill=RED)
    for r in range(4):
        d.line([x, y + r * 4 + 3, x + 15, y + r * 4 + 3], fill=BLACK)
        off = 0 if r % 2 else 4
        for c in range(off, 16, 8):
            d.line([x + c, y + r * 4, x + c, y + r * 4 + 3], fill=BLACK)
    x, y = at(3)  # plank (a platform)
    d.rectangle([x, y, x + 15, y + 4], fill=BROWN, outline=BLACK)
    for k in (2, 13):
        d.line([x + k, y + 5, x + k, y + 9], fill=BLACK)
    for i, r in ((4, 5), (5, 2)):  # a coin, turning
        x, y = at(i)
        d.ellipse([x + 8 - r, y + 3, x + 8 + r, y + 12], fill=YELLOW, outline=BLACK)
    x, y = at(6)  # spikes
    for k in range(4):
        d.polygon([(x + k * 4, y + 15), (x + k * 4 + 2, y + 6), (x + k * 4 + 4, y + 15)], fill=WHITE, outline=BLACK)
    x, y = at(7)  # flag
    d.line([x + 3, y + 1, x + 3, y + 15], fill=BLACK, width=2)
    d.polygon([(x + 4, y + 1), (x + 14, y + 4), (x + 4, y + 8)], fill=RED, outline=BLACK)
    x, y = at(8)  # a leafy canopy (drawn over the hero)
    d.ellipse([x - 2, y + 2, x + 17, y + 17], fill=GREEN, outline=BLACK)
    x, y = at(9)  # a trunk
    d.rectangle([x + 5, y, x + 10, y + 15], fill=BROWN, outline=BLACK)
    im.save(os.path.join(HERE, "tiles.png"))


def hero():
    im = Image.new("RGBA", (4 * T, T), CLEAR)
    d = ImageDraw.Draw(im)
    for f in range(4):
        x = f * T
        d.ellipse([x + 4, 1, x + 11, 8], fill=WHITE, outline=BLACK)  # head
        d.point([(x + 9, 4)], fill=BLACK)  # an eye, looking right
        d.rectangle([x + 5, 8, x + 10, 12], fill=BLACK)  # body
        legs = {0: [(6, 6), (9, 9)], 1: [(5, 4), (10, 11)], 2: [(7, 8), (8, 8)], 3: [(4, 3), (11, 12)]}[f]
        for (a, b) in legs:
            d.line([x + a, 12, x + b, 15], fill=BLACK)
    im.save(os.path.join(HERE, "hero.png"))
    tsj = {"name": "hero", "image": "hero.png", "imagewidth": 64, "imageheight": 16, "tilewidth": 16,
           "tileheight": 16, "tilecount": 4, "columns": 4, "margin": 0, "spacing": 0, "type": "tileset",
           "tiles": [
               {"id": 0, "properties": [{"name": "name", "type": "string", "value": "stand"}],
                "objectgroup": {"objects": [{"id": 1, "x": 4, "y": 1, "width": 8, "height": 15}]}},
               {"id": 1, "properties": [{"name": "name", "type": "string", "value": "walk"}],
                "animation": [{"tileid": 1, "duration": 120}, {"tileid": 2, "duration": 120}]},
           ]}
    with open(os.path.join(HERE, "hero.tsj"), "w") as f:
        json.dump(tsj, f, indent=1)


def tileset():
    tsj = {"name": "tiles", "image": "tiles.png", "imagewidth": 128, "imageheight": 32, "tilewidth": 16,
           "tileheight": 16, "tilecount": 16, "columns": 8, "margin": 0, "spacing": 0, "type": "tileset",
           "tiles": [
               {"id": 0, "properties": [{"name": "solid", "type": "bool", "value": True}]},
               {"id": 1, "properties": [{"name": "solid", "type": "bool", "value": True}]},
               {"id": 2, "properties": [{"name": "solid", "type": "bool", "value": True}]},
               {"id": 3, "properties": [{"name": "platform", "type": "bool", "value": True}]},
               {"id": 4, "type": "coin", "animation": [{"tileid": 4, "duration": 200}, {"tileid": 5, "duration": 200}]},
               {"id": 6, "properties": [{"name": "damage", "type": "int", "value": 1}]},
           ]}
    with open(os.path.join(HERE, "tiles.tsj"), "w") as f:
        json.dump(tsj, f, indent=1)


def level():
    W, H = 40, 15
    ground = [0] * (W * H)
    above = [0] * (W * H)

    def put(layer, c, r, t):
        layer[r * W + c] = t + 1 if t >= 0 else 0  # global ids: tiles.tsj's first is 1

    for c in range(W):
        if c in (17, 18):
            continue  # a gap
        put(ground, c, 13, 0)
        put(ground, c, 14, 1)
    for c in range(8, 12):
        put(ground, c, 9, 3)  # planks
    for r in (10, 11, 12):
        put(ground, 24, r, 2)  # a brick wall
    put(ground, 30, 12, 6)  # spikes
    for r in (11, 12):
        put(ground, 5, r, 9)  # a tree: its trunk on the ground layer, its top above
    put(above, 4, 10, 8)
    put(above, 5, 10, 8)
    put(above, 6, 10, 8)
    # the plain layer as an array, the other base64 + zlib (both kinds read)
    packed = base64.b64encode(zlib.compress(b"".join(t.to_bytes(4, "little") for t in above))).decode()
    objs = [{"id": 1, "name": "player", "type": "", "x": 32, "y": 160, "width": 0, "height": 0, "point": True,
             "visible": True, "rotation": 0}]
    nid = 2
    for c in (9, 10, 11, 20, 21, 34):
        r = 8 if c < 12 else 12
        objs.append({"id": nid, "name": "", "type": "coin", "gid": 5, "x": c * 16, "y": (r + 1) * 16,
                     "width": 16, "height": 16, "visible": True, "rotation": 0})
        nid += 1
    objs.append({"id": nid, "name": "goal", "type": "", "gid": 8, "x": 37 * 16, "y": 13 * 16, "width": 16,
                 "height": 16, "visible": True, "rotation": 0,
                 "properties": [{"name": "next", "type": "string", "value": "level2"}]})
    tmj = {"compressionlevel": -1, "height": H, "width": W, "infinite": False, "orientation": "orthogonal",
           "renderorder": "right-down", "tilewidth": 16, "tileheight": 16, "type": "map", "version": "1.10",
           "nextlayerid": 4, "nextobjectid": nid + 1,
           "properties": [{"name": "title", "type": "string", "value": "Meadow"}],
           "layers": [
               {"id": 1, "name": "ground", "type": "tilelayer", "width": W, "height": H, "x": 0, "y": 0,
                "opacity": 1, "visible": True, "data": ground},
               {"id": 3, "name": "things", "type": "objectgroup", "draworder": "topdown", "x": 0, "y": 0,
                "opacity": 1, "visible": True, "objects": objs},
               {"id": 2, "name": "treetops", "type": "tilelayer", "width": W, "height": H, "x": 0, "y": 0,
                "opacity": 1, "visible": True, "encoding": "base64", "compression": "zlib", "data": packed,
                "properties": [{"name": "above", "type": "bool", "value": True}]},
           ],
           "tilesets": [{"firstgid": 1, "source": "tiles.tsj"}]}
    with open(os.path.join(HERE, "meadow.tmj"), "w") as f:
        json.dump(tmj, f, indent=1)


tiles()
hero()
tileset()
level()
