# Native apps (C and Rust)

Lua is the quickest way to write an Almanac app, and fast enough for most. For heavier
work (an emulator, an image decoder, a busy game) an app can be **native**: compiled for
the device's processor, in C or in Rust.

Native apps use **the same API** as Lua apps: the C header `sdk/include/pda.h`, which the
Lua functions in this book are built on. Everything else in this book carries over: the
events, the controls, the files and the design guidelines.

> Native apps run in the simulator and in Almanac Studio today. On the device they are
> **untested until the hardware arrives**.

## What a native app is

A native app is a package like any other (`<id>.pda` with `manifest.json` and
`icon.pbm`), with its sources, and the manifest says where its code is:

```json
{
  "name": "Tally (C)",
  "version": "1.0",
  "api": 1,
  "native": "app.bin"
}
```

Building it makes:

- `app.bin` for the device: the code, loaded into the app's memory when the app starts.
- If you ask for it, `app.riscv32.bin`: the same for devices with
  [another processor](#more-than-one-processor).
- `app.so` for the simulator and Studio: the same source built for your computer, so
  you can debug it in [Almanac Studio](studio.md#debugging) or with ordinary tools.

Only those, the manifest, the icon and any data files go onto the card: the sources and
build folders stay on your computer (Studio's Install to Card and `tools/pdabuild.sh`
take care of it).

A native app is trusted code: unlike a Lua app it has no sandbox and no time limit, and a
crash can take the device down with it. Test in the simulator first.

## Making one

**In Almanac Studio:** File ▸ New Project, Language C or Rust. Run (F5) builds the app
and starts it; compiler errors show in the console and open at their line. Install to
Card builds `app.bin` for the device.

**By hand:**

- C: copy `sdk/templates/c` to `<id>.pda`, then `tools/pdabuild.sh <id>.pda` builds
  both files (CMake; the device build needs the Arm GNU toolchain, `arm-none-eabi-gcc`).
- Rust: install the Almanac Rust SDK (its own repository, with `rustup target add
  thumbv8m.main-none-eabihf`), then `cargo pda new "My App"` and
  `cargo pda build` in the new folder.

## More than one processor

Today's Almanac has an Arm processor, and `app.bin` is for that. Devices that you or others make
may have a 32-bit RISC-V instead. One package can serve both: it holds a file for each, and
every device runs its own.

| Processor | File | Name in the tools |
|---|---|---|
| Arm (Cortex-M33 and later) | `app.bin` | `arm` |
| 32-bit RISC-V (RV32IMAC) | `app.riscv32.bin` | `riscv32` |

```text
tools/pdabuild.sh --for arm,riscv32 myapp.pda      # or --for all; C and Rust
cargo pda build --for arm,riscv32                  # Rust
```

The manifest stays the same (`"native": "app.bin"`), and so does your source. For C this needs a
RISC-V compiler with the newlib C library, such as xPack's `riscv-none-elf-gcc`, on your `PATH` or
named in `PDA_RISCV_GCC`; for Rust, `rustup target add riscv32imac-unknown-none-elf`.

The Store shows an app as "can't run" on a device it has no code for, and a package copied there
by hand says so when it is opened. Lua apps run on every device as they are.

## A C app

Here is Tally from [the tutorial](tutorial.md) in C (`sdk/examples/tally-c.pda`; the
tests check that it draws exactly what the Lua version draws). An app is three functions
the system calls, named in `PDA_APP`:

```c
{{#include ../../examples/tally-c.pda/src/main.c:app}}
```

`start` sets up the form, as `app.start` does in Lua:

```c
{{#include ../../examples/tally-c.pda/src/main.c:start}}
```

Then every event comes to `event` as a `pda_event_t`. After `start`, and whenever the
theme changes, the system draws the form (title and controls) and sends
`PDA_EVT_REDRAW`: that is where your own drawing goes (in Lua it's `app.draw`).

```c
{{#include ../../examples/tally-c.pda/src/main.c:event}}
    ...
```

`stop` saves, as `app.stop` does. The Lua functions map one to one onto pda.h:
`pda.button{...}` is `pda_ctl_add(id, PDA_CTL_BUTTON, ...)`, `pda.text` is `pda_text`,
`pda.write` is `pda_file_write`, and so on; the reference's names say which.

What C apps don't have:

- No C library beyond plain functions such as `memcpy` and `strlen` (newlib-nano's,
  linked into the app): no `printf`, `malloc`, files or threads. Use `pda_malloc`,
  `pda_realloc` and `pda_free` (revision 4) for memory: every block is released when the
  app stops.
- No constructors (C++ static objects) and no thread-local variables.
- Strings and arrays you hand the system (list items, field buffers, bitmaps) must stay
  valid while the control shows them: keep them in static or allocated memory.

## A Rust app

The Rust SDK's `pda` crate wraps the same API safely. An app is a type implementing
`App`, registered with `pda::app!` (the template `cargo pda new` makes):

```rust
#![no_std]
extern crate alloc;

use alloc::format;
use pda::ctl::{self, Kind, Rect};
use pda::{App, Color, Event, Font};

const ID_TAP: u16 = 1;

struct MyApp {
    taps: u32,
}

impl App for MyApp {
    fn start() -> Self {
        pda::title("My App");
        let _ = ctl::add(ID_TAP, Kind::Button, Rect::new(70, 170, 100, 30), "Tap me", 0);
        MyApp { taps: 0 }
    }

    fn event(&mut self, e: &Event) {
        match *e {
            Event::Redraw => self.draw(),
            Event::Control { id: ID_TAP, .. } => {
                self.taps += 1;
                self.draw();
            }
            _ => {}
        }
    }
}

impl MyApp {
    fn draw(&self) {
        let w = pda::screen().width;
        pda::fill_rect(0, 60, w, 60, Color::BG);
        let s = format!("Tapped {} times", self.taps);
        pda::text(Font::Bold, (w - pda::text_width(Font::Bold, &s)) / 2, 80, &s, Color::TEXT);
    }
}

pda::app!(MyApp);
```

Rust apps are `#![no_std]` with `alloc`: `Vec`, `String`, `Box` and `format!` work (on
the device their memory comes from `pda_malloc`). The crate keeps whatever the system
points at (list items, field text, bitmaps, drawing closures) alive for you. A panic in
the simulator shows "App Error", logs the message with its line and ends the app; on the
device it shows the message and restarts the device.

The Rust SDK's README covers the rest: every module, how the build works, and its tests
(Tally in Rust, checked against the same pictures as the Lua and C versions).

### Making a game in Rust

The Rust SDK has a guide of its own, **Making a Game in Rust for Almanac** (its `docs/`
folder; build it with its `tools/docs.sh`). It builds Hedgerow, an original maze game
where a hedgehog eats berries and dodges foxes, step by step: a game loop on a timer that
stops when nothing moves (so the device sleeps), the direction buttons, 1-bit pictures in
the source, chasing, drawing only what changed, menus, a saved best score, and a test
script that plays the game and checks every picture. Most of it applies to games in C or
Lua too.

## Under the hood

For the curious, and for other languages: `sdk/include/pda_native.h` describes it all.
The system calls the app's `pda__entry` with a table of pda.h's functions (in the
append-only order of `sdk/native/pda_api.list`, so old apps keep working on newer
systems) and gets back the app's three functions. `app.bin` (like the files for other processors) is the app's code and data
linked at address 0, plus a list of places the loader adjusts for the address it loads
the app at. The SDK's tools build it: `sdk/native/pda_app.cmake` and
`tools/mkpdabin.py` for C, `cargo pda` for Rust.
