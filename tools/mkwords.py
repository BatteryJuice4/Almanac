#!/usr/bin/env python3
"""Makes a word list for the Almanac's word suggestions and spelling correction
(docs/words.md: the "ALWRD" format, read by firmware/os/words.c).

    python3 tools/mkwords.py en words.txt en.words [--credit TEXT]
    python3 tools/mkwords.py en --scowl DIR en.words        # SCOWL's final/ lists
    python3 tools/mkwords.py en --scowl DIR --c-array NAME out.c

words.txt is UTF-8, one word a line. A line may end with a tab and a number: a count
(how often the word is used; ranks follow its logarithm). Without numbers the lines are
in order of commonness, the commonest first. Lines starting with # are comments.

Keys are folded exactly as the device compares text (ui_char_fold in
firmware/ui/textcmp.c), using the base-letter table of assets/gen/fonts.c. Only Python's
standard library is used.
"""
import argparse
import math
import os
import re
import struct
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS_C = os.path.join(HERE, "..", "assets", "gen", "fonts.c")
BLOCK = 64
WORD_MAX = 64  # bytes of a word as written
SCOWL_RANK = {10: 250, 20: 200, 35: 150, 40: 100, 50: 50}
SCOWL_KINDS = ("words", "contractions", "upper", "proper-names")
SCOWL_SPELLINGS = ("english", "american", "british")


def load_bases():
    """ui_font_bases from assets/gen/fonts.c: {code point: base}."""
    src = open(FONTS_C, encoding="utf-8").read()
    i = src.index("ui_font_bases[")
    j = src.index("};", i)
    return {int(a, 16): int(b, 16) for a, b in re.findall(r"\{0x([0-9A-Fa-f]+), 0x([0-9A-Fa-f]+)\}", src[i:j])}


BASES = load_bases()


def lower1(c):
    low = c.lower()
    return low if len(low) == 1 else c


def fold(word):
    """ui_char_fold, a character at a time."""
    out = []
    for c in word:
        cp = ord(c)
        if 0x300 <= cp <= 0x36F:
            continue
        if cp < 0x80:
            out.append(lower1(c))
            continue
        low = lower1(c)
        special = {"ß": "ss", "æ": "ae", "œ": "oe", "ĳ": "ij", "ς": "σ", " ": " "}
        if low in special:
            out.append(special[low])
            continue
        b = chr(BASES.get(ord(low), ord(low))) if ord(low) >= 0xA0 else low
        out.append(lower1(b))
    return "".join(out)


def clean(word):
    w = unicodedata.normalize("NFC", word.strip()).replace("’", "'")
    if not w or any(unicodedata.category(c).startswith(("C", "Z")) for c in w):
        return None
    if len(w.encode("utf-8")) > WORD_MAX or w.endswith("'s"):
        return None  # possessives: the device knows "dog's" from "dog"
    return w


def read_plain(path):
    lines = []
    for raw in open(path, encoding="utf-8"):
        raw = raw.rstrip("\n")
        if not raw or raw.startswith("#"):
            continue
        word, _, num = raw.partition("\t")
        lines.append((word, float(num) if num.strip() else None))
    words = {}
    counts = [n for _, n in lines if n is not None]
    top = max(counts) if counts else 0
    for i, (word, n) in enumerate(lines):
        w = clean(word)
        if not w:
            continue
        if n is not None:
            r = 1 + int(round(254 * math.log1p(n) / math.log1p(top))) if top > 0 else 1
        else:
            r = 255 - (254 * i) // max(len(lines), 1)
        words[w] = max(words.get(w, 0), max(1, min(255, r)))
    return words


def read_scowl(d):
    words = {}
    final = os.path.join(d, "final")
    for spelling in SCOWL_SPELLINGS:
        for kind in SCOWL_KINDS:
            for level, rank in SCOWL_RANK.items():
                p = os.path.join(final, "%s-%s.%d" % (spelling, kind, level))
                if not os.path.exists(p):
                    continue
                for raw in open(p, encoding="latin-1"):
                    w = clean(raw)
                    if w:
                        words[w] = max(words.get(w, 0), rank)
    return words


