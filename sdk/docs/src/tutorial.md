# Your first app: Tally

Tally counts things: people coming through a door, laps of a track, birds at a feeder.
It has a big number, **+** and **−** buttons, a choice of what you're counting, and a
menu to reset the count. It remembers the count when you leave it.

<div class="shots">
<figure><img class="shot" src="img/tally-laps.png" alt="Tally counting laps"><figcaption>The finished app</figcaption></figure>
</div>

Never made an app before? Almanac Studio's **Your First App** (on its start page) makes a
simpler Tally with you, step by step, and looks whether each step works.

The finished app is `sdk/examples/tally.pda`. You can read it all at once, or build your
own copy as you go.

## 1. Make the package

**In Almanac Studio:** File ▸ New Project, with the name Tally. Studio makes the folder and
its files, so read on from step 2, put the code below in place of what `main.lua` has, and
press **F5** whenever you want to see it run.

**By hand:** make a folder called `tally.pda`. The name before `.pda` is the app's **id**:
lower-case letters, digits, `-` and `_`. Put a `manifest.json` in it:

```json
{{#include ../../examples/tally.pda/manifest.json}}
```

`name` goes under the icon in the launcher. `api` is the API version the app was written
for. `categories` tells the launcher where to file it. [Packaging](packaging.md) covers
the rest, including the icon.

## 2. The app table

`main.lua` returns a table of functions. The system calls them when things happen: the
app starts, the screen needs drawing, the user taps a control, the app is closing. Every
function is optional. Here's the smallest app that does anything:

```lua
local app = {}

function app.start()
  pda.title("Tally")
end

return app
```

In Studio, press F5. By hand, copy the folder into `sim-data/sd/PDA/apps/` and run
`./build-sim/pda-sim --app tally`. You get an empty screen with a title tab. Everything else in this tutorial goes between
`local app = {}` and `return app`.

## 3. Controls

Controls are made in `start()`. Each one gets a number, its **id**, which you choose and
use later to talk about it. Give the ids names at the top of the file:

```lua
{{#include ../../examples/tally.pda/main.lua:ids}}
```

Now make a popup for what is counted, and the two buttons:

```lua
{{#include ../../examples/tally.pda/main.lua:start}}
{{#include ../../examples/tally.pda/main.lua:start_end}}
```

Each control is made from a table of fields: its `id`, where it goes (`x`, `y`), its
size (`w`, `h`) and its text. The app area is 240 × 240 pixels with (0, 0) at the top
left. The title tab takes the left of the top line, and the popup sits at its right,
where you'll find this kind of choice in the built-in apps. `load()` comes in step 6;
until then, write `local what = 1`.

## 4. Drawing the count

The count isn't a control: the app draws it. The system calls `draw()` after `start()`
and whenever the screen needs repainting, after it has drawn the controls:

```lua
{{#include ../../examples/tally.pda/main.lua:state}}
```

```lua
{{#include ../../examples/tally.pda/main.lua:draw}}
```

`pda.fill_rect` clears the area first (in the background color, `pda.BG`), then
`pda.text` draws the number in the large font, centred with the help of
`pda.text_width`. `pda.get(ID_WHAT)` asks the popup which item is chosen.

<div class="shots">
<figure><img class="shot" src="img/tally-start.png" alt="Tally showing 0"><figcaption>Controls and the count</figcaption></figure>
</div>

## 5. Responding to taps

When the user taps a button, the system calls `control(id, value)`:

```lua
{{#include ../../examples/tally.pda/main.lua:control}}
```

The popup calls `control` too, when the user picks something, and since the function
redraws whatever happened, the label under the number follows. The device's hardware
buttons arrive in `key(name)`; letting **up** and **down** count means you can tally
without looking:

```lua
{{#include ../../examples/tally.pda/main.lua:keys}}
```

<div class="shots">
<figure><img class="shot" src="img/tally-two.png" alt="Tally showing 2"><figcaption>Counting</figcaption></figure>
<figure><img class="shot" src="img/tally-popup.png" alt="The popup open"><figcaption>The popup</figcaption></figure>
</div>

## 6. Remembering the count

Each time an app starts, it starts fresh: variables from last time are gone. To keep
something, write it to a file. Every app has its own private folder; `pda.write(name,
text)` and `pda.read(name)` save and load a file in it.

Save when the app closes. `stop()` is called whenever the user leaves the app: another
app, the Home button, or the device turning off.

```lua
{{#include ../../examples/tally.pda/main.lua:stop}}
```

And read it back when the app starts, before the controls are made:

```lua
{{#include ../../examples/tally.pda/main.lua:load}}
```

`pda.read` returns `nil` when the file doesn't exist yet (the first run), so the app
starts at 0. The pattern `"^(%-?%d+) (%d+)"` picks the two numbers out of the text; if
the file is damaged, `tonumber` gives `nil` and the defaults are used. An app should
never stop because of a bad file.

## 7. A menu and an alert

Apps put commands that are not needed all the time in a **menu**, opened by the Menu
button or a tap on the title. Add this to the end of `start()`:

```lua
{{#include ../../examples/tally.pda/main.lua:menu}}
```

Each item is `{id, label, shortcut}`. The shortcut letter is shown beside the item
(`/R`); it's optional. Choosing an item calls `menu(id)`. Resetting throws the count away, so
it asks first with an **alert**:

```lua
{{#include ../../examples/tally.pda/main.lua:menu_fn}}
```

`pda.alert` waits for the user and returns which button they pressed, counting from 1.

<div class="shots">
<figure><img class="shot" src="img/tally-menu.png" alt="Tally's menu"><figcaption>The menu</figcaption></figure>
<figure><img class="shot" src="img/tally-reset.png" alt="The reset alert"><figcaption>Asking first</figcaption></figure>
</div>

## 8. Color for free

Tally never names a color: it uses the system's controls and **theme roles** like
`pda.BG`. When the user turns on color in Settings, the app follows.

<div class="shots">
<figure><img class="shot" src="img/tally-laps.png" alt="Tally in black and white"><figcaption>Black and white</figcaption></figure>
<figure><img class="shot" src="img/tally-color.png" alt="Tally in color"><figcaption>Color</figcaption></figure>
</div>

## What next

- Add a second counter, or a stepper to count by 5s ([Controls](controls.md)).
- Keep a history: append each reset's total to a file ([Files](files.md)).
- Write a test script for it, like `tests/ui/tally.txt`.
