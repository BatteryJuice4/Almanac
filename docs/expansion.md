# Expansion modules (version 1)

A module slides into the **cartridge slot at the top rear** of the Almanac (a card-edge connector; the module's
board edge is the plug: `docs/decisions.md` 2026-12-25). The PDA powers it, reads its ID EEPROM, and opens the app that goes with it.
The first module is the Meshtastic radio (`docs/meshtastic.md`, later in Phase 8); ideas
for more are in `docs/modules.md`.

## Connector signals

| Signal | Rev 0 (Pico Plus 2 W) | Notes |
|---|---|---|
| GND | | at least two pins |
| VBAT | battery | unswitched, for modules with their own regulator; the module must draw nothing from it while EXP_3V3 is off |
| EXP_3V3 | load switch (TPS22917), enable on the TCA8418's COL9 | off unless a module is in and identified; Rev 0's switch has no current limit: the firmware checks the module's stated current (ID byte 12) |
| I2C SDA / SCL | GP4 / GP5 (the main I2C bus) | the ID EEPROM at 0x50; modules may add devices that do not clash with the PDA's own (0x34, 0x48, 0x51: `exp_i2c()` refuses them) |
| SPI SCK / MOSI / MISO | GP18 / GP19 / GP16 (shared with the microSD card, spi0) | |
| EXP_CS | GP6 | the module's SPI chip select (active low) |
| UART TX / RX | GP0 / GP1 (uart0) | PDA TX → module RX; 3.3 V levels |
| EXP_INT | GP2 (Rev 0: the TCA8418's COL8, waking through the keypad's INT) | module → PDA, active low, open drain; wakes the PDA |
| EXP_DET | the TCA8418's COL6 (Rev 0, block 6; ROW5 until 2026-12-27) | pulled up on the PDA, tied to GND on the module: low = a module is in; wakes the PDA |
| EXP_GPIO | a TCA8418 GPIO | spare, module-defined. **Not wired on Rev 0** (its TCA8418 pin carries EXP_INT, block 5, 2026-12-21) |

Rev 0's assignments are drawn in `hardware/rev0/sheets/11_modules.kicad_sch` (2026-12-21;
`firmware/devices/rev0/pins.h`). Rev 1 (RP2350B) has the pins to give every signal its own GPIO.

### The cartridge slot (block 11; user, 2026-12-25)

