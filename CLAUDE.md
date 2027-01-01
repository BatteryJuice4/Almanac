# CLAUDE.md — Almanac

A DIY handheld PDA in the spirit of the Palm IIIxe, built on the Raspberry Pi RP2350.
**Almanac** is the product name (it replaced "Pico PDA", 2026-11-22; kept by the user 2026-12-21, the web
address and trademark search to come; see `docs/licensing.md`). Users see "Almanac"; the repo folder and some identifiers still say Pico.
This file tells Claude Code what the project is, how it is built, the rules to follow,
and the order the work should happen in. Keep it up to date as decisions are made.

---

## 1. Project goals

- A pocket PDA that **looks and feels like Palm OS 3.x** (IIIxe era): 1-bit look (optional color), stylus-driven,
  instant-on, fast, simple.
- **Battery life measured in weeks**, not hours. The device sleeps almost all the time and
  wakes instantly on a tap, button, alarm, or module interrupt.
- Built-in apps: Date Book (calendar), Address Book (contacts), Memo Pad (notes),
  To Do List, Calculator, Clock/Alarms, IR Remote, Settings, Meshtastic client, Mail.
- **Third-party apps** in Lua (first), later native C/C++/Rust via a stable C ABI
  (or WebAssembly), loaded from internal flash or microSD.
- **Expansion modules** (Springboard-style) on a dedicated connector. First module:
  Meshtastic LoRa.

### Non-goals
- Not a smartphone. No animations. No full web browser **for now**: a basic text browser
  (HTML and Gemini) is a card app, and a graphical browser with images and JavaScript is
  planned for someday (user, 2026-12-08).
- Color is a **user-toggled option**, not the default look. Mono mode must remain a
  first-class, Palm-faithful experience.
- No use of real Palm OS code, ROMs, fonts, icons, or trademarks (see §9).

---

## 2. Hardware summary

