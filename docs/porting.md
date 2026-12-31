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

**New to this? Start with [`first-port.md`](first-port.md)**: your first device, step by step. This
page is the reference.

### A new device (known chip, known parts): one folder

`tools/device.py` does most of it, without a board:

| | |
|---|---|
| `tools/device.py new mine` | asks which parts it has, writes the folder, with pins that can do each job |
| `tools/device.py check mine` | finds a pin used twice, a pin that can't do its job, a missing name, two parts on one bus or address |
| `tools/device.py show mine` | what is on each pin |
| `tools/device.py run mine` | the simulator with this device's screen size and without what it lacks |
| `tools/device.py parts [chip]` | every part, and what it needs |

By hand, it is:

1. Copy `firmware/devices/template/` and give it the device's name. (It can also live outside
   this repository: `-DPDA_DEVICE=/full/path/to/mydevice`.)
2. **`device.cmake`**: the chip, and the list of parts it has:

   ```cmake
   set(PDA_CHIP rp2350)
   set(PDA_CHIP_BOARD pimoroni_pico_plus2_w_rp2350)
   set(PDA_DEVICE_PSRAM_MB 8)
   set(PDA_PARTS card_sd keys_gpio touch_tsc2007 radio_cyw43 usb_tinyusb native_arm)
   ```
3. **`pins.h`**: how it is wired, the only place with pin numbers. The list
   "pins.h:" at the top of each part's file says which names it needs; `devices/rev0/pins.h` has
   one of everything. A switch line can sit on an I2C output expander (a TCA6408A or PCA9554):
   `#define XPIN_I2C_ADDR 0x20` and `PORT_XPIN(n)` for its pin n (`hal/port_xpin.h`); parts use it as
   any other pin through `port_pin`, but only as a plain output or input, never to wake or for PWM.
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
| `lcd_mipi_spi` | display | common color TFT modules on SPI: ILI9341, ST7789, ILI9488 (for trying Almanac: their light is always on) |
| `touch_ft6x36` | touch | capacitive touch, FocalTech FT6206, FT6236, FT6336 |
| `touch_tsc2007` | touch | resistive touch, TI TSC2007 |
| `clock_rv3032` | clock | Micro Crystal RV-3032-C7; without one the time counts from the start |
| `keys_gpio` | buttons | each on a pin of its own |
| `keys_tca8418` | buttons | a matrix on a TI TCA8418, and its spare pins for other parts |
| `power_bq25185` | battery, charger | TI BQ25185 and a battery divider |
| `light_pwm`, `wheel_adc` | light, brightness wheel | |
| `buzzer_pwm` | sound | a passive piezo on a PWM pin |
| `vibrate_pin` | vibration | a motor switched by a pin |
| `torch_pwm` | torch | a flashlight and photo flash: a white LED on a flash driver |
| `nfc_st25r3916` | NFC | ST ST25R3916B |
| `card_sd` | the card | microSD over SPI |
| `modules_conn` | the expansion connector | `docs/expansion.md` |
| `parts_serial` | a built-in GPS, modem, sensor... | section 2 |
| `native_arm`, `native_riscv` | native apps | chips with an Arm Cortex-M33 (or later), or a 32-bit RISC-V with the IMAC extensions; a chip that writes and runs code at different addresses (the ESP32-S3) can't |
| `radio_cyw43`, `usb_tinyusb`, `ir_pio`, `irda_pio` | Wi-Fi and Bluetooth, USB, infrared | only on the `rp2350` port |

**Buttons, screen and size.** The OS reads the display's size from the part and lays itself out
for it. A screen bigger than 240 x 400 also needs `set(PDA_DEVICE_LCD_MAX 320 480)` (width and
height as it is held) in `device.cmake`; the picture takes half a byte a pixel of fast memory. No button is needed at all if there is touch.

### A new part (a chip nobody has written yet): one file

1. `firmware/drivers/<group>_<chip>.c`, using `hal/port.h` only. It writes the group of `hal.h`
   functions it brings (the `hal/absent/<group>.c` file shows which), and ends with
   `const drv_t drv_<name> = {"clock (XY123)", start};` (`drivers/drv.h`).
2. `start()` looks for the chip and returns `DRV_PRESENT`, `DRV_MISSING`, or `DRV_UNSEEN` if it
   can't be asked. A missing part must never stop the rest.
3. If it can wake the device, `drv_wake_line()`. If it must do something before the device
   turns off, `drv_before_off()`.
4. One `pda_part(...)` line in `firmware/parts.cmake`, with `ABOUT` (a few words) and `WITH` (a part
   it works through, if any).
