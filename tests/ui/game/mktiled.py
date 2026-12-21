#!/usr/bin/env python3
"""mktiled.py — maps and tilesets saved by Tiled itself, for checking that the device (and Almanac
Studio) read what people's own Tiled writes (tests/ui/gametiled.txt, Studio's test_game).

1. Draws the pictures (original art, pixel by pixel) and writes Tiled's own source files (.tmx, .tsx)
   into tiled-src/ (the maps name stones.tsj, which step 2 makes from stones.tsx): one map in each layer format Tiled offers (CSV, base64, zlib, gzip, zstd), an
   infinite map, an external tileset with animated tiles, terrain (a Wang set), classes and every kind
   of property, an embedded tileset, a group layer, an image layer with parallax and repeat, tile
   objects flipped, points, ellipses, polygons and text.
2. Runs Tiled (TILED=/path/to/tiled, or tiled on PATH) to export them as JSON into tiledcheck.pda/,
   exactly as Tiled writes .tmj and .tsj files. Without Tiled only step 1 is done.

Tiled 1.12.2 made the files in the repository (2026-12-21)."""
import base64, gzip, os, shutil, subprocess, sys, zlib
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "tiled-src")
OUT = os.path.join(HERE, "tiledcheck.pda")
T = 16
W, H = 30, 15
BLACK, WHITE = (0, 0, 0, 255), (255, 255, 255, 255)
GREEN, BROWN, YELLOW, RED = (40, 160, 60, 255), (150, 90, 40, 255), (250, 210, 40, 255), (200, 40, 40, 255)
BLUE, CYAN, CLEAR = (40, 80, 200, 255), (80, 200, 230, 255), (0, 0, 0, 0)


