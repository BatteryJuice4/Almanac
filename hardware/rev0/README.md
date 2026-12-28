# Rev 0 carrier board: the plan

Rev 0 is a 4-layer carrier (an inner ground plane; 2 layers until 2026-12-26) with a **Pimoroni Pico Plus 2 W** soldered on as a module (CLAUDE.md §10). The user
gave the go-ahead for the schematic on 2026-12-21. It is drawn **one functional block at a time**, each block
from its datasheet's reference circuit, checked with ERC and a kicad-happy review before the next.

**Status (2026-12-21):** nothing drawn yet. Two things wait for the user (below): the pin plan, because the
module has fewer pins than the provisional map assumed, and how the module is powered. KiCad is not installed
on this computer yet (`sudo pacman -S kicad kicad-library`, about 800 MB with its dependencies).

## What the module really brings out (checked 2026-12-21)

From Pimoroni's own schematic and pinout (sources at the end):

- **Edge pins (40, castellated, the Pico's layout): GP0-GP22 and GP26-GP28 only, 26 GPIOs.**
- **There are no inner pad rows.** GP30-GP39, GP44 and GP46 are not connected to anything on the board. The
  provisional map put 13 signals there (boost enable, front light, IrDA, buzzer, touch and keypad interrupts,
  RTC interrupt, battery and wheel ADC, sense enable, vibration). The NuttX page and Pimoroni's `pins.csv`, which
  it was based on, were wrong for this board; `pins.h` had marked them "to confirm".
- **GP26-GP28 are joined to GP40-GP42 through 1 kΩ** (the RP2350B's ADC0-2): those three edge pins are the
  only ones that can read a voltage. The provisional map used them for the display.
- Used on the module: GP23/24/25/29 (radio), **GP43 = VSYS sense** (150k/75k divider, on whenever 3V3 is),
  **GP45 = BOOT/user button**, **GP47 = PSRAM CS**.
- **USB data is only on the module's own USB-C** (no test pads). VBUS is on pin 40; VSYS (pin 39) is fed from
  VBUS through a Schottky diode (D2) on the module.
- **3.3 V comes from an AP7366EA LDO (600 mA, about 60 µA quiescent typical, 80 µA max)**, switched off by
  pulling pin 37 (3V3_EN) low. No battery charger on the module.
- Size 51 × 21 mm, 8.3 mm tall (the Qw/ST and debug connectors stand on top).
- The Qw/ST connector carries GP4/GP5 (I2C0); the 3-pin debug connector carries SWD.

## The pin plan that fits 26 pins (approved by the user 2026-12-21, for Rev 0 only)

Rev 1, on the bare RP2350B, goes back to the earlier plan with every signal on its own pin. Three changes
make everything fit on Rev 0:

1. **An 8-bit I2C output expander** (TI TCA6408A or a PCA9554-class part, about $0.30-0.50, address 0x20; check
   JLCPCB basic stock) for the slow on/off lines: they are set once and held, also asleep (its standby current
   is about 1 µA). Every enable gets a pull-down so its rail stays off while the expander resets (§3 rule 5).
2. **Three slow inputs move to the TCA8418's spare pins** (it already wakes the chip through its INT line):
   RTC INT, module detect, card detect.
3. **Two shared lines:** the touch controller's PENIRQ joins the keypad's INT on one wake pin (the NFC wake
   already pulls that line low through a 2N7002); on a wake the firmware asks the TCA8418 whether it has an
   event, and if not, it was the pen. And **one PIO pin drives both infrared transmitters**: the 940 nm LED's
   supply is switched by the expander, and the IrDA transceiver ignores TXD while shut down (TFDU4101 shutdown
   behaviour: *check the datasheet*).

| Pin | Signal | Was |
|---|---|---|
| GP0 / GP1 | Expansion UART TX / RX | same |
| **GP2** | **TSC2007 PENIRQ** (wakes; changed at block 5) | expansion INT (now the TCA8418's COL8) |
| **GP3** | **WAKE_INT: TCA8418 INT + NFC wake** (open drain, pulled up; PENIRQ left it at block 5) | module detect (now TCA8418) |
| GP4 / GP5 | I2C0 SDA / SCL (also the Qw/ST connector) | same |
| GP6 | Expansion SPI CS | same |
| GP7 | NFC IRQ | same |
| **GP8** | **Display SCLK (PIO)** | NFC power (now expander) |
| **GP9** | **Display SI (PIO)** | display DISP (now expander) |
| GP10-GP13 | NFC spi1 SCK / MOSI / MISO / CS | same |
| GP14 | **IR TX: the 940 nm LED and the IrDA TXD** (PIO) | IR LED only |
| GP15 | IR receiver output | same |
| GP16-GP19 | microSD spi0 MISO / CS / SCK / MOSI | same |
| **GP20** | **Buzzer PWM** (swapped with GP22 at block 3) | card detect (now TCA8418) |
| **GP21** | **IrDA RXD** (PIO) | SD power (now expander) |
| **GP22** | **Display SCS** (swapped with GP20 at block 3) | IR receiver power (now expander) |
| **GP26** | **Brightness wheel (ADC0, through GP40)** | display SCLK |
| **GP27** | **Front light PWM** | display SI |
| **GP28** | **Battery divider (ADC2, through GP42)** | display SCS |

**Expander outputs (8):** display DISP, 5 V boost enable, microSD power, NFC power, IR receiver power, 940 nm LED
enable, IrDA shutdown, sense enable (battery divider and wheel). **TCA8418 spares:** COL7 RTC INT (ROW4 until 2026-12-27), COL6 module
detect (ROW5 until 2026-12-27, swapped with CHG_STAT2 for routing), ROW6 card detect, COL4 vibration motor (output), **COL8 expansion INT** (block 5: in place of the
connector's spare EXP_GPIO, not wired on Rev 0). The keypad, charger, Qi and VBUS pins stay as they are.
No pin is left over; a second expander or a TCA8418 column can take later additions.

What this costs: one small chip and its two capacitors; the touch and keypad wake share a line (a key pressed
while the pen is down is read when the pen lifts); on/off lines change in about 0.1 ms over I2C instead of at
once (none of them is timed).

## How the module is powered (chosen 2026-12-21)

The power path (BQ25185 charger with its power path, then the TPS63802 buck-boost) makes 3.3 V on the carrier.
The user asked for whatever gives the module enough power and draws least; that is **option A**:

- **Our 3.3 V into the module's 3V3 pin (pin 36), with 3V3_EN (pin 37) tied low.** The module's LDO is off,
  saving its 60 µA (a fifth of the 0.3 mA sleep budget). The TPS63802 gives up to 2 A, far above the radio's
  bursts (about 0.3-0.4 A, *check the RM2 datasheet*) plus the rest; it also holds 3.3 V as the battery runs
  down, which the module's LDO could not. Fit bulk capacitors (about 2 × 22 µF) at the module's 3V3 pin.
- **The module's VSYS pin (39) is left unconnected.** Tying it to the charger's output would let USB push
  back into the charger through the module's VBUS diode (D2).
- **The leak:** the LDO has no reverse protection, so with 3V3 above VSYS a little current flows back through
  it into VSYS, and from there through two parts on the module: its 150k/75k sense divider (on whenever 3V3
  is; about 2.7 V over 225 kΩ, 12 µA) and **its 100 kΩ pull-up from VSYS to 3V3_EN (R5)**, which our low
  3V3_EN sinks (about 27 µA). **About 40 µA in all** (estimate, found while drawing block 1). *Measure at
  bring-up*; if it matters, remove R5 and R17 (the divider's top) on the module: both are unused on Rev 0
  (3V3_EN is tied low by us, the battery is read by our own gated divider on GP28). Even unreworked, it is
  below the LDO's 60 µA it replaces.

Not chosen: **B**, the charger's output into VSYS and the module's LDO making 3.3 V: its 60 µA always flows,
3.3 V sags as the battery runs down, and VSYS also gets USB through the module's diode, fighting the charger's
output unless another diode separates them.

Either way: the charger's input comes from the module's VBUS pin (USB-C on the module) and the Qi receiver's
5 V, each through its own diode, so neither feeds the other.

## Drawing state

- Files: `rev0.kicad_pro`, the root sheet `rev0.kicad_sch` (one sheet symbol per block), `sheets/NN_*.kicad_sch`,
  the project's own symbols in `lib/almanac.kicad_sym` (`sym-lib-table`). First drafts come from `gen.py`
  (helpers in `../tools/kisch.py`); once a sheet is edited in KiCad, edit it there and drop its function from
  `gen.py`.
- Check: `kicad-cli sch erc hardware/rev0/rev0.kicad_sch`. **With all 12 blocks drawn: 0 findings**
  (2026-12-21). kicad-happy on the whole schematic: 0 errors, 3 warnings, all accepted: 3V3_EN "missing pull-up"
  (held low on purpose, power option A), BQ25185 TS/MR "missing pull-up" (biased inside the chip, only the NTC
  to ground: SLUSF65B section 8.3.9), and no local datasheets folder.
- Review: kicad-happy (installed 2026-12-21, v3.0.3):
  `python3 ~/.claude/plugins/cache/kicad-happy/kicad-happy/3.0.3/skills/kicad/scripts/analyze_schematic.py
  hardware/rev0/rev0.kicad_sch --text --stage schematic`, plus a hand review (per block below). Block 1 was
  reviewed by hand only.

**Block 1 (2026-12-21): done as a draft.** U1 (the module, KiCad's Pico footprint
`Module:RaspberryPi_Pico_Common_SMD`: the same 40 castellated pads, no pads under the board), +3V3 into pin 36
with C1/C2 22 µF at the pin, VSYS open, 3V3_EN to GND through R1 (0 Ω: option B can be tried by removing it),
VBUS to `VBUS_USB` for block 2, RUN on a test point, I2C0 (GP4/GP5) with R2/R3 4.7 kΩ pull-ups (the module has
none: Pimoroni's schematic shows its Qw/ST connector without), power flags until block 2 drives +3V3, test
points TP1-TP6. No pin moves, so `pins.h` is unchanged. Hand review: decoupling at the pin (the module has its
own on the chip); no external connector in this block (USB is the module's own), so no ESD part; the RM2
antenna end needs a copper keep-out on every layer at the board's edge (noted on U1, for the layout); the
leak above. To check later: whether the module's footprint needs a cut-out for parts under it (the Plus 2 W's
underside), at the layout.

**Block 2 (2026-12-21): done as a draft.** USB (the module's VBUS) and Qi 5 V each through a B5819W Schottky
into the BQ25185 (SLUSF65B 7.2: 18k on ILIM/VSET = 4.2 V and 500 mA input, USB 2.0's; 1k on ISET = 300 mA
charge, 0.3 C for a BL-5C-size cell; CE low; a 10k B3435 NTC against the battery on TS; STAT1/2 to the
TCA8418, whose own pull-ups hold them, decisions 2026-11-26), VBUS 100k/150k to the TCA8418 (VBUS_DET).
SYS (4.5 V or the battery) is VSYS into the TPS63802 (SLVSEU9D 10.2: (220k + 200k)/75k for 3.3 V, 0.47 uH DFE201612E,
10 uF in, 22 uF out, EN tied to VIN, power-save mode). The battery on J1 (JST PH for Rev 0's holder leads), a
bidirectional 5 V ESD diode at the connector, and **the meter header J2** in series. The battery divider:
1M/1M switched on the battery side by an AO3401A (gate pulled up 1M, pulled down by a 2N7002 from SENSE_EN),
100 nF at GP28. **The TCA6408A expander moved into this block** (its eight outputs are the rails' switches):
0x20, RESET pulled up 10k, 1M pull-downs on each enable (100k pull-up on IRDA_SD). Test points TP7 VBAT and
TP8 VSYS. The TPS63802's VSON-HR footprint is not in KiCad's library: made from the data sheet at the layout.

kicad-happy on block 2, triaged: VBAT had no declared source (fixed: a power flag, the battery); the TPS63802
output estimate of 3.97 V assumes a 0.6 V reference (the data sheet's is 0.5 V: 3.30 V; false); "missing
pull-ups" on 3V3_EN (tied low on purpose), STAT1/2 (pulled up in the TCA8418) and TS (biased inside the
BQ25185 for its NTC): accepted; no datasheets folder (the PDFs are TI's, not kept in the repository): the pin
numbers were checked by hand against SLUSF65B, SLVSEU9D and SCPS192E.

**Pins moved with block 2** (`firmware/devices/rev0/pins.h`, same commit): the enables are the expander's pins
(`PORT_XPIN(n)`, a new `hal/port.h` feature: pin numbers from 100 go to `port/common/xpin.c` over I2C); the
battery reads on GP28 (ADC on GP42, GP28 kept floating); the display's SCS sits on GP22 for now (GP28 was its
provisional pin): **block 3 keeps SCS on GP22 and the buzzer takes GP20 in block 10**, a swap within the plan
(both plain outputs) since GP20 stays the card-detect line until block 7. Rev 1 keeps the earlier map in its
own `devices/rev1/pins.h`.

**Block 3 (2026-12-21): done as a draft.** The panel's 10-pin 0.5 mm FPC (J3; LCP2111038A sections 4, 8-1, 9:
1 uF at VDD and at VDDA, 100 nF at DISP, EXTMODE to the 5 V, both grounds and the connector's tabs to GND):
SCLK and SI on GP8/GP9 (PIO), SCS on GP22, DISP from the expander, EXTCOMIN from the RTC's CLKOUT (block 4)
through 10k. **+5V_LCD:** the adjustable TPS61099DRV from VSYS (SLVSD88M 8.2, its memory-LCD example: 2.2 uH,
10 uF in, 2 x 10 uF out), enabled by the expander's LCD_BOOST_EN; the divider is (1M + 1M)/470k (5.26 V, 2 uA) in
place of TI's 1M/249k (4 uA): with the FB pin's worst leakage (50 nA) the output stays under 5.12 V, inside
the panel's 4.8-5.5 V. Test point TP9. **Front light:** TPS61160DRV (SLVS791E typical application: 22 uH,
B5819W, 1 uF in, 1 uF 50 V out, since unplugging the LEDs lets it rise to the 38 V limit, 220 nF COMP), CTRL
PWM from GP27, 22 ohm sense resistor = **9.1 mA at full duty** (a first choice, CLAUDE.md §8 item 1: 10 ohm gives
20 mA), the four corner LEDs in series off the board on J4 (JST SH 2-pin). GP27's twin GP41 and the wheel's
twin GP26 are kept floating by their drivers.

To check when the parts arrive: the FPC connector's contact side and pin 1 end against the panel's tail (the
FH12 footprint is a placeholder for the parts Sharp names); the LED part (white, side-emitting, about 3 V,
rated for 10-20 mA).

kicad-happy on block 3: no new warning; it reads the boost's output as 5.008 V (right) and finds both
switching regulators and the LED driver; "no ESD" on J3 and J4 is accepted (inside the case, not user
connectors, CLAUDE.md §10 rule 4 covers the external ones).

**Block 4 (2026-12-21): done as a draft.** The RV-3032-C7 (application manual 8.3, a capacitor as the backup):
100 nF at VDD and at VBACKUP, the Seiko CPH3225A supercap on VBACKUP (charged by the chip's trickle charger, set
by the firmware), EVI to GND through 10k, test point TP10 on VBACKUP. INT goes to the TCA8418's COL7 (block 6; ROW4 until 2026-12-27)
with the TCA8418's own pull-up, so no resistor here; CLKOUT is the display's EXTCOMIN (through 10k, sheet 3).
Firmware: `TCA_RTC_INT` in pins.h in place of `PIN_RTC_INT`; `clock_rv3032.c` takes either. An alarm wakes
the board through the keypad's INT, and the RP2350's own timer wakes it on time as well; telling an alarm
wake from a key press is block 6's job (the shared wake line). The C7 footprint and the supercap's land
pattern are made at the layout (none in KiCad's library).

**Block 5 (2026-12-21): done as a draft, with a change to the pin plan.** The TSC2007 (SBAS405A Figure 19:
0.1 uF and 1 uF at VDD/REF; A0, A1 and AUX to GND, address 0x48) and the 4-wire panel's tail on a 1.0 mm
4-contact FFC connector (J5; the pitch and X+/Y+/X-/Y- order to match the panel chosen). **PENIRQ gets GP2 to
itself** and the expansion module's INT moves to the TCA8418's COL8, where the connector's spare EXP_GPIO was
(not wired on Rev 0). Why: sharing GP3 between PENIRQ and the keypad's INT needs two drivers watching one pin
(the port watches a pin for one driver at a time, and a pen held down keeps the line low under the keypad's
level interrupt); moving a slow line to the TCA8418 costs nothing that Rev 0 tests. Firmware: `TCA_EXP_INT`
in pins.h, `modules_conn.c` takes INT from either a pin or the TCA8418 (a module's call then wakes the board
through the keypad's INT), and the TCA8418 driver tells up to four parts about its status pins.

**Block 6 (2026-12-21): done as a draft.** The TCA8418 (SCPS215G section 9: 0.1 uF at VCC, RESET pulled up
10k, INT open drain pulled up 47k as WAKE_INT on GP3, which the NFC wake also pulls low in block 8) and the
4 x 4 matrix of the decision of 2026-11-26: a PTS810 switch and a 1N4148W diode at all 16 positions, row to
column (rows are the pulled-up inputs, columns are driven low in turn, SCPS215G 9.1.1), the 9 buttons of
`KEYPAD_MAP` fitted and the other 7 marked not fitted. Its spare pins as in the plan: ROW4 CHG_STAT1, ROW5
CHG_STAT2, ROW6 SD_DET, ROW7 VBUS_DET, COL4 VIB_EN, COL5 QI_STAT, COL6 EXP_DET, COL7 RTC_INT, COL8 EXP_INT,
COL9 EXP_PWR_EN (2026-12-27, for routing: EXP_DET swapped with CHG_STAT2, RTC_INT with CHG_STAT1). Firmware: `PIN_KEYPAD_INT` 3; module
detect on the TCA8418 (`TCA_EXP_DET`, COL6), which
`modules_conn.c` now reads from there too (a change posts the detect event as before).

**Block 7 (2026-12-21): done as a draft.** The card's supply through a TI TPS22917 load switch (SOT-23-6 in
place of the planned TPS22916, whose 0.78 mm chip-scale package is hard to assemble; SLVSEJ5 pin table: 10 nA
off, reverse blocking, quick output discharge through 100 ohm on QOD), ON from the expander's SD_PWR_EN; 1 uF
in, 10 uF + 100 nF at the socket, a footprint for a turn-on capacitor (not fitted), test point TP11. A Hirose
DM3AT push-push socket in SPI mode: 22 ohm in series on CS, MOSI and SCK, 47k pull-ups on CMD and DAT0-3 to the
card's own switched supply (none draws while it is off). Card detect to the TCA8418's ROW6 with **a 1M pull-up
on the board** instead of the TCA8418's ~105k (3 uA, not 31 uA, while a card is in). spi0 on GP16-19 is shared
with the module connector. Firmware: `TCA_SD_DET` (ROW6) in place of `PIN_SD_DET` 20; `card_sd.c` reads it
before each access; `tools/device.py` takes "or" lists (`!A|B`) in a part's pin list. GP20 is now free for
the buzzer (block 10).

**Block 8 (2026-12-21): done as a draft.** The ST25R3916B (DS13541 Rev 8, Figure 2, differential antenna) on
its own load switch (a TPS22917 as in block 7, ON from NFC_PWR_EN), in 3.3 V supply mode: 100 nF at VDD,
VDD_TX and VDD_IO plus 10 uF; the regulators' blocking 2.2 uF + 10 nF (VDD_RF with VDD_DR, VDD_A, VDD_D),
VDD_AM 2.2 uF + 22 nF, AGDC 1 uF + 10 nF (section 4.2.10); a 27.12 MHz crystal; I2C_EN low (SPI); spi1 on
GP10-13 and IRQ on GP7. The antenna network per driver: EMC filter (470 nH, 270 pF), series and parallel
matching capacitors and the receivers' coupling capacitors, **all marked "tune"**: the values are starting
points, set with the real antenna (ST's matching tool) at bring-up. The antenna connects on J7 (its flex at the
top of the back). Wake on NFC tap: IRQ turns on Q3 (2N7002, gate pulled down 1M) which pulls WAKE_INT low.
Test point TP12 on NFC_3V3. The thermal pad size of ST's VFQFPN32 is to check against its drawing.

**Block 9 (2026-12-21): done as a draft.** The remote's 940 nm LED with 15 ohm (about 130 mA peak) from its own
TPS22917 supply (IR_LED_EN), switched low-side by an AO3400A keyed from GP14 (100 ohm gate, 100k pull-down).
The 38 kHz receiver (TSOP38238) powered from the expander's IR_RX_PWR through 100 ohm and 1 uF, output to GP15.
The TFDU4101 from Vishay's recommended circuit (22 ohm + 4.7 uF on the LED, 47 ohm + 100 nF on VCC1), TXD on
GP14 too, RXD on GP21, SD from the expander (pulled up). **Shared GP14**: `ir_pio.c` takes the pin only to send
and refuses while IrDA is on; `irda_pio.c` keeps it while on and turns the remote LED's supply off;
`tools/device.py` allows this one pair. The TFDU4101 footprint is still to draw (no stock one).

**Block 10 (2026-12-21): done as a draft.** The buzzer: a CUI CMT-8504 magnetic transducer from +3V3, an
AO3400A keyed by GP20's PWM, a 1N4148W across the coil. The vibration motor on J8 (a coin motor glued in the
case), the same switch keyed by the TCA8418's COL4 (VIB_EN), 100 nF across it. The brightness wheel: a
100k potentiometer (footprint a placeholder until the case picks the thumbwheel) fed from SENSE_EN, its wiper to
GP26 with 100 nF. Firmware: `PIN_BUZZER_PWM` 20, `TCA_VIBRATE` 12 (COL4) in place of `PIN_VIBRATE`;
`vibrate_pin.c` writes the TCA8418 pin, only on a change.

**Block 11 (2026-12-21): done as a draft.** EXP_3V3 from a TPS22917 (ON from the TCA8418's COL9, held off by 1M
until it drives the pin; no current limit on Rev 0), 10 uF + 100 nF at the connector. The connector: a 2 x 9
2.54 mm header at first; **since 2026-12-25 the cartridge slot**, a Samtec HSEC8-120-01-L-RA (2 x 20, pin order in
`docs/expansion.md`). Isolation so that an
unpowered module takes nothing from the PDA's buses (CLAUDE.md §3 rule 5): I2C through two 2N7002 gated by
EXP_3V3 (sources on the module's side, so the body diodes block), 4.7k pull-ups to EXP_3V3; SCK, MOSI, CS and TX
through a 74LVC125A powered from EXP_3V3, MISO (enabled by EXP_CS: the card shares MISO), RX and INT back
through another (Ioff: high-Z and no input current with VCC at 0 V); 100k on MISO, 100k on RX and 10k on INT to
the module's side. DET to the TCA8418's COL6 through 1k (ROW5 until 2026-12-27). ESD: two SRV05-4 (VP on EXP_3V3) and single TVS
diodes on MISO, DET and VBAT. EXP_GPIO (pin 10, now 17) is not wired. No pin changes.

## The blocks, in order

Each is one commit: the block, its reference circuit, ERC clean, review findings fixed or recorded.

1. **The module and the carrier's skeleton:** the Pico Plus 2 W footprint (castellated, Pico pinout), power
   flags, the I2C bus with pull-ups, the test points of `docs/bringup.md`.
2. **Power:** USB VBUS and Qi diode-OR, BQ25185 (SLUSF65B reference circuit), battery connector with ESD and the
   **meter header** in the battery line (a jumper for the PPK2), TPS63802 (its data sheet's layout example),
   the gated battery divider, and the TCA6408A that switches the rails (moved here from block 6).
3. **Display:** the 10-pin FPC, the TPS61099 5 V boost (adjustable DRV version), EXTCOMIN from the RTC through a
   series resistor; the front light's TPS61160 and four corner LEDs.
4. **RTC:** RV-3032-C7 with the CPH3225A supercap (the notes in CLAUDE.md §8).
5. **Touch:** TSC2007 and the 4-wire touch panel connector.
6. **Buttons:** TCA8418 4 × 4 matrix, the shared wake line (the TCA6408A is drawn in block 2).
7. **microSD:** socket with card detect, load switch, series resistors.
8. **NFC:** ST25R3916B with its matching network to the antenna flex connector (ST's reference design), load
   switch, the 2N7002 wake.
9. **Infrared:** 940 nm LED and MOSFET, TSOP receiver with its RC filter, TFDU4101.
10. **Sound and feel:** buzzer driver, vibration motor MOSFET and diode, brightness wheel.
11. **Expansion connector:** its signals, EXP_3V3 load switch, ESD.
12. **Qi receiver** (part still open, CLAUDE.md §8 item 3).

**Block 12 (2026-12-21): done as a draft.** A ready-made 5 V Qi receiver module (coil and receiver) on J10, a
JST PH 2-pin: the receiver chip for the final board is still open (CLAUDE.md §8 item 3), and this board only
needs to test the charging path and the coil's place beside NFC. Its 5 V to QI_5V through a 0 ohm link (remove
to run without Qi), a 6 V TVS and 10 uF; QI_5V joins USB through D2 (block 2). "Power present": 68k / 100k into
the TCA8418's COL5 (3.0 V at 5 V; 30 uA only on a pad). The firmware turns NFC listening off while it is high.
**All 12 blocks are drawn.** Left for the board: placement with the case (draft below).

**Sourcing (2026-12-21): every part has an LCSC number**, in one table at the top of `gen.py`, each checked in
stock on JLCPCB's parts search, with its size and value matched to the schematic. Four have none, each with a
`Sourcing` note: the module (from Pimoroni), the panel's connector J3 and the CPH3225A (not at LCSC: DigiKey or
Mouser) and the thumbwheel (off the board). Substitutes chosen for stock: the front light's inductor is the
Sunlord SWPA3015S220MT (Taiyo Yuden's NR3015T220M is obsolete; check its pads at placement); the NFC crystal is
NDK's NX2016SA with CL 10 pF, so its load capacitors are 15 pF; the RV-3032-C7 is the grade LCSC stocks; the IR
LED is the Everlight IR26-21C. Check the SRV05-4-P-T7's pinout against ProTek's before ordering.

**Assembly and the setup fee.** JLCPCB charges a setup fee (about $3) for each extended part kind per order;
basic and preferred parts carry none. The board was reworked for it: easy parts are **fitted by hand** (field
`Fit` = `hand`: the buttons, buzzer, JST connectors, pin headers, IR receiver, plus the four above), odd resistor
values became basic or preferred ones (charger ISET 1k = 300 mA charge; front light sense 22 ohm = 9.1 mA;
TPS63802 divider (220k + 200k)/75k = 3.30 V, 6.7 uA; TPS61099 divider (1M + 1M)/470k = 5.26 V, inside the panel's
4.8-5.5 V), Q7/Q8 are 2N7002 (basic) instead of BSS138, and the ESD diodes are H5VLD3B and the Qi TVS another
maker's SMF6.0CA, both preferred. Result: 184 parts in 66 kinds for JLCPCB, 23 of them extended (was 40, about
$70 instead of $120 an order), and 22 parts in 11 kinds by hand. The rest have no basic or preferred equivalent in
JLCPCB's libraries (checked against the full lists: 351 basic, 1235 preferred): the TI chips, NFC chip, RTC, I/O
expanders, buffers, load switches, power inductors, the NFC crystal and matching capacitors, thermistor, IR LED,
IrDA, card socket and touch connector. `python3 hardware/tools/jlc_bom.py hardware/rev0/rev0.kicad_sch -o DIR`
writes `jlc_bom.csv` (to upload) and `hand_fit.csv` (to buy and solder).

**Ordering: step by step in `ORDERING.md`.** **Assembly files (2026-12-27, after the user's layout review): `hardware/rev0/fab/`.** `jlc_bom.csv` (186 parts
in 66 kinds), `hand_fit.csv` (24 parts in 12 kinds) and `jlc_cpl.csv`, the pick-and-place file made by
`python3 hardware/tools/jlc_cpl.py hardware/rev0/rev0.kicad_pcb hardware/rev0/fab/jlc_bom.csv -o hardware/rev0/fab`:
only the BOM's parts (JLCPCB refuses a placement row with no BOM line), so the hand-fitted parts, the 11 not
fitted (C29, D16-D20, SW12-SW16) and the fiducials are left out. Every assembled part is on the top, so
**Economic assembly** will do; the 18 parts on the back are all fitted by hand. Positions are in mm in KiCad's own
coordinates, as the Gerbers are; rotations are KiCad's, uncorrected: check the 52 parts in
`orientation_check.csv` (ICs, diodes, transistors, the thermistor, crystal and connectors J5/J6) in JLCPCB's
placement preview, and put any correction found there in `ROT_FIX` in `jlc_cpl.py`.
**Gerbers and drill:** `hardware/tools/jlc_gerbers.sh hardware/rev0/rev0.kicad_pcb hardware/rev0/fab` writes
`fab/gerbers/` (11 layers, PTH and NPTH Excellon in mm) and `fab/gerbers.zip`, the file to upload. Checked with
kicad-happy's Gerber analyzer: every layer and both drill files there, 80 x 130 mm, 4 layers, 1378 vias of 0.3 mm
(its two paste warnings count vias as pads: expected). Order settings: 4 layers, 1.6 mm, min track and gap 0.15 mm,
min hole 0.3 mm, via 0.6 mm. Run all three again after any change to the board or schematic.

**Footprints (2026-12-21): every part on the board has one**, and every symbol pin has its pad (checked from the
netlist, 233 parts). Our own, in `almanac.pretty` (made by `footprints.py`, listed in `fp-lib-table`), each from
its maker's land pattern: the TPS63802's VSON-HR 10 (TI SLVSEU9D, DLA0010A), the RV-3032-C7 (Micro Crystal
manual rev 1.3, 9.1), the TFDU4101 side view with its paste strip (Vishay rev 2.5, Fig. 4; lenses at the board
edge) and the CPH3225A (Seiko MicroBattery catalogue rev05, page 21; check the + mark on the parts). The panel's
connector is now the Molex 54548-1071 (stock footprint), a lower-contact 0.5 mm 10-pin as Sharp asks (Sharp's
Molex 51441 is obsolete); check its stock, and which end is pin 1 against the panel's FPC, at placement. The
brightness wheel sits in the case and plugs into J11 (JST SH 3-pin), so the board doesn't depend on which
thumbwheel the case takes (RV1 stays in the BOM, off the board). The generator now gives a placed part its
library symbol's footprint when none is named (the custom chips had an empty one).

**Placement (2026-12-21): a first draft, for the user to review.** `rev0.kicad_pcb` was made by `place.py`
from the schematic (every pad has its net, each footprint is linked to its symbol, so KiCad's "Update PCB from
schematic" works from here on); the board file is now the source and `place.py` refuses to run over it without
`--force`. Pictures: `img/placement-front.png` (the screen side) and `img/placement-back.png` (seen from behind).
**The outline (80 x 130 mm, 3 mm corners) and the four M2 holes at (3.5, 3.5), (76.5, 3.5), (3.5, 126.5) and
(52.5, 126.5) were approved by the user on 2026-12-25.** From now on they change only with the user's say (CLAUDE.md
§10 rule 7), and so do the connector positions as drawn on that date.
**Redrawn 2026-12-25 (user: modules as cartridges, NFC and Qi stacked; `docs/decisions.md`).** What changed:
- **J9 is the cartridge slot:** a Samtec HSEC8-120-01-L-RA right-angle card-edge socket (2 x 20, 0.8 mm, a 1.6 mm
  module board lying parallel to ours; LCSC C4808067, about $11.47), on the back, centred, its mouth up at
  y 22 mm. Above it the **module bay** (10-70 x 0.8-21.5 mm) stays empty on the back; the cartridge slides down
  into it from the top edge and may stick out above it, as a game cartridge does. Body 24.6 x 12.05 mm, 5.2 mm tall.
  Footprint `almanac:Samtec_HSEC8-120-01-x-RA` from Samtec's recommended PCB layout
  (https://suddendocs.samtec.com/prints/hsec8-1xx-xx-x-ra-xx-xx-footprint.pdf, rev AA): two pad rows, two 1.40 mm
  locating holes and two 0.81 mm solder tabs (paste in hole) that come through on the front, kept clear there.
  The **final board uses the -S version** (30 µ" gold, for many insertions; user, 2026-12-25); Rev 0 the in-stock -L.
- **The slot board (user, 2026-12-25):** the socket now sits on a small board of its own (`hardware/slot`: 30 x 15 mm,
  1.0 mm, 40 castellated pads at 1.27 mm), soldered by hand onto J9, which is now its land pattern
  (`almanac:SlotBoard_Land_40`, each pad a socket pin, so the netlist is unchanged) with clearance holes for the
  socket's posts and tabs. It lifts the cartridge 1 mm: its inner face 3.2 mm above our board, about 2.6 mm for a
  module's inner-face parts. J9's place is the same (mouth at y 22); the land reaches y 38.4, clear of the battery.
- **The battery moved down 10 mm** (now 40-74 mm) to make the bay deeper; J1, J10 and J2 moved below it.
- **NFC + Qi: one combined coil lying on the battery** (drawn on B.Fab, centred on the battery, about 8 mm
  above the board's centre): J7 (NFC) moved beside it at the battery's top-left, J10 (Qi) below it.
- The module sheet's buffers (U17, U18) and ESD parts moved to the front under the slot; J4 (front light) to the
  side; the back's NFC and card test points beside the slot.
- Note for the case: the infrared receiver's three through-hole pins (U14) come through inside the bay: trim
  them short; the bay's floor (a plastic sheet) covers them. The socket holds the cartridge's board with its centre
  line 3.00 mm above its seat (Samtec's drawing; an earlier note here said 1.25 mm, which was wrong); with the slot
  board, 4.0 mm above ours. The case's back covers the bay's lower 10 mm (a lip, user 2026-12-25) and holds the
  springy tabs of the click detent (`docs/expansion.md`).
- **Side keys and buzzer (user, 2026-12-25):** power, volume + and volume − are on the right edge (vol + at
  y 46 mm, vol − at 54, power at 66), three Omron B3U-3000P side-pressed switches on the back with their plungers
  at the board edge (hand-fitted); SW1 left the front. The buzzer BZ1 moved to the bottom edge near the centre
  (44, 123) for a grille in the case's bottom. J4 (front light) moved up to (72, 30) to make room. The USB-C stays at
  the bottom right: it is the module's own port (the final board centres it). Rev 0 has no headphone jack (no
  codec); the final board puts it on the bottom edge near the left corner (user, 2026-12-25).
- J9 sits on the back, the hand-fitted side: hand-soldering a 0.8 mm socket works but is fiddly; JLCPCB's
  two-sided assembly is the other choice.

- **Board 80 x 130 mm**, 4 layers (since 2026-12-26), 1.6 mm, 3 mm corners: the 4.4" panel portrait (75.2 x 94.8) with 10 mm above it
  for the infrared parts and card socket and 25 mm below for the buttons; a case about 86 x 136 mm. Four M2 holes:
  three corners and (52.5, 126.5), since the module takes the bottom-right corner.
- **Front (F, the screen side)**: every machine-placed part, so JLCPCB assembles one side only. Behind the panel
  only parts under 2 mm (the tallest: J3/J5 about 2 mm, the card socket 1.7 mm, L3 1.5 mm), so the panel needs a
  gap of about 2.2 mm over the board. Top edge: microSD (card in from the top), IrDA (lenses at the edge), IR
  receiver and LED. Right edge, mid-height: J3, its opening facing the edge, for the panel's FPC folded back
  under the glass (the FPC leaves the panel's long edge; portrait with it on the right is `LCD_ROT` MIP_ROT_90 or
  270, set at bring-up). J5 under the panel's bottom edge, for the touch tail folded round it. Below the panel:
  APP1 APP2 | a d-pad | APP3 APP4 (power moved to the right side, 2026-12-25).
- **Back (B)**: only hand-fitted parts. The module, USB-C at the bottom edge (bottom right seen from the front),
  its radio's end up; a rule area keeps copper off both layers past that end and between its rows of pads (its
  pads stay reachable), and the front stays empty there. The battery bay (53 x 34, nothing on the board there),
  J1 battery and J10 Qi below it, J2 meter link, J9 module connector, buzzer, J8 vibration, J7 NFC antenna at the
  top (the loop goes at the top of the back, the Qi coil over the battery), J4 front light, J11 wheel, the five
  spare buttons in a row (fit only for tests) and the 13 test points.
- The chips sit by block (power mid-left, display and front light by J3, clock top right, NFC top middle by J7,
  card by its socket, infrared at the top, keypad scanner and its diodes above the buttons, touch by J5, module
  buffers by J9), each one's small parts packed around it by what they connect to.
- Checked: DRC has no overlapping parts, nothing off the board and no copper too near the edge; left for the
  routing stage are the silkscreen (labels over pads and each other, 284 items) and a "footprint differs from the
  library" note on U1. Not checked: where the antenna sits on Pimoroni's board (taken as the end opposite USB),
  the IR LED (IR26-21C looks forward, not out of the top edge: a side-view LED is better there), the panel FPC's
  exact reach to J3 and the touch tail's to J5 (with the parts in hand). `rev0.step` is the bare board with its
  holes: KiCad's 3D models aren't installed here (several GB), so the parts are not in it.

Then the layout. The user asked (2026-12-27) for the whole board to be routed without hand work if possible, the
critical parts of CLAUDE.md §10 included; those are drawn and **wait for the user's review** (below).

## Routing (4 layers, 2026-12-27, second pass; not reviewed by the user)

`img/routing-front.png` (F.Cu), `img/routing-inner.png` (In2.Cu), `img/routing-back.png` (B.Cu, seen from the back).
**Stack** (the user chose 4 layers 2026-12-26, `docs/decisions.md`): F.Cu parts and signals, **In1.Cu a solid
ground plane** (layer type power, zone "plane GND"), In2.Cu signals, B.Cu signals; ground poured on F.Cu and B.Cu
too. The RM2 antenna keep-out covers all four layers. Rules: tracks 0.2 mm, power class 0.4 mm (+3V3, VSYS,
EXP_3V3, +5V_LCD, QI_5V, VBUS_USB, VCHG_IN, QI_IN, SD_3V3, NFC_3V3, VBAT, and since 2026-12-27 BAT_CONN, the battery
connector's side of the meter header, which had been left at 0.2 mm), clearance 0.15 mm, vias 0.6/0.3 mm.

**Result (second pass, 2026-12-27): every net routed, 0 unconnected, 0 copper DRC violations, no via touching an
SMD pad** (left: 4 silkscreen warnings, below). Schematic parity: the 225 differences that were there before routing
(LCSC and MPN fields not on the footprints, 22 footprint names, 4 board-only footprints), no net conflicts.

**Placement fixes first** (the earlier passes failed where a part sat on the wrong side of the pin it serves):
- **NFC, U11** turned 270° so its SPI side faces the Pico, and every passive moved beside its own pin: the crystal
  Y1 and its load caps above XTI/XTO (they were on the far side), VD caps C40/C41 at pin 3, VA, VRF and VAM caps at
  their pins (C34 stacked over C35), the EMC filter L4/L5 and C46/C47 at RFO1/2, the RFI caps C52/C54 at RFI1/2,
  AGD caps C42/C43 at pin 24. The matching network by the antenna connector J7 is unchanged.
- **TPS63802 loop** (U3, L1, C6, C7) as in the data sheet's layout example (TI SLVSEU9, section 10): L1 straight
  across SW1/SW2 (pins 9/7; it was on the other side of the chip), Cin C6 at VIN (pin 10), Cout C7 at VOUT (pin 6),
  PGND (pin 8) joined to pins 2/3 under the package, two vias to the plane at each cap's ground; the FB divider
  R9/R65 moved beside FB (pin 4), D28 and R54 moved to make room. This copper is drawn by hand and **locked**.
- **Charger, U2**: R7 (ISET), R6 (ILIM) and the thermistor RT1 (TS) in a column on the side of their pins, in pin
  order (R6 was above R7 although ILIM is below ISET, and RT1 on the other side of the chip). Two vias in the
  thermal pad (locked). VSYS from the charger to C4 and VCHG_IN redrawn at 0.4 mm (the router had kept them at
  0.15 mm for 10 and 4 mm).
- **Keypad chip, U9**: the keypad diode D16 moved up 1.9 mm and KEY_RESET's pull-up R28 moved from U9's left side
  (in the escape path of pins 1-6) to above pins 20/21. **Pin swaps** (Rev 0 pins are ours to choose): EXP_DET to
  COL6 and CHG_STAT2 to ROW5, RTC_INT to COL7 and CHG_STAT1 to ROW4, so each signal leaves U9 on the side facing
  where it goes (`firmware/devices/rev0/pins.h`, gen.py, sheets 04 and 06).

**Second placement pass (2026-12-27, after the first kicad-happy review):** the placement draft had left decoupling
and power parts at round numbers, 5-48 mm from the pins they serve; `../tools/near.py` (new) moved each to the
nearest clear spot by its pin (courtyards, holes, edge and keep-outs checked; tracks ignored, re-routed after):
- U2 charger: C3 (IN), C4 (SYS), C5 (BAT) 12-17 mm -> 1.3-1.4 mm.
- U5 display boost: C14 (VIN), C15/C16 (VOUT) 11-16 mm -> 1.3-2.8 mm.
- U6 front-light driver: L3 (SW), C17 (VIN), D4 (SW) 7-20 mm -> 1.3-3.0 mm; its output cap C18 beside D4.
- Load switches' VIN caps C26 (U10), C53 (U12), C55 (U13), C62 (U16) -> 1.2 mm; C63/C64 at the slot's 3V3 pins.
- U17/U18 buffers' C65/C66, U4's C9/C10, U8's C23/C24, U9's C25, U14's C57, U15's C58/C59: 1-2.3 mm.
- C13 at the display connector's DISP pin; C1/C2 (22 uF, the module's 3V3 in) on F.Cu over U1's pin 36 (were 46 mm
  away).
- Three fiducials (FID1-3, 1 mm, board-only: not in the BOM or the placement file).

**Tools.** The modified fastroute (a Rust Freerouting, improved in the routing project
`/home/rayd/Projects/Claude/routing`, on this laptop only) through its KiCad driver `route_cli.py`, from a board
with every unlocked track removed:

    route_cli.py rev0.kicad_pcb -o routed.kicad_pcb --clear --threads 2 --max-time 10800 -- \
      --router.autorouter.max_threads=2 --router.autorouter.min_passes=40 \
      --router.optimizer.timeout=900 --router.autorouter.protect_escapes=true

First pass: five full runs (20-60 min each, 1 to 5 left open), finished with `../tools/reach.py`. Second pass (after
the parts moved): two full runs; the first left SD_CS (52 mm, R29 to U1 pin 22) that neither reach.py nor
fastroute's "route the open ones" mode could finish, the second (2 open) was kept. Its leftovers by hand: RTC_CLKOUT
from U7 (all on F.Cu now, after +3V3's track over U7 was redrawn, U7 pad 5's ground joined to C20's and RTC_EVI's
via moved off the row), U1 pin 23's ground (its pour piece was cut off). Stale locked stitching vias that the parts
moved onto were deleted (C14, C58, C53, by the fiducials). `reach.py` now never puts a via in or touching an SMD pad
(it had, at U7). Then `../tools/widen.py` (288 tracks widened toward 0.4 mm) and `../tools/viagrid.py --grid 2.5
--ep U9 U11 U2` (198 more stitching vias, 7 thermal); five stitching vias that touched small parts' pads (C14, C43,
U15, D29, U1 pad 28) deleted. Exposed pads: U11 16 vias, U9 3 (tracks on the other layers leave no room for more;
the TCA8418 dissipates next to nothing), U2 2. 1378 vias in all.

**For the user to review** (CLAUDE.md §10's list, now drawn): the TPS63802 loop (locked copper, above, unchanged by
the second pass); the battery connector J1 and BAT_CONN (0.4 mm); the charger's thermal pad (two vias), now with
C3/C4/C5 at its pins. On Rev 0 the module carries the RP2350's regulator, QSPI, RM2 and USB, so nothing else of
§10's list is on this board.

**Silkscreen:** `../tools/silk.py` (new) keeps a reference label where it is clear and otherwise moves it to the
nearest clear spot by its part (0 or 90 degrees, 0.8 mm text at the smallest, off pads, other labels, graphics and
the 0.5 mm edge band). After the second pass: 211 kept, 27 moved, R56 and R58 hidden (no room; still on the Fab
layer). 4 warnings accepted: the load switches' pin-1 triangles touch their VIN caps' pads, now right at pin 1 (the
fab trims silkscreen off pads). J9's outline was drawn over its own pads: now 1.3 mm outside them
(`footprints.py`). U1's antenna keep-out now covers In1/In2 too (it had only F/B from the 2-layer days; the board's
own "RM2 antenna: no copper" area already covered all four); DRC's one note, U1 "differs from the library", is the
layer list of that keep-out: harmless.

**kicad-happy review** (schematic, PCB `--full`, cross, EMC, thermal, SPICE; run twice 2026-12-27). The first run
found the far decoupling (fixed above), a via in U1 pad 13's land, 1 via in U9's pad and no fiducials (all fixed).
The second run: no decoupling, via-in-pad or fiducial finding left. Accepted:
- SW1/SW4/SW8, U1, U14, U15, D21 and FID1 at or over the edge (side keys, the module, the IR parts look out of the
  top edge, all by design); RV1 not on the board (the thumbwheel, off-board).
- Signals at 0.15 mm (necks at fine-pitch pins, uA to mA); 10 test points (bring-up is over the console); U9's pad
  3 vias of 5 suggested.
- EMC (heuristic): layer changes without a ground via within 1 mm (In1 is a solid ground plane; the fast nets are
  SPI at a few MHz; ~1300 vias, most of them ground); the TPS63802's and TPS61099's harmonic bands (their switching
  frequencies; the loops are tight); "clocks" on outer layers (VBACKUP is not a clock, the LCD and NFC SPI are slow);
  ESD diodes D26/D27/D28/D3 17-19 mm from J9/J7/J10 (inside the case); IR_RX_VS's 9 % without a plane under it (a
  filtered DC supply).
- Thermal: nothing (score 100). SPICE: 27 pass, 12 info, 1 skip, 0 fail. Cross-check: only RV1.

Narrowest power tracks after `widen.py`: +3V3 0.15 mm at U9's fine-pitch pins, VSYS 0.25 mm (the TPS63802's analog
VIN, on purpose), VBAT 0.2 mm for 0.7 mm at the charger's pin, EXP_3V3 and NFC_3V3 0.25 mm in places; the switch
nodes SW_LCD and FL_SW 0.2 mm over 5-8 mm (low current); everything else 0.3-0.4 mm.

The earlier Freerouting passes (2 layers, then 4 layers with 13 left open, commit f0961ef) are in git history.

## Sources
- Pimoroni Pico Plus 2 W schematic: https://cdn.shopify.com/s/files/1/0174/1800/files/Pimoroni_Pico_Plus_2_W_Schematic.pdf?v=1727350279
- Pimoroni Pico Plus 2 W pinout: https://cdn.shopify.com/s/files/1/0174/1800/files/ppico_plus_2_w_pinout_diagram.png?v=1727346318
- Pimoroni shop page: https://shop.pimoroni.com/products/pimoroni-pico-plus-2-w
- NuttX board page (its "inner pads" sentence is wrong for this board): https://nuttx.apache.org/docs/latest/platforms/arm/rp23xx/boards/pimoroni-pico-plus-2-w/index.html
- Diodes AP7366EA (quiescent current; no reverse protection, per its product page): https://diodes.com/part/view/AP7366EA
