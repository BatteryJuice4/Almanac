# Fingerprint reader (product 0x0008) and the device lock

A module that recognises fingers (`docs/modules.md` §7): an R503-type reader that takes
the pictures, keeps the prints and matches them itself, so a print never leaves the
module and the PDA only ever hears "finger 3" or "not known". With it came a **device
lock** (the user's choice, 2026-12-06, `docs/decisions.md`): Security's "Lock at
power-on" shows a lock screen every time the device turns on.

**The password always works.** A finger is only a second way in: the lock screen and
every password question for private records accept the password whether or not a
reader is plugged in, and a lost or broken reader never locks anyone out.

**Status:** done in the simulator 2026-12-06 (the fake reader `sim/fprint_fake.c`,
`tests/ui/fingerprint.txt`, `tests/unit/test_fprint.c`). No board yet; untested on
hardware. Nothing to program on the module: the PDA speaks the reader's own protocol.

## Parts

| Part | What for | Notes |
|---|---|---|
| **R503** capacitive fingerprint module (or another of the family with the same command set) | 192 × 192 sensor, its own matcher and a library of 200 prints in its flash, a ring light (red, blue, purple) | about $10–20 *(check)*; 3.3 V, about 20 mA while taking a picture, its UART at 57,600 baud. Its 6-wire cable: VCC, GND, TX, RX, WAKEUP, 3.3VT |
| Microchip 24AA02 | the ID EEPROM at 0x50 (`docs/expansion.md`) | as every module |
| 100 nF + 10 µF | at the reader's supply | |

Approximate parts cost **$12–22** plus the board and the connector. No MCU.

**Power.** Everything from EXP_3V3, including the reader's touch supply (3.3VT). The ID
asks for "power only while its app runs" (flag bit 4, app `security`): the reader is off
unless Security is open, the lock screen shows, or a password question offers a finger
(the service keeps it on with `exp_keep_on`). So **a finger cannot wake the device**:
press the power button (or tap the screen), then touch the reader. Wake on touch (the
reader's WAKEUP output to EXP_INT, 3.3VT from a separate always-on supply) is a later
option; it would cost the touch circuit's standby current *(check the R503 manual)*.

## ID EEPROM

Flags: UART, power only while its app runs (`--flags uart,apppower`); app `security`
(its app is not opened when plugged in); 57,600 baud; 60 mA. No module-specific data.

## The protocol (`os/fp_proto.c`)

The R503 family's serial protocol, written from the module's user manual: packets of
`EF 01`, a 4-byte address (`FF FF FF FF`), a kind (command 01, data 02, answer 07, end
08), a length, the contents and a 16-bit sum; numbers most significant byte first. The
module sends `55` once when it has started. The commands used:

| Code | Command | Used for |
|---|---|---|
| 0x0F | ReadSysPara | is it there; its library size |
| 0x1F | ReadIndexTable (page 0) | which of slots 0–9 hold prints |
| 0x01 | GenImg | is there a finger (answers "no finger" until there is) |
| 0x02 | Img2Tz (buffer 1 or 2) | the picture's features |
| 0x05 | RegModel | two touches into one print (refused if not the same finger) |
| 0x06 | Store (buffer 1, slot) | the print into the library |
| 0x04 | Search (buffer 1, slots 0–9) | which finger this is |
| 0x0C | DeletChar (slot, 1) | delete a finger |
| 0x18, 0x19 | WriteNotepad, ReadNotepad (page 15, 32 bytes) | the secret that tells our reader from another |
| 0x35 | AuraLedConfig | the ring light: blue breathing while waiting, purple while adding a finger, blue on a match, two red flashes on a miss |

One command at a time; an answer not back within 1.5 s is asked again three times, then
the reader counts as gone. The PDA uses slots 0–9 only (ten fingers); prints the module
holds beyond them are left alone.

## The service (`os/fprint.c`)

- **Scanning** (`fprint_scan`): repeats GenImg until a finger is there, then Img2Tz and
  Search; after each attempt it waits for the finger to lift, so one touch is one attempt.
- **Tries:** after **5 wrong fingers** a finger is refused until the password is entered.
  The count is in the settings (`fp.tries`), so turning off and on (which restarts the
  firmware) does not give more tries.
- **Adding** (`fprint_enroll`): place, lift, the same finger again; a smudged picture is
  asked for again; two different fingers are refused and nothing is stored.
- The slots in use are kept in the settings (`fp.slots`, read again from the reader each
  time it starts), so "can a finger unlock?" is known while the reader is off; each
  finger's name is `fp.name.N` (the reader holds no names).
- No application can use the reader: the module API's UART calls answer "busy" for it
  (`pda.h` revision 7, like the GPS and the keyboard sled).

## Whose reader is it? (2026-12-12)

A reader answers "finger 0 matches" for whoever enrolled a finger in it. Without a check, anybody
could plug in their own reader with their own finger and open the device. So:

- **Pairing.** Adding the first finger deletes slots 0–9 of the reader and writes 32 random bytes
  into page 15 of its notepad (16 pages of 32 bytes in its flash, R503 manual 4.1). The device
  keeps only a hash (`fp.pair` in the settings).
- **Checking.** The secret is read and compared when the reader starts, and again after every
  match before it counts, so a reader swapped in between unlocks nothing either.
- **Only fingers added here.** Slots the reader holds that this device did not fill are ignored.
- **Another reader** offers no finger anywhere: only the password works. Security ▸ Fingerprints
  says so. Adding a finger to it makes the device forget the old ones, after asking.
- One reader at a time is trusted: a device with a built-in reader and a module uses one of them.

**What this does not stop.** The reader has no cryptography, so someone who gets hold of *the
user's own reader* can read the secret with a PC and copy it, replace a finger in a used slot,
or put electronics on the wires between the two. Take the reader along or use only the
password where that matters.

## Security

- **Lock: At power-on** (needs a password; turning it off asks for it; removing the
  password turns it off too). Saved as `sec.lock`.
- **Fingers:** the count; **Fingerprints...** asks for the password (never a finger),
  then lists the fingers: **Add** (name, then the two touches with instructions),
  **Rename**, **Delete** (from the reader). Without a password it says to set one first.
- Every password question for private records (`priv_unlock`) adds "Or touch the
  fingerprint reader." while the reader can be used; a known finger answers it. A wrong
  one shows the tries left.

## The lock screen (`os/lock.c`)

A hidden OS screen run in front of the app the device turns on into (`os_run` and after
a GPS doze). It shows the time and date, a padlock, "Locked", how to unlock, and
**Unlock** (the password question, which takes a finger too). A finger on the reader
unlocks it straight away. While it shows, Home, the app buttons, Find and the USB drive
do nothing and no app can open; the power button turns the device off (the app behind
the lock reopens next time, behind the lock again). The Digitizer at first start runs
before the lock (without it no one could tap the password).

**What the lock does not do:** the memory card is not encrypted (as `os/priv.h` says);
anyone who takes the card out can read it. The lock keeps people out of the device's
screens, not out of the card.

## Simulator

`exp insert fingerprint`. Fingers are numbers: `fprint finger N|smudge|none` puts one on
the reader or lifts it; `fprint stored SLOT N` puts a print in the library; `fprint slot
SLOT is N|empty` and `fprint led is MODE [COLOUR]` check; `fprint silent on|off` stops it
answering (`sim/README.md`).

## To check on hardware

- The commands and answers against a real R503 (the fake was written from the manual),
  especially ReadIndexTable's bit order, the ring light's parameters and the start-up
  byte's timing.
- That the notepad keeps its contents without power and through DeletChar, and that reading it
  takes well under 100 ms.
- Time from power-on to the first answer (the lock screen and password questions start
  the reader as they open).
- False accepts/rejects at the module's default security level (3 of 1–5).
- Current with the reader on, and that it draws nothing when EXP_3V3 is off
  (`docs/power-log.md`).
