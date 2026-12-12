# Running Almanac on other devices

The guide for moving Almanac to another device or chip, and the plan behind it (asked for by the
user 2026-12-11, questions answered 2026-12-12):

1. The OS will be open source, so moving it to another chip or device should be as easy as
   reasonably possible: for other people's devices and for our own later ones.
2. A device says which parts it has: display, NFC, Wi-Fi, and also what today only comes as a
   module (Meshtastic, camera, microphone, GPS...).
3. An app asks the OS for what it needs, and gets it from a built-in part or from a module,
   whichever is there, without caring which.
4. On the RP2350B: more use of the second core, and a higher clock only when it is needed.

Sections 1 and 2 are built (2026-12-12). Everything runs in the simulator and in tests on a PC;
**nothing has run on a real board yet**. Section 3 waits for the Rev 0 board.

## 1. Three layers

| Layer | Folder | Says | Written by |
|---|---|---|---|
| Chip | `firmware/port/<chip>/` | how this chip does I2C, SPI, UART, timers, sleep, flash | who brings a new chip |
| Part | `firmware/drivers/`, `third_party/` | how a part works (a display, a clock, NFC), on any chip | who adds a new part |
| Device | `firmware/devices/<name>/` | which chip and parts, on which pins | anyone who builds a device |

Two headers hold them together:

- **`hal/hal.h`**: what the OS asks for ("draw these lines", "is the pen down"). The parts
  answer it. What a device doesn't have is answered by `hal/absent/`, so nothing is missing.
- **`hal/port.h`**: what a chip can do ("send these bytes", "tell me when this pin falls"). It is
  the whole job of a port: about 60 small functions. The parts are written on top of it and
  include no SDK header.

Code that is the same on every chip but not the OS itself is in `port/common/`: starting up,
the console, finding the parts, turning off, the big buffers. The simulator is not a device in
this sense: it answers `hal.h` itself (`sim/hal_sim.c`).

### A new device (known chip, known parts): one folder

1. Copy `firmware/devices/template/` and give it the device's name. (It can also live outside
   this repository: `-DPDA_DEVICE=/full/path/to/mydevice`.)
2. **`device.cmake`**: the chip, and the list of parts it has:

   ```cmake
   set(PDA_CHIP rp2350)
   set(PDA_CHIP_BOARD pimoroni_pico_plus2_w_rp2350)
   set(PDA_DEVICE_PSRAM_MB 8)
   set(PDA_PARTS card_sd keys_gpio touch_tsc2007 radio_cyw43 usb_tinyusb native_arm)
   ```
3. **`pins.h`**: how it is wired, the only place with pin numbers. The top of each part's file says
   which names it needs; `devices/rev0/pins.h` has one of everything.
4. Build it, load it, and open its console (USB or serial):

   ```bash
   cmake -S firmware -B build-mine -G Ninja -DPDA_DEVICE=mine && cmake --build build-mine
   ```

   `status` lists the parts and whether each one answered. `check` runs the **port check**
   (`os/portcheck.c`): time, clock, random numbers, memory, files on the flash and the card,
   display, battery. The same check is in the hidden Hardware Test app (`app hwtest`, then
   Check), which also shows the pen, buttons and wheel for a person to judge.

A part that can't be asked whether it is there, on a board that may not be attached, is started
only if another part was found: `set(PDA_PART_NEEDS_light_pwm keys_tca8418)`.

The parts there are now:

| Part | Brings | |
|---|---|---|
| `lcd_sharp` | display | Sharp memory LCDs (LS044Q7DH01 and relatives) |
| `touch_tsc2007` | touch | resistive touch, TI TSC2007 |
| `clock_rv3032` | clock | Micro Crystal RV-3032-C7; without one the time counts from the start |
| `keys_gpio` | buttons | each on a pin of its own |
| `keys_tca8418` | buttons | a matrix on a TI TCA8418, and its spare pins for other parts |
| `power_bq25185` | battery, charger | TI BQ25185 and a battery divider |
| `light_pwm`, `wheel_adc` | light, brightness wheel | |
| `nfc_st25r3916` | NFC | ST ST25R3916B |
| `card_sd` | the card | microSD over SPI |
| `modules_conn` | the expansion connector | `docs/expansion.md` |
| `parts_serial` | a built-in GPS, modem, sensor... | section 2 |
| `native_arm` | native apps | chips with an Arm Cortex-M33 |
| `radio_cyw43`, `usb_tinyusb`, `ir_pio`, `irda_pio` | Wi-Fi and Bluetooth, USB, infrared | only on the `rp2350` port |

