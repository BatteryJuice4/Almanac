# ST25R3916B NFC driver — bring-up plan

Our own driver for the ST ST25R3916B NFC reader/writer, to be written as
`firmware/drivers/nfc_st25r3916.c` (replacing today's "no chip" stub) behind the `hal_nfc_*`
interface in `firmware/hal/hal.h`. ST's RFAL middleware is **not** used (its license is a
proprietary SLA; `docs/licensing.md`). This is the implementation plan; the firmware is
written when the Rev 0/Rev 1 schematic assigns the chip's pins (open decision 5,
`docs/decisions.md`) — pins go in `pins.h` only with the user's approval (CLAUDE.md §6).

The register addresses, direct-command codes and the SPI framing below are now transcribed
from the datasheet **DS13541 Rev 8** (ST25R3916B / ST25R3917B / ST25R3919B) and captured in
the `st25r3916b-driver` submodule (`third_party/`). The higher-level RF flows (power-up/analog config,
anticollision, transceive timing, card emulation, wake-up tuning) still need checking
against the datasheet's RF sections and a real chip before they are trusted. Where a number
is called out as "verify" it has not yet been pinned to a datasheet line. The simulator
already exercises everything above this driver (`os/nfc_read.c`, `os/nfc_emu.c`,
`os/nfcbeam.c`, `os/mifare.c`); this driver only has to make the same calls happen on the
real chip.

## Status (2026-11-25)

