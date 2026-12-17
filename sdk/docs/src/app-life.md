# An app's life: events

An Almanac app never runs a loop of its own. The system runs it: it calls one of your
functions when something happens, your function does its work and returns, and the
device goes back to sleep until the next thing happens. That's how the device lasts
weeks on a battery, and why an app that keeps the processor busy is stopped.

## Starting and stopping

| Function | When |
|---|---|
| `start()` | The app opens. Make controls and menus, read saved data. |
| `draw()` | The screen needs painting: just after `start()`, and when something the system put on top can't be restored. The controls have already been drawn. |
| `stop()` | The app is closing: another app, the Home button, power off. Save here. |

Only one app runs at a time. When the user switches away, `stop()` runs and the app is
gone, Lua state and all. The next time it starts, it starts from nothing, so anything
that matters goes in [files](files.md). Turning the device off counts as leaving: when
it turns on again, the app is started again.

## Input

| Function | When |
|---|---|
| `control(id, value, [col])` | A control was used. `value` depends on the control ([Controls](controls.md)). |
| `pen_down(x, y, [id])`, `pen_move(x, y, [id])`, `pen_up(x, y, [id])` | The stylus touched the app area outside any control, or inside a gadget (then `id` is the gadget's). |
| `key(name)`, `key_up(name)` | A hardware button: `"up"`, `"down"`, `"left"`, `"right"`, `"menu"`, `"find"`. |
| `char(c)` | A written or typed character no text field took. |
| `menu(id)` | A menu command was chosen. |
| `timer()` | The timer you set with `pda.timer(ms)` ran out. |

The app buttons, Home and power belong to the system. The Menu button opens your menus
if you have any.

## Timers

To do something later, or again and again, set a timer. It fires once; set it again
from `timer()` to repeat:

```lua
function app.start()
  pda.timer(1000)
end

function app.timer()
  seconds = seconds + 1
  app.draw()
  pda.timer(1000)   -- again in a second
end
```

The device sleeps between timer calls, so a once-a-second clock costs very little.
Don't make timers faster than you need: every wake-up uses battery.

## Where the device is

With the GPS module plugged in, `pda.location()` (revision 6) tells an app where the
device is. Ask from a timer; the receiver gives a new position once a second. From the
example app Where (`sdk/examples/where.pda`):

```lua
{{#include ../../examples/where.pda/main.lua:timer}}
```

It returns a table (`lat`, `lon`, `alt`, `speed`, `course`, `accuracy`, `sats`, `time`,
`fix`) when there is a fix, `false` and the number of satellites heard while it is still
searching, and `nil` when no module is plugged in. The first call turns the module on,
and it stays on until your app stops, so ask only while you need it: the receiver uses
more battery than the rest of the device.

## An icon in the title row

The launcher's title row shows the battery, Wi-Fi, Do Not Disturb and the other quick buttons.
Your app can offer up to four small icons of its own there (revision 42), such as a count or
something that is on. From the example app Water (`sdk/examples/water.pda`), which shows the
glasses drunk today and a tick once there are eight:

```lua
{{#include ../../examples/water.pda/main.lua:icons}}
```

```lua
{{#include ../../examples/water.pda/main.lua:show}}
```

The first time, the user is asked whether your app may show icons there; `pda.title_icon`
returns `false` if they said no. An icon stays when your app stops and after a restart, as you
last set it, so update it whenever what it shows changes, and take it away with
`pda.title_icon(id, nil)` when it means nothing any more. The user chooses which icons show and
on which side of the system's (Options ▸ Quick Buttons... in the launcher). The row is short:
when your icons don't fit, each side's go into one folder, which opens with a tap.

A tap on your icon opens your app. `pda.title_icon_tapped()` in `start` says which:

```lua
{{#include ../../examples/water.pda/main.lua:tapped}}
```

## Reminders and work while off

A reminder rings at a time you choose even when your app is closed, or the device is off: the
system's alarm alert, with your app's name on top, and Snooze. Each app has four, numbered 0 to
3. Set one with the time (as `pda.now()` gives it) and a short text:

```lua
{{#include ../../examples/nudge.pda/main.lua:remind}}
```

When it has rung, `reminder(slot)` runs: at once if your app is open, otherwise just after its
next `start`. A reminder rings once; set it again for the next day. One nobody answered also
goes into the notification list, and a tap there opens your app.

An app that fetches news, or tidies its files, can also **run by itself while the device is
off**, every 15 minutes or more. Put `"background": true` in the manifest and call
`pda.background(minutes)`; the user is asked the first time. Then `start` runs with the screen
dark and `pda.launch_reason()` returning `"background"`: nothing you draw shows, and dialogs
return as if cancelled. Do the work, tell the user with `pda.notify` if it matters, and call
`pda.exit()`. After 30 seconds the system stops the app anyway, and a tap ends the run at once.

```lua
{{#include ../../examples/nudge.pda/main.lua:background}}
```

Runs happen only while the device is off, a few at a time in one wake, so the battery barely
notices; requests work when Wi-Fi is on. Keep each run short.

## Opening things in other apps

Your app can hand a link or a file to the app that deals with it. `pda.open("mailto:...")`
opens a new message in Mail with the address, subject and body filled in; `sms:` goes to
Messages, a memo's file to Memo Pad, a book to Reader. `pda.share(text)` lets the user choose
an app to send text to (Send To): a new memo, a to-do item, an e-mail, or another card app.

```lua
{{#include ../../examples/postcard.pda/main.lua:handing}}
```

The other way round: list the links and files your app opens in the manifest, as `"opens":
["postcard:", ".card"]`, and add `"receives": ["text"]` to be offered in Send To. When
several apps can open something, the user chooses. Your app then starts with
`pda.launch_reason()` returning `"open"` or `"share"`, and `pda.launch_text()` saying what:

```lua
{{#include ../../examples/postcard.pda/main.lua:launched}}
```

A file you were opened with may be read by its full path, as Postcard does, but not changed:
save a copy in your own folder for that.

## How much memory there is

Devices differ: a Lua app has 1 MB on the test board and 3 MB on a Rev 1 Almanac, and later
devices may have more or less. `pda.memory()` tells your app what it has, in bytes: `total`,
`used` now, the `peak` since it started, and the `largest` piece a single allocation can get
(smaller than what is free once memory is broken up). Lua counts garbage as used until it is
collected, so call `collectgarbage()` first for a true figure.

```lua
{{#include ../../examples/room.pda/main.lua:memory}}
```

Use it to choose how much to load at once: a map or a book is read a part at a time when
`largest` is small. C and Rust apps get the same figures for `pda_malloc`'s memory.

## Playing sounds

From revision 49 an app can play its own sounds on the speaker, where the device has one
(built in, or the audio module): `pda.play` takes a WAV file, IMA ADPCM or 16-bit PCM with one
channel, from the app's folder or its package (`"pkg:sounds/bell.wav"`). It returns at once,
and `played` comes when the sound ends:

```lua
{{#include ../../examples/chimes.pda/main.lua:play}}
```

Leave the volume out to play at the speaker volume the user set in Settings ▸ Sounds. One
sound plays at a time, and it stops when your app stops. The microphone and the speaker share
one link, so while the microphone is open `pda.play` answers `"microphone on"`. Keep sounds short
and quiet by default, and to tell the user of something, a timer that ended or a message, use
`pda.sound` instead: it follows their choices of sound, vibration and quiet hours.

## Bluetooth devices

From revision 50 an app can talk to Bluetooth LE devices near it: heart-rate belts, thermometers,
scales, lamps, or a board of your own. Say `"bluetooth": true` in the manifest; the first time,
the user is asked whether your app may, and if Bluetooth is off they are asked to turn it on.

A device offers **services**, each with **characteristics** that can be read, written or
subscribed to. Bluetooth's own ones have short numbers (Heart Rate is `"180d"`, its measurement
`"2a37"`); others have a whole UUID. Look for devices with `pda.ble_scan`, connect to one from
`pda.ble_devices()`, then read, write or subscribe, one thing at a time. Every answer comes to
your app's `ble` function:

