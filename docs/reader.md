# Reader

The built-in book reader (`firmware/apps/reader/`). Books are files in the card's
`PDA/books/` folder:

| Kind | Files | How it is read |
|---|---|---|
| Text | `.txt` | straight from the file, 3 KB at a time |
| Markdown | `.md` | the same; `#` headings drawn bold, other Markdown shown as written |
| EPUB 2 and 3 | `.epub` | turned into text once, then read like a `.txt` book, with chapters |
| Web pages | `.htm`, `.html`, `.xhtml` | the same; chapters from its headings |

Text is UTF-8. The fonts are ASCII only, so curly quotes, dashes and accented Latin
letters are shown as their nearest ASCII (`reader_text.c`); other characters as `?`.

## Reading

Tap low on the page (or press Down) for the next page, high (or Up) for the previous one.
Bookmarks popup / Book menu: add, jump to, delete bookmarks; Go to Start. Options ▸ Text
Size: standard or small (setting `reader.small`). Books with chapters get a **Chapters**
popup beside the bookmarks (then called **Marks**), the current chapter selected.

Each book's place and bookmarks: `PDA/books/bookmarks/<book>.json`, byte offsets into the
text (`docs/decisions.md` 2026-11-22). The list shows how far into each book you are, and
an EPUB's own title once it has been opened.

**Holding the pen on the page** (2026-12-31) offers Copy Text and Select Text... for the page
(`ui_text_hold_menu`), and on a Japanese word with a kanji (the character held or the one before it)
**Show Reading...**: the word shown selected, its reading in hiragana and, for an inflected word,
its dictionary form (磨い → 磨く (みがく)). `os/jreading.c` cuts the sentence around it with the
Japanese voice's dictionary on the card (`os/jmorph.c`), so the voice must be on the card. From the
first reading the dictionary **stays open** with a bigger cache (up to 768 KB, leaving the app 640 KB)
until the book closes, Read Aloud starts (the voice needs the memory) or Reader stops: measured on the
PC, a new sentence then reads 77-170 pages of 2 KB from the card instead of 165-240, and one looked at
before 15-60 instead of about 170 (`os/jreading.h` `jr_open`); without it the message says how to add it (Almanac Desktop's File ▸
Voices on Card). Not above the text as furigana: the smallest Japanese font is 10 dots against the
text's 12, so readings would not fit between the lines. **Send To...** (2026-12-31) beside OK hands
the word to another app (`open_share`): the dictionary form (or the word) on the first line and its reading
on the second, which Flashcards 1.1 (a card app, `"receives": ["text"]`) makes a card of after asking for the
deck; Memo Pad and To Do take it as they take any text.

**With keys alone** (2026-12-31): Options ▸ Preferences... (also Settings ▸ App Settings ▸ Reader) has
"Select words with the arrow keys", off by default so stray presses select nothing. On, Left and Right step a
selection through the page's words (in Japanese a run of kanji, hiragana or katakana), OK or a keyboard's Return
opens the hold menu on it, Back puts it away. Past the first or last word the arrows go to the controls (on a
phone until Back or another page). A PDA's buttons have no OK, so there it needs a keyboard.
Test: `tests/ui/readerkeys.txt`.

## EPUB and HTML books (`reader_book.c`)

The first time such a book is opened ("Preparing the book..."), it is converted:

- **ZIP:** `os/zip.c` reads the archive's directory, `os/inflate.c` decompresses
  (DEFLATE, RFC 1951; our own code, streaming through a 32 KB window, so chapters of any
  size work). CRC-32 checked.
- **EPUB:** `META-INF/container.xml` names the package file; its spine gives the reading
  order. Each file goes through an HTML-to-text converter: paragraphs separated by a
  blank line, `h1`-`h6` as `# ...` (bold), list items as `- ...`, `<hr>` as `* * *`,
  `<br>` as a line break, `<pre>` kept as written, entities decoded; `head`, `script`,
  `style`, `svg`, `math`, pictures and links left out.
- **Chapters:** from the table of contents, EPUB 2's NCX (`spine toc=`) or EPUB 3's nav
  (`properties="nav"`, the `epub:type="toc"` list), with `file.xhtml#id` targets placed
  where that element's text begins. A book without one gets each file's first heading;
  a web page gets every `h1`-`h3`.
- **Cache:** the text goes to `PDA/books/.cache/<book>` and the title and chapters to
  `PDA/books/.cache/toc/<book>` (`{"v": 1, "size", "mtime", "title", "chapters": [{"at",
  "name"}]}`). Made again when the book's size or time changes, or the converter's
  version (`RB_VERSION`) goes up; safe to delete (the place in the book may then move a
  little if the converter changed).
- **Not supported:** DRM-protected books (refused with a message: their text is
  encrypted), ZIP64, fixed-layout pictures-only books (no text found), fonts and
  styles, footnote links, pictures, right-to-left and non-Latin scripts (the fonts).
- **Memory:** 480 KB of the app heap (PSRAM) while converting (the archive's directory
  up to 128 KB, the package file and contents up to 112 KB, the inflater's window),
  freed afterwards. Limits: 2,048 manifest items, 1,024 spine files, 200 chapters.

Untested on hardware: the conversion's speed on the RP2350 and the card (a 1 MB book is
expected to take a few seconds).

## Tests

`tests/unit/test_book.c` (conversion, chapters, a protected book, damaged DEFLATE data),
`tests/unit/test_reader.c` (line layout), `tests/ui/reader.txt` and `tests/ui/epub.txt`; the hold
and its readings: `tests/ui/readerja.txt`, `tests/unit/test_jreading.c` (needs `PDA_JA_DIC`).
The test books are made by `tests/ui/epub/make_books.py` (original text).
