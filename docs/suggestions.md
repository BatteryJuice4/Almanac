# Suggestions waiting for a decision

Ideas that came up while working, which need the user's yes first: they touch the public API, a
file format, the hardware, or are big. **The user said yes to items 3 to 15 on 2026-12-13**
(the order is in `docs/decisions.md`); each is taken out of here when it is built. Item 2 is for
later.

## 2. A list of devices in the store's website (2026-12-12)

When others make devices, people will look for "what runs Almanac". A page with each device's
picture, parts and folder, made from its `device.cmake`.
**Needs your yes for:** a page on the store's site. **My advice:** later, when there is a second device.

# New on 2026-12-13

The order within each group is the order I would build them in.

## The OS

### 9. Type to find in long lists: for card apps
Built into Messages and Mail (`ui_choose_find`). Left: the same dialog in `pda.h`, with the next
revision.

## Apps (card apps, in Rust)

### 14. Metronome and Tuner
The tuner needs the audio module's microphone, which card apps can't use yet. The metronome
needs only the buzzer, but (found 2026-12-13) an app can't keep the device on, so Auto-off would
stop it after 1 to 3 minutes. **Needs your yes for:** two additions to `pda.h` (revision 39, with
the type-to-find chooser): a call by which an app says it is busy, so Auto-off waits (never past
5 % of battery), and the microphone. **My advice:** both, in one revision.

### 15. Transit
Timetables from a city's open GTFS data, made smaller on a PC as Maps does. Works without a
connection. **My advice:** later; timetables change often, so each needs somebody to keep it up.