```lua
{{#include ../../examples/pulse.pda/main.lua:ble}}
```

One device at a time, without pairing (most sensors don't pair; one that insists answers
`"not allowed"`). Everything ends when your app stops, and nothing runs while the Almanac is off.
A device that keeps sending uses the battery: unsubscribe or disconnect when the user is done.

## Glance cards

From revision 51 an app can keep a **glance card**: two short lines saying what it has for the
user ("Water the fern tomorrow", "3 new stories"). The launcher shows the cards above its icons
and apps such as Today list them, but only if the user has turned glance cards on in Settings:
they are **off at first**, because some people find them more distracting than useful. Tapping
a card opens its app.

Set the card whenever what it says changes; setting the same text again does nothing, so
calling it each time the app starts is fine. It stays after your app stops, and a background
run (above) can update it:

```lua
{{#include ../../examples/fern.pda/main.lua:glance}}
```

Keep it short and calm: what is due, not advertising. `pda.glance()` with no text takes the card
away; a deleted app's card goes with it. `pda.glances()` lists every app's card (nil, `"off"` when
the user turned them off), for an app that gathers them.

## When something goes wrong

An app cannot crash the device. The system stops the app, shows **App Error** with the
reason, and goes back to the launcher, if the app:

- raises an error it doesn't catch;
- runs for more than **5 seconds** without returning (an endless loop, or far too much
  work in one go);
- uses more memory than its heap (see above);
- recurses too deeply.

<div class="shots">
<figure><img class="shot" src="img/life-crash.png" alt="The App Error alert"><figcaption>sdk/examples/crash.pda, stopped</figcaption></figure>
</div>

It also writes a **crash report** on the card, `PDA/logs/<your app>.crash.txt`: your app's
version, the time, the system's revision, the error with its traceback, and the last lines
your app logged with `pda.log` (which also go to `PDA/logs/<your app>.log` whenever it
stops). Almanac Desktop and Studio show them. At its next start your app can read the
report once with `pda.last_crash()`, say to offer sending it to you:

```lua
{{#include ../../examples/oops.pda/main.lua:last_crash}}
```

Long jobs, such as reading a big file, should be split up: do a piece, set a short
timer, do the next piece in `timer()`.

## The sandbox

An app can use the Lua base library and `string`, `table`, `math`, `utf8` and
`coroutine`, plus `os.time()` and `os.clock()`. It can't use `io`, `debug`, `package`,
the rest of `os`, or load compiled Lua code. Files go through `pda.read` and
`pda.write`, in the app's own folder only. `require("name")` loads `name.lua` from your
package, so a bigger app can be split into modules.
