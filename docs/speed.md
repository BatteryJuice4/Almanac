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
  **Performance** tab draws these.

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
- The firmware drove the display at 1 MHz; the panel allows 2 (`drivers/lcd_sharp.c`).

## Making it faster, on any chip (2026-12-12)

User: "making the OS more efficient to try and speed up it's running on whatever chip we may
use". All of it is shared code, so every chip gains. Measured over the 4,076 steps of the screen
tests, **in the simulator**: instructions are counted on this PC, the times are the RP2350
estimate above. **Nothing here has run on a board yet.**

| | Before | After |
|---|---|---|
| Instructions, all steps | 2,866 million | 1,989 million (-31 %) |
| Processor time, all steps | 30.4 s | 23.1 s |
| Steps that take over 100 ms | 32 | 15 |
| The slowest step (Store, installing) | 890 ms | 152 ms |
| Display's bus, all steps | 121 s, the app waiting | 117 s, the app going on |

What changed:

- **Display** (`drivers/lcd_sharp.c`, `mip_lcd_frame` in the driver library): the picture is
  packed 8 x 8 pixels at a time instead of one (not in the figures above, as the simulator
  doesn't pack: 3.4 million instructions a whole picture before, 0.65 million now, so roughly
  23 ms and 4 ms at 150 MHz) and goes out in the background. Only the next picture waits for it. A whole picture still takes 40 ms to
  appear: that is the panel's own limit. On a panel on its side, all changes go out in one
  frame (`hal_lcd_info_t.turned`).
- **Lua:** the watchdog for runaway apps made the interpreter stop at every instruction. It now
  counts loop turns and calls (four lines in `lvm.c`): 42 % fewer instructions in a mixed test
  program.
