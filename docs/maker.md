# Maker module (product 0x0009)

A module for tinkerers (`docs/modules.md` §8): four analog inputs, eight I/O pins and a
serial port on headers, with no microcontroller of its own. The PDA drives its chips
directly over the expansion I2C, so any app can, through the module API added to
`pda.h` in revision 7 (below). Decided with the user on 2026-12-06
(`docs/decisions.md`).

**Status:** done in the simulator 2026-12-06 (the fake chips `sim/maker_fake.c`, the
Meter app, `tests/ui/meter.txt`, `tests/unit/test_module.c`). No board or schematic yet;
untested on hardware. Its serial port has been the Terminal's Serial since 2026-12-05
(`docs/terminal.md`).

## Parts

| Part | What for | Notes |
|---|---|---|
| Microchip 24AA02 | the ID EEPROM at 0x50 (`docs/expansion.md`) | as every module |
| TI **ADS1115** (IDGS, MSOP-10) | 4 analog inputs, 16 bits, up to 860 samples/s, a programmable gain amplifier | ADDR tied to VDD: **0x49** (0x48 is the PDA's touch controller). About 150 µA while converting, under 1 µA idle in single-shot mode *(check SBAS444)* |
| TI **TCA9534** (PW, TSSOP-16) | 8 I/O pins (input, or push-pull output) | A2..A0 low: **0x20**. Its open-drain INT goes to EXP_INT: an input that changes wakes the PDA and tells the app. About 1 µA standby *(check SCPS197)* |
| 2 × TI SN74LVC1T45 (SOT-23-6) | the serial port's level shifters, one per direction | A side at EXP_3V3, B side at VREF; DIR tied for each direction |
| Resistors, clamps | 100 kΩ pull-ups on P0–P7 (an array), 330 Ω in series with each pin; 1 kΩ + a BAT54S clamp to 3.3 V / GND on each analog input; a 100 kΩ / 10 kΩ divider on VIN | the clamps keep the ADS1115's pins within its supply (it must not see more than VDD + 0.3 V on any range) |
| Headers | analog: a 5-way 3.5 mm terminal block (A0, A1, A2, VIN, GND); I/O: 2 × 6 pins, 2.54 mm (P0–P7, 3V3 × 2, GND × 2); serial: 1 × 4 (GND, VREF, RX, TX, the order of common USB-serial cables) | |

Approximate parts cost **$8–10** (the ADS1115 is most of it, and a JLCPCB extended
part), plus the board and the connector to the PDA. Check prices at the schematic.

**Ranges.** A0–A2 measure 0 to 3.3 V at the terminal, VIN 0 to about 36 V through its
1:11 divider (input impedance 110 kΩ). The ADS1115's own ranges (±6.144 to ±0.256 V)
are chosen per reading; nothing above the supply can be measured at a pin, so the
6.144 V range is never needed.

**Serial levels.** VREF sets the far side's logic level (1.65–5.5 V for the LVC1T45
*(check)*): a jumper takes it from the module's 3.3 V or from the VREF pin, which the
other board supplies (its own 5 V or 3.3 V).

**Power.** Everything runs from EXP_3V3; nothing from VBAT. The ID asks for no
"power only while its app runs" (flag bit 4): the module stays powered while the PDA
sleeps, so outputs hold their level and a changing input can wake the PDA. Asleep it
draws a few µA (chips idle; a pull-up draws 33 µA only while its pin is held low from
outside). Most current: 50 mA, the pins' loads included (the TCA9534's per-pin and
total limits *(check)*).

## ID EEPROM

Flags: UART, INT, open its app (`--flags uart,int,open`); app `terminal`; 115,200 baud
(the Terminal's Serial Settings change it). The module-specific bytes (EEPROM offset 66,
`pda_module_data()` offset 0), layout 1:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | layout: 1 |
| 1 | 1 | the ADS1115's I2C address (0x49) |
| 2 | 1 | the TCA9534's I2C address (0x20) |
| 3 | 1 | reserved, 0 |
| 4 | 4 × 4 | each input's scale, in thousandths, little-endian: volts at the terminal = volts at the pin × scale / 1000 (1000 direct, 11000 behind the 1:11 divider; 0 reads as 1000) |
| 20 | 4 × 8 | each input's label, NUL-padded ("A0", "A1", "A2", "VIN") |
| 52 | 134 | zero |