5. What it needs in `pins.h`, as the list "pins.h:" in the file's first comment. `tools/device.py`
   reads it, so `new` and `check` know your part at once:

   ```
    * pins.h:
    *   PIN_LCD_DISP      out                       DISP, high = the picture shows
    *   I2C_ADDR_RV3032   i2c     =0x51             fixed in the chip
    *   PIN_SD_DET        in      !PDA_SD_NO_DETECT the socket's switch
   ```

   A name, what kind it is, then its usual value (`=`) or the name that may be defined instead
   (`!`). Pins: `out in wake pwm adc spi.sck spi.mosi spi.miso uart.tx uart.rx i2c.sda i2c.scl
   sout.clk sout.data`; which of the chip's blocks: `spi uart i2cbus`; the rest: `value i2c`
   (an address) `tca` (a TCA8418's pin) `keys`. A `?` after the kind: it may be left out.
   ctest `tools.device` fails if the list and the code don't agree.
6. A part on the I2C bus asks with `drv_i2c_there(address)`, which also keeps modules from
   using that address.
7. A test in `tests/port/test_port.c`: the PC port there (`port_fake.c`) has pins, an I2C bus,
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
5. `pins.json`: what each pin can do, for `tools/device.py` (`port/rp2350/pins.json` for a chip
   whose pins are fixed to buses, `port/esp32s3/pins.json` for one where a bus can go anywhere).
6. A device folder with that chip, few parts at first. Add one part at a time, and run `check`
   after each.

Things the RP2350 port taught us:

- **One core for interrupts.** On a chip with two cores, start the port's tasks on the core that
  handles the pins' interrupts. A task that turns an interrupt on from the other core may never
  hear from it.
- `port_flash_write` must stop everything that runs from the same flash.
- A module may not use the addresses of the device's own parts on the shared I2C bus. Each part
  says its own (`drv_i2c_there`), so there is nothing to list.
- Bluetooth: BTstack's licence covers the RM2 with Raspberry Pi's chips only
  (`docs/licensing.md`), so another chip needs another Bluetooth part.

### The ESP32-S3 port: a trial

`firmware/port/esp32s3/` was written on 2026-12-12 to see how hard a second chip is, with a device
to build, `devices/esp32s3_trial/`. **It compiles and links, on every push; it has never run**, and
nothing has been chosen (`docs/speed.md` has the candidates for the final board).

```bash
. ~/esp/idf-env.sh      # or ESP-IDF's own export.sh, 5.5
idf.py -C firmware/port/esp32s3/idf -B $PWD/build-s3 -DPDA_DEVICE=esp32s3_trial build
```

| | |
|---|---|
| Work | one file of 700 lines, the I2C bus, and six small files for the build. No change in the OS, the apps or any part |
| Size | 1.9 MB of flash; 175 KB of fast memory used, 167 KB free for stacks and a radio; 5.8 MB of PSRAM |
| Parts | all of `firmware/parts.cmake` compile for it, but native apps (made for Arm and 32-bit RISC-V) |
| Not there yet | Wi-Fi, Bluetooth, the card as a USB drive, infrared: the chip's own parts, for whoever needs them |

What it showed, now in the layer or the tool:

- **Fast memory is the tight spot.** The OS's variables had to go to the PSRAM
  (`idf/main/linker.lf`), or its own stack would not have fitted.
- **The display's one-way bus may take one of the chip's SPI blocks.** This chip has two, so
  display, card and NFC don't fit at once. `pins.json` says it (`"sout"`), and `check` finds it.
- **Pins float while some chips are off**, so the port must hold the parts' power switches.
  `port.h` didn't say so.
- **Waking has rules of its own**: only pins 0 to 21, and all lines but one must wake at the same
  level. `check` knows the pins; the port refuses the rest with a message.
- A chip's random numbers may need help (here: noise from the analog converter at the start).

### HAL versions

`HAL_VERSION` in `hal/port.h` goes up when a port or a part outside this repository has
something to change. A port says in its `port_cfg.h` which one it was written for, and doesn't
build with another, so nothing changes silently.

| Version | Date | What a port must do |
|---|---|---|
| 1 | 2026-12-12 | the first |
| 2 | 2026-12-12 | `port_spi_open` and `_close`: `miso` may be `PORT_NO_PIN` (a display that is only written to); leave that pin alone |
| 3 | 2026-12-13 | a port: nothing, only the number. A storage part of your own: `hal_fs_space` (a disk's size and what is free) |
| 4 | 2026-12-16 | a port: nothing, only the number. A Bluetooth radio part of your own: `hal_bt_dev_t`'s `uuids` from the advertisement, and `hal_bt_gatt_*` (apps' devices, a GATT client: `hal/hal.h`); without one, `hal/absent/bt.c` has them |
| 5 | 2026-12-16 | a port: `port_i2s_open` / `port_i2s_close` (16-bit stereo I2S out from a ring, for an audio DAC: `hal/port.h`); a port with no I2S returns false. A Bluetooth radio part of your own: `hal_bt_audio_*` (headphones: `hal/hal.h`; `hal/absent/bt.c` has none). A sound part of your own: `hal_aout_*` (the built-in speaker and jack; `hal/absent/aout.c` when there is none) |
| 6 | 2026-12-17 | a port: `port_fw_*` (a second firmware slot for updates over Wi-Fi: `hal/port.h`); a chip without one returns 0 from `port_fw_slot()` and false or nothing from the rest, as `port/template` does |
| 7 | 2026-12-18 | a port with Wi-Fi of its own: `hal_net_listen`, `hal_net_unlisten`, `hal_net_peer`, `hal_net_advertise` and `HAL_NET_EV_ACCEPT` (a computer syncing over Wi-Fi: `hal/hal.h`), and room for `HAL_NET_MAX` = 3 connections; without Wi-Fi, `hal/absent/wifi.c` has them |
| 9 | 2026-12-31 | `port_task_stacks`: each task `port_task` started, its stack size and the fewest bytes it has had free (the console's `stacks`; return 0 if the chip can't tell) |
| 8 | 2026-12-31 | `port_task` with `PORT_PRIO_WORK`: background work (text read aloud, `hal_worker_start` in `port/common/hal_common.c`) at a low priority on the core the OS does not use, where the chip has two |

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
`keyboard`, `sound`, `vibrate`, `light`, `color`. The OS keeps for each one:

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
  Parts (kept as the setting `part.<feature>`).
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
5. `tools/device.py`, the first port's guide and the trial port to a second chip. **Done
   2026-12-12** (the trial port compiles only).
6. The proof: the final board's chip (`docs/speed.md`), as the first real port.
