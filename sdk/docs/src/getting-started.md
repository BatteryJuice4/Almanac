# Getting started

**With [Almanac Studio](studio.md)** you need nothing from this page: the simulated device is
in its window. Choose File ▸ New Project, press F5, and go to [your first app](tutorial.md).
The rest of this page is for working with your own editor.

## Build the simulator

The simulator lives in the Almanac source tree. You need CMake, Ninja, a C compiler,
SDL2 and libpng. On Arch Linux:

```sh
sudo pacman -S cmake ninja gcc sdl2-compat libpng
```

Then, from the top of the source tree:

```sh
cmake -S sim -B build-sim -G Ninja
cmake --build build-sim
./build-sim/pda-sim
```

A window opens showing the device's screen: the app area at the top and the
*silkscreen* below it, with the Home, Menu, Calc and Find buttons and a writing area.

<div class="shots">
<figure><img class="shot" src="img/start-launcher.png" alt="The launcher in the simulator"><figcaption>The launcher</figcaption></figure>
</div>

Use the mouse as the stylus. The keyboard stands in for the device's buttons:

| Key | Device |
|---|---|
| Arrow keys | Up, down, left and right buttons |
| `H`, `Tab`, `C`, `F` | Home, Menu, Calc, Find |
| `P` | Power button |
| `M` | Switch between black and white and color |
| `F12` | Save a screenshot |

To type, click **abc** or **123** in the writing area for an on-screen keyboard.
`sim/README.md` lists every key and option.

## Install an example app

Apps live on the memory card in a folder called `PDA/apps/`. The simulator's card is the
folder `sim-data/sd/`, so installing an app is just a copy:

```sh
mkdir -p sim-data/sd/PDA/apps
cp -r sdk/examples/hello.pda sim-data/sd/PDA/apps/
./build-sim/pda-sim --app hello
```

`--app hello` starts the app straight away. Without it, find **Hello** in the launcher
and tap it.

<div class="shots">
<figure><img class="shot" src="img/start-hello.png" alt="The Hello example"><figcaption>sdk/examples/hello.pda</figcaption></figure>
</div>

## The examples

| Example | What it shows |
|---|---|
| `hello.pda` | A tour: buttons, a list, drawing with the pen, a menu, saving a number. |
| `tally.pda` | The tutorial's counter. |
| `controls.pda` | Every control, one tab at a time. |
| `units.pda` | A unit converter: popups, a text field, a keypad of buttons. |
| `tiles.pda` | A sliding-tile puzzle: drawing, hardware keys, saving a game. |
| `crash.pda` | Misbehaves on purpose, to show that an app cannot crash the device. |

## Seeing what your app does

`print(...)` and `pda.log(...)` write to the simulator's terminal (on the device, to the
USB serial console). When an app stops with an error, the device shows the first line
of the message, and the full traceback goes to the same log:

```
[  3120] E lua: tally stopped: tally/main.lua:42: attempt to add a nil value (global 'cuont')
```

## Testing with scripts

The simulator can run without a window, following a script of taps and keys and
comparing screenshots. That is how every image in this book is made and checked, and it
works for your own apps too: [Testing your app](testing.md) shows how.