**Buttons, screen and size.** The OS reads the display's size from the part and lays itself out
for it. A screen bigger than 240 x 400 also needs `HAL_LCD_MAX_WIDTH`/`_HEIGHT` raised for the
build. No button is needed at all if there is touch.

### A new part (a chip nobody has written yet): one file

1. `firmware/drivers/<group>_<chip>.c`, using `hal/port.h` only. It writes the group of `hal.h`
   functions it brings (the `hal/absent/<group>.c` file shows which), and ends with
   `const drv_t drv_<name> = {"clock (XY123)", start};` (`drivers/drv.h`).
2. `start()` looks for the chip and returns `DRV_PRESENT`, `DRV_MISSING`, or `DRV_UNSEEN` if it
   can't be asked. A missing part must never stop the rest.
3. If it can wake the device, `drv_wake_line()`. If it must do something before the device
   turns off, `drv_before_off()`.
4. One `pda_part(...)` line in `firmware/parts.cmake`.
5. A test in `tests/port/test_port.c`: the PC port there (`port_fake.c`) has pins, an I2C bus,
   an SD card and serial ports, so the part's own code runs against a simulated chip.

Chip drivers that are useful elsewhere too go in a repository of their own (MIT), and the
part's file is the glue (`docs/decisions.md` 2026-11-25).

### A new chip: one folder

What the chip must have:

- A real-time kernel with tasks (FreeRTOS is what the RP2350 port uses).
- About **350 KB of fast RAM** for the OS (the Rev 0 build with Wi-Fi, Bluetooth and USB uses
  360 KB; the template without the radio uses less), and **8 MB or more of big memory** (PSRAM).