def art():
    im = Image.new("RGBA", (8 * T, 2 * T), CLEAR)
    d = ImageDraw.Draw(im)

    def at(i):
        return (i % 8) * T, (i // 8) * T

    x, y = at(0)  # stone ground
    d.rectangle([x, y, x + 15, y + 15], fill=BROWN, outline=BLACK)
    d.line([x + 2, y + 6, x + 9, y + 6], fill=BLACK)
    d.line([x + 6, y + 11, x + 13, y + 11], fill=BLACK)
    x, y = at(1)  # wall blocks
    d.rectangle([x, y, x + 15, y + 15], fill=RED)
    d.rectangle([x, y, x + 7, y + 7], outline=BLACK)
    d.rectangle([x + 8, y + 8, x + 15, y + 15], outline=BLACK)
    x, y = at(2)  # a ledge (a platform)
    d.rectangle([x, y, x + 15, y + 3], fill=BROWN, outline=BLACK)
    d.line([x + 7, y + 4, x + 7, y + 10], fill=BLACK)
    for i, shift in ((3, 0), (4, 4), (5, 8)):  # water, three frames of waves (drawn apart: none spill over)
        w = Image.new("RGBA", (T, T), BLUE)
        wd = ImageDraw.Draw(w)
        for k in range(-8, 24, 8):
            xs = ((k + shift) % 24) - 8
            wd.arc([xs, 2, xs + 8, 8], 180, 360, fill=CYAN)
            wd.arc([xs + 4, 9, xs + 12, 15], 180, 360, fill=WHITE)
        im.paste(w, at(i))
    for i, r in ((6, 6), (7, 2)):  # a gem, turning
        x, y = at(i)
        d.polygon([(x + 8, y + 2), (x + 8 + r, y + 8), (x + 8, y + 14), (x + 8 - r, y + 8)], fill=YELLOW,
                  outline=BLACK)
    x, y = at(8)  # an arrow sign (flipped on the map to point the other way)
    d.rectangle([x + 7, y + 8, x + 8, y + 15], fill=BROWN)
    d.polygon([(x + 1, y + 2), (x + 11, y + 2), (x + 15, y + 5), (x + 11, y + 8), (x + 1, y + 8)], fill=WHITE,
              outline=BLACK)
    x, y = at(9)  # moss over the ground (above the sprites)
    for k in range(0, 16, 3):
        d.line([x + k, y + 15, x + k + 1, y + 9 + (k % 4)], fill=GREEN, width=2)
    for i in (10, 11, 12, 13):  # terrain edges: grass on stone, four sides
        x, y = at(i)
        d.rectangle([x, y, x + 15, y + 15], fill=BROWN, outline=BLACK)
        side = i - 10
        box = [[x, y, x + 15, y + 4], [x + 11, y, x + 15, y + 15], [x, y + 11, x + 15, y + 15], [x, y, x + 4, y + 15]]
        d.rectangle(box[side], fill=GREEN)
    im.save(os.path.join(SRC, "stones.png"))

    items = Image.new("RGBA", (2 * T, T), CLEAR)  # the embedded tileset's picture
    d = ImageDraw.Draw(items)
    d.ellipse([3, 3, 12, 12], fill=RED, outline=BLACK)  # a ball
    d.rectangle([T + 3, 5, T + 12, 12], fill=YELLOW, outline=BLACK)  # a chest
    d.line([T + 3, 8, T + 12, 8], fill=BLACK)
    items.save(os.path.join(SRC, "items.png"))

    sky = Image.new("RGBA", (64, 48), WHITE)  # the image layer: clouds, repeated across
    d = ImageDraw.Draw(sky)
    d.ellipse([6, 10, 30, 22], fill=WHITE, outline=BLACK)
    d.ellipse([18, 6, 40, 20], fill=WHITE, outline=BLACK)
    d.line([0, 47, 63, 47], fill=CYAN)
    sky.save(os.path.join(SRC, "sky.png"))


FX, FY, TURN = 0x80000000, 0x40000000, 0x20000000


def grid():
    """The tile layers' cells (global ids, first tileset from 1, the embedded one from 17)."""
    ground = [[0] * W for _ in range(H)]
    for c in range(W):
        ground[13][c] = 11  # grass top (terrain tile 10)
        ground[14][c] = 1
    for r in range(8, 13):  # a wall
        ground[r][20] = 2
    for c in range(5, 9):  # ledges
        ground[9][c] = 3
    ground[12][2] = 9  # the sign, pointing right
    ground[12][24] = 9 | FX  # and left
    ground[12][26] = 9 | FY  # upside down
    ground[12][28] = 9 | TURN | FX  # turned
    water = [[0] * W for _ in range(H)]
    for c in range(12, 18):
        water[13][c] = 4  # animated water
        ground[13][c] = 0
    moss = [[0] * W for _ in range(H)]
    for c in range(0, 6):
        moss[12][c] = 10
    return ground, water, moss


def data(cells, fmt):
    if fmt == "csv":
        rows = [",".join(str(v) for v in r) for r in cells]
        return '<data encoding="csv">\n' + ",\n".join(rows) + "\n</data>"
    raw = b"".join(v.to_bytes(4, "little") for r in cells for v in r)
    comp = ""
    if fmt == "zlib":
        raw, comp = zlib.compress(raw), ' compression="zlib"'
    elif fmt == "gzip":
        raw, comp = gzip.compress(raw, mtime=0), ' compression="gzip"'
    elif fmt == "zstd":
        from compression import zstd
        raw, comp = zstd.compress(raw), ' compression="zstd"'
    return f'<data encoding="base64"{comp}>\n   {base64.b64encode(raw).decode()}\n  </data>'


def tileset():
    tiles = [
        '<tile id="0"><properties><property name="solid" type="bool" value="true"/></properties></tile>',
        '<tile id="1" type="wall"><properties><property name="solid" type="bool" value="true"/>'
        '<property name="hp" type="int" value="3"/></properties></tile>',
        '<tile id="2"><properties><property name="platform" type="bool" value="true"/></properties></tile>',
        '<tile id="3" type="water"><properties><property name="damage" type="int" value="1"/></properties>'
        '<animation><frame tileid="3" duration="200"/><frame tileid="4" duration="200"/>'
        '<frame tileid="5" duration="400"/></animation></tile>',
        '<tile id="6" type="gem"><properties><property name="worth" type="float" value="2.5"/>'
        '<property name="name" value="spin"/></properties>'
        '<animation><frame tileid="6" duration="150"/><frame tileid="7" duration="150"/></animation>'
        '<objectgroup draworder="index" id="2"><object id="1" x="3" y="2" width="10" height="12"/></objectgroup></tile>',
        '<tile id="8"><properties><property name="text" value="This way"/></properties></tile>',
        '<tile id="10"><properties><property name="solid" type="bool" value="true"/></properties></tile>',
    ]
    wang = ('<wangsets><wangset name="Grass" type="edge" tile="10">'
            '<wangcolor name="grass" color="#ff28a03c" tile="10" probability="1"/>'
            '<wangtile tileid="10" wangid="1,0,0,0,0,0,0,0"/><wangtile tileid="11" wangid="0,0,1,0,0,0,0,0"/>'
            '<wangtile tileid="12" wangid="0,0,0,0,1,0,0,0"/><wangtile tileid="13" wangid="0,0,0,0,0,0,1,0"/>'
            '</wangset></wangsets>')
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<tileset version="1.10" tiledversion="1.12.2" name="stones" class="terrain" tilewidth="16" '
            'tileheight="16" tilecount="16" columns="8">\n'
            ' <properties><property name="author" value="mktiled.py"/></properties>\n'
            ' <image source="stones.png" width="128" height="32"/>\n ' + "\n ".join(tiles) + "\n " + wang +
            "\n</tileset>\n")


