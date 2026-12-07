# Thermal camera module (product 0x0007)

A module that sees heat (`docs/modules.md` §6): a Melexis **MLX90640** (32 × 24 pixels)
read by an **RP2350** on the module, which works out the temperatures and sends them to
the PDA over the UART. The PDA's **Thermal** app shows them as a picture. Decided with
the user on 2026-12-06 (`docs/decisions.md`): the MLX90640's 55° version and an RP2350.

**Status:** done in the simulator 2026-12-06 (the fake module `sim/thermal_fake.c`, the
Thermal app, `tests/ui/thermal.txt`, `tests/unit/test_thermal.c`). The module's firmware
(`modules/thermal/rp2350/`) compiles against the repo's pico-sdk; no board or schematic
yet; untested on hardware.

## Parts

| Part | What for | Notes |
|---|---|---|
| Melexis **MLX90640ESF-BAA** | the sensor: 32 × 24 thermopiles, 55° × 35° field of view, −40 to 300 °C | about $50–60 alone *(check)*; the 110° BAB sees wider but coarser. I2C address 0x33, up to 1 MHz. 3.3 V, about 20 mA |
| Seeed **XIAO RP2350** | the module's MCU: reads the sensor at up to 1 MHz on its own I2C, calculates (floating point on the Cortex-M33), speaks the link | about $5; a bare RP2350A with flash would do the same on a later board |
| Microchip 24AA02 | the ID EEPROM at 0x50 on the PDA's I2C (`docs/expansion.md`) | as every module |
| 2.2 kΩ pull-ups, 100 nF + 10 µF at the sensor | the sensor's own I2C, its supply | the datasheet's application circuit *(check)* |

Approximate parts cost **$60–70**, almost all of it the sensor. The module's I2C is its
own (sensor to XIAO): the PDA's shared bus at 100 kHz could not carry 8 frames a second,
and the calculation (per pixel: offsets, gains, the sensor's own temperature, a fourth
root) is more than the PDA should do while drawing.

**Power.** From EXP_3V3: the XIAO about 25 mA running, the sensor about 20 mA *(check)*;
the ID says 80 mA most. The ID asks for "power only while its app runs" (flag bit 4), so
nothing is drawn when Thermal is closed and there is no sleep code on the module.

### Pins (Seeed XIAO RP2350, provisional: `modules/thermal/rp2350/board.h`)

| XIAO pin | GPIO | To |
|---|---|---|
| D6 | GP0, UART0 TX | the PDA's EXP RX |
| D7 | GP1, UART0 RX | the PDA's EXP TX |
| D4 | GP6, I2C1 SDA | the sensor's SDA |
| D5 | GP7, I2C1 SCL | the sensor's SCL |
| 3V3, GND | | EXP_3V3 in (the XIAO's own regulator is bypassed *(check its 3V3 pin can be fed)*) |

## ID EEPROM

Flags: UART, open its app, power only while its app runs (`--flags uart,open,apppower`);
app `thermal`; 921,600 baud; 80 mA. No module-specific data.

## The link

The camera link's frames (`os/cam_proto.h`: sync 0xAA, length, type, sequence, payload,
CRC-16) with the thermal module's own messages (`os/therm_proto.h`). Temperatures are
signed hundredths of a degree Celsius.

| Type | Direction | Payload |
|---|---|---|
| 0x01 HELLO | PDA → module | version. The PDA says it again every 500 ms until INFO comes (the module may still be starting) |
| 0x02 START | PDA → module | rate (0: 0.5, 1: 1, 2: 2, 3: 4, 4: 8 frames a second), emissivity × 100 (10–100). Sent again to change either |
| 0x03 STOP | PDA → module | |
| 0x04 ACK | PDA → module | frame number (2), first row: that part arrived |
| 0x81 INFO | module → PDA | version, width 32, height 24, field of view (55), sensor name (16), firmware (16) |
| 0x82 FRAME | module → PDA | frame number (2), first row, rows (12), the sensor's own temperature (2), then rows × 32 temperatures (2 each) |
| 0xFF ERROR | module → PDA | 1: the sensor does not answer, 2: its calibration could not be read, 3: a request it does not know |

