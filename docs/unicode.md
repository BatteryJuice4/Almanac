# Unicode and languages

User's request (2026-12-10): Unicode and multi-language support in the OS; a system
language set in Settings that apps can read and follow; apps list their languages in the
manifest, beside their name and version, so a later app store can show them.

User's choices (2026-12-10):

- **Latin first.** Western and Central European letters in stage 1; Greek and Cyrillic in
  stage 2; right-to-left scripts (Hebrew, Arabic) and Chinese/Korean later (Japanese: 2026-12-14, below).
- **Apps first, the OS ready.** (The OS's own screens followed 2026-12-14: "The system's own
  screens" below.)
- **Language plus string files.** Apps can read the user's languages and do what they
  like; the OS also looks up an app's text in per-language files in its package.
- **A ranked list** of languages in Settings (e.g. Swiss German, German, English); an app
  uses the first one it supports.

## Text is UTF-8

Every string in the OS, `pda.h`, Lua and the Rust SDK is UTF-8. This doesn't change
anything that works today: ASCII is UTF-8, and the file formats (`.vcf`, `.ics`, `.md`,
`.json`, `.eml` after decoding) are already UTF-8. FatFs already gives UTF-8 file names
(`FF_LFN_UNICODE 2`), and Mail already turns other character sets into UTF-8 (`os/mime.c`).

Rules for code that handles text:

- Lengths stay in **bytes** (`n` in `ui_text_width_n`, field lengths, `pda_*` buffers).
- Nothing cuts a string inside a character: fitting, wrapping, truncating ("..."),
  cursor moves, selection, deleting and the length limits of fields all stop on character
  boundaries (`ui/utf8.h`: `utf8_next`, `utf8_prev`, `utf8_decode`, `utf8_clip`).
- Bad UTF-8 never crashes anything. Each bad byte is read as U+FFFD and drawn as a box.
- Text typed or pasted is stored as typed; Latin input methods produce precomposed
  letters (NFC), so a combining mark is rare and is drawn after its letter.

## Fonts

The fonts stay our own bitmaps, drawn in `assets/fonts/*.font` and converted by
`tools/fontconv.py`; `bold` and `large` are still made from `std` and `small`.

- **Any code point.** `ui_font_t` gets a table of code point ranges instead of
  `first`/`count`, and a glyph is found by a binary search of the ranges. A glyph's bits
  offset becomes 32-bit, as the fonts grow past 64 KB.
- **Names.** A glyph can be named by the character itself (`: é`) or `U+00E9`.
- **Accents built, not drawn.** Each font draws the accent marks once (combining grave,
  acute, circumflex, tilde, macron, breve, dot above, diaeresis, ring, double acute,
  caron, cedilla, ogonek, comma below), in a form for small letters and one for capitals.
  fontconv builds every precomposed letter from Unicode's decomposition: the base letter
  with the mark centred over it (or under it), moved over the letter's ink. A hand-drawn
  glyph replaces a built one whenever a built one looks wrong.
- **Line spacing doesn't change.** The `std` font has one empty row above its capitals,
  so a capital's accent fits only if the letter is drawn a row shorter. fontconv does that
  (it drops a middle row of the capital's body) unless the letter is drawn by hand.
  Keeping the metrics means no screen moves and no old screenshot changes. The pictures
  of every accented letter are checked by eye (`tests/ui/unicode.txt`).
- **Fallbacks when a font lacks a character:** first the letter without its accents (the
  fonts keep a small table of each built letter's base: `ơ` would draw as `o`), then a
  hollow box the width of an `n`. So Vietnamese, for example, is readable before it is
  drawn properly, and the apps that fold text to ASCII today (Browser, Feeds, Dictionary)
  can stop doing it.

### Stage 1 coverage

- **Latin-1 Supplement** (U+00A0-U+00FF): À-ÿ, ß, Æ æ, Ð ð, Þ þ, Ø ø, ¡ ¿, « », £ ¥ ¢,
  © ®, °, ±, ×, ÷, µ, ¶, §, ·, ¼ ½ ¾, ¹ ² ³, ª º, ¬, ¦, ¨, ¯, ´, ¸, ¤ and the no-break space.
- **Latin Extended-A** (U+0100-U+017F): Central European, Baltic, Turkish (ğ ı İ ş),
  Maltese, Welsh, Esperanto; Œ œ, Ł ł, Đ đ, Ħ ħ, ĳ, ŉ, ſ.
- From **Latin Extended-B**: Ș ș Ț ț (Romanian), ƒ.
- **Punctuation and symbols**: ‘ ’ ‚ “ ” „ (curly quotes), – — (dashes), … (ellipsis),
  • (bullet), † ‡, ‰, ‹ ›, € (euro), ™, ′ ″, ← ↑ → ↓, ✓ (check) and the replacement box.

That is about 330 glyphs a font, most of them built from about 100 drawn ones. In flash
the five fonts grow from ~25 KB to roughly 90 KB.

The Terminal's font (3 pixels wide) gets the same set as far as 3 pixels allow; the
emulator (`os/vt.c`) already decodes UTF-8, and its cells keep the code point.

### Stage 2 coverage

- **Greek** (U+0386-U+03CE): the 24 letters in both cases, final ς, the letters with
  tonos (Ά Έ Ή Ί Ό Ύ Ώ, ά έ ή ί ό ύ ώ: on capitals the tonos stands before the letter, as
  printed) and dialytika (Ϊ Ϋ ϊ ϋ), the Greek question mark and ano teleia. ΐ ΰ show as ι υ.
- **Cyrillic** (U+0400-U+045F, U+0490/U+0491): Russian, Ukrainian (Є І Ї Ґ), Belarusian
  (Ў), Bulgarian, Serbian (Ђ Ћ Љ Њ Џ Ј) and Macedonian (Ѓ Ќ Ѕ), and Ѐ Ѝ.
- Letters shaped like ones the font already draws are the same glyph (`ALIASES` in
  `tools/fontconv.py`: Α = A, О = O, р = p, κ = ĸ, μ = µ, Г = Γ, П = Π, Ф = Φ...); the
  accented ones are built with the fonts' marks; about 60 letters a font are drawn. The
  term font's 3 pixels make Ж Ш Щ Ы Ю only hints of their shape and Љ Њ look like Л Н.
- Flash: the five fonts grow by about 22 KB. Settings ▸ Language offers Greek,
  Belarusian, Bulgarian, Macedonian, Russian, Serbian (Cyrillic) and Ukrainian, with
  their plural rules. The keyboard has Greek and Cyrillic pages, and the writing area
  Greek and Cyrillic strokes (below, 2026-12-10).

## Typing

- **On-screen keyboard:** an "àé" key on the letters and numbers pages opens a page of
  accented letters and symbols (our own layout; Shift gives capitals). Holding a key on
  the other pages for half a second shows its other forms over the next row of keys
  (`e`: è é ê ë ē ĕ ė ę ě; `a` adds æ, `s` ß...; `'` ’ ‘ ‚, `$` € £ ¥ ¢, `-` – —, `1` ¹ ½ ¼
  ...); sliding onto one and lifting types it, lifting anywhere else types nothing.
- **Greek and Cyrillic pages** (2026-12-10): the "àé" page's `αβγ` and `абв` keys open
  them (they replaced its « » keys: holding `,` or `"` gives those). Greek follows the
  usual Greek keyboards (`; ς ε ρ τ υ θ ι ο π` / `α σ δ φ γ η ξ κ λ ·` / `ζ χ ψ ω β ν μ`);
  holding a vowel gives its tonos and dialytika forms (ι: ί ϊ), σ gives ς. Cyrillic has
  the 33 Russian letters in the usual order, twelve keys a row (19 px keys on both
  panels); holding a letter gives the other languages' letters first (и: і ї й ѝ, е: є ё
  ѐ, г: ґ ѓ, у: ў, д: ђ џ, ч: ћ џ, л: љ, н: њ, й: ј, к: ќ, з: ѕ). The letters key on the
  numbers page and the silkscreen's "abc" corner open the letters page used last (its
  label says αβγ or абв); the "àé" page's `abc` goes back to Latin. On the 4.4" panel's
  short keys a letter's tail is raised off the key's edge (y, ρ, щ were cut before).
- **Writing area:** right after a written letter, accent strokes change it (our own
  strokes, in the stroke help): a line down-left adds an acute, down-right a grave, a
  caret (up, then down) a circumflex, and a line up-left steps through all of the
  letter's forms and back. Anything typed or tapped in between ends it. (There was no
  punctuation shift to extend: the writing area writes letters, digits, space, return and
  the period; the keyboard has the rest.)
