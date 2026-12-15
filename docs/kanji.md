# Choosing kanji while typing Japanese

Kana become kanji with a dictionary **on the card**, `PDA/words/ja.kanji` (user, 2026-12-14: not in the flash,
"that way we don't use so much of the flash for one language"). Without it, typing stays kana (`docs/unicode.md`
"Japanese"). The firmware has only the code. Untested on hardware.

## Using it

Type romaji with あ chosen, or use the kana or flick keyboards (`docs/unicode.md`). **Space** turns the kana typed since the last choice into phrases, in the text itself,
and the first phrase shows dark:

| To | With the pen | On a keyboard |
|---|---|---|
| Change a phrase | Tap it: the ways to write it, its kana included | Space or ↓ / ↑ |
| Go to another phrase | Tap it | ← / → |
| Move the border after it | Tap it: ← 短く or 長く → at the end of its list (a kana fewer or more; the kana after it are converted again) | No key yet: the pen |
| Have the kana back | Backspace | Backspace |
| Keep it | Write on, or Return (adds no line) | The same |

**Suggestions** (2026-12-14, with Settings ▸ Words' suggestion switch): after two kana or more, the likeliest word
they begin shows dark after the cursor, in kanji if it has them (きっさ → 喫茶店, べんきょう → 勉強); a tap on it or →
puts it in place of them, and Space still converts as before. The kana typed since the last choice are looked up
whole, or else their last three or more (but not when they are a word themselves); a word is suggested only up to four
kana longer and if it is common (Mozc's cost 6,500 or less: half of its entries cost more than 7,370), and never as
typed or only in katakana. A taken word is learnt like a chosen one. `kanji_predict()` reads at most three blocks
for a look-up; `tests/ui/kanjisug.txt`, `tests/unit/test_kanji.c`.

A chosen word comes first the next time (`PDA/words/kanji.txt`, "kana, tab, text" a line, the newest last, 400 at
most; it can be edited on a PC). Password, number and "no words" fields have no conversion.

## Getting the dictionary

```
tools/getkanji.sh ja.kanji        # fetches 95 MB, makes a 20 MB file
```

then copy `ja.kanji` to the card's `PDA/words/`. Settings ▸ Words shows 日本語 (ja.kanji) when it is found. The
script takes the open-source dictionary of Mozc, at a fixed version, and runs `tools/mkkanji.py` (needs numpy,
put into its own folder). **We don't hand the file out yet**; before we do, see `docs/licensing.md`.

## How it works (`os/kanji.c`)

Every word of the dictionary that fits somewhere in the kana becomes a piece of a net; each has a cost, and so has
each pair of neighbours (from the kinds of word they are). The cheapest way through is the conversion; the next
cheapest ones for a phrase are its choices. A phrase is a word and what hangs on it (particles, endings).

- Mozc knows 2,672 kinds of word, a 14 MB table of neighbours. `mkkanji.py` puts kinds that connect alike together:
  500 classes, 250 KB. On 40 everyday sentences, 30 came out exactly as expected (28 with the whole table in a
  first trial); most others are another accepted spelling (子ども for 子供). The sentences were made up by us: a
  rough check, not a measure of quality.
- Only the index, the table and 24 blocks are in memory: 656 KB of PSRAM (`hal_kanji_area()`). A sentence reads
  about 30 blocks of 4 KB (44 at most in the trial): roughly 0.1 s at the card speed assumed in `docs/speed.md`.
- The file is open only while looking something up, so the card can be taken out or shared over USB.

## The file (`ALKAN`, version 1)

Little-endian. A 64-byte header: `"ALKAN\0"`, u16 version, then u32: blocks, table's offset, index's offset and
length, blocks' offset, credit's offset and length; then u16: left classes, right classes, how many left classes
hang on the word before (they come first), the table's unit, the left and right class of a text's edge, and of an
unknown word.

- **Table**: a byte for each right class × left class, times the unit: the cost of such neighbours.
- **Index**: for each block its first reading: u8 length, the reading.
- **Credit**: the dictionary's licences, as text.
- **Blocks**, 4,096 bytes each, readings in order: u8 kana shared with the reading before, u8 how many follow,
  those, u8 how many words; each word a u32 (left class 9 bits, right class 9, cost 14) and u8 length of its text
  (0: the kana, 1: in katakana), the text in UTF-8. 0xFF ends a block.
- A **reading** has a byte a kana: U+3041-3096 less 0x3040, ー 0x57.

Tests: `tests/unit/test_kanji.c`, `tests/ui/kanji.txt`, with a small dictionary of our own (`tests/unit/kanji-src`;
ctest `tools.mkkanji` checks that `ja.kanji` there is made from it).

## Not yet

Moving a border with Shift + arrows on a keyboard (only the pen's list items so far), and several suggestions to
choose from at once.
