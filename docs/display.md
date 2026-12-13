# Displays and screen sizes

The firmware is meant to run on more than one device: a different screen in a later
version, or a newer device on the same (or updated) firmware. So the OS, the apps and the
UI must not assume one screen size (user, 2026-11-24). This file lists the panels and
says how the UI adapts to them.

## Panels

| Name (`--panel`) | Part | Pixels (portrait) | Pixel pitch | Color | Status |
|---|---|---|---|---|---|
| `ls044` | Sharp LS044Q7DH01, 4.4" memory LCD | 240 × 320 | ~0.284 mm | Black and white | **The device's panel** (user, 2026-11-24) |
| `jdi027` | JDI LPM027M128C, 2.7" memory-in-pixel | 240 × 400 | 0.147 mm | 8 colors | First choice; dropped 2026-11-24 (text too small). Kept as a test panel: the tall layout and color |

Every panel is described to the software by `hal_lcd_info()` (`firmware/hal/hal.h`): its
name, width and height in portrait, its pixel pitch and whether it shows color. The
board picks the panel (`ls044`); the simulator picks it with `--panel NAME` (default
`ls044`), and `--true-size` shows it at its real size.

### LS044Q7DH01 notes (from Sharp's spec LCP2111038A, 2015)
The spec sheet is kept outside the repo (copyright):
`~/Documents/Almanac/datasheets/Sharp_LS044Q7DH01_LCP2111038A.pdf`.
- 320 × 240 native (landscape); the driver turns it to portrait. Active area
  89.6 × 67.2 mm, viewing area 90.8 × 68.4 mm, 0.280 mm pitch (§3).
