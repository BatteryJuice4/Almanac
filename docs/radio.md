# FM / AM radio (built in, or the Radio module, product 0x000B)

A radio receiver: FM with RDS (the station's name and text), AM (medium wave), shortwave and
longwave. Planned with the user on 2026-12-25 (`docs/decisions.md`): **built in on the full
device** (Rev 1), and **a module** on the expansion connector for the cheaper "Almanac Lite"
and for Rev 0, which has no codec to play it through.

**Status:** done in the simulator 2026-12-25: the driver (`third_party/si4735-driver`, its own
MIT repo, host-tested), the OS service (`os/radio.c`), `pda.h` revision 69 (`pda_radio_*`), Lua
(`pda.radio_*`) and the Rust SDK, the Radio app (`apps/radio`), a fake Si4735 in the simulator
(`sim/radio_fake.c`, answering the real driver over the fake I2C), `tests/ui/radio.txt`,
`tests/ui/radio_keys.txt`, `tests/ui/radiowake.txt` (wake to radio) and `tests/unit/test_si4735.c`. **No schematic yet; untested on
hardware.**

## The chip

**Rev 1 uses the Si4732-A10** (user, 2026-12-28): JLCPCB doesn't stock the Si4735, and the Si4732 is its
SOIC-16 sibling with the same bands, RDS, commands (AN332) and address 0x11, about $2.73 at LCSC (C2155558).
The driver is unchanged (its log prints "Si4732"). Its circuit: `hardware/rev1` sheet 14. The text below was
written for the Si4735.

Skyworks (formerly Silicon Labs) **Si4735-D60**: FM 64–108 MHz, AM 520–1710 kHz, shortwave
2.3–26.1 MHz, longwave 153–279 kHz, an RDS decoder, I2C control, analog audio out and digital
(I2S) audio out. 3 × 3 mm QFN-20 (or SSOP-24). About $4.50 at 10 (2026-12-25: DigiKey's SSOP $6.45
at 1, 281 in stock; LCSC's QFN $2.36 at 1 but none in stock: check again before the schematic). With
its crystal, loopstick, antenna parts and load switch about **$5.80** a device on Rev 1
(`docs/Almanac_Parts_List.xlsx`, the Radio rows; not in Rev 0's total). Programmed from **AN332** (Skyworks 207003A, October 2024; saved in
`~/Documents/Almanac/datasheets/`).

- **I2C address 0x11** (SEN tied low); 0x63 with SEN high. 0x11 is free on the main bus and on
  the module bus (the Environment Sensor uses 0x44/0x76/0x62, every module's ID 0x50).
- **Reference clock:** a 32.768 kHz crystal on RCLK/XTAL (the driver sets XOSCEN; AN332 asks
  500 ms for it to settle after POWER_UP). On Rev 1 the RV-3032's CLKOUT could feed RCLK
  instead and save the crystal *(check: the RV-3032 drives EXTCOMIN at 1 Hz, and one pin gives
  one frequency)*, or DCLK with REFCLK_PRESCALE's RCLKSEL bit when the audio is digital.
- **Power:** about 20 mA playing *(check the datasheet's supply current table)*. Power-gated as
  every optional part (CLAUDE.md §3): off unless the radio plays; in powerdown the chip ignores
  everything but POWER_UP. The OS turns its rail on through `part_keep_on(PDA_FEAT_RADIO)`.
- **Timing the driver follows:** POWER_UP 110 ms, FM tune 60 ms, AM tune 80 ms, an AM seek up to
  200 ms a channel, 10 ms after a property. The OS never waits for them: `radio_wait_ms()` and
  `radio_tick()` in the main loop (never a busy-wait, §3 rule 6).

Cheaper fallbacks, if the Si4735 is short: KTMicro **KT0937** (AM/FM/SW, no RDS) or the
**RDA5807M** (FM only, well under $1) for the Lite's module. Each needs its own driver; the OS
service and app would stay.

## Built in (Rev 1)

- **Audio:** the radio's analog out (LOUT/ROUT) into the **TLV320DAC3100**'s analog inputs
  (AIN1/AIN2), mixed to the speaker and the headphones *(check the DAC3100 datasheet's analog
  input routing and levels before the schematic)*. The other way, the Si4735's digital out on
  the codec's I2S bus, would let the audio also go to **Bluetooth headphones** through
  `aout_*`; it needs the bus shared with the RP2350's PIO (only one master) and DCLK as the
  radio's reference. Decide at the Rev 1 schematic.
- **FM antenna:** the headphone cable, as phones do: the jack's ground through a ferrite bead
  (so audio ground stays at DC, the RF floats) into FMI, with the datasheet's series cap. With
  no headphones, a short internal wire or trace for the speaker *(weak; check how it receives)*.
- **AM antenna:** a small ferrite loopstick into AMI (Rev 1: Jiaxin SL4X30MW100T, 4 × 30 mm, AN383 Table 17, in two
  saddles in the case below the battery door, on J120; decisions 2026-12-28), away from the Qi coil,
  the NFC loop and the switching regulators; it is directional: turn the device.
- **Noise:** AM picks up the display bus, the backlight boost and the buck-boost. Possible: slow
  the display's SPI and pause the front light's PWM while AM plays (to try on the board).

## The module (Almanac Lite, and Rev 0)

| Part | What for | Notes |
|---|---|---|
| Si4735-D60 | the receiver, on the expansion connector's I2C at 0x11 | its 32.768 kHz crystal, decoupling per the datasheet |
| A small class-D or headphone amplifier + 3.5 mm jack | the module plays its own sound (Rev 0 and the Lite have no codec) | the jack's cable is the FM antenna, as above |
| Ferrite loopstick | AM | on the module, the far end from the PDA |
| Microchip 24AA02 | the ID EEPROM at 0x50 (`docs/expansion.md`) | product **0x000B**, flags INT + open + power only while its app runs; app `radio` |

The ID's "power only while its app runs" turns the module off when nothing uses it; while the
radio plays the OS keeps it on (also with the Radio app closed and the screen off). The OS finds
the receiver through `part_src(PDA_FEAT_RADIO)` and `part_i2c()`, built in or on the module, so
one service and one app serve both. Approximate parts cost **$8–12** *(check)*.
Notes for its board (parts, the antenna circuits, the ID command, what to check): `modules/radio/README.md`.

## Software

- `os/radio.c`: the one receiver of the device. Bands and steps by **region** (Settings ▸ App
  Settings ▸ Radio, or the app's Options ▸ Region...; automatic from the time zone): the
  Americas (FM 87.5–107.9 MHz in 200 kHz, AM 520–1710 in 10 kHz, 75 µs de-emphasis), Japan (FM
  76–95 MHz), elsewhere (FM 87.5–108 MHz in 100 kHz, AM 522–1710 in 9 kHz, 50 µs). It reads the
  signal and RDS once a second while playing, keeps the device dozing instead of off (as music
  does, `keeps_going()`), stops at an empty battery, and takes turns with music
  (`media_play` stops the radio, the radio pauses music). Volume: the device's
  (`voice.volume`), the volume keys too.
- **Presets:** `PDA/radio/presets.json` on the card (approved by the user 2026-12-25), in the
  backup's list:
  ```json
  {"version": 1, "presets": [{"band": "fm", "khz": 101100, "name": "NIGHTOWL"}]}
  ```
  At most 40; `band` is `fm`, `am`, `sw` or `lw`; frequencies in kHz in every band.
- **Card apps:** `pda.h` revision 69 (approved 2026-12-25): `pda_radio_play/tune/seek/step/stop`,
  `pda_radio_status`, `pda_radio_band`, the presets, `PDA_EVT_RADIO`, `PDA_FEAT_RADIO`. Lua:
  `pda.radio_*` and the `radio(changed)` callback (`sdk/README.md`). Rust: `pda::radio`.
- **The Radio app** (`apps/radio`): band, Play/Stop, Seek and step, the frequency with the
  station's name, text, stereo and signal bars, the presets (hold one: rename, delete with Undo,
  move), Scan for Stations, a sleep timer, mute, region. Works with keys only. Its antenna shows
  in the app list's title row while the radio plays.
- **Wake to radio** (Clock, `os/alarm.c`): the daily alarm plays the last station instead of
  the alarm sound, at half volume at least, with an hour's sleep timer; Snooze stops it until
  the next ring, OK leaves it playing. If the receiver can't start, the buzzer rings instead.
  Woken from off, the alarm first finishes finding a module (`exp_settle()`), and dialogs
  give the radio its ticks (`os_modal_wait_ms()`). `tests/ui/radiowake.txt`.
- **Simulator:** `exp insert radio` plugs the module, `part radio` (Settings) gives a built-in
  one; script commands `radio add|clear|is|volume` (`sim/README.md`).

## Licensing

Receive only: no transmitter, so no radio certification for it; as a receiver it falls under
FCC Part 15 subpart B (unintentional radiators), as the rest of the device does. RDS is an open
standard (IEC 62106; RBDS in North America) with no licence fee *(to my knowledge)*.
`docs/licensing.md`.
