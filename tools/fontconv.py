#!/usr/bin/env python3
"""Convert assets/fonts/*.font into assets/gen/fonts.c.

Source format (one glyph per block):

    -- comment
    name std          font name (C symbol ui_font_<name>)
    height 14         rows per glyph
    ascent 11         rows above the baseline
    leading 2         extra blank rows between lines
    spacing 1         blank columns after each glyph
    : A @1            glyph 'A'; its first listed row is row 1 (default 0)
    ...#...           rows: '#' ink, '.' paper; all rows the same width
    : space w4        glyph with no ink and width 4 ('space' = ' ')

Derived fonts (not drawn by hand):
    bold  = std with every stroke doubled to the right (width + 1)
    large = small scaled 2x with EPX/Scale2x edge smoothing

Usage: tools/fontconv.py            (regenerates assets/gen/fonts.c)
       tools/fontconv.py --check    (exit 1 if the generated file is out of date)
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "assets" / "fonts"
OUT = ROOT / "assets" / "gen" / "fonts.c"

FIRST, LAST = 32, 126


class Font:
    def __init__(self, name, height, ascent, leading, spacing):
        self.name, self.height, self.ascent = name, height, ascent
        self.leading, self.spacing = leading, spacing
        self.glyphs = {}  # code -> list of rows (strings of '#'/'.'), each `height` long


def parse(path):
    hdr, glyphs, cur = {}, {}, None
    for n, raw in enumerate(path.read_text().splitlines(), 1):
        line = raw.strip()
        where = f"{path.name}:{n}"
        if not line or line.startswith("--"):
            cur = None if not line else cur
            continue
        if line.startswith(": "):
            toks = line.split()
            ch = toks[1]
            code = 32 if ch == "space" else int(ch, 16) if ch.startswith("0x") else ord(ch)
            if len(ch) != 1 and ch != "space" and not ch.startswith("0x"):
                sys.exit(f"{where}: bad glyph name {ch!r}")
            if code in glyphs:
                sys.exit(f"{where}: duplicate glyph {ch!r}")
            start, width = 0, None
            for t in toks[2:]:
                if t.startswith("@"):
                    start = int(t[1:])
                elif t.startswith("w"):
                    width = int(t[1:])
                else:
                    sys.exit(f"{where}: bad option {t!r}")
            cur = {"start": start, "width": width, "rows": [], "where": where}
            glyphs[code] = cur
            continue
        if set(line) <= {"#", "."} and cur is not None:
            cur["rows"].append(line)
            continue
        key, _, val = line.partition(" ")
        if key in ("name", "height", "ascent", "leading", "spacing") and cur is None:
            hdr[key] = val.strip() if key == "name" else int(val)
            continue
        sys.exit(f"{where}: cannot parse {raw!r}")

    font = Font(hdr["name"], hdr["height"], hdr["ascent"], hdr["leading"], hdr["spacing"])
    for code, g in glyphs.items():
        rows = g["rows"]
        width = g["width"] if g["width"] is not None else (len(rows[0]) if rows else 0)
        if any(len(r) != width for r in rows):
            sys.exit(f"{g['where']}: rows of glyph {chr(code)!r} differ in width")
        if g["start"] + len(rows) > font.height:
            sys.exit(f"{g['where']}: glyph {chr(code)!r} runs past height {font.height}")
        full = ["." * width] * font.height
        full[g["start"]:g["start"] + len(rows)] = rows
        font.glyphs[code] = full
    missing = [chr(c) for c in range(FIRST, LAST + 1) if c not in font.glyphs]
    if missing:
        sys.exit(f"{path.name}: missing glyphs {''.join(missing)!r}")
    return font


def embolden(src, name):
    f = Font(name, src.height, src.ascent, src.leading, src.spacing)
    for code, rows in src.glyphs.items():
        if code == 32:
            f.glyphs[code] = ["." * (len(rows[0]) + 1)] * src.height
            continue
        out = []
        for r in rows:
            r = r + "."
            out.append("".join("#" if r[i] == "#" or (i > 0 and r[i - 1] == "#") else "."
                               for i in range(len(r))))
        f.glyphs[code] = out
    return f


def scale2x(src, name):
    """EPX / Scale2x: doubles size and rounds off diagonal staircases."""
    f = Font(name, src.height * 2, src.ascent * 2, src.leading * 2, src.spacing * 2)
    for code, rows in src.glyphs.items():
        h, w = len(rows), len(rows[0])

        def px(x, y):
            return rows[y][x] if 0 <= x < w and 0 <= y < h else "."

        out = [[None] * (w * 2) for _ in range(h * 2)]
        for y in range(h):
            for x in range(w):
                p = px(x, y)
                a, b, c, d = px(x, y - 1), px(x + 1, y), px(x - 1, y), px(x, y + 1)
                e = [p, p, p, p]
                if c == a and c != d and a != b:
                    e[0] = a
                if a == b and a != c and b != d:
                    e[1] = b
                if d == c and d != b and c != a:
                    e[2] = c
                if b == d and b != a and d != c:
                    e[3] = d
                out[2 * y][2 * x], out[2 * y][2 * x + 1] = e[0], e[1]
                out[2 * y + 1][2 * x], out[2 * y + 1][2 * x + 1] = e[2], e[3]
        f.glyphs[code] = ["".join(r) for r in out]
    return f


def emit(fonts):
    lines = [
        "/* Generated by tools/fontconv.py from assets/fonts/. Do not edit. */",
        '#include "ui/font.h"',
        "",
    ]
    for f in fonts:
        bits, table = [], []
        for code in range(FIRST, LAST + 1):
            rows = f.glyphs[code]
            w = len(rows[0])
            stride = (w + 7) // 8
            table.append((len(bits), w, w + f.spacing, chr(code)))
            for r in rows:
                for b in range(stride):
                    v = 0
                    for i in range(8):
                        x = b * 8 + i
                        if x < w and r[x] == "#":
                            v |= 0x80 >> i
                    bits.append(v)
        if len(bits) > 0xFFFF:
            sys.exit(f"font {f.name} too large for 16-bit offsets")
        lines.append(f"static const uint8_t s_{f.name}_bits[{len(bits)}] = {{")
        for i in range(0, len(bits), 16):
            lines.append("    " + ", ".join(f"0x{v:02x}" for v in bits[i:i + 16]) + ",")
        lines.append("};")
        lines.append("")
        lines.append(f"static const ui_glyph_t s_{f.name}_glyphs[{len(table)}] = {{")
        for off, w, adv, ch in table:
            esc = {"\\": "backslash", "*": "star", "/": "slash"}.get(ch, ch)
            lines.append(f"    {{{off}, {w}, {adv}}}, /* {esc} */")
        lines.append("};")
        lines.append("")
        lines.append(f"const ui_font_t ui_font_{f.name} = {{")
        lines.append(f'    .name = "{f.name}",')
        lines.append(f"    .height = {f.height},")
        lines.append(f"    .ascent = {f.ascent},")
        hrows = [i for i, r in enumerate(f.glyphs[ord("H")]) if "#" in r]
        lines.append(f"    .cap_height = {hrows[-1] - hrows[0] + 1},")
        lines.append(f"    .line_height = {f.height + f.leading},")
        lines.append(f"    .first = {FIRST},")
        lines.append(f"    .count = {LAST - FIRST + 1},")
        lines.append(f"    .glyphs = s_{f.name}_glyphs,")
        lines.append(f"    .bits = s_{f.name}_bits,")
        lines.append("};")
        lines.append("")
    return "\n".join(lines)


def main():
    std = parse(SRC / "std.font")
    small = parse(SRC / "small.font")
    term = parse(SRC / "term.font")
    text = emit([std, embolden(std, "bold"), small, scale2x(small, "large"), term])
    if "--check" in sys.argv:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit(f"{OUT.relative_to(ROOT)} is out of date; run tools/fontconv.py")
        return
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text)
    print(f"wrote {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