- 4 MB of flash (Rev 0's firmware is 2.9 MB, and `/flash` wants about 1 MB more).
- A 32-bit processor of about 100 MHz or more, with interrupts on its pins.

Then:

1. Copy `firmware/port/template/`. It has every function of `port.h`, doing nothing, numbered in
   the order that gets something working soonest: the console, then time and tasks (now the boot
   log, `status` and `check` work), memory, flash, pins and I2C, the display's bus, SPI, serial
   ports, analog, and turning off last.
2. `port_cfg.h`: the chip's name, where big memory is, and the size of the OS's stack.
3. `sdk.cmake` and `port.cmake`: the compiler, the SDK and its libraries. With an SDK that has its
   own build system (ESP-IDF, Zephyr), include `firmware/shared.cmake`, `firmware/parts.cmake` and
   the device's `device.cmake` from a component there, call `pda_device(<name> <folder>)`, and
   hand `PDA_SHARED_SOURCES`, `PDA_DEVICE_SOURCES`, the include folders and the definitions to it.
4. `parts.cmake`: what only this chip can have (its own radio, USB).
5. A device folder with that chip, few parts at first. Add one part at a time, and run `check`
   after each.

Things the RP2350 port taught us:

- **One core for interrupts.** On a chip with two cores, start the port's tasks on the core that
  handles the pins' interrupts. A task that turns an interrupt on from the other core may never
  hear from it.
- `port_flash_write` must stop everything that runs from the same flash.
- The addresses a module may not use on the shared I2C bus are in `os/exp.c`
  (`exp_i2c_reserved`); a device with other chips on that bus adds them there.
- Bluetooth: BTstack's licence covers the RM2 with Raspberry Pi's chips only
  (`docs/licensing.md`), so another chip needs another Bluetooth part.

### HAL versions

`HAL_VERSION` in `hal/port.h` goes up when a port or a part outside this repository has
something to change. A port says in its `port_cfg.h` which one it was written for, and doesn't
build with another, so nothing changes silently.

| Version | Date | What a port must do |
|---|---|---|
| 1 | 2026-12-12 | the first |

### What checks it

- CI builds every device in `firmware/devices/`.
- `port_template` (the simulator's build): every chip-neutral part, `port/common/` and the whole
  OS linked with the template port on a PC. If `port.h` gains a function the template lacks, or a
  part uses something of an SDK's, it fails.
- `unit.test_port`, `unit.test_port_boot`: the parts against simulated chips, then the whole
  firmware from its start, driven over its console.

## 2. Features: what a device can do, wherever it comes from

A **feature** is something an app can use: `wifi`, `bluetooth`, `nfc`, `ir`, `irda`, `location`,
`camera`, `microphone`, `speaker`, `mesh`, `cellular`, `climate`, `thermal`, `fingerprint`,
`keyboard`, `vibration`, `light`, `color`. The OS keeps for each one:

| | Example |
|---|---|
| not here | no GPS built in, no module in |
| built in | a GPS chip on a UART of the board |
| from a module | the GPS module is plugged in |

- The services stop asking for a product number. They ask for a **provider** of their feature,
  which brings a link to talk over (the module's UART, or a UART on the board). The GPS code
  stays the same either way.
- Apps name what they use in the manifest, and ask at run time:

```json
"uses": {"location": "needed", "camera": "optional"}
```
```lua
if pda.feature("location") then ... end   -- nil, "built-in" or "module"
function feature(name, where) ... end     -- a module came or went
```

- The Store, the launcher's Info and Studio's Check Package show it: "Needs a camera".
- Studio and the simulator can run an app on a device with any set of features.
- This changes the public API (a new `pda.h` revision, added only) and the manifest.

The user's answers (2026-12-12):

- Both there: the **module** is used, unless the user chose the built-in one in Settings ▸
  Options ▸ Parts (kept as the setting `part.<feature>`).
- A needed one missing: the app opens all the same, and the OS says what to plug in (or that
  this device has none). The Store will show it before installing.
- **As few requirements as possible.** Later devices may have a much bigger screen, fewer
  buttons or a hundred more: touch, color, the light and the card are features like the
  others, and nothing new may count on a certain screen size or number of buttons.

How it is built:

- `os/part.c` knows each feature's source. The services call `part_uart_*`, `part_i2c`,
  `part_keep_on`... with their feature, and `part_event()` gives them their own news only.
- A device says what it has in `hal.h`'s "What this device has": `hal_features()` for what has
  its own HAL calls (Wi-Fi, NFC...), and `hal_part()` for parts with a serial or I2C link that an
  OS service drives. A built-in part speaks what the module would speak (a GPS receiver
  its NMEA, a modem its AT commands). For one on a UART or I2C, the part `parts_serial` and a few
  lines in the device's `device.c` are enough (`devices/template/device.c` has a GPS).
- A built-in part marked `EXP_FLAG_APP_POWER` has power only while its app or a service uses it.
- The simulator: `--builtin gps,camera`, `--without nfc,light`; scripts `part builtin ...`,
  `part without ...` (from the next `reboot`). Tests: `tests/unit/test_part.c`,
  `tests/ui/parts.txt`.

## 3. Speed on the RP2350B

- **The display from the second core.** The app's core turns the changed lines into the panel's
  bits (a 9.6 KB copy), and a task on core 1 sends them. The sending itself is done by DMA, so
  Wi-Fi, mail and sync on that core lose very little: about 40 ms of *waiting*, not of work, for
  a whole picture. The app goes on at once instead of waiting for it.
- **Only work that is safe to move.** Lua and the UI stay on core 0. Candidates after the
  display: unpacking (apps, books), searching and checksums. Each only if `bench` and the
  console's load numbers show that core 1 has the room.
- **A higher clock when it is needed.** Normal speed is 150 MHz. When one piece of work lasts
  longer than about 20 ms, the clock goes up (to about 300 MHz) until the OS is idle again.
  Voltage first, then clock; flash, PSRAM, PIO and the radio's bus get new dividers each time.
  300 MHz is over the chip's rating, so the top speed is a number in the device's folder.
- Both wait for the Rev 0 board: measure the gain (`bench`), the current (power profiler) and
  the heat first. They stay off until then. Ending sooner may even save energy.

Automatic, with a "Save battery" setting that turns it off (user, 2026-12-12).

## Order of work

1. Features in the OS, the simulator and the built-in apps. **Done 2026-12-12.**
2. Features for apps: `pda.h` revision 37, the manifest, Lua, the Rust SDK, Studio,
   the Store and Desktop. **Done 2026-12-12.**
3. The three layers; Rev 0, a draft of Rev 1 and the template as the first devices; the guide and
   the port check. **Done 2026-12-12** (untested on hardware).
4. On the Rev 0 board: the display from core 1, then the clock.
5. The proof: the final board's chip (`docs/speed.md`), as the first real port.
