# Rev 0 carrier board: the plan

Rev 0 is a 2-layer carrier with a **Pimoroni Pico Plus 2 W** soldered on as a module (CLAUDE.md §10). The user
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
| GP2 | Expansion INT (wakes) | same |
| **GP3** | **WAKE_INT: TCA8418 INT + TSC2007 PENIRQ + NFC wake** (open drain, pulled up) | module detect (now TCA8418) |
| GP4 / GP5 | I2C0 SDA / SCL (also the Qw/ST connector) | same |
| GP6 | Expansion SPI CS | same |
| GP7 | NFC IRQ | same |
| **GP8** | **Display SCLK (PIO)** | NFC power (now expander) |
| **GP9** | **Display SI (PIO)** | display DISP (now expander) |
| GP10-GP13 | NFC spi1 SCK / MOSI / MISO / CS | same |
| GP14 | **IR TX: the 940 nm LED and the IrDA TXD** (PIO) | IR LED only |
| GP15 | IR receiver output | same |
| GP16-GP19 | microSD spi0 MISO / CS / SCK / MOSI | same |
| **GP20** | **Display SCS** | card detect (now TCA8418) |
| **GP21** | **IrDA RXD** (PIO) | SD power (now expander) |
| **GP22** | **Buzzer PWM** | IR receiver power (now expander) |
| **GP26** | **Brightness wheel (ADC0, through GP40)** | display SCLK |
| **GP27** | **Front light PWM** | display SI |
| **GP28** | **Battery divider (ADC2, through GP42)** | display SCS |

**Expander outputs (8):** display DISP, 5 V boost enable, microSD power, NFC power, IR receiver power, 940 nm LED
enable, IrDA shutdown, sense enable (battery divider and wheel). **TCA8418 spares:** ROW4 RTC INT, ROW5 module
detect, ROW6 card detect, COL4 vibration motor (output). The keypad, charger, Qi and VBUS pins stay as they are.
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
- Check: `kicad-cli sch erc hardware/rev0/rev0.kicad_sch`. **Expected until the blocks are done:** "pin not
  connected" on the module's GPIOs that later blocks wire (24 after block 1). Every other finding is fixed.
- The kicad-happy plugin is not installed here; reviews so far are by hand (listed per block below).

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

## The blocks, in order

Each is one commit: the block, its reference circuit, ERC clean, review findings fixed or recorded.

1. **The module and the carrier's skeleton:** the Pico Plus 2 W footprint (castellated, Pico pinout), power
   flags, the I2C bus with pull-ups, the test points of `docs/bringup.md`.
2. **Power:** USB VBUS and Qi diode-OR, BQ25185 (SLUSF65B reference circuit), battery connector with ESD and the
   **meter header** in the battery line (a jumper for the PPK2), TPS63802 (its data sheet's layout example),
   the gated battery divider.
3. **Display:** the 10-pin FPC, the TPS61099 5 V boost (adjustable DRV version), EXTCOMIN from the RTC through a
   series resistor; the front light's TPS61160 and four corner LEDs.
4. **RTC:** RV-3032-C7 with the CPH3225A supercap (the notes in CLAUDE.md §8).
5. **Touch:** TSC2007 and the 4-wire touch panel connector.
6. **Buttons and the expander:** TCA8418 4 × 4 matrix, TCA6408A, the shared wake line.
7. **microSD:** socket with card detect, load switch, series resistors.
8. **NFC:** ST25R3916B with its matching network to the antenna flex connector (ST's reference design), load
   switch, the 2N7002 wake.
9. **Infrared:** 940 nm LED and MOSFET, TSOP receiver with its RC filter, TFDU4101.
10. **Sound and feel:** buzzer driver, vibration motor MOSFET and diode, brightness wheel.
11. **Expansion connector:** its signals, EXP_3V3 load switch, ESD.
12. **Qi receiver** (part still open, CLAUDE.md §8 item 3).

Then the layout: the user places and routes the critical parts listed in CLAUDE.md §10.

## Sources
- Pimoroni Pico Plus 2 W schematic: https://cdn.shopify.com/s/files/1/0174/1800/files/Pimoroni_Pico_Plus_2_W_Schematic.pdf?v=1727350279
- Pimoroni Pico Plus 2 W pinout: https://cdn.shopify.com/s/files/1/0174/1800/files/ppico_plus_2_w_pinout_diagram.png?v=1727346318
- Pimoroni shop page: https://shop.pimoroni.com/products/pimoroni-pico-plus-2-w
- NuttX board page (its "inner pads" sentence is wrong for this board): https://nuttx.apache.org/docs/latest/platforms/arm/rp23xx/boards/pimoroni-pico-plus-2-w/index.html
- Diodes AP7366EA (quiescent current; no reverse protection, per its product page): https://diodes.com/part/view/AP7366EA
