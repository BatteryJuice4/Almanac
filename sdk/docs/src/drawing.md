# Drawing

Controls cover most screens, but sometimes you need to draw: a big number, a chart, a
game. Drawing happens in the app area, 240 × 240 pixels with (0, 0) at the top left, and
is clipped to it.

## When to draw

Draw in `draw()`. The system calls it after `start()` and whenever the screen needs
repainting, and it has drawn the controls first. When something changes, redraw just
that part: call `draw()` yourself, as Tally does, or a smaller function that paints one
area.

The screen keeps what you draw: you don't redraw every frame, only what changed. That
matters on this device, which sends only the changed lines to its display.

## Shapes and text

| Call | |
|---|---|
| `pda.clear([color])` | Fill the app area (default `BG`). |
| `pda.pixel(x, y, [color])` | One pixel. |
| `pda.line(x0, y0, x1, y1, [color])` | |
| `pda.rect(x, y, w, h, [color])` | Outline (default `FRAME`). |
| `pda.fill_rect(x, y, w, h, [color])` | Filled (default `TEXT`). |
| `pda.round_rect(x, y, w, h, [radius], [color])`, `pda.fill_round_rect(...)` | Corners of radius 0–8 (default 4). |
| `pda.circle(cx, cy, r, [color])` | Filled circle. |
| `pda.bitmap(x, y, w, h, bits, [color])` | A 1-bit picture ([Images](controls.md#images-revision-3)). |
| `pda.text(x, y, s, [font], [color])` | Text with its top at `y`; returns the x where it ends. |
| `pda.text_width(s, [font])`, `pda.font_height([font])` | For laying text out. |

Fonts are `"std"` (the default), `"bold"`, `"large"` and `"small"`. They're the
system's own bitmap fonts and show plain ASCII characters.

```lua
local s = tostring(count)
pda.text((pda.SCREEN_W - pda.text_width(s, "large")) // 2, 80, s, "large")
```

## Colors: use the theme roles

Almanac's own screen is black and white, and other devices may have color. The user
chooses. Rather than naming colors, name what a color is **for**:

| Role | For |
|---|---|
| `pda.BG` | Background |
| `pda.TEXT` | Text and ink |
| `pda.FRAME` | Outlines |
| `pda.ACCENT` | Something to stand out |
| `pda.SELECT_BG`, `pda.SELECT_TEXT` | A chosen item, and text on it |
| `pda.FIELD_LINE` | Underlines of fields |
| `pda.INK` | The pen's ink, when the user draws |
| `pda.TITLE_BG`, `pda.TITLE_TEXT` | The title tab |

Each role is black or white in black-and-white mode and a fitting color in color mode,
so your drawing matches the system in both. `pda.color_mode()` says which is on.

The eight panel colors (`pda.BLACK`, `BLUE`, `GREEN`, `CYAN`, `RED`, `MAGENTA`, `YELLOW`,
`WHITE`) exist for things that really are colored, like a map. In black-and-white mode
each turns into black or white, so check that your screen still makes sense.

## Pictures you draw yourself

A [picture control](controls.md) shows a PNG or JPEG with zoom buttons. To draw one
yourself, say as a game's background or with your own changes, decode it to shades of grey:
`pda.decode_picture(name, box_w, box_h)` returns its width, height and a string of bytes, 0
black to 255 white, a row after another, shrunk to fit the box. Change the bytes if you like,
then draw them with `pda.gray(x, y, w, h, bytes)`, dithered black on white as the picture
control shows pictures.

```lua
{{#include ../../examples/darkroom.pda/main.lua:decode}}
```

```lua
{{#include ../../examples/darkroom.pda/main.lua:draw}}
```

Decode once, in `start`, not in `draw`: reading a picture takes far longer than drawing it.

## Drawing with the pen

Pen events outside controls come to `pen_down`, `pen_move` and `pen_up` with app-area
coordinates. `sdk/examples/hello.pda` has a drawing box; for a self-contained area, a
[gadget](controls.md#gadgets-revision-3) is tidier, because its pen events carry its id
and the system repaints it for you.

## Devices with keys and no touch screen

Some devices have arrow keys and an OK key instead of a touch screen. Controls work there by
themselves. For what you draw yourself, say where the pen could tap (revision 65): single places, or
a grid of equal cells. The system moves a frame over them with the arrows, and OK calls your
`pen_down` and `pen_up`, so a game played with the pen needs only this, at the end of its drawing:

```lua
{{#include ../../examples/tiles.pda/main.lua:key_spots}}
```

With a touch screen the call does nothing. If there is more to scroll to past a side, name it in
`edges` (`"udlr"`) and the arrow comes to your `key` function there; with all four on one place, such
as a map, every arrow is yours and the Back key goes on to the controls. Your `spot(place, cell)`
function hears where the frame went, for a line that says what is under it.

## Other screen sizes

The app area is 240 × 240 on today's Almanac, and your app always gets exactly that
unless its manifest says `"screen": "any"`. Then it gets the whole app area of whatever
device it runs on, which can be bigger. Ask for the size with `pda.screen()` (revision
1), which also gives the size of a pixel, so you can size things in millimetres:

```lua
local s = pda.screen()   -- {width = 240, height = 240, pitch_um = 284, color = false}
```
