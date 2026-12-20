# Word suggestions and spelling correction

Plan agreed with the user 2026-12-10 ("write the plan in docs first, then make it so");
**built in the simulator 2026-12-10** (untested on hardware). Where the build differs
from the first plan, this page says what was built.
Two features on one set of word lists, each with its own switch in Settings:

- **Suggestions** (on by default): while a word is typed, the rest of the likeliest word
  is shown highlighted after the cursor (as fields with their own suggestions show
  theirs; a dotted underline was planned, but it merged with the dotted line under plain
  fields); → or a tap on it takes it.
- **Spelling correction** (off by default): when a word is ended (space, return or
  punctuation) and it is not a known word, it is replaced by the likeliest word one
  edit away. Backspace right after puts the typed word back and remembers it.

Both work in every text field the OS draws, from the keyboard, the writing area and a
hardware keyboard. The same lists also help the **handwriting recognizer**: when a stroke
is nearly as close to two letters, the one that keeps the word on its way to a real word
wins.

## Where they work, and where not

- Editable, one-line or multi-line fields (`ui_field_t`), the field focused, the cursor at
  the end of a word: the character after it is not a letter. A suggestion is shown only
  with the cursor at the end of its line (it is drawn after the cursor, over nothing).
- Never in password fields (`secret`), number fields (`numeric`), read-only fields,
  fields with their own choices (`UI_S_FIELD_SUGGEST`), search and combo fields, fields
  marked `no_words`, or the Terminal (not a field).
- Never on a "word" holding or next to a digit, `@`, `/`, `:`, `_`, `\`, `#`, `&`, `=`,
  or after a `.` with no space ("example.com"), or written all in capitals (codes,
  addresses, links, acronyms).
- An app turns them off for a field with `pda_ctl_set_words(id, false)` (`pda.h`
  revision 34; Lua `words = false` or `pda.words(id, false)`; the Rust SDK
  `ctl::set_words`). Built-in apps turn them off in Mail's address and account fields,
  the Terminal's host editor, Address's names, numbers, e-mail and Zip Code rows and its
  Look Up field, the Wi-Fi password and the weather service key.
- Suggestions start after two letters; corrections need three.

## Word lists

