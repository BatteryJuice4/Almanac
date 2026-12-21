# CLAUDE.md — Almanac

A DIY handheld PDA in the spirit of the Palm IIIxe, built on the Raspberry Pi RP2350.
**Almanac** is a placeholder product name (it replaced "Pico PDA", 2026-11-22; see
`docs/licensing.md`). Users see "Almanac"; the repo folder and some identifiers still say Pico.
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
| Buttons | Rev 0: 9 buttons via TCA8418 (I2C). Rev 1: direct RP2350B GPIO, diode-ORed to one wake pin | Any button wakes the MCU |
| RTC | **Micro Crystal RV-3032-C7** (temperature-compensated, built-in crystal) | ±1.5 ppm at 0–50 °C (< 4 s/month), 160 nA. Alarms wake MCU; 1 Hz CLKOUT drives LCD EXTCOMIN; backup switchover + trickle charger for the **Seiko CPH3225A** supercap (MS621R cell as the replacement). Still sync time over Wi-Fi/USB when available |
| Power | BL-5C-style Li-ion, **BQ25185** power-path charger (runs from USB while charging), TPS63802 buck-boost | Fallback charger: TP4056 + P-MOSFET + Schottky load sharing |
| Battery % | Gated 1M/1M divider into an RP2350 ADC pin | No fuel-gauge chip; divider is switched off while asleep |
| Storage | microSD (SPI), power-gated | |
| IR | 38 kHz receiver (gated) + 940 nm LED via MOSFET | Driven by PIO. Remote control |
| IrDA | **Vishay TFDU4101** SIR transceiver, 115.2 kbit/s (2026-11-26) | Beaming between Almanacs; PIO encode/decode; shut down (< 1 µA) while off; SD needs a pull-up |
| Alerts | Piezo buzzer + coin vibration motor | `os/sounds.c`, Settings ▸ Sounds (2026-12-12) |
| Sound (Rev 1) | **TI TLV320DAC3100** codec + small 8 Ω speaker + 3.5 mm headphone jack (user, 2026-12-16; ~$3.50–4.50 together) | I2S from PIO, jack detection; Rev 1 pins chosen with its schematic. Bluetooth headphones (A2DP) on every board with the RM2. `docs/audio-out.md` |
| USB | USB-C, device mode only | Charging, mass-storage sync, firmware |
| Expansion | Dedicated connector: I2C, SPI, UART, GPIO, INT, switched 3V3, VBAT, GND | Each module has a 24AA02 ID EEPROM |
| NFC | **ST ST25R3916B** (SPI) + antenna, internal (2026-11-24) | Reader/writer, tag emulation (NFC-A/F), beaming. Wake-up mode (low-power card detection) can wake the MCU: "Wake on NFC tap" in Settings, off by default. Our own driver from the datasheet |
| Wireless charging | Qi receiver with 5 V out (e.g. TI BQ51013B, Renesas P9222), internal (2026-11-24) | Feeds the BQ25185 input, ORed with USB VBUS; a status pin tells the firmware. Coil and NFC antenna share the back: needs care (NFC detuning near the coil) |

Full parts list and cost estimate: `docs/Almanac_Parts_List.xlsx` (rebuilt 2026-11-26).

### Cost target
- **Base device under $100 per unit** at a batch of 10. **Estimate 2026-11-26: ≈ $146**
  (Rev 0, with NFC, Qi and IrDA; `docs/Almanac_Parts_List.xlsx`): the 4.4" Sharp panel
  ($66 with its boost) and the Pico Plus 2 W module ($20) are 59 % of it. Savings ideas are
  in the workbook (Rev 1's bare chip, a cheaper display source, NFC / Qi / IrDA as build
  options, bigger batches); none chosen yet.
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
  `.jsonl` (text messages, `docs/cellular.md`).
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
The firmware's USB serial console accepts `help`, `status`, `check` (the port check), `sleep <ms>`, `tap`, `key`,
`app <name>`, `reboot`, `bootsel`.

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

## 7. Roadmap (do it in this order)

Each phase lists what "done" means. Check boxes as they are completed.

### Current focus (agreed with the user 2026-11-22) — start here after a restart
Phases 0–8 are done in the simulator as far as they can go without the parts (their
hardware checks wait for the parts). Phase 4c (OS gaps) and Phase 4d (six new apps) are
done in the simulator. **Next, in this order (user, 2026-11-22, updated 2026-11-24):**
1. ~~Planned item 1 below:~~ the Pico Plus 2 W / Rev 1 build with PSRAM. **Done
   2026-11-24** (untested on hardware), then the app heap moved to PSRAM too.
