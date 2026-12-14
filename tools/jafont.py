#!/usr/bin/env python3
"""
jafont.py: makes assets/fonts/ja/ja.font, the Japanese characters of every UI font, from BDF files.

    python3 tools/jafont.py M+_DIR SHINONOME_DIR

M+_DIR: fonts_j/ of "M+ BITMAP FONTS" 2.2.4 (COZ): 10 and 12 dots.
SHINONOME_DIR: bdf/ of the Shinonome fonts 0.9.11: 16 dots. Their licences: assets/fonts/ja/README.md.
The BDF files are not kept here; the result is, so builds need no Python.

The file (little endian; read in place by ui/font_ja.c):
    "JAF1", u16 characters, u16 sizes
    per size: u8 width, u8 height, u8 rows above the baseline, u8 0, u32 offset of its bitmaps
    u16 code points, sorted (padded to 4 bytes)
    bitmaps: per character height rows of (width + 7) / 8 bytes, MSB first
Characters the UI fonts draw themselves (ASCII, Greek, Cyrillic, accents) are left out.
"""
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "assets/fonts/ja/ja.font"
# JIS characters that programs write as either of two code points.
ALIAS = {0x301C: 0xFF5E, 0x2016: 0x2225, 0x2212: 0xFF0D, 0xA2: 0xFFE0, 0xA3: 0xFFE1, 0xAC: 0xFFE2}


def jis_to_unicode(code):
    """A JIS X 0208 code (as a BDF's ENCODING) as a code point, or None."""
    hi, lo = code >> 8, code & 0xFF
    if not (0x21 <= hi <= 0x7E and 0x21 <= lo <= 0x7E):
        return None
    try:
        return ord(bytes((hi | 0x80, lo | 0x80)).decode("euc_jp"))
    except (UnicodeDecodeError, TypeError):
        return None


def read_bdf(path, width):
    """{code point: rows as integers of `width` bits}, height, ascent."""
    text = Path(path).read_bytes().decode("latin-1")
    _, bh, _, by = map(int, re.search(r"^FONTBOUNDINGBOX (\S+) (\S+) (\S+) (\S+)", text, re.M).groups())
    ascent = bh + by
    out = {}
    for m in re.finditer(r"^ENCODING (\d+)\n(.*?)^BITMAP\n(.*?)^ENDCHAR", text, re.M | re.S):
        cp = jis_to_unicode(int(m.group(1)))
        if cp is None:
            continue
        w, h, x, y = map(int, re.search(r"^BBX (\S+) (\S+) (\S+) (\S+)", m.group(2), re.M).groups())
        rows = [0] * bh
        for i, line in enumerate(m.group(3).split()):
            v = int(line, 16) >> (len(line) * 4 - w)  # w bits
            shift = width - x - w
            at = ascent - y - h + i
            if v and 0 <= at < bh:
                rows[at] = (v << shift if shift >= 0 else v >> -shift) & ((1 << width) - 1)
        out[cp] = rows
    return out, bh, ascent


def bold(rows, width):
    """A heavier one: each dot also to its right, except where that would close a one-dot gap."""
    out = []
    for r in rows:
        more = (r >> 1) & ~r
        out.append((r | (more & ~(r << 1))) & ((1 << width) - 1))
    return out


def wanted(cp):
    return not (cp < 0x250 or 0x370 <= cp <= 0x52F)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    mplus, shin = Path(sys.argv[1]), Path(sys.argv[2])
    s10 = read_bdf(mplus / "mplus_j10r.bdf", 10)
    s12 = read_bdf(mplus / "mplus_j12r.bdf", 12)
    s16 = read_bdf(shin / "shnmk16.bdf", 16)
    s12b = ({c: bold(r, 12) for c, r in s12[0].items()}, s12[1], s12[2])
    fonts = [(10, s10), (12, s12), (12, s12b), (16, s16)]
    for _, (g, _, _) in fonts:
        for a, b in ALIAS.items():
            if a in g or b in g:
                g.setdefault(a, g.get(b))
                g.setdefault(b, g.get(a))
    codes = sorted(c for c in set(s12[0]) & set(s10[0]) if wanted(c) and c < 0x10000)
    missing = [c for c in codes if c not in s16[0]]
    if len(missing) > 8:
        sys.exit(f"the 16-dot font lacks {len(missing)} characters")
    head = 8 + 8 * len(fonts)
    table = struct.pack(f"<{len(codes)}H", *codes)
    table += b"\0" * (-len(table) % 4)
    at = head + len(table)
    sizes, bitmaps = b"", b""
    for w, (g, h, ascent) in fonts:
        stride = (w + 7) // 8
        data = b"".join(
            (r << (stride * 8 - w)).to_bytes(stride, "big") for c in codes for r in g.get(c, [0] * h))
        sizes += struct.pack("<BBBBI", w, h, ascent, 0, at + len(bitmaps))
        bitmaps += data
    OUT.write_bytes(b"JAF1" + struct.pack("<HH", len(codes), len(fonts)) + sizes + table + bitmaps)
    print(f"{OUT.relative_to(ROOT)}: {len(codes)} characters, {OUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
