# Fuzz testing

Fuzzing tests a reader by feeding it huge numbers of random or slightly broken inputs and watching
for crashes. libFuzzer (part of clang) starts from real examples (a calendar, a web page, a Matrix
message), changes them in thousands of small ways (cut short, bytes flipped, parts repeated, numbers
made huge or negative), runs our code on each and keeps the inputs that reach code no earlier input
reached, so it works its way into corners a person would not think to test. The address and
undefined-behaviour sanitizers stop it the moment the code reads or writes memory it should not, even
when nothing visibly breaks yet.

It matters most for **what comes from outside the device**: a web page, a chat message, a beam or a
sync request can be written by anyone, and a reader that goes past the end of its buffer is how
devices are broken into. Nothing of it is in the firmware.

## The C fuzzers (`tests/fuzz/`, `tools/fuzz.sh`)

```bash
tools/fuzz.sh 600            # readers, 10 minutes (builds into ../build-fuzz; FUZZ_BUILD=DIR elsewhere)
tools/fuzz.sh 600 ja         # Japanese read aloud (PDA_JA_DIC=.../ja-JP_dic.bin for the most of it)
../build-fuzz/fuzz_readers crash-...                  # a saved crash again
FUZZ_SHOW=1 ../build-fuzz/fuzz_readers SEEDS/book-*   # each reader's result: do the inputs get in?
```

`fuzz_readers.c` (the first byte of an input picks the reader; seeds from `tools/mkfuzzseeds.py`, made
from the repository's own test files):

| Comes from | Readers |
|---|---|
| The network | JSON, HTTP answers and addresses, cookies, weather services, mail (MIME), the store's catalogue, app packages (`.pda`), firmware updates, the terminal (VT, Telnet) |
| Other devices | beams (IrDA, NFC, Bluetooth), the IrDA link, NFC tags (NDEF), QR codes, the sync link and its sealed messages (`linksec`), the Meshtastic bridge, the camera, keyboard, fingerprint, audio and thermal modules' links, GPS (NMEA), text messages (SMS PDUs) |
| Files from other programs | contacts (`.vcf`), calendars (`.ics`, web subscriptions too) and their repeat rules, expenses, to-dos, EPUB and HTML books, PNG and JPEG pictures, WAV, MP3 and Opus sound, ADPCM, ZIP, native apps' code, time zones, macros, gzip and DEFLATE |

Each input gets the app's memory to itself, as an app has (the harness gives it back before the next).
`fuzz_ja.c`: Japanese dictionaries, text and voices (`docs/voices.md`).

## The card apps' Rust crates (`../Almanac-Apps/crates/*/tests/noise.rs`)

Rust cannot overrun a buffer, but a panic on a bad answer still closes the app. Each crate that reads
what comes from outside has a small random-input test without new dependencies (the stable compiler
has no libFuzzer): its seeds changed at random a few hundred times inside `cargo test`, or longer with
`NOISE_ROUNDS=20000`; a panic fails the test and prints the input. `webtext` (web, Gemini and Gopher
pages, feeds, style sheets, addresses), `js` (pages with scripts through our page model; Duktape
itself is fuzzed upstream by OSS-Fuzz), `ircchat`, `matrixapi`, `mastoapi`, `dav`, `laterapi`,
`homeapi`.

## Found so far

- 2026-12-21: two bugs in the first readers (`docs/history.md` item 25).
- 2026-12-31: hts_engine indexed with a negative `size_t` in two places (undefined behaviour; its
  README's change 6); a feed date with a letter of several bytes at its start made `webtext`'s date
  reader panic (the Feeds app closed); in `dav` (calendar and contact sync), an attribute with `=` at
  the very end of a server's answer, and a `%` escape followed by a letter of several bytes, panicked
  (`%+1` was also taken as a byte).
- 2026-12-31, the readers added that day: 10 minutes clean.

Run them after changing a reader, and for longer (an hour or a night) before a release.
