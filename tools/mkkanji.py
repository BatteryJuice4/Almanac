#!/usr/bin/env python3
"""Makes a kana-to-kanji dictionary for the card (PDA/words/ja.kanji; docs/kanji.md).

    python3 tools/mkkanji.py SOURCE OUT.kanji [--classes 500]

SOURCE is a folder with the open-source Mozc dictionary: dictionary00.txt ... 09.txt,
connection_single_column.txt, id.def, README-dictionary.txt and MOZC-LICENSE, as
tools/getkanji.sh fetches them; or a small one of the same form (tests/unit/kanji-src).
Their licences are kept inside the file made. Needs numpy when there are more word kinds
than classes (python3 -m venv ...; pip install numpy).
"""
import argparse
import glob
import math
import os
import struct
import sys

BLOCK = 4096
MAX_READING = 20
MAX_SURFACE = 60
# id.def's kinds that go on the word before them (one phrase: "か" + "いた" + "の" + "で")
FUNCTIONAL = ('助詞', '助動詞', '動詞,接尾', '動詞,非自立', '形容詞,接尾', '形容詞,非自立', '名詞,接尾',
              '名詞,非自立')


def kana_key(r):
    out = bytearray()
    for c in r:
        o = ord(c)
        if 0x3041 <= o <= 0x3096:
            out.append(o - 0x3040)
        elif o == 0x30FC:
            out.append(0x57)
        else:
            return None
    return bytes(out)


def katakana(r):
    return ''.join(chr(ord(c) + 0x60) if 0x3041 <= ord(c) <= 0x3096 else c for c in r)


def jis(s):
    """Whether the device's font has every character (JIS X 0208 and ASCII)."""
    try:
        b = s.encode('euc_jp')
    except UnicodeEncodeError:
        return False
    return 0x8F not in b and len(b) <= MAX_SURFACE


def kinds(path):
    with open(path, encoding='utf-8') as f:
        return [l.split(' ', 1)[1].strip() for l in f if l.strip()]