| Block | Part | Notes |
|---|---|---|
| MCU | Rev 0: Pimoroni Pico Plus 2 W module (RP2350B + 16 MB flash + 8 MB PSRAM + RM2). Rev 1: RP2350B | Dual Cortex-M33 @ 150 MHz, 520 KB SRAM |
| Flash | W25Q128JV, 16 MB QSPI | Firmware, built-in apps, Lua apps, data |
| PSRAM | APS6404L, 8 MB QSPI (Rev 0). **Rev 1: 16 MB**, ISSI IS66WVS16M8 for now; the part may change if it becomes unavailable (user, 2026-12-08) | Screen buffers, Lua heap, app loading. Firmware reads the size at boot and must still work with 8 MB |
| Wi-Fi/BT | Raspberry Pi RM2 (CYW43439) | Power-gated; off unless an app needs it |
| Display | **Sharp LS044Q7DH01** 4.4", 320×240, black-and-white memory LCD (reflective) (since 2026-11-24; was the JDI LPM027M128C 2.7" color, too small to read) | Used **portrait: 240×320**, ~0.28 mm pixels. 5 V supply (TI TPS61099 boost, 2026-11-26), 3 V logic, SPI 1–2 MHz, EXTCOMIN from the RTC. Firmware supports other panels too (`docs/display.md`) |
| Brightness wheel | Side-mount thumbwheel potentiometer (10k–100k) into an ADC pin | Powered from a GPIO only while sampling (0 µA asleep). Firmware maps it to backlight PWM, and to contrast if the panel supports it |
| Touch | 4-wire resistive + TSC2007 (I2C) | PENIRQ wakes the MCU |
| Buttons | Rev 0: 11 buttons via TCA8418 (I2C). Rev 1: direct RP2350B GPIO, diode-ORed to one wake pin | Any button wakes the MCU. **Power, volume + and volume − on the right side** (vol +, vol −, power below; no power button on the front), brightness wheel on the left (user, 2026-12-25) |
| RTC | **Micro Crystal RV-3032-C7** (temperature-compensated, built-in crystal) | ±1.5 ppm at 0–50 °C (< 4 s/month), 160 nA. Alarms wake MCU; 1 Hz CLKOUT drives LCD EXTCOMIN; backup switchover + trickle charger for the **Seiko CPH3225A** supercap (MS621R cell as the replacement). Still sync time over Wi-Fi/USB when available |
| Power | BL-5C-style Li-ion, **BQ25185** power-path charger (runs from USB while charging), TPS63802 buck-boost | Fallback charger: TP4056 + P-MOSFET + Schottky load sharing |
| Battery % | Gated 1M/1M divider into an RP2350 ADC pin | No fuel-gauge chip; divider is switched off while asleep |
| Storage | microSD (SPI), power-gated | |
| IR | 38 kHz receiver (gated) + 940 nm LED via MOSFET | Driven by PIO. Remote control |
| IrDA | **Vishay TFDU4101** SIR transceiver, 115.2 kbit/s (2026-11-26) | Beaming between Almanacs; PIO encode/decode; shut down (< 1 µA) while off; SD needs a pull-up |
| Alerts | Rev 0: piezo buzzer + coin vibration motor. **Rev 1: no buzzer** (user, 2026-12-28): the motor, and alert sounds through the speaker (`port/common/tones.c`; a buzzer stays supported, with a Buzzer/Speaker choice only on a device with both: `docs/audio-out.md`) | `os/sounds.c`, Settings ▸ Sounds (2026-12-12) |
| Sound (Rev 1) | **TI TLV320AIC3110** codec (the DAC3101 with a mono ADC, same footprint: records too, user 2026-12-31; the DAC3101 replaced the mono DAC3100 2026-12-25) + **a TDK T3902 PDM microphone on the bottom edge** to the processor, no earpiece (calls on speakerphone, headset or Bluetooth; a module's call audio as PCM on slot pins 25-28) + **two small 8 Ω speakers on the bottom edge, either side of the USB-C** (user, 2026-12-25) + 3.5 mm headphone jack (user, 2026-12-16) **on the bottom edge near the left corner**, 13 mm in from the side (10 mm decided 2026-12-25; 3 mm further in for the corner screw, user 2026-12-28) | I2S from PIO, jack detection; Rev 1 pins chosen with its schematic. Bluetooth headphones (A2DP) on every board with the RM2. `docs/audio-out.md` |
| FM/AM radio (Rev 1) | **Skyworks Si4732-A10** (I2C 0x11), FM with RDS, AM, SW, LW (Si4735-D60 chosen 2026-12-25; its SOIC-16 sibling since 2026-12-28, user: JLCPCB stocks only the Si4732) | Audio into the TLV320AIC3110; FM antenna = the headphone cable, AM a ferrite loopstick; power-gated. The cheaper "Lite" and Rev 0 get it as a module (0x000B). `docs/radio.md` |
| USB | USB-C, device mode only, **centred on the bottom edge on the final board** (for docking stations; user, 2026-12-25). Rev 0: the module's own port, bottom right | Charging, mass-storage sync, firmware |
| Expansion | **Card-edge cartridge slot at the top rear** (user, 2026-12-25): I2C, SPI, UART, GPIO, INT, switched 3V3, VBAT, GND. The socket is on a soldered **slot board** (`hardware/slot`); the case covers the bay's lower half and a click detent holds a module (`docs/expansion.md`) | Each module has a 24AA02 ID EEPROM |
| NFC | **ST ST25R3916B** (SPI) + antenna, internal (2026-11-24) | Reader/writer, tag emulation (NFC-A/F), beaming. Wake-up mode (low-power card detection) can wake the MCU: "Wake on NFC tap" in Settings, off by default. Our own driver from the datasheet |
| Wireless charging | Qi receiver with 5 V out (e.g. TI BQ51013B, Renesas P9222), internal (2026-11-24) | Feeds the BQ25185 input, ORed with USB VBUS; a status pin tells the firmware. Coil and NFC antenna share the back: needs care (NFC detuning near the coil) |

Full parts list and cost estimate: `docs/Almanac_Parts_List.xlsx` (rebuilt 2026-11-26).

### Cost target
- **The full device's current price is accepted** (user, 2026-12-21): the 4.4" screen, NFC, Qi and IrDA stay.
  The **under-$100 target moves to a later, cheaper version** (an "Almanac Lite" with fewer parts built in).
  The history of the target:
- **Base device under $100 per unit** at a batch of 10. **Estimate 2026-11-26: ≈ $146**
  (Rev 0, with NFC, Qi and IrDA; `docs/Almanac_Parts_List.xlsx`): the 4.4" Sharp panel
  ($66 with its boost) and the Pico Plus 2 W module ($20) are 59 % of it. Savings ideas are
  in the workbook (Rev 1's bare chip, a cheaper display source, NFC / Qi / IrDA as build
  options, bigger batches); none chosen yet. **Review 2026-12-21** (`docs/cost-review.md`): with
  the 4.4" and every part kept, about $131 even at batches of 50-100; under $100 needs the user's
  choice (a smaller screen with larger fonts, fewer built-in parts, or a different target).
  The Meshtastic module is an optional add-on and is not included.
- Prefer JLCPCB **basic** parts to avoid extended-part fees. Flag any part that adds more
  than ~$1 per unit and suggest a cheaper equivalent before using it.

### Screen layout (portrait 240×320 on the 4.4" Sharp panel)
- **y 0–239: App area (240×240).** Palm's 160×160 at 1.5× scale.
- **y 240–319: Silkscreen area (240×80), compact layout:** Home/Menu in a column on the
  left, Calc/Find on the right, the writing box between, drawn by the OS. (On a taller
  panel such as the 2.7" JDI's 240×400 the OS uses its tall layout: buttons in a row
  above a bigger writing box.)
- **Screen sizes vary:** the firmware is meant to run on other panels in later devices,
  so code reads the size at run time (`hal_lcd_info()`, `ui_fb_width()`,
  `pda_screen()`); `docs/display.md` has the panels and the plan for apps.
- All UI art is drawn **natively at this resolution**. Never scale 160×160 bitmaps.

### GPIO map
> TODO: fill in once the schematic is drafted. Every pin assignment lives in
> `firmware/devices/<name>/pins.h` (Rev 0: `firmware/devices/rev0/pins.h`) and nowhere else. Provisional so far: I2C0 on GP4/GP5 for
> boot-time probing; microSD on SPI0 (GP16 MISO, GP17 CS, GP18 SCK, GP19 MOSI, GP20 card
> detect, GP21 power enable); IR on GP14 (LED, PIO carrier), GP15 (receiver output),
> GP22 (receiver power); expansion connector (shared buses: main I2C, the SD card's spi0)
> UART0 on GP0 (TX) / GP1 (RX), GP2 module INT, GP3 module detect, GP6 module SPI CS,
> EXP_3V3 enable and a spare signal on TCA8418 GPIOs (`docs/expansion.md`); Rev 0
> buttons on a 4 x 4 TCA8418 matrix, ROW0-3 x COL0-3 (user, 2026-11-26; `KEYPAD_MAP`);
> USB VBUS sense on TCA8418 ROW7 (user, 2026-11-26); NFC
> (ST25R3916B) on its own spi1 (GP10 SCK, GP11 MOSI, GP12 MISO, GP13 CS), GP7 IRQ, GP8
> power enable (user, 2026-11-25; `docs/decisions.md`). Phase 1 devices (user,
> 2026-11-25): the display on its own PIO bus on header pins (GP9 DISP, GP26 SCLK, GP27 SI,
> GP28 SCS), IrDA transceiver on inner pads GP32 TXD, GP33 RXD, GP34 shutdown (user,
2026-11-26), the rest on the module's inner pads (GP30 boost enable, GP31 front light, GP37
> buzzer, GP38 PENIRQ, GP39 keypad INT, GP44 RTC INT, GP40/41 battery/wheel ADC, GP42 sense
> enable, GP46 vibration); charger and Qi status on TCA8418 inputs. Inner-pad numbers are
> **to confirm on the board's printed pinout**. RP2350B ADC pins are GP40–47, not GP26–29.
> **Checked 2026-12-21: the Pico Plus 2 W has no inner pads** (Pimoroni's schematic: only GP0–22 and GP26–28 on
> the edge, GP26–28 joined to ADC GP40–42 through 1 kΩ). A new plan that fits is proposed in
> `hardware/rev0/README.md`, **approved by the user 2026-12-21 for Rev 0 only** (with module power option A:
> our 3.3 V into its 3V3 pin, 3V3_EN low, VSYS unconnected); `pins.h` changes with the schematic. **Rev 1 keeps
> the earlier plan** above, every signal on its own RP2350B pin.

---

## 3. Power rules (non-negotiable)

Targets: **sleep ≤ 0.3 mA**, awake (no backlight) ≈ 20–30 mA.

1. Default state is **asleep**. The main loop must idle into the lowest power mode whenever
   there is no pending work.
2. Sleep uses **Pstate with SRAM0 retained**. Anything that must survive a battery swap is
   written to flash, not just kept in RAM.
3. Wake sources: touch PENIRQ, keypad INT, RTC alarm, expansion INT, USB VBUS, wireless
   power, and the NFC chip's IRQ when "Wake on NFC tap" is on (2026-11-24).
4. Every optional peripheral is **power-gated** and off unless in use: RM2, microSD,
   IR receiver, expansion 3V3, backlight, brightness wheel, battery divider, NFC (fully
   powered down unless in use or "Wake on NFC tap" is on).
5. When a rail is gated off, drive its signal pins low or high-Z so nothing back-powers it.
6. Never busy-wait or poll in a loop. Use interrupts, timers, and FreeRTOS blocking calls.
7. Any change that may affect sleep current must be measured with the Power Profiler
   Kit II before it is merged. Record results in `docs/power-log.md`.

---

## 4. Software architecture

- **Toolchain:** Pico SDK (C11 / C++17), CMake, `arm-none-eabi-gcc`, `picotool`.
- **RTOS:** FreeRTOS (RP2350 port, SMP). Core 0 runs the UI/event loop; core 1 is for
  background work (radio, storage, Lua GC) when needed.
- **Graphics:** custom framebuffer + Palm-style widget toolkit. No LVGL.
  - **Screen size is not fixed** (user, 2026-11-24): later versions and newer devices
    run the same firmware on other panels. The panel is described by `hal_lcd_info()`;
    the framebuffer, the app area (`ui_app_height()`) and the silkscreen size themselves
    from it; new UI code must not assume 240 × 400. Forms are designed for 240 × 240 and
    every widget gets an **anchor** (`UI_A_BOTTOM`, `UI_A_FILL`, ...) so it fits a bigger
    app area; check new screens with `--panel ls032` (336 × 336 app area). Panels,
    anchors and the plan: `docs/display.md`.
  - Framebuffer stores a **palette index per pixel** (8-color panel; 4 bits/pixel in RAM
    is fine, ~48 KB). The display driver packs it into the panel's transfer format.
  - All UI code draws with **theme roles** (`COLOR_FORM_BG`, `COLOR_TEXT`, `COLOR_ACCENT`,
    etc.), never raw colors. A **mono theme** maps every role to black or white; a
    **color theme** maps roles to the 8 panel colors. Toggling color = switching themes.
  - Apps and Lua get theme roles through `pda.h`; raw colors are allowed but must look
    acceptable when mono mode forces them to black/white.
- **Event model:** Palm-like. A single event queue (`penDown`, `penMove`, `penUp`,
  `keyDown`, `ctlSelect`, `lstSelect`, `menu`, `appStop`, `nilEvent`, etc.).
  Apps implement `AppStart`, `AppEventLoop`, `AppStop` equivalents.
- **Widgets:** Form, Label, Button, PushButton, Checkbox, PopupTrigger + List, Field
  (text input), ScrollBar, Table, Menu bar, Alert dialog, Title tab.
- **Input:** Graffiti-style single-stroke recognizer in the silkscreen area
  (our own stroke set, inspired by but not copying Graffiti), plus on-screen keyboard.
- **Storage:** LittleFS on internal flash for OS files only (`/flash`: settings). The
  user's data and installed apps are on the microSD card (`/sd`, FAT/exFAT) in a `PDA/`
  folder (layout in `firmware/os/fs.h`). User data stored in open formats: `.ics`
  (calendar), `.vcf` (contacts), `.md` (memos), `.json` (to-dos), `.png` (sketches), `.csv` (expenses),
  `.eml` (mail, `docs/mail.md`), `.gpx` (GPS tracks, `docs/gps.md`), `.wav` (voice memos, `docs/audio.md`),
  `.jsonl` (text messages, `docs/cellular.md`), the radio's stations in `radio/presets.json` (`docs/radio.md`),
  alert sounds: the user's `.wav` in `sounds/`, a contact's in `X-ALMANAC-RINGTONE` / `-TEXTTONE` lines, an event's
  alarm in `X-ALMANAC-SOUND` inside its `VALARM` (`docs/alert-sounds.md`).
- **Sync:** USB mass storage exposing the microSD card (HotSync replacement).
- **App API (PDA SDK):** one versioned C header `sdk/include/pda.h`. Lua bindings and any
  future native/Wasm apps all go through this API. Never break it without bumping
  `PDA_API_VERSION`.
- **Meshtastic:** runs on the expansion module's own MCU (Seeed XIAO nRF52840 +
  Wio-SX1262; RAK4631 is an alternative). A bridge on the module talks to the PDA over
  UART with **our own simple protocol**; Meshtastic's GPL-3.0 code and protobufs stay on
  the module (licensing, `docs/decisions.md` 2026-11-21). Never put Meshtastic code or
  generated protobuf code in the PDA firmware.

