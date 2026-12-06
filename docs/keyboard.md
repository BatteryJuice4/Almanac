# Keyboard sled

A thumb keyboard on the expansion connector (`docs/modules.md` item 4). Decided by the
user on 2026-12-06 (`docs/decisions.md`): a **WCH CH32V003** scans the keys and sends
**USB HID boot reports over the module UART**; a **4-row thumb QWERTY**; the PDA side,
the simulator and the sled's firmware were all written then. **Untested on hardware**.
The sled's firmware compiles without warnings (2026-12-06, xPack GCC 15.2.0 (riscv-none-elf) and ch32fun 544a62e (2026-12-06)): 4,100 B of the
chip's 16 KB flash and 288 B of its 2 KB RAM (4,148 B with the Caps Lock light).

There is no app. The PDA hands the reports to `os/hidkey.c`, which already types for a
Bluetooth keyboard, so typing, arrows, Home and Menu work in every app.

| Part | Where |
|---|---|
| Link (frames, messages) | `firmware/os/kbd_proto.[ch]`: the PDA, the simulator and the sled compile the same file |
| PDA service | `firmware/os/kbd.[ch]` (called by `os.c` for `EVT_EXP` and before turning off) |
| The sled's behaviour and layout | `modules/keyboard/src/sled.[ch]`, `keymap.[ch]` (pure C) |
| The sled's firmware | `modules/keyboard/ch32v003/` (ch32fun, MIT; pins, UART, standby) |
| Simulated sled | `sim/kbd_fake.c`, running `sled.c` itself (`exp insert keyboard`, `kbd ...`) |
| Tests | `tests/unit/test_kbd.c`, `tests/ui/kbdsled.txt` |

## The module

- Product id **0x0005** (vendor 0x0001), name "Keyboard Sled", flags **UART + INT**, no
  app, **115200 baud**, max current 5 mA. It is powered whenever it is plugged in (no
  "power only while its app runs": it has no app, and it must wake the PDA).
  EEPROM image:
  `tools/mkmodid.py --vendor 1 --product 5 --ma 5 --baud 115200 --flags uart,int --name "Keyboard Sled" -o sled.bin`
- The keyboard MCU's current (to measure): about 1–2 mA while the PDA is awake (24 MHz,
  sleeping between 1 ms ticks), about 10 µA in standby while the PDA is off (CH32V003
  datasheet, standby with the LSI off: **check** the figure and the pull-ups' leakage at
  bring-up). The standby figure counts against the PDA's 0.3 mA sleep budget.

## Keys

39 keys in four rows, wired as a 5 × 8 matrix (key k at row k / 8, column k % 8; key 39 is
a spare position). Fn's characters would be printed on the caps in a second colour.

```
   q    w    e    r    t    y    u    i    o    p        Fn: 1 2 3 4 5 6 7 8 9 0
   a    s    d    f    g    h    j    k    l   Del           @ # $ % & * - + =  Del
 Shift  z    x    c    v    b    n    m    ,   Enter     Caps ( ) : ; " ' / ?  Enter
  Fn  Home Menu [ Space ]    .    ←    ↑    ↓    →         Fn Home Menu Space ! ← PgUp PgDn →
```