A right-angle card-edge socket, **Samtec HSEC8-120-01-S-RA** on the final board (30 µ" gold; Rev 0: the -L) (2 x 20 contacts at 0.8 mm, for a 1.6 mm board),
on the back at the top: the module's own board edge is the plug, its fingers on both faces. Odd pins on one face
(the face toward the Almanac's board), even on the other:

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | GND | 2 | GND |
| 3 | VBAT | 4 | VBAT |
| 5 | EXP_3V3 | 6 | EXP_3V3 |
| 7 | GND | 8 | GND |
| 9 | I2C SDA | 10 | I2C SCL |
| 11 | EXP_INT | 12 | EXP_DET |
| 13 | GND | 14 | GND |
| 15 | UART TX (PDA → module) | 16 | UART RX |
| 17 | EXP_GPIO (not wired on Rev 0) | 18 | EXP_CS |
| 19 | GND | 20 | GND |
| 21 | SPI SCK | 22 | SPI MOSI |
| 23 | SPI MISO | 24 | GND |
| 25 | PCM CLK (module → PDA) | 26 | PCM SYNC (module → PDA) |
| 27 | PCM IN (module → PDA) | 28 | PCM OUT (PDA → module) |
| 29-38 | reserved: leave unconnected on modules | | |
| 39 | GND | 40 | GND |

**On the module's edge:** the GND fingers (1, 2, 39, 40 at least) run longest, so they meet first; EXP_DET's (12)
runs shortest, so the Almanac sees a module only when it is fully in. The edge needs gold fingers (hard gold,
bevelled), and Samtec's recommended mating card layout (`hsec8-1xx-xx-x-ra-xx-xx-footprint.pdf` sheet 3, Fig. 5);
the 10 reserved places leave room for later modules (a second UART, USB) without a new connector.

**Call audio, pins 25-28 (user, 2026-12-31):** a module with a voice path (the cellular module's modem) sends and
takes its audio as PCM, so the Almanac's own microphone and speakers carry the call. The module is always the
clock's master (CLK, usually 2.048 MHz or 256 × the rate, and SYNC, a short frame pulse at 8 or 16 kHz); IN is the
module's voice to the Almanac, OUT the Almanac's microphone to the module; 16-bit mono, most significant bit first,
at 3.3 V (the module shifts its modem's 1.8 V). On the Almanac they go through a 74LVC125A on EXP_3V3 like the
other lines, so a module that is off takes nothing; a module without a voice path leaves them unconnected (100k
pull-downs hold them). Rev 1 and later only: Rev 0's board leaves 25-38 unconnected (the slot board passes all 40
through). A module says it has PCM in its ID EEPROM's flags: to add with the cellular module's hardware.

### The cartridge's size (from Samtec's drawings; user, 2026-12-25)

- **The plug:** the module board's edge, **17.25 mm wide** (dimension "M" for 20 positions), inserted **6.4 mm**,
  1.575 ± 0.152 mm thick (a 1.6 mm board), the edge chamfered 30° down to 0.45 mm. Fingers 0.55 mm wide at
  0.8 mm, 3.8 mm long (the short ones 2.8 mm: EXP_DET's). The plug sticks out **about 7 mm below the shell's
  bottom end** (6.4 mm in the socket, a little clearance). **No key slot:** Samtec's 10-, 20- and 30-position
  cards have none, so the **cartridge's shell keys it** (shaped so it only goes in one way round).
- **The slot board** (`hardware/slot`): the socket sits on a 1.0 mm board soldered onto the main board's back, so
  the card's centre line is **4.0 mm** above our board (3.00 mm above the socket's seat, Samtec's
  `hsec8-1xx-xx-x-ra-xx-xx-mkt.pdf` Fig. 1, plus the slot board). The module board's **inner face is 3.2 mm** up.
  Under it: an insulating floor (a 0.3 mm plastic sheet on our board, which has nothing on its back in the bay)
  and 0.3 mm of air, which leaves **about 2.6 mm for parts on the module's inner face**.
- **Its outer face:** in the 17.5 mm device the bay is 10 mm deep behind our board: card from 3.2 to 4.8 mm,
  **parts on the outer face up to 4.5 mm**, then the cartridge's 0.7 mm shell.
- **The case lip** (like a Game Boy Advance; user, 2026-12-25): the back of the case covers the **lower 10 mm** of
  the bay (from the socket's mouth up), so a heavy module can't lever on the socket or the main board. The lip is
  1.2 mm of plastic with 0.2 mm of clearance, so **under it the cartridge is 1.4 mm thinner: outer-face parts up
  to 3.1 mm** there, the full 4.5 mm above it.
- **The click detent** (user, 2026-12-25): a springy tab on each side wall of the bay, under the lip, catches a
  notch in each side of the cartridge's shell: **2.0 mm long, 0.8 mm deep, sloped both ways (45°), centred 5 mm
  above the shell's bottom end**, so it clicks in and comes out with a firm pull. The force is tuned with printed
  samples (it should hold more than the socket's own grip).
- **Flush or longer:** a flush cartridge fills the bay (about 60 x 21 mm seen from the back: the lower 10 mm under
  the lip, the top 11 mm showing, its label there) and ends at the case's top edge; a longer one (a radio with its
  antenna, a camera) carries on past the top edge with the same plug, lip zone and detent, and may be thicker
  above the case.

The board keeps an unpowered module off its buses by itself: I2C passes through two 2N7002
switches gated by EXP_3V3 (with 4.7k pull-ups to EXP_3V3 on the module's side), and SPI, the
UART and EXP_INT through 74LVC125A buffers powered from EXP_3V3 (high-Z with their supply off;
MISO is driven only while EXP_CS is low, since the microSD card shares it). ESD diodes sit at the
connector.

While no module is identified, EXP_3V3 is off and every signal pin the PDA drives is
high-impedance, so nothing powers a module through its I/O pins (CLAUDE.md §3 rule 5).
I2C and SPI are shared buses: a module must keep them released (high-Z) while its 3V3 is
off, and its pull-ups must go to EXP_3V3, not VBAT.

## ID EEPROM

Every module has a 24AA02 (256 bytes, I2C address 0x50, A2..A0 low) powered from EXP_3V3.
Multi-byte numbers are little-endian; strings are UTF-8, NUL-padded.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `PDAX` |
| 4 | 1 | layout version: 1 |
| 5 | 1 | flags: bit 0 uses the UART, bit 1 uses SPI, bit 2 uses EXP_INT, bit 3 open its app when plugged in, bit 4 power it only while its app runs (2026-12-05) |
| 6 | 2 | vendor id (0x0001 = this project; 0xFFFF = experiments, never shipped) |
| 8 | 2 | product id (per vendor) |
| 10 | 1 | hardware revision |
| 11 | 1 | reserved, 0 |
| 12 | 2 | most current drawn from EXP_3V3, in mA |
| 14 | 4 | UART speed in baud (0 = no UART) |
| 18 | 16 | app to open: a built-in app's short name (`mesh`) or an installed app's id |
| 34 | 32 | product name shown to the user ("Meshtastic Radio") |
| 66 | 186 | module-specific (apps read it with `pda_module_data()`; the Maker module's layout is in `docs/maker.md`) |
| 252 | 4 | CRC-32 (as zlib) of bytes 0–251 |

A module whose EEPROM has no magic, a newer layout version, or a wrong CRC is reported as
"unknown" and left unpowered. Writing an EEPROM: `tools/mkmodid.py` makes the 256-byte
image; program it with any I2C programmer (or the PDA console's `exp write`, later).

Known modules (vendor 0x0001):

| Product | Name | App | UART |
|---|---|---|---|
| 0x0001 | Meshtastic Radio | `mesh` | 115200 |
| 0x0002 | Camera Module (flags: UART, open, power only while its app runs) | `camera` | 2,000,000 (to check on hardware; 921,600 the fallback): `docs/camera.md` |
| 0x0003 | GPS Module (flags: UART, open, power only while its app runs) | `gps` | 9600: NMEA from a u-blox MAX-M10S, `docs/gps.md` |
| 0x0004 | Environment Sensor | `air` | none: I2C chips at 0x44 (SHT4x), 0x76 (BME280), 0x62 (SCD41) |
| 0x0005 | Keyboard Sled (flags: UART, INT) | none: typing goes to every app | 115200: HID boot reports from a CH32V003, `docs/keyboard.md` |
| 0x0006 | Audio Module (flags: UART, open, power only while its app runs) | `voice` | 921,600: the audio link from a XIAO ESP32S3, `docs/audio.md` |
| 0x0007 | Thermal Camera (flags: UART, open, power only while its app runs) | `thermal` | 921,600: frames of temperatures from the module's RP2350, `docs/thermal.md` |
| 0x0008 | Fingerprint Reader (flags: UART, power only while its app runs) | `security` (not opened when plugged in) | 57,600: the R503 reader's own protocol, driven by the OS (`os/fprint.c`), `docs/fingerprint.md` |
| 0x0009 | Maker Module (flags: UART, INT, open) | `terminal`; Meter (`sdk/examples/meter.pda`) drives its chips | 115200 by default; the Terminal's Serial Settings change the speed (`docs/terminal.md`). I2C chips at 0x49 (ADS1115) and 0x20 (TCA9534), module-specific ID data: `docs/maker.md` |
| 0x000A | Cellular Module (flags: UART, INT, power only while its app runs) | none (Messages is not opened when plugged in) | 115200: a SIMCom A7670's AT commands, driven by the OS (`os/cell.c`); the modem's RI is INT; while Cellular is on the module stays powered, also while the PDA is off. `docs/cellular.md` |
| 0x000B | Radio Module (flags: INT, open, power only while its app runs; the OS keeps it on while the radio plays) | `radio` | none: a Si4735 at I2C 0x11, `docs/radio.md` |

## Plugging and unplugging

1. EXP_DET goes low (interrupt; wakes the PDA). The PDA turns EXP_3V3 on, waits for it to
   settle, and reads the EEPROM (a few tries, as the contacts may still be bouncing).
2. If the EEPROM is valid, the module is "ready": the PDA enables what the flags ask for
   (the UART at its speed; EXP_INT as a wake source) and, with flag bit 3, opens its app.
   A module that was already in when the PDA started or woke from off does not open its app:
   the user's app comes back, unless Settings > Parts > "Open a module's app on waking" is on
   (`EXP_OPEN_ON_WAKE`, user 2026-12-25).
   Otherwise EXP_3V3 goes off again and the user is told "Unknown module".
3. EXP_DET going high is a removal: the PDA turns EXP_3V3 off, releases the pins, and
   tells the module's app (which, if open, says so and goes back to the launcher).

Modules should hold their state through a PDA sleep: the PDA keeps EXP_3V3 on while a
ready module is in, so a radio module can go on receiving and wake the PDA through
EXP_INT. Its sleep current counts against the PDA's battery (`docs/power-log.md`).

**Flag bit 4, "power only while its app runs"** (approved by the user 2026-12-05): for
modules that are useless with their app closed and costly to keep on, like the camera
(~300 mA while working, tens of mA idle). The PDA reads the EEPROM as usual, then turns
EXP_3V3 off again unless the module's app is running or about to open (flag bit 3). Each
time the app starts, EXP_3V3 and the UART come on and the app gets `EXP_EV_READY` again;
when the app stops (also when the PDA turns off, which stops the app first) they go off.
The module is still "ready" while unpowered (`exp_module()` describes it; `exp_powered()`
says whether it is on), but the PDA does not talk to it: I2C to it is refused, and its
EXP_INT and UART events are dropped. Such a module starts afresh every time, so it
**must announce itself when it has started** (the camera sends `INFO` unasked, besides
answering `HELLO`, `docs/camera.md`) and must not need to keep state between sessions.
Without the flag a module stays powered while plugged in, as before. `tools/mkmodid.py
--flags ...,apppower`.
