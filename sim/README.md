# Almanac desktop simulator

Runs the same `firmware/os`, `firmware/ui`, and `firmware/apps` code as the device, with
an SDL2 implementation of the HAL (`firmware/hal/hal.h`).

```bash
cmake -S sim -B build-sim -G Ninja && cmake --build build-sim
./build-sim/pda-sim                       # window (2x, or smaller to fit the screen), mono
./build-sim/pda-sim --color --zoom 1.5
./build-sim/pda-sim --headless --script tests/ui/input.txt --screenshot out.png
ctest --test-dir build-sim                # unit tests + every tests/ui/*.txt script
```

Dependencies: SDL2 (or sdl2-compat), libpng, CMake ≥ 3.16.

## Window controls

| Input | Simulates |
|---|---|
| Left mouse button + drag | Stylus (`penDown` / `penMove` / `penUp`) |
| `P` | Power button |
| `1` `2` `3` `4` | App buttons 1–4 (Date Book, Address, To Do, Memo) |
| Arrow keys | Up / Down / Left / Right buttons |
| `H` `Tab` `C` `F` | Silkscreen soft buttons Home, Menu, Calc, Find (or click them) |
| Click `abc` / `123` in the writing area | On-screen keyboard (letters / numbers and symbols); **Hide** closes it. This is how to type in the window |
| `]` / `[` (or `Page Up` / `Page Down`) | Volume up / down (the side buttons; the volume bar shows) |
| `J` | Headphones into or out of the jack (needs `--builtin speaker`) |
| `B` | The Bluetooth headphones leave or come back into range (pair them first in Settings ▸ Bluetooth: Look) |
| Mouse wheel, `+` / `-` | Brightness thumbwheel (the front light follows; its % is shown in the title bar) |
| `M` or `F2` | Toggle color / mono mode |
| `F5` | A remote's button pressed at the IR receiver (a NEC code, different each time) |
| `F9` | Device speed on/off (`--speed device`; `docs/speed.md`): apps run as slowly as on the device |
| `F12` | Screenshot (to `--screenshot` path, else `screenshot.png`) |
| `Esc` or closing the window | Quit (stops the current app) |

The 9-button set is provisional until the enclosure is designed (`firmware/os/evt.h`).

## Options

