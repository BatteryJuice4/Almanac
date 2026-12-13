# Suggestions waiting for a decision

Ideas that came up while working, which need the user's yes first: they touch the public API, a
file format, the hardware, or are big. **Nothing here is built.** (The user
went over the first list on 2026-12-12: what was agreed is in `docs/decisions.md`, and items 1 and 2
are for later; 3 onwards are new, 2026-12-13.) When one is decided, move it to
`docs/decisions.md`.

## 1. Native apps on chips that aren't Arm (2026-12-12)

C and Rust apps are Arm Cortex-M33 code, so on an ESP32 (Xtensa or RISC-V) they can't run; Lua
apps run everywhere. Our own Browser, Feeds, Maps and the others in Rust would be missing.

**Suggested, only if the final chip isn't an Arm:** a package may hold one `app.bin` for each kind
of processor (`app.riscv.bin`), the store builds and checks them all, and the loader learns
RISC-V's relocations.
**Needs your yes for:** the package format. **My advice:** wait until the chip is chosen, but let
this count in the choice: an Arm chip needs none of it.

## 2. A list of devices in the store's website (2026-12-12)

When others make devices, people will look for "what runs Almanac". A page with each device's
picture, parts and folder, made from its `device.cmake`.
**Needs your yes for:** a page on the store's site. **My advice:** later, when there is a second device.

# New on 2026-12-13

The order within each group is the order I would build them in.

## The OS

### 3. A low-battery warning, and turning off before it's too late

There is none today: the battery icon empties and the device stops. At 15 % a notice, at 5 % a
second one, and below that the device saves and turns off by itself, keeping the clock and the
alarms going. A half-written card is the worst thing that can happen to a device like this.
**Needs your yes for:** the levels, and turning off by itself. **My advice:** yes, first of all.
The levels are checked again when the real battery is measured.

### 4. Saving one record without writing the whole file

With 2,000 contacts, saving one still takes about 1.4 s (estimate), nearly all of it the card: the
whole `contacts.vcf` is written again. The change could go to a small file beside it
(`contacts.new`) in a few ms, and into the real file when the device is idle or before a computer
gets the card.
**Needs your yes for:** a second file that Desktop and the sync must know too, so a file format.
**My advice:** wait for a real card's speed on the board. With a few hundred contacts nobody will notice.

### 5. A trash can

Delete asks once and the record is gone. Deleted memos, contacts, events, to-dos, sketches and
recordings could stay 30 days in a **Trash** list, with Put Back.
**Needs your yes for:** a new folder on the card (`PDA/trash/`), and that private records in it
stay hidden. **My advice:** yes; it is cheap, and losing a record is what people remember.

### 6. Backup on the device itself

Desktop makes backups, but only at a PC. A nightly copy of the small files (contacts, calendar,
to-dos, settings), the last seven kept in `PDA/backup/`, with Restore in Settings. It guards
against mistakes and bad syncs, not against a lost or broken card.
**Needs your yes for:** the folder, and a background wake at night. **My advice:** yes, after 5.

### 7. Repeating to-dos

"Water the plants every 3 days": ticking it off makes the next one. Date Book's repeat rules are
there already.
**Needs your yes for:** a new `"repeat"` key in `todo.json`, which Desktop, the phone page and DAV
Sync must keep. **My advice:** yes.

### 8. Birthdays in Date Book

A birthday field in Address (the vCard's standard `BDAY`), shown as an all-day line in Date Book
and Today with the age.
**Needs your yes for:** the field; the file stays standard. **My advice:** yes, small.

### 9. Type to find in long lists

New in Messages offers the first 200 phone numbers, and Lookup in Mail the first 300 addresses.
With a big address book the end of the alphabet can't be chosen at all. A search line above such
lists would fix it, and help card apps too.
**Needs your yes for:** a new style in `pda.h` if card apps get it; without that, nothing.
**My advice:** yes, for the two built-in lists soon: it is a fault more than an idea.

### 10. Pictures of the screen

Home held down with a button saves the screen as PNG in `PDA/photos/`, for guides, bug reports
and the store's pages. Never while a private record or a password is on screen.
**Needs your yes for:** the buttons. **My advice:** yes, small.

## Apps (card apps, in Rust)

### 11. Trips
One page a journey: days, bookings, addresses, what to pack (from a list kept for next time),
expenses. Uses Date Book, Maps and To Do through the APIs that exist. **My advice:** the first
one I would make; it suits a pocket device without a phone's battery worries.

### 12. Crossword
Reads the open `.ipuz` format, and the stylus and the handwriting are made for it. Only puzzles
whose authors allow it are included. **My advice:** yes, after Trips.

### 13. Time Sheet
Start and stop on a project, hours by week, CSV out. **My advice:** yes; small.

### 14. Metronome and Tuner
The metronome needs only the buzzer; the tuner needs the audio module's microphone in `pda.h`,
which card apps can't use yet. **My advice:** the metronome any time, the tuner when there is a
second use for the microphone.

### 15. Transit
Timetables from a city's open GTFS data, made smaller on a PC as Maps does. Works without a
connection. **My advice:** later; timetables change often, so each needs somebody to keep it up.