def build(tag, words, credit):
    entries = sorted(((fold(w).encode("utf-8")[:255], -r, w) for w, r in words.items()))
    blocks, index = bytearray(), bytearray()
    nblocks = 0
    for i in range(0, len(entries), BLOCK):
        chunk = entries[i:i + BLOCK]
        start = len(blocks)
        prev = b""
        for key, negr, w in chunk:
            shared = 0
            while shared < min(len(prev), len(key), 255) and prev[shared] == key[shared]:
                shared += 1
            rest = key[shared:]
            blocks += bytes([shared, len(rest)]) + rest + bytes([-negr])
            wb = w.encode("utf-8")
            if wb == key:
                blocks.append(0)
            else:
                blocks += bytes([len(wb)]) + wb
            prev = key
        first = chunk[0][0]
        index += struct.pack("<IB", start, len(first)) + first
        nblocks += 1
    cred = credit.encode("utf-8")
    off_index = 64
    off_blocks = off_index + len(index)
    off_credit = off_blocks + len(blocks)
    head = struct.pack("<6sHIII", b"ALWRD\0", 1, 0, len(entries), nblocks)
    head += struct.pack("<6I", off_index, len(index), off_blocks, len(blocks), off_credit, len(cred))
    head += tag.encode("ascii")[:15].ljust(16, b"\0")
    head = head.ljust(64, b"\0")
    return head + index + blocks + cred


def c_array(name, data, source):
    out = ["/* Generated by tools/mkwords.py from %s: do not edit. */" % source,
           "#include <stdint.h>", "",
           "const uint32_t %s_len = %d;" % (name, len(data)),
           "const uint8_t %s[%d] = {" % (name, len(data))]
    for i in range(0, len(data), 20):
        out.append("    " + ", ".join("0x%02X" % b for b in data[i:i + 20]) + ",")
    out.append("};")
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("tag", help="the language, as a BCP 47 tag (en, de, ru...)")
    ap.add_argument("files", nargs="+", metavar="FILE",
                    help="the word list (UTF-8; not with --scowl), then the .words file to write "
                         "(or the .c file with --c-array)")
    ap.add_argument("--scowl", metavar="DIR", help="read SCOWL's final/ lists (sizes 10-50)")
    ap.add_argument("--credit", default="", help="the source and its licence")
    ap.add_argument("--c-array", metavar="NAME", help="write a C array instead (built in)")
    a = ap.parse_args()
    want = 1 if a.scowl else 2
    if len(a.files) != want:
        ap.error("give %s" % ("only the output file with --scowl" if a.scowl else "a word list and the output file"))
    a.src = None if a.scowl else a.files[0]
    a.out = a.files[-1]
    if a.scowl:
        words = read_scowl(a.scowl)
        credit = a.credit or ("SCOWL 2020.12.07 (sizes 10-50), Copyright 2000-2018 Kevin "
                              "Atkinson and others: wordlist.aspell.net. Free to use, copy, "
                              "change and sell with the copyright and permission notice kept.")
        source = "SCOWL"
    elif a.src:
        words = read_plain(a.src)
        credit = a.credit
        source = os.path.basename(a.src)
    else:
        sys.exit("mkwords: give a word list or --scowl DIR")
    if not words:
        sys.exit("mkwords: no words")
    data = build(a.tag, words, credit)
    if a.c_array:
        open(a.out, "w", encoding="utf-8").write(c_array(a.c_array, data, source))
    else:
        open(a.out, "wb").write(data)
    print("mkwords: %s: %d words, %d KB" % (a.out, len(words), len(data) // 1024))


if __name__ == "__main__":
    main()
