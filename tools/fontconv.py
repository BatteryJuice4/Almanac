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
    : é               any character by itself, or by number: U+00E9 (0xE9 also works)
    ...#...           rows: '#' ink, '.' paper; all rows the same width
    : space w4        glyph with no ink and width 4 ('space' = ' ')

Every font must draw ASCII 32-126. A font that draws no U+FFFD gets a hollow box the
width of its 'n' and the height of its capitals: what the OS draws for a character the
font lacks and whose letter without accents (the table ui_font_bases, made from Python's
Unicode data) it lacks too.

Derived fonts (not drawn by hand):
    bold  = std with every stroke doubled to the right (width + 1)
    large = small scaled 2x with EPX/Scale2x edge smoothing

Usage: tools/fontconv.py            (regenerates assets/gen/fonts.c)
       tools/fontconv.py --check    (exit 1 if the generated file is out of date)
"""

import sys
import unicodedata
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
            if ch == "space":
                code = 32
            elif ch.startswith("0x") or ch.startswith("U+"):
                code = int(ch[2:], 16)
            elif len(ch) == 1:
                code = ord(ch)
            else:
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
    if 0xFFFD not in font.glyphs:
        font.glyphs[0xFFFD] = box(font)
    return font


def ink_rows(rows):
    return [i for i, r in enumerate(rows) if "#" in r]


def box(font):
    """A hollow box: as wide as 'n', as tall as the capitals."""
    w = len(font.glyphs[ord("n")][0])
    hr = ink_rows(font.glyphs[ord("H")])
    top, bot = hr[0], hr[-1]
    rows = []
    for y in range(font.height):
        if y == top or y == bot:
            rows.append("#" * w)
        elif top < y < bot:
            rows.append("#" + "." * (w - 2) + "#")
        else:
            rows.append("." * w)
    return rows


# Letters whose base Unicode doesn't give by decomposition, and punctuation with a plain
# ASCII stand-in.
EXTRA_BASES = {
    0x0110: "D", 0x0111: "d", 0x0126: "H", 0x0127: "h", 0x0131: "i", 0x0141: "L",
    0x0142: "l", 0x0166: "T", 0x0167: "t", 0x00D8: "O", 0x00F8: "o", 0x0180: "b",
    0x0197: "I", 0x01B5: "Z", 0x01B6: "z", 0x0192: "f", 0x00A0: " ", 0x2007: " ",
    0x202F: " ", 0x2009: " ", 0x200A: " ", 0x2002: " ", 0x2003: " ",
    0x2018: "'", 0x2019: "'", 0x201A: "'", 0x201B: "'", 0x2032: "'", 0x02BC: "'",
    0x201C: '"', 0x201D: '"', 0x201E: '"', 0x201F: '"', 0x2033: '"',
    0x2010: "-", 0x2011: "-", 0x2012: "-", 0x2013: "-", 0x2014: "-", 0x2015: "-",
    0x2212: "-", 0x2039: "<", 0x203A: ">", 0x00AB: "<", 0x00BB: ">", 0x00D7: "x",
}


def bases():
    """(code point, base) for the Latin letters with accents, and EXTRA_BASES."""
    out = {}
    for cp in list(range(0xA0, 0x250)) + list(range(0x1E00, 0x1F00)):
        b = cp
        while True:
            d = unicodedata.decomposition(chr(b)).split()
            if not d or d[0].startswith("<"):
                break
            b = int(d[0], 16)
        if b != cp and b < 0x250:
            out[cp] = b
    for cp, ch in EXTRA_BASES.items():
        out[cp] = ord(ch)
    return sorted(out.items())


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
        bits, table, ranges = [], [], []
        for code in sorted(f.glyphs):
            if ranges and ranges[-1][0] + ranges[-1][1] == code:
                ranges[-1][1] += 1
            else:
                ranges.append([code, 1, len(table)])
            rows = f.glyphs[code]
            w = len(rows[0])
            stride = (w + 7) // 8
            table.append((len(bits), w, w + f.spacing, code))
            for r in rows:
                for b in range(stride):
                    v = 0
                    for i in range(8):
                        x = b * 8 + i
                        if x < w and r[x] == "#":
                            v |= 0x80 >> i
                    bits.append(v)
        lines.append(f"static const uint8_t s_{f.name}_bits[{len(bits)}] = {{")
        for i in range(0, len(bits), 16):
            lines.append("    " + ", ".join(f"0x{v:02x}" for v in bits[i:i + 16]) + ",")
        lines.append("};")
        lines.append("")
        lines.append(f"static const ui_glyph_t s_{f.name}_glyphs[{len(table)}] = {{")
        for off, w, adv, code in table:
            ch = chr(code)
            esc = {"\\": "backslash", "*": "star", "/": "slash"}.get(ch, ch)
            if code > 126:
                esc = f"U+{code:04X}"
            lines.append(f"    {{{off}, {w}, {adv}}}, /* {esc} */")
        lines.append("};")
        lines.append("")
        lines.append(f"static const ui_font_range_t s_{f.name}_ranges[{len(ranges)}] = {{")
        for first, count, index in ranges:
            lines.append(f"    {{0x{first:04X}, {count}, {index}}},")
        lines.append("};")
        lines.append("")
        lines.append(f"const ui_font_t ui_font_{f.name} = {{")
        lines.append(f'    .name = "{f.name}",')
        lines.append(f"    .height = {f.height},")
        lines.append(f"    .ascent = {f.ascent},")
        hrows = ink_rows(f.glyphs[ord("H")])
        lines.append(f"    .cap_height = {hrows[-1] - hrows[0] + 1},")
        lines.append(f"    .line_height = {f.height + f.leading},")
        lines.append(f"    .nranges = {len(ranges)},")
        lines.append(f"    .ranges = s_{f.name}_ranges,")
        lines.append(f"    .glyphs = s_{f.name}_glyphs,")
        lines.append(f"    .bits = s_{f.name}_bits,")
        lines.append("};")
        lines.append("")
    tb = bases()
    lines.append(f"const uint16_t ui_font_bases[{len(tb)}][2] = {{")
    for i in range(0, len(tb), 6):
        lines.append("    " + " ".join(f"{{0x{a:04X}, 0x{b:04X}}}," for a, b in tb[i:i + 6]))
    lines.append("};")
    lines.append(f"const int ui_font_nbases = {len(tb)};")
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
