# Control reference

Every field each control takes, its default, and the values it gives and takes. The
[Controls](controls.md) chapter shows them in use; this chapter is for looking things up.

Fields you leave out take their default. A field a control doesn't use is ignored, so a
misspelt field name doesn't stop the app: if a control doesn't look as you asked, check
the spelling here.

## Fields every control takes

| Field | Default | |
|---|---|---|
| `id` | (required) | 1 to 65535, your choice, one per control. |
| `x`, `y` | 0, 0 | Top-left corner in the app area. |
| `w`, `h` | each control's own (below) | Size in pixels. A control is cut to fit inside the app area. |
| `tabs`, `tab` | none | The id of a tab row and a tab number from 1: the control shows only on that tab (revision 3). |
| `style` | `"classic"` | How it looks, on the kinds that have [styles](#styles-revision-8) (revision 8). |

At most 256 controls at once (32 before revision 12), on every tab and in every pane. Making a control with an id already in use is an error;
`pda.remove(id)` first.

## Revision 0 controls

These also take `text` and `font`. `text` is at most 63 bytes on labels, buttons, check
boxes and push buttons; longer text is cut. `font` is `"std"` (the default), `"bold"`,
`"large"` or `"small"`, and changes both the look and the size worked out for you.

Where the size isn't given, the width is the text's width plus room for the control's
frame or box, and the height is one line of the font plus 4 (labels: the line alone).
Lists, popups and fields have no text to measure, so **give them `w`** (and lists `h`).

### Label

```lua
pda.label{id = 1, x = 8, y = 30, text = "Name:", font = "bold", align = "left"}
```

| Field | Default | |
|---|---|---|
| `text` | `""` | |
| `align` | `"left"` | `"center"` or `"right"`: where the text sits in `w`. |

Value: none. `pda.set(id, "text")` changes the text.

### Button

```lua
pda.button{id = 2, x = 8, y = 200, text = "Done", frame = true}
```

| Field | Default | |
|---|---|---|
| `text` | `""` | |
| `frame` | `true` | `false` draws the text alone, for a button that looks like a link or an icon. |

`control(id, true)` on each tap. `pda.set(id, "text")` changes the text.

### Check box

```lua
pda.checkbox{id = 3, x = 8, y = 50, text = "Remind me", on = false}
```

| Field | Default | |
|---|---|---|
| `text` | `""` | Shown right of the box; tapping the text ticks it too. |
| `on` | `false` | Ticked. |

`control(id, on)` with `true` or `false` after each tap. `pda.get` / `pda.set` use the
same boolean.

### Push button

```lua
pda.push{id = 4, x = 8, y = 70, w = 30, text = "Day", group = 1, on = true}
```

| Field | Default | |
|---|---|---|
| `text` | `""` | |
| `group` | 0 | Push buttons sharing a group number other than 0 act as one choice: choosing one clears the rest. A tap only ever turns a push button on, so one in group 0 stays on until your code clears it: use a check box for on/off. |
| `on` | `false` | Chosen. |

`control(id, true)` when chosen. `pda.get` / `pda.set` take a boolean; setting one on
clears the others in its group.

### Field

```lua
pda.field{id = 5, x = 60, y = 30, w = 170, text = "", max = 100,
          multiline = false, readonly = false}
```

| Field | Default | |
|---|---|---|
| `text` | `""` | The starting text. |
| `max` | 100 | Longest text in bytes, 1 to 8192. Longer starting text is cut. |
| `multiline` | `false` | Wraps lines and accepts return. Give it `h` for several lines, and a scroll bar with `pda.link` if the text may not fit. |
| `readonly` | `false` | Shows text the user can't change. |

`control(id, text)` after each change. `pda.get` gives the text, `pda.set(id, "text")`
replaces it. The first field gets the cursor; `pda.focus(id)` moves it.

### List

```lua
pda.list{id = 6, x = 8, y = 110, w = 100, h = 60, items = {"Red", "Green"}, sel = 1}
```

| Field | Default | |
|---|---|---|
| `items` | none | A table of up to 1000 entries; numbers and other values show as text. |
| `sel` | none | The row chosen at the start, from 1. |
| `row_menu` | none | Revision 15: the items of a menu each row opens when the pen is held still on it; a choice calls `row_menu(id, row, item)`. |

`control(id, row)` when a row is tapped. `pda.get` gives the row or `nil`;
`pda.set(id, nil)` clears the choice. `pda.items(id, list)` replaces the rows.

### Popup

```lua
pda.popup{id = 7, x = 120, y = 110, w = 80, items = {"Low", "High"}, sel = 1}
```

| Field | Default | |
|---|---|---|
| `items` | none | As for a list. |
| `sel` | 1 | The item shown at the start. |

The popup shows its chosen item with an arrow; tapping it opens the list.
`control(id, item)` when the user chooses. `pda.get` / `pda.set` / `pda.items` as for a
list.

## Revision 3 controls

Check `pda.API_REVISION >= 3` before using these. They draw in the standard font and
don't take `font`.

### Repeat button

```lua
pda.repeatbutton{id = 10, x = 8, y = 30, text = "+"}
```

| Field | Default | |
|---|---|---|
| `text` | `""` | |
| size | text + 16 × 16 | |

`control(id, true)` when pressed, then again and again while the pen stays on it.

### Date selector

```lua
pda.datepicker{id = 11, x = 60, y = 30, w = 90, year = 2026, month = 11, day = 26}
```

| Field | Default | |
|---|---|---|
| `year`, `month`, `day` | today | All three together; years 1970 to 2099. A date that doesn't exist is an error. |
| size | 80 × 16 | |

Tapping opens the date picker. `control(id, date)` if the user chooses, with
`date = {year = 2026, month = 11, day = 30}`. `pda.get` gives the same table;
`pda.set(id, {year = ..., month = ..., day = ...})` sets it.

### Time selector

```lua
pda.timepicker{id = 12, x = 60, y = 50, w = 90, minutes = 870, none = true}
```

| Field | Default | |
|---|---|---|
| `minutes` | 540 (9:00 am); No Time with `none` | Minutes after midnight, 0 to 1439. |
| `none` | `false` | The picker offers **No Time**. |
| size | 70 × 16 | |

`control(id, minutes)` if the user chooses; `nil` for No Time. `pda.get` / `pda.set`
use the same numbers, `nil` for No Time.

### Stepper

```lua
pda.stepper{id = 13, x = 60, y = 70, min = 1, max = 12, value = 4, step = 1}
```

| Field | Default | |
|---|---|---|
| `min`, `max` | 0, 100 | From -32768 to 32767; `min` no more than `max`. |
| `step` | 1 | How far each arrow moves. |
| `value` | `min` | |
| size | 50 × 18 | |

`control(id, value)` on each step, repeating while an arrow is held.
`pda.range(id, min, max, step)` changes the range; the value is kept inside it.

### Slider

```lua
pda.slider{id = 14, x = 8, y = 90, w = 170, min = 0, max = 100, step = 5, value = 40}
```

Fields as for the stepper; size 120 × 15. The value snaps to `step`. `control(id, value)`
as the pen drags or taps.

### Progress bar

```lua
pda.progress{id = 15, x = 8, y = 110, w = 220, h = 12, min = 0, max = 100, value = 40}
```

`min`, `max` and `value` as for the stepper (`step` is not used); size 120 × 10. Display
only: no `control`. `pda.set(id, value)` moves the bar.

### Image

```lua
pda.image{id = 16, x = 200, y = 30, w = 24, h = 24, width = 16, height = 16, bits = SUN}
```

| Field | Default | |
|---|---|---|
| `bits` | none | The picture, as for `pda.bitmap`: rows of `(width + 7) // 8` bytes, leftmost pixel in the top bit, 1 for ink. Too short a string is an error. |
| `width`, `height` | `w`, `h` | The picture's size, up to 240 × 240; drawn centred in the control. |
| size | 32 × 32 | |

Display only. `pda.set(id)` redraws it.

### Tab row

```lua
pda.tabs{id = 17, x = 4, y = 18, w = 232, items = {"One", "Two"}, sel = 1}
```

| Field | Default | |
|---|---|---|
| `items` | none | The tabs' names. |
| `sel` | 1 | The tab shown at the start. |
| size | 228 × 18 | |

`control(id, tab)` when the user changes tab; controls with `tabs = <this id>` come and
go without your help. `pda.set(id, tab)` changes tab, `pda.items` renames the tabs.

### Table

```lua
pda.table{id = 18, x = 4, y = 40, w = 150, h = 105, rows = 20, cols = 2, row_h = 15,
          widths = {80, 0}, cell = draw_cell}
```

| Field | Default | |
|---|---|---|
| `rows` | 0 | Number of rows. `pda.rows(id, n)` changes it. |
| `cols` | 1 | 1 to 32. |
| `row_h` | one line of the standard font + 2 | Row height. |
| `widths` | all 0 | Each column's width, 0 to 255; columns of 0 share the width left over. |
| `cell` | none | `cell(row, col, x, y, w, h, selected)` draws one cell, over a cleared background (the selection color when `selected`: draw text in `pda.SELECT_TEXT` then). |
| `row_menu` | none | Revision 15: as for a list; `row_menu(id, row, item, col)`. |
| size | 228 × 132 | |

`control(id, row, col)` when a cell is tapped. `pda.get` gives the chosen row or `nil`;
`pda.set(id, row)` chooses one, `pda.set(id, nil)` none.

### Scroll bar

```lua
pda.scrollbar{id = 19, x = 156, y = 40, h = 105, min = 0, max = 13, page = 6}
```

| Field | Default | |
|---|---|---|
| `min`, `max` | 0, 0 | The range of positions. |
| `page` | 1 | How far a tap in the track moves. |
| `value` | `min` | |
| size | 7 × 100 | |

`pda.link(table_or_field_id, id)` ties it to a table or a multi-line field, and it then
sets its own range and keeps in step. On its own, `control(id, value)` reports each move;
`pda.range(id, min, max, page)` changes the range.

### Gadget

```lua
pda.gadget{id = 20, x = 170, y = 40, w = 62, h = 62, draw = draw_pad}
```

| Field | Default | |
|---|---|---|
| `draw` | none | `draw(id, x, y, w, h)`, called whenever the system repaints the gadget, over a cleared background. |
| size | 60 × 60 | |

No `control`: the pen inside the gadget goes to `app.pen_down(x, y, id)`,
`app.pen_move` and `app.pen_up` with the gadget's id. `pda.set(id)` asks for a repaint.

## Styles (revision 8)

Give `style` when making the control, or call `pda.style(id, style)`; a number (the C
API's `PDA_STYLE_*`) works too. An unknown name, or a style of another kind, stops the
app with an error naming the style.

| Control | `style` | What it does |
|---|---|---|
| Button | `"default"` | Thick frame; Return presses it (not while a multi-line field has the cursor). |
| | `"square"` | Square corners. |
| | `"small"` | Small font, tighter corners. Give `h` (about 14). |
| | `"icon"` | Takes `bits`, `width`, `height` (as an image; 16 × 16 by default): the picture, with the text under it if there is room, else beside it. |
| Push button | `"segment"` | One joined bar for a group placed edge to edge (overlapping by 1 pixel). |
| Check box | `"radio"` | Round; with `group`, one of the group is on and a tap never turns one off. |
| | `"switch"` | Slide switch; the size worked out is 10 pixels wider. |
| Repeat button | `"up"`, `"down"`, `"left"`, `"right"` | A bare arrow, no frame; `text` is not shown. |
| Field | `"boxed"` | A frame, the text inset 3 pixels. |
| List | `"checks"` | A check box per row. A tap toggles it and gives `control(id, row)`; no row is selected (`pda.get` gives `nil`). `pda.checked(id, row)` / `pda.checked(id, row, on)`. New `items` clear the marks. |
| | `"columns"` | An item's text after a tab (`\t`) is right-aligned. |
| Label | `"wrap"` | Word-wrapped; give `h`. Lines that don't fit whole are left out. Short text is centred up and down. |
| | `"heading"` | Bold unless `font` is set, a rule along the bottom. |
| | `"reversed"` | Title colours: light text on a dark bar, inset 3 pixels. |
| Slider | `"vertical"` | Moves up and down, minimum at the bottom; give `w` about 24 and a tall `h`. |
| | `"ticks"` | A mark at each step, or at each tenth beyond 20 steps. |
| | `"value"` | The value to the right (below, vertical). |
| Progress bar | `"segment"` | Blocks; a part-filled block counts as lit. |
| | `"chomp"` | `[---C o  o  o]` in the standard font; the mouth (`C`/`c`, accent colour) eats the dots as `value` grows. Height defaults to the font's line plus 3 (19 pixels); the designer and the guide assume that. |

Several names, separated by spaces, combine on labels, lists and sliders.

Fields take two more fields in revision 8:

| Field | Default | |
|---|---|---|
| `password` | `false` | One line, each character shown as `*`. |
| `number` | `false` | Only digits, one `-` at the start and one `.` (a `,` types a `.`). |

## Charts, calendars, keypads and icons (revision 9)

### Chart

```lua
pda.chart{id = 1, x = 8, y = 40, w = 108, h = 70, values = {12, 14, 13}, style = "bar"}
```

| Field | Default | |
|---|---|---|
| `values` | none | Whole numbers, at most 1024; each kept in -32768..32767. |
| `min`, `max` | 0, 0 | The scale. Equal: worked out from the values (bars always include 0). |
| `style` | `"line"` | `"line"`, `"bar"`, `"dots"`, `"spark"` (thin, no axes). |
| size | 120 × 60 | |

The highest and lowest values of the scale are written beside the left axis in the
small font (not for `"spark"`). Display only. `pda.set(id, values)` gives new numbers;
`pda.range(id, min, max)` a new scale.

### Month

```lua
pda.month{id = 2, x = 8, y = 40, w = 224, h = 150, year = 2026, month = 12, day = 8}
```

| Field | Default | |
|---|---|---|
| `year`, `month`, `day` | today | The month shown and the day chosen (1970-2099). |
| size | 224 × 150 | Room for six rows of days under the month's name and the weekday letters. |

A tap on a day gives `control(id, {year, month, day})`; on an arrow, the next or previous
month with `moved = true` (the day is kept, or the month's last day). Days marked with
`pda.checked(id, day, true)` are bold with a bar under them; another month starts with
none. The chosen day is highlighted and today framed. Weeks start on Sunday.

### Keypad

```lua
pda.keypad{id = 3, x = 8, y = 70, w = 150, h = 140, style = "phone"}
```

| `style` | Keys |
|---|---|
| `"digits"` (default) | 7 8 9 / 4 5 6 / 1 2 3 / `.` 0 delete |
| `"phone"` | 1 2 3 / 4 5 6 / 7 8 9 / `*` 0 `#` |
| `"hex"` | 0-5 / 6-B / C D E F and a wide delete |

Size 120 × 100. Each key types its character as if written: into the field with the
cursor, or to `char(c)` when no field has it (`"\b"` for delete). No `control`.
`pda.style(id, "hex")` changes the layout.

### Icon

```lua
pda.icon{id = 4, x = 16, y = 58, icon = "mail"}
```

| Field | Default | |
|---|---|---|
| `icon` | `"alarm"` | A name or a number from 0 (`PDA_ICON_*` in C). |
| size | 16 × 16 | A bigger control draws the icon 2, 3... times bigger, centred. |

The icons, in order (0-23): `alarm battery lock star mail warning signal wifi info check
cross heart home search gear calendar clock note person trash plus minus folder flag`.
Display only. `pda.set(id, name)` changes it; `pda.get(id)` gives its number.

### Revision 9 styles

| Control | `style` | What it does |
|---|---|---|
| Label | `"badge"` | Title colours in a rounded box as wide as the text; no text: a dot (up to 10 pixels). |
| | `"divider"` | A line across the middle; text sits in a gap 10 pixels from the left (or centred, or right, with `align`). |
| | `"dotted"` | The same, dotted. |
| | `"group"` | A frame round the label's rectangle, the text in its top line. The inside is not painted: make the label before the controls inside it. |
| | `"digits"` | Seven-segment digits filling the label's height; `0-9`, `-`, `:`, `.`, space. |
| Field | `"search"` | A magnifier, a rounded frame, and a clear button once there is text. A tap on it empties the field and gives `control(id, "")`. |
| List | `"details"` | Rows `"label\tvalue"`: labels bold, right-aligned in a column as wide as the widest; no row is selected. Combines with `"checks"`. |

A label takes one shape; `"wrap"`, `"heading"` and `"reversed"` do not apply to it.

## Revision 10

### Ink pad

```lua
pda.sketch{id = 1, x = 8, y = 90, w = 224, h = 80, style = "sign"}
```

Size 224 × 80; the ink is the inside of the frame (`w - 2` × `h - 2`), kept on the app
heap. `control(id, 1)` after each stroke. `pda.bits(id)` returns the ink (rows of
`(w + 7) // 8` bytes, most significant bit leftmost, 1 = ink), its width and its height;
`pda.set(id, bits)` sets it (a string at least that long) and `pda.set(id, nil)` clears it.
`pda.save_png(name, w, h, bits)` writes a black-and-white PNG in the app's folder and
returns `true` if it did. Style `"sign"`: a dotted line with a cross near the bottom.

### Toolbar and swatches

```lua
pda.toolbar{id = 2, x = 8, y = 176, w = 224, h = 24, items = {"plus", "minus", "trash"}}
pda.swatch {id = 3, x = 8, y = 142, w = 224, h = 26, value = pda.RED}
```

A toolbar (size 120 × 22) has a button per item, `h + 6` wide at most, from the left; an
item that is a system icon's name shows the icon, any other text is written small. A tap
gives `control(id, n)` (from 1). Swatches (size 192 × 22) are eight cells, colours 0-7
(`pda.BLACK`, `BLUE`, `GREEN`, `CYAN`, `RED`, `MAGENTA`, `YELLOW`, `WHITE`); in mono they
are black, three in four, checks, one in four, rows, columns, diagonals and white. The
chosen one is framed. `control(id, colour)`; `pda.get` / `pda.set` take the number.

### Revision 10 styles

| Control | `style` | What it does |
|---|---|---|
| Button | `"hold"` | Held for 1 second it gives `control`; letting go sooner, or sliding off, does nothing. Fills from the left as it is held; a dotted line marks it. |
| Progress bar | `"gauge"` | A half dial with a tick each tenth, the needle in the accent colour, `min` and `max` under its ends and the value under the hub. |
| | `"dots"` | One dot per value from `min` to `max` (up to 24), the current one filled. |
| Slider | `"stars"` | `max - min` stars (up to 10), 2× when the slider is 32 or more tall; lit ones in the accent colour. A tap or drag sets the value. |
| List | `"grid"` | Cells at least 52 wide, as many across as fit; `"icon\tLabel"` items (a system icon's name). Scroll arrows as for a list. |
| | `"outline"` | Levels by two leading spaces. A row followed by a deeper one is a parent with an arrow; a tap on the arrow folds it, a tap on the text chooses the row (its number among all the items). `pda.checked(id, row, on)` folds. Cannot combine with `"checks"`. |
| Field | `"combo"` | A frame with an arrow at the end; the arrow lists `items` under the field, and the choice replaces the text (`control(id, text)`). |

## Revision 11

### Scroll pane

```lua
pda.pane{id = 1, x = 0, y = 18, w = 240, h = 176, style = "frame"}
pda.label{id = 2, pane = 1, x = 4, y = 400, text = "The end"}
```

Size 232 × 180. The view is the pane less a 9-pixel scroll bar on its right (and less its
1-pixel frame with `"frame"`). Every control takes `pane`: the pane's id; its `x` and `y`
are then from the top left of the pane's content (`x` up to 1000, `y` up to 30000). The
content's height is the lowest visible control's bottom plus 2. Taps on the bar scroll a
line (16 pixels) at its arrows and a page (the view less 16) in its track, and the thumb
drags; dragging anywhere else in the pane moves the content with the pen; Up and Down
scroll the first pane with more to show by a page. No `control` call: `pda.get` and
`pda.set` give and take the scroll in pixels (kept from 0 to the content less the
view). Focusing or typing into a field in the pane scrolls it into sight. Removing the
pane removes its controls. A pane cannot go in a pane.

## Revision 34

### Words in fields

`words` (default `true`; or `pda.words(id, on)`): word suggestions and spelling
correction, as the user set them in Settings ▸ Words. While a word is typed the rest of
the likeliest word is shown highlighted after the cursor (→ or a tap takes it); with
correction on, a misspelt word is corrected when it ends, and Backspace right after puts
it back. `words = false` for names, user and host names, addresses and codes. Password
and number fields, search fields and fields with their own suggestions never have them.

## Revision 27

### Split

```lua
pda.split{id = 1, x = 0, y = 18, w = 240, h = 222, text = "Back", style = "one"}
```

Defaults: `x` 0, `y` 0, the screen's width, and down to the bottom of the app area.
`text`: the Back bar's label (default `"Back"`). `style`: `"one"` (always one side at a
time) or `"both"` (always side by side); otherwise side by side from 320 pixels wide.
Side by side: the list is two fifths of the width, at least 120 pixels while the details
keep 120, a 1-pixel line, then the details. One at a time: the Back bar (the bold font's
line plus 4 pixels, a rule under it) is over the details; a tap on its arrow and label
shows the list and calls `control(id, 1)`. `pda.get`: 1 or 2, the side shown, or 3 side
by side; `pda.set(id, 1|2)` chooses the side shown one at a time (draw with
`pda.draw_controls()`). The split draws only the bar or the line. `pda.side_size(id,
side)`: the side's width and height now.

### On a side (any control)

`split = id, side = 1|2` (default 1): `x` and `y` from the side's top-left corner (0 to
1000). The control keeps the size it was made with, cut to the side's width less `x` and
height less `y` (at least 8). It shows only while its side does (and while the split
itself is shown). A tab row on a side takes its tabs' controls with it. Not a split.

## Revision 26

### Duration selector

```lua
pda.duration{id = 1, x = 84, y = 70, w = 100, h = 16, secs = 1500, style = "seconds"}
```

`secs`: the length shown, 0 to 359999 (default 0); without `"seconds"` it is rounded
down to whole minutes. Shown as its non-zero parts, `"1 h 30 min"`, `"2 min 30 s"`, or
`"0 min"` / `"0 s"`. A tap opens the picker titled "Choose a Length"; OK sets the value
and calls `control(id, seconds)`, Cancel does nothing. `pda.get`/`pda.set`: seconds.
Default size 90 x 16.

### Countdown

```lua
pda.countdown{id = 2, x = 4, y = 92, w = 232, h = 48, secs = 300, style = "digits",
              align = "center", font = "bold", run = false}
```

`secs`: its time (default 0). `style`: `"up"` (counts up, a stopwatch), `"digits"`
(seven-segment digits as tall as the control), or both. `align`: `"left"` (default),
`"center"`, `"right"`. `font`: as a label's, for the text style. `run`: start at once.
Text `m:ss` below an hour, `h:mm:ss` from one; it stops at 359999. `pda.get`: the
seconds now; `pda.set(id, secs)` sets them (a running one keeps running from there);
`pda.run(id, on)` starts or stops it (a countdown at 0 does not start); `pda.running(id)`.
A countdown reaching 0 stops and calls `control(id, 0)`; nothing else calls `control`.
It is redrawn each second while it runs and the app is open; time passed while the app
was closed or the device off is not counted as an event, but the time shown is right
again by the clock. Default size 90 x the standard font's height.

### Week strip (month, `"week"`)

Height 46 or more. The bold heading gives the week's dates ("6 - 12 Dec 2026"), with `<`
and `>`; each day a column with its letter in the small font and its number; the chosen
day is drawn chosen, today framed, marked days bold with a bar under them. `<` / `>`
move the date a week, clear the marks and call `control(id, 0)` (the month's `moved`
field is set). A tap on a day chooses it and calls `control(id, day)`, even in the next
or last month. Marks: `pda.checked(id, 1..7, on)`, 1 = Sunday of the week shown.

### Duration dialog

`pda.prompt_duration(title, secs, seconds)`: title (default "Choose a Length"), the
seconds shown first, `true` for a seconds wheel. Returns the seconds, or `nil` for
Cancel.

## Revision 25

### Table column titles

```lua
pda.table{id = 1, x = 4, y = 42, w = 232, h = 170, rows = 8, cols = 3, cell = cell,
          heads = {"Name", "Size", "Date"}, sort = 1, desc = false}
```

`heads`: one title per column (missing ones blank, more ignored), in bold in a header row
as tall as the bold font's line plus 3 pixels, a rule under it and dotted lines between
the columns; the rows start below it, so fewer of them show.
`sort`: the column (from 1) shown as sorted at the start, `desc` true for from the end;
without `sort` the table starts unsorted. A tap on a title sets the order:
a new column from the start, the same column the other way. Then `sort(id, column,
descending)` is called; the app sorts its rows and draws the table again. `pda.sort(id)`
returns the column (or `nil`) and `descending`; `pda.sort(id, column, descending)` shows
an order (`nil`: none); `pda.heads(id, titles)` changes the titles (`nil` takes the header
away and the order with it).

### Several rows chosen (list, `"multi"`)

A tap let go on a row toggles its mark and calls `control(id, row)`; marked rows are drawn
in the chosen colours with a 1-pixel gap under each, and a pressed row shows what it will
become. `pda.checked(id)`: the marked
rows in order; `pda.checked(id, true|false)`: all or none; `pda.checked(id, row)`,
`pda.checked(id, row, on)`: one. Marks are cleared by new items. Not with `"checks"`,
`"grid"`, `"outline"`, `"details"` or `"reorder"`.

### Tree view (list, `"tree"`)

The same as `"outline icons"`. Items as an outline's (two leading spaces a level, a
parent's arrow folds it), after the spaces `"icon\tText"` with a system icon's name. Rows
are at least 18 pixels tall. Dotted lines go down from each parent beside its children and
across to each item; across to the icon for an item without children.

### Path bar (tabs, `"path"`)

`items`: the parts, the last drawn in bold, with arrows between them and a rule under the
bar. A tap let go on a part calls `control(id, part)` (from 1); nothing stays chosen.
Parts that do not fit are left out from the start and replaced by
`...`, which counts as the part just before the first one shown. A last part too long on
its own is cut short.

### Field hint

`hint` (or `pda.hint(id, text)`): up to 63 bytes in the small font, 2 pixels in, shown
only while the field is empty; never its text, never sent to `control`.

## Revision 24

### Picture view

```lua
pda.picture{id = 1, x = 0, y = 18, w = 240, h = 198, file = "pkg:images/map.png",
            style = "plain frame"}
```

Size 120 × 120. `file`: a file in the app's folder or `"pkg:path"` in its package; a PNG
(colour types 0, 2, 3, 4, 6, depths 1 to 16, not interlaced) or a baseline JPEG, at most
8192 pixels a side. Loaded at once: kept as grey, shrunk (averaged) to 393,216 pixels if
bigger, plus the view's own size for drawing, on the app heap. Drawn black on white,
dithered (Floyd-Steinberg) each time it is drawn; colour by luminance, transparency over
white. `"frame"`: a 1-pixel frame, the picture inside it. Unless `"plain"`: two 15 × 15
buttons 2 pixels in from the bottom right (zoom out, zoom in) that step through fitted,
25, 50, 100, 200, 400 and 800 % (only levels above the fitted scale), keep the point in
the view's middle there, and call `control(id, zoom)` when let go on; the pen elsewhere
drags a picture bigger than the view (kept inside its edges). A picture smaller than the
view is centred. `pda.get` the zoom (0 fitted, else 1..800 % of the picture's own
pixels); `pda.set(id, number)` zooms the same way; `pda.set(id, "name")` loads another
(returns `true`, or `false` and the view says why: "The picture could not be read.",
"This kind of picture cannot be shown.", "The picture is damaged, or is not a PNG or
JPEG.", "Not enough memory to show this picture."); `pda.set(id, nil)` empties it.
`pda.picture_size(name)`: its size from the file's header, or `nil` and `"not found"`,
`"not a PNG or JPEG picture"`, `"bad name"` or `"cannot read"`.

## Revision 23

### QR code

```lua
pda.qr{id = 1, x = 30, y = 40, w = 180, h = 180, text = "https://example.org", style = "high"}
```

Size 120 × 120. `text`: the bytes to encode (byte mode, versions 1 to 40), up to 2,953 at
`"low"`, 2,331 at medium (style 0, the default), 1,663 at `"quartile"`, 1,273 at `"high"`;
copied. The smallest version that holds the text is used, its mask chosen by the
standard's penalty rules. Drawn on the form background: a white square of (size + 8) ×
p pixels with the modules in black, p the largest whole number that fits the control's
shorter side, centred; "Too small" when p would be 0, "Too long" when no code holds the
text, nothing with no text. No `control` call, no pen. `pda.get` its size in modules (0
if none); `pda.set(id, "text")` a new code; `pda.style` a new level (the code is made
again).

### Symbol picker

`pda.pick_symbol()`: a dialog titled Symbols with an 8 × 4 grid of `` !"#$%&'()*+,-./:;<=>?@[\]^_`{|}~ ``
in the large font and a Cancel button. The cell under the pen is reversed; letting go on
it returns the character as a string. A keyboard may type one of them instead. Cancel
returns `nil`. The same dialog is **Symbols...** (`/Y`) in the Edit menu the system adds
to forms with editable fields; there it types the character into the focused field.

## Revision 22

### Text view

```lua
pda.textview{id = 1, x = 0, y = 18, w = 240, h = 200, text = "# Title\nSome **bold** text.",
             style = "frame"}
```

Size 232 × 180. `text`: the markup (up to 32,767 bytes, copied). The text sits 2 pixels in
from the edges (3 with `"frame"`), less a 9-pixel scroll bar at the right when it is taller
than the view. `control(id, target)` when a link is tapped (pressed and let go on the same
link; it shows reversed while held). `pda.get` / `pda.set(id, number)` the scroll in pixels
(kept from 0 to the text's height less the view's); `pda.set(id, "text")` new text, back at
the top. Taps on the bar scroll 16 pixels at its arrows and a page (the view less 16) in its
track; dragging the text moves it with the pen; Up and Down scroll the first pane, else the
first text view, with more to show by a page. `pda.find(id, text, dir)` and
`pda.find_bar(id)` find in it (and in fields), up to 63 characters, case ignored.

## Revision 13

### Revision 13 styles

| Control | `style` | What it does |
|---|---|---|
| Label | `"middle"` | Combines with the other label bits (not a shape). A one-line text wider than the label keeps its start and end with `...` between, both halves about half the width. Also new: a `"wrap"` label whose text does not all fit ends its last line with `...`. |
| List | `"icons"` | Items `"icon\tText"` (a system icon's name, then the row); the icon (16 × 16) at the row's left, the text 20 pixels in. Rows are at least 18 tall. Combines with `"columns"` (`"icon\tLeft\tRight"`) and `"checks"`; not with `"grid"`, `"outline"` or `"details"`. |
| List | `"reorder"` | Revision 16: a grip (three short lines) at each row's right. Dragging it carries the row; a line shows where it will go, and past the top or bottom edge the list scrolls. Letting go calls `row_moved(id, from, to)` (nothing if it is back where it was); the app moves the item. Not with `"grid"` or `"outline"`. |
| Popup | `"button"` | A rounded frame, the chosen item's text from the left, a down arrow at the right; dark while pressed. Same list and values. |
| Field | `"suggest"` | Boxed. While focused, with the cursor at the end of a text that one of `items` starts with (letters in any case) and is longer than, the rest of that item (the first in order) is drawn chosen after the cursor. Return, or a tap to the right of the text, replaces the text with the item and gives `control(id, text)`. Return then no longer presses a default button. |
| | `"view"` | Boxed, wrapped, read-only (`multiline` and `readonly` are set). A 9-pixel scroll bar inside the frame at the right: its arrows scroll a line, its track a page (the lines shown less one), its thumb drags. Taller text than fits is shown from the top. |
| Stepper | `"inline"` | `[-]` and `[+]` boxes at the ends (as wide as the stepper is tall, at most 20), the value between, all framed. A tap or hold steps by `step`; an end that cannot go further is faint. |
| | `"wheel"` | Framed. The middle third: the value (bold) between two lines; the top third: value − step, the bottom: value + step, small and faint (missing past `min` or `max`). A tap on the top or bottom third moves to it. |
| | `"pages"` | `< value of max >`, no frame; the arrows are the end thirds as for inline. |
| Progress bar | `"meter"` | A frame 5 pixels narrower than the control, filling from the bottom in the accent colour; ticks at 0, ¼, ½, ¾ and full in the 5 pixels to its right. |
| | `"busy"` | Diagonal stripes in a rounded frame; value mod 8 shifts them 2 pixels a step. No timer. |
| Slider | `"hearts"`, `"dots"` | As `"stars"` (they include it), drawn as hearts or as filled dots and rings. |
| Tab row | `"segment"` | A rounded frame divided into equal parts; the chosen one dark with bold light text. Same values and pages as plain tabs. |
| | `"bottom"` | Plain tabs upside down: the line along the top, the tabs below it, the chosen one longer and open to the page above. |
| Scroll bar | `"arrows"` | The up arrow in the top half, the down arrow in the bottom half, no track; the halves step by one and repeat while held. Hidden, like any scroll bar, when there is nothing to scroll. |

### Number dialog

`pda.prompt_number(title, label, value, min, max)`: a box with the label, a boxed field
holding `value` (clamped to the range), "From min to max" under it, a keypad
(7 8 9 / 4 5 6 / 1 2 3 / − 0 delete), OK and Cancel. Typing works too. `−` changes the
sign wherever the cursor is, and only when `min` is below 0; `.` and `,` are ignored. OK
(or Return) with an empty field, or a number out of range, keeps the box open and shows
the range line dark. Returns the number (an integer), or nil.

## Values at a glance

| Control | `control(id, ...)` | `pda.get(id)` | `pda.set(id, v)` |
|---|---|---|---|
| Label | (never) | (nothing useful) | text |
| Button, repeat button | `true` | `true` | text |
| Check box, push button | boolean | boolean | boolean |
| Field | text | text | text |
| List, table | row (table: row, col) | row or `nil` | row or `nil` |
| Check list | the row toggled | `nil` | — (`pda.checked`) |
| Popup, tab row | item / tab from 1 | item / tab | item / tab |
| Stepper, slider, scroll bar | number | number | number |
| Progress bar | (never) | number | number |
| Date selector | `{year, month, day}` | the same | the same |
| Time selector | minutes or `nil` | minutes or `nil` | minutes or `nil` |
| Image, gadget | (never) | — | no value: redraw |
| Chart | (never) | — | values (a table) |
| Month | `{year, month, day[, moved]}` | `{year, month, day}` | the same |
| Keypad | (never: it types) | — | — |
| Icon | (never) | number | name or number |
| Ink pad | `1` (a stroke) | — | bits or `nil` (`pda.bits`) |
| Toolbar | button from 1 | — | — |
| Swatch | colour 0-7 | colour | colour |
| Pane | — | pixels scrolled | pixels to scroll to |

`pda.set` redraws the control. A value of the wrong kind (text for a slider, say) stops
the app with an error naming `set`, as does an id with no control.

## Calls on any control

| Call | |
|---|---|
| `pda.show(id, visible)` | Hide (`false`) or show it again. `pda.show(id)` shows. |
| `pda.remove(id)` | Take it away; its id can be used again. |
| `pda.clear_controls()` | Take every control away. |
| `pda.draw_controls()` | Repaint every control, after drawing over them. |
| `pda.ontab(id, tabs_id, n)` | Put it on tab `n`; `pda.ontab(id)` takes it off any tab. |
| `pda.style(id, style)` | Change its look (revision 8); redraws it. |
