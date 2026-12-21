# Contributing to Almanac

Thank you for wanting to help. Almanac is a handheld PDA's operating system, its apps and its hardware plans.
This page says how to build it, test it and send a change. `CLAUDE.md` has the project's goals and its rules in
full; `docs/` has the design of each part.

## Building and running
```bash
tools/bootstrap.sh                                   # the Pico SDK and FreeRTOS (firmware only)
cmake -S sim -B build-sim -G Ninja && cmake --build build-sim
./build-sim/pda-sim                                  # the simulator: the same OS and apps as the device
ctest --test-dir build-sim --output-on-failure       # every test
cmake -S firmware -B build -G Ninja && cmake --build build   # the firmware (Pimoroni Pico Plus 2 W)
```
`sim/README.md` lists the simulator's keys and its script language. On a small machine, build with `-j2`.

## How work is done here
- **The simulator first.** UI, apps and Lua are built and checked in the simulator. After a change to a screen,
  look at a headless screenshot (`pda-sim --headless --script tests/ui/<name>.txt --screenshot out.png`).
- **Screenshot tests.** Every screen has a test in `tests/ui/`, in the mono and colour themes. A change that alters
  a reference picture says so in its commit message, and the new picture is looked at before it replaces the old
  one (`--update-refs`).
- **Hardware stays behind the HAL.** Shared code uses `firmware/hal/hal.h` only; parts in `firmware/drivers/` use
  `hal/port.h` only, never a vendor SDK header (`docs/porting.md`). Code for hardware that has not been tried says
  "untested on hardware" at the top.
- **Power:** the device sleeps by default; no busy-waiting or polling; every optional part is powered off when unused
  (`CLAUDE.md` §3).
- **Memory:** big buffers go in PSRAM; no dynamic allocation in drivers or interrupt handlers.
- **Screens and keys:** nothing new may assume one screen size or a number of buttons; every screen must work with
  the arrows, OK and the soft keys (`CLAUDE.md` §7 lists the rest of the rules learned so far).
- **Text:** words shown to the user get a row in `assets/lang/strings.tsv` (then `tools/trconv.py`); a new built-in
  app gets a page in `assets/help/en.md` and `en-keys.md`.

## Style
C11, 4-space indents, `snake_case`, `UPPER_CASE` macros, a module prefix on every public symbol (`ui_`, `evt_`,
`pwr_`...). Format with the repository's `.clang-format`. Comments say why, in plain words.

## Asking first
Open an issue before changing any of these, because other code, files on people's cards or the hardware depend on
them: the pin map, the app interface (`sdk/include/pda.h`; never break it without bumping `PDA_API_VERSION`), file
formats, the power design, and anything in `hardware/`.

## Originality and licences
- No Palm OS code, ROMs, fonts, icons, sounds or stroke tables, and none of other projects' trademarks in names
  (`CLAUDE.md` §9). Art is drawn new.
- Almanac is GPL-3.0-or-later with the permissions in `EXCEPTIONS.md` (apps made with the SDK may have any licence);
  the chip drivers are MIT in their own repositories. By sending a change you agree to license it under the same terms.
- A new library needs a licence that allows selling the device (MIT, BSD, Apache-2.0...), a row in
  `docs/third-party.md`, a line in `tools/notices.py`, and a look at `docs/licensing.md`. Other people's GPL code
  cannot be linked into the firmware.

## Sending a change
Small commits, each building for the simulator and the firmware, with a message that says what changed and why.
Run `ctest` before sending. Changes to a chip driver go to its own repository first (`docs/decisions.md`,
2026-11-25), then the submodule moves.

## Other repositories
Almanac Desktop, Almanac Studio, the Rust SDK, the card apps and the Store are separate repositories that pin this
one as `os/`; each has its own README.