2. **Phase 11: desktop companion app** (now). Record IDs and change times done
   2026-11-24; the Qt 6 app's first version (view and edit a card or folder) done
   2026-11-24 on Linux; two-way sync, backup/restore, installing apps and firmware
   done 2026-11-24; Bluetooth LE sync (PDA Link) done 2026-11-24 (tested against the
   simulator); import/export done 2026-11-24; Windows/macOS builds on CI done
   2026-12-01. Left: a sync test on all three systems by a person (Phase 11's "done when").
3. **Planned item 2 below:** Date Book and Address read records from the card. **Done
   2026-11-24** in the simulator (untested on hardware).
4. **Mail app (user, 2026-12-05), before more module work:** IMAP/SMTP over TLS on the
   device, several accounts, plain text, read/write/reply/forward, background checking,
   one `.eml` file per message on the card; Desktop/phone sync of the same folders later.
   Design and build order in `docs/mail.md` (`docs/decisions.md` 2026-12-05).
   **Done in the simulator 2026-12-05** (steps 1–5): `os/mime.c`, `os/mail_store.c`,
   `hal_net_*` (sim: OpenSSL, or the fake server `sim/mail_fake.c`), `os/mail.c` +
   `os/mail_acct.c`, the app `apps/mail`; `tests/unit/test_{mime,mail_store,mail}.c`,
   `tests/ui/mail.txt`. Step 6 written 2026-12-05 (untested on hardware): `port/rp2350/radio_net.c`
   (lwIP raw TCP + mbedTLS 3.6, STARTTLS, a net task on core 1, PSRAM buffers),
   `port/rp2350/net_tls.c` + Mozilla's roots `assets/gen/ca_roots.c` (`tools/mkcaroots.py`),
   checked on the PC by `tests/unit/test_tls.c`. Step 7 (checking while off) waits for
   Phase 2.
5. **Terminal app (user, 2026-12-05), before the camera module:** Local command line,
   Serial (Maker module), Telnet, SSH; width switchable (40/60/80 columns). Design and
   build order in `docs/terminal.md`. **Step 1 done in the simulator 2026-12-05:**
   `os/vt.c` (VT100/xterm emulator, `tests/unit/test_vt.c`), the `term` font,
   `apps/terminal` (Local: `term_shell.c`, card only; Serial: the Maker module 0x0009),
   `sim/serial_fake.c`, `tests/ui/terminal.txt`; text and background colours.
   **Step 2, Telnet, done in the simulator 2026-12-05:** `os/telnet.c`
   (`tests/unit/test_telnet.c`), the Hosts list and editor (`term_hosts.c`, hosts in
   `/flash/term.json`), `term_net.c`, the fake BBS `sim/telnet_fake.c` (`bbs.test`),
   `tests/ui/telnet.txt`. **Step 3, SSH, done in the simulator 2026-12-05:** libssh2
   1.11.1 (submodule `third_party/libssh2`, BSD-3, user's choice; mbedTLS back end, our
   port `firmware/ssh/`), `term_ssh.c` (questions asked in the terminal, host keys in
   `/flash/ssh/known_hosts`), SSH keys (`term_keys.c`: made on the device or imported from
   the card), `tests/ui/sshkeys.txt` and `tests/ssh/sshd_test.sh` (a local sshd; ctest
   `ssh.sshd`). No Ed25519. The mbedTLS pool is 320 KB and mutex-locked (shared with
   Mail). SSH keepalives (60 s) added 2026-12-05. Untested on hardware. Also 2026-12-05:
   Reader reads EPUB and HTML books (`docs/reader.md`). Then the camera module (item 6).
6. **Expansion modules (user, 2026-12-01), in the order of `docs/modules.md`:**
   ~~environment sensors~~ (**done 2026-12-01** in the simulator: the Air app), then
   **now: the camera module + QR codes** (decisions taken 2026-12-05, `docs/decisions.md`;
   QR spec `docs/qr.md`; link `docs/camera.md`; app installs by QR later). **Done in the
   simulator 2026-12-05:** the link and session (`os/cam_proto.c`, `os/camera.c`), the
   fake module `sim/camera_fake.c` (test pictures and scripted codes), `os/qr.c` (kinds,
   `WIFI:`/`MECARD:`/`ALMANAC:` parsers, parts; the module decodes, so no decoder on the
   PDA), the confirmations and actions `os/qr_act.c` (Wi-Fi, contact, event, to-do,
   memo, expense, installed apps through `pda.h` revision 5 `pda_qr_body`/`pda_qr_field`
   and the manifest's `"qr"`), the **Camera** app (`apps/camera`, photos as JPEG in
   `PDA/photos/`) and the **Photos** viewer (`apps/photos`, TJpgDec in
   `third_party/tjpgd`, `os/jpeg.c`); tests `tests/unit/test_{qr,cam_proto,jpeg}.c`,
   `tests/ui/{camera,photos}.txt`. Untested on hardware; the module's firmware was
   written 2026-12-08 (below). The Rust SDK has revision 5 too (`pda::qr_body`/`qr_field`, 2026-12-06).
   The EEPROM flag "power only while its app runs" (bit 4, `EXP_FLAG_APP_POWER`,
   `exp_app_starting/stopped`; the camera has it) and Wi-Fi remembering up to 8 networks
   (`os/net.c`, `/flash/wifi.json`, Wi-Fi ▸ Remembered Networks..., `tests/ui/wifinets.txt`,
   `tests/unit/test_net.c`) done 2026-12-06. **GPS done in the simulator 2026-12-06**
   (u-blox MAX-M10S, NMEA, no module MCU; `docs/gps.md`, `docs/decisions.md`): `os/nmea.c`,
   GPX tracks in `PDA/tracks/` (`os/gpx.c`, new `hal_fs_truncate`), the service `os/gps.c`
   (records in the background, `exp_keep_on`, survives a restart; turning off while
   recording **dozes**, `hal_power_doze`), the **GPS** app (`apps/gps`), `pda.h` revision 6
   `pda_location()` / Lua `pda.location()` (example `sdk/examples/where.pda`), the fake
   module `sim/gps_fake.c`; tests `tests/unit/test_{nmea,gpx}.c`, `tests/ui/gps.txt`.
   The Rust SDK has revision 6 too (`pda::location`, its `tests/where.pda`). Untested on
   hardware. **Keyboard sled done in the simulator 2026-12-06** (WCH CH32V003, USB HID
   boot reports over the UART into `os/hidkey.c`, a 39-key thumb QWERTY, no app;
   `docs/keyboard.md`): the link `os/kbd_proto.c`, the service `os/kbd.c` (SLEEP before
   turning off; the next key wakes the PDA through the module INT and is not typed; a lost
   release is let go after 800 ms, `hidkey_report_resent`), the sled's firmware
   `modules/keyboard/` (its logic in `src/`, shared with the fake `sim/kbd_fake.c`; the chip
   code `ch32v003/` compiles: xPack riscv-none-elf-gcc 15.2.0 in `../toolchains/`, ch32fun in
   `../ch32fun`, 4.1 KB of 16 KB flash; `modules/keyboard/README.md`); tests
   `tests/unit/test_kbd.c`, `tests/ui/kbdsled.txt`. Untested on hardware. **Audio module +
   Voice Memo done in the simulator 2026-12-06** (user: both the audio module (product
   0x0006, XIAO ESP32S3 + I2S mic + MAX98357A) and the camera module's mic; WAV IMA ADPCM
   16 kHz in `PDA/voice/`; memos link recordings; `docs/audio.md`): `os/adpcm.c`,
   `os/wav.c` (new `HAL_FS_UPDATE` open mode), the link `os/aud_proto.c` (camera frames,
   types 0x10-0x1F/0x90-0x9F), the service `os/audio.c`, the app `apps/voice` (memo links
   `voice_link.c`; Memo Pad's Record/Play Voice Note), the module's logic
   `modules/audio/src/audmod.c` shared with `sim/audio_fake.c`, its ESP-IDF firmware
   `modules/audio/esp32s3/` (compiles with ESP-IDF 5.5.6, 2026-12-08); tests
   `tests/unit/test_audio.c`, `tests/ui/voice.txt`. Untested on hardware. **Maker module
   + the module API for apps done in the simulator 2026-12-06** (user: the API for any
   module, I2C chips with no MCU, Meter as a Lua package; `docs/maker.md`): `pda.h`
   revision 7 (`pda_module_info/data/uart_*/i2c`, `PDA_EVT_MODULE`, `PDA_E_BUSY`; Lua
   `pda.module()`, `pda.i2c()`, `pda.uart_*`, the `module(what)` callback; UART refused for
   Meshtastic/GPS/keyboard, I2C refuses the PDA's own addresses, the first call powers a
   bit-4 module for the app: `exp_app_hold`), the module-specific ID data
   (`exp_id_set_data`, `tools/mkmodid.py --maker`), ADS1115 at 0x49 + TCA9534 at 0x20
   (`sim/maker_fake.c`, script `maker volts|pin`), **Meter** (`sdk/examples/meter.pda`,
   its driver `maker.lua`: Volts, Chart + CSV log, Pins), the guide's "Expansion modules"
   chapter, script `filehas`; tests `tests/unit/test_module.c`, `tests/ui/meter.txt`.
   The Rust SDK has revision 7 too (`pda::module`, its `tests/modtest.pda`). Untested on
   hardware. **Thermal camera done in the simulator 2026-12-06** (user: MLX90640 55°, an
   RP2350 on the module; product 0x0007; `docs/thermal.md`): the link `os/therm_proto.c`
   (two parts a frame, each ACKed), the session `os/thermal.c`, the module's logic
   `modules/thermal/src/` shared with `sim/thermal_fake.c`, its firmware
   `modules/thermal/rp2350/` (XIAO RP2350 + Melexis's library `third_party/mlx90640-library`,
   Apache-2.0, module only; compiles: 50.6 KB), the **Thermal** app (`apps/thermal`: PNG +
   CSV in `PDA/thermal/`, new `os/png_write.c`); tests `tests/unit/test_thermal.c`,
   `tests/ui/thermal.txt`. Untested on hardware. **Fingerprint reader + device lock done
   in the simulator 2026-12-06** (user: R503-type reader that matches prints itself, no
   MCU on the module; also a lock at power-on; product 0x0008; `docs/fingerprint.md`): the
   protocol `os/fp_proto.c`, the service `os/fprint.c`, the lock screen `os/lock.c`
   (Security ▸ Lock: At power-on; Fingerprints page), a finger answers any password
   question (`priv_unlock`, `ui_prompt_secret_hook`); **the password always works**; only
   the reader the fingers were added to is trusted (a secret in its notepad, `fp.pair`,
   2026-12-12); fake `sim/fprint_fake.c`; tests `tests/unit/test_fprint.c`, `tests/ui/fingerprint.txt`.
   Untested on hardware. **Cellular module + Messages done in the simulator 2026-12-07**
   (SMS only, a SIMCom A7670 Cat-1 modem driven by AT commands, no module MCU; product
   0x000A; choices confirmed by the user 2026-12-07, `docs/decisions.md`; `docs/cellular.md`):
   `os/sms_pdu.c` (3GPP SMS coding), the service `os/cell.c` (texts kept on the SIM until
   saved to `PDA/sms/messages.jsonl`, long texts joined, the modem left on while the PDA
   is off when Cellular is on: `exp_keep_on_from_boot`; buffers in `hal_cell_area()`),
   the app `apps/messages` (names and New's recipients from Address Book), the fake modem `sim/cell_fake.c`; tests
   `tests/unit/test_{sms,cell}.c`, `tests/ui/messages.txt`. Untested on hardware. All the
   modules in `docs/modules.md` are now done in the simulator. **The camera module's own
   firmware written and compiled 2026-12-08** (`modules/camera/`, README there): its link
   logic `modules/camera/src/cammod.c` (shared with `sim/camera_fake.c`, tested by
   `tests/unit/test_cammod.c`), the ESP-IDF 5.5.6 project `modules/camera/esp32s3/`
   (esp32-camera 2.2.0, quirc as the submodule `third_party/quirc`, the PDM microphone
   answering the audio link). The audio module's firmware compiles too. ESP-IDF lives on
   the laptop's main disk (`~/esp`, ESP32-S3 tools only). Untested on hardware.
7. **Weather app** (user, 2026-12-01; choices 2026-12-07, `docs/decisions.md`;
   `docs/weather.md`). **Done in the simulator 2026-12-08:** MET Norway or the US NWS (no
   key; asked on first run, a setting in Weather ▸ Preferences and Settings ▸ App Settings),
   OpenWeatherMap / Pirate Weather with the user's own key; the home city, another default
   city, or the GPS module's position. `os/http.c` (HTTPS GET), `os/wx.c` (parsers),
   `os/wx_city.c`, `os/weather.c` (service, MET Norway's caching rules, the last forecast in
   `PDA/.cache/weather.json`), `apps/weather`, `sim/weather_fake.c`; tests
   `tests/unit/test_{http,wx}.c`, `tests/ui/weather.txt`. Untested on hardware. The
   sensor module's app is Air. **Alerts, hours and indoor readings added 2026-12-08**
   (user): the NWS's and MET Norway's alerts (MetAlerts, Norway only) and Pirate
   Weather's, on the status line with their text; a day's hours (tap a day); the
   Environment Sensor module's temperature and humidity (`env_open_basic`, CO2 sensor off).
8. **More UI elements for app makers (user, 2026-12-08),** in four tiers, each one
   added-only `pda.h` revision. **Tier 1 done in the simulator 2026-12-08 (revision 8):**
   control styles through one call, `pda_ctl_set_style` (button default/square/small/
   icon, segmented push buttons, radio and switch check boxes, arrow repeat buttons,
   boxed fields, check lists and two-column lists, wrapped/heading/reversed labels,
   vertical/ticked/valued sliders, segmented and **chomp** progress bars), password and
   number fields, and dialogs `pda_prompt`, `pda_choose`, `pda_progress_*`, `pda_status`;
   Lua `style = "..."` and `pda.style/checked/prompt/choose/progress_*/status`; example
   `sdk/examples/styles.pda`, `tests/ui/styles.txt`; `docs/decisions.md` 2026-12-08.
   Rust SDK and Studio's form designer for Tier 1 done 2026-12-08 (their repos).
   **Tier 2 done in the simulator 2026-12-08 (revision 9):** charts (line/bar/dots/
   spark, `pda_ctl_set_data`), month calendars with marked days, keypads (digits/phone/
   hex, typing into the focused field), 24 original system icons (`assets/icons/`,
   `tools/iconconv.py`), label badge/divider/group box/seven-segment digits, search
   fields, detail lists; `ui/form_more.c`, `sdk/examples/widgets.pda`,
   `tests/ui/widgets.txt`. The Rust SDK (`tests/widgets.pda`, the same pictures) and
   Studio's designer have revision 9 too (2026-12-08).
   **Tier 3 done in the simulator 2026-12-08 (revision 10):** ink pads (`PDA_CTL_SKETCH`,
   `pda_ctl_get_bitmap`, `pda_bitmap_save_png`), hold buttons, gauges, page dots, star
   ratings, icon grids, outlines, combo fields, toolbars, colour/pattern swatches;
   `sdk/examples/toolkit.pda`, `tests/ui/toolkit.txt`. The Rust SDK (`tests/toolkit.pda`,
   the same pictures) and Studio's designer have revision 10 too (2026-12-08).
   **Tier 4 done in the simulator 2026-12-08 (revision 11):** the scroll pane
   (`PDA_CTL_PANE`, `pda_ctl_set_pane`, Lua `pane = id`; widgets keep screen rectangles
   that move as it scrolls, clipped to its view), `sdk/examples/longpage.pda`,
   `tests/ui/longpage.txt`. The Rust SDK (`tests/longpage.pda`, the same pictures) and
   Studio's designer (panes scrolled with the mouse wheel) have revision 11 too
   (2026-12-08). All four tiers are done. **Revision 12 (user, 2026-12-08): 256 controls
   at once** (32 before; every tab and pane counts), their tables in PSRAM
   (`hal_ctl_area()`, static SRAM -4.6 KB). **Tier 5 done in the simulator 2026-12-08
   (revision 13, user's choice of the items left over):** list icons, button popups,
   suggesting fields, text views, inline/wheel/page steppers, meters, busy bars, heart and
   dot ratings, segmented and bottom tabs, arrow scroll bars, middle-cut labels, and
   `pda_prompt_number`; `sdk/examples/extras.pda`, `tests/ui/extras.txt`. The Rust SDK
   (`tests/extras.pda`, the same pictures) and Studio's designer have revision 13 too.
9. **Next (user, 2026-12-08; `docs/decisions.md`), in this order:** UI: clipboard,
   selection and undo in fields (Edit menus, command stroke, Ctrl+letter), row menus (tap
   and hold), drag to reorder, larger text, a notification list; then **Files** (built
   in); then card apps in the new repo `../Almanac-Apps`: Today and Power Log first, then
   Password Keeper, Journal, Flashcards, Sky, **Cards** (Solitaire and Spider Solitaire,
   more card games later; it replaces the "patience game") and an original number puzzle. New `pda.h` revisions: a
   read-only summary API for card apps and an OS crypto API (PBKDF2, AES-256-GCM).
   **Added by the user 2026-12-08, after the notification list and before Files:** apps'
   settings pages in Settings ▸ App Settings (card apps describe theirs in the manifest; a copy in
   the app if it wants; plan in `docs/decisions.md`).
   **Editing done in the simulator 2026-12-08 (revision 14):** selection, clipboard and
   one-step undo in every field, the OS's Edit menu, the command stroke and Ctrl+letter
   running menu shortcuts (`ui/edit.c`, `pda_clipboard_set/get`, Lua `pda.clipboard`;
   `tests/ui/editing.txt`). **Row menus done in the simulator 2026-12-08 (revision 15):**
   hold a list or table row for its menu (`UI_F_HOLD`, `EVT_ROW_HOLD`, `ui_row_menu`;
   `pda_ctl_set_row_menu`, `PDA_EVT_ROW_MENU`, Lua `row_menu`); Beam and Delete on Memo
   Pad, To Do and Address rows; `sdk/examples/rows.pda`, `tests/ui/rowmenu.txt`. The Rust
   SDK (revisions 14 and 15, `tests/{cliptest,rows}.pda`) and Studio's designer (row
   menus) have them too. **Dragging rows done in the simulator 2026-12-08 (revision 16):**
   a grip on `"reorder"` lists carries a row (`UI_S_LIST_REORDER`, `EVT_ROW_MOVED`,
   `PDA_EVT_ROW_MOVED`, Lua `row_moved`); `tests/ui/reorder.txt`; the Rust SDK and Studio
   have it too. **Large text done in the simulator 2026-12-08 (revision 17):** Settings ▸
   Large text, the large font for multi-line fields, text lists, Memo/To Do/Address lists
   and Reader (`ui_font_body()`, `pda_body_font`); `tests/ui/largetext.txt`. **The
   notification list done in the simulator 2026-12-08 (revision 18):** missed alarms,
   texts, mail, mesh messages, weather alerts and card apps' (`pda_notify`), a bell on the
   silkscreen, the list `apps/notify`, kept in `/flash/notify.json` (`os/notify.c`);
   `tests/ui/notify.txt`. Then (user, 2026-12-08): clearing on opening as a system-wide
   choice and per app (`/flash/notifyset.json`, `tests/ui/notifyset.txt`), and weather
   alerts in the background while on, off by default (`os/wxwatch.c`,
   `tests/ui/wxwatch.txt`); the settings store holds 64 keys now. Then waking from off
   for background work (Phase 2 below, 2026-12-08). **Apps' settings pages done in the
   simulator 2026-12-08 (revision 19):** Settings ▸ App Settings lists built-in pages
   (`os_app_t.settings`: Mail, Weather) and card apps' pages from the manifest's
   `"settings"` (`os/appset.c`; `pda_setting_*`, `pda_settings_open`, Lua `pda.setting`,
   `pda.set_setting`, `pda.settings_page`); `sdk/examples/greeter.pda`,
   `tests/ui/appsettings.txt`. The Rust SDK (`pda::settings`, its `tests/settest.pda`)
   and Studio (Check Package reads the page with the device's parser; 4 KB manifests)
   have revision 19 too. **Files done in the simulator 2026-12-08** (`apps/files`: the
   card's folders, open in the app that keeps a file (`os_app_t.open_file`: Memo Pad,
   Reader, Photos) or as text, New Folder, Rename, Copy/Cut/Paste, Delete, Info, sort,
   hidden files; `tests/ui/files.txt`). **Summaries for card apps done in the simulator
   2026-12-08 (revision 20):** `pda_agenda`, `pda_todos`, `pda_unread`, `pda_forecast`,
   `pda_power_history`, `pda_power_source`, `pda_home_place` (`os/pda_summary.c`; Lua
   `pda.agenda` ...), the power history `os/powerlog.c` (`/flash/powerlog.bin`);
   `tests/ui/summary.txt`, `tests/unit/test_powerlog.c`. **Today and Power Log done
   2026-12-09** in the new local repo `../Almanac-Apps` (Lua; `os` submodule; its
   `tests/run.sh` reuses `$PDA_SIM_BUILD`; on GitHub since 2026-12-09). **Cryptography
   done in the simulator 2026-12-09 (revision 21):** PBKDF2, AES-256-GCM, random bytes,
   SHA-256/HMAC (`os/crypto.c`, our own code; `pda_pbkdf2_sha256`, `pda_aes_gcm_*`, Lua
   `pda.pbkdf2/encrypt/decrypt`); `tests/unit/test_crypto.c`, `tests/ui/crypto.txt`.
   **Password Keeper done 2026-12-09** as **Passwords** in `../Almanac-Apps` (Lua; vault
   format in its `main.lua`, `tools/vault.py` opens it on a PC); writing it found that
   `pda.clear_controls()` dropped the app's menus (fixed, `tests/ui/clearmenu.txt`).
   **Journal, Flashcards and Sky done 2026-12-09** there too (Journal: Markdown pages
   by date; Flashcards: Leitner boxes, Anki's plain-text decks; Sky: sun and moon from
   the Almanac's formulas, checked against NOAA's and 2026's eclipses; later also against
   PyEphem). **Cards and Tens done 2026-12-09** there too (Cards: Solitaire and Spider,
   numbered deals, undo, kept games, a game module per card game; Tens: our own number
   puzzle, paths of digits adding up to ten). Item 9 is done.
   **Item 10's first UI set, as three revisions (2026-12-09):** revision 22 done in the
   simulator: styled text views (`PDA_CTL_TEXTVIEW`, light Markdown with links,
   `ui/rich.c`), `pda_ctl_find` (views and fields) and the OS find bar `pda_find_bar`;
   `sdk/examples/help.pda`, `tests/ui/textview.txt`. Revision 23 done in the simulator:
   QR codes (`PDA_CTL_QR`, our own encoder `os/qrenc.c`, read back by quirc in
   `tests/unit/test_qrenc.c`) and the symbol picker (`pda_pick_symbol`, Edit ▸
   Symbols...); `sdk/examples/qrcode.pda`, `tests/ui/qrcode.txt`. Revision 24 done in the
   simulator: picture views (`PDA_CTL_PICTURE`, Lua `pda.picture`, zoom buttons and
   dragging, `pkg:` names for an app's own art), our own PNG reader `os/png.c`
   (`tests/unit/test_png.c`, vectors by `tools/mkpngvec.py`) and `PDA_E_FORMAT`;
   `sdk/examples/pictures.pda`, `tests/ui/pictures.txt`. The Rust SDK (`tests/{help,
   qrcode,pictures}.pda`, the same pictures) and Studio's designer (text views, QR codes,
   pictures) have revisions 22-24 too (2026-12-09). **Revision 25 done in the simulator
   2026-12-09:** sortable table columns (`pda_ctl_set_heads`, `PDA_EVT_SORT`), several rows
   chosen (`PDA_STYLE_LIST_MULTI`, row -1 in `pda_ctl_set/get_checked`), tree views
   (outline + icons), path bars (`PDA_STYLE_TABS_PATH`) and field hints
   (`pda_ctl_set_hint`); `sdk/examples/browse.pda`, `tests/ui/browse.txt`. The Rust SDK
   (`tests/browse.pda`, the same pictures) and Studio's designer have it too.
   **Revision 26 done in the simulator 2026-12-09:** duration selectors and the duration
   picker (`PDA_CTL_DURATION`, `pda_prompt_duration`, `ui_pick_duration`), countdowns and
   stopwatches (`PDA_CTL_COUNTDOWN`, `pda_ctl_set_running`; kept by the clock, redrawn
   each second through the app's timeout) and week strips (`PDA_STYLE_MONTH_WEEK`);
   `sdk/examples/timers.pda`, `tests/ui/timers.txt`. The Rust SDK (`tests/timers.pda`,
   the same pictures) and Studio's designer have it too.
   **Revision 27 done in the simulator 2026-12-09:** two-sided screens (`PDA_CTL_SPLIT`,
   `pda_ctl_set_side`/`get_side`): side by side from 320 pixels, else one side at a time
   with a Back bar; `sdk/examples/birds.pda`, `tests/ui/{birds,birdswide}.txt`. The Rust
   SDK (`tests/birds.pda`, the same pictures on both panels) and Studio's designer have
   it too. **Revision 28 done in the simulator 2026-12-09:** keyboard focus (Tab and
   Shift+Tab move a dotted ring through the controls, Enter/Space works them, arrows
   choose; `pda_ctl_get_focus`, Lua `pda.get_focus`); `sdk/examples/order.pda`,
   `tests/ui/order.txt`. The Rust SDK (`ctl::focused`, `tests/order.pda`, the same
   pictures) and Studio's designer (Show Tab Order, Earlier/Later in Tab Order) have it
   too. **Multi-step undo done in the simulator 2026-12-09:** a history of changes per
   field in PSRAM, Edit ▸ Redo (/Z), Ctrl+Z / Ctrl+Shift+Z; no `pda.h` change
   (`tests/ui/undo.txt`). Item 10's UI set is done. **App options in the launcher done
   in the simulator 2026-12-09** (user): hold an icon for Info, Category..., Settings...,
   Delete... (card apps) and a Stop item only while the app's background work runs
   (`os_app_t.bg_label/bg_stop`: GPS, Mail, Messages, Weather); `tests/ui/launcherhold.txt`.
   **Macros done in the simulator 2026-12-09** (user; format agreed the same day,
   `docs/decisions.md`): records the user's taps and typing and replays them, steps kept
   by meaning (app, control, row, menu, text; raw strokes only as a fallback) in plain
   text files in `PDA/macros/` (`os/macro_fmt.c`, the service `os/macro.c` hooked into
   `os_sys_handle`, the app `apps/macros`, a Stop mark on the silkscreen while recording);
   `tests/unit/test_macro.c`, `tests/ui/macros.txt`. **Beaming card apps** from the
   launcher's hold menu (Beam...) done in the simulator 2026-12-09 (user's choices: beam
   kind `app` with a plain file list, beams up to 256 KB in PSRAM, replace after asking
   with both versions; `os/beam_app.c`, `docs/beam.md`, `tests/ui/beamapp.txt`).
   **The network API for card apps done in the simulator 2026-12-09 (revision 29;**
   user's choices: start + event, a TLS connections API for Gemini with trust on first
   use, `"net": true` plus asking once, http:// allowed): `os/appnet.c`, `os/http.c`'s
   `http_request`, `os/cookie.c`, `os/gzip.c`, `hal_net_cert`; Lua `pda.fetch`/`connect`;
   `sdk/examples/fetch.pda`, `docs/network.md`, `sim/web_fake.c`, `tests/ui/network.txt`.
   **Revision 30 (user, 2026-12-09):** `pda_save_document` saves a copy for another app,
   so far a book for Reader in `PDA/books/` (Lua `pda.save_document`; Fetch's Save for
   Reader; `tests/ui/savedoc.txt`, `tests/unit/test_doc.c`). The simulator's `web serve`
   gives apps' tests their own pages. **Browser done 2026-12-09** in `../Almanac-Apps`
   (Rust, its first native app; the Rust SDK as its submodule `rust/`): web pages as text
   by our own HTML converter, Gemini, bookmarks, history, Find, Save for Reader, parts for
   long pages, characters no font draws mapped to ASCII (stage 1e). Untested on hardware.
   **New card apps are written in Rust** (user, 2026-12-09; the Lua apps stay Lua), code
   they share in crates in `../Almanac-Apps/crates/` (`webtext`: HTML, Gemtext, feeds).
   **Feeds done 2026-12-09** there (RSS and Atom as text, a site's feed found from its
   page, new items, Save for Reader, a settings page). Untested on hardware.
   **Revision 31 done in the simulator 2026-12-09** (user's choice: a card app plus a new
   API): the built-in apps' records for card apps, listed, read, replaced or added, and
   deleted by UID with a checksum each (`pda_records`, `pda_record_get/put/delete`;
   `os/pda_records.c`, manifest `"records": true` plus asking once, `/flash/recperm.txt`;
   Lua `pda.records` ...; `tests/ui/records.txt`). The Rust SDK (`pda::records`) and
   Studio (App Details' Records box, Check Package) have it too. Card apps' requests take
   methods of up to 15 letters (PROPFIND). The simulator's fake CalDAV/CardDAV server
   `dav.test` (`sim/dav_fake.c`, script `dav ...`). **DAV Sync done 2026-12-09** in
   `../Almanac-Apps` (Rust, `crates/dav`): Date Book, To Do and Address with a CalDAV and
   CardDAV server, both copies kept on a conflict. Untested on hardware.
   **Revision 32 done in the simulator 2026-12-09** (user's choice: shared folders): card
   apps list, size and read in parts the card's maps (`PDA/maps/`) and GPS tracks
   (`PDA/tracks/`, manifest `"tracks": true` plus asking once, `/flash/trackperm.txt`)
   and their own files (`pda_doc_list/size/read`, `pda_file_read_at`; `os/pda_docread.c`;
   Lua `pda.documents` ...; `tests/ui/docread.txt`); the launcher's Info lists three or
   more permissions behind Change.... The Rust SDK (`fs::documents`, `read_document`,
   `read_at`) and Studio (App Details' Tracks box) have it too. **Maps done 2026-12-10**
   in `../Almanac-Apps` (Rust, `crates/omap`; user's choices: vector maps made on a PC by
   its `tools/mkmap.py` from OpenStreetMap `.osm`/`.osm.pbf`, drawn by the device; GPS
   position, tracks, places and search, measuring). Writing it found that a dialog's
   typing reached the app as news of its own control 1 and could crash the OS (fixed,
   `tests/ui/promptid.txt`). Untested on hardware.
   **Dictionary done 2026-12-10** there too (Rust, `crates/dict`: a WordNet made into our
   own file on a PC by its `tools/mkdict.py` from WN-LMF XML, such as Open English
   WordNet; read in parts from the app's own folder with `pda_file_read_at`). Untested on
   hardware.
   **Habits done 2026-12-10** there too (Rust, `crates/habitbook`: habits due on days of
   the week, ticked off by day on a week strip, streaks that rest days don't break, a
   month's details; plain-text files in its own folder). Untested on hardware.
   **Sheets done 2026-12-10** there too (Rust, `crates/sheetcalc`: CSV files as
   spreadsheets in its own folder, formulas worked out when shown and saved as typed,
   rows and columns inserted, deleted and sorted with the formulas following). Untested
   on hardware.
   **Recipes done 2026-12-10** there too (Rust, `crates/recipebook`: Markdown recipes in
   its own folder, quantities scaled by servings, a shopping list added to To Do through
   the records API). Untested on hardware.
   **Chess, Mines and Mancala done 2026-12-10** there too (Rust; `crates/chessrules`: every
   rule, notation, an alpha-beta engine checked by the published perft counts;
   `crates/minefield`: numbered deals, a safe first tap; `crates/sowing`: the six-pit game
   and an engine). Their speed on the device is unknown. Untested on hardware.
   **Clock timers done in the simulator 2026-12-10:** Timers (8 named countdowns), Watch
   (stopwatch, laps) and Focus (work/break) views in the Clock, switched from its title
   row; a third alarm slot `ALARM_TIMER` (OK only, no Snooze), `/flash/timers.json`
   (`apps/clock/clock_timer.c`, `clock_views.c`; `tests/unit/test_clock_timer.c`,
   `tests/ui/{clocktimers,clockwatch}.txt`; `docs/decisions.md`). Untested on hardware.
   **Calculator modes done in the simulator 2026-12-10:** Sci (expressions with
   functions, degrees by default), RPN (four-level stack) and Prog (8-64 bits, four bases,
   bit operations) beside Basic, switched from the title row (`apps/calc/calc_modes.c`;
   `tests/unit/test_calc.c`, `tests/ui/calcmodes.txt`; `docs/decisions.md`). Untested on
   hardware. **Terminal's fish-like local shell done in the simulator 2026-12-10:**
   suggestions, Tab lists and colours as you type (faint text in `os/vt.c`), and a
   fish-like language (`apps/terminal/term_lang.c`: lists, `(command)`, if/while/for,
   functions, pipes, `> FILE`, scripts in `PDA/scripts/`; `tests/unit/test_tshell.c`,
   `tests/ui/termfish.txt`; `docs/terminal.md`). Untested on hardware. Item 10's built-ins
   are done; left of item 10: "Someday" only.
10. **After item 9 (user, 2026-12-08; `docs/decisions.md`), in this order:**
   - **UI elements** (each set an added-only `pda.h` revision): styled text view (links),
     find bar, zoomable image view, QR code display (our own encoder), symbol picker;
     sortable table columns, multi-select with batch actions, tree view, path bar, field
     hints; duration picker and countdown, week strip, two-pane layout, keyboard focus
     (Tab/arrows), multi-step undo.
   - ~~**Network API for card apps**~~ (done 2026-12-09, `pda.h` revision 29): HTTPS
     GET/POST, headers, redirects, size limit, gzip (`os/inflate.c`), per-app cookies,
     `"net": true` in the manifest; connections for Gemini.
   - **Card apps** (`../Almanac-Apps`): ~~**Browser**~~ (done 2026-12-09) in Rust (text HTML: headings, lists,
     links, tables as text, no CSS or JavaScript; bookmarks, history, find, save to
     Reader; later forms and images on request; **Gemini** `gemini://` too; our own
     parser), ~~Feeds (RSS/Atom)~~ (done 2026-12-09, Rust), ~~CalDAV/CardDAV sync~~ (DAV Sync, done 2026-12-09, Rust), ~~Offline Maps~~ (Maps, done 2026-12-10, Rust:
     OSM data on the card, GPS), ~~Dictionary (WordNet)~~ (done 2026-12-10, Rust), ~~Habits~~ (done 2026-12-10, Rust), ~~Sheets (CSV)~~ (done 2026-12-10, Rust), ~~Recipes~~ (done 2026-12-10, Rust), games: ~~chess, a
     mine-finding puzzle, mancala~~ (Chess, Mines, Mancala, done 2026-12-10, Rust).
   - **Built in:** ~~**Clock gains timers**~~ (done 2026-12-10: several named countdowns, a
     stopwatch, a work/break focus timer; not a separate app); ~~Calculator gains scientific, RPN and
     programmer modes~~ (done 2026-12-10). ~~**Terminal's local shell, fish-like**~~ (done 2026-12-10; user, 2026-12-08): suggestions
     as you type from history and completions (shown dim after the cursor, → accepts),
     Tab completing commands, options and paths with a list when several match, colour
     for valid/unknown commands; and **scripting** in a fish-like language (variables with
     `set`, `if`/`else`/`end`, `for ... in`, `while`, `function`, `(command)`
     substitution, `and`/`or`/`not`, pipes between built-in commands, `.fish`-style
     scripts on the card run by name). Our own code: fish is GPL-2.0, only its behaviour
     is followed (§9).
   - **Someday:** a graphical browser with images and JavaScript.
11. **Unicode and languages (user, 2026-12-10; `docs/unicode.md`, `docs/decisions.md`):**
   UTF-8 text with Latin letters first (Greek and Cyrillic next), a ranked language list
   in Settings, `pda.h` revision 33 (`pda_language`, `pda_app_language`, `pda_tr`,
   string files `lang/<tag>.txt`), manifest `"languages"` and `"names"`. In stages 1a-1e,
   then 2. Then the **Bible** card app (`../Almanac-Apps/docs/bible.md`: KJV, WEB, BSB, and
   any translation a user copies in, converted on the device).
   **Stages 1a and 1b done in the simulator 2026-12-10** (`ui/utf8.c`, fonts by code point
   ranges with accents built by `tools/fontconv.py`, `tests/ui/unicode.txt`). **Stage 1d's
   OS side done in the simulator 2026-12-10 (revision 33):** `os/lang.c` (known languages,
   matching, CLDR plurals, string files), Settings ▸ Language (`apps/language`; Settings'
   last row is now "More:"), the manifest keys read by `os/pkg.c`, Lua `pda.language`,
   `pda.app_language`, `pda.tr`; `sdk/examples/fruit.pda`, `tests/ui/language.txt`. **The
   Rust SDK (`pda::lang`, its `tests/fruit.txt`: the same pictures) and Studio (App Details'
   Languages and Names, Check Package reading the string files, Add String Files) done
   2026-12-10:** stage 1d is done. **Stage 1c done in the simulator 2026-12-10:** typing
   and editing accented letters (the keyboard's "àé" page and hold menu, accent strokes,
   AltGr dead keys, fields on whole characters; `ui/accent.c`, `tests/ui/accents.txt`).
   **Stage 1e done in the simulator 2026-12-10:** searching and sorting that ignore case
   and accents (`ui/textcmp.c`), the Terminal's cells holding code points, Reader and Mail
   showing text as written, the Apps repo's `webtext` keeping what the fonts draw
   (`tests/ui/{searching,termtext}.txt`). **Stage 2 done in the simulator 2026-12-10:**
   Greek and Cyrillic glyphs in every font (look-alikes shared with Latin, accented
   letters built by `tools/fontconv.py`; +22 KB flash), seven more languages in
   Settings with their plurals (`tests/ui/alphabets.txt`). **Greek and Cyrillic keyboard
   pages done in the simulator 2026-12-10** (from the "àé" page; holding a letter for
   tonos forms and the other Cyrillic languages' letters; `tests/ui/alphakbd.txt`), and
   the Apps repo's map and dictionary files moved to UTF-8 (version 2 of each, version 1
   still read). **Greek and Cyrillic handwriting done in the simulator 2026-12-10:** a
   letter set per alphabet in `ui/stroke.c`, offered by the user's languages with a switch
   in the writing area, accent strokes on them (`tests/ui/writealpha.txt`; 4.8 KB flash).
   **Word suggestions and spelling correction done in the simulator 2026-12-10** (user:
   each with its own switch; plan and build in `docs/words.md`): word lists in our own
   format (`tools/mkwords.py`, `os/words.c`), English built in from SCOWL (544 KB flash,
   `assets/words/en.words`), other languages' `.words` files on the card in PSRAM
   (`hal_words_area()`), the user's words in `PDA/words/mine.txt`; the rest of the likeliest
   word after the cursor in every field (→ or a tap), corrections on a word's end with
   Backspace to undo, learning, help for close handwriting calls; Settings ▸ Words
   (`apps/words`; setting `words`), `pda.h` revision 34 `pda_ctl_set_words` (Lua
   `words = false`); `tests/unit/test_words.c`, `tests/ui/words.txt`. Untested on
   hardware. **The Bible card app started 2026-12-10** in `../Almanac-Apps` (Rust,
   `crates/bible`; `docs/bible.md` there): the `.bible` format and its search index,
   `tools/mkbible` and `tools/getbibles.sh` (KJV, WEB, BSB from eBible.org's USFM),
   reading, Go To, translations at the same place, Search, Copy and Compare; then
   (2026-12-10) bookmarks, highlights and notes, revision 35's markup (raised verse
   numbers, poetry, red letters), and importing USFM files or zips on the device a step at
   a time (`crates/bible/src/convert.rs`, revision 36's calls; the PC's `mkbible` runs the
   same code); reading plans, a verse of the day and side by side; cross-references from
   OpenBible.info's data (CC BY 4.0, credited; user's choice; `tools/getxrefs.sh`).
   **OSIS, Zefania, USX and VPL/tab imports done 2026-12-11** (each turned into USFM text
   as it is read: `crates/bible/src/{formats,xml,emit,osis,zefania,usx,vpl}.rs`; zipped
   files inflated a piece at a time; title and language from the file; the search index's
   passes split themselves when a language has many word forms; checked against whole
   public-domain files, `tools/getformats.sh`). Untested on hardware.
12. **Device speed and the app store (user, 2026-12-10).** Running apps at the device's
   speed in the simulator and Studio: done 2026-12-10 (`docs/speed.md`). **The app
   store** (plan and the user's choices in `docs/store.md`): our own server and website
   in Rust (`../Almanac-Store`, new), sources the user adds (servers, GitHub repos),
   Ed25519-signed catalogs, open publishing of free apps (paid apps and plugins later),
   one-file `.pda` zip packages, a Store app built in. **Step 1's OS side done in the
   simulator 2026-12-10:** `os/pkgzip.c`, dropped `.pda` files installed,
   `tools/mkpda.py` (`tests/unit/test_pkgzip.c`, `tests/ui/pkgfile.txt`). `cargo pda pack` and
   Studio's Make Package File write `.pda` files. **Step 2 done 2026-12-10:** Ed25519
   checks and SHA-512 (`os/ed25519.c`, `os/sha512.c`), the catalog reader
   `os/store_idx.c`, and `../Almanac-Store` (Rust): `almanac-store keygen | build | verify`
   making signed static sources. **Step 3 done in the simulator 2026-12-10:** the
   **Store** app (`apps/store`, `os/store.c`: sources added after showing their key's
   fingerprint, signed lists cached in `PDA/.cache/store/`, pages, install, updates from
   the app's own source, remove; `tests/ui/store.txt`, `tests/unit/test_appstore.c`).
   **Step 4 done on this PC 2026-12-10:** `almanac-server` in `../Almanac-Store/server`
   (axum + SQLite: accounts, API tokens, publishing with the device's package checks, the
   signed source served at the site's root, the website; the simulator's Store installs
   from it; script command `realwait`). **Step 5 done 2026-12-10:** Studio's Project ▸
   Publish to Store... and Desktop's File ▸ App Store… (their repos). App origins moved to the
   card (`PDA/apps/.origins.json`, shared with Desktop; user, 2026-12-10). Store pages like
   Ubuntu Software (user, 2026-12-10): Apps / Installed / Updates tabs, Update All, each
   app's versions (with what's new) and sources to choose from (`docs/store.md`). Until the real
   store is online, `../Almanac-Store/tools/devstore.sh` runs one locally for testing.
   Left: paid apps and plugins (later), the real store's address, hosting and key, and
   its terms (`docs/licensing.md`).
   Untested on hardware. **Revisions 35 and 36 done in
   the simulator 2026-12-10** (user approved, for the Bible): text-view markup (`: `
   indents with hanging lines, `\` line breaks, spans `{r|}` red, `{s|}` small raised,
   `{1|}`-`{3|}` marks; `sdk/examples/verses.pda`, `tests/ui/richmarks.txt`) and big files
   in parts (`pda_file_append`, `pda_file_write_at`, `pda_file_rename`; Lua `pda.append`,
   `pda.write_at`, `pda.rename`).
13. **Other devices (user, 2026-12-11; plan and the user's answers in `docs/porting.md`):** easy porting (chip / part / device layers), features that apps get from a
   built-in part or a module alike, and on the RP2350B more work on core 1 and a higher clock
   only when needed. **Features done in the simulator 2026-12-12 (revision 37):**
   `os/part.c` finds a feature (`PDA_FEAT_*`) in a built-in part (`hal_features()`,
   `hal_part()`) or the module (preferred, unless the user chose otherwise in Settings ▸
   Parts, `apps/parts`); the services and apps use `part_*`; `pda_feature`,
   `PDA_EVT_FEATURE`, the manifest's `"uses"` (a message when a needed one is missing), Lua
   `pda.feature`; the simulator's `--builtin` and `--without` (`sim/parts_sim.c`);
   `tests/unit/test_part.c`, `tests/ui/parts.txt`. Never find a function by a module's
   product number: ask `part_src()`. Nothing new may count on a screen size or a number of
   buttons. Untested on hardware. The Store and Desktop show what an app needs and what
   is missing (the catalog's `"uses"`, `tests/ui/storeparts.txt`); the Rust SDK
   (`pda::feature`) and Studio (App Details, Check Package, Device ▸ Parts) have it too. **The three layers done 2026-12-12** (untested on hardware): `firmware/board/` is
   split into `port/rp2350/`, `drivers/` (on the new `hal/port.h`), `devices/{rev0,rev1,
   template}/` (`-DPDA_DEVICE=`) and `port/common/`; `firmware/parts.cmake` turns a device's
   list of parts into its build; `port/template/` and the guide `docs/porting.md`; the port
   check `os/portcheck.c` (console `check`, Hardware Test's Check); `HAL_VERSION`; the parts
   and the whole firmware tested on a PC with simulated chips (`tests/port/`). A change to
   `port.h` goes into `port/rp2350`, `port/esp32s3`, `port/template` and `tests/port/port_fake.c`.
   **Porting made easier 2026-12-12** (user; `docs/decisions.md`): `tools/device.py`
   (new/check/show/run/parts; ctest `tools.device`), each part's `pins.h:` list in its first
   comment (keep it true to the code), `port/<chip>/pins.json`, `docs/first-port.md`, the
   simulator's `--panel WxH`, and a trial port `port/esp32s3/` (compiles only; CI builds it
   with ESP-IDF). Ideas that need the user's word: `docs/suggestions.md`.
   Left: core 1 and the clock on the Rev 0 board.
14. **The suggestions agreed 2026-12-12** (user: "all ... sound perfect"; the list and order in
   `docs/decisions.md`). **Sound and vibration done in the simulator 2026-12-12 (`pda.h` revision
   38):** parts `buzzer_pwm` and `vibrate_pin`, the player `port/common/tones.c`, the service
   `os/sounds.c` (tick, message, alarm; Off/Vibrate/Sound/Both; quiet hours, when only alarms
   sound; Do Not Disturb, the launcher's bell, when nothing does, `tests/ui/dnd.txt`), Settings ▸ Sounds (`apps/sounds`), `pda_sound` (Lua `pda.sound`) and the
   features `sound` and `vibrate`; `tests/unit/test_sounds.c`, `tests/ui/sounds.txt`. Untested on
   hardware. The Rust SDK (`pda::sound`) has it too. **Done 2026-12-12 as well:** Studio's
   starters (a kept list, a form, a small game, in Lua, C and Rust) and its weekly look for a new
   version, Desktop's View ▸ Hide Private Records. **Parts for common color
   screens done 2026-12-12** (`lcd_mipi_spi`, `touch_ft6x36`, two new public driver repos;
   `tests/port/test_color.c`; `docs/display.md`; `HAL_VERSION` 2; untested on hardware). **Studio's
   downloads and Desktop's Pictures and Books tabs done 2026-12-14:** item 14 is done.
15. **All 20 ideas of 2026-12-13, and packages for several processors** (user: "do them all"; order
   in `docs/decisions.md`). Done in the simulator: the battery warning and turning off when empty
   (`os/lowbatt.c`, `tests/ui/lowbatt.txt`); choosing people in a big address book by typing
   (`ui_choose_find`, `apps/address/addr_pick.c`, `tests/ui/pickfind.txt`); native
   apps for several processors in one package (`app.bin` Arm, `app.riscv32.bin` RV32IMAC;
   `os/native_bin.c`, `tools/pdabuild.sh --for`, the store's `"machines"`, script `machine`;
   `tests/unit/test_native_rv.c` runs RISC-V code in an interpreter, `tests/ui/storecpu.txt`;
   never run on a RISC-V chip); **Trash** (`apps/trash`,
   `PDA/trash/`, 30 days: call `trash_*()` before deleting a record in any app;
   `tests/unit/test_trash.c`, `tests/ui/trash.txt`); **backups on the device** (`os/backup.c`,
   Settings ▸ Backup, `PDA/backup/<date>.zip` at 3 at night, the last seven; a new small file
   with the user's data belongs in its list, a secret setting in `keep_setting()`;
   `tests/unit/test_backup.c`, `tests/ui/backup.txt`);
   **repeating to-dos** (`"repeat"`, an RRULE, in `todo.json`; tick items off with
   `todo_db_tick()`, never by setting `done` alone; `tests/ui/todorepeat.txt`); **birthdays** (`apps/address/bday.c`,
   `ADDR_BDAY`, shown by Date Book and `pda_agenda`; `tests/ui/birthday.txt`); **pictures of the screen**
   (Home held with the pen plus a button, `os/screenpic.c`; a screen showing a private record calls
   `screenpic_secret()`; `tests/ui/screenpic.txt`); **saving one record of a big file** (`os/late.h`: `.new`
   files beside contacts.vcf, datebook.ics and expenses.csv; code that reads those files uses `late_open()` or calls
   `late_settle()` first; `tests/unit/test_late.c`). The OS's share of the ideas is done. **Studio's four** (speed figures in tests, Fill the Card, the first-app
   lesson, going back to an earlier moment) **and Desktop's four** (week view, printing, contact
   clean-up, what changed between backups) done 2026-12-13, their repos. **Card apps** (`../Almanac-Apps`, Rust): **Trips** (`crates/tripbook`),
   **Crossword** (`crates/crossgrid`, `.ipuz`) and **Time Sheet** (`crates/timelog`) done 2026-12-13,
   untested on hardware. **Revision 39 done in the simulator 2026-12-13:** `pda_choose_find`,
   `pda_stay_awake` (Auto-off waits) and the microphone for apps (`pda_mic_*`, `os/pda_mic.c`, the
   manifest's `"mic"`; permissions share `os/app_perm.c`); `sdk/examples/noise.pda`,
   `tests/ui/noise.txt`; the Rust SDK (`pda::mic`), Studio and the Store have it too. **Metronome**
   and **Tuner** (`crates/tones`) done 2026-12-13 in `../Almanac-Apps`. **Messages, Mesh, Expenses and
   Reader faster on a full card** 2026-12-13 (`docs/speed.md`; `expenses.csv` goes through `os/late.h` too).
   **The new Settings app done in the simulator 2026-12-13** (user: option A, one list in groups;
   `docs/settings.md`): each row shows its value, a line at the top and the Find button search
   settings by name, card apps' too. **A new setting gets a row in `k_rows[]` or a line in `k_subs[]`
   (`apps/settings/settings.c`)**, and a page of its own when it needs one (`set_pages.c`). New with it:
   24-hour clock, date order and the week's first day (`dt_set_style`; show a time or date only through
   `os/dt.h`'s format functions, and lay out weeks with `dt_week_col`), an app of the user's choice on
   each app button (`key.app1`..`4`), a Power page (history, days left, what wakes it while off), About
   and Reset; `hal_fs_space`. Option C (switches and an icon grid) is kept there for a later, bigger
   device. **Revision 40 done in the simulator 2026-12-13:** card apps write
   times and dates in the user's style (`pda_format_time`, `pda_time_style`; Lua `pda.format`;
   `sdk/examples/when.pda`, `tests/ui/when.txt`). **Transit done in the simulator 2026-12-13** in
   `../Almanac-Apps` (Rust, `crates/timetable`): timetables made from an agency's GTFS feed on a PC by its
   `tools/mktransit.py`, stops by name or GPS, what leaves next, journeys with changes. Item 15 is done.
   Untested on hardware.
16. **Asked for 2026-12-14, done in the simulator the same day** (`docs/decisions.md`): the
   **launcher's quick buttons** (`apps/launcher/launcher_panel.c`, `tests/ui/panel.txt`), in the title row
   beside the Do Not Disturb bell, which keeps its place (user: no row of their own): Wi-Fi, Bluetooth,
   airplane mode, Sounds, Cellular with a modem: tap, or hold for more; chosen in Options ▸ Quick
   Buttons... (`launch.panel`; Colors and Battery can be added). **Airplane mode** (`os/air.c`, also in
   Settings): the radios off and back as they were; **anything new that sends by itself asks `air_on()` or
   `air_stops()`**. Settings ▸ Sounds has the speaker's volume and the microphone's level when there is one.
   **Sketch Pad's inks** (`apps/sketch/sketch_ink.h`): seven grays and white on every screen, 27 mixes of the
   panel's colors on a color one, and a Wide pen; the files are unchanged. Untested on hardware.
17. **Nine improvements (user, 2026-12-14: "build all of your suggestions"), done in the simulator the same
   day** (`docs/decisions.md`): **Find in card apps** (`pda.h` revision 41: the manifest's `"find"`,
   `pda_find_target`; `os/find_apps.c`); the launcher finds apps by typing, **Favorites** and **Recent**
   (`os/recent.c`); **text shortcuts** (`os/shortcuts.c`, `PDA/words/shortcuts.txt`); **people linked to events
   and to-dos** (`apps/address/people.h`); the **snooze time**; **templates** for memos and events
   (`os/templates.h`, `PDA/templates/`); a **first-start welcome** (`apps/welcome`, the simulator's
   `--welcome`); **Help** in every built-in app (**a new built-in app gets a page in `assets/help/en.md`**); and
   **the system in Spanish, French, German and Japanese** (Italian, Portuguese, Polish, Ukrainian and Greek added 2026-12-17; `os/tr.h`, `docs/unicode.md`): the English text in the code is the
   key, **new texts get a row in `assets/lang/strings.tsv` (then `tools/trconv.py`), texts built in code use
   `tr()`, and a translated text never goes into a file, a setting or a comparison**. The translations are first
   versions nobody has checked; module apps, Terminal, Store and the Help pages are partly or all in English. **Japanese** has its own font
   (`ui/font_ja.c`, `tools/jafont.py`) romaji typing (`ui/kana.c`; `tests/ui/japanese.txt`), kana and flick keyboards (`tests/ui/{kanakbd,flick}.txt`), the keyboards' language key (`tests/ui/langkey.txt`); **kanji while
   typing** with a dictionary on the card (`os/kanji.c`, `tools/getkanji.sh`, `docs/kanji.md`; nothing in the flash).
   Untested on hardware.
18. **The launcher's title row (user, 2026-12-14), done in the simulator the same day:** the battery always there,
   its look chosen in Settings ▸ Power (`launch.batt`); card apps' icons beside the system's through `pda.h`
   revision 42 (`os/statusbar.c`, `PDA/apps/.status.txt`, asked once), left or right as the user chooses in Quick
   Buttons, a folder at each side when the row is full; `sdk/examples/water.pda`, `tests/ui/titlerow.txt`.
   The Rust SDK has revision 42 too (`pda::title_icon`, its `tests/water.pda`: the same pictures); Studio needs
   nothing new. Built-in apps' icons there too (unread mail, texts, mesh; GPS recording; next alarm; timer):
   `apps/launcher/launcher_sysicons.c`, `tests/ui/sysicons.txt`; **a new one is a line there**. Untested on hardware.
19. **The Browser gains Gopher, page styles and scripts (user, 2026-12-15), done in the simulator the same day**
   in `../Almanac-Apps` (Browser 1.1 and 1.2; `docs/decisions.md`): Gopher (the simulator's `gopher.test`), CSS's
   text-relevant rules (`crates/webtext`'s `dom.rs`, `css.rs`), JavaScript with Duktape (MIT; `crates/js`), CSS on and
   scripts off by default, a per-site choice. Untested on hardware.
20. **Italic and centred text in text views (user, 2026-12-16), done in the simulator the same day:** `pda.h`
   revision 43, markup only: `{i|...}` slanted (`ui_glyph_draw_slant`) and blocks starting `{c|` centred line
   by line (`ui/rich.c`); `sdk/examples/invite.pda`, `tests/ui/italic.txt`; the Browser shows CSS italic and
   centring with them. Untested on hardware.
21. **Ten things for app makers (user, 2026-12-16; order and plan in `docs/decisions.md`),** in this order:
   reminders and background runs, opening things in another app, the free memory, decoding pictures
   for an app's own drawing, a log and crash reports, Desktop syncing card apps' own files, playing
   sound, a compatibility check, Bluetooth LE for apps, and glance cards for Today and the launcher
   (**with a Settings switch, off by default**: user). **Reminders and background runs done in the
   simulator 2026-12-16 (revision 44):** `os/remind.c`, the alarm slot `ALARM_APP`, runs only while the
   device is off (`os.c`'s `background_apps`, screen dark, no dialogs, 30 s), `pda_reminder_set/get`,
   `pda_background_every`, `pda_launch_reason`, the manifest's `"background"`; `sdk/examples/nudge.pda`,
   `tests/ui/reminders.txt`. **Anything that draws or asks while `os_background()` must not show.**
   **Opening things in other apps done in the simulator 2026-12-16 (revision 45):** `os/open.c`,
   `pda_open` (links by scheme, files by extension), `pda_share` (Send To), `pda_launch_text`, the
   manifest's `"opens"` and `"receives"`; built-in apps through `os_app_t.opens`, `open_file` and
   `OS_APP_RECEIVES`, finding what they were handed with `open_take()`; Files and Memo Pad's Send To
   use it; `sdk/examples/postcard.pda`, `tests/ui/openwith.txt`. **The free memory done in the
   simulator 2026-12-16 (revision 46):** `pda_memory` (Lua `pda.memory`), `sdk/examples/room.pda`,
   `tests/ui/room.txt` (a screen test's `# lua-heap: KB` line fixes the Lua arena). **Pictures
   for the app's own drawing done in the simulator 2026-12-16 (revision 47):** `pda_picture_decode`,
   `pda_gray` (Lua `pda.decode_picture`, `pda.gray`), `sdk/examples/darkroom.pda`,
   `tests/ui/darkroom.txt`. **Logs and crash reports done in the simulator 2026-12-16 (revision
   48):** `os/applog.c` (`PDA/logs/<id>.log`, `<id>.crash.txt`), `pda_crash_report`,
   `pda_last_crash` (Lua `pda.last_crash`), `sdk/examples/oops.pda`, `tests/ui/crashreport.txt`.
   **Desktop syncs card apps' own files done 2026-12-16:** the manifest's `"sync"` (no `pda.h`
   change; Desktop's "App files" kind, Studio's App Details). **Playing sounds done in the
   simulator 2026-12-16 (revision 49):** `pda_play` (WAV files on the speaker), `PDA_EVT_PLAYED`,
   `pda_play_stop`, `pda_play_position` (`os/pda_play.c`; Lua `pda.play`, `played`),
   `sdk/examples/chimes.pda`, `tests/ui/chimes.txt`. **The compatibility check and the retirement
   policy done 2026-12-16** (`docs/compatibility.md`): `tools/compat.py` starts every SDK example
   (ctests `sdk.compat.8`/`.16`) and checks the function table against `sdk/native/pda_api.released`
   (**run `tools/compat.py --release` after publishing a revision**); the Apps repo runs it too.
   **Bluetooth LE for apps done in the simulator 2026-12-16 (revision 50, `HAL_VERSION` 4):**
   `pda_ble_*` and `PDA_EVT_BLE` (`os/pda_ble.c`; Lua `pda.ble_*`, `ble`), the HAL's GATT client
   `hal_bt_gatt_*` (BTstack in `port/rp2350/radio_bt.c`), the manifest's `"bluetooth"`, the fake
   heart-rate band `sim/ble_fake.c`, `sdk/examples/pulse.pda`, `tests/ui/pulse.txt`.
   **Glance cards done in the simulator 2026-12-16 (revision 51):** `pda_glance_set`, `pda_glances`
   (`os/glance.c`, `PDA/apps/.glance.txt`; Lua `pda.glance`, `pda.glances`), the launcher's strip
   above its icons, **Settings ▸ Glance Cards, off by default** (`glance.on`); `sdk/examples/fern.pda`,
   `tests/ui/glance.txt`. Item 21 is done.
   Untested on hardware.
22. **Sound output (user, 2026-12-16; `docs/audio-out.md`, `docs/decisions.md`), done in the simulator
   the same day:** a speaker and headphone jack on Rev 1 (TLV320DAC3100; part `audio_tlv320dac3100`,
   our driver repo `tlv320dac3100-driver`, I2S `port_i2s_*`, `HAL_VERSION` 5) and Bluetooth headphones,
   earbuds and speakers (A2DP + AVRCP, `port/rp2350/radio_a2dp.c`, `hal_bt_audio_*`). The router
   `os/aout.c`: the newest output wins, Settings ▸ Sounds and the launcher's Sounds button choose
   another; Voice Memo and `pda_play` play there, system beeps stay on the buzzer; no `pda.h` change.
   Settings ▸ Bluetooth pairs up to four (`bt.audio1`..`4`). `tests/ui/audioout.txt`,
   `tests/port/test_aout.c`. **Anything new that plays sound goes through `aout_*`.** Untested on hardware.
23. **All the suggestions of 2026-12-16 (user, 2026-12-17), in the order of `docs/decisions.md`
   2026-12-17:** Authenticator, safe mode, encrypted private records (recovery code), a music and
   podcast player (minimp3, libopus), Studio's language check; then the rest of the OS (updates over
   Wi-Fi in A/B flash slots, ...), UI elements, Desktop (Wi-Fi sync over PDA Link), Studio, the
   existing apps and eleven new card apps. Commits pushed as each part is done. **Authenticator done
   2026-12-17** in `../Almanac-Apps` (Rust, `crates/otp`; `pda.h` revision 52 `pda_time_utc`; scanned links go
   to the app that opens their scheme). **Safe mode done in the simulator 2026-12-17** (`os/safe.c`): the Up
   button held at the start (`evt_keys_held()`, `hal_keys_settle_ms()`), Settings ▸ Reset ▸ Restart... (new
   `hal_restart()`), or two starts in a row ending within a minute (`/flash/starting.txt`); no card apps,
   background runs or app reminders until a restart; `tests/ui/safemode.txt`. **Anything new that runs a card
   app by itself checks `safe_on()`.** **Encrypted private records done in the simulator 2026-12-17**
   (`os/seal.c`, `docs/private.md`): Security ▸ Encrypt, values sealed one at a time with AES-256-GCM,
   the key wrapped by the password, a 24-letter recovery code and a paired finger, forgotten at power-off;
   `tests/unit/test_seal.c`, `tests/ui/encrypt.txt`. **A new kind of record with a Private mark seals its
   values when `seal_enabled()` and never rewrites a shut one.** **Music and podcasts done in the simulator 2026-12-17**
   (`docs/music.md`): the OS's player `os/media.c` (MP3 by minimp3, Opus by libopus in fixed point, WAV;
   `os/media_dec.c`, `tests/unit/test_media.c`), playing on through doze, Now Playing (`apps/nowplaying`, the
   title row's note), `pda.h` revision 53 (`pda_media_*`, `PDA_EVT_MEDIA`, `pda_http_download`, music and
   podcasts in `pda_doc_list`, `pda_doc_remove`); `sdk/examples/jukebox.pda`, `tests/ui/music.txt`; the
   **Music** card app in `../Almanac-Apps` (Rust, `crates/musiclib`). **Studio's language check done
   2026-12-17:** Device ▸ In Every Language... (Studio's `languagesdialog.cpp`) from the device's
   `ui_note_cut()` (script `cuts clear|show|none`, `tests/ui/cuts.txt`); **text drawn cut short goes through
   `ui_text_draw_trunc` or calls `ui_note_cut()`**. **Updates over Wi-Fi done in the simulator 2026-12-17**
   (`docs/firmware-update.md`): the RP2350 boot ROM's A/B slots and "try before you buy" (`port/rp2350/fwslot.c`,
   `partitions.json`, written once by `tools/flash.sh --first`; `/flash` read through the untranslated XIP alias),
   `port_fw_*` / `hal_fw_*` (`HAL_VERSION` 6), signed update files (`os/fwimg.c`, `tools/mkfwu.py`), the service
   `os/fwupd.c` and Settings ▸ Software Update (`apps/update`); the simulator's slots `sim/fw_sim.c` (script `fw`);
   `tests/unit/test_fwimg.c`, `tests/ui/update.txt`. **Flash read outside the running image goes through
   `XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE`, never `XIP_BASE`.** An older `.fwu` from the card installs
   after a warning (user, 2026-12-17). **What used the battery done in the simulator 2026-12-17:**
   Settings ▸ Power ▸ Battery Use... (`os/battuse.c`, `apps/settings/set_battuse.c`; estimates from
   time × typical currents, kept by day in `/flash/battuse.bin`); `tests/unit/test_battuse.c`,
   `tests/ui/battuse.txt`. **Anything new that keeps the device awake by itself names itself with
   `battuse_hold()`.** **Quick note done in the simulator 2026-12-17:** the pen held still a second in
   the writing area (`EVT_QUICKNOTE`, opened only from the app loop) gives a note over any app, saved
   as a new memo (`apps/memo/memo_quick.c`, `memo_db_add`); `tests/ui/quicknote.txt`. **Clipboard history done in the simulator 2026-12-17:** Edit ▸ Clipboard
   History... (the last 10 copies in PSRAM, forgotten at power-off; `ui_clip_copy` for the user's copies,
   `ui_clip_set` for what apps put there, which stays out); `tests/ui/cliphist.txt`. **Holding the pen on text done in the simulator 2026-12-17** (user): a field's
   menu (`ui_field_hold_menu`: Select Word/All, Cut, Copy, Paste) in every field, and Copy Text / Copy Code /
   Select Text... on texts, mail and text views (`ui_text_hold_menu`, `ui_find_code`, `ui_text_select`);
   **text an app draws itself offers `ui_text_hold_menu` on a hold**; `tests/ui/{fieldhold,msghold,viewhold}.txt`.
   **Calendar subscriptions done in the simulator 2026-12-17:** Date Book ▸ Options ▸ Subscriptions... (up to 8
   web calendars in `PDA/calendars/`, read by Date Book's parser into dates files, shown read only in the
   day and month views and `pda_agenda`; `apps/datebook/dbk_sub.c`, `dbk_subs.c`; `tests/ui/calsub.txt`).
   **Memo checklists and `[[links]]` done in the simulator 2026-12-17:** `- [ ]` boxes ticked by a tap and
   links to other memos by title, drawn by fields with `ui_field_t.marks` (`ui/fieldmarks.c`, `EVT_FLD_LINK`);
   Back, Insert Link..., Linked From..., the Check Box button; no file format change; `tests/ui/memocheck.txt`.
   **To-do sub-items done in the simulator 2026-12-17:** `"parent"` in `todo.json` (one level), shown under their
   item with "2/5" and folding, ticked with it (unticked when it repeats: `todo_db_tick`), deleted with it;
   `tests/ui/todosub.txt`. **Comfort done in the simulator 2026-12-17:** Settings ▸ Comfort, bold text (the std
   font drawn with bold letters, `ui/font.c`), larger buttons (taps just outside count, bigger check boxes) and
   left-handed (scroll bars at the left, the writing area's buttons swapped); `ui_comfort_set`,
   `tests/ui/comfort.txt`. **Code that draws inside a gadget at fixed positions reads the gadget's rectangle**
   (left-handed moves it).
   **The system in Italian, Portuguese (Brazilian), Polish, Ukrainian and Greek done 2026-12-17** (five new columns in
   `assets/lang/strings.tsv`, +160 KB flash; `tests/ui/langs.txt`); first versions nobody has checked.
   **Item 7, UI elements:** **short messages with Undo done in the simulator 2026-12-17 (revision 54):**
   `ui/toast.c` (`ui_toast`, `EVT_TOAST`, drawn over every screen by `ui_fb_set_overlay`), Undo after deleting
   in Memo Pad and To Do (`trash_undo_begin`/`trash_undo`), `pda_toast` / `PDA_EVT_TOAST` (Lua `pda.toast`,
   `toast(id, used)`); `sdk/examples/crumbs.pda`, `tests/ui/{toast,crumbs}.txt`. **A new delete in a built-in
   app offers Undo this way rather than a second question.** **Editable grids done in the simulator 2026-12-17 (revision 55):**
   `ui/grid.c` (a table the toolkit fills, typed into in place), `pda_ctl_grid` / `pda_grid_*` (Lua `pda.grid`,
   `pda.cell`, `control(id, row, col, changed)`); `sdk/examples/scores.pda`, `tests/ui/grid.txt`.
   **Day timelines done in the simulator 2026-12-18 (revision 56):** `ui/timeline.c` (a gadget: hours down the
   left, items as blocks side by side where they overlap, a "now" line moved each minute, items dragged to
   another time or end by steps), `pda_ctl_timeline` / `pda_timeline_*` (Lua `pda.timeline`, `control(id, item,
   minute, what)`); `sdk/examples/dayplan.pda`, `tests/ui/timeline.txt`.
   **Token fields done in the simulator 2026-12-18 (revision 57):** `ui/tokens.c` (chips typed in place in a
   modal field, suggestions, Backspace and an x to take them out), `pda_ctl_tokens` / `pda_tokens_*` (Lua
   `pda.tokens`, `control(id, index, what, text)`); `sdk/examples/sendnote.pda`, `tests/ui/tokens.txt`. **A modal
   loop ended by a tap meant for something else hands it on with `ui_modal_pass_tap`** (never `evt_post` of the
   pen down alone: its pen up may be queued already).
   **Step-by-step pages done in the simulator 2026-12-18 (revision 58):** `ui/steps.c` (a heading with "2 of 4" and
   a strip, Back and Next/Done, Next greyed until a step is ready), controls on steps through `pda_ctl_set_tab`,
   `pda_ctl_steps` / `pda_steps_*` (Lua `pda.steps`, `steps = id, step = n`, `control(id, step, what)`);
   `sdk/examples/partyplan.pda`, `tests/ui/steps.txt`.
   **Folding sections done in the simulator 2026-12-18 (revision 59):** `ui/section.c` (a heading with a triangle
   and a note); while closed, its controls hide and those under it move up (`fold_relayout`, each control's
   `fold_dy`), so a scroll pane gets shorter; `pda_ctl_section` / `pda_section_*` (Lua `pda.section`,
   `section = id`); `sdk/examples/campsite.pda`, `tests/ui/sections.txt`. **The control slot table fills
   `hal_ctl_area()` to the byte: put a new per-kind field in the kind's own struct.**
   **Field checks done in the simulator 2026-12-18 (revision 60):** `ui/fieldcheck.c` (needed, number, length, email;
   the mark and message drawn through the form's `field_after` hook), checked when the cursor leaves a field and
   then as it is mended; `pda_ctl_set_check`, `pda_ctl_set_problem`, `pda_ctl_get_problem`, `pda_form_check` (Lua
   `check = {...}`, `pda.check`, `pda.problem`, `pda.get_problem`, `pda.check_form`); `sdk/examples/bookclub.pda`,
   `tests/ui/fieldcheck.txt`, `tests/unit/test_fieldcheck.c`.
   **Rich-text fields done in the simulator 2026-12-18 (revision 61):** `ui/fieldrich.c`: the text stays Markdown as
   typed, drawn as it reads with every character's width kept (bold twice a pixel apart, italic slanted, marks
   greyed); the OS's Format menu after Edit, `PDA_CTL_F_RICH`, `pda_field_format`, `pda_field_formats` (Lua
   `rich = true`, `pda.format_text`, `pda.text_formats`); `sdk/examples/notebook.pda`, `tests/ui/richtext.txt`,
   `tests/unit/test_fieldrich.c`.
   **Date ranges done in the simulator 2026-12-18 (revision 62):** `ui_pick_date_range` (`ui/pick.c`: First and
   Last day buttons, a band between, a limit), `PDA_CTL_DATE_RANGE`, `pda_ctl_set/get_date_range`,
   `pda_prompt_date_range`, `pda_date_add`, `pda_days_between` on YYYYMMDD dates (Lua `pda.daterange`,
   `pda.date_range`, `pda.date_add`, ...); `sdk/examples/getaway.pda`, `tests/ui/daterange.txt`. Item 7's UI
   elements are done.
   **Item 8, Desktop: Wi-Fi sync's device side done in the simulator 2026-12-18:** PDA Link over TCP port 4744,
   mDNS `_almanac-link._tcp`, pairing with a 6-digit code both users confirm, AES-256-GCM sessions (`os/linksec.c`,
   `os/x25519.c`, `os/linknet.c`; `docs/link.md` "Over Wi-Fi"), Settings ▸ Desktop Sync (`apps/desksync`, off by
   default), `HAL_VERSION` 7 (`hal_net_listen`/`advertise`...), the fake computer `sim/linkpc_fake.c` (script
   `desktop`), `--link-port`; `tests/unit/test_linksec.c`, `tests/ui/desksync.txt`. **`os/link.c` serves any
   transport (`link_tp_t`).**
   **Desktop's Device page, device side, 2026-12-18:** `os/devinfo.c` (JSON summary: battery and its history,
   space, OS version, apps) in `PDA/.device.json` at USB sync and after a link sync, and the link's `device` request.
   **Voice memo transcripts 2026-12-18:** Desktop transcribes with whisper.cpp on the PC into `PDA/voice/<name>.txt`;
   Voice Memo's Attach to New Memo includes the text, and renaming or deleting a recording carries it (`tests/ui/voicetext.txt`).
   **Calendar and contacts accounts 2026-12-18:** Desktop syncs Date Book, To Do and Address with CalDAV/CardDAV
   servers by DAV Sync's rules (its `src/dav.cpp`, `docs/dav.md`; no device change). **A change to the Apps repo's
   `crates/dav/src/plan.rs` goes into Desktop's `dav.cpp` too.**
   **Encrypted records on Desktop 2026-12-18:** File ▸ Unlock Private Records… (the password or recovery code) opens
   them in its tabs; every sync holds the key aside (`seal_hold`) and copies sealed records as stored
   (`addr_db_export_kept`, `dbk_db_export_kept`, `todo_db_parse` keeping a shut item; `docs/private.md`).
   **Item 9, Studio: battery cost 2026-12-18:** the Performance dock's battery line (Studio's `battery.cpp`) from
   `simlib_work_t`'s new `keeps_awake`, `wifi`, `bluetooth`, `background`, `light`, `net_requests`
   (`os_app_is_busy`, `appnet_requests`); the currents follow `os/battuse.h`: **change both together**.
   **Pretend web responses 2026-12-18:** the simulator's `web pretend URL FILE [STATUS] [TYPE]` answers any address
   from a file (`sim/web_fake.c`, `tests/ui/pretend.txt`), `simlib_options_t.commands` runs commands before the
   first app; Studio's Device ▸ Pretend Web keeps them in a project's `tests/pretend.txt`.
   **Screen-test comparison and the Store page preview 2026-12-18:** Studio's comparison views; `simlib_sign`
   (`sim/ed25519_sign.c`, simulator only: **never sign in the firmware**) signs Studio's one-app preview store.
   **Also 2026-12-18 (Studio's repo):** Reload Keeping State, the Card and Map docks, simulator command errors in the
   log (`script.c`'s `s_one_command`), and Studio in the OS's nine languages (short texts; its `i18n/strings.tsv`).
   Left of item 9: signed downloads and a release (the user decides), Run on Device over USB (needs the board).
   **Item 10, existing apps, done 2026-12-18** in `../Almanac-Apps`: Cards 1.1 (FreeCell, Pyramid, Golf), Sky 1.1
   (a star chart from the Yale Bright Star Catalogue), Maps 1.1 (directions on foot, by bicycle and by car: map file
   version 3 with the road graph, `crates/omap/src/route.rs`), Bible 1.2 (Listen: recordings in `PDA/music/Bible/`,
   `tools/getaudio.sh`), DAV Sync sending a to-do's parent as RELATED-TO; Browser's forms were done before (1.3).
   Untested on hardware.
   **Item 11, new card apps** (`../Almanac-Apps`, Rust), in the plan's order: **Wiki done 2026-12-18** (Kiwix's ZIM
   files in `PDA/appdata/wiki/`, `crates/zim`: our own reader and xz decoder, zstd by a copy of ruzstd (MIT) with
   the window cut to the content size; files of up to 2 GB, the system's 32-bit offsets). **Tides done 2026-12-18**
   (`crates/tidecalc`: NOAA's 37 constituents by Schureman's method, matching NOAA's predictions to 3 mm and 90 s;
   NOAA's 1,374 stations built in, downloaded once by name or nearby, or `.tide` files by hand). **Medicines done
   2026-12-18** (`crates/medbook`: doses by time and weekday or as needed, what is left, `taken.csv`; the app's four
   reminders always hold the next four dose times, refilled by an hourly background run while off). **Budget done
   2026-12-18** (`crates/budgetbook`: a month's limit per Expenses category, bars with the month's share gone, months
   from any day up to the 28th, limits suggested from three months; the spending is Expenses' own through `pda.h`
   revision 63, `PDA_REC_EXPENSE` and `pda_records_read`, many records in one call). **Workouts done 2026-12-18**
   (`crates/workoutlog`: workouts from routines or empty, sets as `60x8`, `x20`, `1:30`, `3.2km/18:40` in plain text,
   last time and the goal shown, the next set filled in, a rest countdown, progress charts). **Inventory done 2026-12-19**
   (`crates/stocklist`: things in `items.csv` with places, worth, warranties and a low mark; views, a report, a
   shopping list into To Do). **Chat's IRC done 2026-12-19** (`crates/ircchat`: networks, channel and private
   windows, `/commands`, mentions, reconnecting, logs; the simulator's IRC server `irc.test`, `sim/irc_fake.c`, script
   `irc ...`). **Chat's Mastodon done 2026-12-19** (Chat 1.2, `crates/mastoapi`: sign-in by QR code, timelines, threads,
   notices, private talks, writing; tested with `web pretend`, never signed in to a real server). **Its accounts' keys sealed
   on the card 2026-12-19** (Chat 1.3) through `pda.h` revision 64, `pda_app_key` (a key of the app's own from a secret in
   `/flash/appkey.bin`; `tests/ui/appkey.txt`), plus an optional password. **A card app that saves a token seals it so.** **Graph done 2026-12-19** (`crates/plotmath`: a graphing calculator, six functions of x
   written as on paper, trace, zeros, high and low points, meetings, slopes, areas, a table, degrees). **Outliner done 2026-12-19** (`crates/outlinedoc`: Markdown lists with the title as a
   heading, OPML in and out; found that apps' timers waited while the pen was held on a control: fixed). **Pixels done 2026-12-19** (`crates/pixelgrid`: pixel art up
   to 64 x 64 in 16 inks, PNG files with their titles inside, files made elsewhere never written over). **Melody done 2026-12-19** (`crates/stepseq`: a piano and a step
   sequencer, four parts in one-bar patterns, our own synthesizer for a speaker, fast turns on the beeper, WAV and
   MIDI files). **Traditional games done 2026-12-19** as two apps: Board Games (`crates/tabletop`: Reversi, Checkers,
   Go and Backgammon, against the Almanac or for two) and Number Puzzles (`crates/numgrid`: Sudoku and More or Less,
   made on the device, solved by reasoning alone). Untested on hardware. **Mood and Sleep done
   2026-12-19** (`crates/moodlog`: a face, the night's times, things the day had, a note; trends and what goes with
   what; a daily reminder). Item 11 is done.
**Devices to come (user, 2026-12-18): `docs/devices.md`**, a list of devices that may run this OS someday: a
**tablet** (a larger screen) and a **cellular flip phone** (small screen, T9 keypad, no writing area, microphone,
speaker, buzzer and vibration, voice calls). Keep new work from closing the door on them: no fixed screen size,
the writing area optional, everything reachable with keys.
**The flip phone's layout (user, 2026-12-19; `docs/phone.md`):** started in the simulator: `pda-sim --device phone`,
the key layer `os/keypad.c`, the status line and soft keys `ui/phonebar.c`, the lid `os/lid.c`, `hal_keypad()` and
`hal_lid_*`; `tests/ui/flip.txt` (a phone's test has a `# device: phone` line). **The built-in apps worked with keys
only 2026-12-19** (`ui_gadget_t.spot`, `ui_list_t.skip`, hints for keys in `os/tr_keys.c`: **a new "Tap ..." text gets a
row there**; `tests/ui/flipapps.txt`). Help in the keys'
words: `assets/help/en-keys.md`. **Words on the number keys 2026-12-19** (one press a letter, `ui/wordkeys.c`, `words_by_keys`; Greek and Cyrillic
letters too; `tests/ui/{flipwords,flipalpha}.txt`). **Voice calls done in the simulator 2026-12-19**
(user: rings over any app, the lid answers and hangs up, voicemail and speakerphone; `docs/phone.md` "Calls"): the service
`os/call.c` on `os/cell.c`'s modem, `apps/calls` (list, dialling, the call screen), `PDA/calls/calls.jsonl`, the Call key through
`call_set_here()`, emergency calls without a SIM and from the lock screen; `tests/ui/flipcalls.txt`, `tests/unit/test_cell.c`.
Untested on a real modem. **Links in styled text and day timelines by keys 2026-12-20** (`ui_gadget_t.key`,
`ui_rich_seen_link`; `tests/ui/fliptext.txt`): the card apps made of controls work, all 42 fit the screen.
**Places for the keys on screens apps draw themselves 2026-12-20 (revision 65,** user's choice): `ui/keyspots.c`,
`pda_key_spots/get/go`, `PDA_EVT_SPOT` (Lua `pda.key_spots`, `pda.key_spot`, `spot(place, cell)`; Rust `pda::spots`): a frame
the arrows move, OK the pen on it, edges that hand the arrows to the app; `tests/ui/flipspots.txt`. **An app that draws what
the user taps lists it there**, and while the frame is on a place typing and Back go to the app, not to a field. Every card
app works with the keys (`../Almanac-Apps`, `tests/flip*.txt`). **Kana on the number keys 2026-12-20** (`k_kana` in
`os/keypad.c`: rows of the kana table tapped through, * for ゛゜小, # あ / ア / 123, Down makes kanji; `tests/ui/flipkana.txt`). **A new dialog or screen must work with arrows, OK and the soft keys; one
that is not a form names them with `ui_soft_set()`.** Signing certificates wait until the device is sold (user).
**The phone's camera (built in, outside of the lid), standby and VoLTE 2026-12-20** (`docs/decisions.md`); then (user,
2026-12-20) **a closed phone sleeps in place** between events (Settings ▸ When Closed: Sleep, the default, or Doze;
`hal_power_nap()`, the board's waits for Phase 2), the small screen on or off and a side key showing it (`os/lid.c`), and a
**flashlight** (`os/torch.c`, part `torch_pwm`, `apps/flashlight`, Camera's flash; `docs/phone.md` "Flashlight");
`tests/ui/{flipclosed,fliptorch,torch}.txt`. Messages sends texts too long for 8 parts as numbered texts (`cell_send_long`).
24. **Making games (user, 2026-12-20: every suggestion; Tiled's format; the runtime in `pda.h`; plan and order in
   `docs/games.md`).** **The runtime done in the simulator 2026-12-20 (revision 66):** pictures kept whole, sprite sheets
   from Tiled tilesets, Tiled maps with collisions, paths and a camera, frames (`PDA_EVT_FRAME`) and held buttons
   (`pda_game_pad`: a phone's keys and a PDA's app buttons are the game's while frames run), tunes (MML), saves, high
   scores, particles (`os/game*.c`, `os/png.c`'s full-size row reader; Lua `lua/lua_game.c`, `frame(dt, n)`); the test
   game `tests/ui/game/` (`mkhopper.py` draws it), `tests/ui/{game,flipgame}.txt`. Untested on hardware. **Done
   2026-12-20 too:** the Rust SDK (`pda::game`), the simulator's `game ...` tools, Studio's map editor (Tiled maps, a grid
   of any size to snap to), sprite editor and Device ▸ Game, and **scenes** (`sdk/lua/scene.lua`, copied into a package;
   `tests/ui/scenes.txt`), Studio's three game starters (platformer, adventure, puzzle; Lua and Rust) and the guide's
   chapter "Making a game" (`sdk/docs/src/games.md`); then Studio's New Scene and Run from Scene (`scene_start.lua`),
   held keys in recorded tests and the frame rate in its Performance dock (`simlib_work_t.fps`). Item 24 is done.
Planned item 3 (optional apps from the card) waits for the app store, later.
**Targets (user, 2026-11-22/24):** Rev 1, tested on a **Pimoroni Pico Plus 2 W** (both
have 8 MB PSRAM and the RM2 radio on the same pins); Rev 0 uses a Pico Plus 2 W module.
The plain Pico 2 W is dropped. Memory: ~220 KB of static SRAM free. **PSRAM size
profiles** (user, 2026-12-08; `firmware/hal/psram_sizes.h`): `-DPDA_PSRAM_MB=8` (default:
the Pico Plus 2 W and Rev 0; app heap 1.5 MB, Lua arena 1 MB, index cache 1 MB, app list
256 KB, word lists 1 MB; 5.7 MB used, ~2.3 MB free for new features) or `16` (Rev 1; 4 MB /
3 MB / 2 MB / 1 MB / 2 MB; 12.9 MB used). The simulator's `--psram 8|16` (default 16, or `$PDA_SIM_PSRAM`);
the tests pass with both. New big buffers: keep the 8 MB build fitting. No set number of
installed apps (user, 2026-11-24).
Hardware testing (Phases 0–2 checks, 9) happens whenever the parts arrive.

**Planned (agreed with the user 2026-11-22, updated 2026-11-24):**
1. **Pico Plus 2 / Rev 1 build with PSRAM:** a board config that sets up the 8 MB PSRAM and
   moves the big, slow buffers there: Lua arena (128 KB → the planned 2 MB), USB MSC buffer
   (16 KB), framebuffer save area (28.8 KB). Frees ~170 KB SRAM. Written now, checked when
   a board arrives (untested on hardware until then). **Done 2026-11-24:** SDK
   `hardware_psram` with ID check, PSRAM required, graceful fallbacks if it fails, and
   the app heap moved to PSRAM at 2 MB (48 KB before): Date Book holds ~9,300 events and
   Address ~8,500 contacts instead of ~184 / ~169 (`docs/decisions.md` 2026-11-24).
   *(The old item 2, moving apps' static RAM onto the app heap, was dropped 2026-11-24:
   it only helped the Pico 2 W.)*
2. **Date Book and Address read records from the card (user, 2026-11-24):** keep
   only an index in RAM and read records from the card when needed, so there is no
   practical limit and the apps open fast even with huge files. **Done 2026-11-24**
   (user's choice "Card + memory"): `os/dbindex.c`, index files in the card's
   `PDA/.index/`, about 30,000 contacts / 20,000 events (8,500 / 9,300 before), days
   found by date, moved dates no longer limited to 64 (`docs/decisions.md`). The
   "memory" half, copies kept in PSRAM between app switches, done 2026-11-24 (`b1d852d`).
3. **Optional apps from the card (later, with an app store):** core apps (Date Book,
   Address, To Do, Memo, Calc, Clock, Settings, Security, beaming, launcher) stay built
   in. Games, Units and Tiles (already Lua), and later Expenses, Reader, IR Remote, Mesh
   could become card packages (Lua, or Phase 10 native), possibly preloaded on the card.
   Reasons: choice and app updates without firmware. Not for memory: built-in code runs
   from flash, and code loaded from the card has to sit in RAM.
   **Repositories (user, 2026-11-24):** built-in apps stay in this repo; card apps (only
   `pda.h`: Tiles, Units, later others) get their own repo when this work starts, and
   stay in `sdk/examples/` until then (`docs/decisions.md`).

### Phase 0 — Foundations
- [x] Repo skeleton, CMake for `sim/` and `firmware/`, `.clang-format`, CI build of both.
      (CI: `.github/workflows/build.yml` runs on every push to GitHub
      (github.com/BatteryJuice4/Almanac, since 2026-11-30; **public** since 2026-12-12): simulator + all tests (GCC 13,
      Ubuntu 24.04; a failed unit test gets a gdb backtrace) and the firmware. Green since
      2026-11-30.)
- [x] SDL simulator per §5a: 240×400 palette framebuffer window, mouse-as-stylus,
      keyboard buttons, headless mode with scripted input and screenshots.
- [ ] Firmware boots on the **bare Pico Plus 2 W** with no peripherals, enters serial-only
      test mode, and logs which devices are missing. (Code done and builds; needs a run
      on the board.)
- [ ] Bare Pico Plus 2 W smoke tests: both cores running FreeRTOS tasks, USB serial logging,
      Pstate sleep and wake from BOOTSEL or the always-on timer. (Code done: heartbeat
      tasks on each core, console `sleep <ms>`; needs a run on the board.)
- **Done when:** both targets build from a clean clone; the sim draws a test pattern in
  mono and color and saves a headless screenshot; the bare Pico Plus 2 W boots, reports both
  cores alive over USB serial, and survives a sleep/wake cycle.

### Phase 1 — Breadboard bring-up (Pico Plus 2 W + breakouts)
- [ ] Sharp memory LCD driver for the LS044Q7DH01 (SPI, VCOM via EXTCOMIN, partial line
      updates, turned to portrait). Verify the command format against its spec sheet.
      Keep the JDI 8-color mode possible for a later color panel.
      (Written 2026-11-25 from Sharp's spec LCP2111038A: our public driver repo
      `sharp-memory-lcd-driver`, submodule `third_party/sharp-memory-lcd-driver` (frames,
      rotation, changed lines only; `tests/unit/test_mip_lcd.c`), and `drivers/lcd_sharp.c`
      (PIO + DMA bus, power sequence, `-DPDA_LCD_FITTED=ON`); notes in `docs/display.md`.
      Pixel polarity and which edge is line 1 are not in the sheet: check on the panel.
      EXTCOMIN is the RTC's CLKOUT (below). Untested on hardware.)
- [ ] TSC2007 touch driver + calibration routine.
      (Written 2026-11-25 from TI's SBAS405A: our public driver repo `tsc2007-driver`,
      submodule `third_party/tsc2007-driver` (measurements, touch pressure, 3-point
      calibration; `tests/unit/test_tsc2007.c`), `drivers/touch_tsc2007.c` (pen task woken by
      PENIRQ, 100 samples/s only while touched) and the **Digitizer** screen
      (`apps/digitizer`, Settings ▸ Touch Screen, and at first start; calibration in settings
      via `os/touchcal.c`; `tests/ui/digitizer.txt`). Press threshold and X-plate
      resistance are placeholders until the panel is chosen. Untested on hardware.)
- [ ] TCA8418 keypad driver (9 buttons). Keep the button layer behind a HAL so Rev 1's
      direct-GPIO buttons drop in without app changes.
      (Written 2026-11-26 from TI's SCPS215G: our public driver repo `tca8418-driver`,
      submodule `third_party/tca8418-driver` (`tests/unit/test_tca8418.c`), and
      `drivers/keys_tca8418.c`: a **4 x 4 matrix** (ROW0-3 x COL0-3, diode footprints at all
      16 positions, fitted as needed; user, 2026-11-26) with the fitted buttons listed in
      `pins.h` `KEYPAD_MAP` (unlisted positions ignored), a task woken by INT (GP39), the
      EXP_3V3 switch (`board_tca_gpio_write`) and the status inputs
      (`board_tca_inputs`). Untested on hardware.)
- [ ] RV-3032-C7 RTC: time, alarms, 1 Hz CLKOUT, backup switchover + trickle charge.
      (Written 2026-11-25 from the Application Manual Rev. 1.3: our public driver repo
      `rv3032-driver`, submodule `third_party/rv3032-driver` (time, alarm, flags,
      temperature, CLKOUT, EEPROM configuration; `tests/unit/test_rv3032.c`), and
      `drivers/clock_rv3032.c` (`hal_rtc_*`, CLKOUT as the display's EXTCOMIN, off at power-on)
      on the new shared, locked I2C bus `port/rp2350/i2c.c`. Backup: Seiko CPH3225A
      supercap, charged from VDD through 7 kΩ (§8, 2026-11-25). Untested on hardware.)
- [ ] Battery % from the gated ADC divider (voltage → % lookup table for Li-ion).
      (Written 2026-11-26: `os/battery.c` (table, charging allowance;
      `tests/unit/test_battery.c`), `hal_battery_mv` from `drivers/power_bq25185.c` (divider
      read once a minute while awake, sense switch on only while reading), shown in
      Settings and returned by `pda_battery_percent()`. Table provisional until the real
      cell is measured. Untested on hardware.)
- [ ] BQ25185 charge-status pins read and shown (charging / full / on USB).
      (Written 2026-11-26 from TI's SLUSF65B: `drivers/bq25185.h` decodes STAT1/2 with the
      new USB sense line (TCA8418 ROW7, user, 2026-11-26) and the Qi status into
      `hal_power_source()` (new `HAL_PWR_FAULT`), status lines in the TCA8418's event
      queue so both edges arrive; `EVT_POWER` on every change; sim `power source ...
      fault`, `power battery MV`, `tests/ui/power.txt`. Untested on hardware.)
- [ ] Brightness wheel: power pin on → ADC sample → power pin off, a few times a second
      while awake, never while asleep. Smooth/debounce the reading, map it to backlight
      PWM, and save the level in settings.
      (Written 2026-11-26: `drivers/wheel_adc.c` reads the wheel every 250 ms while awake
      through the shared sense ADC, filters it (`drivers/wheel.h`: dead bands, hysteresis;
      `tests/unit/test_light.c`) and posts `EVT_WHEEL`; `os/light.c` sets the front light
      (`hal_light_set`, PWM on GP31, duty = level²), saves `light.level`, turns it off with
      the device; sim `wheel PCT|none`, `light is PCT`, `tests/ui/light.txt`. Front-light
      driver: TI TPS61160, §8 resolved, 2026-11-26. Untested on hardware.)
- [ ] FreeRTOS running, event queue delivering touch/key events.
- **Done when:** a test app shows touch coordinates, button names, time, and battery % on
  the real display.
  (The test app is written, 2026-11-26: **Hardware Test**, hidden, `app hwtest` on the
  console; `apps/hwtest`, `tests/ui/hwtest.txt`. It also shows the power source and the
  wheel/light, and draws the pen's trace to check calibration. Waits for the parts.)

### Phase 2 — Power management
**On hold until the Pico Plus 2 W arrives (user, 2026-11-26):** Phase 1 code is complete,
and Phase 2 is the next step, but it is written and tested *with the board in hand*, not
before. What it needs (all pins already in `pins.h`): Pstate sleep with powman wake on
PENIRQ (GP38), keypad INT (GP39; also carries USB VBUS, Qi and charger changes through
the TCA8418's event queue), RTC INT (GP44), expansion INT (GP2) and the NFC IRQ (GP7,
when "Wake on NFC tap" is on, `nfc_pico_sleep_prepare`); `hal_power_off` /
`hal_power_resume` on the board with the resume record in retained SRAM0;
`hal_power_can_off()` true once those are set up; stopping the power task's battery
reads and the wheel task's 4 Hz reads before sleeping; the light off, the display's
EXTCOMIN (RTC CLKOUT) kept running while the screen shows; when "off" (screen blanked)
the panel and its 5 V boost (GP30) off too, saving ≈ 90–100 µA. **Wake on NFC tap** (review,
2026-11-30): waking from Pstate reboots through `main()`, and the boot probe
(`nfc_pico_probe`) power-cycles the chip and `s_wake` is not persistent, so the tap that
woke it is lost: keep the wake state in `__persistent_data` and read the chip's wake-up
cause before the probe cuts its power. First tests on the bare board: wake from BOOTSEL and
the always-on timer, retained-RAM check, wake time < 100 ms.
**Written 2026-12-08 (untested on hardware; `docs/power.md`):** `port/common/power_off.c`
(`hal_power_off` into Pstate with the resume record in `__persistent_data`; powman slots
0-2 touch, keypad, RTC, slot 3 NFC when armed else the module INT; the RTC alarm plus the
AON timer; `hal_power_wake_cause`), and **background wakes** (`os/bgwake.c`: Mail's timed
checks and weather alerts by the RTC, the OS waking without the screen to run them;
`tests/ui/bgwake.txt`). Five wake lines for four slots: a 2N7002 from NFC IRQ onto keypad
INT decided by the user 2026-12-08, so slot 3 is always the module INT.
- [ ] Power manager: idle → Pstate with SRAM0 retained; wake on touch, keys, RTC alarm.
- [ ] Power gating for SD, IR, RM2, expansion.
- [ ] Measure and log sleep current.
- **Done when:** measured sleep current ≤ 0.3 mA on the breadboard rig (excluding breakout
  board LEDs/regulators, noted in the log) and the device wakes in < 100 ms.

### Phase 3 — UI toolkit (in simulator)
- [x] Framebuffer + dirty-rect partial updates. (Per-row dirty runs: the panel updates
      whole lines, so rows are the useful granularity.)
- [x] Original bitmap fonts (small, bold, large) at native resolution. (Plus std; sources
      in `assets/fonts/`, `tools/fontconv.py` generates `assets/gen/fonts.c`.)
- [x] Theme system (mono + color) and a Settings toggle that switches live.
- [x] Widgets from §4, menus, alerts, title tab.
- [x] Silkscreen area with soft buttons.
- [x] Launcher (app grid) in the Palm 3.x style. Categories (popup, Edit Categories,
      App > Category) and Sort Apps (A-Z default, Z-A, newest, oldest, largest, smallest,
      by category) added 2026-11-24; categories in the card's `PDA/launcher.json`.
      Apps' own categories (built-in apps' `os_app_t.categories`, a package's manifest
      `"categories"`; standard names in `pda.h` revision 2) file apps on a fresh device;
      the user's choice wins, "App's own" undoes it, deleted names are not made again
      (2026-11-24, `docs/decisions.md`).
- **Done when:** screenshot tests of every widget pass **in both mono and color themes**,
  and the launcher opens/closes a stub app. (Done 2026-11-18 in the simulator:
  `tests/ui/{controls,fields,lists,alerts,launcher,settings}.txt`.)

### Phase 4 — Storage and core apps
- [ ] LittleFS + microSD FAT; settings store. (All written: LittleFS on internal flash,
      settings store, microSD SPI driver + FatFs with FAT/exFAT. The SD stack is tested on
      the host against a simulated card and with `fsck.fat`; LittleFS and SD are untested
      on hardware.)
- [ ] Memo Pad, To Do List, Clock/Alarms, Calculator. (Done in the simulator with
      screenshot tests; hardware check pending.)
- [ ] Date Book and Address Book with `.ics` / `.vcf`. (Done in the simulator with
      screenshot and unit tests; hardware check pending.)
- [x] Graffiti-style recognizer + on-screen keyboard. (Done in the simulator: our own
      stroke set in `ui/stroke.c`, help chart, `tests/ui/{keyboard,writing}.txt`.)
- **Done when:** each app works in sim and on hardware; data survives power loss.

### Phase 5 — USB sync and firmware update
- [ ] USB mass storage exposing the data folder. (Done in code: the microSD card is the
      drive (data moved off internal flash for speed, see `docs/decisions.md`), SD SPI at
      25 MHz with 16 KB multi-block transfers, TinyUSB composite CDC + MSC in
      `port/rp2350/usb.c`, USB Sync screen (`tests/ui/usbsync.txt`). Untested on
      hardware; target ≥ 500 KB/s PC writes, check with `sdbench` and a PC copy.)
- [ ] UF2 update flow documented; BOOTSEL pinhole works. (Documented in
      `docs/firmware-update.md`; the pinhole needs the Rev 0 board.)
- **Done when:** editing a memo on the PC shows up on the device, and vice versa.

### Phase 6 — App platform
- [x] `pda.h` v1 frozen. (2026-11-20; implemented in `os/pda_api.c`, layout and values
      guarded at compile time by `os/pda_abi.c`.)
- [x] Lua VM with sandboxed bindings; app packages (`.pda` folder: `main.lua`,
      `icon.pbm`, `manifest.json`). (Lua 5.4.7, `firmware/lua/`; API reference in
      `sdk/README.md`; torture tests in `tests/unit/test_lua.c`.)
- [x] App manager: apps in the card's `PDA/apps/` are installed (copy them there); Delete
      App removes one. (`os/pkg.c`, `tests/ui/luaapp.txt`. Done in the simulator;
      hardware check pending.)
- [x] More controls (`pda.h` revision 3, user 2026-11-26): repeat button, scroll bar,
      table, gadget, date and time selectors, slider, progress bar, stepper, tabs, bitmap,
      in C and Lua (`sdk/README.md`; example `sdk/examples/controls.pda`,
      `tests/ui/newcontrols.txt`).
- [x] Control styles and more dialogs (`pda.h` revision 8, user 2026-12-08): see Current
      focus item 8 (`sdk/examples/styles.pda`, `tests/ui/styles.txt`).
- [x] Charts, month calendars, keypads, system icons and more styles (`pda.h` revision 9,
      2026-12-08): Current focus item 8 (`sdk/examples/widgets.pda`, `tests/ui/widgets.txt`).
- [x] Ink pads, hold buttons, gauges, ratings, grids, outlines, combo fields, toolbars,
      swatches (`pda.h` revision 10, 2026-12-08): `sdk/examples/toolkit.pda`.
- [x] Scroll panes (`pda.h` revision 11, 2026-12-08): `sdk/examples/longpage.pda`.
- [x] 256 controls at once (`pda.h` revision 12, 2026-12-08; 32 before).
- [x] More styles and a number dialog (`pda.h` revision 13, 2026-12-08):
      `sdk/examples/extras.pda`.
- **Done when:** a sample Lua app installs from SD, runs, and cannot crash the OS.

### Phase 7 — Radios and IR
- [ ] RM2 Wi-Fi/BT bring-up (power-gated, on demand). (Wi-Fi done in code: `port/rp2350/radio_wifi.c`
      on pico_cyw43_arch + lwIP/FreeRTOS, its own task on core 1; Settings ▸ Wi-Fi screen
      (`apps/wifi`, `tests/ui/wifi.txt`) with scan, join, up to 8 remembered networks (`/flash/wifi.json`, 2026-12-06), and Set
      Clock over SNTP; Wi-Fi On/Off is a saved user setting (`os/net.c`), turned off
      automatically for deep sleep and back on after waking; lost connections rejoin
      by themselves; console `wifi ...`.
      Untested on hardware.) **Beaming over infrared** (2026-11-26): IrDA SIR through a
      TFDU4101, our own protocol (`docs/beam.md` "Infrared"; `os/irlink.c`, `os/irbeam.c`,
      `port/rp2350/irda_pio.c` + `irda.pio`, sim `sim/irda_fake.c`, `tests/ui/irbeam.txt`,
      `tests/unit/test_irlink.c`); 2.6 KB of SRAM, its 8 KB buffer in PSRAM. Untested on
      hardware. Bluetooth LE: BTstack (`port/rp2350/radio_bt.c`, BLE only, shares
      the chip and radio task with Wi-Fi), saved On/Off and name (`os/bt.c`), Settings ▸
      Bluetooth screen (`apps/bluetooth`), **beaming between Almanacs** (`os/beam.c`,
      protocol in `docs/beam.md`; memos, contacts, events and to-do items from each
      app's Record menu), `tests/ui/{bluetooth,beam}.txt`, console `bt ...`. Untested
      on hardware. **Wireless keyboard**: one BLE keyboard (HID over GATT, boot protocol)
      paired from Settings ▸ Bluetooth with a passkey, reconnects by itself, typing and
      arrow keys everywhere (`os/hidkey.c`, `tests/unit/test_hidkey.c`,
      `tests/ui/btkeyboard.txt`); untested on hardware. **Phone link** (PDA side): pair a
      phone from Settings ▸ Bluetooth, protocol in `docs/link.md` (`os/link.c`): clock,
      notifications (Phone app), and sync of memos, contacts, events and to-dos on the
      Phone Sync screen (`apps/phonesync`); Web Bluetooth page `phone/web/` tested against
      the simulator (`tests/web/`, `tests/ui/phone.txt`); untested on hardware. Android
      companion app: later, on another computer.
- [ ] IR Remote app: learn and replay 38 kHz codes via PIO. (Done in the simulator:
      `apps/ir`, remotes as JSON in the card's `PDA/remotes/`, NEC recognised,
      `tests/ui/ir.txt`, `tests/unit/test_ir.c`. PIO driver `port/rp2350/ir_pio.c` + `ir.pio`
      written and builds; untested on hardware. Console `irsend <hex>`.)
- **Done when:** IR learns/replays a TV remote; Wi-Fi connects and disconnects cleanly
  with sleep current unchanged afterward.

### Phase 8 — Expansion modules
- [ ] Expansion bus driver, module detection via ID EEPROM, hot-plug handling. (Done in
      the simulator: `os/exp.c`, ID layout and connector in `docs/expansion.md`,
      `tools/mkmodid.py`, `tests/ui/expansion.txt`, `tests/unit/test_exp.c`. Board driver
      `drivers/modules_conn.c` written and builds; untested on hardware, and EXP_3V3 needs the
      Phase 1 TCA8418 driver.)
- [ ] Meshtastic module (XIAO nRF52840 + Wio-SX1262) + PDA Meshtastic client app over UART.
      (PDA side done in the simulator: our own bridge protocol `docs/meshtastic.md`
      (`os/mesh_proto.c`), service `os/mesh.c` (texts saved to the card's
      `PDA/mesh/messages.jsonl`, alerts, nodes), client `apps/mesh`, fake module
      `sim/mesh_fake.c`, `tests/ui/mesh.txt`, `tests/unit/test_mesh.c`. The module's
      bridge firmware is still to be written (`modules/meshtastic/`), on another computer.)
- [ ] **Environment Sensor module** (product 0x0004; SHT4x + BME280 + optional SCD41 on
      the expansion I2C; plan adopted by the user 2026-12-01, `docs/decisions.md`): our
      drivers `third_party/{sht4x,bme280,scd4x}-driver` (public repos), `hal_exp_i2c()` /
      `exp_i2c()`, `os/envsense.c`, the **Air** app (`apps/air`: readings, pressure
      trend, CO2, day/week graph, `PDA/air.csv` every 15 min while open; renamed from
      Weather, which is kept for the forecast app: Current focus item 7), sim module
      `sim/env_fake.c` (`exp insert env|env-basic`, `env temp ...`), `tests/ui/air.txt`,
      `tests/unit/test_{air,sht4x,bme280,scd4x}.c`. Done in the simulator; not yet:
      the module's schematic, logging while closed (needs an OS background timer + RTC
      wake, Phase 2), the SCD41's sleep current measured. Untested on hardware.
- [ ] Camera + QR, GPS, the keyboard sled, the audio module, the Maker module, the
      thermal camera, the fingerprint reader and the cellular module (done in the
      simulator, 2026-12-05/07, cellular in `docs/cellular.md`: `docs/camera.md`,
      `docs/gps.md`, `docs/keyboard.md`, `docs/audio.md`, `docs/maker.md`,
      `docs/thermal.md`, `docs/fingerprint.md`; the Maker brought the module API for apps,
      `pda.h` revision 7). The sled's chip bring-up is a
      checklist in `docs/keyboard.md` ("Bring-up checklist"). **Module ideas** (2026-12-01, plan
      adopted by the user the same day): `docs/modules.md`: camera + QR scanner (XIAO ESP32S3
      Sense; Camera, Photos, a QR service for Wi-Fi/contacts/events/memos/app installs),
      GPS, environment sensors, keyboard sled, audio, thermal camera, fingerprint, maker,
      cellular; with the shared OS work and the decisions to ask about first.
- **Done when:** plugging in the Meshtastic module launches the client; messages send and
  receive; unplugging is handled gracefully.

### Phase 9 — Custom hardware (see §10 for the PCB workflow)
- [ ] **Rev 0 carrier board:** Pico Plus 2 W soldered on as a module, plus all peripherals.
- [ ] Enclosure modeled around the Rev 0 KiCad STEP export; 3D-printed test fits.
- [ ] Bring-up on Rev 0; re-measure power.
- [ ] **Rev 1 main board:** bare RP2350 + RM2 + flash + PSRAM, 4-layer.
- [ ] Bring-up on Rev 1; re-measure power; final enclosure.
- **Done when:** the full device runs from its own battery on Rev 1 with sleep current
  ≤ 0.3 mA.

### Phase 10 — Native apps: C and Rust (user, 2026-11-26: Rust native first)
- When this needs `pda.h` v2 anyway, add the app's categories to `pda_app_t` too (agreed
  with the user 2026-11-24); until then native apps, like Lua apps, declare them in
  their manifest.
- [x] Native loader (2026-11-26, user's choices: a flat binary + function table, and
      `pda_malloc` in pda.h revision 4; `docs/decisions.md`): `app.bin` (`pda_native.h`:
      the image linked at address 0 with `--emit-relocs`, fixups for address words and
      Thumb MOVT, 64 KB load alignment when MOVT is used) loaded into the app heap
      (`os/native_bin.c`, `os/native_rt.c`, `port/common/native.c`, untested on hardware);
      the function table generated from pda.h in the append-only order of
      `sdk/native/pda_api.list` (`tools/pdaapi.py`); the simulator dlopens a private copy
      of `app.so` (the same source for the PC). Build: `sdk/native/pda_app.cmake`,
      `pda_app.ld`, `tools/mkpdabin.py`, `tools/pdabuild.sh`.
- [x] **Rust** (2026-11-26): the Almanac Rust SDK, its own repo `../Almanac-Rust` (os/ as
      a submodule): `pda-sys` (bindgen types + the table), the safe `pda` crate (App
      trait, `pda::app!`, controls, files...; pda_malloc allocator and a panic handler on
      the device, caught panics in the simulator), `cargo-pda` (`build --sim|--device`,
      `new`), Tally in Rust matching the Lua Tally's pictures (`tests/run.sh`). rustup is
      in `~/.rustup` / `~/.cargo` (the distribution's `/usr/bin/cargo` has no device
      target).
- [x] C template and example (2026-11-26): `sdk/templates/c`, `sdk/examples/tally-c.pda`
      (`tests/ui/tallyc.txt`: the same pictures as the Lua Tally). **Hedgerow** (2026-11-26),
      an original maze game in Rust (`../Almanac-Rust/examples/hedgerow.pda`), with a
      step-by-step guide in that repo's `docs/` ("Making a Game in Rust", user's choice:
      kept in the Rust repo, linked from `sdk/docs/src/native.md`). Almanac Studio makes
      and builds C and Rust projects (Phase 14). WebAssembly (e.g. WAMR) stays a later
      option.
- Native apps on the device: untested until the board arrives (XIP/PSRAM execution, the
      cache after loading code, the FPU; `port/common/native.c`).

### Phase 13 — Developer documentation (user, 2026-11-26)
- [ ] A doc site in `sdk/docs/` (Markdown built with mdBook, a build tool only): getting
      started, a first-app tutorial, events and the app's life, every control with
      simulator screenshots (generated by the screenshot tests, never by hand), drawing,
      files and storage, design guidelines (240 × 240 forms, anchors, mono first, Palm-like
      but original), packaging and installing, native C/Rust apps when Phase 10 lands.
      `sdk/README.md` stays the API reference it links to.
      (**Started 2026-11-26:** "Making Apps for Almanac", `sdk/docs/` (its README has the
      rules), all chapters above written in a first version (the native chapter rewritten
      when native apps landed, 2026-11-26); code quoted from tested examples by mdBook anchors (new tutorial app
      `sdk/examples/tally.pda`, `tests/ui/tally.txt`; Controls example gained a Basics
      tab); screenshots cropped from test references by `tools/docimages.py`
      (`sdk/docs/images.txt`, ctest `docs.images`); build `tools/docs.sh`. Builds clean
      with mdBook 0.5.4 (2026-11-26); pages checked in a browser. An "Almanac Studio" chapter (2026-11-26). 2026-12-01: "Control reference"
      (`control-fields.md`: every field, default and value of every control, checked
      against `firmware/lua/lua_pda.c`) and "Testing your app" (`testing.md`, quoting
      `sdk/examples/tests/tally.txt`, an app maker's test kept beside the app with its
      own `ref/`, ctest `sdk.example_test`; `copydir` now looks next to the script
      first). Still to do: review by a new reader.)

### Phase 14 — Almanac Studio, the app-making tool (user, 2026-11-26)
Like GB Studio or an IDE for this device. **Qt 6, C++, Linux/Windows/macOS, its own
repository** (`../Almanac-Studio`), like Almanac Desktop; never in this repo.
- [x] The simulator as a library (`os/`, `ui/`, `apps/`, `lua/` and a HAL that draws into
      a buffer instead of SDL), so Studio runs apps exactly as the device does, with the
      simulator's controls (time, battery, power source, NFC/IR fakes, panels).
      (Done 2026-11-26: `sim/simlib.h` + `pda_simlib`; the SDL window moved to
      `sim/front_sdl.c` behind `sim_front_t`, the HAL is `sim/hal_sim.c`, the boot loop
      `sim/boot.c`; the simulator's fakes through `simlib_command()` (script commands);
      `tests/unit/test_simlib.c`.)
- [ ] **First version done 2026-11-26** (`../Almanac-Studio`, its CLAUDE.md and README;
      `docs/decisions.md`): projects as `.pda` packages (template, open, SDK examples),
      Lua editor with highlighting and `pda.*` completion, Run / Restart / Stop on the
      embedded device with a syntax check first, console with clickable errors (file and
      line), simulator commands, panel and color, erase the device; tests run Tally and a
      failing app. Then (2026-11-26) icon editor, App Details (manifest), Check Package
      (the device's package rules) and Install to Card; then the **form designer**: forms
      are generated Lua (`forms/<name>.lua`, user's choice 2026-11-26, no new format or
      API; `docs/decisions.md`), shown live as the device draws them; then the
      **debugger** (breakpoints, stepping, call stack, variables) through
      `sim/debug.c` and the Lua runtime's line hook (unset on the device); then the
      designer's image control (bitmap editor, bits as hex in the generated Lua),
      several controls at once (align, same size, spread), and the Phase 13 guide in a
      Studio tab (read from `sdk/docs`, F1 on a `pda.*` call). Studio reads the guide's
      Markdown itself, so keep `sdk/docs/README.md`'s conventions or update Studio's
      `guide.cpp` with them.
      A forms file format, if the designer needs one, is a file format change: ask first.
- [x] A window like Godot's editor (user, 2026-12-11; Studio 0.7): a dark theme (Light
      as a choice), workspaces (Design, Script, Device, Guide), movable docks (Files,
      Scene, Controls, Inspector, Output, Problems, Debugger, Device), live Problems,
      Project Settings on one page, and a Project Manager start screen. Studio's
      CLAUDE.md "UI redesign".
- [x] Round 2 (user, 2026-12-11): Terminal and Device Shell tabs beside Output and
      Problems (`simlib_shell`); forms for C, Lua and Rust (`forms/<name>.form` plus
      generated code and handlers; `docs/decisions.md` 2026-12-11); code help over LSP
      (clangd, rust-analyzer); a test recorder and Tests tab (`simlib_run_script`, the
      SDK's script format); example previews from the screenshot tests; Find/Replace,
      Find in Files and a command palette; Help ▸ Build Tools; Copy Again, designer
      zoom, device screenshots. Studio's CLAUDE.md "Round 2".
- [x] Plugins for Studio, phases 1 to 4 (user, 2026-12-11): Lua in a sandbox plus helper
      programs; made in Studio itself (a Plugin project, Run loads it, tests, three
      examples). The guide's chapter is `sdk/docs/src/studio-plugins.md`: keep it in step
      with Studio's `docs/plugins.md`. Shared through the store (phase 4: `"kind":
      "plugin"`, `docs/store.md`; `../Almanac-Store`; Studio's Browse tab). Selling waits.
- [x] AI help (user, 2026-12-11; Studio's `docs/ai.md`): the tool server for AI programs (MCP,
      2026-12-11), then the **AI panel** (2026-12-12): a chat about the open project whose AI is a
      plugin (`studio.ai_provider`; Studio names no AI), changes to accept, usage and a monthly
      limit, `.aiignore`, Ask AI on problems, failed checks and forms. The guide's chapter is
      `sdk/docs/src/ai-providers.md`: keep it in step with Studio's `src/pluginai.cpp`. Tested
      with a pretend service only.
- [ ] Downloads (2026-12-14): an AppImage, a Windows installer and zip and a macOS disk image, made and
      started by every CI run (Studio's `packaging/`). An installed Studio has a copy of `sdk/`,
      `tests/ui/` and three of `tools/` beside it and sets `PDA_SIM_ROOT` (`sim_root_dir()`): a new file
      that Studio or the simulator reads while running must be in its `packaging/files.sh`. Unsigned;
      no release yet (the user decides).
- [x] C and Rust projects (2026-11-26, Phase 10): File ▸ New Project ▸ Language, Run builds
      with `tools/pdabuild.sh` first (errors open at their line), Install to Card builds
      `app.bin` and installs only what the device needs.

### Phase 4c — OS gaps (simulator first)
- [x] **Find**: the Find soft button searches memos, contacts, events and to-dos (and
      later Lua apps that opt in); results list, tap one to open it in its app.
      (Done 2026-11-22 in the simulator: `os/find.c` registry, results screen
      `apps/find`, `ui_prompt()` dialog, `tests/ui/find.txt`. Lua apps: not yet.)
- [x] **Auto-off / power manager logic** (software half of Phase 2): idle timer, Settings
      "Auto-off after 1/2/3 min", sleep on the power button, wake on tap, button, alarm,
      module INT; never during USB sync, a phone-link session or an active beam
      (`docs/link.md`). Simulated sleep logged with `--power-log`.
      (Done 2026-11-22 in the simulator: `os_power_off()` / auto-off in `os/os.c`,
      `hal_power_off()` + `hal_power_resume()` (the app to reopen and the alarm slots,
      incl. a snooze, kept in retained RAM), Settings ▸ Power ▸ Auto-off, `OS_APP_STAY_AWAKE`,
      `tests/ui/autooff.txt`, script `power state on|off`. **Board:** `hal_power_can_off()`
      returns false until the wake pins (PENIRQ, keypad INT, RTC INT) are in `pins.h` and
      set up as powman wake sources, so a bare board stays on.)
- [x] **Private records**: a password in Settings; mark memos/contacts/events/to-dos
      private; Show / Hide / Mask private records.
      (Done 2026-11-22 in the simulator, file formats agreed with the user: `os/priv.c`,
      `os/sha256.c`, Security app in the launcher (`apps/security`; like the IIIxe, not a
      Settings row), "Private" check box in each edit screen, masked/hidden rows, Find
      skips them, `ui_prompt_secret()`, `tests/ui/private.txt`, `tests/unit/test_priv.c`.)
- **Done when:** each has screenshot tests in mono and color, and Find + auto-off work
  on the bare Pico Plus 2 W where possible.

### Phase 4d — More built-in and Lua apps (original designs only, §9)
- [x] Sketch Pad: freehand drawing notes with the stylus, saved as images on the card.
      (Done 2026-11-22 in the simulator: `apps/sketch`, PNG files in the card's
      `PDA/sketches/` (format in `docs/decisions.md`), fine/bold pens, eraser, ink color in
      color mode, `tests/ui/sketch.txt`, `tests/unit/test_sketch.c`.)
- [x] A game in Lua (an original puzzle or a generic card game; not a copy of a specific
      game), doubling as an SDK example. (Done 2026-11-22: **Tiles**, a sliding-tile
      puzzle (traditional, public domain), `sdk/examples/tiles.pda`, `tests/ui/tiles.txt`.
      Installed by copying to the card like any Lua app.)
- [x] Expenses (date, amount, category; CSV export). (Done 2026-11-22 in the simulator:
      `apps/expense`, data in the card's `PDA/expenses.csv` (format in `expense_db.h` and
      `docs/decisions.md`), Export writes the period shown to `PDA/export/`,
      `tests/ui/expense.txt`, `tests/unit/test_expense.c`.)
- [x] Reader: long `.txt` / `.md` files from the card with bookmarks. (Done 2026-11-22 in
      the simulator: `apps/reader`, books in the card's `PDA/books/`, place and bookmarks in
      `PDA/books/bookmarks/<book>.json`, reads a few KB at a time (new `hal_fs_seek`),
      `tests/ui/reader.txt`, `tests/unit/test_reader.c`.) EPUB and HTML books added
      2026-12-05 (user): converted once to text in `PDA/books/.cache/`, chapters from the
      contents, our own `os/inflate.c` + `os/zip.c`; `docs/reader.md`, `tests/ui/epub.txt`,
      `tests/unit/test_book.c`.
- [x] World Clock (uses `os/tz.c`). (Done 2026-11-22 in the simulator: `apps/worldclock`,
      home plus four cities chosen from the built-in zones, saved as `wclock.1`..`4`,
      `tests/ui/worldclock.txt`.)
- [x] Unit converter (Lua, SDK example). (Done 2026-11-22: **Units**,
      `sdk/examples/units.pda`, `tests/ui/units.txt`.)
- **Done when:** each app has screenshot tests in mono and color.

### Phase 12 — NFC and wireless charging (agreed with the user 2026-11-24)
Internal, not modules. Decisions in `docs/decisions.md` (2026-11-24).
- [ ] NFC layer: HAL (`hal_nfc_*`), simulated NFC in the sim (fake tags and readers),
      tag model, NDEF, reading/writing NTAG/Ultralight, Type 4, MIFARE Classic with known
      keys, info for secure cards; emulation (the same responder code runs the sim's
      fake tags). Saved tags: `<name>.bin` + `<name>.json` in the card's `PDA/nfc/`.
      (Done 2026-11-24/25 in the simulator except MIFARE Classic's sectors (Crypto-1,
      from the paper): `os/{ndef,nfc_tag,nfc_emu,nfc_read,nfc_file}.c`, `sim/nfc_fake.c`,
      script `nfc tag|away|written|phone`, `tests/unit/test_nfc.c`.)
- [ ] NFC app: read, show, save, write, emulate saved tags. (Done 2026-11-25 in the
      simulator: `apps/nfc`, Utilities; acts as a saved tag read-only; writes links, text
      or a copy; `tests/ui/nfc.txt`. Untested on hardware.)
- [ ] Beam over NFC: small records straight over NFC (one device acts as a tag), bigger
      ones hand over to Bluetooth.
      (Done 2026-11-25 in the simulator: `os/nfcbeam.c`, each device acts as a writable
      "beam inbox" tag while on; beams up to 2 KB are written into it, bigger ones go
      over Bluetooth to the address in the inbox; Beam's dialog does both; protocol in
      `docs/beam.md`; `tests/ui/nfcbeam.txt`. Listening while on must be measured on
      hardware (§3 rule 7).)
- [ ] Settings: "Wake on NFC tap" (off by default); wireless charging status.
      (Done 2026-11-25 in the simulator: Settings ▸ NFC "Wake on tap" (`nfc.wake`, armed by
      the OS when turning off) and the power line under Auto-off; `hal_power_source()` +
      `EVT_POWER`, the pad and USB wake it; script `power source`, `tests/ui/power.txt`.
      Board: `drivers/power_bq25185.c` since 2026-11-26 (Phase 1), untested on hardware.)
- [ ] MIFARE Classic: read sectors with known keys (Crypto-1 from the published paper,
      no key cracking). (Done 2026-11-25 in the simulator: `os/mifare.c`, default keys
      plus the user's `PDA/nfc/keys.txt`, read into the NFC app; the sim emulates a Classic
      card (`sim/nfc_fake.c`) so the reader is tested against the cipher; cipher checked
      against the published trace and an end-to-end read in `tests/unit/test_nfc.c`,
      `tests/ui/nfc.txt`. Untested on real cards.)
- [ ] ST25R3916B driver (our own, from the datasheet); pins once the schematic has them
      (ask first, §6). Untested on hardware until the parts arrive. **Bring-up plan written
      2026-11-25 (user chose "driver plan only"): `docs/nfc-driver.md`** — SPI protocol,
      power-up, RF framing (the parity-pass-through mode MIFARE needs), card emulation,
      wake-up mode, IRQs, the `hal_nfc_*` mapping, and what must be verified against the
      datasheet first. (2026-11-25: the datasheet DS13541 Rev 8 was obtained and the
      driver's foundation written and host-tested. The driver is its own MIT-licensed repo
      (github.com/BatteryJuice4/st25r3916b-driver), vendored here as the submodule
      `third_party/st25r3916b-driver`: `include/st25r3916_regs.h` (full register map, commands,
      SPI framing from the datasheet) and `{include,src}/st25r3916.{h,c}` (a transport-injected
      core: register/FIFO/interrupt/command access and `st25r3916_probe()`, no Pico SDK or
      pins, tested by `tests/unit/test_st25r3916.c`). Change the driver upstream and move the
      submodule forward, not in place. The **NFC-A reader RF flows are written and host-tested**
      (2026-11-25): `st25r3916_field_on`/`field_off` (power-up, oscillator, regulators,
      field-on with guard time), `st25r3916_transceive` (FIFO TX/RX with CRC/parity/anticollision
      framing), `st25r3916_nfca_request`/`nfca_select` (REQA/WUPA + the anticollision/SELECT
      cascade → UID/ATQA/SAK), and **NFC-A card emulation** `st25r3916_listen_start`/`poll`/
      `respond`/`stop` (chip answers REQA/anticollision/SELECT from PT_Memory, host handles the
      higher-layer frames), and **wake-up mode** `st25r3916_wakeup_start`/`cause`/`stop`
      (low-power tag detection by periodic amplitude/phase measurement — the mechanism behind
      "Wake on NFC tap"), with the unit test's fake card, fake reader and measurement commands.
      There is also an **analog-config table** (`set_analog_config`/`apply_analog_config`): the
      RF flows apply a board-supplied `{event,reg,mask,value,space}` table at each event, so our
      antenna's receiver/modulation values go in `drivers/nfc_st25r3916.c`, not the shared driver.
      **Multi-card collision resolution** (bit-by-bit anticollision, `collided` flag) and
      `st25r3916_nfca_halt` (HLTA, to find each card in turn) were added 2026-11-25.
      **Other protocols** (2026-11-25): `field_on_tech`/`set_tech` (A/B up to 848 kbit/s,
      FeliCa 212/424), ISO 14443-B (`nfcb_poll`/`attrib`/`halt`), FeliCa (`nfcf_poll`) and
      ISO 15693 (`nfcv_inventory`/`transceive`, coded by the driver in stream mode); the
      assumptions to check on a chip are in the driver's README.
      **Board file** (2026-11-25): `drivers/nfc_st25r3916.c` implements `hal_nfc_*` on the driver
      (pins above, load-switched, IRQ semaphore, listen task, wake-on-tap hooks for Phase 2's
      power-off); without a chip it reports none, as before. Still to come: the board's own
      analog values for our antenna (tuned on hardware), and calling the wake hooks once
      turning off works (Phase 2).)
- **Done when:** on hardware, the app reads, writes, saves and emulates a tag a phone can
  read; a memo beams over NFC; the device charges on a pad; sleep current with wake on
  NFC tap is measured and logged.

### Phase 11 — Desktop companion app ("Almanac Desktop"; like JPilot)
Decided 2026-11-22 (`docs/decisions.md`): **Qt 6, C++**, one code base for Linux,
Windows and macOS. **Not Electron** (user's choice). Not Tauri: its
desktop webviews have no Web Bluetooth, so it would need native BLE code anyway.
- **Its own repository** (user, 2026-11-24): `../Almanac-Desktop`
  (github.com/BatteryJuice4/Almanac-Desktop, public since 2026-12-01), with
  its own CLAUDE.md, README and build. It pulls this repo in as a git submodule (`os/`),
  pinned to a commit, and builds the shared sources listed in `firmware/shared.cmake`.
  Keep the device OS and the desktop app in separate repos; never add desktop code here.
- Reuses the firmware's own C file-format code (`os/vtext.c`, `os/json.c`, the apps'
  `*_db.c`) so the PC and the device always agree on `.ics` / `.vcf` / `.md` / `.json`.
  That shared code must stay free of Pico SDK and UI dependencies. After changing it or a
  file format, move the desktop repo's `os` submodule forward and run its tests.
- Bluetooth sync uses Qt Bluetooth and the existing PDA Link protocol (`docs/link.md`).
- Qt is LGPLv3: link it dynamically, record it in `docs/third-party.md` and
  `docs/licensing.md` before shipping.
- Windows and macOS are built and tested by the desktop repo's GitHub Actions (since
  2026-12-01, which also makes and starts what people
  download, since 2026-12-12). `sim/fs_posix.c` builds with MinGW: keep it portable
  (no `fstatat`/`d_type`; rename replaces and remove takes empty folders on Windows too).
  Only Linux builds here. Qt dev packages need a few hundred MB:
  check free disk space first (the project drive had ~1.8 GB free on 2026-11-22).
- [x] Stable record IDs and change times (§8.4, approved 2026-11-22). (Done 2026-11-24 on
      the device side: `os/recid.c`; vCard UID + REV, iCalendar UID + LAST-MODIFIED/DTSTAMP,
      to-do `"id"` + `"changed"`, memos by file name and file time; `docs/decisions.md`.
      The To Do limit went from 100 to 1,000 items.)
- [ ] View and edit calendar, contacts, memos and to-dos from a folder or a mounted card.
      (First version done on Linux 2026-11-24: Qt 6 Widgets, one tab per app on the
      device's own `*_db.c` code, saves straight to the card; the desktop repo's README.
      Windows/macOS builds on CI since 2026-12-01. Repeats, alarms, undo, search in
      everything, the sync's changes shown first, Studio's look: 2026-12-12.)
- [x] The card's sketches, photos and books (2026-12-14): looking, copying out, adding books.
- [ ] Two-way sync over USB (card as a drive), keeping both copies on a conflict.
      (Done on Linux 2026-11-24: File ▸ Sync with Card, `src/sync.cpp` in the desktop
      repo, a merge on the first sync, `tests/test_sync.cpp`; checked when the device's USB drive
      works on hardware.)
- [x] Backup and restore of the card's `PDA/` folder. (Done on Linux 2026-11-24: dated
      plain-folder backups on the PC, restore backs the card up first and swaps the copy
      in only when complete; `src/backup.cpp` in the desktop repo.)
- [x] Install Lua apps (`.pda`) and firmware updates (UF2). (Done on Linux 2026-11-24:
      Apps on Card (list, install, delete with the device's `pkg.c`) and Update Firmware
      (UF2 checked, copied to the RP2350 boot drive); the copy to a real device is untested.)
- [x] Sync over Bluetooth LE (PDA Link). (Done 2026-11-24: File ▸ Sync over Bluetooth,
      `src/linksync.cpp` in the desktop repo, tested against `pda-sim`'s TCP bridge;
      untested with real Bluetooth hardware. Memos now keep their private mark over the
      link, `docs/decisions.md`.)
- [x] Import / export for Google, Outlook, Thunderbird (standard files). (Done 2026-11-24:
      File ▸ Import / Export, `src/transfer.cpp` in the desktop repo: .ics events and
      tasks, .vcf, CSV from each program, Outlook CSV out, memos as text files.)
- **Done when:** a memo, contact, event and to-do edited on each side ends up on both
  after a sync, on Linux, Windows and macOS.

---

## 8. Open decisions

Record the outcome in `docs/decisions.md` when resolved.

1. **Display lighting:** decided 2026-11-26 (below and `docs/decisions.md`); still open:
   whether a seller's ready-made front-lit LS044Q7DH01 is usable (specs, LED tail), and
   the LED part and current, at the Rev 0 schematic.
2. **Record IDs for two-way sync (Phase 11; a file format change, ask first).** Events
   already have UIDs; contacts and to-dos do not. Proposal: add the standard vCard `UID`
   and an `"id"` to each to-do, plus a last-changed time on every record; old files load
   and gain IDs on their next save. Memos are identified by file name.
   **Approved by the user 2026-11-22**; **built 2026-11-24** (Phase 11, first item).
3. **NFC antenna and Qi coil** (Phase 12): placement decided 2026-11-26 (below); still
   open: the Qi receiver part, the induced-voltage check and NFC protection near the
   coil, and the NFC/Qi pins in `pins.h`.
4. **The final board's chip** (reopened by the user 2026-12-11: the RP2350 may be too slow).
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

---

## 10. Hardware / PCB workflow

### Tools
- **KiCad 10** (KiCad 9 acceptable) with `kicad-cli` on PATH. Host is Linux.
- **kicad-happy** Claude Code plugin for design review (schematic analysis, PCB review,
  EMC pre-compliance, BOM, fab release gate).
- **Freerouting** for non-critical nets only.
- Edit KiCad files directly and verify with `kicad-cli`. Do not rely on MCP editing tools.

### Two-revision plan
- **Rev 0 — carrier board (2-layer OK).** A Pimoroni Pico Plus 2 W is soldered on as a
  module (castellated pads; check its footprint and height first), so the RP2350 power,
  flash, PSRAM, crystal, USB, and radio layout are already proven. The carrier holds the display connector, touch, TCA8418 keypad, RTC,
  charger, buck-boost, battery divider, microSD, IR, buzzer, vibration motor, and
  expansion connector.
  Purpose: validate the peripheral circuits, power gating, sleep current, and enclosure.
- **Rev 1 — full main board (4-layer).** Bare RP2350B + RM2 + W25Q128 flash + APS6404L
  PSRAM, buttons on direct GPIO with a diode-OR wake line, production display. Start from Raspberry Pi's published RP2350 reference/minimal design and copy its
  layout for the core-voltage regulator, crystal, flash, and USB as closely as possible.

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
