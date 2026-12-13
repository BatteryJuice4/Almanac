# Suggestions waiting for a decision

Ideas that came up while working, which need the user's yes first: they touch the public API, a
file format, the hardware, or are big. **Nothing here is built.** (The user
went over the first list on 2026-12-12: what was agreed is in `docs/decisions.md`, and both left here
are for later.) When one is decided, move it to
`docs/decisions.md`.

## 1. Native apps on chips that aren't Arm (2026-12-12)

C and Rust apps are Arm Cortex-M33 code, so on an ESP32 (Xtensa or RISC-V) they can't run; Lua
apps run everywhere. Our own Browser, Feeds, Maps and the others in Rust would be missing.

**Suggested, only if the final chip isn't an Arm:** a package may hold one `app.bin` for each kind
of processor (`app.riscv.bin`), the store builds and checks them all, and the loader learns
RISC-V's relocations.
**Needs your yes for:** the package format. **My advice:** wait until the chip is chosen, but let
this count in the choice: an Arm chip needs none of it.

## 2. A list of devices in the store's website (2026-12-12)

When others make devices, people will look for "what runs Almanac". A page with each device's
picture, parts and folder, made from its `device.cmake`.
**Needs your yes for:** a page on the store's site. **My advice:** later, when there is a second device.