A frame is two FRAME messages (rows 0–11, 12–23) of 774 bytes each. The PDA acknowledges
each part and the module sends the second only after the first's ACK, so no more than one
part (781 bytes) ever waits in the PDA's 1 KB UART buffer, whatever the app is doing.
Without an ACK within 200 ms the module gives that frame up and sends the next one on
time; the PDA throws a half frame away. At 8 frames a second the link carries about
12.5 KB/s, an eighth of 921,600 baud.

## The module's firmware (`modules/thermal/`)

- `src/thermod.c`: the link's module side with no chip code (answers HELLO, START, STOP,
  ACK; paces frames by the rate). The simulator's fake module runs the same file.
- `rp2350/`: the XIAO's firmware. At power-on it reads the sensor's EEPROM and extracts its
  calibration with **Melexis's library** (`third_party/mlx90640-library`, Apache-2.0,
  unmodified; our I2C functions in `mlx_i2c.c`). The sensor runs in chess mode at twice
  the frame rate (each frame is two subpages); each subpage is calculated
  (`MLX90640_CalculateTo`, reflected temperature = the sensor's own − 8 °C, Melexis's
  advice for open air), and when both are in, broken and outlier pixels are filled in
  and the frame goes out. Bytes from the PDA come in by interrupt; between them the
  core waits for an event.
- Build: `cmake -S modules/thermal/rp2350 -B build-thermal -G Ninja && cmake --build
  build-thermal` → `thermal_module.uf2` (50.6 KB flash, 20 KB RAM on 2026-12-06), copied
  to the XIAO in its boot mode. A log goes to the XIAO's USB while developing.

## The Thermal app (`apps/thermal`)

Opens when the module is plugged in.

- **The picture:** the 32 × 24 temperatures smoothed (bilinear) to fill the space (192 ×
  144 on the 240 × 240 app area, larger on bigger screens), scaled between the frame's
  coldest and hottest (at least 2 °C apart, so a flat scene does not become noise). Mono:
  dithered, white is hot. Colour: an "iron" ramp of the panel's colours (black, blue,
  magenta, red, yellow, white), dithered between them. A scale on the right with both
  ends' temperatures.
- **Markers:** + the hottest pixel, − the coldest, a square the spot. Tapping the
  picture moves the spot; Options ▸ Spot at Centre brings it back. Under the picture:
  the spot's temperature, the coldest and the hottest.
- **Hold** freezes the picture (and the readings); **Live** goes on. The top hardware
  button does the same.
- **Save** writes what is shown to the card, `PDA/thermal/YYYY-MM-DD_HHMMSS.png` (320 ×
  240, a smooth 256-colour iron palette; the scale's ends, emissivity and time in its
  text chunks) and `.csv` beside it (24 lines of 32 temperatures in °C, two decimals),
  both or neither. The PNG writer is `os/png_write.c` (8-bit indexed, uncompressed
  deflate blocks).
- **Rate:** 0.5 to 8 frames a second (default 2), kept in `therm.rate`.
- **Options ▸ Units:** °C or °F (`therm.f`); **Emissivity:** 0.10–1.00 (default 0.95,
  `therm.emis`), sent to the module with START.
- Memory: the session (4.2 KB) and the app's state on the app heap (PSRAM).

## Simulator

`exp insert thermal` plugs it in (Thermal opens). The fake module shows a room: a person
(34 °C, face 35.5 °C), a cold window (12.5 °C) and a radiator (48 °C) on a 21 °C
background. Script commands (`sim/README.md`): `thermal background T`, `thermal spot N X Y
R T` (a round thing, in sensor pixels, N 0–5), `thermal spot N off`, `thermal scene
room|clear`, `thermal sensor ok|missing`, `thermal drop N` (the PDA's next N ACKs are
lost).

## To check on hardware

- Melexis's calibration and calculation with our I2C functions (`MLX90640_I2CWrite` reads
  each write back, as the library expects); the bus at 1 MHz with the module's
  pull-ups and wiring.
- Frame time at 8 frames a second: reading a subpage (about 1.7 KB at 1 MHz: ~17 ms) and
  calculating it on the M33's FPU should fit 62 ms; measure.
- The noise at each rate (Melexis: lower rates are less noisy) and whether 2 a second is
  the right default.
- The UART at 921,600 baud over the expansion connector, and the 200 ms ACK wait.
- Current from EXP_3V3 with the sensor running (`docs/power-log.md`).
