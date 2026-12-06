# GPS module

Plug it in and the **GPS** app opens: where you are, the satellites, a track recorded to
the card, and the clock set from the satellites' time. Other apps get the location
through `pda_location()` (`pda.h` revision 6). Plan and parts: `docs/modules.md` §2;
decisions: `docs/decisions.md` 2026-12-06.

The module has no microcontroller of its own: a **u-blox MAX-M10S** receiver (user's
choice 2026-12-06) talks NMEA 0183 straight to the PDA over the expansion UART. The PDA
does the rest.

## ID EEPROM

| Field | Value |
|---|---|
| Vendor, product | 0x0001, **0x0003** |
| Flags | UART, open (the GPS app opens when it is plugged in), power only while its app runs (`EXP_FLAG_APP_POWER`) |
| UART | 9600 baud, 8N1 (the MAX-M10S's default; **check** on the module) |
| App | `gps` |
| Current | 40 mA allowed (`max_ma`); the receiver draws about 10–25 mA while tracking **(check on the datasheet and measure, CLAUDE.md §3 rule 7)** |

`tools/mkmodid.py` writes it like the others.

## What the PDA reads

`os/nmea.c` parses, from any talker (GP, GL, GA, GB/BD, GQ, GN):

| Sentence | Used for |
|---|---|
| RMC | position, speed, course, date and time, fix valid |
| GGA | fix quality, satellites used, HDOP, altitude above mean sea level |
| GSA | 2D / 3D, which satellites are used (NMEA 4.10's system id tells GN lists apart) |
| GSV | satellites in view per system: elevation, azimuth, signal |

A sentence is used only when it is whole, at most 100 characters (the standard says 82)
and its checksum is right; a sentence whose time or date cannot be (25:00, month 13) is
refused whole. Others (VTG, TXT, ...) are counted and ignored. Nothing is sent to the
receiver: it runs on its defaults (1 Hz). `tests/unit/test_nmea.c` feeds it hostile input
too.

## The service (`os/gps.c`)

The OS, not the app, reads the UART, so a recording goes on in other apps and with the
screen off. It keeps the latest fix (current for 3 s after the last valid RMC/GGA) and
the satellite list.

**Power.** The module is on while the GPS app runs (`EXP_FLAG_APP_POWER`), and also while
a track records or an app has called `pda_location()` (`exp_keep_on()`); otherwise its
EXP_3V3 is off. Each power-on starts the receiver cold unless its backup supply kept its
almanac: the first fix takes from seconds to a minute under open sky.

**Set Clock** sets the RTC from the GPS time (UTC, plus the time since the sentence
arrived) and re-arms the alarms. The time zone stays the user's.

## Track logs

One **GPX 1.1** file per recording in the card's `PDA/tracks/`, named by the local date
and time it started: `PDA/tracks/2026-12-06_101502.gpx`. One `<trk>` with `<trkseg>`s; a
new segment starts after a gap of more than 30 s without a fix (and after a restart).
Each point has its latitude and longitude (7 decimals), height (`<ele>`, metres above sea
level, when the fix is 3D) and UTC time:

```xml
   <trkpt lat="51.5008028" lon="-0.1273803"><ele>12.40</ele><time>2026-12-06T10:15:03Z</time></trkpt>
```

- **Every** 1, 5 (the default), 15 or 60 s: a point when that much GPS time has passed
  (`gps.every` in settings).
- Points wait in RAM (16 of them) and go to the card at least once a minute, before the
  device dozes, and before the card is shared over USB. A power cut loses at most that.
- The file always ends with its closing tags, so a PC can read it at any moment: adding
  points cuts the tail off (`hal_fs_truncate`, new) and writes the points and the tail
  again. A file cut short by a power cut is repaired at the next write, after its last
  whole point (`os/gpx.c`, `tests/unit/test_gpx.c` cuts it at every length).
- The recording's file is kept in settings (`gps.track`): after a restart the recording
  goes on, counting the points already in the file.
- It stops when the user taps Stop or the module is taken out. Without a card it does not
  start.

## Dozing

Turning off (the power button or auto-off) while a track records **dozes** instead of
going into deep sleep: the screen goes blank, the light off, and the app stops (and saves)
as usual, but the OS keeps running to read the module (`os.c`, `hal_power_doze()`).
A tap, a button, USB or an alarm wakes it fully, back in the same app. If the recording
ends while dozing (the module taken out) the device turns off for real.

Why not deep sleep: waking from Pstate restarts the OS (Phase 2), and the receiver's own
10–25 mA outweighs the PDA idling between its bytes. On the board, `hal_power_doze()` is
where the panel's 5 V boost goes off and the clock slows (Phase 2; to measure).

## The GPS app (`apps/gps`)

- Status (searching, 2D/3D fix and satellites used), latitude and longitude, altitude,
  speed and compass direction, a rough accuracy (about 2.5 m per unit of HDOP).
- A bar for each satellite heard: its signal, filled if used in the fix.
- The track: file, points, distance, time. **Record** / **Stop**, **Set Clock**, and the
  **Every** popup.
- Options: Coordinates (decimal degrees, degrees and minutes, degrees minutes seconds;
  `gps.coord`), Units (metric or imperial; `gps.imperial`).

## For apps: `pda_location()` (revision 6)

```c
pda_location_t loc;
int r = pda_location(&loc); /* 1 fix, 0 searching, PDA_E_NOENT no module */
```

Whole numbers only (degrees × 10⁷, cm, cm/s, hundredths of a degree, decimetres), so C,
Lua and Rust read it alike. The first call keeps the module on for the app until it
stops. Lua: `pda.location()` returns a table (`lat`, `lon`, `alt`, `speed`, `course`,
`accuracy`, `sats`, `time`, `fix`), or `false, heard` while searching, or `nil`. The
example app **Where** (`sdk/examples/where.pda`) shows it and the distance from a marked
place.

## In the simulator

`exp insert gps` plugs in `sim/gps_fake.c`, which sends a second of MAX-M10S-style
sentences (RMC, GGA, GSA per system, GSV for GPS and Galileo, VTG) every simulated
second while it is powered. `gps at LAT LON [ALT]`, `gps move SPEED HEADING`,
`gps fix none|2d|3d`, `gps sats N`, `gps clock ISO`, `gps garbage` (`sim/README.md`).
Tests: `tests/ui/gps.txt`, `tests/unit/test_{nmea,gpx}.c`.

## Not yet

- The module's schematic (antenna away from the NFC loop and the Qi coil, a backup
  supply that does not back-power the expansion connector while EXP_3V3 is off).
- Faster fixes: sending the receiver the time and last position (u-blox's own binary
  protocol, UBX), or AssistNow.
- Waypoints, a map of the track, sunrise and sunset for the Date Book.
- Measured current of the module and of dozing (`docs/power-log.md`).