The datasheet (DS13541 Rev 8) was obtained and the driver's **foundation is written and
host-tested**, independent of the board. The driver lives in its own MIT-licensed repo
(https://github.com/BatteryJuice4/st25r3916b-driver) and is vendored here as the submodule
`third_party/st25r3916b-driver`; `drivers/nfc_st25r3916.c` builds the `hal_nfc_*` layer on top of
it. Keep driver changes upstream and move the submodule forward, rather than editing the
vendored copy (`tools/bootstrap.sh` initialises it).

- `third_party/st25r3916b-driver/include/st25r3916_regs.h` — the full register map (spaces A
  and B), every direct command, the SPI operation-mode bytes, and the bit fields for IO
  config 1, operation control, mode definition, the interrupt/mask registers, FIFO status 1/2
  and the IC identity register, each with its DS13541 table reference.
- `third_party/st25r3916b-driver/{include,src}/st25r3916.{h,c}` — a transport-injected driver
  core: the board supplies one framed SPI transaction and a delay, and the driver does
  register read/write (with
  address auto-increment), space-B access (0xFB prefix), FIFO load/read, the four-register
  interrupt read/clear and mask, direct commands, and `st25r3916_probe()` (IC identity, the
  ST25R3916B reads type `00110`). No Pico SDK, no pins, so it builds for ARM and runs on the
  host.
- `third_party/st25r3916b-driver/{include,src}/st25r3916.{h,c}` also carry the **NFC-A
  reader RF flows** (DS13541 §4.2.13, ISO 14443-3): `st25r3916_field_on`/`field_off`
  (oscillator start with the `osc_ok` wait, `Adjust regulators`, reader mode at 106 kbit/s,
  field-on with initial RF collision avoidance and the guard time), `st25r3916_transceive`
  (FIFO TX via the number-of-transmitted-bytes registers, RX, with CRC/parity/anticollision
  framing flags and error/collision reporting), and `st25r3916_nfca_request`/`nfca_select`
  (REQA/WUPA and the anticollision + SELECT cascade, levels 1–3, returning UID/ATQA/SAK),
  and **NFC-A card emulation** `st25r3916_listen_start`/`listen_poll`/`listen_respond`/
  `listen_stop` (load the NFCID1/ATQA/SAK into PT_Memory, let the chip answer
  REQA/anticollision/SELECT automatically, then handle the reader's higher-layer frames over
  the FIFO; 4- and 7-byte UIDs), and **wake-up mode** `st25r3916_wakeup_start`/`wakeup_cause`/
  `wakeup_stop` (low-power tag detection: the chip sleeps with the oscillator off and wakes on
  its own timer to measure the antenna amplitude/phase, raising an interrupt when a tag detunes
  the antenna past a threshold; fixed calibrated or auto-averaging reference). Interrupts are
  awaited through the driver's optional `st25r_bus_t.wait_irq` callback.
- **Analog-config table** `st25r3916_set_analog_config`/`apply_analog_config`: the
  receiver/modulation/regulator values depend on the antenna, so `drivers/nfc_st25r3916.c` will
  supply them as a table of `{event, register, mask, value, space}` tweaks and the RF flows
  apply the right ones at each event (power-up, NFC-A poll, NFC-A listen, wake-up). Without a
  table the chip's reset defaults are used. The numbers are tuned per board against the real
  antenna (the driver repo's `examples/analog_config_example.c` shows the shape).
- `tests/unit/test_st25r3916.c` — a fake chip that checks the byte-level SPI framing
  (mode bytes, auto-increment, the space-B prefix, FIFO), the interrupt packing and the
  probe, **plus fake NFC-A cards** (answer REQA and both 4-byte and 7-byte-UID
  anticollision cascades, so `field_on` → `nfca_select` runs end to end; several cards at
  once collide bit by bit, and the driver resolves them and finds each in turn with HLTA) **and a fake reader**
  (selects the emulated card and exchanges a RATS/ATS pair, exercising
  `listen_start`/`poll`/`respond`). Confirmed from DS13541: SPI is mode 1 (CPOL 0, CPHA 1);
  register write `00`+addr, read `01`+addr; FIFO load `0x80` / read `0x9F`; PT_Memory load
  `0xA0`; direct commands `0xC0..0xFC` sent as-is; FIFO depth 512.

Still to write (needs a real chip and the final antenna): the board's own analog-config
values for our antenna (the table mechanism is in the driver; the numbers are tuned on
hardware). Added 2026-11-25 and host-tested: multi-card collision resolution and HLTA;
the other reader protocols and bit rates: `field_on_tech`/`set_tech` (A/B 106–848, F
212/424), ISO 14443-B (`nfcb_poll` with slots, ATTRIB, HLTB), FeliCa (`nfcf_poll`) and
ISO 15693 (`nfcv_inventory` with a mask search, `nfcv_transceive`; the driver codes 15693
itself in stream mode). Assumptions to check on the chip are listed in the driver's
README: the split-byte anticollision details, FeliCa's LEN byte, and the stream format.
`drivers/nfc_st25r3916.c` (written 2026-11-25, untested on hardware) wires the driver's transport
to spi1 and the chip's pins (`pins.h`, `docs/decisions.md` 2026-11-25), the `wait_irq`
callback to the IRQ pin, and implements `hal_nfc_*`. Left for the hardware: the analog
table for our antenna, and the wake-on-tap thresholds and their sleep current.

## 1. The part and how it connects

- **Chip:** ST25R3916B, high-performance 13.56 MHz NFC reader/writer with card emulation
  and low-power card detection. QFN32. Successor to the ST25R3916 (B adds/changes some
  analog and wake-up behaviour — **verify** the differences that matter to us).
- **Host bus:** SPI, up to ~10 MHz (**verify** max). The MCU is SPI master. The chip also
  supports I²C in some variants; we use SPI.
- **Pins the driver needs** (names for `pins.h`; numbers TBD at schematic time, §6):
  - `NFC_SCK`, `NFC_MOSI`, `NFC_MISO`, `NFC_CS` — SPI. Share SPI0 with the SD card only if
    timing allows; a dedicated SPI is safer for the transceive latency. **Decide at
    schematic time.**
  - `NFC_IRQ` — the chip's interrupt line to an MCU GPIO (wakes the MCU; see §7).
  - A power/enable path: the chip has no simple enable pin, so "powered down" is a
    low-power chip state (direct command), not a rail cut. If the whole NFC supply is
    gated by a load switch (power rule 4), that switch's enable is another pin. **Decide
    whether NFC has its own gated rail or stays powered in its own low-power mode.**
- **Analog front end:** the matching network and antenna are the hard part (open decision
  5): differential TX outputs, the receiver inputs, and the antenna tuning. The NFC
  antenna shares the back with the Qi coil — detuning near the coil must be handled
  (CLAUDE.md §2). This is a layout/analog task, reviewed with kicad-happy, not firmware.

## 2. SPI protocol

The ST25R3916B SPI frame starts with a mode byte whose top two bits select the operation
(DS13541 §4.3.3, Table 12 — confirmed, and encoded in `st25r3916_regs.h`):

| Operation | First byte | Then |
|---|---|---|
| Register write | `00` + 6-bit address | data bytes (auto-increment) |
| Register read | `01` + 6-bit address → `0x40`+addr | clock out data bytes |
| FIFO load | `0x80` | 1–512 data bytes into the FIFO |
| FIFO read | `0x9F` | clock out FIFO bytes |
| Direct command | `0xC0..0xFC` (the code carries the `11` prefix) | — |
| Register space-B access | `0xFB` prefix, then a normal read/write | the "space-B" registers |

Confirmed: CS (BSS) frames each transaction; SPI is mode 1 (clock polarity 0, clock phase 1),
MSB first; space B is reached by prefixing a register read/write with `0xFB`, active until
CS rises.

A thin layer wraps these: `reg_read/reg_write/reg_modify`, `fifo_write/fifo_read`,
`direct_cmd`. No dynamic allocation; a fixed scratch buffer for the FIFO (the chip's FIFO
is 512 bytes — **verify** the depth and the water-mark interrupts).

## 3. Power-up and configuration

Sequence (verify order and the specific registers/commands against the datasheet
"Initialization" / "Oscillator and regulators" sections):

1. Drive CS idle-high, SPI configured, then **Set Default** direct command to put every
   register in a known state.
2. Enable the oscillator and wait for it to stabilise (an oscillator-stable interrupt or a
   status bit — **verify** which). The 13.56 MHz carrier derives from it.
3. Configure the voltage regulators: either the "adjust regulators" direct command (the
   chip measures its own supply and sets the regulated voltages) or fixed values. **Verify**
   which the datasheet recommends for our supply.
4. Analog configuration: set the registers that pick the receiver gain, the AM/PM
   modulation depth, the driver resistance, and the demodulator. These are the values the
   antenna/match design dictates; they come out of the analog design and ST's antenna
   tuning guidance, not from firmware guesses. Leave them in a clearly marked table so the
   hardware designer fills them in.
5. Optionally run the chip's calibration commands (antenna calibration / the automatic
   antenna tuning if an AAT network is fitted — **decide** whether we fit one).
6. Mask off every interrupt, then enable only the ones we use (§7).

The driver exposes an init that returns false (and logs over USB serial) if the chip does
not answer — the OS already handles "no NFC" everywhere, so a missing or dead chip must
degrade gracefully, never hang (CLAUDE.md §5a).

## 4. The RF field and framing

- **Field on/off:** direct commands turn the transmitter on and off. `hal_nfc_off()` turns
  the field off and, unless wake-up mode is armed (§6), drops the chip to its lowest power
  state.
- **Bit framing and CRC:** registers choose the framing (number of bits in the last byte,
  whether the chip appends/checks the ISO 14443-A CRC, whether it generates/checks
  parity). This is exactly the `HAL_NFC_CRC` vs `HAL_NFC_RAW` split the HAL already
  defines: with CRC the chip does the CRC; with RAW the chip adds **no** parity and sends
  the bits verbatim, and the caller's buffer already carries the enciphered parity bit
  after every byte (this is what `os/mifare.c` relies on). **Verify** that the chip has a
  "no parity / transparent" mode that passes our parity bits through unchanged — this is
  the single most important thing to confirm for MIFARE Classic to work on hardware.
  The HAL's RAW buffers hold **one bit per byte** (as `os/mifare.c` builds them);
  `drivers/nfc_st25r3916.c` packs them for the FIFO (first bit = bit 0) and unpacks the answer,
  whose parity bits arrive in the stream with `no_rx_par` (2026-11-30, from a review).
- **CRC on receive:** the chip checks a received CRC unless the Auxiliary definition
  register's `no_crc_rx` is set; the driver sets it for every frame sent without a CRC,
  and for `ST25R_RX_NO_CRC` (`HAL_NFC_NO_RX_CRC`): MIFARE Classic's AUTH goes with a CRC
  but is answered by a bare 4-byte nonce. **Verify** both on a real Classic card.
- **A transceive** (`hal_nfc_transceive`): load the TX bytes into the FIFO, set the bit
  count and the CRC/parity mode, issue the "transmit with/without CRC" direct command,
  wait (on IRQ) for transmit-done then receive-done or a timeout, read the RX bit count and
  the FIFO, and report CRC/parity/collision errors as `HAL_NFC_E_CRC` / `HAL_NFC_E_PROTO`.
  Short frames (the 4-bit ACK/NAK, the 7-bit REQA) need the exact-bit-count registers.
- **Polling** (`hal_nfc_poll`): REQA/WUPA, then the ISO 14443-A anticollision loop to read
  the UID (4/7/10 bytes) and SAK, filling `hal_nfc_target_t`. ISO 14443-B and FeliCa
  (NFC-F) and ISO 15693 (NFC-V) use their own commands; the chip supports them, but our
  app only needs their presence/ID for now (`os/nfc_read.c` identifies them and reads no
  further), so NFC-A is the one to get fully right first.

## 5. Card emulation (acting as a tag)

`hal_nfc_listen()` puts the chip in **target mode** (card emulation) for NFC-A, answering
a reader as the tag in `hal_nfc_target_t`. The chip handles the low-level anticollision as
a target (it needs the NFCID/UID and SAK configured); above that, each received frame is
handed to our responder callback (`os/nfc_emu.c`), whose reply is loaded into the FIFO.
This drives the Type 4 beam inbox (`os/nfcbeam.c`) and the NFC app's "Act as Tag".

To **verify:** whether the B revision lets us emulate a chosen UID (the NFC app clones a
saved tag's ID in the simulator; a real chip may force a random UID in target mode — if so,
the app must say the emulated tag's ID differs). The responder must answer within the
frame-delay time; the callback runs in the driver's context and must not block (already its
contract).

We do **not** emulate MIFARE Classic (no Crypto-1 as a target); only Type 2/Type 4.

## 6. Low-power card detection ("Wake on NFC tap")

`hal_nfc_set_wake(true)`, called by the OS when the device turns off (only if the Settings
option is on), puts the chip in **wake-up mode**: it periodically measures the antenna
(amplitude and/or phase, and/or a capacitive measurement) with the MCU asleep, and pulls
`NFC_IRQ` when the reading changes enough to mean something came near. That IRQ is an MCU
wake source (`pwr`/`powman` — Phase 1/2), and on waking the driver posts `EVT_NFC` with
`HAL_NFC_EV_WOKE` (the sim already models this).

To **verify/measure on hardware** (CLAUDE.md §3 rule 7): the wake-up timer period and the
measurement mode that gives the lowest current while still detecting a tap, and the actual
sleep current with it armed (forum figures suggest a few µA for the chip plus tens of µA
for a tuned antenna — must be measured, logged in `docs/power-log.md`, and kept within the
sleep budget). If it is too costly, "Wake on NFC tap" stays an opt-in that warns about
battery, which the default-off Setting already supports.

## 7. Interrupts

One `NFC_IRQ` line into an MCU GPIO. On the edge, read the chip's main interrupt
register(s) (there are several — **verify** how many and their bits) to find the cause:
oscillator stable, transmit done, receive done/start, CRC/parity/collision error, FIFO
water-mark, the general-purpose/no-response timers, the wake-up event. The driver keeps a
small state machine per transceive and signals the waiting OS thread (a FreeRTOS task
notification / `hal_signal_event`), never busy-waits (power rule 6). While the device is
awake the IRQ is an ordinary GPIO interrupt; while it is off in wake-up mode the same pin
is a configured powman wake source.

## 8. Mapping `hal_nfc_*` to the chip

| HAL call | Chip work |
|---|---|
| `hal_nfc_present()` | Probe: read a known register / the IC-identity register and check the ST25R3916B ID. False (and the OS falls back) if absent. |
| `hal_nfc_poll(techs, target)` | Field on; REQA/anticollision (and B/F/V if asked); fill `hal_nfc_target_t`. |
| `hal_nfc_transceive(...)` | FIFO + framing + transmit/receive direct command; return RX bits or an error. |
| `hal_nfc_listen(as, fn, ctx)` | Target mode with `as`'s UID/SAK; hand each frame to `fn`, load its reply. |
| `hal_nfc_off()` | Field off; lowest power (or wake-up mode if armed). |
| `hal_nfc_set_wake(on)` | Arm/disarm wake-up mode; `NFC_IRQ` as a wake source. |

## 9. What this needs before it can be written and trusted

1. **Pins** in `pins.h` from the schematic (SPI, IRQ, any gated-rail enable), approved by
   the user (§6, open decision 5).
2. **The datasheet and ST's antenna/tuning application notes** to fill in every register
   address, bit, direct-command code, timing and the exact power-up and wake-up sequences
   — the "verify" points above.
3. **The analog/antenna design** (the matching network values and the analog-config
   register table), which comes from the hardware work, not firmware.
4. **A board with the chip** to bring it up (CLAUDE.md §5a "what needs real parts"),
   confirm the parity-pass-through mode for MIFARE, confirm emulated-UID behaviour, and
   measure the wake-up current. Until then the file stays the "no chip" stub and the OS
   runs NFC-free.