### Repository layout
```
firmware/          the firmware (three layers: docs/porting.md)
  hal/             hal.h (what the OS asks for), port.h (what a chip can do),
                   absent/ ("not there" versions of every optional part)
  devices/         one folder per device: device.cmake (chip, parts), pins.h; rev0, rev1
                   (a draft), template
  drivers/         parts, on port.h only, for any chip: lcd_sharp, lcd_mipi_spi, touch_tsc2007, touch_ft6x36,
                   keys_tca8418 (Rev 0), keys_gpio, clock_rv3032, power_bq25185, light_pwm, audio_tlv320dac3100,
                   wheel_adc, nfc_st25r3916, card_sd, modules_conn, parts_serial
  port/            rp2350/ (Pico SDK), common/ (the same on every chip), template/
  os/              event queue, power manager, app manager, settings, storage
  ui/              framebuffer, fonts, widgets, graffiti
  apps/            built-in apps (one folder each)
  lua/             Lua VM + pda bindings
sim/               SDL2 desktop simulator (Linux) — same ui/os/apps code
sdk/include/pda.h  public app API
modules/           expansion module firmware & docs
hardware/          KiCad projects (main board, modules), enclosure STEP files
assets/            original fonts and icons (source + generated C arrays); fonts/ja: not ours, free
docs/              parts list, power log, decisions, pin map
tools/             asset converters, flashing scripts
```

