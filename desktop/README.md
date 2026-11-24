# Almanac Desktop

The companion app for the Almanac handheld, for Linux, Windows and macOS (Qt 6, C++17).
It works on the device's microSD card (mounted as a drive by USB sync, or in a card
reader), or on any folder that holds a `PDA/` folder (a backup, for example).

## What it does so far

- **Date Book**: month view (days with events underlined), the selected day's events, and
  an editor for the description, date, times, note and Private. Repeating events show
  their rule and can have their text and times changed; their dates and repeat rules are
  still edited on the device.
- **Address**: list with look-up, every field the device edits, Private, the card's
  stable ID and when it last changed.
- **To Do**: a table (done, priority, due date, text, private); edit in place, new,
  delete, purge completed items.
- **Memos**: list by title and an editor; Private.

Every change is saved to the card at once, through the same C code as the device
(`firmware/apps/*/*_db.c`, `os/vtext.c`, `os/json.c`), so the files stay exactly what the
device expects: the parts of a record the device does not understand are kept as they
were, damaged files are shown read-only and never overwritten, and each change gets a
change time (`docs/decisions.md`, 2026-11-24). Just opening and browsing a card changes
nothing.

Planned (CLAUDE.md, Phase 11): two-way sync between the card and a copy on the PC
(keeping both versions on a conflict), backup and restore, installing Lua apps and
firmware updates, Bluetooth sync (PDA Link), import and export for other programs.

## Building

Needs CMake 3.21+, a C/C++ compiler and Qt 6.2 or later (Qt Base; Qt Connectivity for
Bluetooth later). On Arch Linux: `pacman -S qt6-base qt6-connectivity qt6-tools`.

```bash
cmake -S desktop -B build-desktop -G Ninja && cmake --build build-desktop
./build-desktop/almanac-desktop /run/media/$USER/CARD     # or File > Open Card or Folder
ctest --test-dir build-desktop --output-on-failure
```

`--screenshot FILE --tab N` (with `QT_QPA_PLATFORM=offscreen`) saves the window and quits,
for checking it without a screen.

## How it is put together

- `core/desktop_hal.c` plus `tests/unit/fake_hal.c` (built with `PDA_HOST_REAL`) and
  `sim/fs_posix.c` are the device's HAL on a PC: `/sd` is the card folder
  (`fs_posix_set_sd_dir()`), `/flash` is the app's own data folder (it keeps the time
  zone there), the clock is the computer's, random numbers come from the system.
- The device code holds one data set at a time in its app heap (8 MB here), so the tabs
  take turns (`src/card.cpp`): showing a tab reloads its file. Files changed by the
  device or another program show up on **File ▸ Reload** (F5) or when switching tabs.
- Limits are the device's: 2,000 memos of up to 16 KB, 1,000 to-dos; the contact and
  event limits are about four times the device's.

Windows and macOS builds need CI or those computers (`sim/fs_posix.c` and the random
number source need small ports for Windows). Qt is LGPLv3 and linked dynamically; see
`docs/third-party.md` and `docs/licensing.md`.
