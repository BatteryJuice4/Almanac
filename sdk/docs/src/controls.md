# Controls

Controls are the system's buttons, fields, lists and so on. Using them makes your app
look and behave like the rest of the device, in black and white or color, and saves you
drawing and tracking the pen yourself.

All the screenshots here come from `sdk/examples/controls.pda`, which puts every control
on one of four tabs. Read its `main.lua` alongside this chapter.

## Making a control

Each kind of control has a function that takes a table of fields:

```lua
pda.button{id = 1, x = 8, y = 30, text = "OK"}
```

- `id` (required): a number from 1 to 65535 that you choose. Each control needs its own.
- `x`, `y`: the top-left corner in the app area (240 × 240, (0, 0) at the top left).
- `w`, `h`: the size. Most controls work one out from their text if you leave it off.
- `text`, `font` (`"std"`, `"bold"`, `"large"`, `"small"`), and fields of each kind.
- `tabs`, `tab`: put the control on a tab ([below](#tabs)).

[Control reference](control-fields.md) lists every field of every control, with its
default. An app can have up to 256 controls at once (32 before revision 12). Make them in `start()`. When one is used, the system
calls `app.control(id, value)`. Ask for a control's value at any time with
`pda.get(id)` and change it with `pda.set(id, value)`; `pda.show(id, false)` hides it.

## The basic controls

<div class="shots">
<figure><img class="shot" src="img/ctl-basics.png" alt="Basic controls"><figcaption>Label, field, check box, push buttons, popup, list, button</figcaption></figure>
<figure><img class="shot" src="img/ctl-popup.png" alt="A popup open"><figcaption>A popup, open</figcaption></figure>
</div>

| Control | Made with | `control` value |
|---|---|---|
| **Label**: text | `pda.label{text = "Name:", font = "bold", align = "left"}` | (none) |
| **Button** | `pda.button{text = "OK"}`; `frame = false` for no frame | `true` |
| **Check box** | `pda.checkbox{text = "Remind me", on = true}` | `true` / `false` |
| **Push buttons**: one of a group | `pda.push{text = "Low", group = 1, on = true}` | `true` when chosen |
| **Field**: text entry | `pda.field{text = "", max = 100, multiline = false, readonly = false}` | the text, after each change |
| **List** | `pda.list{h = 56, items = {"a", "b"}, sel = 1}` | the row, from 1 |
| **Popup**: a choice that opens a list | `pda.popup{items = {"Daily", "Weekly"}, sel = 1}` | the item, from 1 |

Push buttons with the same `group` act together: choosing one clears the others (for an
on/off choice on its own, use a check box). `pda.items(id, list)` gives a list or popup new
items.

The first field gets the cursor; characters the user writes or types go into the field
that has it (`pda.focus(id)` moves it).

## Dates and times (revision 3)

<div class="shots">
<figure><img class="shot" src="img/ctl-dates.png" alt="Date and time selectors and a stepper"><figcaption>Date and time selectors, a stepper</figcaption></figure>
<figure><img class="shot" src="img/ctl-pick-date.png" alt="The date picker"><figcaption>Tapping the date opens the picker</figcaption></figure>
<figure><img class="shot" src="img/ctl-pick-time.png" alt="The time picker"><figcaption>…and the time</figcaption></figure>
</div>

A **date selector** or **time selector** shows a value in a dotted frame. Tapping it
opens the system's picker, the same one the Date Book uses. If the user chooses (rather
than cancelling), `control` is called:

```lua
pda.datepicker{id = 11, x = 70, y = 47, w = 90, year = 2026, month = 11, day = 26}
pda.timepicker{id = 12, x = 70, y = 71, w = 90, minutes = 14 * 60 + 30, none = true}
```

- A date selector's value is a table, `{year = 2026, month = 11, day = 30}`. Without a
  date it starts at today.
- A time selector's value is minutes after midnight (870 is 2:30 pm), or `nil` for no
  time. `none = true` adds **No Time** to the picker.

Dates show as `11/30/26` and times as `2:30 pm` for now; the user's own formats will
follow when Settings has them.

## Numbers (revision 3)

<div class="shots">
<figure><img class="shot" src="img/ctl-levels.png" alt="Slider, progress bar, repeat buttons and image"><figcaption>Slider, progress bar, repeat buttons, an image</figcaption></figure>
<figure><img class="shot" src="img/ctl-slid.png" alt="The slider moved"><figcaption>The bar follows the slider</figcaption></figure>
</div>

| Control | Made with | `control` value |
|---|---|---|
| **Stepper**: a number with up and down arrows | `pda.stepper{min = 1, max = 12, value = 4, step = 1}` | the number |
| **Slider** | `pda.slider{min = 0, max = 100, step = 5, value = 40}` | the value |
| **Progress bar**: shows a level | `pda.progress{min = 0, max = 100, value = 40}` | (display only) |
| **Repeat button**: repeats while held | `pda.repeatbutton{text = "+"}` | `true`, again and again |

The stepper's arrows repeat while held too. Values snap to `step`.
`pda.range(id, min, max, step)` changes the range later. In the example, moving the
slider sets the progress bar:

```lua
function app.control(id, value)
  if id == ID_LEVEL then
    pda.set(ID_BAR, value)
  end
end
```

## Images (revision 3)

An **image** control shows a 1-bit picture, centred in the control:

```lua
pda.image{id = 16, x = 190, y = 96, w = 24, h = 24, width = 16, height = 16, bits = SUN}
```

`bits` is a string of rows, `(width + 7) // 8` bytes each, the leftmost pixel in the top
bit, 1 for ink, the same format `pda.bitmap` draws. `string.char(...)` builds one from
numbers; the example draws a sun this way.

## Tables and scroll bars (revision 3)

<div class="shots">
<figure><img class="shot" src="img/ctl-table.png" alt="A table with a scroll bar and a gadget"><figcaption>A table, its scroll bar, a gadget</figcaption></figure>
<figure><img class="shot" src="img/ctl-scrolled.png" alt="Scrolled"><figcaption>Scrolled, with a dot drawn in the gadget</figcaption></figure>
<figure><img class="shot" src="img/ctl-row.png" alt="A row tapped"><figcaption>A row tapped</figcaption></figure>
</div>

A **table** is rows and columns whose cells your app draws. You tell it how many rows
and columns there are and give it a function that draws one cell:

```lua
local function cell(row, col, x, y, w, h, selected)
  local fg = selected and pda.SELECT_TEXT or pda.TEXT
  pda.text(x + 2, y + 1, PLANETS[row][col], "std", fg)
end

pda.table{id = 30, x = 4, y = 44, w = 150, h = 105, rows = #PLANETS, cols = 2,
          row_h = 15, widths = {80, 0}, cell = cell}
```

The table paints each cell's background first (the selection color for the chosen row)
and calls `cell` only for the rows on screen, so a table of thousands of rows is as quick
as a table of ten. A width of 0 shares out the space left. Tapping a cell calls
`control(id, row, col)`. When your data changes, `pda.rows(id, n)` tells the table.

A **scroll bar** joined to a table with `pda.link(table_id, scrollbar_id)` keeps itself
in step: scrolling the bar moves the table and the other way round.

```lua
pda.scrollbar{id = 31, x = 156, y = 44, w = 7, h = 105}
pda.link(30, 31)
```

A scroll bar works with a multi-line field too. On its own, give it `min`, `max` and
`page`; its value comes to `control`.

## Gadgets (revision 3)

A **gadget** is an area that belongs to your app: you draw it, and the pen inside it
comes to you. Use one for a drawing pad, a chart or a game board, anything the other
controls don't cover.

```lua
pda.gadget{id = 32, x = 170, y = 58, w = 62, h = 62, draw = draw_pad}

function app.pen_down(x, y, id)
  if id == 32 then
    -- remember the point, then redraw the gadget:
    pda.set(32)
  end
end
```

`draw(id, x, y, w, h)` is called whenever the system repaints the gadget, over a cleared
background. `pda.set(id)` with no value asks for a repaint.

## Tabs (revision 3)

<div class="shots">
<figure><img class="shot" src="img/ctl-tabs.png" alt="A tab row"><figcaption>A row of tabs</figcaption></figure>
</div>

A **tab row** lets one screen hold more than fits. Put any control on a tab with the
`tabs` and `tab` fields, and the system shows it only while that tab is chosen:

```lua
pda.tabs{id = 1, x = 4, y = 18, w = 232, items = {"Dates", "Levels", "Table", "Basics"}}
pda.slider{id = 21, x = 60, y = 48, w = 170, tabs = 1, tab = 2}
```

Switching tabs needs no code at all. `control(id, tab)` still tells you, in case you want
to do something; `pda.set(tabs_id, n)` changes the tab from your code, and
`pda.ontab(id, tabs_id, n)` moves a control onto a tab later. Keep a tab row to a few
short names: four fit comfortably across the screen.

## Styles (revision 8)

<div class="shots">
<figure><img class="shot" src="img/style-buttons.png" alt="Button, push button, check box and repeat button styles"><figcaption>Buttons, segments, radios, switches, arrows</figcaption></figure>
<figure><img class="shot" src="img/style-text.png" alt="Heading, boxed and password fields, a check list and two columns"><figcaption>Heading, boxed fields, a check list, columns</figcaption></figure>
<figure><img class="shot" src="img/style-bars.png" alt="Slider and progress bar styles"><figcaption>Sliders and progress bars</figcaption></figure>
</div>

Many controls come in more than one look. Give `style` when you make the control, or
change it later with `pda.style(id, style)`; `"classic"` is the original look. A style
is only a different way of drawing the same control, so it costs the device nothing.
The **Styles** example (`sdk/examples/styles.pda`) has every one:

```lua
{{#include ../../examples/styles.pda/main.lua:buttons}}
```

- **Buttons:** `"default"` draws a thick frame, and Return presses it: give it to the
  one button that finishes the form. `"square"` and `"small"` change the shape and size;
  `"icon"` shows a picture (`bits`, `width`, `height`, as for an image) with the text
  under it.
- **Push buttons:** `"segment"` joins a group into one bar. Place them edge to edge,
  each overlapping the last by one pixel.
- **Check boxes:** `"radio"` is round, and with a `group` exactly one is on.
  `"switch"` is an on/off switch, for settings that take effect at once.
- **Repeat buttons:** `"up"`, `"down"`, `"left"` and `"right"` are bare arrows.
- **Fields:** `"boxed"` draws a frame. Separately, `password = true` shows `*`s and
  `number = true` takes only a number.
- **Lists:** `"checks"` puts a check box on every row (`pda.checked(id, row)` reads it,
  `pda.checked(id, row, true)` sets it); `"columns"` right-aligns whatever follows a tab
  (`"Monday\t3"`).
- **Labels:** `"wrap"` wraps the text over the label's height, `"heading"` makes a bold
  heading with a rule, `"reversed"` a dark bar such as a status line.
- **Sliders:** `"vertical"`, `"ticks"` and `"value"` (the number beside it).
- **Progress bars:** `"segment"` draws blocks; `"chomp"` draws a row of dots that a
  mouth eats from left to right as the bar fills, like the *ILoveCandy* bar of Arch
  Linux's pacman:

<div class="shots">
<figure><img class="shot" src="img/style-chomp.png" alt="The chomp progress bar at 40%"><figcaption>"chomp" at 40%</figcaption></figure>
<figure><img class="shot" src="img/style-bars-color.png" alt="The bars in colour"><figcaption>In colour</figcaption></figure>
</div>

Labels, lists and sliders can take several at once: `style = "vertical ticks value"`.
The [Control reference](control-fields.md#styles-revision-8) lists every style.

Controls on every tab count together towards the form's limit: 256 at once since
revision 12, 32 before. The Styles example was written for the old limit, so it makes
each tab's controls when the tab is chosen and removes the last tab's, keeping their
values in a table in between: still a good way to build a form with very many controls,
or one that must also run on older systems.

## Charts, calendars, keypads and icons (revision 9)

<div class="shots">
<figure><img class="shot" src="img/w-charts.png" alt="A line chart, a bar chart, dots and a spark line"><figcaption>Charts: line, bar, dots, spark</figcaption></figure>
<figure><img class="shot" src="img/w-month.png" alt="A month calendar with busy days in bold"><figcaption>A month, busy days marked</figcaption></figure>
<figure><img class="shot" src="img/w-keypad.png" alt="A field and a number keypad"><figcaption>A keypad typing into a field</figcaption></figure>
</div>

Four new controls cover things many apps draw for themselves. The **Widgets** example
(`sdk/examples/widgets.pda`) shows them all.

A **chart** draws a list of whole numbers. It fits its scale to them unless you give
`min` and `max`, and `pda.set(id, values)` replaces them:

```lua
{{#include ../../examples/widgets.pda/main.lua:charts}}
```

A **month** calendar lets the user pick a day. Mark the days that have something on with
`pda.checked(id, day, true)`; they are drawn bold. The arrows change the month and tell
you with `moved = true`, so you can mark the new month's days:

```lua
{{#include ../../examples/widgets.pda/main.lua:month}}
```

A **keypad** types into whichever field has the cursor, so a number entry screen needs
no code for its keys. Choose `"digits"`, `"phone"` or `"hex"`:

```lua
{{#include ../../examples/widgets.pda/main.lua:keypad}}
```

An **icon** shows one of the system's 24 icons by name (`"mail"`, `"alarm"`, `"wifi"`,
...; the [Control reference](control-fields.md#charts-calendars-keypads-and-icons-revision-9)
lists them).

The new label, field and list styles finish a screen:

<div class="shots">
<figure><img class="shot" src="img/w-more.png" alt="A group box of icons with badges, big digits, a divider, a search field and detail rows"><figcaption>Group box, badges, digits, divider, search, details</figcaption></figure>
<figure><img class="shot" src="img/w-more-color.png" alt="The same in colour"><figcaption>In colour</figcaption></figure>
</div>

```lua
{{#include ../../examples/widgets.pda/main.lua:more}}
```

- **`"badge"`** puts a short text (a count) in a dark box; with no text it is a dot.
- **`"divider"`** and **`"dotted"`** draw a line across, with the text in a gap.
- **`"group"`** frames a set of controls with a caption. Make it before the controls it
  holds, so they are drawn over it.
- **`"digits"`** draws big seven-segment digits, for a clock or a timer.
- A **`"search"`** field has a magnifier and a button that clears it.
- A **`"details"`** list shows `"label\tvalue"` rows like a contact card.

## Ink pads, toolbars, swatches and more styles (revision 10)

<div class="shots">
<figure><img class="shot" src="img/tk-input.png" alt="A star rating, a combo field, a signed ink pad and a hold button"><figcaption>Stars, a combo field, an ink pad, a hold button</figcaption></figure>
<figure><img class="shot" src="img/tk-show.png" alt="A gauge, page dots, pattern swatches and a toolbar"><figcaption>A gauge, page dots, swatches, a toolbar</figcaption></figure>
<figure><img class="shot" src="img/tk-lists.png" alt="An icon grid and a folding outline"><figcaption>An icon grid and an outline</figcaption></figure>
</div>

The **Toolkit** example (`sdk/examples/toolkit.pda`) shows the third set. Most are styles of
controls you already know:

```lua
{{#include ../../examples/toolkit.pda/main.lua:input}}
```

- **`"stars"`** turns a slider into a rating.
- A **`"combo"`** field offers its `items` from an arrow at its end, and still takes
  typing.
- **`pda.sketch`** is an ink pad: the user writes or signs in it. Read the ink with
  `pda.bits(id)` and save it as a PNG:

```lua
{{#include ../../examples/toolkit.pda/main.lua:save}}
```

- A **`"hold"`** button fires only after it is held for a second, filling as it goes:
  use it where a slip of the stylus would lose something.

```lua
{{#include ../../examples/toolkit.pda/main.lua:show}}
```

- **`"gauge"`** and **`"dots"`** are two more ways to draw a progress bar: a dial, and the
  page dots of a set of pages.
- **`pda.swatch`** chooses one of eight colours. In mono each is a pattern instead, so an
  app can let the user pick either without asking which the screen shows.
- **`pda.toolbar`** is a row of icon buttons.

<div class="shots">
<figure><img class="shot" src="img/tk-show-color.png" alt="The Show tab in colour"><figcaption>In colour</figcaption></figure>
</div>

```lua
{{#include ../../examples/toolkit.pda/main.lua:lists}}
```

- A **`"grid"`** list shows `"icon\tLabel"` items as icons, like a launcher.
- An **`"outline"`** list indents with two spaces a level; the arrows fold and open the
  parents.

## Scroll panes (revision 11)

<div class="shots">
<figure><img class="shot" src="img/pane-top.png" alt="A settings page in a pane, at its top"><figcaption>A long page in a pane</figcaption></figure>
<figure><img class="shot" src="img/pane-end.png" alt="The same page scrolled to its end"><figcaption>Scrolled to its end</figcaption></figure>
<figure><img class="shot" src="img/pane-color.png" alt="The page in colour"><figcaption>In colour</figcaption></figure>
</div>

Some pages are longer than the screen: a settings page with many options, a form with
many fields. Put them in a **pane**, an area that scrolls. The title, the buttons under
the pane and anything else outside it stay where they are. The **Long Page** example
(`sdk/examples/longpage.pda`) builds a page from a table:

```lua
{{#include ../../examples/longpage.pda/main.lua:pane}}
```

- `pane = ID_PANE` puts a control in the pane. Its `y` is measured down the pane's
  content, and can be far past the bottom of the screen.
- The pane draws a scroll bar along its right edge (9 pixels), so keep controls clear of
  it. The user can also drag the page itself, or press Up and Down.
- Its value is how far down it is scrolled, in pixels. The Top button scrolls back:

```lua
{{#include ../../examples/longpage.pda/main.lua:top}}
```

- A field in the pane comes into sight when it is focused or typed into.
- The page is as long as the controls in it, so hiding controls (on tabs, say) shortens
  it.
- The pane and the controls in it count towards the form's 256 controls.

## Keyboard focus (revision 28)

![The Order example with the focus on the list](images/order-list.png)

With a keyboard (Bluetooth or the keyboard sled), **Tab** and **Shift+Tab** move a focus
from control to control in the order your app made them. A dotted ring shows where it is
until the pen is used again. **Enter** or **Space** works the control as a tap would;
**Up** and **Down** choose a row in a list or table (Enter sends it), **Left** and
**Right** change a slider, a stepper, a tab row or a month's day. A field the focus
reaches takes the typing. Hidden and disabled controls are passed over, and so are labels,
pictures and other controls you cannot work.

You need no code for this: make your controls in the order a person fills the form in.
`pda.focus(id)` moves the focus to any control it can reach (a field also gets the cursor),
and `pda.get_focus()` says which control has it.

```lua
{{#include ../../examples/order.pda/main.lua:form}}
```

## Two sides: a list and its details (revision 27)

<div class="shots">
<figure><img class="shot" src="img/birds-list.png" alt="A list of garden birds, Robin to Magpie, filling the screen under the title Birds"><figcaption>One side at a time: the list</figcaption></figure>
<figure><img class="shot" src="img/birds-detail.png" alt="A Back bar with a left arrow at the top; Song thrush in large letters, Turdus philomelos small under it, a few lines about the bird with spotted below in bold, and a check box Seen this year at the bottom"><figcaption>The details, with Back</figcaption></figure>
<figure><img class="shot" src="img/birds-wide.png" alt="On a wider screen, the list of birds on the left with Great tit chosen, a line, and Great tit's details on the right"><figcaption>Side by side on a wider screen</figcaption></figure>
</div>

Many apps are a list and the details of the row chosen. A **split** lays that out for
the screen the app is on: side by side when there is room, otherwise one side at a time
with a Back bar. The **Birds** example (`sdk/examples/birds.pda`) puts its controls on
the two sides:

```lua
{{#include ../../examples/birds.pda/main.lua:split}}
```

When a row is chosen, it shows the details, going to them only when the sides are not
both on the screen:

```lua
{{#include ../../examples/birds.pda/main.lua:choose}}
```

## Durations, countdowns and week strips (revision 26)

<div class="shots">
<figure><img class="shot" src="img/timers-running.png" alt="A week strip from 6 to 12 December 2026 with Monday and Tuesday in bold and Wednesday 9 chosen; Work for: 5 min in a dotted frame; 4:57 in large seven-segment digits; buttons Pause, Reset and Choose...; This session: 0:03"><figcaption>A countdown running</figcaption></figure>
<figure><img class="shot" src="img/timers-picker.png" alt="The duration picker titled Choose a Length: 25 min at the top, wheels for Hours and Minutes, eight quick buttons from 1 min to 2 h, OK and Cancel"><figcaption>The duration picker</figcaption></figure>
<figure><img class="shot" src="img/timers-done.png" alt="The countdown at 0:00, Wednesday 9 now in bold in the week strip, This session: 1:00, and the words Time's up: a session done"><figcaption>Time's up</figcaption></figure>
</div>

The **Timers** example (`sdk/examples/timers.pda`) is a small focus timer. A **week
strip** is a month calendar showing one week; the app marks the days a session finished:

```lua
{{#include ../../examples/timers.pda/main.lua:week}}
```

```lua
{{#include ../../examples/timers.pda/main.lua:marks}}
```

A **duration selector** shows a length of time and opens the duration picker when
tapped. A **countdown** counts down by itself (or up, with `style = "up"`), redrawing
each second, and calls `control(id, 0)` when it reaches 0:

```lua
{{#include ../../examples/timers.pda/main.lua:countdown}}
```

The same picker is a dialog too:

```lua
{{#include ../../examples/timers.pda/main.lua:prompt}}
```

## Sorting, choosing several, trees and paths (revision 25)

<div class="shots">
<figure><img class="shot" src="img/browse-sorted.png" alt="A table of files with the column titles Name, Size and Date in bold, an arrow pointing down beside Date, the newest file first"><figcaption>Sorted by date, newest first</figcaption></figure>
<figure><img class="shot" src="img/browse-tree.png" alt="A path bar reading ..., Winter walk, lane.jpg above a tree of folders and files with icons and dotted lines joining them, lane.jpg chosen"><figcaption>A path bar and a tree</figcaption></figure>
<figure><img class="shot" src="img/browse-chosen.png" alt="A search field with the hint Filter trees in small letters, a list of tree names with Ash and Birch dark, buttons All, None and Delete, and 2 chosen"><figcaption>Several rows chosen</figcaption></figure>
</div>

The **Browse** example (`sdk/examples/browse.pda`) has a table sorted by its column
titles, a tree under a path bar, and a list where several rows are chosen at once.

A table gets a header row from `heads`, one title for each column. A tap on a title sorts
by that column, a second tap the other way, and an arrow shows which. The table does not
move your rows itself: it calls `sort`, and the app sorts its data and draws the table
again.

```lua
{{#include ../../examples/browse.pda/main.lua:table}}
```

```lua
{{#include ../../examples/browse.pda/main.lua:cell}}
```

A path bar (`style = "path"` on a tab row) shows where you are; a tap on a part calls
`control` with its number and the app goes there. A tree view (`style = "tree"`) is an
outline whose items have icons, joined by dotted lines:

```lua
{{#include ../../examples/browse.pda/main.lua:tree}}
```

A `"multi"` list lets several rows be chosen; `pda.checked(id)` gives their numbers, for a
batch action such as Delete. `hint` puts a few words in an empty field:

```lua
{{#include ../../examples/browse.pda/main.lua:pick}}
```

```lua
{{#include ../../examples/browse.pda/main.lua:batch}}
```

## Pictures (revision 24)

<div class="shots">
<figure><img class="shot" src="img/pic-fitted.png" alt="A landscape picture with hills, trees, a path and the sun, dithered in black and white, fitted in a framed view with zoom out and zoom in buttons at its bottom right; under it a popup Hills and 480 x 320, fitted"><figcaption>A PNG, fitted</figcaption></figure>
<figure><img class="shot" src="img/pic-zoomed.png" alt="The same picture at 100 %, dragged to show the trees on the left"><figcaption>Zoomed and dragged</figcaption></figure>
<figure><img class="shot" src="img/pic-jpeg.png" alt="A still life photo: a jug, an apple and a window, dithered, at 50 %"><figcaption>A JPEG at 50 %</figcaption></figure>
</div>

A **picture view** shows a PNG or JPEG file: maps, diagrams, photos, a game's art. The
**Pictures** example (`sdk/examples/pictures.pda`) keeps its pictures in its package's
`images` folder:

```lua
{{#include ../../examples/pictures.pda/main.lua:picture}}
```

```lua
{{#include ../../examples/pictures.pda/main.lua:load}}
```

- A name is a file in the app's folder, or `pkg:` and a path in the app's package.
- The picture starts **fitted**: all of it in the view, never enlarged. The two buttons
  at the bottom right zoom out and in; each press calls `control` with the new zoom (a
  percent of the picture's own pixels, 0 when fitted). The pen drags a zoomed picture.
- `pda.set(id, zoom)` zooms from the app; `style = "plain"` leaves the buttons and the
  dragging out, for apps that zoom their own way.
- Pictures are shown in black and white, dithered, in both themes. Very big pictures are
  kept at 768 × 512 pixels' worth (zooming in past that shows bigger pixels).

## QR codes and the symbol picker (revision 23)

<div class="shots">
<figure><img class="shot" src="img/qr-code.png" alt="A boxed field holding a web address, its QR code under it, Version 3, 29 x 29, a level popup and a Symbol button"><figcaption>A QR code of the field's text</figcaption></figure>
<figure><img class="shot" src="img/qr-symbols.png" alt="The Symbols dialog: a grid of 32 punctuation marks and symbols, and Cancel"><figcaption>The symbol picker</figcaption></figure>
<figure><img class="shot" src="img/qr-color.png" alt="The same screen in colour: the code stays black on white"><figcaption>In colour</figcaption></figure>
</div>

A **QR code** shows any text as a code a phone or another Almanac can scan: a web
address, a contact, Wi-Fi details. The **QR Code** example (`sdk/examples/qrcode.pda`)
makes one from whatever is typed:

```lua
{{#include ../../examples/qrcode.pda/main.lua:qr}}
```

- `pda.set(id, text)` makes a new code; `pda.get(id)` is its size in modules.
- The style picks the error correction: `"low"`, medium (the default), `"quartile"` or
  `"high"`. More correction reads through more damage but makes a bigger code.
- Codes are always black on white with a quiet zone around them, and drawn as big as
  the control allows. Leave room: a long text needs a big code.

The **symbol picker** helps with characters that are hard to write:

```lua
{{#include ../../examples/qrcode.pda/main.lua:symbol}}
```

Fields do not need this: the system's Edit menu has **Symbols...** for every field.

## Styled text and finding (revision 22)

<div class="shots">
<figure><img class="shot" src="img/tv-home.png" alt="A help page: a large heading, a paragraph with bold words, a heading with a rule, three bulleted links and a quote"><figcaption>A page of styled text</figcaption></figure>
<figure><img class="shot" src="img/tv-find.png" alt="A longer page scrolled, a match highlighted, the find bar along the bottom: a search field, 2 of 2, arrows, Done"><figcaption>The find bar</figcaption></figure>
<figure><img class="shot" src="img/tv-color.png" alt="The same page in colour, its links in the accent colour"><figcaption>In colour</figcaption></figure>
</div>

Help pages, notes and anything else that is mostly words go in a **text view**: give it
light Markdown and it wraps, scrolls and shows links. The **Help Pages** example
(`sdk/examples/help.pda`) keeps its pages in a table:

```lua
{{#include ../../examples/help.pda/main.lua:pages}}
```

```lua
{{#include ../../examples/help.pda/main.lua:textview}}
```

- Lines next to each other make one paragraph; a blank line starts a new one. A line
  starting `# ` is a heading, `## ` a smaller one, `- ` a bullet, `1. ` a numbered line,
  `> ` a quote, and `---` draws a rule. In a line, `**bold**` and `[text](target)`.
- A tap on a link calls `control` with the link's target. What it means is up to the
  app; here it names another page:

```lua
{{#include ../../examples/help.pda/main.lua:links}}
```

- `pda.set(id, text)` replaces the text and goes back to the top; `pda.set(id, y)` and
  `pda.get(id)` scroll it.
- `pda.find_bar(id)` opens the system's find bar on a text view or a field, and
  `pda.find(id, text, dir)` finds without it. Both highlight the match and scroll it into
  view.

### Poetry, verse numbers, colour and marks (revision 35)

<div class="shots">
<figure><img class="shot" src="img/tv-marks.png" alt="Psalm 23 in indented lines with small raised verse numbers, the verses underlined, boxed and dotted"><figcaption>Indents, raised numbers and marks in mono</figcaption></figure>
<figure><img class="shot" src="img/tv-marks-color.png" alt="The same verses on yellow, green and cyan"><figcaption>The marks in colour</figcaption></figure>
</div>

Revision 35 adds markup for texts such as poetry and scripture; the **Verses** example
(`sdk/examples/verses.pda`) uses all of it:

```lua
{{#include ../../examples/verses.pda/main.lua:page}}
```

- A line starting `: `, `:: ` or `::: ` is indented one, two or three steps, and its
  wrapped lines hang one step further, as poetry is set.
- A line ending in a lone `\` breaks there: the next line starts a new line in the same
  paragraph instead of joining it.
- Spans run to their `}` (or the end of the line): `{r|words}` in the emphasis colour
  (red on colour screens, plain in mono), `{s|12}` small and raised, for verse numbers
  (`[{s|12}](v12)` makes one a link), and `{1|...}`, `{2|...}`, `{3|...}` marks: yellow,
  green and cyan behind the text in colour; an underline, a box and a dotted underline
  in mono. In plain text write `\{` and `\}`.
- Check `pda.API_REVISION >= 35`: older systems show the marks as they are typed.

### Italic and centred text (revision 43)

<div class="shots">
<figure><img class="shot" src="img/tv-italic.png" alt="A centred heading and verse over a paragraph with italic words"><figcaption>Centred blocks and italic in mono</figcaption></figure>
<figure><img class="shot" src="img/tv-italic-color.png" alt="The same page in colour, an italic red line"><figcaption>In colour</figcaption></figure>
</div>

Revision 43 adds two spans; the **Invitation** example (`sdk/examples/invite.pda`) uses both:

```lua
{{#include ../../examples/invite.pda/main.lua:page}}
```

- `{i|words}` slants the words: italic in any font, bold included. It nests with the other
  spans (`{r|{i|...}}`).
- A block whose text starts with `{c|` is centred: each of its wrapped lines, headings
  included (`# {c|Title}`). Like every span it ends with its line, but the whole block stays centred.
- Older systems show both as plain text, so the page still reads there.

## More styles and a number dialog (revision 13)

<div class="shots">
<figure><img class="shot" src="img/ex-choose.png" alt="A list with icons, a button popup, a field suggesting Cambridge, tabs under the page"><figcaption>Icons, a button popup, a suggestion, bottom tabs</figcaption></figure>
<figure><img class="shot" src="img/ex-numbers.png" alt="Inline, page and wheel steppers, a meter, a busy bar, heart and dot ratings"><figcaption>Steppers, a meter, a busy bar, ratings</figcaption></figure>
<figure><img class="shot" src="img/ex-text.png" alt="A label cut in the middle, a wrapped label ending in dots, a text view with its own scroll bar, an arrow scroll bar"><figcaption>Labels cut short, a text view, arrows</figcaption></figure>
</div>

The **Extras** example (`sdk/examples/extras.pda`) shows the fifth set: more styles of
controls you know, and one dialog. It makes all three tabs' controls at the start; since
revision 12 a form has room for that. The tabs are a segmented bar:

```lua
{{#include ../../examples/extras.pda/main.lua:tabs}}
```

```lua
{{#include ../../examples/extras.pda/main.lua:choose}}
```

- **`"icons"`** puts a system icon before each row of a list (`"icon\tText"`); it mixes
  with `"columns"`.
- A **`"button"`** popup looks like a button with an arrow at its end.
- A **`"suggest"`** field finishes the word for you: once a few letters match one of its
  `items`, the rest shows highlighted after the cursor, and Return or a tap on it takes
  it. Unlike a combo field there is no list to open.
- **`"bottom"`** tabs hang under a page instead of above it.

```lua
{{#include ../../examples/extras.pda/main.lua:numbers}}
```

- Steppers come as **`"inline"`** (`[-] 2 [+]`), **`"pages"`** (`< 2 of 5 >`) and
  **`"wheel"`**, which shows the values on either side faintly above and below; tap one
  to move to it.
- **`"meter"`** is an upright progress bar, and **`"busy"`** shows work of unknown
  length. The device draws nothing on its own, so a busy bar moves only when the app sets
  a new value:

```lua
{{#include ../../examples/extras.pda/main.lua:busy}}
```

- **`"hearts"`** and **`"dots"`** are ratings like `"stars"`.

<div class="shots">
<figure><img class="shot" src="img/ex-numbers-color.png" alt="The Numbers tab in colour"><figcaption>In colour</figcaption></figure>
<figure><img class="shot" src="img/ex-number.png" alt="The number dialog, a number out of range not taken"><figcaption>The number dialog</figcaption></figure>
</div>

```lua
{{#include ../../examples/extras.pda/main.lua:text}}
```

- A label too long for its line normally ends in `...`; **`"middle"`** cuts it in the
  middle instead, which keeps a file name's end in sight. A **`"wrap"`** label that
  leaves something out ends in `...` too.
- A **`"view"`** field is read-only text with its own scroll bar, for help pages and
  messages.
- An **`"arrows"`** scroll bar is just the two arrows, for stepping through a few items.

`pda.prompt_number` asks for a whole number in a range, with a keypad. A number outside
the range is not taken; the range shows dark until the number is right:

```lua
{{#include ../../examples/extras.pda/main.lua:number}}
```

## Row menus (revision 15)

A list or table can give each row a menu: hold the pen still on a row for half a second
and it opens beside the pen. A quick tap still chooses the row as before, and a pen that
moves is not a hold. The built-in Memo Pad, To Do and Address lists use them for Beam and
Delete. Give the items with the `row_menu` field (or `pda.row_menu(id, items)` later):

```lua
{{#include ../../examples/rows.pda/main.lua:list}}
```

The choice comes to `row_menu(id, row, item)` (a table's also gets the column); a tap
outside the menu closes it and sends nothing:

```lua
{{#include ../../examples/rows.pda/main.lua:row_menu}}
```

<div class="shots">
<figure><img class="shot" src="img/rows-list.png" alt="A list row's menu"><figcaption>A list row's menu</figcaption></figure>
<figure><img class="shot" src="img/rows-table.png" alt="A table row's menu, the row dark"><figcaption>A table row's menu</figcaption></figure>
</div>

Keep row menus short (two to five items) and put the same commands in the app's menus
too: nothing on the screen shows that a row can be held.

## Dragging rows to a new place (revision 16)

A list with the style `"reorder"` shows a grip at the right of each row. Dragging the
grip carries the row: a line shows where it will go, and carrying it past the list's top
or bottom edge scrolls the list. The rest of the row still taps and holds as before. The
items belong to the app, so the system only says what happened; the app moves the item
and gives the list its new items:

```lua
{{#include ../../examples/rows.pda/main.lua:row_moved}}
```

<div class="shots">
<figure><img class="shot" src="img/rows-carry.png" alt="A row carried by its grip, a line where it will go"><figcaption>Carrying Bread</figcaption></figure>
<figure><img class="shot" src="img/rows-moved.png" alt="The row in its new place"><figcaption>In its new place</figcaption></figure>
</div>

For a long list, keep its order where the user can find it again (a file, say) and put a
**Sort** command in a menu too: dragging a row far down a long list is slow.