---

## 5. Build, run, flash

```bash
# One-time: fetch pinned pico-sdk 2.3.1 + FreeRTOS submodules (firmware only)
tools/bootstrap.sh

# Simulator (fastest iteration — use this first for all UI work)
cmake -S sim -B build-sim -G Ninja && cmake --build build-sim && ./build-sim/pda-sim
./build-sim/pda-sim --headless --script tests/ui/<name>.txt --screenshot out.png
./build-sim/pda-sim --headless --script tests/ui/<name>.txt --update-refs   # regenerate refs; review them!

# Unit + screenshot tests (host)
ctest --test-dir build-sim --output-on-failure

# Firmware (prints arm-none-eabi-size after every build)
# Default board: Pimoroni Pico Plus 2 W (pimoroni_pico_plus2_w_rp2350). PSRAM is required.
cmake -S firmware -B build -G Ninja && cmake --build build   # -DPDA_DEVICE=rev1|template
tools/flash.sh            # = picotool load -x build/pda.uf2 -f, then serial console on /dev/ttyACM0
```

Simulator controls and the script language are documented in `sim/README.md`.
The firmware's USB serial console accepts `help`, `status`, `check` (the port check), `bringup` (every part and
power state, for `tools/bringup.py`: `docs/bringup.md`), `stacks` (each task's stack use; `tools/stackuse.py` for the
worst case), `sleep <ms>`, `tap`, `key`, `app <name>`, `reboot`, `bootsel`.

After editing `assets/fonts/*.font`, run `tools/fontconv.py` (a ctest fails if
`assets/gen/fonts.c` is stale). The hidden `gallery` app (`--app gallery`) shows every
font and widget; screenshot tests drive it.

---

## 5a. Testing without the final hardware

Until the project's parts are bought, all testing uses the **SDL desktop simulator** and a
**Pimoroni Pico Plus 2 W** (bare board, no peripherals; the test board since 2026-11-24).
The plain Pico 2 W is **no longer supported** (no PSRAM; user, 2026-11-24).
Wokwi was evaluated and **not adopted** (its CLI/CI features are paid). Do not add it.

