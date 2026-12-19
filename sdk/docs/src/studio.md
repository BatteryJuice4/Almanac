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

- **File ▸ New Project** makes one in Lua, C or Rust, starting from an empty app, a list that
  is kept, a form or a small game; **File ▸ Open Example** copies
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

**Run ▸ Reload Keeping State** (Ctrl+Shift+F5) starts the app again with your changes and
brings it back to where it was: the app's own data (`PDA/appdata/<id>/`) and the device's
settings go back to how they were when the run began, and the run's taps, drags and
button presses are played again, long pauses shortened. It suits code that changes what
happens on a screen several taps in. Records on the card (contacts, events...) are not put
back, so an app that changes them may come back to a different screen.

The **Map** tab beside Files shows your app at a glance: each screen's controls and the
function each one calls, your functions, every `pda` call (with the permission it needs,
in red when App Details doesn't have it) and the files it reads and writes. Double-click a
row to go to its line.

The **Card** tab beside Files shows the simulated device's card (its `PDA/` folder) as your
app writes to it. **App's Folder** goes to your app's own files (`PDA/appdata/<id>/`, where
`pda.write` puts them); double-click a text file to read or change it, or a picture to see it;
**Add...** (or dropping files on a folder) puts files there for the app to read.

The console under the editor shows what your app prints. A simulator command typed under it that the device can't run (a typo, a wrong value) says why there, in red. When the app stops with an
error, the editor opens the file at the line and marks it; clicking an error in the
console does the same. The command line under the console takes the simulator's script
commands, such as `settime 2026-12-25T09:00` or `power battery 3700` (`sim/README.md`),
and the **Device** menu has the common ones.

The **App Log** tab shows what your app writes with `pda.log` as it runs, under its log
from earlier runs. When the app crashes, also in a background run, its crash report shows
there too: the same report the device keeps in `PDA/logs/` and your app can read with
`pda.last_crash` ([The app's life](app-life.md)).

Some things happen while nobody is using the device. **Device ▸ Press the Power Button**
turns it off, and **Device ▸ Skip Ahead** moves its clock on by 15 minutes, an hour, six
hours or a day, a few minutes at a time, so reminders and background runs happen as they
fall due. Each background run is marked in the App Log. **Device ▸ Hand to the Device**
gives the device a link, a file or some text as another app's `pda.open` or `pda.share`
would, to try your manifest's `"opens"` and `"receives"`.

An app that uses the web can be tried without it. **Device ▸ Pretend Web** lists web
addresses your app asks for and what the simulated device answers instead of going to the
internet: text typed there or a file, with a status such as `503` to see how the app copes
with an error, and a `*` at the end of an address to answer everything under it. Other
addresses on that host answer 404, and the console names each pretended answer. The list
is kept in your project's `tests/pretend.txt` (the answers in `tests/pretend/`), as lines a
test script takes too ([Testing your app](testing.md)); none of it goes to the device.

**Project ▸ Preview Store Page** shows the app the way the device's Store will: Studio
makes a store with only this app in it, as the store's server would (the list signed with a
key of Studio's own), adds it to the simulated device's Store as "Studio Preview" and opens
the Store. Tap the app for its page. The summary and description are the notes beside the
project (`<id>.md`: the first paragraph is the summary), and what's new is
`<id>.<version>.changes.md`, the files **Publish to Store...** writes and sends.

## Forms

The form designer lays out a screen of controls, for Lua, C and Rust apps alike.
**Project ▸ New Form** makes `forms/main.form` and opens it: choose a control from the
list, click to place it, drag to move it, and drag its handles to size it. Each control
has a name, an id and the fields the [controls](controls.md) take; it can sit on a tab,
and on bigger screens it can keep its distance to the right or bottom edge, or stretch.

What you see is the simulated device drawing the form, so it looks exactly as it will in
the app.

`forms/main.form` is Studio's own file and never goes onto the device. Saving the form
writes code in your app's language that makes its controls with the ordinary calls, so
the device needs nothing new:

| App | The form's code | You use it in |
|---|---|---|
| Lua | `forms/main.lua` | `main.lua` |
| C | `src/forms/main.c`, `main.h` (added to `CMakeLists.txt`) | `src/main.c` |
| Rust | `src/forms/main.rs` (in `src/forms/mod.rs`; `mod forms;` in `lib.rs`) | `src/lib.rs` |

The code also has a **dispatcher**: each control that sends something (a button tapped,
a check box changed, a list row chosen...) calls a handler you write. **Double-click a
control** in the designer, or use **Go to Code** in the Inspector's Events, and Studio
opens your file at that control's handler, adding it if it isn't there. A handler is
named after its control (`save_tapped` for a button named SAVE) unless you give it
another name in Events. Handlers you don't write do nothing.

In Lua (the Inspector's **Use This Form in main.lua** adds the first lines for you):

```lua
local form = require("forms.main")
local app = {}

function app.start()
  form.create(app)                 -- tables and gadgets draw with app.cell_x, app.draw_x
end

function app.control(id, value, col)
  if form.control(app, id, value, col) then return end
end

function app.save_tapped()         -- SAVE, a button; form.SAVE is its id
end

return app
```

In C:

```c
#include "forms/main.h"

void on_save_tapped(void)          /* SAVE, a button; MAIN_SAVE is its id */
{
}

static void start(void)
{
    main_form_create();
}

static void event(const pda_event_t *e)
{
    if (e->type == PDA_EVT_CONTROL && main_form_control(e->id, e->value)) {
        return;
    }
}
```

In Rust:

```rust
mod forms;

impl forms::main::Events for MyApp {
    fn save_tapped(&mut self) {}   // SAVE, a button; forms::main::SAVE is its id
}

// in start: forms::main::create::<MyApp>()?;
// in event: Event::Control { id, value, .. } => { forms::main::control(self, id, value); }
```

A C or Rust app redraws a control it changes itself (`pda_ctl_draw`, `ctl::draw`); Lua's
`pda.set` does that for you. Studio writes the form's code again each time you save the
form, so keep your own code in your files. **Project ▸ Form's Code** shows what it writes.

## Tidying and renaming

**Edit ▸ Format Document** (Ctrl+Shift+I) lays the open file out evenly: indentation, and
spaces around `=` and after commas. Lua files keep their own indentation step and every
line break. Preferences can do it each time you save.

To give something a better name, put the cursor on it and choose **Edit ▸ Rename...**
(F2). Studio lists every place the name is used, in all the app's files, and changes them
together. Nothing is saved until you save, and Ctrl+Z undoes each file's changes.

In Lua, a *field* (`item.size`) can share its name with fields of other tables. Studio
ticks the places where it is on a variable of the same name and lists the others unticked,
so look through them. It doesn't see names written as text, such as `item["size"]`.

Studio won't rename the device's own names (`pda.text`, `app.start`) or ones that belong
to a form: change those in the form designer.

For C apps these need clang-format and clangd, for Rust apps rustfmt and rust-analyzer.
**Help ▸ Build Tools** shows which you have and how to install the rest.

## Keeping versions with Git

Git keeps every version of your app that you *commit*, so you can look back, undo, and
work with others. The **Git** tab beside Files does the everyday parts. It uses the `git`
program on your computer, which you install yourself.

- **Start a Repository** begins one in the project's folder.
- **Changes** lists the files that differ from the last commit: **M** changed, **A** new,
  **D** deleted. Click one to see its lines. Tick what belongs together, write what you
  did, and press **Commit**. Right-click a file to discard its change; the version you
  discard goes to the trash.
- **Push** sends your commits to a server, and **Pull** gets other people's. The first
  push asks for the address of an empty repository. Nothing leaves your computer until you
  press Push.
- **History** lists the commits. Those in bold aren't pushed yet.

While you type, a green bar beside the line numbers marks new lines, a blue one changed
lines, and a red triangle shows where lines were deleted.

If you and someone else changed the same lines, the pull stops and marks those files with
**!**. In each, keep the lines you want, remove the `<<<<<<<`, `=======` and `>>>>>>>`
ones, and commit. **Cancel the Merge** goes back to how it was before the pull.

For branches and everything else, use `git` in the Terminal tab.

## On every screen

Almanacs can have different screens ([Design guidelines](design.md)). **Device ▸ On Every
Screen...** (Ctrl+E) draws the open form on all of them side by side, in black and white
and in color, and draws it again as you change it. With no form open it shows the app's
first screen.

Under the pictures it lists what won't look right:

- **Text that is cut:** make the control wider, or its text shorter.
- **A control that stays where it is on a bigger screen.** Choose *Right edge*, *Bottom
  edge* or *Stretch* for it in the Inspector.
- **Controls that overlap on a bigger screen,** usually because one stretches and its
  neighbor doesn't follow the edge.

The last two matter only to apps that use the whole of a bigger screen (`"screen": "any"`
in the manifest); other apps keep to 240 × 240 everywhere.

## In every language

A translation is often longer than the English it was made from. **Device ▸ In Every
Language...** shows the app's first screen once for each language its manifest lists, each
with that language first in the device's list, and names every text the device had to cut
short there: with "..." where it is wider than its place, or because it is longer than the 63
bytes a label or button holds. Give such a text more room (a wider control, `style = "wrap"`
with the height for two lines), or ask for a shorter translation. Save the app (and build a C
or Rust app) first: it is drawn as saved. [Languages](languages.md) has the string files.

## Looking back

"It was right a moment ago." While a Lua app runs in Studio, the latest 500 things it did are
kept, each with the screen and the app's variables as they were then. The bar under the device
has a mark for each one: taller where a variable changed, red where the app stopped with an
error. Click a mark, and the **History** tab shows what was called, what it changed
(`count: 2 → 3`), and everything else as it was. The app itself goes on; you only look.

## Memory and speed

The **Performance** tab shows what your app would cost on the device while you use it
on the simulated one. You don't need to slow the simulator down for this.

- **The graph** is your app's memory since it started: Lua memory for a Lua app, the app
  heap for a C or Rust one. Point at it to read a value. The dashed line is what boards
  with 8 MB have. Memory that rises each time you open a screen and never comes back down
  is being kept somewhere. Some rise and fall is normal, because Lua clears up unused
  values only now and then.
- **The list** has a row for each thing the app did: starting, a tap, a drag, a timer. The
  bar shows how long it takes on the device, split into the processor (your code and the
  drawing), the display (sending the picture to the screen, about 41 ms each time) and
  storage (reading and writing files). Click a heading to sort by it.

- **The battery line** above them estimates what the app costs the battery while it is on
  screen, in milliamps, and how long a charge would last if it were used an hour a day. It
  counts the processor's work, the time spent waiting between events, each time the app wakes
  the device (a timer that runs 20 times a second wakes it 20 times), sending the picture to
  the display, web requests, Wi-Fi, Bluetooth and the front light. When something stands out,
  it says so: a quick timer, `pda.stay_awake`, many web requests. Background runs are counted
  apart. The currents are typical figures until the parts are measured, so use it to compare
  versions of your app rather than as a promise.

A warning marks anything over a quarter of a second, which people notice. In a Lua app an
error marks anything over 5 seconds, because the device stops an app that is busy that
long.

To make a slow row faster, look at its longest part. If it's the display, change several
controls in one go rather than in several timers. If it's storage, read files once and
keep what you need. If it's the processor, do less per tap, or spread the work over a
timer.

The processor times are estimates, and the same tap can differ by half from one time to
the next. Use them to compare, and check on a real device when it matters.

## Debugging

Click in a code file's line numbers (or press **F9**) to set a breakpoint, then run. When
the app reaches the line, the device stops: the editor shows the line, and the
**Debugger** tab lists the calls that led there with each one's variables (the enclosing
functions' variables, or a C or Rust file's own, in grey).

| Key | |
|---|---|
| F8 | Continue to the next breakpoint |
| F10 | Step over: run this line, stop at the next |
| F11 | Step in: stop inside a function this line calls |
| Shift+F11 | Step out: run until this function returns |
| Pause | Stop at the next line the app runs |

**C and Rust apps** are debugged the same way. This uses `gdb`, on Linux for now; **Help ▸
Build Tools** says whether you have it. A few things differ:

- If the app crashes, it stops at the line that did it, with the variables as they were.
  Continue ends the run. Studio itself isn't affected.
- A variable holds whatever was in memory until the line that sets it has run.
- Stepping in goes into your own functions, not into the SDK's or the language's library.
- An app stuck in a loop can be paused to see where it is. **Stop** ends it after three
  seconds. The device has no such help: there, a native app that hangs or crashes takes
  the device with it.

The time a Lua app spends stopped doesn't count towards the 5-second limit on each call
([An app's life](app-life.md)).