| Option | Meaning |
|---|---|
| `--headless` | No window. Time is virtual (starts at 0 ms; wall clock starts 2026-01-01 00:00:00 UTC), so runs are deterministic. With a window, the clock is the host's, shown in the zone set in Settings (UTC until one is chosen). Exits when the script ends. |
| `--script FILE` | Scripted input (works with or without a window). |
| `--screenshot FILE` | Save the panel as PNG on exit. |
| `--app NAME` | First app to run (default `launcher`; names in `firmware/apps/apps.c`). |
| `--color` | Start in color mode (default: the saved Settings choice, mono on a fresh device). |
| `--panel NAME` | The screen: `ls044` (the device's 4.4" Sharp, black and white, 240 × 320, compact silkscreen; the default) `jdi027` (2.7" JDI color, 240 × 400), or `ls032` (3.16" Sharp, 336 × 536, a test panel whose app area is 336 × 336, for checking layouts). Or any size from 240 × 240 to 480 × 800: `320x480`, `320x480c` in color, `320x480@165` with the pixels' size in 1/1000 mm. See `docs/display.md`. UI test scripts run on `jdi027` unless they say `# panel: NAME`. |
| `--device phone` | The flip phone (`docs/phone.md`): its 2.8" screen, keys to click, lid and lid screen. Its keys on the PC and its script commands (`lid`, `checklid`, `bodyshot`) are listed there. |
| `--true-size` | Show the panel at its real size (2.7" JDI: 35.3 × 58.8 mm; 4.4" Sharp: 68.4 × 90.8 mm, portrait), smoothed. Needs your monitor's pixels per inch: pass `--ppi N` (SDL's own guess is often wrong). Check with a ruler. |
| `--ppi N` | Your monitor's pixels per inch, for `--true-size`: its width in pixels ÷ its width in inches |
| `--zoom N` | Window scale, fractions allowed (`1.5`). Default 2, or smaller so the window fits the screen. The window can also be resized; the panel scales with it. |
| `--ref-dir DIR` | Reference images for `check` (default `tests/ui/ref`). |
| `--out-dir DIR` | Where `<name>.actual.png` goes when a `check` fails. |
| `--update-refs` | `check` writes the reference instead of comparing. Look at every new image before committing it. |
| `--data-dir DIR` | Simulated storage root (default `sim-data`). `flash/` is the internal flash (OS settings), `sd/` the microSD card (the user's data and installed apps in `sd/PDA/`; the drive USB sync shows a PC); files there are what the device would store, so you can read or edit them. |
| `--welcome` | Start a fresh device with the welcome in headless mode too (a window always does). |
| `--clean-data` | Empty the storage root first (a fresh device). ctest uses this, with one folder per test. |
| `--no-sd` | Start with no microSD card (removes `sd/`). |
| `--sd-image FILE` | `/sd` is a FAT/exFAT disk image run through the firmware's own FAT code (`drivers/fat_vol.c`), e.g. a `dd` copy of a real card. A missing file is created as a 64 MB image and formatted. |
| `--lua-heap KB` | Lua app heap size (default: the `--psram` board's, 1024 or 3072) |
| `--repeat-random` | The same "random" numbers each run, so pictures of keys and codes match (a screen test's `# random: repeat` line) |
| `--builtin gps,camera` | parts built into the simulated device (the names of `exp insert`, and `speaker`: a codec with a speaker and a headphone jack, `docs/audio-out.md`; with a window open, what it and Bluetooth headphones play is heard on the PC's speaker: music, alert recordings, Read Aloud); a script's `part builtin ...` does it from the next `reboot` |
| `--without nfc,light` | features the device does not have (`docs/porting.md`); a script's `part without ...`. `buzzer`: no buzzer, so alert sounds only on a fitted speaker (`part builtin speaker`), as on Rev 1 |
| `--psram 8\|16` | the PSRAM areas of the 8 MB test board or the 16 MB Rev 1 (default 16, or `$PDA_SIM_PSRAM`; `firmware/hal/psram_sizes.h`) |
| `--work-log FILE` | What each stretch of work would cost on the device: script line, what it was, app, processor ms, thousands of instructions here (the same each run), display ms, storage ms, pictures. `tools/worklog.py` runs the screen tests with it, lists the dearest and compares two runs (`docs/speed.md`). |
| `--link-port PORT` | With `PDA_SIM_REAL_NET=1`, Wi-Fi sync (`docs/link.md` "Over Wi-Fi") listens on 127.0.0.1:PORT for a real Almanac Desktop (no mDNS: give Desktop the address) |
| `--power-log FILE` | Log every simulated idle wait and turning off as `<ms> sleep\|wake\|off\|on <reason>`. |
| `-v` | Debug logging (events, sleep/wake). |

## Script commands

One command per line; `#` starts a comment. Commands run only when the OS loop is idle
(its queue is empty and the screen has been flushed), so `check` always sees the result
of earlier input.

| Command | Effect |
|---|---|
| `app NAME` | Switch to an app (stops the current one) |
| `tap X Y` | Pen down + up at X,Y |
| `down X Y` / `move X Y` / `up X Y` | Single pen events |
| `stroke X1 Y1 X2 Y2 ...` | Pen down at the first point, moves through the rest, up at the last |
| `key NAME [down\|up\|press]` | Button event; `press` (default) = down + up. Names: `power app1 app2 app3 app4 up down left right`, and the silkscreen soft buttons `home menu calc find` |
| `write TEXT...` | Like `type`, but each character is drawn as its handwriting stroke in the writing area and read by the recognizer (capitals add the shift stroke). Greek and Cyrillic letters need the writing area switched to their alphabet |
| `setting KEY VALUE` | Sets a system setting as Settings would (e.g. `setting lang ru,en`; a whole number is saved as a number: `setting words 7`) and draws the silkscreen again |
| `memory` / `memory below KB` | Logs the running app's `pda_malloc` memory (C and Rust apps): in use, the most since it started, the app heap left; `below` fails if the most reached KB |
| `speed device [NAME\|FILE]` / `speed full` / `speed show` | Run at a device's speed (`docs/speed.md`): built-in `rev1` `rev0` `picoplus2w` `rev1-300` `pc`, or a profile file; `show` logs how much slower it is and the time the work took on the device |
| `type TEXT...` | Text input (`EVT_CHAR`), words joined by one space; `\n` return, `\b` backspace, `\s` space, `\t` Tab. At most 60 characters per command |
| `wait MS` | Advance time (virtual in headless mode) |
| `realwait MS` | Wait MS of **real** time, the simulated clock moving with it, for real servers' answers (e.g. the app store's server run on this PC) |
| `mode mono\|color` | Switch the color mode |
| `wheel PCT` / `wheel none` | Turn the brightness wheel to PCT (0–100; old name `backlight`), or take it away (no reading: the light starts at the saved level) |
| `sound was WHAT [HOW]` | Fail unless the last sound since the last `sound was` is WHAT (`none` `key` `message` `alarm` `beep`), and HOW (`sound` `vibrate` `both`). In the window the PC's speaker plays them, the motor as a low hum |
| `alert sound is SPEC` / `alert recording is on\|off` | Fail unless the last named alert sound played (a notification, a text, a call, a sound chosen in a list) was SPEC (`docs/alert-sounds.md`: `system`, `chime`, `app:NAME`, `file:NAME`...), or unless a recorded one is playing |
| `light is PCT` | Fail unless the front light is at PCT (it follows the wheel, and is off while the device is off) |
| `game slow N\|pause\|run\|step\|boxes on\|off` / `game fps N` | The game tools (`pda.h` revision 66): frames N times further apart (1 normal, up to 16, the game sees its usual frame time), stopped, going again, one frame on; the collision boxes `pda.move` was given, drawn over the screen. `game fps N`: fail unless the game runs at about N frames a second |
| `tones on buzzer\|speaker` | Fail unless the OS last sent alert tones there (`docs/audio-out.md` "Alerts on the speaker") |
| `torch is off\|on\|flash\|PCT` / `torch flashed [none]` | Fail unless the flashlight is off, on, firing the photo flash or at PCT / unless the photo flash fired (or didn't) since the last check (the phone has a flashlight; elsewhere `part builtin torch`) |
| `napped [none]` | Fail unless the closed phone slept in place (`hal_power_nap`, Settings ▸ When Closed: Sleep) since the last check (or didn't) |
| `tz ZONE` | Set the device's time zone by IANA name (`tz America/New_York`), as Settings ▸ Time zone does |
| `settime YYYY-MM-DD[THH:MM[:SS]]` | Set the simulated RTC (local time in the device's zone; UTC until one is chosen in Settings) |
| `skip 15m\|2h\|1d\|90s` | Move the clock forward by that much, as if the time had gone by, without the running time: alarms, reminders and background runs that fall due happen (each one once, so step through a long time in short skips; Studio's Device ▸ Skip Ahead does) |
| `open LINK\|PATH` | Hand a link (`postcard:hello`, `https://...`) or a card file (`/sd/...`) to the device as an app's `pda_open` would: the app that opens it starts, or Open With asks (`os/open.c`); done the next time the device waits, so a chooser can show |
| `share TEXT` | The same for `pda_share`: Send To lists the apps that take text |
| `putfile PATH WORDS...` | Write a file on the simulated storage (`/flash/...`, `/sd/...`) as a PC would over sync (it works while the card is shared, like the PC's own writes), making missing folders; words joined by spaces, `\n` newline, `\s` space, `\t` tab. `#` cannot appear (it starts a comment) |
| `appendfile PATH WORDS...` | Like `putfile`, but adds the words at the end of the file (for files longer than one script line) |
| `cliphas WORDS...` | The clipboard holds that text (words joined as in `filehas`); `cliphas` alone: it is empty |
| `cuts clear\|show\|none` | The language check: `clear` starts listening for text drawn cut short with "..." (or too long for its control: width -1); `show` logs each one with the tag `cut` (x,y width "text"); `none` fails if there is any. Almanac Studio's Check Languages uses it |
| `speechbench` | The bring-up's speech test (`speech_bench`): opens the card's voice for the user's language and makes a sentence's sound without playing it; fails if it cannot. Logs the times (the simulator's are not the device's) |
| `said WORDS...` | Fail unless the screen reader's last words (Settings ▸ Comfort ▸ Screen reader, `os/screenrd.c`) held the text |
| `filehas PATH WORDS...` | Fail unless the file holds the words (as in `putfile`): a log or export an app wrote |
| `filelacks PATH WORDS...` | Fail if the file holds the words (a missing file passes): text that must not be readable there |
| `rmfile PATH` | Delete a file on the simulated storage |
| `nofile PATH` | Fail if the file or folder is there |
| `ble heart BPM`, `ble battery PCT`, `ble away`, `ble near`, `ble slow yes\|no`, `ble subscribed yes\|no`, `ble written HEX` | The "Fitness Band" apps connect to (`ble_fake.c`): its heart rate and battery, going and coming back, answering after 300 ms, and checks of what the app did |
| `jack in\|out` | Headphones into or out of the built-in jack (needs `speaker` built in; `sim/aout_fake.c`) |
| `btaudio near\|away` | The fake Bluetooth headphones "Sam's Earbuds" and speaker "Desk Speaker" come into range or leave (paired ones connect when chosen) |
| `btaudio key play\|pause\|next\|prev` | A button on the connected headphones |
| `aout is NAME [MS]` | Fail unless sound goes to NAME (`speaker`, `headphones`, `bluetooth`, `module`, `none`); with MS, unless at least MS ms have played there |
| `running NAME` | Fail unless app NAME is the one open (it started and no error or message stopped it) |
| `copydir DIR PATH` | Copy a folder (or one file: a `.pda` package): a relative DIR is looked for next to the script first (an app maker's own tests, `sdk/docs/src/testing.md`), then in the repository (e.g. `sdk/examples/hello.pda`); an absolute DIR is used as it is. It is copied to the simulated storage, as a PC would over sync (also while shared); the launcher lists new apps after `usb connect` + `usb eject` or a card change |
| `usb connect` / `usb eject` / `usb unplug` | USB sync: a computer configures the device (the USB Sync screen opens and the card is unmounted), ejects the drive, or the cable is pulled (both return to the launcher with the card back) |
| `ir nec HEX` / `ir raw US...` | A remote sends a NEC code (e.g. `0x20DF10EF`) or raw mark/space microseconds to the IR receiver; it arrives only while the receiver is on (IR Remote's Learn screen) |
| `ir sent HEX` / `ir sent N` / `ir sent none` | Fail unless the last code sent was that NEC code, had N timings, or nothing was sent |
| `nfc tag MODEL [LINK]` / `nfc away` | Hold a tag to the back of the device, or take it away; while the device is off, holding one wakes it if Settings ▸ Wake on NFC tap is on. MODEL: `ntag213`, `ntag215`, `ntag216` (Type 2), `t4` (Type 4), `payment` (a bank card: only identified), `classic1k`, `felica`; LINK is put on it as its data (blank and formatted without one). The tags answer with `os/nfc_emu`, the code the device acts as a tag with |
| `nfc written TEXT` | Fail unless the held tag's first record reads TEXT as the NFC app describes it (e.g. `Link: https://example.com/`) |
| `nfc phone [TEXT]` / `nfc phone none` | A phone reads the device while it acts as a tag (NFC app's Act as Tag): fail unless it could (and its first record reads TEXT), or, with `none`, if the device answered |
| `nfc almanac [nobt]` | "Sam's PDA" is held back to back with the device, waiting for beams over NFC (with its Bluetooth on, so bigger beams go to it over Bluetooth; `nobt`: off) |
| `nfc beamed KIND WORDS...` / `nfc beamed none` | Fail unless the Almanac held to the device got a beam over NFC of KIND (`memo`, `contact`, `event`, `todo`) containing WORDS (as in `putfile`), or, with `none`, if it got one |
| `nfc beam KIND TITLE WORDS...` | The Almanac held to the device beams this record to it over NFC (the device must be on, outside the NFC app) |
| `irda almanac [busy]` / `irda away` | The device is pointed at "Sam's PDA", another Almanac listening over infrared (`busy`: holding a beam its user has not answered), or no longer. Coming into view again forgets the beam it got last |
| `irda beamed KIND WORDS...` / `irda beamed none` | Fail unless Sam's PDA got a beam over infrared of KIND containing WORDS (as in `putfile`), or, with `none`, if it got one |
| `irda beam KIND TITLE WORDS...` | Sam's PDA (in view) beams this record to the device over infrared |
| `irda result sent\|busy\|toobig\|failed\|none` | Fail unless Sam's PDA's last beam ended so (`none`: still going) |
| `irda power on\|off` | Fail unless the device's IrDA transceiver is on (it listens while the device is on) or shut down |
| `wifi away` / `wifi near` | The simulated networks (HomeNet, password `secret123`; CoffeeShop, open; Neighbor 5G) go out of or come back into range; going away drops a connection, and coming back rejoins it (the HAL's retry, at once here) |
| `power state on\|off\|doze` | Fail unless the device is on, or turned off (auto-off or the `power` key) and waiting for a wake source: a tap, a hardware button, the module, USB, or an alarm (waking restarts the OS in the app that was open), or dozing: turned off while a GPS track records, the screen blank and the OS still running (`docs/gps.md`) |
| `power source battery\|usb\|pad [charging\|full\|fault]` | Where power comes from: the battery alone, USB, or a wireless charging pad (charging by default, `full`, or `fault`: the charger stopped). USB or the pad arriving wakes the device when it is off |
| `power battery MV` | The battery's voltage in mV (default 3900, about 70 %; `-1` = unknown). The OS turns it into a percentage (`os/battery.c`) |
| `sleep` | Deep sleep and wake, as on the device: Wi-Fi and Bluetooth are turned off without changing the user's choices, then the OS restarts (Pstate wakes through `main()`) |
| `wifi join SSID [PASSWORD]` | Turn Wi-Fi on and join a simulated network, as Settings ▸ Wi-Fi would (`wifi join HomeNet secret123`; no password for an open one); it is remembered if it works |
| `wifi hide SSID` / `wifi show SSID` | One simulated network goes out of / comes back into range (a connection to it drops; nothing rejoins by itself until the radio comes up again) |
| `wifi rekey SSID PASSWORD` | A simulated network's password changes, as if its router's was |
| `wifi joined SSID\|none` | Fail unless connected to that network (or to none) |
| `wifi radio on` / `wifi radio off` | Fail unless the Wi-Fi radio is powered (or not) |
| `bt away` / `bt near` / `bt busy` | The simulated other Almanac ("Sam's PDA") leaves, comes back, or answers "busy" to beams. The other devices it finds are "Fitness Band" and one with no name |
| `bt radio on` / `bt radio off` | Fail unless Bluetooth is on (or off) |
| `bt receive KIND TITLE WORDS...` | "Sam's PDA" beams a record here: KIND is `memo`, `contact`, `event` or `todo`, TITLE one word (`\s` for spaces), the body as in `putfile`. Fails if this device would refuse it (Bluetooth off, or a beam already waiting) |
| `bt receive app ID VERSION FOLDER` | "Sam's PDA" beams a card app: the package in FOLDER on the simulated storage (`/sd/...`, e.g. put there with `copydir`) as app ID, version VERSION |
| `bt sent KIND WORDS...` | Fail unless the last beam sent was KIND (`app` too) and its body contains WORDS (as in `putfile`) |
| `bt kbd passkey` / `bt kbd wrong` | The keyboard being paired ("Travel Keyboard", found by Look in Settings ▸ Bluetooth; it always shows passkey 482916) has the passkey typed right, or wrong |
| `bt kbd away` / `bt kbd near` | The paired keyboard goes to sleep or out of range (disconnects), or wakes up (connects again while Bluetooth is on) |
| `bt kbd state none\|waiting\|pairing\|connected` | Fail unless the keyboard is in that state |
| `bt kbd type TEXT...` | The connected keyboard types TEXT as key presses (Shift added where needed), words joined by one space; `\n` Enter, `\b` Backspace, `\s` space. At most 60 keys per command |
| `bt kbd key [shift\|ctrl\|alt\|altgr]... NAME` | One key press on the connected keyboard. NAME is one character or `enter esc backspace capslock left right up down pageup pagedown menu f1`..`f5` (what each does: `firmware/os/hidkey.h`) |
| `phone pair` / `phone pair refused` | The simulated phone ("Pixel 8") starts pairing; fail unless the PDA accepts it (only while Settings ▸ Bluetooth ▸ Pair Phone is open; passkey 135792), or with `refused`, unless it refuses |
| `phone passkey` / `phone wrong` | The user types the passkey on the phone right, or wrong |
| `phone away` / `phone near` | The paired phone disconnects, or connects again |
| `phone state none\|connected` | Fail unless the phone is in that state |
| `phone send OP [key=value]... [body WORDS...]` | The phone sends a PDA Link request (`docs/link.md`); in values and the body `\s` is a space, `\n` a newline, `\t` a tab |
| `desktop connect` / `desktop close` | A computer (sim/linkpc_fake.c, the same os/linksec.c as Almanac Desktop) connects to Wi-Fi sync, or goes away |
| `desktop pair [NAME]` / `desktop code same` / `desktop confirm` | It starts pairing (as "Desktop PC" or NAME) and goes on through the nonces; fail unless both ends have the same code; its user says the codes match |
| `desktop session` / `desktop new-id` | It starts a sealed session with the key it paired with; or forgets it and takes a new client id |
| `desktop send OP [key=value]... [body WORDS...]` / `desktop got TEXT...` | It sends a message (escapes as for `phone send`); fail unless the last answer contains TEXT |
| `desktop await code\|left` | Wait (real time, up to 60 s) until a real computer is pairing, or has synced and left (Almanac Desktop's test against `--link-port`) |
| `desktop is none\|open\|pair\|code\|waiting\|paired\|refused\|session\|gone` | Fail unless the computer is in that state |
| `phone expect TEXT...` / `phone expect-not TEXT...` | Fail unless the last response contains (or does not contain) TEXT (same escapes) |
| `phone noreply` | Fail if the last request was answered |
| `phone socket PORT` | Listen on 127.0.0.1:PORT; one TCP client's requests (u32 little-endian length, then the message) go to the PDA and responses come back framed the same way, until it disconnects (`tests/web/link_test.mjs`) |
| `mesh text\|dm NODE WORDS...` | The simulated Meshtastic module (`sim/mesh_fake.c`, plugged in with `exp insert mesh`) receives a text from node `ANA`, `BASE` or `TBOT`, to everyone (`text`) or to this PDA (`dm`) |
| `mesh sent all\|NODE WORDS...` | Fails unless the module's last SEND_TEXT went to everyone / that node with exactly that text |
| `mesh waiting N` | Fails unless N received texts still wait for the PDA's GOT |
| `mesh resend` / `mesh garbage` | The module repeats its unanswered texts / line noise and a broken frame on the UART |
| `mesh acks ok\|none\|fail` | The delivery report the module gives for later direct messages |
| `mesh silent on\|off` | The module stops (or starts) answering HELLO and GET_NODES |
| `mail fake on\|off\|reset` | Send Mail's connections to the in-process IMAP/SMTP server (`sim/mail_fake.c`) instead of the network; `reset` empties its mailbox (any host and user; password `secret`; ports 993/143 IMAP, 465/587 SMTP, 143 and 587 with STARTTLS) |
| `mail account NAME...` | Add a Mail account on the fake server (Sam Lee <sam@example.org>, IMAP 993, SMTP 465, password `secret`) |
| `mail check` | Start a check of every account now, as Mail's timer would (fails if none starts: no account or no Wi-Fi) |
| `mail add FROM SUBJECT... \| BODY...` | A new message in the fake INBOX, dated the simulated clock's now. In FROM, `_` stands for a space (`Ann_Lee_<ann@x.org>`); in BODY, `\n` for a line break |
| `mail addfile FILE` | A whole message (an `.eml` file, relative to the repository) in the fake INBOX |
| `mail password P` / `mail down on\|off` / `mail reject ADDR\|none` | The fake server's password; refuse connections; answer 550 to RCPT TO that address |
| `mail seen UID` / `mail remove UID` | A message read / deleted on "another device" |
| `mail count FOLDER N` / `mail state UID seen\|unseen\|deleted\|gone` / `mail sent N [ADDRS...]` | Fail unless the fake folder (INBOX, Sent, Trash) has N messages / the message is in that state / N messages were sent over SMTP (the last to exactly ADDRS) |
| `exp insert mesh\|camera\|gps\|keyboard\|audio\|thermal\|fingerprint\|cellular\|env\|env-basic\|maker\|radio\|noapp\|blank\|damaged\|silent` | Plug in an expansion module: the Meshtastic radio, the camera module (`sim/camera_fake.c`, below), the GPS module (`sim/gps_fake.c`, below), the keyboard sled (`sim/kbd_fake.c`, below), the audio module (`sim/audio_fake.c`, below; the camera module has its microphone too), the thermal camera (`sim/thermal_fake.c`, below), the fingerprint reader (`sim/fprint_fake.c`, below), the cellular modem (`sim/cell_fake.c`, below), the Environment Sensor (`sim/env_fake.c`; `env-basic`: without its CO2 sensor), the Maker module (its serial port has a fake router console on it, `sim/serial_fake.c`; its ADC and I/O pins are `sim/maker_fake.c`, below), the Radio module (`sim/radio_fake.c`, below), a module whose app is not installed, a blank EEPROM, one with a wrong CRC, or one whose EEPROM does not answer (`docs/expansion.md`) |
| `camera picture NAME` | The simulated camera module's picture: `tests/ui/camera/NAME.png` in the viewfinder (dithered as the module will), `NAME.jpg` the photo Take saves. A new frame is sent when the app asks and when the picture changes (not a steady stream) |
| `camera code WORDS...` | The module decodes a code with this text (words joined by spaces; `\n` a line break, `\s` a space): sent at once if Scan is on, else when it turns on |
| `camera fail` / `camera garbage` | The next photo fails (the module's ERROR) / a damaged frame on the UART, which the PDA drops |
| `gps at LAT LON [ALT]` | Where the simulated GPS module is (degrees, metres above sea level). It sends RMC, GGA, GSA, GSV and VTG once a second of simulated time while powered; long `wait`s are cut at each second so none is skipped. Its clock starts at the simulated clock's time when plugged in |
| `gps move SPEED HEADING` | Moves from there at SPEED m/s towards HEADING degrees, one step a second (`gps move 0 0` stops) |
| `gps fix none\|2d\|3d` / `gps sats N` | The fix it reports (none: searching, satellites heard but no position) / how many satellites it hears (0–16; the weaker ones are left out of the fix) |
| `gps clock ISO` | Its own clock (UTC, `2026-12-06T09:30:00`), to check Set Clock |
| `gps garbage` | Noise and a sentence with a wrong checksum before the next second's sentences |
| `kbd type WORDS...` | The simulated keyboard sled (it runs the sled's own code, `modules/keyboard/src/`) types like a person, one key step every 20 ms of simulated time, holding Fn or Shift around the keys that need them: `wait` for it (about 50 ms a character). Words joined by spaces; `\n` Enter, `\b` Del, `\s` a space. Fails for a character not on its keys (`docs/keyboard.md`) |
| `kbd press KEY[+KEY...]` / `kbd release` | Hold keys down by their cap names (`q`, `fn+q`, `shift`, `Left`, `Home`, `Menu`, `Del`, `Enter`, `Space`), pressed in that order / let every key go. Held keys repeat their report every 250 ms; asleep (after the PDA's SLEEP), a key pulls EXP_INT instead |
| `kbd led caps\|off` / `kbd drop N` / `kbd garbage` | Fail unless the sled's Caps Lock light is on or off / lose the sled's next N frames on the wire / noise and a frame with a wrong CRC |
| `audio level PCT` | How loud the sound in front of the simulated microphone is (audio module or camera module; it runs the module's own code, `modules/audio/src/`): a voice-like tone, 0 = quiet, default 40 |
| `audio tone HZ [TENTHS]` | A steady tone with its first overtones instead of the voice (`audio tone 440 5` = 440.5 Hz; 0 = the voice again) |
| `audio played MIN MAX` / `audio volume PCT` | Fail unless the audio module's speaker played MIN..MAX ms of sound since the last `audio played` / plays at that volume |
| `audio drop N` | Lose the module's next N frames on the wire (recorded blocks: the PDA fills the gap with silence) |
| `thermal background T` / `thermal spot N X Y R T` / `thermal spot N off` | The simulated thermal camera's scene (`sim/thermal_fake.c`, running the module's own code `modules/thermal/src/`): the background in °C, and up to six round things (N 0–5) at X, Y with radius R in sensor pixels (32 × 24) and temperature T |
| `thermal scene room\|clear` | The room it starts with (a person, a cold window, a radiator), or only the background |
| `thermal sensor ok\|missing` / `thermal drop N` | A sensor that does not answer (START gets ERROR); lose the PDA's next N ACKs (the module gives each frame up after 200 ms) |
| `fprint finger N\|smudge\|none` | Put finger N (any number) on the simulated fingerprint reader, a finger too messy to read, or lift it (`sim/fprint_fake.c`, `docs/fingerprint.md`) |
| `fprint stored SLOT N` / `fprint slot SLOT is N\|empty` | Put finger N's print in the reader's library; fail unless a slot holds finger N (or nothing) |
| `fprint led is MODE [COLOUR]` / `fprint silent on\|off` | Fail unless the reader's ring light is off/on/breathe/flash (in red/blue/purple); make the reader stop answering |
| `fprint same` | After `exp insert fingerprint` (a new, empty reader): it is the one taken out before |
| `web asked TEXT...` | Fail unless the last request to the fake web servers or Gemini capsule (below) holds TEXT (words joined by one space) |
| `web requests N` | Fail unless N requests came since `web reset` |
| `web reset` | Forget the requests seen |
| `web serve HOST PATH FILE [TYPE]` | The fake `www.test`, `plain.test`, `gemini.test` or `gopher.test` (as it is, no header) answers PATH (with a query only if PATH has one) with FILE, found like `copydir`'s folders (the script's folder, then the repository, or absolute). TYPE (one word, e.g. `text/html;charset=iso-8859-1`) or from the extension: `.html`, `.gmi`, `.txt`, `.png`. Lasts until the simulator stops: apps' own test pages |
| `web pretend URL FILE\|- [STATUS] [TYPE]` | Any address answered from FILE (`-`: nothing), found in the script's folder or absolute (`%20` for a space in it, `%25` for a `%`): URL is `http(s)://host[:port]/path[?query]`, a `*` at its end matching whatever follows. The host then goes to the fake instead of the network, with a trusted certificate, and answers only what was pretended (404 otherwise). STATUS (a number, 200 by default) and TYPE (else from the extension: `.json`, `.html`, `.xml`, `.png`, `.jpg`, else text). Each answer is logged (`web: pretend: GET host/path: 200`). Almanac Studio's Pretend Web sends these (`tests/ui/pretend.txt`) |
| `web pretend-clear` | Forget every pretended host and answer |
| `web serve-dir HOST PREFIX DIR` | Every file under DIR (found like `web serve`'s FILE) served at PREFIX/its path: an app store source (`docs/store.md`). 64 files at most in all |
| `dav put PATH FILE` | The fake CalDAV / CardDAV server `dav.test` (`sim/dav_fake.c`: user `sam`, password `secret`; collections `/dav/cal/sam/home/` (events), `/dav/cal/sam/tasks/` (to-dos), `/dav/card/sam/contacts/`) holds FILE at PATH, found like `web serve`'s files |
| `dav delete PATH` | The server's resource at PATH deleted (as another program would) |
| `dav has PATH WORDS...` / `dav missing PATH` | Fail unless the server's resource at PATH holds WORDS (joined by one space) / unless there is none |
| `dav count COLLECTION N` | Fail unless the collection holds N resources |
| `dav password WORD` / `dav reset` | The password the server takes from now on; empty the server (and `secret` again) |
| `web cert HOST` | `www.test`, `self.test`, `gemini.test` or `plain.test` gets a new certificate (a changed certificate for trust on first use) |
| `weather cond NAME` / `weather temp C` | The simulator's forecast servers (`sim/weather_fake.c`, `docs/weather.md`: MET Norway, the NWS, OpenWeatherMap, Pirate Weather, always answered in-process): today's condition (`clear partly cloudy fog drizzle rain heavy showers sleet snow thunder wind`) and high in °C; the next days follow a fixed sequence |
| `weather key owm\|pirate KEY` / `weather down on\|off` / `weather fake on\|off` | The key the fake OpenWeatherMap / Pirate Weather accepts (`simkey` at start); answer 503 to everything; let requests through to the real services (only in a build with real networking) |
| `weather alert on\|off` | A weather alert at the place: a winter storm warning from the fake NWS and Pirate Weather (US places), a yellow snow warning from the fake MetAlerts (Norway); off at start |
| `weather requests HOST N` / `weather asked HOST TEXT...` / `weather reset-counts` | Fail unless N requests reached HOST (`api.met.no`, `api.weather.gov`, `api.openweathermap.org`, `api.pirateweather.net`) / the last request to HOST contains TEXT (request line and headers); start counting again |
| `cell sms FROM TEXT...` | A text arrives at the simulated cellular modem (`sim/cell_fake.c`, `docs/cellular.md`) from a number or a sender's name; long ones come in parts. While the modem is off or not on a network the network keeps it, and delivers it later. `\n` is a line break |
| `cell sent TO TEXT...` / `cell sentcount N` / `cell stored N` | Fail unless the last whole text sent to TO was TEXT (its parts joined), N whole texts were sent, or N texts are on the SIM |
| `cell sim in\|none` / `cell pin CODE\|none` | A SIM card in or out; the SIM's PIN (none: no PIN asked). Set them after `exp insert cellular`, which starts with a SIM and no PIN. Three wrong PINs block the SIM |
| `cell network home\|roaming\|searching\|denied` / `cell signal N` / `cell operator NAME...` | The network the modem is on, the signal (AT+CSQ's 0–31, 99 unknown), the operator's name |
| `cell volte on\|off` | The network's VoLTE (IMS) for the phone: off, the modem says it is not registered (`+CIREGU: 0`) and Calls warns (`tests/ui/flipvolte.txt`) |
| `cell ring NUMBER\|hidden` / `cell ringoff` / `cell answer` / `cell busy` / `cell hangup` | Voice calls on the phone (`docs/phone.md`): somebody calls, gives up; the one called answers, is busy; the other side hangs up |
| `cell call none\|dialing\|alerting\|incoming\|active [NUMBER]` / `cell tones DIGITS` / `cell speaker\|mute on\|off` | Fail unless the modem's call is so, those tones were sent, the speakerphone or mute is so |
| `cell voicemail N` / `cell vmnumber NUMBER` | The network says N voice messages wait; the SIM's voicemail number (set it before the modem starts) |
| `cell fail N` / `cell silent on\|off` / `cell is on\|off` | The network refuses the next N texts; the modem stops answering; fail unless the modem is powered (on) or not |
| `camera reboot` | The module restarts by itself: its session is lost and it sends INFO unasked, as it does on every start. (Its EXP_3V3 going off, when Camera stops, also ends the session: the module is powered only while its app runs.) |
| (none: always on) | Connections to `bbs.test` port 23 reach the simulator's Telnet bulletin board (`sim/telnet_fake.c`: any login and password; `who`, `colors`, `quit`) |
| `irc say\|act NICK TARGET TEXT...` | `irc.test` (`sim/irc_fake.c`; 6667 plain, 6697 with TLS, always on): NICK says TEXT (or does it, as `/me`) in TARGET, a channel or the client's nick. A channel's `#` may be left out, since `#` starts a script's comment; in TEXT, `%23` stands for `#`. alice and bob are in `#almanac`, bob in `#help`; `LIST` also shows `#maps`, `#offtopic` and `#books`; port 6698 has a self-signed certificate; SASL PLAIN and NickServ take the password `secret`. alice answers "hello" in a channel and says back what she is told privately; NickServ's password is `secret`; the nick `taken` is in use |
| `irc join\|part NICK CHANNEL`, `irc quit NICK` | Someone comes, goes or quits |
| `irc ping` | The server pings: the client should PONG (check with `irc asked PONG`) |
| `irc asked TEXT...` | A line the client sent since `irc reset` holds TEXT |
| `irc drop`, `irc mute`, `irc reset` | The server closes the connection; stops answering (the connection left open, until the next one); forget what the client sent |
| `maker volts CH V` | The voltage at the simulated Maker module's input terminal CH (0–3; input 3 has the module's 1:11 divider, so up to ~39 V), read by its ADS1115 (`sim/maker_fake.c`, `docs/maker.md`) |
| `maker pin N 0\|1\|none` | Something outside drives header pin N (0–7) low or high, or lets go (the pull-up reads 1). An input pin that changes pulls the module's interrupt line, as the TCA9534 does |
| `maker pin N is 0\|1\|out0\|out1` | Fail unless header pin N shows that level (`out0`/`out1`: driven by the PDA as an output at that level) |
| `serial send WORDS...` | The device on the Maker module's serial port sends text (words joined by spaces; `\e` escape, `\s` space, `\r`, `\n`, `\t`, `\xHH`), e.g. escape sequences for the Terminal |
| `term has\|lacks WORDS...` | Fails unless the Terminal's screen shows (or does not show) the words, joined by single spaces, on one row |
| `term await WORDS...` | Waits up to 20 s of **real** time until the Terminal shows the words (for real servers, e.g. `tests/ssh/sshd_test.sh`); fails if they never come |
| `env temp\|humidity\|pressure\|co2 VALUE` | What the simulated Environment Sensor measures (°C, %, hPa, ppm; default 21.5, 45, 1013.2, 650) |
| `radio add fm\|am\|sw\|lw KHZ RSSI NAME\|- [TEXT...]` | A station on the simulated Si4735 (`sim/radio_fake.c`; `exp insert radio`, or `--builtin radio`): its strength in dBuV (a station from 20), its RDS name (`-`: none, and no RDS) and radio text. Made-up defaults: FM 88.5 MEADOW, 93.9 HARBOR, 101.1 NIGHTOWL, 104.3 without RDS; AM 810, 1010, 1520; SW 9580, 15200; LW 198 |
| `radio clear` | No stations at all |
| `radio is fm\|am KHZ` / `radio is off` | Fails unless the receiver plays there (or is off) |
| `radio volume N` | Fails unless the receiver's volume (0-63) is N |
| `exp remove` / `exp int` | Take the module out / it pulls EXP_INT |
| `exp state none\|unknown\|ready` / `exp power on\|off` | Fail unless the module is in that state / EXP_3V3 is on or off |
| `card remove` / `card insert` | Pull out or put back the simulated microSD card (folder mode only) |
| `screenshot FILE` | Save the panel as PNG |
| `check NAME` | Compare the panel with `tests/ui/ref/NAME.png`; on mismatch write `NAME.actual.png` and fail. `$THEME` in NAME becomes `mono` or `color` |
| `expect_pixel X Y COLOR` | Assert one panel pixel (`black blue green cyan red magenta yellow white`) |
| `log TEXT...` | Print a message |
| `reboot` | Switch off and on: the app stops (and saves), then the OS starts again at the launcher with the same storage |
| `fw build N [VERSION]` / `fw fail` / `fw is N` | The firmware running (updates over Wi-Fi, `sim/fw_sim.c`: the other slot is `fwslot.bin` in the data folder, and a simulated image starts with the line `ALMANAC-SIM build=N version=TEXT`, `tools/mkfwu.py --sim`); `fail`: the next new version crashes at its first start, so the old one starts again; `is`: fail unless build N runs |
| `powercut` | Pull the battery: the OS restarts at once and the app gets no chance to save |
| `quit` | End the script now |

The exit status is non-zero if any command failed.

A script whose first line is `# themes: both` is run twice by ctest, once in mono and once
with `--color`, so one script covers both themes (name its references `foo_$THEME`).
Regenerate both sets with `--update-refs` with and without `--color`.

## Embedding the simulator (`simlib.h`)

Other programs (Almanac Studio) run the same simulated device inside their own window
through the `pda_simlib` library and [`simlib.h`](simlib.h): `simlib_run()` boots the OS
on a worker thread and hands every frame and log line to the host's callbacks;
`simlib_pen()`, `simlib_key()`, `simlib_set_color()`, `simlib_command()` (any script
command above, one line at a time) and `simlib_quit()` may be called from any thread.
One device per process; `simlib_run()` can be called again to start it again.
`tests/unit/test_simlib.c` shows the whole cycle.

**Debugging Lua apps:** a host that gives `simlib_host_t.paused` gets a debugger
(`debug.c`): `simlib_break("<id>/main.lua", line, true)` sets breakpoints (any time, any
thread); when the app reaches one, `paused()` gets the call stack with each frame's
variables as text, and the device waits until `simlib_debug(SIMLIB_DEBUG_CONTINUE /
STEP_IN / STEP_OVER / STEP_OUT)`. `SIMLIB_DEBUG_PAUSE` stops at the next line the app
runs; `simlib_quit()` lets a paused app go on. It works through the Lua runtime's line
hook (`lua_rt_set_line_hook`), which the device never sets; the watchdog doesn't count the
time an app spends stopped. The hook is on only while a breakpoint, a step or a pause
needs it, so other runs go at full speed.

**What the app costs:** a host that gives `simlib_host_t.work` is told, each time the
device waits again, how long the work took in the device's milliseconds (processor,
display, storage; `docs/speed.md`), what woke it, and the app's memory.

Layout: `hal_sim.c` is the HAL; a *front end* (`sim_front_t` in `sim.h`) shows the panel
and turns host input into events: `front_sdl.c` (the `pda-sim` window) or `simlib.c`.
`boot.c` holds the boot loop both share. Headless runs use no front end.

## How the simulated display works

The framebuffer holds a palette index per pixel (4 bits). On flush, the simulated panel
converts the dirty rows to RGB using the current mode: in mono, every color except white
is shown as black. Screenshots capture the *panel*, not the framebuffer, so a missing
flush shows up in tests the same way it would on the memory-in-pixel LCD.

## Not simulated yet

Mail's real connections need OpenSSL at build time (`find_package(OpenSSL)`); without it only
the fake server answers. A real account works from the interactive simulator once its
simulated Wi-Fi is connected (Settings ▸ Wi-Fi); headless tests always use the fake server.

Battery and charger have no keyboard keys yet; use the script commands `power source` and `power battery`.

## Fake web servers (card apps' network, pda.h revision 29)

Names ending in `.test` (except `bbs.test`, the Telnet BBS, and `irc.test`, the IRC server) always go to `sim/web_fake.c`,
with or without real networking. Wi-Fi must be joined first.

| Host | What |
|---|---|
| `www.test` | http (80) and https (443, a trusted certificate). `/hello`, `/json`, `/long` (5000 bytes), `/chunked`, `/gzip` (gzipped when asked for), `/echo` (any method: method, length, Content-Type, X-Key and body sent back), `/redirect` (302 to `/hello`), `/away` (301 to `http://plain.test/page`), `/loop` (redirects to itself), `/cookie/set` (a session cookie and a lasting one), `/cookie/show` (the Cookie header received); others 404 |
| `plain.test` | http only: `/page` |
| `self.test` | https with a self-signed certificate: refused unless trusted on first use |
| `gemini.test` | a Gemini capsule (1965, self-signed): `/` (a page with a link), `/next`, `/search` (`10 Search for`; with a query, a page repeating it); others `51` |
| `gopher.test` | a Gopher hole (70, no TLS): `""` or `/` (a menu with info lines, a text file, a submenu, a search, an `h` link to `https://www.test/hello` and a binary item), `/about.txt`, `/more`, `/search` (with a TAB and words: a menu of results); others an error item |
| other `.test` names | not found (`dns`) |
