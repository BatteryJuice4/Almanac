# Native apps (C and Rust)

> **Coming later.** Native apps aren't supported yet. This page says what's planned so
> you can plan too.

Lua is the way to write Almanac apps today, and it's quick enough for most of them. For
heavier work (an emulator, an image decoder, a game with a lot going on) native apps are
planned:

- **Rust first**, then C. A native app is compiled for the device's processor (Arm
  Cortex-M33) into position-independent code, shipped in a `.pda` package like a Lua app
  (`app.bin` plus the manifest), and loaded into memory when it starts.
- Native apps use **the same API** as Lua apps: the C header `sdk/include/pda.h`, which
  the Lua functions in this book are built on. Rust apps will get a `pda` crate with a
  safe interface over it.
- The simulator will run the same app built for your computer, so you can debug it with
  ordinary tools.

Everything you learn in this book carries over: the events, the controls, the files and
the design guidelines are the same.

## The C API today

`sdk/include/pda.h` is already complete and frozen at version 1; the Lua module calls it.
Reading it is the best preview of native apps: `pda_ctl_add`, `pda_text`,
`pda_file_write` and the rest map one to one onto the Lua functions, and events arrive as
`pda_event_t`.