def classes(mat, weight, other, func, k, fixed):
    """Puts the word kinds (rows of mat) into at most k classes that connect alike: the
    commonest keep a class of their own. func (bool per row) never shares with not func."""
    import numpy as np
    n = len(mat)
    x = mat.astype(np.float32) * np.sqrt(other / other.max() + 1e-4)[None].astype(np.float32) ** .5
    order = [i for i in np.argsort(-weight) if i not in fixed]
    own = list(fixed) + order[:k * 3 // 5]
    group = np.full(n, -1)
    for c, i in enumerate(own):
        group[i] = c
    used = len(own)
    left = [i for i in range(n) if group[i] < 0]
    for part in (True, False):
        ids = [i for i in left if bool(func[i]) == part]
        kk = max(1, round((k - used) * (len(ids) / max(1, len(left))))) if part else k - used
        kk = min(kk, len(ids))
        if not ids:
            continue
        y = x[ids]
        w = weight[ids] + weight.max() * 1e-6
        cen = [y[int(np.argmax(w))]]
        d = ((y - cen[0]) ** 2).mean(1)
        while len(cen) < kk:
            j = int(np.argmax(d * np.sqrt(w)))
            cen.append(y[j])
            d = np.minimum(d, ((y - y[j]) ** 2).mean(1))
        cen = np.array(cen)
        for _ in range(12):
            dd = (y ** 2).sum(1)[:, None] - 2 * y @ cen.T + (cen ** 2).sum(1)[None]
            g = dd.argmin(1)
            for c in range(kk):
                if (g == c).any():
                    cen[c] = np.average(y[g == c], axis=0, weights=w[g == c])
        for i, c in zip(ids, g):
            group[i] = used + c
        used += kk
    return group


def functional_first(group, func, n):
    """Renumbers the classes so the functional ones come first; returns (group, how many)."""
    cl = sorted(set(group))
    f = {c: any(func[i] for i in range(n) if group[i] == c) for c in cl}
    order = [c for c in cl if f[c]] + [c for c in cl if not f[c]]
    to = {c: i for i, c in enumerate(order)}
    return [to[c] for c in group], sum(f.values()), len(order)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('source')
    ap.add_argument('out')
    ap.add_argument('--classes', type=int, default=500)
    a = ap.parse_args()
    if not 2 <= a.classes <= 512:
        sys.exit('--classes: 2 to 512')
    ids = kinds(os.path.join(a.source, 'id.def'))
    n = len(ids)
    func = [k.startswith(FUNCTIONAL) for k in ids]
    noun = [k.startswith(('名詞', '接頭詞', '感動詞')) for k in ids]
    unk = next(i for i, k in enumerate(ids) if k.startswith('名詞,一般'))

    words, wl, wr = {}, [0.0] * n, [0.0] * n
    count = 0
    for path in sorted(glob.glob(os.path.join(a.source, 'dictionary0*.txt'))):
        with open(path, encoding='utf-8') as f:
            for line in f:
                p = line.rstrip('\n').split('\t')
                if len(p) < 5:
                    continue
                r, l, rt, c, s = p[0], int(p[1]), int(p[2]), int(p[3]), p[4]
                key = kana_key(r)
                if not key or len(key) > MAX_READING or not jis(s) or len(s.encode()) < 2:
                    continue
                if s == katakana(r) and s != r and not noun[l]:
                    continue  # "マス", "シ": never wanted before the plain kana
                words.setdefault(key, {})
                e = (l, rt, s)
                if c < words[key].get(e, 1 << 30):
                    words[key][e] = min(max(c, 0), 16383)
                q = math.exp(-c / 1500)
                wl[l] += q
                wr[rt] += q
                count += 1
    print(f'{len(words)} readings, {count} words, {n} kinds')

    path = os.path.join(a.source, 'connection_single_column.txt')
    if n <= a.classes:
        with open(path) as f:
            f.readline()
            m = [[int(f.readline()) for _ in range(n)] for _ in range(n)]
        gl = gr = list(range(n))
    else:
        import numpy as np
        with open(path) as f:
            f.readline()
            m = np.fromfile(f, dtype=np.int32, sep='\n').reshape(n, n)
        gr = classes(m, np.array(wr), np.array(wl), func, a.classes, (0, unk))
        gl = classes(m.T, np.array(wl), np.array(wr), func, a.classes, (0, unk))
    gr, _, nr = functional_first(list(gr), func, n)
    gl, nf, nl = functional_first(list(gl), func, n)
    if n <= a.classes:
        tab = [[0] * nl for _ in range(nr)]
        for i in range(n):
            for j in range(n):
                tab[gr[i]][gl[j]] = m[i][j]
    else:
        fr = np.array(wr) / max(wr) + 1e-7
        fl = np.array(wl) / max(wl) + 1e-7
        sr = np.zeros((nr, n))
        sl = np.zeros((nl, n))
        sr[gr, range(n)] = fr
        sl[gl, range(n)] = fl
        tab = (sr @ m @ sl.T) / (sr.sum(1)[:, None] * sl.sum(1)[None])
    step = max(1, math.ceil(min(10000, max(max(r) for r in tab)) / 255))
    conn = bytes(min(255, max(0, round(v / step))) for r in tab for v in r)

    blocks, first, cur, prev = [], [], bytearray(), b''
    for key in sorted(words):
        best = {}
        for (l, r, s), c in words[key].items():  # kinds in one class: the cheapest
            e = (gl[l], gr[r], s)
            best[e] = min(c, best.get(e, 1 << 30))
        es = sorted(best.items(), key=lambda x: (x[1], x[0]))[:200]
        reading = ''.join(chr(0x30FC) if b == 0x57 else chr(b + 0x3040) for b in key)

        def entry(prev):
            sh = 0
            while sh < min(len(prev), len(key)) and prev[sh] == key[sh]:
                sh += 1
            o = bytearray([sh, len(key) - sh]) + key[sh:] + bytes([len(es)])
            for (l, r, s), c in es:
                u = s.encode('utf-8')
                o += struct.pack('<I', l | r << 9 | c << 18)
                if s == reading:
                    o.append(0)
                elif s == katakana(reading):
                    o.append(1)
                else:
                    o += bytes([len(u)]) + u
            return o
        e = entry(prev)
        if cur and len(cur) + len(e) + 1 > BLOCK:
            blocks.append(bytes(cur) + b'\xff' * (BLOCK - len(cur)))
            cur, e = bytearray(), entry(b'')
        if len(e) + 1 > BLOCK:
            sys.exit(f'{reading}: too many words')
        if not cur:
            first.append(key)
        cur += e
        prev = key
    blocks.append(bytes(cur) + b'\xff' * (BLOCK - len(cur)))

    index = b''.join(bytes([len(k)]) + k for k in first)
    credit = b''
    for f in ('README-dictionary.txt', 'MOZC-LICENSE'):
        p = os.path.join(a.source, f)
        if os.path.exists(p):
            credit += open(p, 'rb').read() + b'\n'
    off_conn = 64
    off_index = off_conn + len(conn)
    off_credit = off_index + len(index)
    off_blocks = (off_credit + len(credit) + BLOCK - 1) // BLOCK * BLOCK
    head = struct.pack('<6sHIIIIIIIHHHHHHHH', b'ALKAN\0', 1, len(blocks), off_conn, off_index, len(index),
                       off_blocks, off_credit, len(credit), nl, nr, nf, step, gl[0], gr[0], gl[unk], gr[unk])
    out = head.ljust(64, b'\0') + conn + index + credit
    with open(a.out, 'wb') as f:
        f.write(out.ljust(off_blocks, b'\0') + b''.join(blocks))
    print(f'{a.out}: {off_blocks + BLOCK * len(blocks)} bytes, {len(blocks)} blocks, '
          f'{nl} x {nr} classes, index {len(index)}')


if __name__ == '__main__':
    main()
