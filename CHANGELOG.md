# Changelog

What changed in each release of the Almanac OS. The full history, item by item, is in `docs/history.md`;
how releases are made is in `docs/releasing.md`. Versions follow `MAJOR.MINOR.PATCH`, 0.x until the OS runs on
its own board.

## Since 0.1.0 was prepared (not released)

- Lists that hold more than they show have a scroll bar with a thumb to drag (Settings, its pages, pop-up lists,
  choosers).
- `pda.h` revision 73: apps can borrow the front buttons (and a phone's soft and number keys) while open.
- Reader reads books aloud (SVOX Pico: English, German, Spanish, French, Italian; voices on the card). On the 8 MB
  board too since 2026-12-30: the voice borrows the Lua arena and the index cache while it reads.
- `pda.h` revision 74: audiobooks (`PDA/audiobooks/`, places kept) and the music player's speed (50-200 %, the
  pitch kept); Music has an Audiobooks tab.
- `pda.h` revision 75: apps can read text aloud with the system's voices; the Bible app reads a chapter where its
  translation has no recording.
- `pda.h` revision 76: the word being read aloud is known (and highlighted in Reader and Bible);
  a text view's nth match can be highlighted.
- Settings ▸ Voices downloads, deletes and chooses the voices; Memo Pad, Mail and the Browser read aloud too.
- Now Playing has « -15s Pause +30s » under its place slider, as Music and Bible.
- A screen reader (Settings ▸ Comfort): says what is tapped or reached with Tab, each screen's title, menus,
  drop-down lists, dialogs and short messages, in the reading voice.
- `pda.h` revision 77: card apps tell the screen reader what they draw (`pda_say`, `PDA_EVT_DESCRIBE`); the
  screen reader's **Touch to hear** mode: one tap says what is there, a second tap uses it.
- Settings ▸ Voices ▸ **Speak Aloud...**: hold Volume down to hear the time, new texts read aloud as
  they arrive (and who new email is from), an alarm's name said before it rings.

## Unreleased: 0.1.0 (prepared 2026-12-21, not tagged)

The first public release. **Everything runs in the simulator; nothing has been tested on the final hardware**, and
the firmware for the Pimoroni Pico Plus 2 W builds but has not been run on a board.

Release set: OS 0.1.0 with `pda.h` revision 70; Almanac Desktop 0.1.0, Almanac Studio 0.8.0, the Rust SDK 0.1.0
and the Store 0.1.0.

### The system
- A stylus- and key-driven OS in the style of a classic 1-bit PDA: forms, buttons, lists, fields, tables, menus,
  alerts, a writing area with our own single-stroke alphabet, an on-screen keyboard, word suggestions and spelling
  correction, a Japanese input with kana and kanji.
- Mono and colour themes, sizes read from the panel at run time (the 4.4" Sharp memory LCD by default, others in
  `docs/display.md`), left-handed layouts, large text, and every screen usable with keys alone.
- Nine languages besides English: Spanish, French, German, Japanese, Italian, Portuguese, Polish, Ukrainian, Greek.
- The user's data in open formats on the memory card (`.ics`, `.vcf`, `.md`, `.json`, `.csv`, `.eml`, `.gpx`,
  `.wav`, `.jsonl`), with trash and undo, private records sealed with a password, and backups.
- Sync over USB (the card as a drive), Wi-Fi and Bluetooth with Almanac Desktop and phones; beaming over infrared,
  NFC and Bluetooth.
- Power management written for weeks of battery: sleeping by default, everything optional powered off, Battery Use
  in Settings (estimates until measured).
- Signed firmware updates over Wi-Fi with two slots, falling back to the older one if the new one does not start.

### Built-in apps
Date Book, Address, To Do List, Memo Pad, Calculator, Clock and World Clock, Expenses, Sketch Pad, Voice Memo,
Photos, Camera (with QR and product barcodes), Reader, Mail, Messages and Calls (with a cellular module or the flip
phone), Weather, GPS, Mesh (Meshtastic, through a module), IR Remote, NFC, Thermal, Now Playing (MP3 and Opus,
Bluetooth headphones), **Radio** (FM with RDS, AM, shortwave, longwave; built in or a module; wake to radio in
Clock), Terminal (serial, SSH, a local shell), **SFTP** (files between a computer and the card),
Files, Store, Security, Macros, Trash, Find, Settings, Hardware Test.

### Apps from other people
- Card apps in Lua (`sdk/`), native C and Rust (`../Almanac-Rust`) through one versioned interface, `pda.h`
  (revision 70), with a games runtime (sprites, maps in the Tiled format, scenes, sound).
- Over 40 card apps in `../Almanac-Apps`, from Chess and Maps to Home (Home Assistant), Read Later (wallabag) and
  Chat (IRC, Mastodon, Matrix with encryption, verification and the key backup).
- The Store: signed catalogues, extra sources, one-file `.pda` apps.

### Devices
- The plans for the Rev 0 carrier board (a Pico Plus 2 W module; no schematic yet) and Rev 1, drivers for every part
  written from their datasheets, a port layer for other chips (`docs/porting.md`), and a flip phone's layout, keys and calls in the
  simulator (`docs/phone.md`).
- A bring-up kit for the first days with a board (`docs/bringup.md`).

### Known limits
- Untested on hardware: drivers, power figures, radios, speed (the simulator's device speed is an estimate).
- The final chip is not chosen.
- Matrix's encrypted rooms are not supported; SFTP has no FTP or FTPS.
