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
    gap 1             blank rows between an accent and the letter under it (default 1)
    mono 1            a monospaced font: nothing is built wider than a cell (no letters
                      joined from two glyphs, no stroke letters; those fall back)
    : mark:acute @1   an accent, for small letters (x-height): its rows as placed
    : mark:acute:cap  the same accent for capitals and tall letters (b d h k l)
    : mark:ring:cap @0 touch   an accent that sits right on the letter (no gap)

Accented letters (U+00C0-U+017F, Ș ș Ț ț) a font doesn't draw are built from their base
letter and the font's marks: grave acute circumflex tilde macron breve dot diaeresis ring
dblacute caron (above), cedilla ogonek commabelow (below). A capital or tall letter too
high for its accent and the gap is made shorter by dropping rows that repeat (its
straight sides), so line spacing never changes. í ì î ï ĵ use the letter without its dot;
ď ľ ť Ľ take an apostrophe after the letter, as they are printed; ķ ļ ņ ŗ Ķ Ļ Ņ Ŗ Ģ take
a comma below and ģ an accent above. Also built when not drawn: Ĳ ĳ Ŀ ŀ ŉ Đ (as Ð), the
spacing accents ´ ¨ ¯ ¸, the no-break and soft hyphen, – — …, and in a font with
`sup term` the superscripts ¹ ² ³ and fractions ¼ ½ ¾ from the term font's digits.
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
            if ch.startswith("mark:"):
                code = ch  # an accent: kept apart from the characters
            elif ch == "space":
                code = 32
            elif ch.startswith("0x") or ch.startswith("U+"):
                code = int(ch[2:], 16)
            elif len(ch) == 1:
                code = ord(ch)
            else:
                sys.exit(f"{where}: bad glyph name {ch!r}")
            if code in glyphs:
                sys.exit(f"{where}: duplicate glyph {ch!r}")
            start, width, touch = 0, None, False
            for t in toks[2:]:
                if t.startswith("@"):
                    start = int(t[1:])
                elif t.startswith("w"):
                    width = int(t[1:])
                elif t == "touch" and isinstance(code, str):
                    touch = True
                else:
                    sys.exit(f"{where}: bad option {t!r}")
            cur = {"start": start, "width": width, "rows": [], "where": where, "touch": touch}
            glyphs[code] = cur
            continue
        if set(line) <= {"#", "."} and cur is not None:
            cur["rows"].append(line)
            continue
        key, _, val = line.partition(" ")
        if key in ("name", "height", "ascent", "leading", "spacing", "gap", "sup", "mono") and cur is None:
            hdr[key] = val.strip() if key in ("name", "sup") else int(val)
            continue
        sys.exit(f"{where}: cannot parse {raw!r}")

    font = Font(hdr["name"], hdr["height"], hdr["ascent"], hdr["leading"], hdr["spacing"])
    font.gap = hdr.get("gap", 1)
    font.mono = bool(hdr.get("mono", 0))
    font.sup = hdr.get("sup")
    font.marks = {}
    font.touch = set()
    for code, g in glyphs.items():
        rows = g["rows"]
        width = g["width"] if g["width"] is not None else (len(rows[0]) if rows else 0)
        if any(len(r) != width for r in rows):
            sys.exit(f"{g['where']}: rows of glyph {chr(code)!r} differ in width")
        if g["start"] + len(rows) > font.height:
            sys.exit(f"{g['where']}: glyph {chr(code)!r} runs past height {font.height}")
        full = ["." * width] * font.height
        full[g["start"]:g["start"] + len(rows)] = rows
        if isinstance(code, str):
            font.marks[code[5:]] = full
            if g["touch"]:
                font.touch.add(code[5:])
        else:
            font.glyphs[code] = full
    missing = [chr(c) for c in range(FIRST, LAST + 1) if c not in font.glyphs]
    if missing:
        sys.exit(f"{path.name}: missing glyphs {''.join(missing)!r}")
    if 0xFFFD not in font.glyphs:
        font.glyphs[0xFFFD] = box(font)
    return font


# ---- Building accented letters -------------------------------------------------------------

MARKS = {0x300: "grave", 0x301: "acute", 0x302: "circumflex", 0x303: "tilde", 0x304: "macron",
         0x306: "breve", 0x307: "dot", 0x308: "diaeresis", 0x30A: "ring", 0x30B: "dblacute",
         0x30C: "caron", 0x327: "cedilla", 0x328: "ogonek", 0x326: "commabelow"}