- **Signatures** (the Store's): 6.8 times as fast on this PC.
- **Decompression** (books, web pages, packages, PNG): 6 times as fast on this PC.
- **Drawing** text, dithers, pictures, photos and the thermal camera's image: bytes or rows
  instead of single pixels, no division for each pixel.

Each rewritten piece was compared with the old one, or with a plain version, on thousands of
random inputs.

**Sketch Pad** (the user found it slow, 2026-12-12), same estimates, same caveats:

| | Before | After |
|---|---|---|
| Opening the app with 300 sketches on the card | 262 ms | 36 ms |
| Opening a sketch | 39 ms | 21 ms |
| New Sketch | 15 ms | 3 ms |
| The eraser, 100 points of the pen | 11.3 million instructions | 1.4 million |

The list opens only the files whose names it shows; strokes are worked out whole and filled a
row at a time; a sketch is read and written in one piece, so a real card can take many sectors
in one command (the simulator's card model does not show that gain); and a sketch is no longer
saved in the middle of a stroke (about 60 ms, more on a slow card), only once the pen is up.
40 random drawings on three panels gave the same 320 pictures and files as before.

**Memo Pad** opened every memo for its title too: with 300 memos, 180 ms before and 30 ms now.
With private records hidden it still has to look into each one, to know which to leave out.

**A full card** (2026-12-13): 2,000 contacts, 3,000 events, 500 memos and 800 to-dos. The same
estimates and caveats: processor + card, in the simulator.

| | Before | After |
|---|---|---|
| Opening Address after a computer changed its file | 586 + 607 ms | 351 + 346 ms |
| Saving a contact | 666 + 1,604 ms | 101 + 1,343 ms |
| Opening Date Book after a computer changed its file | 610 + 1,241 ms | 243 + 361 ms |
| Opening Date Book otherwise | 80 + 183 ms | 42 + 6 ms |
| Saving an event | 867 + 2,633 ms | 92 + 1,409 ms |
| Opening To Do | 94 + 53 ms | 32 + 53 ms |
| Find | 2,418 + 1,701 ms | 274 + 787 ms |
| Opening Messages | 579 + 545 ms | under 10 ms |

- An index file is written once the device has been left alone for 1.5 s, not while the user
  waits (`dbx_save_later`). That time, about 0.8 s here, is still spent, in pieces of 8 KB.
- A calendar is read in one pass, the next alarm comes from its index, and records that did
  not change are copied in runs of up to 8 KB.
- Find looks at the records' own lines and reads only those that may match (`find_scan`).
  Messages does the same with phone numbers and keeps the names it found.
- A big area that is filled before it is read is no longer cleared first (`os_app_alloc_raw`).

What was left of saving was the card: the whole `.vcf` or `.ics` written again for one changed record.
**Since 2026-12-13** the change goes into a small file beside it (`os/late.h`), and the file itself is
written when the device has been left alone for 1.5 s. On the same full card:

| | Writing it whole | Beside it |
|---|---|---|
| Saving a contact | 101 + 1,343 ms | 97 + 19 ms |
| Saving an event | 92 + 1,409 ms | 84 + 25 ms |

The second's work is still done, later and in pieces of 8 KB, and once for several changes in a row.

**The other apps on a full card** (2026-12-13): 4,000 expenses, 3,000 texts, 2,000 mesh messages and
250 books. Processor + card, the same estimates and caveats:

| | Before | After |
|---|---|---|
| Opening Messages | 357 + 243 ms | 11 + 6 ms |
| The same, first time after a computer changed its file | 357 + 243 ms | 99 + 251 ms |
| Reading a conversation with many unread texts | 298 + 1,224 ms | 100 + 594 ms |
| Opening Mesh | 143 + 197 ms | 12 + 11 ms |
| Opening Expenses | 261 + 229 ms (3,070 rows) | 80 + 229 ms (all 4,000) |
| Saving an expense | 191 + 694 ms | 14 + 13 ms |
| Opening Reader | 56 + 75 ms | 24 + 4 ms |

- Messages keeps its list of conversations as an index and reads only the texts added since. A text is
  marked read in its place instead of writing the log again.
- Mesh and a conversation read their log from near its end, as only the last ones are shown.
- Expenses saves as Address and Date Book do (`os/late.h`).
- Reader looks up how far a book was read only for the books on the screen.
- Lines and JSON strings are read in runs instead of letter by letter (`fs_reader_line`, `os/json.c`).

Doing nothing costs nothing: in 50 seconds untouched, no built-in app wakes the device (GPS did once a
second without a module; fixed). The exception is the hidden Hardware Test.

**PNG files written by the device** (2026-12-20): pictures of the screen, ink pads saved by apps
(`pda_bitmap_save_png`) and the thermal camera's pictures were 8 bits a pixel, stored without
compression. `os/png_write.c` now uses 1, 2 or 4 bits when the palette allows and a fixed-Huffman
deflate block of the rows' runs (only repeats of the byte before: no window in memory); read back
by our own inflate for 107 pictures in `tests/unit/test_thermal.c`. The screen's blink after a
picture inverts bytes, not pixels (`ui_fb_invert`). Same estimates and caveats as above:

| | Before | After |
|---|---|---|
| A picture of the Calculator's screen | 145 + 189 ms, 96 KB | 35 + 22 ms, 11 KB |
| A mostly blank screen | 96 KB | under 1 KB |

The 2026-12-20 measurement of all the screen tests (7,555 steps, 4.7 billion instructions) found
nothing else slow by accident: what costs most is meant to (2,000 PBKDF2 rounds a password, the
microphone example's own pitch finding in Lua, decoding photos). `tools/worklog.py` now runs the
phone's tests with `--device phone`.

**How to measure:** `tools/worklog.py run --out before.tsv` (an optimized simulator in
`build-prof`: `cmake -S sim -B build-prof -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo`), change
something, run again, `diff before.tsv after.tsv`. Trust the instructions; milliseconds move with
what else the PC does.

What is still slow, and why: checking a password (9 million instructions: 2,000 rounds on
purpose, against guessing), opening photos (decoding the JPEG), a whole new picture on the panel.

Left to do, with a board in hand: run `bench`; see whether the code that runs most should sit
in SRAM (the RP2350 reads its program from flash through a 16 KB cache, so this may bring more
than all of the above, or nothing: no figure without a board); -O2 against -O3 for the same
reason; 300 MHz while there is work (the chip is rated for 150; published tests run it at about
310 at its normal 1.1 V; to be measured with the power profiler first).

## Other chips (looked up 2026-12-11; nothing decided)

What matters: speed while working, and current asleep *with the memory kept*, since the
device sleeps almost all day. For a graphical browser (2026-12-16, measured in the
simulator, `../Almanac-Apps/docs/browser-speed.md`): laying out a 172 KB page takes about
185 ms at Rev 1's 150 MHz and 2.2 MB, so memory (16 MB PSRAM), not speed, decides it. CoreMark a second; makers' figures with their own compilers
unless noted, so expect a third less with GCC.

| Chip | Speed | Asleep | Memory, radio, package | Verdict |
|---|---|---|---|---|
| RP2350 at 150 MHz (now) | 380 a core, 760 both (measured with GCC) | ~140 uA, SRAM0 kept | 520 KB; RM2 radio | fits the plan |
| RP2350 at ~300 MHz | ~800 a core (measured at 320 MHz, 1.3 V) | the same | the same board | the first thing to try; over its rating |
| ST STM32U5G9, 160 MHz | 655 | 15.5 uA with 3 MB kept | 3 MB on chip; LQFP; about $11 to 22 | sleeps far better, hardly faster |
| Ambiq Apollo510, 250 MHz | ~1,100 (4.5 a MHz, preliminary sheet) | not found | 3.75 MB; BGA/CSP; no radio | possible; figures from the maker |
| NXP i.MX RT700, 325 MHz | not found | not found | 7.5 MB; no radio | possible |
| Alif Ensemble E3, 400 + 160 MHz | ~1,750 (4.37 a MHz) | 4.0 uA with 256 KB kept | up to 13.5 MB + 5.5 MB MRAM; 0.5 mm BGA; no radio; about $15 to 20 | a possible option (below) |
| ESP32-P4, 360 MHz | 2,490 both cores | 12 to 25 uA, but most memory is lost | no radio on the chip | waking means starting again |

Changing chips means a new board design, drivers, boot, power and radio code (the radio
licence covers the RM2 with Raspberry Pi's chips, CLAUDE.md §8); apps, UI and OS stay.
Figures for the RP2350 and STM32: stm32world.com's comparison; the others from their
makers' pages.

Battery, estimated for a 1,000 mAh cell and the 0.3 mA sleep target: 7 mAh a day asleep,
plus 12 mAh for half an hour of use at 25 mA, is about 50 days; at 300 MHz, if that took
40 mA the whole half hour, about 37.

### Chips near the RP2350B's price (2026-12-11; the user's question)

The fair comparison is the whole set: today the RP2350B (about $1.10) also needs the RM2
radio ($4), 16 MB of PSRAM (about $8.50 at SparkFun) and 16 MB of flash. Prices are for one
or a few, seen on sellers' pages; check them again before choosing.

| | RP2350B set (now) | **Espressif ESP32-S31** (NRV16) | **SiFli SF32LB56W / 567** | SiFli SF32LB525 | ESP32-S3R8 |
|---|---|---|---|---|---|
| Price | ~$14 with radio and PSRAM | **$5.32, $4.01 each for 100**, radio and PSRAM inside | not found (Taobao, sales@) | from $2.48 (none in stock); module with 16 MB flash + 8 MB PSRAM $4.59, 1,200 in stock | ~$3.10 |
| CoreMark | 760, two cores (GCC) | **2,195, two cores** | 984 + a 394 small core | 984 | 1,330, two cores |
| Memory | 520 KB + PSRAM outside | 512 KB + 8, 16 or 32 MB inside | 960 KB + 16 MB inside | 576 KB + 8 MB inside | 512 KB + 8 MB inside |
| Radio | RM2: Wi-Fi 4, BT | Wi-Fi 6, BT 5.4, 802.15.4 | BT 5.3, **no Wi-Fi** | BT 5.3, no Wi-Fi | Wi-Fi 4, BLE 5 |
| Asleep | ~140 uA, 256 KB kept | **50 uA, memory kept** (PSRAM off) | **1.7 uA** standby | 18 uA | 240 uA, + 140 for its PSRAM |
| Working | 9.4 mA (at 5 V) | 25 mA waiting, 91 mA flat out | **8.5 mA** flat out (3.8 V) | 7.4 mA (192 MHz) | 33 to 66 mA |
| Pins | 48, 3.3 V | 60, 3.3 V | 44 (QFN) or 120 (BGA), 3.3 V | 45, 3.3 V | 45, 3.3 V |
| Package | QFN80 | QFN80 | QFN68 or 0.4 mm BGA | QFN68 | QFN56 |

Nothing is chosen. In order:

1. **ESP32-S31: the best option so far** (agreed with the user, 2026-12-11; not final). About three times the RP2350 a core, less than half the
   set's price, 3.3 V pins, and it ends the radio licence question (Espressif's own Wi-Fi
   and Bluetooth come with the chip). It has what we use PIO for: an IR peripheral (RMT),
   IrDA in its UARTs, high-speed USB, an SD controller. Against it: in production only since
   July 2026 (its data sheet is a preliminary v0.6, ESP-IDF 6.1's support a preview, DigiKey
   had none in stock); it draws more while working; and it is RISC-V, so native apps need a
   second build (Lua apps don't).
   Battery, estimated as above with 35 mA while in use: about 45 days instead of 50.
   Sleeping between taps would improve that; nobody's measurement was found.
2. **SiFli SF32LB56: the longest battery life.** Made for smartwatches with the same kind of
   display (the 52 is in the Core Time 2). The same processor family as the RP2350, so
   native apps would run as they are built now (to check). Against it: 1.6 to 2 times the
   RP2350 at best (984 is with the maker's compiler, 380 with GCC); no Wi-Fi, so Mail,
   Weather, the Store and the Browser need a second chip; how much memory the 1.7 uA keeps
   isn't said; few sellers. Its big brother, the SF32LB58, has two such cores and 3.7 MB.
3. **Alif Ensemble E3: a possible option** (user, 2026-12-11), for its on-chip memory.

**Ruled out: Pine64's Ox64, also called the Ox128 or "128 Mb Ox64", and its chip, the Bouffalo
BL808** (user, 2026-12-11: don't consider it again). On paper it looks good: RISC-V cores at
480, 320 and 150 MHz, 64 MB of PSRAM inside, Wi-Fi 4, Bluetooth, 802.15.4, $8 a board in
2022. Why it won't work for us:

- **Battery in use:** Pine64 measured 57 mA at 5 V for the board idling with an RTOS and no
  display; our whole device should take 20 to 30 mA awake.
- **Battery asleep:** 71 to 122 uA in power-down sleep, and the data sheet doesn't say what
  memory is kept.
- **Its three cores are all different,** so FreeRTOS can't share our tasks between two equal
  cores as it does now: much of the system would have to be divided up again.
- **The bare chip:** no seller and no price found.
- **Support:** the Linux images are called a "very basic alpha", the Arduino work is
  postponed, and the board has no radio certification.

Looked at and left out: ESP32-P4 (faster, 16 or 32 MB inside, but no radio, 75 uA asleep);
STM32H7B0 (280 MHz, 1.4 MB, 32 uA asleep, no radio, $5.50 to 8); WCH CH32H417 ($3.30 to
3.80, 400 MHz, 896 KB, no PSRAM inside, no radio, no sleep figure found); Bouffalo BL618
(Wi-Fi 6 and BT, 35 pins at most, no price or sleep figure found).

Next: an ESP32-S31 development board (one was seen at about $23) would tell us the real
speed with `bench` and the apps, and the sleep current, before any board is drawn.

Figures: the data sheets ESP32-S31 v0.6, ESP32-S3 v2.2, ESP32-P4, SF32LB52x V2.5.5, SF32LB56x
V1.9.3, SF32LB58x V1.8.6 and BL808 1.2; ST's product page. Makers measure with nothing else on the
board: our own sleep figure will be higher.

### Alif Ensemble E3 against what we have (its datasheet ADTS0007 v2.12, May 2025)

| | RP2350B, Rev 1 | Alif E3, AE302F80F55D5LE (BGA) or ...AE (CSP) |
|---|---|---|
| Memory on the chip | 520 KB | 13.5 MB, in banks: 4 + 2.5 MB together, 2 + 2 MB and smaller ones, 1.25 + 0.5 MB for the two cores |
| PSRAM | 8 or 16 MB outside | none inside; HyperRAM/PSRAM on one of two octal buses (up to 200 MB/s) |
| Flash | 16 MB outside | 5.5 MB MRAM inside (no erasing, written like memory); more on the other octal bus, code runs from it |
| Working | 9.4 mA at 5 V, CoreMark on one core at 150 MHz (Pico 2 board) | 23 mA at 3.3 V, CoreMark on the fast core at 400 MHz: about 1.6 times the power for over 4 times the work |
| Asleep, 256 KB kept | ~140 uA | 4.0 uA; wakes in 1.1 ms; 12 ms to fall asleep |

- Our firmware is 2.9 MB, so it fits the 5.5 MB MRAM with room for the OS's files. The
  8 MB memory profile (5.7 MB of areas) fits on the chip. The 16 MB profile (12.9 MB) comes
  close to all of it, in banks that don't join up: for that, or to grow, add an outside RAM.
- Asleep, only 256 or 512 KB are kept; the large memory is lost. That matches today's plan
  (256 KB kept, PSRAM rebuilt on waking).
- **120 of its pins are 1.8 V** and only 8 can be 3.3 V. The display, touch, keypad, radio,
  card and module connector are 3.3 V, so they need level shifters or 1.8 V parts.
- No radio. The RM2 could be wired to it, but our Bluetooth library's licence covers it only
  with Raspberry Pi's chips (`docs/licensing.md`): another library or another licence.
- The fast core sees its outside and bulk memory through a 32 KB cache each for code and data.
- 0.5 mm BGA: fine for an assembly house, but it may need a finer (dearer) board than JLCPCB's
  standard 4-layer one, and the chip isn't known to be in its parts stock.
- Two of the six E3 parts have only 1.5 MB of MRAM: too small for our firmware.
