# Design guidelines

Almanac's built-in apps share a style: plain, quick, made for a stylus and a small black
and white screen. Apps that follow it feel at home, and are easier to learn because they
work like everything else.

## Start with black and white

<div class="shots">
<figure><img class="shot" src="img/design-mono.png" alt="Black and white"><figcaption>Black and white</figcaption></figure>
<figure><img class="shot" src="img/design-color.png" alt="Color"><figcaption>Color</figcaption></figure>
</div>

Almanac's screen is black and white, and so are the screens of many devices like it.
Design in black and white first. Use the [theme roles](drawing.md#colors-use-the-theme-roles),
and color comes along on its own. Never use color alone to carry meaning: a red item
must also be bold, marked or labelled.

## Lay out for 240 × 240

- Forms are designed for a 240 × 240 app area. The title tab takes the top 17 rows;
  start controls at `y = 18` or below.
- Leave a 4-pixel margin at the edges, and line controls up on a few columns.
- Put the main action buttons along the bottom, left to right: the one used most first
  (**OK**, **Done**, **New**), then the others, **Cancel** last.
- A choice that filters the whole screen (a category, a period) goes at the top right,
  as a popup.

## Fingers and styluses

The pixels are about 0.28 mm across. A control smaller than about 14 pixels high is
hard to hit even with a stylus. Give buttons a height of 16 or more, and space them so
a slightly missed tap doesn't hit the neighbour.

## Large text

Settings has **Large text** for people who find the standard font small. It changes the
font of what is read, not of the frame around it: multi-line fields and text lists use
the large font (20 pixels, about 10 lines in the app area) unless you gave them a font,
while titles, buttons, menus and one-line fields keep their size.

- Leave lists and long fields without a `font` so they follow the setting.
- Text you draw yourself, such as table cells, should use `pda.body_font()` (`"std"` or
  `"large"`), with rows as tall as `pda.font_height(pda.body_font())`.
- Turn it on in the simulator and look at every screen: a list with a fixed height shows
  fewer rows, so keep the important ones first.

<div class="shots">
<figure><img class="shot" src="img/large-memo.png" alt="A memo in large text"><figcaption>A memo</figcaption></figure>
<figure><img class="shot" src="img/large-rows.png" alt="A card app's list in large text"><figcaption>A card app's list</figcaption></figure>
</div>

## Times and dates

Some people read 4:05 pm, others 16:05; December 13 is 12/13/26 to one and 13.12.26 to another. They
have said which, in Settings ▸ Date and Time, so let the system write it (revision 40):

```lua
pda.text(8, 20, pda.format("time"))          -- now: "4:05 pm" or "16:05"
pda.text(8, 38, pda.format("weekday", t))    -- "Sun 12/13/26" or "Sun 13.12.26"
```

The forms are `"time"`, `"tight"`, `"hour"`, `"date"`, `"weekday"`, `"long"` and `"day"`:

![The When example in the American style](img/when-us.png)
![The same moment, the day first](img/when-dots.png)

For text of your own, `pda.time_style()` tells which comes first:

```lua
{{#include ../../examples/when.pda/main.lua:month}}
```

and which day a week starts with:

```lua
{{#include ../../examples/when.pda/main.lua:week}}
```

Keep files as they are: in a file, write `2026-12-13` and 24 hours whatever the user likes to read.

## Quick and quiet

- Open fast: read only what the first screen needs in `start()`.
- No animations, no splash screens, no "loading" waits for small things.
- Don't make the user save: save in `stop()` without being asked.
- Avoid timers that run while nothing is happening; each wake-up costs battery.
- `pda.notify(title, text)` leaves a note in the system's notification list (the bell at
  the top right of the writing area). Use it for news the user would want later, such as
  a finished timer, not for every change; opening your app clears your notes.

## Words

- Short labels, in sentence case: "Remind me", not "Enable Reminder Functionality".
- Name buttons after what they do: **Delete**, not **Yes**.
- An item that opens a dialog or asks first ends in `...`.

## Original, not copied

Almanac's look is inspired by classic handheld organizers, but everything in it, from
the fonts and icons to the code, is original. Please do the same: draw your own icons
and don't copy art, names or trademarks from other products or games.

<div class="shots">
<figure><img class="shot" src="img/design-tiles.png" alt="Tiles"><figcaption>sdk/examples/tiles.pda: a traditional puzzle with original art</figcaption></figure>
</div>