BELOW = {"cedilla", "ogonek", "commabelow"}
COMPOSE = (list(range(0xC0, 0x180)) + [0x218, 0x219, 0x21A, 0x21B]
           # Greek with tonos or dialytika; Cyrillic Ѐ Ё Ѓ Ї Ќ Ѝ Ў Й and their small letters
           + [0x386, 0x388, 0x389, 0x38A, 0x38C, 0x38E, 0x38F, 0x3AA, 0x3AB, 0x3AC, 0x3AD,
              0x3AE, 0x3AF, 0x3CA, 0x3CB, 0x3CC, 0x3CD, 0x3CE]
           + [0x400, 0x401, 0x403, 0x407, 0x40C, 0x40D, 0x40E, 0x419, 0x439, 0x450, 0x451,
              0x453, 0x457, 0x45C, 0x45D, 0x45E])

# Greek and Cyrillic letters that look like another letter the font draws, used when the
# font doesn't draw them itself (Greek Alpha = A, Cyrillic Ge = Greek Gamma...).
ALIASES = {
    0x391: "A", 0x392: "B", 0x395: "E", 0x396: "Z", 0x397: "H", 0x399: "I", 0x39A: "K",
    0x39C: "M", 0x39D: "N", 0x39F: "O", 0x3A1: "P", 0x3A4: "T", 0x3A5: "Y", 0x3A7: "X",
    0x3BA: 0x138, 0x3BC: 0xB5, 0x3BD: "v", 0x3BF: "o", 0x37E: ";", 0x387: 0xB7,
    0x405: "S", 0x406: "I", 0x408: "J", 0x410: "A", 0x412: "B", 0x413: 0x393, 0x415: "E",
    0x41A: "K", 0x41C: "M", 0x41D: "H", 0x41E: "O", 0x41F: 0x3A0, 0x420: "P", 0x421: "C",
    0x422: "T", 0x424: 0x3A6, 0x425: "X", 0x4C0: "I",
    0x430: "a", 0x435: "e", 0x43E: "o", 0x440: "p", 0x441: "c", 0x443: "y", 0x445: "x",
    0x455: "s", 0x456: "i", 0x458: "j",
}


def aliases(font):
    """Adds the look-alike letters (ALIASES) a font doesn't draw."""
    for cp, like in ALIASES.items():
        src = ord(like) if isinstance(like, str) else like
        if cp not in font.glyphs and src in font.glyphs:
            font.glyphs[cp] = font.glyphs[src]


def blank(font, w):
    return ["." * w] * font.height


def overlay(rows, mark, x):
    """rows with mark's ink drawn in at column x (rows widened if needed)."""
    w = max(len(rows[0]), x + len(mark[0]))
    out = []
    for r, m in zip(rows, mark):
        r = list(r.ljust(w, "."))
        for i, c in enumerate(m):
            if c == "#":
                r[x + i] = "#"
        out.append("".join(r))
    return out


def shift_right(rows, n):
    return ["." * n + r for r in rows]


def join(font, *parts, gap=1):
    """Glyphs side by side with gap blank columns between."""
    out = parts[0]
    for p in parts[1:]:
        out = [a + "." * gap + b for a, b in zip(out, p)]
    return out


def squash(rows, top_needed):
    """rows with the ink's top moved down to top_needed by dropping rows that repeat."""
    ink = ink_rows(rows)
    top, bot = ink[0], ink[-1]
    k = top_needed - top
    if k <= 0:
        return rows
    body = rows[top:bot + 1]
    for _ in range(k):
        # The longest run of equal rows (not the first or last row), nearest the middle.
        best, bi = None, None
        i = 1
        while i < len(body) - 1:
            j = i
            while j + 1 < len(body) - 1 and body[j + 1] == body[i]:
                j += 1
            n = j - i + 1
            mid = abs((i + j) / 2 - len(body) / 2)
            if n >= 2 and (best is None or (n, -mid) > best):
                best, bi = (n, -mid), (i + j) // 2
            i = j + 1
        if bi is None:  # nothing repeats: drop the row most like the one below it
            diff = [sum(a != b for a, b in zip(body[i], body[i + 1])) for i in range(1, len(body) - 1)]
            bi = 1 + diff.index(min(diff))
        del body[bi]
    w = len(rows[0])
    return ["." * w] * (top + k) + body + rows[bot + 1:]


def dotless(font, base):
    """'i' or 'j' without its dot: the ink above the x-height removed."""
    xtop = ink_rows(font.glyphs[ord("x")])[0]
    rows = font.glyphs[ord(base)]
    return ["." * len(r) if y < xtop else r for y, r in enumerate(rows)]


