# Displays and screen sizes

The firmware is meant to run on more than one device: a different screen in a later
version, or a newer device on the same (or updated) firmware. So the OS, the apps and the
UI must not assume one screen size (user, 2026-11-24). This file lists the panels and
says how the UI adapts to them.

## Panels

| Name (`--panel`) | Part | Pixels (portrait) | Pixel pitch | Color | Status |
|---|---|---|---|---|---|
| `jdi027` | JDI LPM027M128C, 2.7" memory-in-pixel | 240 × 400 | 0.147 mm | 8 colors | First choice; the user found its text too small (2026-11-24) |
| `ls044` | Sharp LS044Q7DH01, 4.4" memory LCD | 240 × 320 | ~0.284 mm | Black and white | Proposed replacement (2026-11-24), being tried in the simulator |

Every panel is described to the software by `hal_lcd_info()` (`firmware/hal/hal.h`): its
name, width and height in portrait, its pixel pitch and whether it shows color. The
board picks the panel (today always `jdi027`); the simulator picks it with
`--panel NAME`, and `--true-size` shows it at its real size.

### LS044Q7DH01 notes (check against Sharp's datasheet before the schematic)
- 320 × 240 native (landscape); the driver turns it to portrait. Active area 90.8 × 68.4 mm.
- Supply 5 V (4.8–5.5 V); logic inputs at 3 V. Needs a small 5 V boost (power design
  change: ask before adding it).
- 3-wire SPI at 1–2 MHz: a full screen is about 10 KB, about 40–80 ms; usually only
  a few changed lines are sent. EXTCOMIN 1–20 Hz (the RTC's 1 Hz output, as now).
- Typical power from a module datasheet: about 250 µW with a still image, 650 µW
  updating once a second. Confirm with Sharp's current-consumption table.
- Sold by DigiKey, Mouser, Future, LCSC/JLCPCB (C17362093). Azumo sells it with a front
  light fitted.

## How the UI adapts today

- **Framebuffer:** sized from the panel at start-up (`ui_fb_width()`, `ui_fb_height()`),
  4 bits per pixel, inside a buffer reserved for the largest panel the build supports
  (`HAL_LCD_MAX_WIDTH` × `HAL_LCD_MAX_HEIGHT`, 240 × 400 now).
- **App area:** 240 × 240 at the top on both panels, so every app runs unchanged.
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
  panel (`tests/ui/panel_ls044.txt`). Every other script runs on `jdi027`.

## Plan: any screen size (not started; agreed in principle 2026-11-24)

Done so far is the OS's own part. Apps still lay out their forms in fixed pixel
coordinates inside a 240 × 240 app area. To fit any future screen:

1. **App area from the panel.** Replace the fixed `UI_APP_AREA_H` (240) with a run-time
   app rectangle (`ui_app_rect()`), worked out from the panel's size and pixel pitch:
   e.g. a wider or taller panel gives apps more room, a very short one may move the
   silkscreen to the side or leave it out (writing on the app area, hardware buttons for
   Home/Menu).
2. **Forms that lay themselves out.** Widgets get positions relative to the form (anchors
   to the edges, or simple rows and columns) instead of absolute pixels, so a form
   stretches to the app area. Lists, tables, memo text and the Date Book grid already
   fill the space they are given; the work is mostly in the form definitions of each app.
3. **Size by millimetres, not pixels.** Pick fonts and minimum touch-target sizes from
   the pixel pitch (`pitch_um`), so text stays readable and buttons stay big enough for a
   stylus on dense and coarse panels alike. This needs larger font sizes (original
   artwork, `assets/fonts/`).
4. **Apps ask for the screen size.** `pda.h` gets a call that returns the app area (and
   Lua a matching function), in a new API version. **This changes the public API: ask
   the user first** (CLAUDE.md §6). The v1 constants `PDA_SCREEN_W/H` (240) keep working
   for old apps, which are shown in a 240 × 240 area.
5. **Test on every panel.** Screenshot tests for each supported panel, not only `jdi027`.

Memory: the framebuffer is width × height / 2 bytes (240 × 400 = 48 KB). A much larger
panel moves it to PSRAM or uses 1 bit per pixel for black-and-white panels.