### SDL desktop simulator (`sim/`)
- Runs the same `os/`, `ui/`, `apps/`, and `lua/` code as the firmware, on Linux.
- Implements the HAL with simulated devices:
  - **Display:** a window showing the palette framebuffer exactly as the panel would:
    `--panel ls044` (the device's 4.4" Sharp, 240×320 black and white; the default) or
    `--panel jdi027` (2.7" JDI, 240×400, 8 colors). Optional zoom and `--true-size`.
  - **Touch:** mouse = stylus (press/drag/release → `penDown`/`penMove`/`penUp`).
  - **Buttons:** 9 keyboard keys mapped to the hardware buttons (document the mapping in
    `sim/README.md`).
  - **Brightness wheel:** mouse wheel or `+`/`-` keys.
  - **RTC:** host clock, with a command to set a fake time and fire alarms instantly.
  - **Battery / charger:** simulated level and charge state, changeable from the CLI or keys.
  - **Storage:** internal flash and microSD map to folders on disk
    (`sim-data/flash/`, `sim-data/sd/`).
  - **Expansion bus:** a fake Meshtastic module that replays scripted messages, so the
    client app can be built before the module exists.
  - **Power:** "sleep" is simulated (screen freezes, events wake it) and every sleep/wake
    is logged, so power-manager logic can be tested even though current can't be.
  - **Speed:** `--speed device` (F9; script `speed`) runs apps as slowly as the device:
    processor time stretched by `os/bench.c`'s score ratio, storage times added, the
    display's bus running beside; device profiles (`rev1`, `rev0`, `picoplus2w`, `pc`, or a file) for later
    devices. The RP2350's score is an estimate until the console's `bench` runs on a
    board (`docs/speed.md`, 2026-12-10).
  - **What work costs:** `--work-log`, and `tools/worklog.py` (run / top / diff) over the
    screen tests; compare instructions, not ms. The OS was made about a third cheaper with it
    2026-12-12 (`docs/speed.md`: display sent in the background, Lua without a count hook,
    signatures, decompression, drawing). Untested on hardware.
- **Headless mode** for automated checks:
  `pda-sim --headless --script tests/ui/<name>.txt --screenshot out.png`.
  Scripts send taps, strokes, keys, and time jumps, then take screenshots or assert text.
- **Screenshot tests** live in `tests/ui/`, with reference images in `tests/ui/ref/`.
  Every widget and app screen has a test in both mono and color themes. A change that
  alters a reference image must say so in the commit message, and the new image must be
  looked at before it replaces the old one.
- **Unit tests** for non-UI logic (event queue, settings, `.ics`/`.vcf` parsing, Graffiti
  recognizer, Meshtastic bridge protocol) run with `ctest` on the host.

### Bare Pico Plus 2 W
Use it for everything that must run on the real chip but needs no external parts:
- Firmware builds, boots, and flashes with `picotool`; UF2 update flow.
- FreeRTOS on **both cores** (the simulator can't prove SMP behavior).
- USB mass storage (sync) and USB serial logging.
- Wi-Fi via the onboard CYW43439.
- PIO programs (IR carrier, button scanning) checked on a GPIO, with an LED if available.
- Sleep/wake: enter Pstate, wake from BOOTSEL/GPIO or the always-on timer, confirm
  retained-RAM state survives. Current readings are rough here (the board's own regulator
  and LED add draw); record them in `docs/power-log.md` as "bare Pico Plus 2 W baseline."
- PSRAM: `status` on the console shows it found (8 MB); app heap, Lua arena, USB drive.
- Flash/RAM usage with `arm-none-eabi-size` after every firmware build (its `bss` counts
  PSRAM too; SRAM ends at the `__end__` symbol).

The firmware must build and boot on the bare Pico Plus 2 W **with no peripherals attached**:
drivers for missing devices fail gracefully, log a warning over USB serial, and the OS
falls back to a serial-only test mode instead of crashing.

When the board is plugged into the user's Linux machine, Claude Code may flash it and
read its serial output directly (`picotool load -x build/pda.uf2 -f`, then the USB serial
port, typically `/dev/ttyACM0`).

### What needs real parts (wait for them)
Display, touch, keypad, RTC, charger, battery divider, brightness wheel, IR receiver,
microSD socket, and true sleep-current measurement. Until then, these drivers may be
written against their datasheets but are marked **untested on hardware** in their file
headers.

---

## 6. How Claude Code should work on this project

1. **Simulator first.** All UI, widget, app, and Lua work is built and verified in `sim/`
   before touching hardware. After any UI change, render a headless screenshot and look at
   it before calling the task done. Anything that must run on the real chip is checked on
   the bare Pico Plus 2 W (§5a).
2. **Until the parts arrive,** phases may overlap: Phases 3, 4, and 6 can proceed in the
   simulator while Phase 1 and 2 hardware tasks wait for parts. Hardware-dependent "done
   when" checks stay unchecked until verified on real parts.
3. **One milestone at a time** (§7). Do not start the next milestone until the current
   one's "done when" checks pass, except for the overlap allowed in rule 2.
4. **Hardware-dependent code stays behind a HAL** (`firmware/port`, `firmware/drivers`).
   Parts (`drivers/`) use `hal/port.h` only, never an SDK header (`docs/porting.md`).
   The simulator implements the same HAL with SDL. Shared code must not include Pico SDK
   headers directly.
5. **Small commits** with clear messages. Each commit builds for both sim and firmware.
   **Chip drivers** that can be portable go in their own public MIT repo
   (`github.com/BatteryJuice4/<chip>-driver`), vendored as a submodule in `third_party/`
   (user, 2026-11-25); the glue (HAL) is a file in `firmware/drivers/`. Change a
   driver upstream, push, then move the submodule. `docs/decisions.md` 2026-11-25.
6. **Ask before** changing: the pin map, the public API (`pda.h`), the file formats, the
   power architecture, or anything in `hardware/`.
7. **Verify hardware claims.** When unsure about a chip register, timing, or current figure,
   say so and point to the datasheet section rather than guessing.
8. **Memory budget:** keep an eye on SRAM. Large buffers go in PSRAM. Report flash/RAM
   usage after firmware builds (`arm-none-eabi-size`).
9. **No dynamic allocation in drivers or ISRs.** Apps and Lua may allocate from the
   app heap.
10. **Style:** C11, 4-space indent, `snake_case` for functions/vars, `UPPER_CASE` macros,
   module prefix on every public symbol (`lcd_`, `ui_`, `evt_`, `pwr_`). Format with the
   repo's `.clang-format`.

---

## 7. Roadmap, state and rules

The full history of what was built, item by item, with file names, tests and dates, is in
**`docs/history.md`** (moved there word for word 2026-12-21 to keep this file short). Read the part you need
there; `docs/decisions.md` has the user's choices. **Add new work to `docs/history.md`, not here**; this
section keeps only the state, the rules and what is open.

### Where things stand (2026-12-21)
- **Everything that can be done without the parts is done in the simulator:** the OS and its built-in apps,
  `pda.h` up to revision 70, the Lua runtime and the Rust SDK (`../Almanac-Rust`), card apps in
  `../Almanac-Apps` (new ones in **Rust**, shared code in its `crates/`), Almanac Desktop (`../Almanac-Desktop`),
  Almanac Studio (`../Almanac-Studio`), the store (`../Almanac-Store`), the module firmware that compiles,
  the flip phone's layout (`docs/phone.md`) and the games work (`docs/games.md`). **All of it is untested on
  hardware.**
- **Waiting for the board (Pimoroni Pico Plus 2 W):** Phase 0's run on the board, Phase 1's drivers on real
  parts, Phase 2 (power: written with the board in hand, `docs/power.md`), sleep-current measurements, core 1
  and the clock on Rev 0, Studio's Run on Device over USB.
- **Waiting for the user:** the project's own web address (candidates in `docs/decisions.md` 2026-12-25), signed downloads and releases (prepared: `docs/releasing.md`, `CHANGELOG.md`, `site/`), signing certificates (when sold), the real store's
  address, hosting and key, the final chip (§8 item 4).
- **The plan being worked through:** see the memory notes and the newest entries of `docs/decisions.md`.

**Targets (user, 2026-11-22/24):** Rev 1, tested on a **Pimoroni Pico Plus 2 W** (both have 8 MB PSRAM and
the RM2 radio on the same pins); Rev 0 uses a Pico Plus 2 W module. The plain Pico 2 W is dropped. Memory:
about 63 KB of static SRAM free (`docs/memory-audit.md`, 2026-12-21). **PSRAM size profiles** (user, 2026-12-08; `firmware/hal/psram_sizes.h`):
`-DPDA_PSRAM_MB=8` (default: the Pico Plus 2 W and Rev 0; app heap 1.5 MB, Lua arena 1 MB, index cache 1 MB,
app list 256 KB, word lists 1 MB; **7.3 MB used, only 0.68 MB free** with every other area,
`docs/memory-audit.md` 2026-12-21) or `16` (Rev 1; 4 MB / 3 MB /
2 MB / 1 MB / 2 MB; 14.6 MB used). The simulator's `--psram 8|16` (default 16, or `$PDA_SIM_PSRAM`); the tests
pass with both. No set number of installed apps (user, 2026-11-24).

### Rules learned while building (each was stated where its feature was built; `docs/history.md`)
- **Screens and keys:** nothing new may count on a screen size or a number of buttons. A new dialog or screen
  must work with arrows, OK and the soft keys; one that is not a form names them with `ui_soft_set()`. A new
  "Tap ..." text gets a row in `os/tr_keys.c`. An app that draws what the user taps lists it with
  `pda_key_spots`. A phone's screen test has a `# device: phone` line. Code that draws inside a gadget at
  fixed positions reads the gadget's rectangle (left-handed moves it).
- **Text:** new texts get a row in `assets/lang/strings.tsv` (then `tools/trconv.py`), texts built in code use
  `tr()`, and a translated text never goes into a file, a setting or a comparison. Text drawn cut short goes
  through `ui_text_draw_trunc` or calls `ui_note_cut()`. Text an app draws itself offers
  `ui_text_hold_menu` on a hold. A message is one text (wrap it with `ui_draw_text_para`), never pieces drawn on
  fixed lines; new wording follows Android / Pixel style (`docs/decisions.md` 2026-12-29). Show a time or date only through `os/dt.h`'s format functions; lay out weeks
  with `dt_week_col`. A new built-in app gets a page in `assets/help/en.md` (and `en-keys.md`).
- **Settings:** a new setting gets a row in `k_rows[]` or a line in `k_subs[]` (`apps/settings/settings.c`),
  and a page in `set_pages.c` when it needs one. A new small file with the user's data belongs in
  `os/backup.c`'s list, a secret setting in `keep_setting()`.
- **Records:** call `trash_*()` before deleting a record in any app; a new delete in a built-in app offers
  Undo (`ui_toast`, `trash_undo_begin`) rather than a second question. Tick to-dos with `todo_db_tick()`,
  never by setting `done` alone. Code that reads contacts.vcf, datebook.ics or expenses.csv uses
  `late_open()` or calls `late_settle()` first. A new kind of record with a Private mark seals its values when
  `seal_enabled()` and never rewrites a shut one; a screen showing a private record calls
  `screenpic_secret()`.
- **Background, power, radios:** anything that draws or asks while `os_background()` must not show. Anything
  new that runs a card app by itself checks `safe_on()`. Anything new that sends by itself asks `air_on()` or
  `air_stops()`. Anything new that keeps the device awake by itself names itself with `battuse_hold()`.
  Anything new that plays sound goes through `aout_*`; an alert names its sound with `os/alertsnd.h`'s specs
  and plays it through `snd_notify` / `snd_text` / `snd_ring_from`, never a tone row of its own. Studio's battery figures follow `os/battuse.h`: change
  both together. Never busy-wait (§3).
- **UI toolkit:** a modal loop ended by a tap meant for something else hands it on with `ui_modal_pass_tap`
  (never `evt_post` of the pen down alone). The control slot table fills `hal_ctl_area()` to the byte: put a
  new per-kind field in the kind's own struct. A new title-row icon of a built-in app is a line in
  `apps/launcher/launcher_sysicons.c`.
- **Parts and ports:** never find a function by a module's product number: ask `part_src()`. A change to
  `port.h` goes into `port/rp2350`, `port/esp32s3`, `port/template` and `tests/port/port_fake.c`. Each part's
  `pins.h:` list in its first comment stays true to the code. Flash read outside the running image goes
  through `XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE`, never `XIP_BASE`. New big buffers: keep the 8 MB PSRAM
  build fitting.
- **API and apps:** run `tools/compat.py --release` after publishing a `pda.h` revision. A card app that saves
  a token seals it with `pda_app_key`. `os/link.c` serves any transport (`link_tp_t`). Never sign in the
  firmware (`sim/ed25519_sign.c` is simulator only). A change to the Apps repo's `crates/dav/src/plan.rs` goes
  into Desktop's `dav.cpp` too. New card apps are written in Rust (the Lua ones stay Lua).

### Hardware checks still open
Phases 0, 1, 2, 4, 5, 7, 8, 9 and 12 each have checks that wait for real parts; their lists and "done when"
lines are in `docs/history.md` ("Phase 0" ... "Phase 12"). Phase 11's (a sync tested on Linux, Windows and
macOS by a person) and Phase 13's (the guide read by a new reader) wait for people. Check a box there when it
is verified on hardware.

## 8. Open decisions

Record the outcome in `docs/decisions.md` when resolved.

1. **Display lighting:** decided 2026-11-26 (below and `docs/decisions.md`); still open:
   whether a seller's ready-made front-lit LS044Q7DH01 is usable (specs, LED tail), and
   the LED part and current, at the Rev 0 schematic. **Decided 2026-12-25 (user):** QBLP617-IW side-view LEDs,
   9.1 mA (22 Ω); Azumo's panel only for a quote at 100+ (`docs/parts-proposals.md`).
2. **Record IDs for two-way sync (Phase 11; a file format change, ask first).** Events
   already have UIDs; contacts and to-dos do not. Proposal: add the standard vCard `UID`
   and an `"id"` to each to-do, plus a last-changed time on every record; old files load
   and gain IDs on their next save. Memos are identified by file name.
   **Approved by the user 2026-11-22**; **built 2026-11-24** (Phase 11, first item).
3. **NFC antenna and Qi coil** (Phase 12): **stacked as one combined coil, centred on the back** (user, 2026-12-25;
   replaces the 2026-11-26 placement below); still
   open: the Qi receiver part, the induced-voltage check and NFC protection near the
   coil, and the NFC/Qi pins in `pins.h`. **Decided 2026-12-25 (user):** BQ51013C on the final board; NFC clamps
   (voltage to choose from the antenna's swing) and the four-state check at bring-up (`docs/parts-proposals.md`).
4. **The final board's chip** (reopened by the user 2026-12-11: the RP2350 may be too slow).
   **Provisionally the ESP32-S31 (user, 2026-12-25), confirmed after a development board runs the port.**
   Candidates in `docs/speed.md`: the Espressif ESP32-S31 is the best so far (user; cheaper than the RP2350B
   with its radio and PSRAM), then SiFli SF32LB56; the Alif Ensemble E3 is a possible option. **Ruled out
   (user): Pine64's Ox64 / "Ox128" (Bouffalo BL808)**, reasons there; don't propose it again. Fixed already (user): **Rev 0
   with the Pico Plus 2 W stays the test board** whatever is chosen, and the **final board is
   ordered with all or most parts soldered on**, so BGA parts are fine. Until it is chosen,
   Rev 1 below means the RP2350B plan. `docs/decisions.md` 2026-12-11.

Resolved:
- IR (user, 2026-11-26): **add IrDA beaming** (TFDU4101, GP32/33/34, our own protocol
  over SIR; 2.6 KB SRAM) alongside the 38 kHz remote-control IR. **Front-light driver:
  TI TPS61160** running the 4 corner LEDs as one series string from VSYS, PWM on GP31.
  **NFC antenna and Qi coil:** separate, the coil centred over the battery, the NFC loop
  on a flex at the top of the back with its own ferrite, ≥ ~10 mm apart; NFC listening
  and wake on tap off while on a pad (done). `docs/decisions.md`.
- Display details and its 5 V boost (user, 2026-11-26): the LS044Q7DH01 draws 250 µW on
  a still image, 650 µW updating at 1 Hz (≈ 50 / 130 µA at 5 V); 10-pin 0.5 mm FPC (SMK
  CFP-4610-0150F or Molex 51441-1093H). Boost: **TI TPS61099** fed from the charger's
  system output, enabled by GP30, fully disconnected when off: the **adjustable
  TPS61099DRVR (2 × 2 mm WSON) on Rev 0**, the **fixed 5.0 V TPS610997 (WCSP) on Rev 1**.
  Panel + boost ≈ 90–100 µA from the battery with the screen showing, about a third of
  the sleep budget; "off" turns both off. `docs/decisions.md`, `docs/display.md`.
- Front light (user, 2026-11-26): **our own edge-lit approach (option A)**, not Azumo's
  film (~$200–300 each, over the whole device's budget). Steps: **first, 4 white LEDs at
  the corners of the screen** shining across it (simplest, no light guide); then, if
  needed, a thin acrylic light guide lit from one edge. In parallel, look for the panel
  **sold with a front light already fitted** (easier if the price and specs work out).
  One PWM line (GP31) dims them all; the driver must hold each LED's current steady and be
  powered off while the light is off. Details in `docs/decisions.md`.
- Display is the **Sharp LS044Q7DH01** 4.4" black-and-white memory LCD (user,
  2026-11-24: the 2.7" JDI LPM027M128C's text was too small; its size "looks practically
  perfect" in the simulator). Color stays in the software for future color panels.
  E-paper was ruled out. Details in `docs/decisions.md` and `docs/display.md`.
- Rev 1 MCU was decided as **RP2350B** (direct-GPIO buttons); **reopened 2026-12-11** (item 4 of the open list above). Rev 0 keeps the TCA8418 because its
  module (Pico Plus 2 W since 2026-11-24) breaks out few free GPIOs; check its pinout
  before the schematic.
- Every board has **PSRAM**; the plain Pico 2 W is no longer supported (2026-11-24).
- Charger is **BQ25185** (keeps run-from-USB while charging); TP4056 load-sharing circuit
  is the fallback.
- Fuel gauge replaced by a gated ADC divider.
- Brightness/contrast control is a **thumbwheel potentiometer read by firmware**, not an
  analog control in the display or LED circuit (a permanently powered divider would
  exceed the sleep budget, and the chosen displays don't take an analog contrast voltage).
- Lua is **5.4.7** with a 2 MB arena in PSRAM;
  sandbox and limits in `docs/decisions.md` (2026-11-20).
- Rev 1 keeps the **RM2 radio module** (not a bare CYW43439): the SDK's BTstack license
  covers only Pico W / Pico 2 W / RM2 products, and the RM2 is pre-certified (2026-11-20).
  Rev 0's Pico Plus 2 W carries an RM2 (confirm on Pimoroni's spec sheet).
- Meshtastic's GPL code stays **on the module**; the PDA uses our own UART protocol
  (2026-11-21). Rev 1 wires the RM2 to the same radio pins as the Pico Plus 2 W
  (GPIO23/24/25/29).
- RTC backup is a **Seiko CPH3225A** supercap (11 mF, 3.3 V; user, 2026-11-25): charged
  from VDD through the RV-3032's diode and 7 kΩ (~3.05 V), Direct Switching Mode; about
  20 h (worst case) to 32 h of timekeeping, enough for a battery swap. Replacement if it
  gives trouble, or for a later, upgraded or more rugged device: the **Seiko MS621R**
  rechargeable cell (a year or more). Schematic notes: 100 nF on VBACKUP, EVI to VSS
  through 10 kΩ, a pull-up on INT, and a series resistor on CLKOUT → EXTCOMIN (a fresh
  RV-3032 outputs 32.768 kHz until the firmware's first boot). `docs/decisions.md`.
- RTC is **RV-3032-C7** (temperature-compensated). PCF8563 rejected for drift
  (~1 min/month); accuracy outranks the ~$3 cost difference.

---

## 9. Legal / originality rules

- Do **not** copy Palm OS source, ROMs, fonts, icons, sounds, or Graffiti stroke tables.
  Recreate the **style** with original artwork and code.
- Do not use "Palm," "Palm OS," or "Graffiti" in the product name, UI, or code identifiers.
  Likewise keep "Pico" and "Raspberry Pi" out of the product name and UI (trademarks).
- PumpkinOS and rePalm may be studied for behavior, but check licenses before reusing
  any code, and never reuse Palm ROM content.
- Third-party libraries must have licenses compatible with the project
  (prefer MIT/BSD/Apache). Track them in `docs/third-party.md`.
- Anything that could stop the device being **sold commercially** (licenses, GPL code,
  patents such as exFAT, radio/Bluetooth certification, USB IDs, trademarks) is tracked
  in `docs/licensing.md`. Check it, and update it, whenever a library, radio, file format,
  logo, network service or product name is added. Never link **other people's**
  GPL code into the firmware (it conflicts with BTstack's and cyw43-driver's terms, and only
  their authors could permit it).
- **Our licence (user, 2026-12-12):** GPL-3.0-or-later with the additional permissions in
  `EXCEPTIONS.md` (the radio libraries; apps and plugins made with the SDK may have any licence)
  for the OS, Desktop, Studio, the Rust SDK and the Apps; AGPL-3.0-or-later for the Store; MIT only
  for the chip drivers. `EXCEPTIONS.md` is the same file in all five repositories: change it in
  all, and only when the user agrees.
- **Hardware licences (user, 2026-12-28):** the board designs CERN-OHL-S-2.0 (`hardware/LICENSE`), the 3D-printed
  case and button models CC BY-SA 4.0 (`hardware/case/LICENSE`); scope in `hardware/NOTICE.md`.

---

## 10. Hardware / PCB workflow

### Tools
- **KiCad 10** (KiCad 9 acceptable) with `kicad-cli` on PATH. Host is Linux.
- **kicad-happy** Claude Code plugin for design review (schematic analysis, PCB review,
  EMC pre-compliance, BOM, fab release gate).
- **Freerouting** for non-critical nets only.
- Edit KiCad files directly and verify with `kicad-cli`. Do not rely on MCP editing tools.

### Two-revision plan
- **Rev 0 — carrier board (4-layer: an inner ground plane; user, 2026-12-26).** A Pimoroni Pico Plus 2 W is soldered on as a
  module (castellated pads; check its footprint and height first), so the RP2350 power,
  flash, PSRAM, crystal, USB, and radio layout are already proven. The carrier holds the display connector, touch, TCA8418 keypad, RTC,
  charger, buck-boost, battery divider, microSD, IR, buzzer, vibration motor, and
  expansion connector.
  Purpose: validate the peripheral circuits, power gating, sleep current, and enclosure.
- **Rev 1 — full main board (4-layer).** Bare RP2350B + RM2 + W25Q128 flash + APS6404L
  PSRAM, buttons on direct GPIO with a diode-OR wake line, production display. Start from Raspberry Pi's published RP2350 reference/minimal design and copy its
  layout for the core-voltage regulator, crystal, flash, and USB as closely as possible.
  **Plan and state: `hardware/rev1/README.md`** (user, 2026-12-28: the blocks that don't depend on the chip are
  drawn now; the processor block waits for the final chip). **Its mechanical layout** (every place the case touches,
  checked against Rev 0's board) is `hardware/rev1/mech.py`; the **test case** around it is `hardware/case/case.py`
  (build123d, 18.0 mm thick; user, 2026-12-28). **Silkscreen (user, 2026-12-28):** the name and revision, and the **Source Location**
  `github.com/BatteryJuice4/Almanac` (CERN-OHL-S asks for it; `hardware/NOTICE.md`). The **Almanac logo** (not
  designed yet) goes on the **final, sellable board** once the device is sold, after its trademark check.

### Division of labor
**Claude Code does:**
- Schematic capture, one functional block at a time, from datasheet reference circuits.
- Footprint/symbol selection and library management (prefer KiCad stock libraries;
  JLCPCB basic parts where possible).
- Proposed component placement (user reviews and adjusts).
- Routing of non-critical nets (I2C, slow SPI, GPIO, buttons, LEDs, power to light loads).
- Running ERC, DRC, kicad-happy reviews, and generating fab outputs.

**User does (Claude may advise and review, but does not route these autonomously):**
- RP2350 core-voltage regulator inductor and its loop (copy the reference layout).
- QSPI flash and PSRAM traces (short, direct, length-matched where required).
- RM2 placement and antenna keep-out (no copper on any layer per RM2 datasheet).
- USB-C D+/D− differential pair (90 Ω, matched, no stubs).
- Buck-boost regulator power loop and its input/output capacitors.
- Battery contacts, charger thermal pad, and anything touching the enclosure.

### Rules for every schematic/PCB change
1. One functional block per change. Describe the block and its source reference circuit
   (datasheet section or reference design) in the commit message.
2. Every IC gets the decoupling its datasheet specifies, placed at its pins.
3. Every power-gated rail gets a load switch from §3, and every signal crossing into a
   gated domain is checked for back-powering.
4. Every external connector (USB-C, expansion, battery) gets ESD protection.
5. After every change, run and fix until clean:
   ```bash
   kicad-cli sch erc hardware/<board>/<board>.kicad_sch
   kicad-cli pcb drc hardware/<board>/<board>.kicad_pcb
   ```
   then a kicad-happy schematic/PCB review. Fix all critical/high findings or record why
   they are accepted in `docs/decisions.md`.
6. Keep `firmware/devices/<name>/pins.h` and the schematic in sync. A pin change updates both in
   the same commit.
7. Never change board outline, connector positions, or mounting holes without asking;
   the enclosure depends on them. Export a fresh STEP after any mechanical change.

### Before ordering
- [ ] ERC and DRC clean.
- [ ] kicad-happy fab release gate passes (or warnings documented).
- [ ] Manufacturer's design rules applied (JLCPCB 2- or 4-layer standard capabilities).
- [ ] BOM has a manufacturer part number for every placed part; JLCPCB part numbers
      filled in for assembled parts.
- [ ] STEP export test-fit in the enclosure model.
- [ ] User has reviewed the critical-section layout list above.
- Order **5 boards** per revision; treat the first build of each revision as a learning run.

### Bring-up order (both revisions)
1. Inspect under magnification; check for shorts between rails and ground.
2. Power from a current-limited bench supply (start ~100 mA limit). Verify 3.3V.
3. Flash a blink test; then add one driver at a time from Phase 1.
4. Measure sleep current before declaring the board good. Log it in `docs/power-log.md`.