def place(font, base, mark, name, touch=False):
    """base (rows) with the mark called name added."""
    bw, mw = len(base[0]), len(mark[0])
    w = max(bw, mw)
    base = shift_right(base, (w - bw) // 2) if w > bw else base
    base = [r.ljust(w, ".") for r in base]
    if name == "ogonek":
        x = w - mw
    else:
        x = (w - mw + 1) // 2 if (w - mw) % 2 and name in ("acute", "dblacute") else (w - mw) // 2
    if name not in BELOW:
        need = ink_rows(mark)[-1] + 1 + (0 if touch else font.gap)
        base = squash(base, need)
    return overlay(base, mark, x)


def compose(font):
    """Adds the built glyphs a font doesn't draw."""
    g = font.glyphs
    xtop = ink_rows(g[ord("x")])[0]

    def mark_for(name, base_rows):
        """(the mark's rows, whether it touches) for a letter."""
        tall = name not in BELOW and ink_rows(base_rows)[0] < xtop
        key = name + ":cap" if tall and name + ":cap" in font.marks else name
        if key not in font.marks:
            sys.exit(f"{font.name}: no mark {name!r}")
        return font.marks[key], key in font.touch

    def add(cp, rows):
        if cp not in g:
            g[cp] = rows

    for cp in COMPOSE:
        if cp in g:
            continue
        d = unicodedata.decomposition(chr(cp)).split()
        if len(d) != 2 or d[0].startswith("<"):
            continue
        base, mk = chr(int(d[0], 16)), int(d[1], 16)
        if mk not in MARKS or ord(base) not in g:
            continue
        name = MARKS[mk]
        if name == "acute" and 0x386 <= cp <= 0x38F and not font.mono:
            # Greek capitals take the tonos before the letter, at its top, as printed.
            m = font.marks.get("acute:cap", font.marks["acute"])
            cols = [i for i in range(len(m[0])) if any(r[i] == "#" for r in m)]
            add(cp, join(font, [r[cols[0]:cols[-1] + 1] for r in m], g[ord(base)], gap=0))
            continue
        if name == "caron" and base in "dltL" and not font.mono:  # an apostrophe after it
            add(cp, join(font, g[ord(base)], g[ord("'")]))
            continue
        if name == "cedilla" and base in "klnrKLNRG":
            name = "commabelow"
        if name == "cedilla" and base == "g":
            name = "acute"
        dl = {"i": "i", "j": "j", "\u0456": "i", "\u0458": "j"}.get(base)  # і ј too
        rows = dotless(font, dl) if dl and name not in BELOW else g[ord(base)]
        m, touch = mark_for(name, rows)
        add(cp, place(font, rows, m, name, touch))
    if not font.mono:
        strokes(font)

    add(0x0131, dotless(font, "i"))
    add(0x0237, dotless(font, "j"))
    if not font.mono:
        add(0x0132, join(font, g[ord("I")], g[ord("J")]))
        add(0x0133, join(font, g[ord("i")], g[ord("j")]))
        if 0x00B7 in g:
            add(0x013F, join(font, g[ord("L")], g[0xB7], gap=0))
            add(0x0140, join(font, g[ord("l")], g[0xB7]))
        add(0x0149, join(font, g[ord("'")], g[ord("n")]))
    if 0x00D0 in g:
        add(0x0110, g[0xD0])
    add(0x00A0, g[32])
    add(0x00AD, g[ord("-")])
    for cp, name in ((0xB4, "acute"), (0xA8, "diaeresis"), (0xAF, "macron"), (0xB8, "cedilla")):
        m = font.marks.get(name)
        if m:
            cols = [i for i in range(len(m[0])) if any(r[i] == "#" for r in m)]
            add(cp, [r[cols[0]:cols[-1] + 1] for r in m])
    dash = g[ord("-")]
    row = ink_rows(dash)[0]
    for cp, like in ((0x2013, "n"), (0x2014, "M")):
        w = len(g[ord(like)][0])
        add(cp, ["#" * w if y == row else "." * w for y in range(font.height)])
    if not font.mono:
        add(0x2026, join(font, g[ord(".")], g[ord(".")], g[ord(".")], gap=1))


def line(rows, y0, x0, y1, x1):
    """rows with a one-pixel line drawn from (x0, y0) to (x1, y1), clipped."""
    r = [list(x) for x in rows]
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(n + 1):
        x, y = x0 + round((x1 - x0) * i / n), y0 + round((y1 - y0) * i / n)
        if 0 <= y < len(r) and 0 <= x < len(r[0]):
            r[y][x] = "#"
    return ["".join(x) for x in r]


def stem_col(rows):
    """The column with the most ink."""
    w = len(rows[0])
    return max(range(w), key=lambda x: sum(r[x] == "#" for r in rows))


def pad(rows, left=0, right=0):
    return ["." * left + r + "." * right for r in rows]


def strokes(font):
    """Letters with a stroke through them, built from their base when not drawn."""
    g = font.glyphs

    def add(cp, rows):
        if cp not in g:
            g[cp] = rows

    D = pad(g[ord("D")], left=1)
    ir = ink_rows(D)
    mid = (ir[0] + ir[-1]) // 2
    add(0x00D0, line(D, mid, 0, mid, 2))
    add(0x0110, g[0x00D0])
    d = g[ord("d")]
    t = ink_rows(d)[0]
    sc = max(x for x in range(len(d[0])) if d[t][x] == "#")
    d = pad(d, right=1 if sc + 1 >= len(d[0]) else 0)
    add(0x0111, line(d, t + 1, sc - 1, t + 1, sc + 1))
    h = pad(g[ord("h")], left=1)
    t = ink_rows(h)[0]
    add(0x0127, line(h, t + 1, 0, t + 1, 2))
    H = pad(g[ord("H")], left=1, right=1)
    t = ink_rows(H)[0]
    add(0x0126, line(H, t + 2, 0, t + 2, len(H[0]) - 1))
    T = g[ord("T")]
    ir = ink_rows(T)
    c = stem_col(T)
    add(0x0166, line(T, (ir[0] + ir[-1] + 1) // 2, c - 1, (ir[0] + ir[-1] + 1) // 2, c + 1))
    tt = g[ord("t")]
    c = stem_col(tt)
    cross = max(range(len(tt)), key=lambda y: tt[y].count("#"))
    tt = pad(tt, right=1 if c + 1 >= len(tt[0]) else 0)
    add(0x0167, line(tt, cross + 2, c - 1, cross + 2, c + 1))
    for cp, base in ((0x0141, "L"), (0x0142, "l")):
        rows = pad(g[ord(base)], left=1, right=1 if base == "l" else 0)
        ir = ink_rows(rows)
        y = (ir[0] + ir[-1]) // 2 + 1
        add(cp, line(rows, y + 1, 0, y - 1, 2))
    ext = 1 if font.height >= 12 else 0  # the slash pokes out only in the bigger fonts
    for cp, base in ((0x00D8, "O"), (0x00F8, "o")):
        rows = g[ord(base)]
        ir = ink_rows(rows)
        add(cp, line(rows, ir[-1] + ext, 0, ir[0] - ext, len(rows[0]) - 1))


def add_sup(font, term):
    """Superscript digits and fractions from the term font's digits (rows 1-5)."""
    g = font.glyphs
    t0 = ink_rows(term.glyphs[ord("1")])[0]

    def digit(c, top):
        rows = term.glyphs[ord(c)]
        w = len(rows[0])
        out = ["." * w] * font.height
        for y, r in enumerate(rows):
            if "#" in r and 0 <= top + y - t0 < font.height:
                out[top + y - t0] = r
        return out

    for cp, c in ((0xB9, "1"), (0xB2, "2"), (0xB3, "3")):
        if cp not in g:
            g[cp] = digit(c, 1)
    base_row = font.ascent - 1
    for cp, a, b in ((0xBC, "1", "4"), (0xBD, "1", "2"), (0xBE, "3", "4")):
        if cp in g:
            continue
        num, den = digit(a, 1), digit(b, base_row - 4)
        w = 9
        rows = ["." * w] * font.height
        rows = overlay(rows, num, 0)
        rows = overlay(rows, den, 6)
        r = [list(x) for x in rows]
        for y in range(1, base_row + 1):  # the slash, bottom left to top right
            x = 3 + round((base_row - y) * 2 / (base_row - 1))
            r[y][x] = "#"
        g[cp] = ["".join(x) for x in r]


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
    0x00D0: "D", 0x0110: "D", 0x0111: "d", 0x0126: "H", 0x0127: "h", 0x0131: "i", 0x0141: "L",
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
    for cp in list(range(0xA0, 0x250)) + list(range(0x370, 0x530)) + list(range(0x1E00, 0x1F00)):
        b = cp
        while True:
            d = unicodedata.decomposition(chr(b)).split()
            if not d or d[0].startswith("<"):
                break
            b = int(d[0], 16)
        if b != cp and (b < 0x250 or 0x370 <= b < 0x530):
            out[cp] = b
        d = unicodedata.decomposition(chr(cp)).split()  # ¹ -> 1, ª -> a, ſ -> s
        if cp not in out and len(d) == 2 and d[0] in ("<super>", "<compat>") and int(d[1], 16) < 0x80:
            out[cp] = int(d[1], 16)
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
    for f in (std, small, term):
        if f.sup == "term":
            add_sup(f, term)
        aliases(f)
        if f.marks:
            compose(f)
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