- **Shift** gives capitals and the shifted symbols of the plain keys; **Fn + Shift** is
  Caps Lock (with a light on the sled, if fitted, following the PDA's Caps Lock).
- **Home** is the launcher (sent as Esc), **Menu** the menu bar (the Application key).
  Arrows repeat while held, as on a Bluetooth keyboard (hidkey: after 500 ms, every 70 ms).
- Each key's character is chosen when it goes down, so letting go of Fn before the key
  does not change it.
- Not on the keys: `_ ~ ` < > [ ] { } \ | ^` and Tab. The writing area still types them.

## The link (`os/kbd_proto.h`)

Frames are laid out like the Meshtastic bridge's: sync `0xAA`, length (2 bytes, little
endian: type + seq + payload), type, seq, payload (at most 24 bytes), CRC-16/CCITT-FALSE
over length..payload. 115200 baud 8N1.

| Type | Direction | Payload | Meaning |
|---|---|---|---|
| 0x01 HELLO | PDA → sled | version (1) | The PDA is awake and listening; the sled answers INFO. Sent when the module becomes ready (also after every wake, which restarts the OS), and when INT fires while the PDA is awake |
| 0x02 SLEEP | PDA → sled | none | The PDA turns off. Its last message until it wakes |
| 0x03 LEDS | PDA → sled | bits: 1 = Caps Lock | Sent whenever the PDA's Caps Lock changes |
| 0x81 INFO | sled → PDA | version, layout (1 = this one), keys (39), firmware (16 bytes, NUL-padded) | |
| 0x82 REPORT | sled → PDA | 8-byte USB HID boot report | Modifier bits (only Left Shift is used), 0, up to 6 usages; 0x01 in every slot when more than 6 keys are down (ErrorRollOver) |

Unknown types are ignored both ways, so either side can be newer.

**Lost frames.** The wire is a few centimetres long, but a frame can still be damaged (a
bad contact while clipping on). The sled sends its report again every **250 ms** while
any key is held, and the PDA lets go of every key if no report has come for **800 ms**
while keys are held (`hidkey_report_resent`). So a lost release stops a repeating arrow
within 0.8 s instead of never. A damaged length byte can make the decoder swallow the next
frame and the sync byte of the one after it; it is back in step by the third (the resends
cover it; `tests/unit/test_kbd.c` changes every bit of a frame).

## Sleeping and waking

1. Turning off (`os.c`, `power_off_now`): the PDA sends **SLEEP**, then sleeps.
2. The sled, once nothing is held, drives every column low and enters standby; a key
   pulls its row low and wakes it (EXTI lines 0–4), as does the PDA's next byte (RX on
   EXTI line 6).
3. A key while "asleep": the sled pulses **INT** (200 µs low) and does not send it. INT is
   a wake source (CLAUDE.md §3); waking restarts the OS, which reads the module again and
   sends HELLO. Keys still held then wait until they are let go, so the key that woke the
   PDA is never typed.
4. Woken another way (a tap, an alarm): the PDA's HELLO may arrive while the sled's MCU is
   still waking and be lost, so **any byte from the PDA after SLEEP** counts as "awake",
   and the RX edge that woke the MCU counts too. If even that was missed, the next key
   pulls INT, and the awake PDA answers it with HELLO (that one key is not typed).

The PDA must keep its UART TX idle (high) while off, or noise could wake the sled; the sled
has a pull-up on RX. Phase 2 (`hal_power_off` on the board) still has to make the module
INT a wake source; until then this flow runs in the simulator only.

## Pins on the CH32V003 (TSSOP-20 / QFN-20)

All 16 free GPIOs are used; PD1 stays SWIO for programming (a WCH-LinkE).

| Signal | Pins |
|---|---|
| COL0–7 (open drain; the column being read is low) | PA1 PA2 PD0 PD2 PD3 PD4 PC6 PC7 |
| ROW0–4 (pull-up inputs; EXTI 0–4) | PC0 PC1 PC2 PC3 PC4 |
| INT (open drain, to the connector's EXP_INT) | PC5 |
| UART TX / RX (USART1) | PD5 / PD6 |
| Caps Lock light (optional) | PD7, only if the option bytes turn NRST into a GPIO (**check** how with ch32fun's minichlink) |

Each switch has a diode (anode at the row), so Fn + Shift + a key cannot ghost.

## Bring-up checklist (when a CH32V003 is in hand)

Nothing below has been done; tick each step here as it passes. Needs: a CH32V003F4P6 on a
breakout or WCH's evaluation board, a **WCH-LinkE** (programs it over SWIO, PD1), a 3.3 V
USB-serial adapter, a scope or logic analyser, a few switches and diodes (anode at the
row), and later the Power Profiler Kit II (CLAUDE.md §3 rule 7).

**On its own, talking to a PC** (USB-serial on PD5 TX / PD6 RX, 115200 8N1, raw bytes):

- [ ] **Flash**: `make flash` (README); minichlink finds the chip and writes `main.bin`.
- [ ] **Clock**: the 1 ms tick is right at 24 MHz: a held key's report repeats every
      250 ms (step 5), not faster or slower.
- [ ] **UART and the link**: send HELLO `AA 03 00 01 00 01 CF D8`; it answers INFO
      (`AA 15 00 81 ...`: version 1, layout 1, 39 keys, "sled 1.0"). (These bytes come
      from `os/kbd_proto.c` itself.)
- [ ] **Matrix**: press each key (or join row to column with a diode) and check its
      REPORT: key k = row × 8 + column (`keymap.h`); all 39 positions give the right
      usage, Fn and Shift included (compare with `tests/unit/test_kbd.c`).
- [ ] **Debounce and resend**: a bouncing switch gives one report, not several; a held key
      repeats its report every 250 ms; letting go sends one empty report.
- [ ] **Rollover and ghosting**: seven keys give ErrorRollOver (`01` in all six slots);
      Fn + Shift + a key in the same rows and columns gives no ghost key (the diodes).
- [ ] **Caps Lock light** (only if fitted): find how minichlink turns NRST (PD7) into a
      GPIO, build with `SLED_CAPS_LED=1`; LEDS `AA 03 00 03 02 01 CD D0` lights it,
      `AA 03 00 03 03 00 DD F3` turns it off.

**Sleep and wake**:

- [ ] **Standby**: send SLEEP `AA 02 00 02 01 EB 1F`, let go of every key; the chip goes
      to standby. Measure its current with the pull-ups and the PDA's TX held high:
      target about 10 µA (check the datasheet's standby figure); log it in
      `docs/power-log.md`.
- [ ] **Wake by a key**: PC5 (INT) goes low for about 200 µs (scope), no REPORT is sent
      for that key, and keys stay silent until every key is up after the next HELLO.
- [ ] **Wake by the PDA**: after SLEEP, any byte on RX wakes the chip and counts as
      "awake". Measure the time from RX's first edge to the UART receiving again (how many
      bytes of a HELLO are lost), and check a key typed straight afterwards gets through.
- [ ] **EXTI port codes**: rows on port C and RX on port D wake it (`AFIO->EXTICR` in
      `main.c`: 0b10 = C, 0b11 = D); a pin on another port must not.

**With the PDA** (needs the Rev 0 board and Phase 2):

- [ ] The PDA's module INT (GP2) catches a 200 µs low pulse as a Pstate wake source; if
      not, lengthen `INT_PULSE_US`.
- [ ] The PDA keeps its UART TX high while off (else noise wakes the sled).
- [ ] Plugged in: the PDA logs `sled "sled 1.0", layout 1, 39 keys`; typing in Memo Pad
      matches `tests/ui/kbdsled.txt`; `kbd_bad_frames()` stays 0 while typing fast and
      while clipping the sled on and off.
- [ ] Turning off and waking with a key, then with a tap, behave as "Sleeping and waking"
      above; sleep current with the sled plugged in is measured and logged.
- [ ] The sled's current while the PDA is awake (about 1–2 mA expected) is measured.

## Still to do (besides bring-up)

- The schematic (the module's own board: the CH32V003, the ID EEPROM, the matrix, the
  light) and the mechanical design: key switches or a membrane, a case that holds the PDA,
  the connector's strength. Waits for the enclosure.
- Phase 2: the module INT as a Pstate wake source on the board.
