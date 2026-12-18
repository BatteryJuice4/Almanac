# Testing your app

The simulator can run your app without a window, following a script: tap here, press
that button, wait a second, then compare the screen with a picture you saved earlier.
A script takes a few minutes to write and catches the change that quietly breaks a
screen you weren't looking at. Every screenshot in this guide is made and checked this
way.

This chapter builds a small test for Tally, the [tutorial's](tutorial.md) app. The
whole script is `sdk/examples/tests/tally.txt`, and the Almanac tests run it, so
everything here works as shown.

## Where the test lives

Keep tests **beside** your package, not inside it: everything in the `.pda` folder goes
onto the card when the app is installed.

```
tally/
  tally.pda/          the app
  tests/
    tally.txt         the script
    ref/              the pictures it compares with
```

## Installing the app

A test starts with an empty device, so the script first copies the app onto the card:

```
{{#include ../../examples/tests/tally.txt:install}}
```

- `copydir` copies a folder from your computer onto the simulated card, as a computer
  does over USB. A relative folder is looked for next to the script first, so
  `../tally.pda` works wherever you run the test from.
- The launcher looks for new apps after a sync, so `usb connect` and `usb eject` stand in
  for plugging the device into a computer and ejecting it.
- `app tally` starts the app by its id. `wait 100` lets 100 ms pass; it gives the app
  time to start and draw.

## Using the app

Then the script does what a person would, and checks the screen:

```
{{#include ../../examples/tests/tally.txt:steps}}
```

<div class="shots">
<figure><img class="shot" src="img/tally-two.png" alt="Tally showing 2"><figcaption>What tally_two holds</figcaption></figure>
</div>

| Command | |
|---|---|
| `tap X Y` | The stylus taps there. |
| `stroke X1 Y1 X2 Y2 ...` | The stylus goes down at the first point, through the rest, and up at the last. `down`, `move` and `up` do one step each. |
| `key NAME` | A button: `up`, `down`, `left`, `right`, `power`, `app1` to `app4`, and the silkscreen's `home`, `menu`, `calc`, `find`. |
| `type TEXT` | Characters arrive as if typed (`\n` return, `\b` backspace, `\s` a space). |
| `write TEXT` | The same, but each character is drawn as its stroke in the writing area, so the handwriting recognizer reads it. |
| `wait MS` | Time passes: timers fire and `app.timer` runs. |
| `check NAME` | Compare the screen with `NAME.png`; fail if any pixel differs. |

Coordinates are the screen's, (0, 0) at the top left, which in the app area are the
same numbers your app uses. The easiest way to find where to tap is your own code: Tally
puts its + button at x = 130, y = 170, 90 × 40, so `tap 175 190` hits its middle.

Each command waits until the device has finished with the one before (its events
handled, the screen drawn), so a `check` always sees the result of the taps above it.

## Making the pictures

The first time, there are no pictures to compare with. Run the script with
`--update-refs`, and every `check` saves the screen instead:

```sh
pda-sim --headless --script tests/tally.txt --ref-dir tests/ref --update-refs \
        --clean-data --data-dir /tmp/tally-test
```

**Open every new picture and look at it** before you keep it. A test only proves that
the screen hasn't changed since you last looked, so a wrong picture saved now stays
wrong.

After that, run it without `--update-refs`:

```sh
pda-sim --headless --script tests/tally.txt --ref-dir tests/ref \
        --clean-data --data-dir /tmp/tally-test --out-dir /tmp/tally-test
```

The simulator prints `check tally_two: ok` for each picture, and its exit status is 0
when every check passed. When one fails, it saves what it saw as
`tally_two.actual.png` in the `--out-dir` folder: compare it with the reference, then
fix the app, or, if the change was meant, make the pictures again and look at them.

The options in these commands:

| Option | |
|---|---|
| `--headless` | No window. Time is simulated: it starts at 0 and the clock at 2026-01-01 00:00, so every run is the same. |
| `--script FILE` | The script to follow. |
| `--ref-dir DIR` | Where `check` finds its pictures (otherwise the Almanac tests' own). |
| `--clean-data` | Start from an empty device. Without it, the app's files from the last run are still there. |
| `--data-dir DIR` | Where the simulated device keeps its files. |
| `--out-dir DIR` | Where failed checks save what they saw. |

## Saving, and switching off

Most apps keep something. A test can check it survives leaving the app, switching off
and on, and even the battery coming out:

```
{{#include ../../examples/tests/tally.txt:kept}}
```

`reboot` stops the app (it gets `app.stop()` and saves) and starts the device again.
`powercut` does the same without warning: the app gets no chance to save, so anything
it only saves in `stop()` is lost. That's a good test of an app that saves as it goes.

## Black and white, color, and other screens

Run the same script with `--color` to check the color theme too. Put `$THEME` in your
picture names (`check tally_two_$THEME`) and it becomes `mono` or `color`, so the two
runs keep separate pictures.

Without `--panel` the simulator shows the device's own screen, 240 × 320. If your app
lays itself out for bigger screens (`"screen": "any"`, see
[Drawing](drawing.md#other-screen-sizes)), run it again with `--panel ls032`, a test
screen whose app area is 336 × 336, with its own pictures.

## Giving the app data, time and the world

| Command | |
|---|---|
| `putfile PATH WORDS...` | Writes a file on the device, as a computer would over sync (`\n` a new line, `\s` a space). `appendfile` adds to one. Your app's own files are in `/sd/PDA/appdata/<id>/`. |
| `rmfile PATH` | Deletes one. |
| `settime 2026-12-25T09:00` | Sets the clock. |
| `mode mono` / `mode color` | Switches the theme while running. |
| `power battery 3700` | The battery's voltage, for an app that shows it (2 % and less, about 3500, turns the device off after a minute). |
| `web pretend URL FILE [STATUS] [TYPE]` | The web address your app asks for answers with FILE (beside the script) instead of going to the internet, so a test gives the same result every time and works offline. A `*` at the end of the address matches anything after it; STATUS is a number such as `503` to try an error, and `-` instead of FILE answers nothing. Any other address on that host answers 404. Wi-Fi must be joined first (`wifi join HomeNet secret123`). |
| `log TEXT` | Prints a line, to find your place in the output. |
| `screenshot FILE` | Saves the screen without comparing it. |

The simulator has many more commands for the device's radios, infrared, NFC and
expansion modules; `sim/README.md` lists them all. In Almanac Studio, the command line
under the console takes the same commands, which is a quick way to try one before
putting it in a script.

## When the app stops with an error

If the app stops with an error during a test, the device shows its error dialog, so the
next `check` fails and the `.actual.png` shows the message. The full error is in the
simulator's output:

```
[  3120] E lua: tally stopped: tally/main.lua:42: attempt to add a nil value (global 'cuont')
```

## Recording a test in Almanac Studio

[Almanac Studio](studio.md) writes these scripts for you. In its **Tests** tab, press
**Record** and give the test a name. The app starts on a fresh device, and what you do
on it is written down as `tap`, `stroke`, `key` and `wait` lines. Press **Check Screen**
(Ctrl+K) wherever the screen should be compared, then **Stop Recording**. Studio saves
the script as `tests/<name>.txt` in your project and plays it back once to make its
pictures in `tests/ref/`.

**Run** plays the tests again, each on a fresh device, and lists the ones that fail. A
failed check shows the test's picture, what the run saw, and the pixels that differ, with
the part that changed boxed in red. When the change is small, the **View** list helps:
*Slide Between* puts a divider to drag across one picture, the old on its left and the new
on its right; *Blink* shows each in turn, so whatever moved jumps; *The Change, Enlarged*
shows only the boxed part, old beside new. **Previous** and **Next** go through every
failed picture. If the app is right and the picture is old, **Use the New Picture** keeps
the new one (and moves to the next), and **Use All New Pictures** keeps them all.

A run also measures what each step would cost on the device, and compares it with the
figures kept in `tests/ref/<name>.speed`. A step that takes clearly longer than before gets
a warning, such as "tap 175 190 takes 3.1 times as long on the device". The test still
passes: perhaps the app does more now. Right-click the warning and choose **Keep the New
Speed** to compare with this run from then on.

Try your app with a lot of records, too. **Device ▸ Fill the Card** puts thousands of made-up
contacts, events, memos and to-dos on the simulated device.

Studio keeps `tests/` inside the project folder, but never installs it or puts it in a
package. Its scripts start the app themselves. To run one with pda-sim, put the
`copydir` and `app` lines from "Installing the app" first: the script's opening comment
names them.

## Running every test

A test is one command, so a short shell script runs them all and fails if any fails:

```sh
#!/bin/sh
set -e
for t in tests/*.txt; do
    pda-sim --headless --script "$t" --ref-dir tests/ref \
            --clean-data --data-dir /tmp/test-data --out-dir /tmp/test-data
done
```

Run it before each release, or on every push if your app's source is on a service such
as GitHub.
