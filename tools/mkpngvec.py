#!/usr/bin/env python3
"""mkpngvec.py: test pictures for os/png.c (tests/unit/test_png.c).

Writes tests/unit/png/*.png with its own small PNG writer (every colour type and bit
depth, every filter type in turn, transparency, IDAT split into several chunks, extra
chunks to skip) and tests/unit/png_vec.h with the grey values each must decode to, at
full size and fitted to a smaller box, worked out here from the pixels themselves.
Run from the repository root; the output is checked in.
"""
import os
import random
import struct
import zlib

OUT = "tests/unit/png"
CH = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}


def chunk(t, data):
    c = struct.pack(">I", len(data)) + t + data
    return c + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def filt(rows, bpp):
    out, prev = b"", bytes(len(rows[0]))
    for y, row in enumerate(rows):
        f = y % 5
        r = bytearray([f])
        for k, v in enumerate(row):
            a = row[k - bpp] if k >= bpp else 0
            b = prev[k]
            c = prev[k - bpp] if k >= bpp else 0
            pred = [0, a, b, (a + b) // 2, paeth(a, b, c)][f]
            r.append((v - pred) & 0xFF)
        out += bytes(r)
        prev = row
    return out


def pack(samples, depth):
    """One row's samples (already per channel) into bytes."""
    if depth == 16:
        return b"".join(struct.pack(">H", s) for s in samples)
    if depth == 8:
        return bytes(samples)
    out, acc, n = bytearray(), 0, 0
    for s in samples:
        acc = acc << depth | s
        n += depth
        if n == 8:
            out.append(acc)
            acc, n = 0, 0
    if n:
        out.append(acc << (8 - n))
    return bytes(out)


def write(name, w, h, ctype, depth, pix, pal=None, trns=None, split=7):
    nch = CH[ctype]
    rows = [pack([s for p in pix[y] for s in (p if isinstance(p, tuple) else (p,))], depth)
            for y in range(h)]
    bits = nch * depth
    data = zlib.compress(filt(rows, max(1, bits // 8)), 9)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, 0))
    png += chunk(b"tEXt", b"Comment\x00made by mkpngvec.py")
    if pal:
        png += chunk(b"PLTE", bytes(v for c in pal for v in c))
    if trns is not None:
        png += chunk(b"tRNS", trns)
    for i in range(0, len(data), split):  # many IDAT chunks
        png += chunk(b"IDAT", data[i:i + split])
    png += chunk(b"IEND", b"")
    with open(os.path.join(OUT, name + ".png"), "wb") as f:
        f.write(png)


def grey(r, g, b, a):
    v = (r * 77 + g * 150 + b * 29) >> 8
    return (v * a + 255 * (255 - a)) // 255


def fit(g, w, h, bw, bh):
    fw, fh = w, h
    if fw > bw or fh > bh:
        if w * bh > h * bw:
            fw, fh = bw, h * bw // w
        else:
            fh, fw = bh, w * bh // h
        fw, fh = max(fw, 1), max(fh, 1)
    s = [[0] * fw for _ in range(fh)]
    n = [[0] * fw for _ in range(fh)]
    for y in range(h):
        for x in range(w):
            s[y * fh // h][x * fw // w] += g[y][x]
            n[y * fh // h][x * fw // w] += 1
    return fw, fh, [s[y][x] // n[y][x] if n[y][x] else 255 for y in range(fh) for x in range(fw)]


def main():
    os.makedirs(OUT, exist_ok=True)
    rnd = random.Random(2026)
    W, H = 13, 7
    cases = []

    def add(name, ctype, depth, pix, g, **kw):
        write(name, W, H, ctype, depth, pix, **kw)
        cases.append((name, W, H, g))

    for d in (1, 2, 4, 8, 16):  # grey
        m = (1 << d) - 1
        pix = [[rnd.randint(0, m) for _ in range(W)] for _ in range(H)]
        g = [[(v >> 8 if d == 16 else v * 255 // m) for v in row] for row in pix]
        g = [[grey(v, v, v, 255) for v in row] for row in g]
        add(f"grey{d}", 0, d, pix, g)
    # grey 8 with a transparent value
    pix = [[rnd.choice((0, 40, 128, 200)) for _ in range(W)] for _ in range(H)]
    g = [[255 if v == 40 else grey(v, v, v, 255) for v in row] for row in pix]
    add("grey8key", 0, 8, pix, g, trns=struct.pack(">H", 40))
    for d in (8, 16):  # RGB
        m = (1 << d) - 1
        pix = [[tuple(rnd.randint(0, m) for _ in range(3)) for _ in range(W)] for _ in range(H)]
        s = (lambda v: v >> 8) if d == 16 else (lambda v: v)
        g = [[grey(s(p[0]), s(p[1]), s(p[2]), 255) for p in row] for row in pix]
        add(f"rgb{d}", 2, d, pix, g)
    # RGB with a transparent colour
    cols = [(10, 200, 30), (255, 0, 0), (0, 0, 255)]
    pix = [[rnd.choice(cols) for _ in range(W)] for _ in range(H)]
    g = [[255 if p == cols[1] else grey(*p, 255) for p in row] for row in pix]
    add("rgb8key", 2, 8, pix, g, trns=struct.pack(">HHH", *cols[1]))
    for d in (1, 2, 4, 8):  # palette, with some see-through entries
        n = 1 << d
        pal = [tuple(rnd.randint(0, 255) for _ in range(3)) for _ in range(n)]
        alpha = [rnd.choice((255, 255, 128, 0)) for _ in range(n)]
        pix = [[rnd.randint(0, n - 1) for _ in range(W)] for _ in range(H)]
        g = [[grey(*pal[i], alpha[i]) for i in row] for row in pix]
        add(f"pal{d}", 3, d, pix, g, pal=pal, trns=bytes(alpha[: max(1, n - 1)] if n > 1 else alpha))
        # the last entry left out of tRNS is opaque
        if n > 1:
            g = [[grey(*pal[i], alpha[i] if i < n - 1 else 255) for i in row] for row in pix]
            cases[-1] = (cases[-1][0], W, H, g)
    for d in (8, 16):  # grey + alpha, RGBA
        m = (1 << d) - 1
        s = (lambda v: v >> 8) if d == 16 else (lambda v: v)
        pix = [[(rnd.randint(0, m), rnd.randint(0, m)) for _ in range(W)] for _ in range(H)]
        g = [[grey(s(p[0]), s(p[0]), s(p[0]), s(p[1])) for p in row] for row in pix]
        add(f"greya{d}", 4, d, pix, g)
        pix = [[tuple(rnd.randint(0, m) for _ in range(4)) for _ in range(W)] for _ in range(H)]
        g = [[grey(s(p[0]), s(p[1]), s(p[2]), s(p[3])) for p in row] for row in pix]
        add(f"rgba{d}", 6, d, pix, g)
    # a bigger one to shrink: a pattern, 301 x 203, in large IDAT chunks
    BW, BH = 301, 203
    pix = [[((x * 7 + y * 3) % 256, (x * y) % 256, (255 - x) % 256) for x in range(BW)] for y in range(BH)]
    write("big", BW, BH, 2, 8, pix, split=4096)
    bigg = [[grey(*p, 255) for p in row] for row in pix]

    with open("tests/unit/png_vec.h", "w") as f:
        f.write("/* png_vec.h: made by tools/mkpngvec.py; do not edit. Pictures in tests/unit/png/. */\n")
        f.write("typedef struct {\n    const char *name;\n    int w, h;\n    const uint8_t *full;\n"
                "    int fw, fh; /* fitted into 5 x 5 */\n    const uint8_t *fit;\n} png_vec_t;\n\n")
        for name, w, h, g in cases:
            flat = [v for row in g for v in row]
            fw, fh, small = fit(g, w, h, 5, 5)
            f.write(f"static const uint8_t {name}_full[] = {{{', '.join(map(str, flat))}}};\n")
            f.write(f"static const uint8_t {name}_fit[] = {{{', '.join(map(str, small))}}};\n")
        f.write("\nstatic const png_vec_t PNGV[] = {\n")
        for name, w, h, g in cases:
            fw, fh, _ = fit(g, w, h, 5, 5)
            f.write(f"    {{\"{name}\", {w}, {h}, {name}_full, {fw}, {fh}, {name}_fit}},\n")
        f.write("};\n\n")
        fw, fh, small = fit(bigg, BW, BH, 64, 64)
        f.write(f"/* big.png ({BW} x {BH}) fitted into 64 x 64 */\n#define BIG_W {BW}\n#define BIG_H {BH}\n"
                f"#define BIG_FW {fw}\n#define BIG_FH {fh}\n")
        f.write(f"static const uint8_t big_fit[] = {{{', '.join(map(str, small))}}};\n")
    print(f"mkpngvec: {len(cases) + 1} pictures")


if __name__ == "__main__":
    main()
