# Your first Almanac device, step by step

You have a board and a few parts, and want Almanac on it. Start small: a board, a card socket and
three buttons are enough. You talk to it over USB until it has a screen.

Nothing in these steps has been done on a real board yet (2026-12-12): the project's own parts
haven't arrived. Everything up to step 5 runs on a PC and is tested there. If a later step is
wrong, please say so.

## What you need

- A chip Almanac runs on. Today: the **RP2350** with 8 MB of PSRAM, such as a Pimoroni Pico Plus 2 W.
- A PC with Linux, Git, CMake, Ninja, Python 3, a C compiler and `arm-none-eabi-gcc`.

```bash
git clone <this repository> almanac && cd almanac
tools/bootstrap.sh                                                   # fetches the chip's SDK
cmake -S sim -B build-sim -G Ninja && cmake --build build-sim        # the simulator
```

## 1. Make the device's folder

```bash
tools/device.py new mypda
```

It asks for the chip, the board and which parts you have, then writes `firmware/devices/mypda/`:
`device.cmake` (the list of parts) and `pins.h` (the wiring). For the small start, say none to
everything but the card, USB and native apps, and yes to buttons. Or say it all at once:

```bash
tools/device.py new mypda --parts card_sd,usb_tinyusb,native_arm,keys_gpio --keys power,up,down
```

Your part isn't in the list? See "A new part" in [`porting.md`](porting.md): it is one file.

## 2. Wire it, and write down how

The tool chose pins that can do each job. `tools/device.py show mypda` lists them. Either wire
the board that way, or change the numbers in `pins.h` to your own wiring.

- A button goes between its pin and ground. The chip has its own pull-up.
- The card: 3.3 V, ground, and SCK, MOSI, MISO, CS. `PIN_SD_PWR` switches its power. If you
  wire the card straight to 3.3 V, leave that pin unconnected. With no switch in the socket,
  replace `PIN_SD_DET` by `#define PDA_SD_NO_DETECT`.

## 3. Check it, before any power

```bash
tools/device.py check mypda
```

It finds the mistakes that cost an evening: a pin used twice, one that can't do its job, one
the board already uses for its radio. Put right what it calls ERROR; a "note" is only for you to
know.

## 4. Try it on your PC

```bash
tools/device.py run mypda
```

The simulator opens with your device's screen size, and without what your device doesn't have.

## 5. Build it

```bash
cmake -S firmware -B build-mypda -G Ninja -DPDA_DEVICE=mypda && cmake --build build-mypda
```

## 6. Load it

Hold BOOTSEL while you plug the board in, then:

```bash
picotool load -x build-mypda/pda.uf2
```

Open its console, for example `picocom /dev/ttyACM0` (or any serial terminal), and type `status`.
Each part is `present`, `MISSING` or `not detectable` (it can't be asked). Then type `check`: it tests the clock, memory,
flash and card, and says in words what is wrong.

## 7. Add the rest, one part at a time

Add one part to `device.cmake`, its lines to `pins.h`, then `device.py check`, build, load, and
`check` on the console. One at a time, so you always know what broke it. A good order:

1. the clock, then touch (both on the I2C bus: both or neither usually means the wiring)
2. the display (`set(PDA_DEVICE_LCD_FITTED ON)` in `device.cmake` when it is connected: it can't
   be asked whether it is there)
3. the charger, the light, then the rest

`app hwtest` on the console opens the Hardware Test: the pen's trace, the buttons by name,
the battery.

## When it doesn't work

| What you see | Look at |
|---|---|
| No serial port at all | the cable (some only charge); hold BOOTSEL and plug in again: if the drive appears, the board is fine and the firmware stopped early |
| `no big memory (PSRAM)` | a board without PSRAM, or the wrong `PDA_CHIP_BOARD` |
| A part is `MISSING` | its power, then ground, then the two wires swapped; for I2C: does the board have pull-ups? |
| `the bus ... is held low` | a short, or a part on the bus without power |
| The card isn't found | `PIN_SD_DET` (try `PDA_SD_NO_DETECT`), then its power switch |
| The screen stays empty | `PDA_DEVICE_LCD_FITTED`, then its 5 V |
| The picture lies on its side | `LCD_ROT` |
| A color screen has wrong colors, a negative or mirrored picture | `LCD_BGR`, `LCD_INVERT`, `LCD_MIRROR` |
| Touching one side answers on the other | `TOUCH_SWAP_XY`, `TOUCH_FLIP_X`, `TOUCH_FLIP_Y` |
| It won't turn off | a wake line that is already at its waking level: the log says "pin 12 is active; staying on" |

## Your own device's home

The folder can live outside this repository: give its path instead of the name everywhere. If
others might build your device too, offer it here: one folder, nothing else changes.

## A chip that isn't here yet

That is more work: about 60 small functions, some days for someone who knows the chip. The way is
in [`porting.md`](porting.md), "A new chip". `firmware/port/esp32s3/` is a good one to read next
to `port/template/`: it was written in one go for a chip quite unlike the RP2350.
