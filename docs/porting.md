# Running Almanac on other devices (plan, 2026-12-11)

Asked for by the user on 2026-12-11; questions answered 2026-12-12. **Section 2 (features) is
built in the OS and the simulator** (2026-12-12, untested on hardware); the rest is a plan.

1. The OS will be open source, so moving it to another chip or device should be as easy as
   reasonably possible: for other people's devices and for our own later ones.
2. A device says which parts it has: display, NFC, Wi-Fi, and also what today only comes as a
   module (Meshtastic, camera, microphone, GPS...).
3. An app asks the OS for what it needs, and gets it from a built-in part or from a module,
   whichever is there, without caring which.
4. On the RP2350B: more use of the second core, and a higher clock only when it is needed.

## Where things stand

- `firmware/hal/hal.h` (about 126 functions) is the only door to the hardware. No file in
  `os/`, `ui/`, `apps/`, `lua/` or `drivers/` includes a Pico SDK or FreeRTOS header, and the
  simulator is a second, complete implementation.
- Missing parts are already survivable (`hal_nfc_present()`, `hal_lcd_present()`...).
- What makes a port hard today: `firmware/board/` mixes three things in each file: the chip
  (PIO, DMA, I2C), the part (the display, the RTC), and the device (`pins.h`). There is no list
  of what a port must write, no starting point, and no check that it is right.
- What ties functions to modules: the services `os/{gps,camera,audio,thermal,fprint,mesh,cell,
  kbd,envsense}.c` ask `exp_module()` for a product number and talk over `hal_exp_uart_*`. A
  GPS soldered into a device would not be found.

## 1. Three layers instead of one

| Layer | Folder | Says | Written by |
|---|---|---|---|
| Chip | `firmware/port/<chip>/` | how this chip does I2C, SPI, UART, timers, sleep, flash | who brings a new chip |
| Part | `firmware/drivers/`, `third_party/` | how a part works (a display, an RTC, NFC), on any chip | who adds a new part |
| Device | `firmware/devices/<name>/` | which chip and parts, on which pins | anyone who builds a device |

A new device with a known chip and known parts is then one folder and no new code:

```c
/* devices/rev1/device.h (a sketch) */
#define DEVICE_NAME    "Almanac"
#define DEVICE_CHIP    rp2350b
#define DEVICE_DISPLAY sharp_memory_lcd  /* LS044Q7DH01 */
#define DEVICE_TOUCH   tsc2007
#define DEVICE_RTC     rv3032
#define DEVICE_NFC     st25r3916
#define DEVICE_WIFI    cyw43
#define DEVICE_GPS     none              /* a module can bring one */
#define DEVICE_MODULES 1                 /* it has the expansion connector */
```

- One build for each device (`-DPDA_DEVICE=rev1`), not one image that finds out at start.
- The HAL is split into **must have** (display, pen, time, storage, sleep) and **optional**,
  each optional part with a ready "not there" version, so a port starts small and grows.
- `devices/template/`, a porting guide, and a **port check** (the hidden Hardware Test app plus
  a console command) that goes through the HAL and says what works.
- A HAL version number, and CI building every device in the repository.
- Bluetooth: BTstack's licence covers the RM2 with Raspberry Pi's chips only
  (`docs/licensing.md`). It becomes a part like any other, so other devices can use another one.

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
  its NMEA, a modem its AT commands). Without any, link `drivers/no_parts.c`.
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
3. The three layers; Rev 0, Rev 1 and the simulator as the first devices; the template, the
   guide and the port check.
4. On the Rev 0 board: the display from core 1, then the clock.
5. The proof: the final board's chip (`docs/speed.md`), as the first real port.