- Pins (§4): SCLK, SI, SCS (active high), EXTCOMIN, DISP, VDDA, VDD, EXTMODE, VSS, VSSA.
  EXTMODE strapped **high**: COM inversion comes from EXTCOMIN (the RTC's 1 Hz CLKOUT)
  and the serial M1 flag is ignored. DISP low shows white but keeps the pixel memory.
- Supply 4.8–5.5 V for VDD and VDDA (VDD rises first or with VDDA, falls first or
  with it); logic inputs 2.7 V–VDD high, < 0.15 V low, so 3.3 V GPIO is fine (§6-1).
- Power sequence (§6-2): 5 V up; pixel memory cleared (All Clear or all white); DISP
  high; ≥ 100 µs; EXTCOMIN running; ≥ 100 µs. Off: clear; DISP and EXTCOMIN low;
  ≥ 100 µs; 5 V off. The image is lost with the 5 V, so the boost stays on while the
  device sleeps with the screen showing; the boost's quiescent current matters.
- Timing (§6-3): SCLK 1 MHz typical, 2 MHz max, ≥ 200 ns high and low; SCS setup
  3 µs, hold 1 µs; EXTCOMIN 1–20 Hz.
- Frame (§6-5, §6-6), all bits LSB first: mode bits M0 (update) M1 (VCOM) M2 (all
  clear) + 5 dummy bits; per line an 8-bit address (line 1 = 1 ... line 240 = 240),
  320 pixel bits and 8 dummy bits; 8 more dummy bits after the last line. All Clear is
  M2 + at least 13 more clocks. A full screen is 10.1 KB, about 40 ms at 2 MHz (what the firmware uses).
- **Not stated in the sheet:** the pixel polarity (assumed 1 = white, as on Sharp's other
  memory LCDs) and which edge of the glass is line 1 (sets `LCD_ROT`). Both are one
  constant in `drivers/lcd_sharp.c`, checked when the panel arrives.
- Power (§6-4, typical, reference values: leave margin): 250 µW showing a still image,
  650 µW updating once a second (≈ 50 / 130 µA from 5 V, before the boost's losses).
- FPC (§4, §8-1): 10 pins, 0.5 mm pitch: 1 SCLK, 2 SI, 3 SCS, 4 EXTCOMIN, 5 DISP,
  6 VDDA, 7 VDD, 8 EXTMODE (to VDD: COM inversion from EXTCOMIN, as we use it), 9 VSS,
  10 VSSA. Connectors: SMK CFP-4610-0150F or Molex 51441-1093H (lower contact), SMK
  CFP-4510-0150F (upper contact). Capacitors (§9): 1 µF on VDD and on VDDA, 0.1 µF on
  DISP (ESD, optional).
- **5 V boost (2026-11-26): TI TPS61099** (SLVSD88M; memory-LCD bias is one of its listed
  uses). ≈ 1 µA quiescent (0.4 µA into VIN + 0.6 µA into VOUT, typ), up to 75 % efficient
  at 10 µA, true disconnection when EN is low (GP30). Input from the charger's system
  output (3.0–4.2 V on battery, 4.5 V on USB: always below 5 V, so it always boosts).
  2.2 µH inductor, 10 µF in, 2 × 10 µF out (its typical circuit). Rev 0: adjustable
  TPS61099DRVR (2 × 2 mm WSON) with a feedback divider (TI's example 1 MΩ / 249 kΩ ≈ 4 µA;
  larger values cut that, keeping the divider current ≥ 100 × the FB leakage). Rev 1:
  fixed 5.0 V TPS610997 (WCSP only; no divider). In PFM (light load) the fixed version
  sits at 5.15 V typical, inside the panel's 5.5 V. Price and JLCPCB stock not checked.
- Budget: panel + boost ≈ 90–100 µA from the battery while the screen shows, about a
  third of the 0.3 mA sleep target. When the device is "off" the OS blanks the screen
  anyway, so Phase 2 turns the boost (and panel) off then.
- Sharp recommends showing an inverted or white image for at least an hour a day
  against image retention, and frequent rewrites against static (p.4). The driver
  rewrites every line once a minute while awake; a daily inverted refresh is to do.
- Sold by DigiKey, Mouser, Future, LCSC/JLCPCB (C17362093); sellers and prices, and the
  front-light options, in `~/Documents/Almanac/display-sellers.txt` and
  `docs/decisions.md` (2026-11-26).

### Common color screens (2026-12-12)

For trying Almanac on a screen most people own, not for our device: the part `lcd_mipi_spi` drives
modules with an **ILI9341** (240 × 320), **ST7789** (240 × 320 and smaller) or **ILI9488** (320 × 480)
on SPI, and `touch_ft6x36` the capacitive touch chip on many of them (FT6206, FT6236, FT6336). In
`device.cmake`: `lcd_mipi_spi touch_ft6x36 light_pwm`, and `set(PDA_DEVICE_LCD_MAX 320 480)` for
the bigger one; `tools/device.py new` writes their `pins.h`. They show the OS's 8 colors.

- **Power:** the light behind them is always on, tens of mA. Hours or days on a battery.
- **Speed** at the datasheets' clocks, a whole picture: ILI9341 123 ms, ST7789 20 ms, ILI9488
  31 ms (its 8-color mode, two pixels in a byte). Only what changed is sent, in the background.
- **An SPI block of its own.** Some modules share the card's wires; ours can't be shared yet.
- **A finger or a capacitive stylus**, not the plastic one: handwriting is coarser.
- Modules with a *resistive* touch chip (XPT2046) have no part yet.
- Drivers: https://github.com/BatteryJuice4/mipi-dbi-lcd-driver and
  https://github.com/BatteryJuice4/ft6x36-driver, from the datasheets (ILI9341 v1.11, ST7789VW
  v1.0, ILI9488 v1.00; FocalTech's FT6x06 application note v0.1). **Untested on hardware.**

### Driver
Our own MIT driver, public at https://github.com/BatteryJuice4/sharp-memory-lcd-driver and
vendored as the submodule `third_party/sharp-memory-lcd-driver`, builds the frames over a
small bus interface (rows come from a callback, so any framebuffer works), keeps a 1-bit copy of
the panel (9.6 KB) and sends only the lines that changed: in portrait every screen row
crosses every panel line, so changed rows alone would mean a full screen each time.
Host-tested by `tests/unit/test_mip_lcd.c`. `drivers/lcd_sharp.c` is the bus: a PIO program
(`port/rp2350/serial_out.pio`) clocks bytes out, DMA feeds it, SCS is a GPIO. A flush
writes the changed lines into a 10 KB frame and returns; a small task sends it. The panel cannot be
read back, so the firmware build says whether one is fitted
(`cmake -DPDA_LCD_FITTED=ON`); without it the board runs in serial-only mode.
**Untested on hardware.**

## How the UI adapts

- **Framebuffer:** sized from the panel at start-up (`ui_fb_width()`, `ui_fb_height()`),
  4 bits per pixel, inside a buffer reserved for the largest panel the build supports
  (`HAL_LCD_MAX_WIDTH` × `HAL_LCD_MAX_HEIGHT`: 240 × 400 in the firmware, 336 × 536 in
  the simulator).
- **App area:** full width at the top, `ui_app_height()` rows (`ui/fb.c`,
  `ui_app_height_for()`): square when that leaves a silkscreen 18–30 mm tall (at least
  64 rows), otherwise as near as that range allows, never shorter than 240. 240 × 240 on
  the 2.7" JDI and the 4.4" Sharp; 336 × 336 on the 3.16" Sharp test panel.
- **Forms (anchors):** every form is still designed for 240 × 240, and each widget says
  how it follows a bigger app area (`anchor` in `ui_widget_t`, `ui/form.h`):
  `UI_A_RIGHT` / `UI_A_BOTTOM` move it with that edge, `UI_A_WIDE` / `UI_A_TALL`
  stretch it, `UI_A_HCENTER` / `UI_A_VCENTER` keep it centred, nothing pins it to the
  top-left. `ui_form_layout()` applies them before the form is first drawn; on 240 × 240
  nothing moves. The usual pattern: buttons along the bottom → `UI_A_BOTTOM`; lists,
  tables, text fields, memo text → `UI_A_FILL`; scroll bars → `UI_A_RIGHT | UI_A_TALL`;
  fields that reach the right edge → `UI_A_WIDE`; fixed-size screens (Clock, the date
  and time pickers, the sketch canvas, the USB and phone sync pictures) → centred.
  App-drawn parts use the widget's rectangle, or `ui_anchor_rect()` for a rectangle from
  the 240 × 240 design. Table columns of width 0 take the spare width.
- **Built from the size:** the launcher fits as many 57 × 66 cells as the grid holds
  (5 × 4 on 336 × 336), the calculator's keys and the month view's cells grow, the soft
  buttons share the width.
- **Silkscreen (input area):** whatever rows are left below the app area.
  `ui/silk.c` picks a layout for that room:
  - *tall* (140 rows or more; the 2.7" panel's 160): Home/Menu/Calc/Find in a row,
    the writing area below, the keyboard inside the writing area;
  - *compact* (the 4.4" panel's 80): Home and Menu in a column on the left, Calc and
    Find on the right, the writing area between them (as on the classic PDAs); the
    keyboard covers the whole silkscreen while it is open.
  The handwriting recognizer scales every stroke, so it does not care about the size.
- **Color:** on a black-and-white panel the color theme is never used and Settings
  hides the Mono/Color choice.
- **Tests:** a UI script with `# panel: NAME` in its first three lines runs on that
  panel: `tests/ui/panel_ls044.txt` (the device) and `tests/ui/panel_ls032.txt` (every
  app's main screens and the common dialogs at 336 × 336). The other scripts run on
  `jdi027`; its app area is the same 240 × 240 as the device's.
- **App API:** `pda_screen()` (pda.h revision 1) and Lua `pda.screen()` report the app's
  area, pixel pitch and whether the panel has color. An app whose `manifest.json` says
  `"screen": "any"` gets the whole app area; others get 240 × 240 at the top-left.
- **Adding a form:** design it for 240 × 240 as before and give each widget its anchor;
  check it with `--panel ls032`.

## Plan: any screen size (agreed 2026-11-24)

1. **App area from the panel.** Done 2026-11-24 (`ui_app_height()`, above). Not yet: a
   landscape or very short panel (the silkscreen at the side, or left out with writing
   on the app area and hardware buttons for Home/Menu).
2. **Forms that lay themselves out.** Done 2026-11-24 with anchors (above), for every
   built-in app and the OS dialogs.
3. **Size by millimetres, not pixels.** Not started. Fonts and minimum touch targets
   picked from the pixel pitch (`pitch_um`), so text stays readable on dense panels: on
   the 3.16" test panel (0.127 mm) today's fonts are as small as on the 2.7" JDI. Needs
   larger fonts drawn as original artwork (`assets/fonts/`), then a font set chosen at
   start-up, and forms whose widget sizes follow the font (anchors already move them).
4. **Apps ask for the screen size.** Done 2026-11-24: `pda_screen()` in pda.h revision 1,
   Lua `pda.screen()`, manifest `"screen": "any"`. The v1 constants `PDA_SCREEN_W/H`
   (240) stay the area of apps that do not ask.
5. **Test on every panel.** Done for the three simulated panels (above).

Memory: the framebuffer is width × height / 2 bytes (240 × 400 = 48 KB). A much larger
panel moves it to PSRAM or uses 1 bit per pixel for black-and-white panels.