One list a language, chosen from the user's languages (Settings ▸ Language): for each
language in order, `PDA/words/<tag>.words` on the card, then its plain language
(`de-CH` → `de`). Up to four lists are used at once; the first language's words win
ties. English is **built in** (in flash, 544 KB: `assets/words/en.words`, pulled into
`os/words_builtin.c` with `.incbin`), so the feature works on a new device; a card's
`en.words` replaces it. With no list for the first language, nothing is corrected (it
would mangle that language's words); suggestions come from the lists there are.

### File format (`ALWRD` version 1; written by `tools/mkwords.py`, read by `os/words.c`)

All numbers little-endian.

```
Header, 64 bytes:
  0   "ALWRD\0", u16 version (1)
  8   u32 flags (0)
  12  u32 word count
  16  u32 block count
  20  u32 offset of the block index, u32 its length
  28  u32 offset of the blocks, u32 their length
  36  u32 offset of the credit, u32 its length (UTF-8: the source and its licence)
  44  16 bytes: the language tag (ASCII, NUL-padded)
  60  4 bytes 0
Block index, per block: u32 offset (from the blocks' start), u8 the length of its first
  key, the key.
Blocks, up to 64 words each, in key order:
  u8 bytes shared with the previous key of the block (0 for the first),
  u8 length of the rest, the rest of the key,
  u8 rank (1-255; higher is commoner),
  u8 length of the word as written (0: the key itself), the word.
```

- A **key** is the word folded as the OS compares text (`ui_char_fold`: lower case,
  accents off, ß "ss", ς "σ"): "Café" and "cafe" share "cafe". Keys sort by their
  UTF-8 bytes; words with the same key by rank, commonest first. The tool takes the
  base-letter table from `tools/fontconv.py`, so its keys are the device's exactly.
- The word **as written** keeps its accents and capitals ("café", "Paris", "NASA").
- About 7.5 bytes a word: SCOWL's 73,639 words are 544 KB.

### Making a list

```
python3 tools/mkwords.py en words.txt en.words [--credit "..."]
```

`words.txt`: one word a line, optionally followed by a tab and a count or a rank
(a frequency list), commonest words getting the highest ranks; or SCOWL's size
levels (`--scowl DIR`, below). Lists for other languages are copied to the card's
`PDA/words/` (Almanac Desktop can install them later).

### Sources and licences (docs/licensing.md)

- **English (built in): SCOWL 2020.12.07**, sizes 10-50 (`english`, `american`,
  `british` words, contractions, capitalised words), by Kevin Atkinson and others. Its
  licence lets anyone use, copy, change and sell the lists for any purpose, with its
  copyright and permission notice kept (in `assets/words/SCOWL-Copyright.txt` and the
  file's credit). The size level is the rank: size 10 (the commonest words) ranks
  highest. Possessives (`'s`) are left out: the device knows "dog's" from "dog".
- Other languages: lists the user copies in. Many spelling dictionaries are GPL, LGPL
  or MPL: such a list is a data file on the card, not code linked into the firmware, but
  we ship none without checking its licence first.

## Memory

- Built-in English: in flash (XIP), read in place: no RAM.
- Card lists: read whole into a PSRAM area (`hal_words_area()`: 1 MB on the 8 MB build,
  2 MB on 16 MB); a list that does not fit is skipped (with a note in Settings ▸ Words).
- The user's own words: `PDA/words/mine.txt` (UTF-8, `word<TAB>count` a line), up to
  2,000 words, in the same area.
- SRAM: about 1.5 KB of state (one list walk, the last suggestion and correction). Flash:
  the code (~10 KB) and the English list.

## Suggestions

- The typed part of the word is looked up by its key as a prefix; the commonest longer
  word wins (the user's own words count as rank 200 plus how often they were used). The
  rest of it is drawn after the cursor, highlighted (the selection's colours).
- Taking it (→, a tap on it) replaces the typed part with the word as written, in the
  typed case: "par" → "paris" → "Paris" as written; "PAR" stays capitals; a typed capital
  first letter ("Caf") gives "Café".
- Nothing is shown for a word already complete and known. (The plan offered a much
  commoner longer word too, but SCOWL's ranks are coarse: "Hi" got "Hid", "Ann" got
  "Announce".)

## Spelling correction

- On a word end typed into a field: if the word is not known (in a list or the user's
  own, as written, capitalised, in capitals, with accents left off ("cafe" for "café") or
  with "'s" off; a list's capital must be typed: "paris" is not known), the word with the
  same key is taken if there is one ("paris" → "Paris"); else the words
  one edit from its key (a letter left out, added, changed, or two swapped) are looked up,
  and the commonest becomes the word, in the typed case; the ending character follows.
- Short words (3-4 letters) are corrected only to common words (rank of SCOWL size 35
  or better), so a rare word doesn't replace a typo of a common one.
- **Backspace right after** a correction puts back the typed word (without the ending)
  and adds it to the user's words, so it is never corrected again. Edit ▸ Undo also takes
  it back.

## Learning

- Settings ▸ Words ▸ "Learn new words" (on by default): a word not known that is typed
  and ended twice is added to the user's words; a word put back after a correction at
  once. Settings ▸ Words ▸ My Words... lists them, with Delete.

## Number keys

A phone's keys type words from the same lists: `docs/phone.md`.

## Handwriting

- `ui_stroke_recognize_alts()` gives the best two characters and their scores. When the
  second is within 0.02 of the first (20 in its x1000 scores), both are letters, and the
  focused field's word before the cursor (`ui_field_word_before()`) plus the first is no
  word's beginning but plus the second it is, the second is typed ("gol" + a stroke
  between t and f: "golf"). Only with suggestions or correction on, never on a word's
  first letter.

## Settings ▸ Words

A page (`apps/words`), opened from Settings ▸ Words and from Settings ▸
Language's Words... button: **Suggest words**,
**Correct spelling**, **Learn new words**; the lists in use ("English (built in)",
"Deutsch (de.words)", or "Русский: no list"); **My Words...** (choose one to forget it).
One settings key, `words`, with bits 1 suggest, 2 correct, 4 learn (default 5): the
settings store holds 64 keys, so one key instead of the three first planned.

## Shortcuts (2026-12-14)

Settings ▸ Words ▸ Shortcuts...: a short code becomes a longer text when a space, a return or punctuation ends
it ("omw"), Backspace puts it back, and `{date}`, `{time}`, `{day}` are filled in. `os/shortcuts.c`,
`PDA/words/shortcuts.txt`, `tests/ui/shortcuts.txt`; it works whatever the switches above say.

## Build order

1. `tools/mkwords.py`, `os/words.c` (lists, lookups, corrections, the user's words),
   `tests/unit/test_words.c`; the built-in English list `assets/words/en.words`.
2. Suggestions in fields (`ui/form.c`), the settings and Settings ▸ Words;
   `tests/ui/words.txt`.
3. Spelling correction with Backspace to undo, learning; tests.
4. Handwriting help in the writing area.
5. `pda.h` revision 34 `pda_ctl_set_words`, Lua `words`, the built-in apps' fields; then
   the Rust SDK and Studio's designer.