A board with other dividers, or other chip addresses, only needs another EEPROM image:
`tools/mkmodid.py --maker 0x49,0x20 --maker-input A0:1000 ... --maker-input VIN:11000`.

## The module API (pda.h revision 7)

For any module, not only this one (the user's choice): an app can make a module and
ship its app as a package. `sdk/include/pda.h` has the details, `sdk/README.md` the Lua
calls.

| C | Lua | |
|---|---|---|
| `pda_module_info(&m)` | `pda.module()` | vendor, product, revision, flags, max_ma, baud, app, name, powered; 0 / nil without a module |
| `pda_module_data(out, cap)` | `pda.module_data()` | the 186 module-specific ID bytes |
| `pda_module_uart_open(baud)` | `pda.uart_open([baud])` | 0: the module's own speed; restored when the app stops |
| `pda_module_uart_write(p, n)` / `_read(p, cap)` | `pda.uart_write(s)` / `pda.uart_read([max])` | |
| `pda_module_i2c(addr, tx, ntx, rx, nrx)` | `pda.i2c(addr, tx, [nrx])` | refuses 0x50 and the device's own chips (Rev 0: 0x34, 0x48, 0x51) (`PDA_E_INVAL`, "invalid") |
| event `PDA_EVT_MODULE`, id `PDA_MODULE_READY / REMOVED / INT / DATA` | `module(what)`: `"ready"`, `"removed"`, `"int"`, `"data"` | |

- The UART calls return `PDA_E_BUSY` ("busy") for the modules whose UART an OS service
  reads itself: the Meshtastic radio, the GPS module, the keyboard sled and the
  fingerprint reader. I2C works with every module.
- The first UART or I2C call powers a module with flag bit 4 for this app until it
  stops (`exp_app_hold()` in `os/exp.c`), with `PDA_MODULE_READY` once it is on.
- **No SPI:** the bus is shared with the memory card, and an app holding it could
  corrupt the card. A module that needs SPI has its own driver in the OS.
- **No EXP_GPIO:** it is on the TCA8418 (Rev 0), too slow to be useful to an app.
- Native C and Rust apps get the same calls (the function table, `sdk/native/pda_api.list`;
  the Rust SDK's `pda::module`).

## Meter (`sdk/examples/meter.pda`)

A Lua package, also the SDK's example of driving a module's chips; the chips' driver is
its `maker.lua` (no waiting: a conversion is started on one timer tick and read on the
next). Installed by copying it to the card, like Tiles and Units.

- **Volts:** the four inputs with their labels and scales from the ID, each on the
  smallest range that holds it (Auto) or one range for all; "> 0.51 V" when beyond it.
  Each input is read every 400 ms.
- **Chart:** one input every 0.5 s, 1 s, 10 s or 1 min, scaled to fit; changing the input
  or the range starts again. **Start Log** writes a CSV file (`time,A0,A1,A2,VIN`, volts)
  into the app's folder on the card (`PDA/appdata/meter/log-YYYYMMDD-HHMMSS.csv`), saved
  every 10 rows and when stopped, up to 5,000 rows. The log runs only while the device is
  on: auto-off stops it (an app cannot keep the device awake).
- **Pins:** each pin's mode (In / Out) and level; tap a mode to switch it, an output's
  level to change it. Inputs update when the TCA9534 pulls INT, and once a second.
- Taking the module out saves a running log and says where it is.

## Simulator

`exp insert maker` plugs it in (it opens the Terminal, the ID's app), `maker volts CH V`
sets an input, `maker pin N 0|1|none` drives a pin from outside, `maker pin N is
0|1|out0|out1` checks one (`sim/README.md`). `sim/maker_fake.c` answers the registers of
both chips as their datasheets describe, so `maker.lua` runs unchanged against it; a
conversion is finished at once.

## To check on hardware

- The ADS1115's and TCA9534's register behaviour against the real chips (the fake was
  written from SBAS444 and SCPS197), and the bus with the module's chips added (100 kHz
  today, shared with the touch controller, keypad and clock).
- The conversion is read one timer tick (100 ms) after it starts: plenty at 860 samples/s.
- Input protection and the divider's accuracy (1 % resistors give about 2 %; the scale in
  the EEPROM can carry a calibrated value).
- Sleep current with the module in: a few µA expected (`docs/power-log.md`).
