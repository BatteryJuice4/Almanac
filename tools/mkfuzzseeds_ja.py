#!/usr/bin/env python3
"""Starting inputs for tests/fuzz/fuzz_ja.c: Japanese text from the repository's tests, and (with
PDA_JA_DIC set) the start of the real dictionary and voice files to damage.

Each seed is the kind (a byte: 0 dictionary file, 1 words, 2 said, 3 voice file) and its input.
Usage: tools/mkfuzzseeds_ja.py OUTDIR
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
count = 0


def seed(kind, data):
    global count
    if isinstance(data, str):
        data = data.encode()
    with open(os.path.join(out, f"ja{kind}-{count}"), "wb") as f:
        f.write(bytes([kind]) + data[:200_000])
    count += 1


# the sentences of tests/data/ja/mecab_ref.txt ("#" lines, as text2mecab gives them) and some odd text
with open(os.path.join(ROOT, "tests/data/ja/mecab_ref.txt"), encoding="utf-8") as f:
    sentences = [line[1:].strip() for line in f if line.startswith("#")]
odd = ["今日は😀です。", "１２３４５６７８９０１２３４５６７８９０円", "ｱｲｳｴｵ", "https://example.org/ア",
       "〒100-0001 東京都千代田区千代田1-1", "ゐゑヴヵヶ", "あ" * 120, "灯台守  灯台守は毎晩"]
for t in sentences + odd:
    seed(1, t)
    seed(2, t)
dic = os.environ.get("PDA_JA_DIC")
if dic:
    with open(dic, "rb") as f:
        seed(0, f.read(65536))
    with open(os.path.join(os.path.dirname(dic), "ja-JP_m001.htsvoice"), "rb") as f:
        seed(3, f.read())
print(f"mkfuzzseeds_ja: {count} seeds in {out}")
