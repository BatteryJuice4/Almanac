# Running at the device's speed

The simulator and Almanac Studio normally run apps as fast as the computer can. The
**device-speed mode** makes them as slow as the device will be, so an app maker sees
where it drags before the hardware exists. Later devices with other processors, screens
or storage are more device profiles, not more code.

## Using it

- `pda-sim --speed device` (and `--device NAME|FILE`, default `rev1`; `--device` also
  sets `--psram` unless that is given). **F9** in the window switches it on and off; the
  window's title shows the device and how many times slower it is.
- Scripts: `speed device [NAME|FILE]`, `speed full`, `speed show` (logs, e.g. "rev1: 5.4x
  slower than this PC (estimate); 4 ms busy here = 145 ms on the device"). Headless, the
  virtual clock moves on by the device's time, so `speed show` after a scripted task says
  how long it would take on the device.
- Almanac Studio: Device ▸ Speed (its own docs). Programs embedding the simulator:
  `simlib_options_t.device` / `.device_speed`, `simlib_set_speed()`,
  `simlib_speed_text()`, `simlib_devices()` (`sim/simlib.h`).

- **Without slowing down:** a host that gives `simlib_host_t.work` is told after every
  stretch of work (from waking to waiting again) what it would take on the device
  (processor, display, storage), what caused it, and the app's memory. Almanac Studio's
  **Memory and Speed** tab draws these.

## How it works (`sim/speed.c`)

1. **Processor.** The processor time the OS thread uses between waits is multiplied by
   the device's slowness: `os/bench.c`'s rounds a second on this computer (measured when
   the mode is first turned on, with the simulator's own build, so an unoptimized build
   compares its own slow code) divided by the device's figure. The simulator's own work
   (turning frames into pixels, the window, the computer's file calls) is left out.
2. **Display.** Each frame sent costs the bytes a memory LCD line takes (address,
   pixels, trailer) at the panel's serial clock, 2 MHz, the panel's maximum. The board's
   driver sends only the lines that changed, and so does this count (since 2026-12-11;
   before, every change was charged a whole picture). The panels are landscape ones used
   upright, so their lines are columns here: a whole picture takes about 40 ms on the
   4.4" Sharp, a typed letter about 1 to 6.
3. **Storage.** Reads and writes cost their bytes at the card's or the flash's speed,
   plus a time for each file opened.
4. Interactive, the OS thread sleeps for the difference before a frame shows and before
   it waits for input; headless, the virtual clock advances.

Not modelled: the driver's own work to pack the picture's bits (about 15 to 20 ms for a
whole picture, estimated; it can be made several times faster), PSRAM's slower access (folded into the one processor figure), double-
precision arithmetic (the RP2350's Cortex-M33 does it in software, so float-heavy code,
Lua's non-integer numbers included, will be slower still; `bench` prints a float figure
to show by how much), the second core, radios.

## Device profiles

Built in: `pc` (no slowing), `picoplus2w`, `rev0` (8 MB PSRAM), `rev1` (16 MB),
and `rev1-300` (Rev 1 at 300 MHz, to try how that would feel). A profile
file has `key=value` lines (`#` comments); keys left out keep `rev1`'s values:

```
name=rev2
label=Almanac Rev 2: 300 MHz, 32 MB PSRAM
cpu_mhz=300
bench=9600          # bench_int rounds a second on the device (console: bench)
bench_measured=1
psram_mb=16
lcd_bus_hz=4000000
sd_read_kbs=1500
sd_write_kbs=500
sd_op_us=300
flash_read_kbs=20000
flash_write_kbs=100
flash_op_us=200
```

## The RP2350 figure is an estimate

`bench=4800` for the RP2350 at 150 MHz comes from this project's PC (an AMD A6-9220C):
about 132,000 rounds a second at about 2.7 GHz, so about 20,000 clocks a round; allowing
the Cortex-M33 about two thirds as many instructions a clock gives about 31,000 clocks,
4,800 rounds a second. Expect it to be off by up to half either way. **When a board is
here, run `bench` on its console and put the result in `sim/speed.c`** (with
`bench_measured` true), and measure `sdbench` for the card's figures too.

## What is slow, and what isn't (measured 2026-12-11)

Every event of both repositories' screen tests, with the simulator built optimized and the
RP2350 figure above (so the processor column is an estimate too):

| | Processor | Display | Card |
|---|---|---|---|
| Most events (typing, moving, ticking clocks) | under 1 ms | 0 to 6 ms | 0 |
| Changing the whole screen | 3 to 30 ms | 40 ms | 0 to 20 ms |
| Starting a card app, a web page, Chess thinking | 100 to 400 ms, once 1.1 s | 40 ms | up to 160 ms |

Found on the way and fixed:

- The simulator charged a whole picture (41 ms) for every change, so writing and dragging,
  with up to 100 pen points a second, fell seconds behind. The device never would have.
- The OS redrew after every event even when more were waiting. It now handles those first
  (`ui_fb_flush_soon`), at most 60 ms.
- The firmware drove the display at 1 MHz; the panel allows 2 (`board/lcd_pico.c`).

Left to do, in the order of what they would bring: run `bench` on the board; pack the
picture's bits a word at a time in the display driver; 300 MHz while there is work (the
chip is rated for 150; published tests run it at about 310 at its normal 1.1 V; to be
measured with the power profiler first); send the picture from the second core, so the
app goes on meanwhile.