def tmx(fmt, infinite=False):
    ground, water, moss = grid()
    props = ('<properties>\n  <property name="title" value="Tiled Check"/>\n'
             '  <property name="lives" type="int" value="3"/>\n'
             '  <property name="gravity" type="float" value="9.5"/>\n'
             '  <property name="hard" type="bool" value="false"/>\n'
             '  <property name="tint" type="color" value="#ff336699"/>\n'
             '  <property name="music" type="file" value="theme.mml"/>\n </properties>')
    if infinite:
        rows = ",\n".join(",".join(str(v) for v in r[:16]) for r in ground[:16] + [[0] * 16])
        layers = (' <layer id="1" name="ground" width="16" height="16">\n  <data encoding="csv">\n'
                  '   <chunk x="0" y="0" width="16" height="16">\n' + rows + "\n   </chunk>\n  </data>\n </layer>")
        nextid = 2
    else:
        layers = (
            ' <imagelayer id="1" name="sky" offsetx="0" offsety="-8" parallaxx="0.5" parallaxy="0" repeatx="1">\n'
            '  <image source="sky.png" width="64" height="48"/>\n </imagelayer>\n'
            ' <group id="2" name="world" class="level">\n'
            f'  <layer id="3" name="ground" width="{W}" height="{H}">\n   {data(ground, fmt)}\n  </layer>\n'
            f'  <layer id="4" name="water" width="{W}" height="{H}" opacity="0.8" offsetx="0" offsety="2">\n'
            f'   {data(water, fmt)}\n  </layer>\n </group>\n'
            ' <objectgroup id="5" name="things" color="#ffaa00">\n'
            '  <object id="1" name="spawn" type="start" x="24" y="192"><point/></object>\n'
            '  <object id="2" name="gem" type="gem" gid="7" x="96" y="144" width="16" height="16"/>\n'
            f'  <object id="3" name="gem" type="gem" gid="{7 | FX}" x="112" y="144" width="16" height="16"/>\n'
            '  <object id="4" name="ball" gid="17" x="160" y="208" width="16" height="16"/>\n'
            '  <object id="5" name="pond" type="zone" x="192" y="200" width="96" height="24">\n'
            '   <properties><property name="kind" value="swim"/><property name="depth" type="int" value="2"/>'
            '<property name="next" type="object" value="6"/></properties>\n  </object>\n'
            '  <object id="6" name="exit" type="door" x="440" y="176" width="16" height="32"/>\n'
            '  <object id="7" name="hill" x="300" y="100"><polygon points="0,0 20,-10 40,0"/></object>\n'
            '  <object id="8" name="cloud" x="50" y="20" width="30" height="12"><ellipse/></object>\n'
            '  <object id="9" name="hello" x="10" y="60" width="80" height="16"><text wrap="1">Hello</text></object>\n'
            '  <object id="10" name="hidden" x="0" y="0" width="8" height="8" visible="0"/>\n'
            ' </objectgroup>\n'
            f' <layer id="6" name="moss" width="{W}" height="{H}">\n'
            '  <properties><property name="above" type="bool" value="true"/></properties>\n'
            f'  {data(moss, fmt)}\n </layer>')
        nextid = 7
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            f'<map version="1.10" tiledversion="1.12.2" class="level" orientation="orthogonal" renderorder="right-down" '
            f'width="{16 if infinite else W}" height="{16 if infinite else H}" tilewidth="16" tileheight="16" '
            f'infinite="{1 if infinite else 0}" backgroundcolor="#ffffff" nextlayerid="{nextid}" nextobjectid="11">\n'
            f' {props}\n'
            ' <tileset firstgid="1" source="stones.tsj"/>\n'
            ' <tileset firstgid="17" name="items" tilewidth="16" tileheight="16" tilecount="2" columns="2">\n'
            '  <image source="items.png" width="32" height="16"/>\n'
            '  <tile id="1" type="chest"><properties><property name="loot" value="key"/></properties></tile>\n'
            ' </tileset>\n' + layers + "\n</map>\n")


def main():
    os.makedirs(SRC, exist_ok=True)
    art()
    with open(os.path.join(SRC, "stones.tsx"), "w") as f:
        f.write(tileset())
    for fmt in ("csv", "base64", "zlib", "gzip", "zstd"):
        with open(os.path.join(SRC, f"level_{fmt}.tmx"), "w") as f:
            f.write(tmx(fmt))
    with open(os.path.join(SRC, "endless.tmx"), "w") as f:
        f.write(tmx("csv", infinite=True))
    tiled = os.environ.get("TILED") or shutil.which("tiled")
    if not tiled:
        print("mktiled.py: no Tiled (set TILED): only the sources were written")
        return
    os.makedirs(OUT, exist_ok=True)
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
    run = lambda *a: subprocess.run([tiled, *a], check=True, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    # the tileset first, as a .tsj beside the maps' sources (they name it), then the maps
    run("--export-tileset", "json", os.path.join(SRC, "stones.tsx"), os.path.join(SRC, "stones.tsj"))
    for name in ["level_csv", "level_base64", "level_zlib", "level_gzip", "level_zstd", "endless"]:
        # beside the pictures, so that Tiled writes their names as they are, then moved
        run("--export-map", "json", os.path.join(SRC, name + ".tmx"), os.path.join(SRC, name + ".tmj"))
        shutil.move(os.path.join(SRC, name + ".tmj"), os.path.join(OUT, name + ".tmj"))
    for pic in ("stones.tsj", "stones.png", "items.png", "sky.png"):
        shutil.copy(os.path.join(SRC, pic), os.path.join(OUT, pic))
    print("mktiled.py: exported with", tiled)


if __name__ == "__main__":
    sys.exit(main())
