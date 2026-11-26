# Almanac Studio

Almanac Studio is a desktop app for making Almanac apps: an editor, the simulated device,
a form designer and a debugger in one window. You don't need it: a text editor and the
simulator do everything this guide describes. Studio makes the loop shorter.

Studio runs the device's own code (the same OS, apps and Lua as the simulator and the
device), so an app behaves in Studio as it does on an Almanac.

## Getting it

Studio has its own source repository, *Almanac Studio*, with the Almanac source tree
inside it as a git submodule. It needs Qt 6 and libpng; Linux for now.

```sh
git submodule update --init os
cmake -S . -B build -G Ninja && cmake --build build
./build/almanac-studio
```

Its README has pictures of each part.

## Projects

A Studio project is an ordinary app package, a folder named `<id>.pda`
([Packaging and installing](packaging.md)); Studio adds nothing of its own to it.

- **File ▸ New Project** makes one from a small template; **File ▸ Open Example** copies
  one of the SDK's examples (Tally, Tiles, Units, Controls...) into your projects folder.
- **Project ▸ App Details** edits `manifest.json`: name, version, categories, whether the
  app lays itself out for any screen. It warns about anything the device would cut off or
  refuse.
- **Project ▸ App Icon** draws `icon.pbm`, with previews of the icon in the launcher.
- **Project ▸ Check Package** lists problems against the device's package rules.
- **Project ▸ Install to Card** copies the app onto an Almanac's card (in USB Sync, or
  in a card reader), keeping the app's saved data.

## Running

Press **F5**. Studio saves your files, checks every `.lua` file for syntax errors with the
device's Lua, copies the package onto the simulated device's card and starts the app.
The mouse is the stylus; with the device focused, the arrow keys, `H` (Home), `Tab`
(Menu), `C`, `F` and `P` are its buttons.

The console under the editor shows what your app prints. When the app stops with an
error, the editor opens the file at the line and marks it; clicking an error in the
console does the same. The command line under the console takes the simulator's script
commands, such as `settime 2026-12-25T09:00` or `power battery 3500` (`sim/README.md`),
and the **Device** menu has the common ones.

## Forms

The form designer lays out a screen of controls. **Project ▸ New Form** makes
`forms/main.lua` and opens it: choose a control from the list, click to place it, drag to
move it, and drag its handles to size it. Each control has a name, an id and the fields
the [controls](controls.md) take; it can sit on a tab, and on bigger screens it can keep
its distance to the right or bottom edge, or stretch.

What you see is the simulated device drawing the form, so it looks exactly as it will in
the app.

A form is saved as a plain Lua module, so the device needs nothing new to use it. Your
`main.lua` loads it and makes its controls in `start()`:

```lua
local form = require("forms.main")
local app = {}

local on = {}                      -- the functions tables and gadgets name
function on.cell_scores(row, col, x, y, w, h, selected) --[[ draw a cell ]] end

function app.start()
  form.create(on)
end

function app.control(id, value)
  if id == form.SAVE then
    -- form.SAVE is the id of the control named SAVE
  end
end

return app
```

Studio rewrites the form's file each time you save the form, so keep your own code in
`main.lua` (or other modules). **Project ▸ Form as Text** shows the Lua it writes.

## Debugging

Click in a Lua file's line numbers (or press **F9**) to set a breakpoint, then run. When
the app reaches the line, the device stops: the editor shows the line, and the
**Debugger** tab lists the calls that led there with each one's variables (the enclosing
functions' variables in grey).

| Key | |
|---|---|
| F8 | Continue to the next breakpoint |
| F10 | Step over: run this line, stop at the next |
| F11 | Step in: stop inside a function this line calls |
| Shift+F11 | Step out: run until this function returns |
| Pause | Stop at the next line the app runs |

The time an app spends stopped doesn't count towards the 5-second limit on each call
([An app's life](app-life.md)).
