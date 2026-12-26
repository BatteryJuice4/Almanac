# Radio Module (product 0x000B)

An FM / AM / shortwave / longwave receiver on the expansion connector, for Rev 0 and the cheaper "Almanac
Lite", which have no receiver of their own. Written 2026-12-25 as notes for its board (the no-hardware plan,
item 3); **no schematic yet** (anything in `hardware/` waits for the user's word, CLAUDE.md §6). The OS side
is done and tested in the simulator: the same service and Radio app as the built-in receiver (`docs/radio.md`).

**It has no processor of its own.** The PDA drives the receiver directly over the connector's I2C, so there
is no firmware to build here: only the board and its ID EEPROM.

## What is on it

```
 connector                  Si4735-D60            PAM8908            3.5 mm jack
 EXP_3V3 ──┬─ supervisor ── RSTb                  (capless           (with detect)
           │                LOUT/ROUT ── 1 µF ──► headphone amp) ──► tip / ring
 I2C ──────┼──────────────── SDIO/SCLK (0x11)                         sleeve ─┬─ ferrite beads ─ GND
 EXP_INT ──┼──────────────── GPO2/INT                                         └─ C ─ LMATCH ─ FMI
 24AA02 (0x50) on the same I2C           AMI ── ferrite loopstick
```

| Part | What for | Notes |
|---|---|---|
| **Skyworks Si4735-D60-GU** (SSOP-24) | the receiver, I2C address 0x11 (SEN low) | SSOP rather than the 3 × 3 mm QFN: easy to solder by hand, and the one in stock (DigiKey $6.45 at 1, 2026-12-25). Decoupling per its datasheet |
| 32.768 kHz crystal + 2 load capacitors | RCLK (the driver sets XOSCEN) | AN332 asks for 500 ms after POWER_UP for it to settle; the OS waits that out without blocking |
| Voltage supervisor (e.g. TI TPS3839, open drain) + pull-up | holds RSTb low until EXP_3V3 is steady | the module is powered only while it is used (flag "power only while its app runs"), so every use starts from a power-up. An RC on RSTb (100 kΩ / 1 µF) is the cheaper fallback. *Check the datasheet's reset timing* |
| **Diodes PAM8908JER** (QFN-16, LCSC C33233, about $0.20) | capless stereo headphone amplifier, 2.5-5.5 V | the module plays its own sound: Rev 0 and the Lite have no codec. TI TPA6132A2 is the dearer alternative. 25 mW into 16 Ω (Diodes' page; check) |
| 3.5 mm TRS jack with a detect switch | headphones, and the FM antenna | |
| 2 ferrite beads (≥ 2.5 kΩ at 100 MHz), LMATCH, C4 | the headphone cable as the FM antenna | **Skyworks AN383 "headphone antenna"**: a bead on each conductor, close to the jack; C passes RF to FMI and blocks audio; LMATCH chosen for the best signal across the band, for a 1.1-1.45 m cable. Values from AN383, tuned on the board |
| Ferrite loopstick (about 3 × 25 mm) | AM, shortwave, longwave on AMI | at the far end from the PDA, away from the connector's signals; AN383 has its circuit. Directional: turn the device |
| **Microchip 24AA02** | the ID EEPROM at 0x50 | every module has one (`docs/expansion.md`) |
| Card edge, 2 × 20 at 0.8 mm (gold fingers, 1.6 mm board) | the cartridge slot (`docs/expansion.md`, 2026-12-25) | uses EXP_3V3, GND, EXP_DET (tied to GND on the module), I2C, EXP_INT |

Bus mode: the Si4735 picks I2C ("2-wire") from the levels of GPO1 and GPO2/INT when RSTb rises. *Check the
datasheet's bus-mode table for the levels and whether pull-ups are needed*; EXP_INT's pull-up sits on the PDA.

## Its ID EEPROM

```bash
tools/mkmodid.py --vendor 1 --product 11 --ma 60 --flags int,open,apppower --app radio \
    --name "Radio Module" -o radio-id.bin
```

- `int`: GPO2/INT tells the PDA a tune or seek has finished (the OS also asks, so it works without).
- `open`: plugging it in opens the Radio app (not on waking, unless Settings ▸ Parts says so).
- `apppower`: EXP_3V3 is on only while the Radio app runs. **While the radio plays, the OS keeps it on**,
  also with the app closed and the screen off (`part_keep_on(PDA_FEAT_RADIO)`).
- `--ma 60`: the receiver about 20 mA *(check the datasheet's supply current)* plus the amplifier at
  headphone volume, with room to spare.

## Power and noise

- Off: nothing at all (EXP_3V3 off; every PDA pin to the module released, `docs/expansion.md`).
- Playing: about 20-40 mA from EXP_3V3 *(estimate: measure at bring-up, `docs/bringup.md`)*.
- AM is sensitive to the PDA's switching noise: the display's SPI, the front light's boost and the
  buck-boost. Keep the loopstick at the module's far end; the OS can slow the display bus and pause the
  front light's PWM while AM plays (to try on the board).

## Cost

About **$8-12** a module at small batches (`docs/Almanac_Parts_List.xlsx`, "Radio module" row): the
Si4735 is most of it. Cheaper receivers for a later version, each needing its own driver (the OS service
and app stay): KTMicro KT0937 (AM/FM/SW, no RDS) or RDA5807M (FM only, under $1). `docs/radio.md`.

## To check on the first board

- The Si4735 answers at 0x11 after the supervisor releases RSTb (the console's `status` lists the module's
  parts; the Radio app shows the chip's revision in the log).
- The FM signal with two or three headphone cables; LMATCH and C4 tuned for the best RSSI across the band.
- AM reception next to the PDA, with the display updating and the front light on.
- The current, playing and off (`tools/bringup.py`).

## Sources

- Skyworks **AN332** (programming guide, saved locally) and **AN383** (antenna and layout:
  [skyworksinc.com](https://www.skyworksinc.com/-/media/skyworks/sL/documents/public/application-notes/aN383.pdf)).
- [PAM8908JER at LCSC](https://www.lcsc.com/product-detail/C33233.html),
  [TPA6132A2 at LCSC](https://www.lcsc.com/product-detail/C69901.html).
- [Si4735-D60-GU at DigiKey](https://www.digikey.ie/en/products/detail/skyworks-solutions-inc/SI4735-D60-GU/2674322).