- **Writing Greek and Cyrillic** (2026-12-10): when Settings ▸ Language lists Greek or a
  Cyrillic language (`lang_script()`: `el`; `be bg mk ru sr uk`; a `-Latn`/`-Cyrl`/`-Grek`
  subtag decides), the writing area shows a small box at the top of its letters half with
  the alphabet in use (abc, αβγ, абв); a tap goes to the next. It starts in the first
  language's alphabet and Latin is always offered. Each alphabet has its own single-stroke
  letters, our own shapes like the handwritten lowercase letters (`ui/stroke.c`); Cyrillic
  letters that look like Latin ones (а е о р с у х ѕ ј) share their strokes, the line down
  is ι or і. Shift, the gestures and the digits are the same for all. Accent strokes work
  on them too: the acute is the tonos (έ) and gives ѓ ќ, the grave ѐ ѝ, and "more" steps
  through ё ї й ў ϊ and the other languages' letters (и: і ї й ѝ, д: ђ џ, ...). The stroke
  help shows the alphabet in use (eight columns for Cyrillic's 35 letters). Each set is
  tested like Latin with distorted strokes (`tests/unit/test_stroke.c`, about 0.2 % wrong).
  Cost: about 4.8 KB of flash, no RAM tables; the "abc" corner opens the matching keyboard
  page.
- **Hardware keyboards** (Bluetooth): dead keys with Right Alt (AltGr): `'` acute, `"`
  diaeresis, `` ` `` grave, `~` tilde, `6` circumflex, `^` caron, `0` ring, then the letter
  (AltGr+' then e: é); Space types the accent itself, another key the accent and then
  that key. Boot-protocol keyboards don't report Fn, so AltGr stands in for it. The
  keyboard sled has no AltGr key yet: a later sled firmware could send AltGr from an Fn
  combination.
- All of them share `ui/accent.c` (letters with an accent, a letter's forms: those the
  fonts draw) and post code points; fields store UTF-8 (`ui_field_insert`), and Backspace,
  the arrows, taps, selection, paste, undo and password fields work on whole characters.
  The Terminal's special keys moved to the private use area (U+F700) so every letter is a
  key; macros record and replay UTF-8.

## Comparing, sorting and searching

- Upper and lower case for the stage 1 letters (`utf8_lower`), so Find, list searches
  and case-blind sorts work on them (`İ`/`ı` follow the general rules, not Turkish ones).
- **Searches ignore accents** by default: "cafe" finds "café", through the same base-letter
  table as the fonts.
- **Sorting** by base letter first, then accents (so `é` sorts with `e`, not after `z`),
  then case (lower case first). Language-specific orders (Swedish `å` after `z`) come
  later, with the OS's own strings.
- All of it is `ui/textcmp.c`: `ui_char_fold` (a character for comparing: lower case,
  no accents; ß, æ, œ and ĳ as two letters, curly quotes as straight ones, combining marks
  skipped), `ui_str_find` / `ui_str_starts` (with the matched bytes, which can differ from
  the typed ones) and `ui_str_collate`. Find, Address's Look Up and sort, suggesting
  fields, the find bar in text views and fields (`pda_ctl_find`), and the lists of apps,
  files, books, macros, NFC tags and card apps use it; launcher category names compare
  by Unicode case.
- **The Terminal** keeps a code point per cell (16 bits, BMP; wide characters as `?`);
  a letter its font lacks draws as its letter without accents. Its local shell edits whole
  characters.
- **Reader and Mail** show text as written: only what no font draws (emoji) becomes `?`
  (`rt_char`). Mail already sent UTF-8 (quoted-printable, encoded headers).
- **Card apps** (`../Almanac-Apps`): `webtext::doc::fold_into` keeps what the fonts draw
  (`drawn()`) and maps the rest; `search_key` (ASCII, lower case) is for searching and
  sorting. Maps' search ignores accents typed. Map files version 2 and dictionary files
  version 2 (user's go-ahead 2026-12-10) store names and text in UTF-8; the apps still
  read version 1. A dictionary's keys drop Latin accents, so "cafe" finds "café".

## Languages

### The setting

**Settings ▸ Language** keeps up to four languages in order, as BCP 47 tags: `de-CH`, `de`,
`en`. The list offered is the languages stage 1's fonts can write, each shown by its own
name ("Deutsch", "Español", "Polski", "Türkçe", ...), with regions where they differ
(English US/UK, Português Brasil/Portugal, Español España/Latinoamérica, Français
France/Canada, Deutsch Deutschland/Schweiz/Österreich). A fresh device has `en`.

It is one settings key, `lang` (`de-CH,de,en`). The change takes effect for an app the next
time it opens; since Settings is itself the app running when the language changes, that
is every app.

### The manifest

Two new, optional keys in a card app's `manifest.json`:

```json
{
  "name": "Bible",
  "version": "1.0",
  "languages": ["en", "de", "es"],
  "names": { "de": "Bibel", "es": "Biblia" }
}
```

- `"languages"`: the languages the app's own text comes in; **the first is its default**.
  An app without the key is taken as English only. A later app store lists these.
- `"names"`: the app's name in other languages. The launcher, the app's Info and Settings ▸
  Apps show the name in the user's language when there is one.

Built-in apps report `en` until the OS is translated.

### Choosing the app's language

The OS matches the user's list against the app's: for each of the user's tags in order,
the tag itself, then shorter forms of it (`de-CH` → `de`), against the app's tags and
theirs (an app's `pt-BR` serves a user's `pt`). Failing all of them, the app gets its
first listed language. This is RFC 4647's "lookup", plus the step from a user's general
tag to an app's regional one.

### The API (`pda.h` revision 33)

```c
/* The user's languages in order (BCP 47 tags such as "de-CH"); i from 0. Returns the
 * tag's length, or 0 past the end of the list. */
int pda_language(int i, char *buf, int len);

/* The language this app should show: the best match of the user's list with the
 * manifest's "languages" (its first one if none match). */
int pda_app_language(char *buf, int len);

/* The text for key in the app's language, from the package's lang/<tag>.txt, falling
 * back to the manifest's first language and then to the key itself. {1}..{9} in the text
 * are replaced by args (NULL-ended); returns the length written. (pda_text was taken:
 * it draws text.) */
int pda_tr(const char *key, char *buf, int len, const char *const *args);
```

Lua: `pda.language(i)`, `pda.app_language()`, `pda.tr(key, ...)`. The Rust SDK:
`pda::lang::{languages, app_language, tr}`. Studio's App Details edits the two manifest
keys, Check Package checks the string files and Project ▸ Add String Files writes the
missing ones.

### String files

`lang/<tag>.txt` in the package, one per language listed, UTF-8:

```
# Bible, German
title = Bibel
go_to = Gehe zu {1}
verses_found = {1} Verse gefunden
long_text = Erste Zeile\nZweite Zeile
```

- `key = text`, one per line. Keys are letters, digits, `_` and `.`; spaces around `=` and
  at the line's end are dropped; `\n`, `\t`, `\\` and `\{` are escapes; `#` starts a comment
  line.
- Read once when the app starts (up to 32 KB a file, on the app heap), looked up by key.
- A key missing from the user's file is looked up in the default language's file, so a
  translation can be partial.
- Plurals: keys may end in `.one` and `.other`; `pda_tr("verses_found", ...)` with a
  number as `{1}` picks `.one` for 1 and `.other` otherwise. Languages with more forms
  (Polish, Czech) get `.few` and `.many` by CLDR's rules for the stage 1 languages.

The OS later uses the same files for its own text (`/flash`'s copy of `lang/<tag>.txt`
for each built-in app), which is the "OS ready" half of the plan.

## Stages

1. **Stage 1a, the text engine:** `ui/utf8.h`; fonts with ranges, built accents, the
   base-letter fallback and the box; every text function on character boundaries.
2. **Stage 1b, the Latin glyphs** in `std`, `small` and `term` (so `bold` and `large`
   too), checked by eye.
3. **Stage 1c, editing and typing:** fields, selection, undo and the clipboard on
   characters; the keyboard page and hold menu, accent strokes, dead keys. **Done in the
   simulator 2026-12-10** (`ui/accent.c`, `ui/kbd.c`, `ui/silk.c`, `os/hidkey.c`,
   `utf8_lower`/`utf8_upper`/`utf8_is_letter`; `tests/ui/accents.txt`,
   `tests/unit/test_{utf8,hidkey,stroke}.c`).
4. **Stage 1d, languages:** Settings ▸ Language, `pda.h` revision 33, the manifest keys,
   the launcher's names; Lua, the Rust SDK and Studio. **OS side done 2026-12-10**
   (`os/lang.c`, `apps/language`, `sdk/examples/fruit.pda`, `tests/ui/language.txt`,
   `tests/unit/test_lang.c`, the guide's "Languages" chapter). **Rust SDK and Studio done
   2026-12-10:** `pda::lang` and a Rust Fruit Stand matching the Lua example's pictures
   (the Rust repo's `tests/fruit.txt`); Studio's App Details (Languages, Names), Check
   Package reading the string files with `lang_find()`, Project ▸ Add String Files and
   Device ▸ Languages... (its `src/langfiles.cpp`). Stage 1d is done.
5. **Stage 1e, the rest of the OS:** case and accent-blind Find and list searches, sorting,
   the Terminal's cells, Reader and Mail no longer folding text; the Apps repo's ASCII
   folding removed. **Done in the simulator 2026-12-10** (`ui/textcmp.c`,
   `tests/unit/test_textcmp.c`, `tests/ui/{searching,termtext}.txt`; the Apps repo's
   `webtext` crate).
6. **Stage 2:** Greek and Cyrillic glyphs. **Done in the simulator 2026-12-10**
   (`assets/fonts/*.font`, `tools/fontconv.py`'s aliases and composing, `os/lang.c`;
   `tests/ui/alphabets.txt`).
7. **Later:** the OS's own text in string tables and its first translations (each checked
   by a native speaker); dates and numbers by region; right-to-left layout; a font for
   Chinese, Japanese and Korean read from the card.

## The system's own screens (2026-12-14)

Almanac's own texts are in English, Spanish, French, German, Japanese, and since 2026-12-17 Italian, Portuguese
(Brazilian), Polish, Ukrainian and Greek. The user's first language that the
system has is shown (`os/tr.h`); a text without a translation shows in English.

- **The English text in the code is the key.** `assets/lang/strings.tsv` has a row per text and a column per
  language (it opens in a spreadsheet); `tools/trconv.py` makes `assets/gen/tr_table.c` and checks it: the same `%d`s
  in the same order, no text twice. A new language is a new column. **Each language is packed on its own**
  (raw DEFLATE, 2026-12-31): the nine take 195 KB of flash instead of 690 KB, and `os/tr.c` unpacks the user's
  language into PSRAM (`hal_tr_area`, 192 KB) on the first text asked for: about 16 ms on the RP2350 (estimated
  from 0.6 ms on the PC), never for English or a background wake that draws nothing. Lookups cost what they did.
- **The toolkit translates by itself** (`ui/font.c`): a text that is a constant of the firmware
  (`hal_is_const()`: an address in the flash, on a PC in the program's read-only data) is looked up when it is
  measured and drawn. What the user or a card app wrote is in RAM and never touched: a contact named "Home"
  stays "Home". So a new screen needs no code for it, only rows in the table.
- **Texts built in code** use `tr()`: `snprintf(b, sizeof(b), tr("%d of %d"), i, n)`. One and several are two
  texts (`n == 1 ? tr("%d day") : tr("%d days")`), never an added "s". Never write a translated text in a file or
  a setting, and never compare with one.
- **One English word, two meanings:** the second gets a key of its own ("Home button" beside "Home", `ui/silk.c`).
- **Too wide:** the forms are drawn for the English words. A translation that does not fit its button or label
  is written in the small font, then cut with "...". Keep button words short.
- **What is missing:** run a screen test with `PDA_TR_LOG=FILE` and then
  `tools/trconv.py --missing FILE de`. The everyday apps are covered; the texts of the expansion modules' apps,
  Terminal, Store, Mail's details and the Help pages (`assets/help/<language>.md`) are partly or all in English.
- **First versions:** nobody who speaks these languages natively has read them yet.
- **Plurals:** the code has one text for one and one for several. Polish and Ukrainian have more forms, so
  their "several" texts are written to fit any number ("%d godz.", "Pozycje: %d").
- Numbers and dates follow Settings > Date and Time, not the language (the welcome sets them by the language).

## Japanese (2026-12-14)

- **Characters** (`ui/font_ja.c`, `assets/fonts/ja/ja.font`, 713 KB of flash, read in place): the kana, kanji and
  signs of JIS X 0208, 6,760 characters in every UI font's size: M+ bitmap fonts (10 and 12 dots; bold made from
  them) and Shinonome (16 dots). Made by `tools/jafont.py`; licences in `assets/fonts/ja/`. They are asked for
  after a font's own characters, so Latin text looks as before, and signs such as ★ → ○ show for everybody.
  Half-width katakana show as full-width ones. Not there: kanji outside JIS X 0208 (①, 髙), the Terminal (its
  cells are too small), and Chinese-only characters.
- **Lines** break between characters (`ui_break_between`, `ui_text_break`), but none starts with 、 。 」 ー or a small
  kana, or ends with 「. All three wrappers use it: `ui_text_wrap`, text views and Reader.
- **The kana keyboard** (`UI_KBD_KANA` in `ui/kbd.c`; the user, 2026-12-14) opens from the "abc" corner when Japanese
  is the first language or あ is chosen: all 46 kana in their usual table. ゛゜小 changes the kana typed last (は ば
  ぱ; つ っ づ; や ゃ), holding a key offers the same forms (、 and 。 offer 「 」 ・ ？ ！ …), ア / あ switches
  katakana and hiragana, the language key goes to the other keyboards. Space makes kanji (below).
  `tests/ui/kanakbd.txt`.
- **A phone's number keys** (2026-12-20) type kana as Japanese phones do, * for ゛゜小 and Down for kanji: `docs/phone.md`
  "Kana on the number keys".
- **The flick keyboard** (`UI_KBD_FLICK`; the user, 2026-12-14), chosen as 日本語 フリック from the language key's
  list: the twelve keys of phones, about 46 x 19 pixels on the 4.4" panel. Touch a key for its first kana, or slide
  left, up, right or down for the rest of its row (か き く け こ); a cross shows them while the pen is down. や
  gives 「 and 」 to the sides, わ gives を ん ー, the punctuation key 、 。 ？ ！ …. ゛゜小, ア, 123, the language
  key, Space, Return and ▼ as on the kana table. Tapping the same key again within a second gives its next kana in place of the last
  (か き く け こ, then か again), as phones do; a flick never starts such a round. `tests/ui/flick.txt`.
  The Japanese keyboard last chosen (table, flick or romaji) is kept in the setting `kbd.ja` (`"kana"`,
  `"flick"`, `"romaji"`), so it survives a restart and goes into backups.
- **Romaji** (`ui/kana.c`): "ka" becomes か in the field as it is written, the same from the Latin page, the writing
  area and real keyboards. Choose 日本語 ローマ字 from the language key's list; the Latin page's "àé" key then says
  あ or ア and switches them, and Japanese means romaji until かな is chosen. The writing area's alphabet box switches
  あ, ア and abc (Ctrl+Space on a keyboard). `nn` or `n'` is
  ん, a doubled consonant っ, `-` ー, `,` 、, `.` 。 (not after a digit). Password, number and "no words" fields
  (mail addresses) always get Latin letters from romaji; the kana keyboard types kana everywhere.
- **Kanji while typing**: Space turns the kana into kanji, with a dictionary on the card (`docs/kanji.md`).
- **Dates** are written 2026年11月19日 (木) whenever the months' names are Japanese (`os/dt.c`).

## The language key (user, 2026-12-14)

With languages of more than one alphabet in Settings ▸ Language, the letters pages of the on-screen keyboard have a
globe beside the space bar:

- **A tap** shows the next language's keyboard, in the order of the user's languages. The alphabet written in the
  writing area follows.
- **Holding it** opens a list with the one in use ticked: slide onto one and lift, or lift and tap one; a tap
  elsewhere closes it. Languages that share a keyboard share a line ("English, Deutsch"); Japanese has three, かな,
  フリック and ローマ字, and a tap on the key goes to the one used last.
- **The writing area's alphabet box** works the same: a tap for the next alphabet, held for the list.

The list is drawn over the keys (`ui_kbd_list()` in `ui/kbd.c`), not as a dialog, so it works over any app or dialog.
`tests/ui/langkey.txt`.
