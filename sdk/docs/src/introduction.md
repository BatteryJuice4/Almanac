# Making Apps for Almanac

Almanac is a pocket organizer you use with a stylus. It has a calendar, contacts, memos,
to-dos and more, and it runs apps that anyone can write. This book shows you how.

<div class="shots">
<figure><img class="shot" src="img/intro-tally.png" alt="The Tally app"><figcaption>Tally, the app you build in the tutorial</figcaption></figure>
<figure><img class="shot" src="img/intro-controls.png" alt="The Controls example"><figcaption>The system's controls, ready for your app</figcaption></figure>
</div>

## What an app is

An app is a small folder. It holds a **Lua** program (`main.lua`), a few lines that
describe it (`manifest.json`) and, if you like, an icon. You copy the folder to the
device's memory card and the app shows up in the launcher. Nothing has to be compiled,
signed or uploaded anywhere.

Lua is a small, friendly language. If you have written a little JavaScript or Python
you will feel at home. [Programming in Lua](https://www.lua.org/pil/contents.html) and
the [Lua 5.4 manual](https://www.lua.org/manual/5.4/) cover the language itself. This
book covers what is special about Almanac.

Your app uses the system's own buttons, lists, fields and menus. It looks like it
belongs on the device, in black and white or in color, with no extra work from you.

## What you need

- A computer running Linux. The **simulator** (a desktop window that behaves exactly
  like the device) builds there today; Windows and macOS builds come later.
- A text editor.
- An Almanac, if you have one. You don't need one to start: every screenshot in this
  book was made by the simulator.

## How this book is organised

1. [Getting started](getting-started.md) builds the simulator and runs an example app.
2. [Your first app](tutorial.md) builds **Tally**, a counter, step by step.
3. The chapters after it explain each part in more depth: [events](app-life.md),
   [controls](controls.md), [menus and alerts](menus.md), [drawing](drawing.md) and
   [files](files.md).
4. [Design guidelines](design.md) and [packaging](packaging.md) help you finish an app
   that feels right and is easy to install.
5. The [reference](reference.md) lists every function.

Every code sample comes from an example app in `sdk/examples/` that the project's tests
run, so the code you read here works.

> **Version.** This book describes app API version 1, revision 3
> (`pda.API_VERSION`, `pda.API_REVISION`). Features newer than revision 0 are marked
> with the revision that added them.
