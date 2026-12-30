# PDA SDK

Third-party apps for the Almanac are written in **Lua 5.4** and run in a sandbox on the
device. Native apps (C, later Rust or WebAssembly) will use the same API through the C
header [`include/pda.h`](include/pda.h). The Lua `pda` module below is a thin layer over
that header, so the two stay in step. This file is the reference; the guide, with a
tutorial and screenshots, is the book in [`docs/`](docs/) (build it with `tools/docs.sh`).

- API version: **1**, frozen (`pda.API_VERSION`, `PDA_API_VERSION`). An app declares the version it
  needs in its manifest; the device refuses apps that need a newer one.
- Examples: [`examples/hello.pda`](examples/hello.pda) (a tour of the API),
  [`examples/tiles.pda`](examples/tiles.pda) (a sliding-tile puzzle: drawing, keys, saving
  a game in files), [`examples/units.pda`](examples/units.pda) (a unit converter: popups,
  a text field, a keypad of buttons), [`examples/tally.pda`](examples/tally.pda) (the
  tutorial's counter), [`examples/controls.pda`](examples/controls.pda) (every control)
  and
  [`examples/crash.pda`](examples/crash.pda) (misbehaves on purpose; used by the tests).

## Packages

An app is a folder named `<id>.pda`:

```
hello.pda/
  main.lua        the app (required, unless the app is native)
  manifest.json   name, version, API (required)
  icon.pbm        launcher icon (optional)
  lang/de.txt ... the app's text in each of its languages (optional, revision 33)
  ui.lua ...      modules for require(), other read-only files
```

- `id`: 1–24 characters of `a-z`, `0-9`, `-`, `_`. It names the app's data folder too.
- A **native app** (C or Rust; `include/pda_native.h`, the guide's "Native apps" chapter)
  has `"native": "app.bin"` in its manifest (a file name of 5–15 characters ending in
  `.bin`) instead of `main.lua`: `app.bin` runs on the device, `app.so` (the same name
  with `.so`) in the simulator. It may hold code for other processors beside it
  (`app.riscv32.bin`); each device runs its own.
- `manifest.json`:
  ```json
  {"name": "Hello", "version": "1.0", "api": 1, "author": "You"}
  ```
  `name` is shown under the icon (keep it short); `api` is required. Add
  `"categories": ["Games"]` to say where the launcher should file the app: up to 4
  names, best first, each up to 20 characters. Use the standard names where one fits
  (`Organizer`, `Utilities`, `Communication`, `Reading`, `Creative`, `Games`, `System`;
  `PDA_CAT_*` in `pda.h`, revision 2) so apps line up; your own name is fine where none
  does. The launcher puts the app under the first of them the user has; if they have
  none, it makes the first one they have not deleted. The user can still move the app
  (App ▸ Category…, where "App's own" puts it back). Without the key the app is Unfiled.
  Add
  `"screen": "any"` if the app lays itself out from `pda.screen()`: it then gets the
  whole app area of the device it runs on (at least 240×240, larger on some devices).
  Without it the app gets exactly 240×240.
  Add `"qr": ["recipe"]` (revision 5) to be opened by scanned codes: the camera's Scan
  offers "Open in <your app>?" for an `ALMANAC:` code with `OPEN=<your id>` and one of
  these `KIND`s (up to 4, each up to 31 characters; `"*"` takes any kind). The format is
  in `docs/qr.md`; read the code with `pda.qr_body()` / `pda.qr_field()` below.
  Add `"settings": [...]` (revision 19) for a page in Settings ▸ App Settings, drawn by the
  system without starting the app (example `examples/greeter.pda`). Up to 10 items,
  each an object with `"type"`:
  `"heading"` (`label`), `"switch"` (`key`, `label`, `default` true/false), `"choice"`
  (`key`, `label`, `items`: 2–8 names up to 19 characters, `default`: index from 0),
  `"number"` (`key`, `label`, `min`, `max`, `default`, whole numbers), `"text"` (`key`,
  `label`, `max` characters up to 47, `default`). Keys: up to 23 letters, digits, `_`,
  `.` or `-`, each once; labels up to 31 characters. A page with a mistake is not shown
  at all. The whole manifest must stay under 4 KB. Read the values with `pda.setting()`;
  they are kept in your folder as `settings.json`.
  Add `"net": true` (revision 29) if the app uses the network (`pda.fetch`,
  `pda.connect`): without it those calls answer `"denied"`. With it, the user is asked
  the first time ("Let ... use the network?"), and can change the answer later in the
  launcher (hold the icon ▸ Info). Likewise `"records": true` (revision 31) for apps that
  read and change Date Book, Address, To Do and (revision 63) Expenses records (`pda.records` ...): the user is
  asked once, and every record call answers `"not allowed"` without it. And
  `"tracks": true` (revision 32) for apps that read the GPS app's tracks
  (`pda.documents("track")` ...): they show where the user has been, so the user is asked
  once too. And `"mic": true` (revision 39) for apps that listen (`pda.mic_open`), asked
  once as well, and `"background": true` (revision 44) for apps that run while the device is
  off (`pda.background`).
  Add `"bluetooth": true` (revision 50) if the app talks to Bluetooth LE devices; the user is
  asked the first time.
  Add `"sync": ["*.md", "notes/*.txt"]` to have Almanac Desktop sync those of the app's own files
  with the PC (both copies kept on a conflict; the device ignores the key).
  Add `"opens": ["postcard:", ".card"]` (revision 45, up to 8) for the links (a scheme and its
  colon) and files (an extension and its dot) the app opens: `pda.open` and Files offer it for
  them. And `"receives": ["text"]` puts it in Send To (`pda.share`, Memo Pad's Record menu).
  Add `"sounds": {"ping": "T240 O7 E16 B8", "bell": {"file": "sounds/bell.wav", "tune": "O6 C8 G4",
  "title": "Bell"}}` (revision 71) for the app's own notification sounds: a tune (the notation of
  `pda.tune_play`, 64 notes at most), or a WAV file in the package with the tune that stands in for it
  on a buzzer; and `"notify_sound": "ping"` for the one its notifications play. The user may choose
  another for the app in Settings ▸ Notifications ▸ Sounds... and put yours back. `docs/alert-sounds.md`.
  Add `"find": ["log.txt", "*.md"]` (revision 41) and the Find button looks in those of the
  app's own text files (up to four names, `*` for any characters) without starting it: each
  line with the text is a match, a Markdown file (`.md`) is found once, under its date
  (`2026-12-14.md`), its `# heading` or its name. Tapped, the app starts and
  `pda.find_target()` says what to show. Example: `sdk/examples/logbook.pda`.
  Add `"uses": {"location": "needed", "camera": "optional"}` (revision 37) to say which of
  the device's features the app needs, or only makes use of (names: `pda.feature` below).
  When one it needs is not there, the system says so as the app opens ("This app needs:
  GPS. Plug in a GPS module."); the app runs all the same. The launcher's Info lists them.
  Names a system doesn't know are ignored.
  Add `"languages": ["en", "de"]` (revision 33) to list the languages your app's text
  comes in, as BCP 47 tags (`"de"`, `"de-CH"`, `"pt-BR"`, `"es-419"`), **your default
  first**; without the key the app counts as English only. `"names": {"de": "Bibel"}`
  gives the app's name in other languages: the launcher shows the one for the user's
  language. The text itself goes in `lang/<tag>.txt` (below, `pda.tr`). Example:
  `examples/fruit.pda`; the guide's "Languages" chapter.
- `icon.pbm`: 1-bit [PBM](https://netpbm.sourceforge.net/doc/pbm.html), plain (`P1`) or
  raw (`P4`), up to 32×32 (24×24 to 32×32 looks right). 1 = ink. Without one the
  launcher shows a generic icon. The file must be under 1200 bytes: in a plain 32×32 file,
  write each row's digits without spaces (PBM allows it), as `tiles.pda/icon.pbm` does.
- Folders inside a package may go 3 levels deep.

**Installing:** copy the folder into `PDA/apps/` on the microSD card, over USB sync (the
device shows the card as a drive) or with a card reader. It appears in the launcher
after the sync or when the card goes back in. Replacing the folder updates the app and
keeps its data, which lives in `PDA/appdata/<id>/`. **App ▸ Delete App…** in the
launcher's menu removes the app and its data. Apps whose `api` is newer than the system
are not listed. In the simulator, `copydir sdk/examples/hello.pda /sd/PDA/apps/hello.pda`
in a script (followed by `usb connect` / `usb eject`), or copying into
`sim-data/sd/PDA/apps/`, installs it; `--app <id>` starts one directly.

<!-- ANCHOR: reference -->
## The app table

`main.lua` returns a table of functions. All are optional.

| Function | Called when |
|---|---|
| `start()` | The app opens. Create controls and menus here. |
| `draw()` | The screen needs repainting (after `start`, after a dialog the OS could not restore). Controls are drawn first; draw everything else here. |
| `stop()` | The app closes (another app, the Home button, power off). Save here. |
| `pen_down(x, y, [id])`, `pen_move(x, y, [id])`, `pen_up(x, y, [id])` | The pen touches the app area outside any control, or inside a gadget (then `id` is the gadget's). |
| `key(name)`, `key_up(name)` | A hardware button: `"up"`, `"down"`, `"left"`, `"right"`, `"menu"`, `"find"`. App and power buttons belong to the OS. The menu button opens your menus if you have any. |
| `char(c)` | A written or typed character (a one-character UTF-8 string; `"\b"` backspace, `"\n"` return) that no text field took. |
| `control(id, value, [col])` | A control was used: buttons and repeat buttons give `true` (a repeat button again and again while held), check boxes and push buttons their new state, lists, popups and tabs the chosen row or tab (1-based), fields their text after a change, sliders, steppers and scroll bars their new value, date selectors `{year=, month=, day=}`, time selectors minutes after midnight (nil = no time), tables the row and the column (1-based); grids the row, the column and whether the user changed that cell's text (`false`: the current cell moved), revision 55; timelines the item (nil: an empty time), a minute and what happened, `"tap"`, `"choose"`, `"move"` or `"resize"`, revision 56; token fields the token (from 1), `"add"`, `"remove"` or `"choose"`, and its text (nil for `"remove"`), revision 57; steps the step shown (from 1) and `"next"`, `"back"` or `"done"`, revision 58; sections true when opened, false when closed, revision 59; tiles the tile (from 1) and `"tap"` or `"hold"`, revision 67. |
| `menu(id)` | A menu command was chosen. |
| `row_moved(id, from, to)` | Revision 16: a `"reorder"` list's row was dragged from row `from` to row `to` (from 1). Move the item in your table and give the list its items again. |
| `row_menu(id, row, item, [col])` | Revision 15: an item of a list's or table's row menu was chosen (all from 1; `col` for tables). The menu opens when the pen is held still on a row for half a second; give it with the control's `row_menu` field or `pda.row_menu(id, items)`. |
| `timer()` | The timer set with `pda.timer(ms)` ran out. |
| `fetched(id, answer)` | Revision 29: the request `pda.fetch` returned `id` for has finished. `answer` is `{status, body, type, url, headers, error}`: the HTTP status (0 if it failed), the body as a string (unpacked if it came gzipped), the Content-Type, the address it came from after redirects, the headers (names in lower case, repeated ones joined with `", "`), and on failure `error`: `"offline"`, `"dns"`, `"connect"`, `"timeout"`, `"tls"`, `"cert"`, `"cert_name"`, `"cert_date"`, `"closed"`, `"protocol"`, `"too_big"`, `"redirects"` or `"nomem"`. |
| `net(id, what, error)` | Revision 29: news of a connection from `pda.connect`: `what` is `"open"` (connected, or failed if `error` is set), `"data"` (bytes arrived: take them with `pda.receive`; the next `"data"` comes only after a receive found nothing more), `"sent"` (room to send again after a short `pda.send`) or `"closed"`. `error` as for `fetched`, plus `"cert_changed"`. |
| `module(what)` | Revision 7: news from the expansion module: `"ready"` (identified and powered), `"removed"`, `"int"` (it pulled its interrupt line), `"data"` (bytes arrived on its UART: read them all with `pda.uart_read()`, the next `"data"` comes only after). |
| `feature(name, where)` | Revision 37: one of the device's features changed: `name` as in `pda.feature()`, `where` `"built-in"`, `"module"` or nil (a module was plugged in or taken out, or the user chose the other part in Settings). |
| `reminder(slot)` | Revision 44: reminder `slot` (`pda.remind`) rang, while the app was open or before this start. |
| `ble(what, ...)` | Revision 50: news from Bluetooth LE devices: `("scanned", n)` (or `nil, why`), `("connected")` (or `why`), `("read", bytes, characteristic)` (or `nil, why`), `("written")` / `("subscribed")` (or `why`), `("value", bytes, characteristic)` for each notification, `("gone")`. |
| `media(what, value)` | Revision 53, only for the app that started the music player: `"state"` and `"playing"`, `"paused"` or `"stopped"`; `"track"` and the song's place in the list (from 1); `"ended"` (the list played to its end); `"error"` and the song that can't be played (skipped). |
| `radio(changed)` | Revision 69, for an app that has used a `pda.radio_*` call: what changed, as a table with any of `state`, `tuned`, `signal`, `name`, `text` (the RDS name and text) and `error` (the receiver went away) set to `true`. Read `pda.radio_status()` for the rest. |
| `toast(id, used)` | Revision 54: the short message `pda.toast` returned `id` for is gone; `used` is true if its action was tapped. |
| `frame(dt, n)` | Revision 66: the next frame of a game, while `pda.frames(fps)` runs: `dt` is the ms since the last one (more when the app was late, at most 250), `n` counts frames from 1. Move things by `dt` and draw. |
| `spot(place, cell)` | Revision 65: on a device worked with keys, the arrows moved the frame to `place` of `pda.key_spots`' list (from 1) and its `cell` (from 1), or to a control (`place` nil). |
| `played(why)` | Revision 49: the sound from `pda.play` ended (`why` nil), or stopped (`"no speaker"`: the module was taken out; `"speaker error"`). |
| `mic(waiting, why)` | Revision 39: sound from the microphone (`pda.mic_open`), about 16 times a second: how many samples wait. nil and why when it stopped (the module was taken out). |

The app area is **240×240** pixels, (0, 0) top left; the title tab takes the top 17
rows if you set a title. All drawing is clipped to the app area.

## The `pda` module

Colors are optional arguments everywhere. Use the **theme roles** so the app looks right
in both mono and color mode; the panel colors are also available, and become black or
white in mono mode.

- Roles: `pda.BG`, `TEXT`, `FRAME`, `ACCENT`, `SELECT_BG`, `SELECT_TEXT`, `FIELD_LINE`,
  `INK`, `TITLE_BG`, `TITLE_TEXT`.
- Panel colors: `pda.BLACK`, `BLUE`, `GREEN`, `CYAN`, `RED`, `MAGENTA`, `YELLOW`, `WHITE`.
- Fonts (strings): `"std"` (default), `"bold"`, `"large"`, `"small"`.
- `pda.SCREEN_W`, `pda.SCREEN_H` (240), `pda.API_VERSION`, `pda.API_REVISION`.
- `pda.screen()` (revision 1) → `{width=, height=, pitch_um=, color=}`: the app's area
  in pixels, the size of one pixel in micrometres (147 on a 2.7" panel, 284 on the 4.4"
  one: size touch targets in millimetres, not pixels), and whether the panel can show
  color at all (`pda.color_mode()` says whether the user chose it). Devices differ, so
  don't assume a screen size: check `pda.API_REVISION >= 1` before calling it.

### Drawing

| Call | |
|---|---|
| `pda.clear([color])` | Fill the app area (default `BG`). |
| `pda.pixel(x, y, [color])` | |
| `pda.line(x0, y0, x1, y1, [color])` | |
| `pda.rect(x, y, w, h, [color])` / `pda.fill_rect(...)` | Outline (default `FRAME`) / filled (default `TEXT`). |
| `pda.round_rect(x, y, w, h, [radius], [color])` / `pda.fill_round_rect(...)` | Radius 0–8, default 4. |
| `pda.circle(cx, cy, r, [color])` | Filled circle. |
| `pda.bitmap(x, y, w, h, bits, [color])` | `bits` is a string of rows, `(w + 7) // 8` bytes each, most significant bit first; 1 = draw. |
| `pda.gray(x, y, w, h, bytes)` | Revision 47: draws `w` x `h` shades of grey (a string of rows of `w` bytes, 0 black to 255 white), dithered black on white as picture controls show them. |
| `pda.decode_picture(name, box_w, box_h)` | Revision 47: a PNG or JPEG (named as for picture controls: in the app's folder, `"pkg:path"`, or the file it was opened with) as shades of grey shrunk to fit `box_w` x `box_h` (1–1000 each, never enlarged): `w, h, bytes`, or nil and why. Example: `sdk/examples/darkroom.pda`. |
| `pda.text(x, y, s, [font], [color])` → end x | `y` is the top of the line. |
| `pda.text_width(s, [font])`, `pda.font_height([font])` | |
| `pda.setting(key)` | Revision 19: a value from your settings page (the manifest's `"settings"`): a boolean for a switch, a number, a string for text, and for a choice its number from 1 **and** its name (two results). `nil` for a key the page doesn't have. Values never set read as the defaults. |
| `pda.set_setting(key, value)` → ok | Revision 19: sets and saves one; a choice takes its number from 1 or its name. `false` if the page doesn't allow the value. |
| `pda.settings_page()` → changed | Revision 19: opens your settings page from inside the app (the same page as Settings ▸ App Settings), so you can keep a copy in a menu. `true` if the user changed something: show the new values. |
| `pda.agenda([days], [from])` | Revision 20: Date Book's events on `days` days (1 to 31, default 1) from the day of `from` (default `pda.now()`), each `{start = t, minutes = n, all_day = b, alarm = b, title = s}` (`minutes` is nil for an all-day event); untimed first each day, then by time. A repeating event comes once a day it happens. Read-only, private events left out unless Security shows them; empty without a card. |
| `pda.todos([by], [undated])` | Revision 20: unfinished to-dos due by the day of `by` (default `pda.now()`; late ones too) and, unless `undated` is false, those with no date: `{text = s, priority = n, due = t}` (`due` nil for none), by due date then priority. The text is the first line. |
| `pda.unread()` | Revision 20: `{mail = n, texts = n, mesh = n, notifications = n}`: unread mail in the inboxes, unread texts, mesh messages since Mesh was opened, entries in the notification list. |
| `pda.forecast()` | Revision 20: Weather's last forecast, as fetched (nothing is fetched), or nil: `{fetched = t, place = s, text = s, temp = °C, humidity = %, cond = s, night = b, fahrenheit = b, alerts = n, alert = s, severity = n, days = {{date = t, hi = °C, lo = °C, pop = %, cond = s}, ...}}`. Temperatures are degrees C with one decimal (convert when `fahrenheit` is true); `cond` is `"clear"`, `"partly"`, `"cloudy"`, `"fog"`, `"drizzle"`, `"rain"`, `"heavy_rain"`, `"showers"`, `"sleet"`, `"snow"`, `"thunder"`, `"wind"` or `"unknown"`; a value the service didn't give is nil. `alert` is the most severe alert in force (`severity` 1 minor to 4 extreme). |
| `pda.power_history([max])` | Revision 20: the newest `max` (default 200, up to 1024) power events, oldest first: `{time = t, kind = s, percent = n, mv = n}`; `kind` is `"start"` (a cold start), `"on"`, `"alarm"` (woken by one), `"background"` (woken for mail or weather), `"off"`, `"plug"`, `"unplug"` or `"sample"` (a reading every 30 minutes while on); `percent`/`mv` nil when unknown. Works without a card. |
| `pda.power_source()` | Revision 20: `{usb = b, pad = b, charging = b, full = b, fault = b}`, all false on battery. |
| `pda.home()` | Revision 20: the home city (Settings ▸ Date & Time) as `{lat = deg, lon = deg, city = s, zone = s}`, or nil when it has no position (UTC). |
| `pda.pbkdf2(password, salt, iterations, [bytes])` | Revision 21: a key (32 bytes unless asked) from a password, PBKDF2-HMAC-SHA-256, 1 to 2,000,000 iterations. Runs on the CPU and blocks: measure on the device; its time does not count against the watchdog. |
| `pda.encrypt(key, text, [aad])` | Revision 21: AES-256-GCM with a 32-byte key and a new random IV each time; returns IV (12 bytes) .. ciphertext .. tag (16). `aad`, if given, is checked but not hidden (a version or record name). |
| `pda.decrypt(key, box, [aad])` | Revision 21: the text, or nil and `"changed or wrong key"` (or `"too short"`). |
| `pda.random_bytes(n)` | Revision 21: n random bytes (1 to 4096) for salts and keys. |
| `pda.app_key()` | Revision 64: a 32-byte key that is this app's own on this device, the same each time, for `pda.encrypt`: what it seals can't be read off the card or on another device. Nothing to type; made from a secret in the internal memory, never on the card or in backups. Keep only what can be had again (a sign-in), and add a password for what must stay shut to somebody holding the device. Or nil and why. |
| `pda.sha256(s)`, `pda.hmac(key, s)` | Revision 21: 32-byte SHA-256 and HMAC-SHA-256. |
| `pda.hex(s)`, `pda.unhex(h)` | Revision 21: bytes to lowercase hex and back (nil if `h` is not hex), to keep keys and boxes in text files. |
| `pda.notify(title, [text], [sound])` | Revision 18: adds a notification to the system's list (the bell on the silkscreen) under your app's name. Tapping it opens your app; opening your app clears its notifications. Title up to 39 bytes (not empty), text up to 99, one line. Revision 71: it plays the app's notification sound too, or `sound`: a name from the manifest's `"sounds"`, a built-in one (`"chime"`, `"ping"`, `"chirp"`, `"drop"`, `"knock"`, `"trill"`, ...) or `"none"`; the user's choice for the app wins, except over `"none"`. |
| `pda.body_font()` | Revision 17: `"large"` when the user turned on Large text in Settings, else `"std"`. Multi-line fields and text lists without a `font` follow it by themselves; use it for text you draw (table cells). A change calls `draw()`. |
| `pda.title(s)` | The title tab. |
| `pda.color_mode()` → boolean | True in color mode. |

### Controls

Controls are made from a table of fields; `id` (1–65535, unique) is required. Sizes
default to fit the text. At most 256 controls at once (32 before revision 12).

```lua
pda.button  {id = 1, x = 8, y = 30, text = "OK"}
pda.label   {id = 2, x = 8, y = 50, text = "Name:", font = "bold", align = "left"}
pda.checkbox{id = 3, x = 8, y = 70, text = "Remind me", on = true}
pda.push    {id = 4, x = 8, y = 90, w = 30, text = "Day", group = 1, on = true}
pda.field   {id = 5, x = 60, y = 50, w = 170, text = "", max = 100,
             multiline = false, readonly = false}
pda.list    {id = 6, x = 8, y = 110, w = 100, h = 60, items = {"a", "b"}, sel = 1}
pda.popup   {id = 7, x = 120, y = 110, w = 80, items = {"Low", "High"}, sel = 1}
```

Other fields: `w`, `h`, `frame = false` (button without its frame), `align = "center"`
or `"right"` (labels).

| Call | |
|---|---|
| `pda.get(id)` | Check box / push button: boolean. List / popup: row (1-based) or nil. Field: text. |
| `pda.set(id, v)` | The same kinds of value; text for labels and buttons. Redraws the control. |
| `pda.items(id, list)` | New rows for a list or popup. |
| `pda.row_menu(id, items)` | Revision 15: the menu a list's or table's rows open when the pen is held on one (`nil` takes it away); choices come to `row_menu(id, row, item)`. |
| `pda.show(id, [visible])`, `pda.focus(id)` | Show or hide; put the cursor in a field, or (revision 28) the keyboard focus on any control Tab reaches. |
| `pda.get_focus()` | Revision 28: the control with the keyboard focus, or nil. Tab / Shift+Tab move it, Enter or Space works it, arrows choose in lists, sliders, steppers, tabs, months. |
| `pda.remove(id)`, `pda.clear_controls()` | `clear_controls` removes every control and the title; the menus stay (since 2026-12-09: before, they went too, so set them again after it for older systems). |
| `pda.draw_controls()` | Repaint every control. |

The first editable field gets the cursor; written and typed characters go to the field
with the cursor.

#### More controls (revision 3)

Check `pda.API_REVISION >= 3` before using these. `sdk/examples/controls.pda` uses every
one of them.

```lua
pda.repeatbutton{id = 10, x = 8, y = 30, w = 30, text = "+"}   -- repeats while held
pda.datepicker  {id = 11, x = 60, y = 30, w = 90, year = 2026, month = 11, day = 26}
pda.timepicker  {id = 12, x = 60, y = 50, w = 90, minutes = 870, none = true}
pda.stepper     {id = 13, x = 60, y = 70, w = 50, min = 1, max = 12, value = 4, step = 1}
pda.slider      {id = 14, x = 8, y = 90, w = 170, min = 0, max = 100, step = 5, value = 40}
pda.progress    {id = 15, x = 8, y = 110, w = 220, h = 12, min = 0, max = 100, value = 40}
pda.image       {id = 16, x = 200, y = 30, w = 24, h = 24, width = 16, height = 16, bits = s}
pda.tabs        {id = 17, x = 4, y = 18, w = 232, items = {"One", "Two"}, sel = 1}
pda.table       {id = 18, x = 4, y = 40, w = 150, h = 105, rows = 20, cols = 2, row_h = 15,
                 widths = {80, 0}, cell = function(row, col, x, y, w, h, selected) ... end}
pda.scrollbar   {id = 19, x = 156, y = 40, h = 105, min = 0, max = 13, page = 6}
pda.gadget      {id = 20, x = 170, y = 40, w = 62, h = 62, draw = function(id, x, y, w, h) ... end}
```

- **Date and time selectors** show their value in a dotted frame; a tap opens the
  system's date or time picker, and `control` follows if the user chose. A date selector
  starts at today; `none = true` lets a time selector offer No Time.
- **Stepper**: the number with up and down arrows (held down, they repeat). **Slider**:
  drag or tap. Both snap to `step`. **Progress**: a bar for levels and progress; display
  only, like **image** (`bits` as for `pda.bitmap`, centred in the control).
- **Tabs**: give any control `tabs = <tabs id>, tab = <n>` (or call `pda.ontab`) and it
  shows only while tab *n* is chosen; the system swaps them when the user taps a tab.
- **Table**: your `cell` function draws each visible cell (over the selection colour
  when `selected`: draw text in `pda.SELECT_TEXT` then). Widths of 0 share what is left.
  A tap gives `control(id, row, col)`.
- **Scroll bar**: `pda.link(table_or_field, scrollbar)` keeps it in step with a table or
  field; on its own it reports its value. `page` is how far a tap in its track moves.
- **Gadget**: an area you draw (`draw` runs whenever the system repaints it, or after
  `pda.set(id)`) and whose pen events come to `pen_down` etc. with its id.

| Call | |
|---|---|
| `pda.get(id)` / `pda.set(id, v)` | Value as `control` gives it; `pda.set(id)` with no value just redraws a gadget or image. Setting a tab row's tab swaps its controls. |
| `pda.range(id, min, max, [step])` | New range for a slider, progress bar or stepper (`step` = page for a scroll bar). |
| `pda.rows(id, n)` | The table's row count changed. |
| `pda.link(id, scroll_id)` | Ties a scroll bar to a table or field. |
| `pda.ontab(id, tabs_id, n)` | Puts a control on tab `n`; `pda.ontab(id)` takes it off. |
| `pda.items(id, list)` | Also renames a tab row's tabs. |

#### Styles (revision 8)

Check `pda.API_REVISION >= 8`. Many controls come in more than one look: give `style`
when making one, or change it later with `pda.style(id, style)` (`"classic"` or 0 is
the original look). A style costs nothing extra on the device; `sdk/examples/styles.pda`
shows them all.

| Control | `style` | |
|---|---|---|
| button | `"default"` | A thick frame; Return (the writing area's return stroke or a keyboard) presses it, unless a multi-line field has the cursor. Use it for the form's main button. |
| | `"square"`, `"small"` | Square corners; the small font and tighter corners. |
| | `"icon"` | A picture (`bits`, `width`, `height` as for `pda.image`), with the text under it if there is room, else beside it. |
| push | `"segment"` | A joined bar: place a group's buttons edge to edge, overlapping by 1 pixel (`x = 8, 63, 118` for `w = 56`); the ends are rounded. |
| checkbox | `"radio"` | Round; with `group = n`, turning one on turns the others off, and a tap never turns one off. |
| | `"switch"` | An on/off slide switch (10 pixels wider than a box). |
| repeatbutton | `"up"`, `"down"`, `"left"`, `"right"` | A bare arrow, no frame or text: nudge and scroll buttons. |
| field | `"boxed"` | A frame instead of dotted lines. |
| list | `"checks"` | A check box on each row: a tap toggles it and gives `control(id, row)`; read and set with `pda.checked(id, row, [on])`. No row is highlighted. New items clear the marks. |
| | `"columns"` | Items `"left\tright"`: the part after the tab is right-aligned. |
| label | `"wrap"` | Word-wrapped over the label's height (give `h`); a line that does not fit whole is left out. |
| | `"heading"` | Bold (unless `font` is set), with a rule under it. |
| | `"reversed"` | Light text on a dark bar (a status line, a section bar). |
| slider | `"vertical"` | Up and down, the minimum at the bottom (give a tall `h`). |
| | `"ticks"` | A mark at each step (up to 20 steps), else at each tenth. |
| | `"value"` | The value beside it (below a vertical one). |
| progress | `"segment"` | Blocks, like a battery gauge. |
| | `"chomp"` | `[-----C o  o  o]`: a mouth goes left to right as the bar fills, eating dots and leaving dashes, its mouth opening and closing (`C`, `c`) as it moves. Like pacman's *ILoveCandy* bar. Its height defaults to the font's line plus 3 (19 pixels). |

Label, list and slider styles combine: `style = "wrap reversed"`, `"vertical ticks value"`,
`"checks columns"`. Fields also take `password = true` (one line, shown as `*`s) and
`number = true` (digits, a leading `-` and one `.`; a `,` types a `.`).

A form holds at most 256 controls at once (revision 12; 32 before), counting every tab's
and every pane's. An app that needs more, or that must run on revision 11 or earlier,
can make each tab's controls when the tab is chosen (`control(tabs_id, n)`) and remove
the last tab's; the Styles example does this.

#### Charts, calendars, keypads and icons (revision 9)

Check `pda.API_REVISION >= 9`. `sdk/examples/widgets.pda` uses all of them.

```lua
pda.chart {id = 1, x = 8, y = 40, w = 108, h = 70, values = {12, 14, 13, 17}, style = "bar"}
pda.month {id = 2, x = 8, y = 40, w = 224, h = 150, year = 2026, month = 12, day = 8}
pda.keypad{id = 3, x = 8, y = 70, w = 150, h = 140, style = "phone"}
pda.icon  {id = 4, x = 16, y = 58, icon = "mail"}
```

- **Chart**: whole numbers (at most 1024, -32768..32767) as `"line"` (the default),
  `"bar"`, `"dots"` or `"spark"` (a thin line with no axes, for a small chart beside
  text). The scale runs from `min` to `max`; leave them out (or equal) and it fits the
  numbers (bars always include 0). `pda.set(id, values)` gives new numbers. Display only.
- **Month**: a month of days. A tap on a day chooses it: `control(id, {year, month,
  day})`. The arrows change the month: the same table with `moved = true`; that month has
  no marks until you set them. `pda.checked(id, day, true)` marks a day (bold, with a bar
  under it); `pda.get(id)` / `pda.set(id, {year =, month =, day =})` read and set it.
  Today has a frame. Give it about 224 x 150: six rows of days always fit.
- **Keypad**: keys that type into the field with the cursor, or come to `char` when no
  field has it (`"\b"` for the delete key). Styles `"digits"` (7 8 9 / 4 5 6 / 1 2 3 /
  . 0 delete), `"phone"` (1 2 3 ... * 0 #) and `"hex"` (0-9 A-F and delete, six across).
- **Icon**: a system icon by name or number: `alarm battery lock star mail warning
  signal wifi info check cross heart home search gear calendar clock note person trash
  plus minus folder flag` (`PDA_ICON_*` in C). 16 x 16, or twice or three times that
  when the control is that big. `pda.set(id, "star")` changes it. Display only.

Revision 9 styles:

| Control | `style` | |
|---|---|---|
| label | `"badge"` | The text in a dark rounded box (a count on an icon); no text: a dot. |
| | `"divider"`, `"dotted"` | A line across, solid or dotted, the text (if any) in a gap in it. |
| | `"group"` | A frame round the label's rectangle with the text as its caption; put the controls it groups inside it, after it. |
| | `"digits"` | Seven-segment digits as tall as the label (`0-9 - : .` and space): clocks, timers, counters. |
| field | `"search"` | A magnifier and a rounded frame; once typed in, a clear button (a tap empties the field and gives `control`). |
| list | `"details"` | Items `"label\tvalue"`: the labels bold and right-aligned in a column, the values after them. No row is highlighted. |

A label takes one shape (badge, divider, dotted, group or digits); `align` still applies.
`"details"` combines with `"checks"`.

#### Ink pads, toolbars, swatches and more styles (revision 10)

Check `pda.API_REVISION >= 10`. `sdk/examples/toolkit.pda` uses all of them.

```lua
pda.sketch {id = 1, x = 8, y = 90, w = 224, h = 80, style = "sign"}
pda.toolbar{id = 2, x = 8, y = 176, w = 224, h = 24, items = {"plus", "minus", "trash"}}
pda.swatch {id = 3, x = 8, y = 142, w = 224, h = 26, value = pda.RED}
```

- **Sketch**: an ink pad. The pen draws in it; `control(id, 1)` after each stroke.
  `pda.bits(id)` gives the ink as a string (rows of `(w + 7) // 8` bytes, 1 = ink) and its
  width and height (the inside of the frame); `pda.set(id, bits)` puts it back,
  `pda.set(id, nil)` clears it. `"sign"` adds a signature line.
  `pda.save_png(name, w, h, bits)` writes any 1-bit picture as a black-and-white PNG in
  the app's folder.
- **Toolbar**: a row of icon buttons, one per item (a system icon name; other text is
  written small). A tap gives `control(id, n)` (from 1); nothing stays chosen.
- **Swatch**: eight colours to choose from, `pda.BLACK` .. `pda.WHITE` (0-7). In mono the
  same eight are patterns, so the value can be used as either. `control(id, colour)`.

Revision 10 styles:

| Control | `style` | |
|---|---|---|
| button | `"hold"` | Fires only when held down for a second; it fills as it is held. For erasing and other actions that should not happen by accident. |
| progress | `"gauge"` | A dial with a needle and the value under it. Give it room: about 110 x 72. |
| | `"dots"` | Page dots: one per value from `min` to `max` (up to 24), the value's filled. |
| slider | `"stars"` | A star rating: `max - min` stars (up to 10). A tap on a star sets the value. |
| list | `"grid"` | Items `"icon\tLabel"` as a grid of system icons with labels under them. |
| | `"outline"` | Two leading spaces per level. A parent's arrow folds and opens it; `pda.checked(id, row, true)` folds row `row`. Not with `"checks"`. |
| field | `"combo"` | An arrow at the end offers the field's `items` (or `pda.items(id, list)`); choosing one puts it in the field and gives `control`. The field still takes typing. |

#### Scroll panes (revision 11)

Check `pda.API_REVISION >= 11`. A pane is an area whose content can be taller than it,
for a long settings page: the controls in it scroll, everything else stays put.
`sdk/examples/longpage.pda` is one.

```lua
pda.pane{id = 1, x = 0, y = 18, w = 240, h = 176}            -- style = "frame" for a frame
pda.checkbox{id = 2, pane = 1, x = 8, y = 300, text = "Far down"}
```

- **`pane = ID`** in any control's spec puts it in that pane; its `x` and `y` are then
  in the pane's content (0, 0 = its top left) and `y` may go past the pane's height. The
  content is as tall as the controls in it (hidden ones do not count).
- The pane has a scroll bar on its right (9 pixels wide; leave room for it). The user
  scrolls with the bar, by dragging the content, or with Up and Down (a page).
- `pda.get(pane)` is how far it is scrolled, in pixels; `pda.set(pane, y)` scrolls it
  (`0` is the top). A focused field in it is scrolled into sight when it is focused or
  typed into.
- `pda.remove(pane)` removes the controls in it too. Panes do not go in panes.

#### Editable grids (revision 55)

Check `pda.API_REVISION >= 55`. A grid is a table whose cells are text the system keeps and the
user types into in place: a tap makes a cell current (drawn dark), a tap on the current cell or a
letter written or typed edits it in a one-line field (Edit menu, undo, accents and word
suggestions as in any field); Return ends the edit and goes down, Tab across, a tap elsewhere
ends it there; Backspace on a current cell empties it. Numbers sit at the right of their cells.
Up to 16 columns and 4096 cells (`max_rows` x `cols`), 63 bytes a cell. `sdk/examples/scores.pda`.

```lua
pda.grid{id = 1, x = 4, y = 20, w = 232, h = 150, cols = 3, max_rows = 20,
         widths = {0, 40, 40}, heads = {"Item", "Qty", "Price"},  -- titles sort the rows
         cells = {{"Tea", "2", "3.50"}, {"Milk", "1", "0.90"}}, locked = {3}}
function app.control(id, row, col, changed)  -- changed: the user typed into (row, col);
end                                          -- else the current cell moved there
pda.cell(1, 2, 3)                    -- "0.90"; pda.cell(1, 2, 3, "1.10") changes it
pda.grid_rows(1)                     -- 2; pda.grid_rows(1, 5) makes it 5 (new rows empty)
pda.grid_insert(1, 1)                -- an empty row before row 1; pda.grid_delete(1, 1)
pda.grid_cursor(1)                   -- row, col of the current cell (nil: none)
pda.grid_cursor(1, 3, 1)             -- make (3, 1) current, scrolled into sight
pda.grid_lock(1, 2, true)            -- column 2 only shown, not typed into
```

A tap on a title sorts the rows by that column, again the other way (numbers as numbers, words
ignoring case and accents, empty cells last); `sort(id, col, desc)` follows.

#### Scanning a code (revision 68)

Check `pda.API_REVISION >= 68`. A dialog with the camera's viewfinder (the built-in camera or the
camera module) until a code is read or the user cancels; the camera is on only while it is open.
Ask for `"product"` (barcodes on goods: EAN-13, UPC-A, EAN-8), `"qr"` or `"any"`; a code of
another kind is passed over with a word to the user. A UPC-A comes as 13 digits with a 0 in
front, as shops' systems keep it. With no camera it says so at once (`pda.feature("camera")`
tells first). `sdk/examples/scanner.pda`. In C: `pda_scan_code(title, PDA_SCAN_PRODUCT, buf,
sizeof buf)` returns `PDA_CODE_EAN13`, `PDA_CODE_EAN8` or `PDA_CODE_QR`, 0 if cancelled.

```lua
local text, kind = pda.scan_code("Scan Barcode", "product")
if text then           -- kind: "ean13", "ean8" or "qr"
  find_item(text)
elseif kind == "no camera" then
  pda.alert("info", "Scan", "There is no camera here.", "OK")
end                    -- else "cancelled" (or "no memory")
```

#### Tiles (revision 67)

Check `pda.API_REVISION >= 67`. A grid of things that are on or off at a glance: lights, switches,
scenes, favourites. Each tile has a name, a short state under it and a system icon; `on` draws it
dark, `dim` marks one that can't be used now (a tap does nothing). 1 to 4 columns; rows that don't
fit scroll with a drag. A tap gives `"tap"`, holding the pen on a tile `"hold"` (for its details or
a menu). The app changes a tile itself once it knows the new state. Up to 64 tiles; 23 bytes a
name, 15 a state. New icons for them: `bulb`, `plug`, `thermometer`, `blinds`, `play`, `fan`,
`door`, `power`. `sdk/examples/rooms.pda`.

```lua
pda.tiles{id = 1, y = 18, h = 174, cols = 2,
          tiles = {{name = "Kitchen", state = "On", icon = "bulb", on = true},
                   {name = "Porch", state = "Daytime", icon = "bulb", dim = true}}}
function app.control(id, tile, how) -- the tile from 1, "tap" or "hold"
  local t = pda.tile(1, tile)        -- {name=, state=, icon=, on=, dim=}
  t.on = not t.on
  t.state = t.on and "On" or "Off"
  pda.tiles_set(1, tile, t)          -- count + 1 adds one
end
pda.tiles_remove(1, 2)               -- those after it move down one; no number: all
pda.tiles_count(1)
```

#### Day timelines (revision 56)

Check `pda.API_REVISION >= 56`. A day's hours down the left (in the user's time style) and items
as blocks at their times, side by side where they overlap, each with its title and, when there is
room, its times. Dragging an empty part scrolls the day. Times are minutes from midnight or
`"H:MM"` strings (`"24:00"` is the day's end); taps and drags round to `step` minutes. `now = true`
draws a line at the time now, moved each minute (for a timeline of today); `move = true` lets the
user drag an item to another time or its bottom edge to another end (`fixed` items stay put);
`mark` draws a bar at an item's left. Up to 64 items, 47 bytes a title.
`sdk/examples/dayplan.pda`.

```lua
pda.timeline{id = 1, y = 16, h = 176, first = 7, last = 21, step = 15, now = true, move = true,
             scroll = "8:30", items = {{from = "9:00", to = "10:30", title = "Report", mark = true},
                                       {from = 720, to = 780, title = "Lunch", fixed = true}}}
function app.control(id, item, minute, what)
  -- "tap": item nil, minute = the empty time tapped (rounded down to the step);
  -- "choose": an item, its start; "move": its new start; "resize": its new end
end
local i = pda.timeline_add(1, "14:00", "15:00", "Walk", {mark = true}) -- its number, from 1
pda.timeline_set(1, i, "14:30", "15:30", "Walk")
pda.timeline_item(1, i)              -- 870, 930, "Walk", {mark = false, fixed = false}
pda.timeline_remove(1, i)            -- those after it move down one; pda.timeline_clear(1)
pda.timeline_count(1)
pda.timeline_choose(1, 2)            -- drawn dark, scrolled into view; nil: none
pda.timeline_choose(1)               -- the chosen item, or nil
pda.timeline_scroll(1, "12:00")      -- noon at the top, as far as the day goes
```

#### Token fields (revision 57)

Check `pda.API_REVISION >= 57`. A box of short texts (people, tags, places) drawn as rounded chips
that wrap from line to line, with room after them to type. A tap on the room types a new one in
place; Return, Tab, a comma or a semicolon makes it a token and goes on with the next (Return takes
the suggestion shown); a tap elsewhere keeps what was typed. Backspace with nothing typed chooses
the last token, and again takes it out. A tap on a token chooses it, drawn dark with an x that
takes it out; while one is chosen, Backspace takes it out and a letter starts typing. The same text
(case and accents ignored) is never there twice. Up to 32 tokens, 47 bytes each.
`sdk/examples/sendnote.pda`.

```lua
pda.tokens{id = 1, x = 40, y = 18, w = 196, h = 46, tokens = {"Ada Lovelace"},
           suggest = {"Ada Lovelace", "Ben Okafor"}, hint = "Names, then Return"}
function app.control(id, index, what, text)  -- what: "add", "remove" or "choose";
end                                          -- text: the token (nil for "remove")
pda.tokens_get(1)                    -- {"Ada Lovelace", ...}; pda.tokens_get(1, 2): the second
pda.tokens_add(1, "Cy Young")        -- its number, or nil if it is there already or full
pda.tokens_remove(1, 1)              -- those after it move down one; pda.tokens_clear(1)
pda.tokens_count(1)
pda.items(1, {...})                  -- other suggestions; pda.hint(1, "...") another hint
```

#### Date ranges (revision 62)

A first and last day, such as a trip or a booking. Dates are whole numbers `YYYYMMDD`
(`20270612` for 12 June 2027), so an app needs no date arithmetic of its own.

```lua
pda.daterange{id = STAY, x = 44, y = 50, w = 150, first = 20270612, last = 20270615, max = 14}
```

The selector shows both days in the user's date style ("6/12/27 – 6/15/27"; one day shows once).
A tap opens the range picker: a month with arrows, the **First day** and **Last day** as two
buttons that choose which one the next tap sets, the days between drawn as a band and how many
there are at the bottom. A tap on the first day goes on to the last; a tap before the first day
moves the first. `max = 14` keeps a range to two weeks (a later last day stops at the limit). A new
range calls `control(id, first, last)`.

| Lua | C | |
|---|---|---|
| `pda.daterange{id, x, y, w, first, last, max}` | `pda_ctl_add(id, PDA_CTL_DATE_RANGE, ...)` then `pda_ctl_set_date_range` | starts at today, one day |
| `pda.date_range(id)` → first, last | `pda_ctl_get_date_range` | |
| `pda.set_date_range(id, first, last [, max])` | `pda_ctl_set_date_range` | redraws it |
| `pda.prompt_date_range(title, first, last [, max])` → first, last or nil | `pda_prompt_date_range` | the picker by itself |
| `pda.date_add(date, days)` | `pda_date_add` | 1970 to 2099 |
| `pda.days_between(a, b)` | `pda_days_between` | b − a: 3 from the 12th to the 15th |

`sdk/examples/getaway.pda` books a cabin with one (nights and price from `days_between`, "Week
later" with `date_add`).

#### Rich-text fields (revision 61)

Check `pda.API_REVISION >= 61`. A field made with `rich = true` keeps its text as Markdown,
exactly as typed (it saves as an open `.md` file), and draws it as it reads while it is edited:
`**bold**` heavier, `*italic*` (or `_italic_`) slanted, `~~struck~~` through, `` `code` `` boxed,
`# ` lines as headings, `- ` items with a bullet, `> ` lines with a bar; the marks themselves
greyed. Every character keeps its width, so the cursor and the wrapping are a plain field's. While
it has the cursor the OS adds a Format menu after Edit (Bold /B, Italic /I, Strikethrough, Code,
Heading, List, Quote). `sdk/examples/notebook.pda`.

```lua
pda.field{id = 1, x = 4, y = 42, w = 232, h = 150, multiline = true, rich = true, max = 2000}
pda.format_text(1, "bold") -- around the selection (an empty pair at the cursor), or taken
                           -- away; "italic", "strike", "code", "heading", "list", "quote" (the
                           -- line kinds go on every line the selection touches). false: no room
pda.text_formats(1)        -- what is at the cursor: {bold = true, heading = true, ...}
```

#### Field checks (revision 60)

Check `pda.API_REVISION >= 60`. What a field's text must be. A field is checked when the cursor
leaves it, and from then on as the user types, so a problem goes away as soon as it is mended;
`pda.check_form()` checks every field at once, for a Save or Join button. A problem shows as a
solid underline, a "!" at the field's right and a short message in the user's language, in the
small font right under the field: leave `pda.font_height("small") + 1` pixels free there (the
message may run to the right edge). `sdk/examples/bookclub.pda`.

```lua
pda.field{id = 2, x = 52, y = 58, w = 50, number = true, check = {number = {12, 120}}}
pda.check(3, {required = true, email = true})  -- nil takes the checks away
-- required = true, number = {min, max} (whole numbers), length = {min, max} (characters; an
-- empty field passes unless required), email = true. number and length: not both.
local n = pda.check_form()   -- how many have problems; the cursor goes to the first
pda.problem(4, "That code is taken") -- the app's own message, until pda.problem(4, nil)
pda.get_problem(2)           -- its message now, or nil (whether or not it shows yet)
```

#### Folding sections (revision 59)

Check `pda.API_REVISION >= 59`. A heading row (a triangle, the title in bold, a note at the right)
that opens and closes the part of the form under it. Lay the form out as if every section were
open: a section's `h` is its heading (`pda.section_head_height()`) plus its body, and its controls
go in the body with `section = id`. While a section is closed its controls are hidden (a field
there loses the cursor) and the controls under it, in the same pane or outside panes, move up by
the body's height; they move back when it opens. Best in a scroll pane. `alone = true`: opening it
closes the other `alone` sections. Sections may not be put in sections. `sdk/examples/campsite.pda`.

```lua
local hh = pda.section_head_height()
pda.section{id = 10, pane = 1, x = 0, y = 0, w = 228, h = hh + 48, title = "Where",
            open = true, note = "Lake"}            -- open (default true), alone, note
pda.field{id = 11, pane = 1, x = 40, y = hh + 4, w = 184, section = 10}
pda.section_note(10, "2 of 5")                     -- the note at the right; nil for none
pda.section_open(10, false)                        -- no callback; pda.section_is_open(10)
function app.control(id, open) end                 -- the user opened (true) or closed it
```

Outside a pane the form is drawn again after a fold: an app that draws on the form itself draws
again in the callback.

#### Step-by-step pages (revision 58)

Check `pda.API_REVISION >= 58`. Pages the user goes through in order (setting something up, a form
in parts): a heading with the step's title, "2 of 4" and a strip of the steps done; Back (not on
the first step) and Next at the bottom, Next being Done on the last step. Controls join a step
with `steps = id, step = n` (the same as `tabs = id, tab = n`) and show only on it. A step not
ready greys Next until the app says it is. Up to 32 steps. `sdk/examples/partyplan.pda`.

```lua
pda.steps{id = 1, titles = {"Name it", "Pick a day", "All set"}}  -- the app area under the title
local x, y, w, h = pda.steps_body(1) -- where the steps' controls go
pda.field{id = 2, x = x + 4, y = y + 28, w = w - 8, steps = 1, step = 1}
pda.steps_ready(1, 1, false)         -- Next greyed on step 1 until pda.steps_ready(1, 1, true)
function app.control(id, step, what) -- what: "next", "back" (step: the one shown now) or
end                                  -- "done" (Done tapped on the last step)
pda.steps_go(1, 2)                   -- show step 2 (no callback); pda.steps_current(1) -> 2
```

#### Two sides: a list and its details (revision 27)

Check `pda.API_REVISION >= 27`. `sdk/examples/birds.pda` uses it.

```lua
pda.split{id = 1, y = 18}            -- the app area under the title; style = "one"|"both"
local w1, h1 = pda.side_size(1, 1)   -- the list side's size now
local w2, h2 = pda.side_size(1, 2)   -- the details side's (under Back, one at a time)
pda.list{id = 2, split = 1, side = 1, x = 2, y = 2, w = w1 - 4, h = h1 - 4, items = names}
pda.label{id = 3, split = 1, side = 2, x = 4, y = 2, w = w2 - 8, font = "large"}
pda.get(1)                           -- 1 the list shown, 2 the details, 3 side by side
pda.set(1, 2)                        -- show the details (one at a time); then draw
function app.control(id, value)
  if id == 1 then --[[ Back was tapped: the list is shown ]] end
end
```

- A split is two **sides**: 1 a list, 2 the details of what is chosen in it. Controls
  go on a side with `split = id, side = 1|2`; their `x` and `y` count from the side's
  corner.
- **Side by side** when the split is 320 pixels wide or more (a bigger screen, with
  `"screen": "any"` in the manifest): the list takes two fifths (at least 120 pixels),
  with a line between. On the 240-pixel screen, **one side at a time**: the app shows the
  details with `pda.set(id, 2)` when a row is chosen, and a **Back** bar over them
  (`text =` renames it) brings the list back and calls `control(id, 1)`.
- A control too wide or tall for its side is cut to fit, so a side's controls can be
  sized from `pda.side_size` or simply made wide.

#### Durations, countdowns and week strips (revision 26)

Check `pda.API_REVISION >= 26`. `sdk/examples/timers.pda` uses them all.

```lua
pda.duration{id = 1, x = 84, y = 70, w = 100, secs = 25 * 60}   -- "25 min"; a tap: picker
pda.duration{id = 2, x = 84, y = 90, secs = 150, style = "seconds"}  -- "2 min 30 s"
pda.countdown{id = 3, x = 4, y = 92, w = 232, h = 48, secs = 300,
              style = "digits", align = "center"}      -- "5:00" in big digits
pda.countdown{id = 4, x = 120, y = 180, style = "up", run = true}   -- a stopwatch
pda.run(3, true)                     -- start (false: stop where it is)
pda.running(3)                       -- true or false
pda.get(3)                           -- the seconds left now; pda.set(3, 60) sets them
function app.control(id, value)
  if id == 3 and value == 0 then --[[ time's up ]] end
end
local secs = pda.prompt_duration("Session Length", 300, true)  -- nil for Cancel
pda.month{id = 5, x = 4, y = 18, w = 232, h = 46, style = "week"}  -- a week strip
pda.checked(5, 1, true)              -- mark its Sunday (1..7 in the week shown)
```

- **Duration selector**: like the date selector, a dotted frame with the length in it;
  a tap opens the **duration picker** (wheels for hours, minutes and, with `"seconds"`,
  seconds, and quick choices from 1 minute to 2 hours) and on OK calls
  `control(id, seconds)`. Values are seconds, 0 to 359,999 (99:59:59); without
  `"seconds"` they are whole minutes.
- **Countdown**: shows `m:ss`, or `h:mm:ss` from an hour, in the control's font
  (`font =`) or, with `"digits"`, seven-segment digits as tall as the control. It keeps
  time by the clock and redraws itself each second while it runs. Reaching 0 stops it
  and calls `control(id, 0)`. `"up"` counts up from its value with no end. It only
  counts while your app is open: an app that must ring later uses an alarm.
- **Week strip** (`"week"` on a month calendar): the week of its date, one day per
  column with its letter. `<` and `>` move a week, clear the marks and call
  `control(id, 0)` so the app marks the new week's days. A tap on a day calls
  `control(id, day)`, as in the month. `pda.get` gives the chosen date. Marks are by
  place in the week (1 = Sunday).

#### Sorting, choosing several, trees, paths and hints (revision 25)

Check `pda.API_REVISION >= 25`. `sdk/examples/browse.pda` uses them all.

```lua
-- A table with column titles: a tap on one sorts by it, again the other way.
pda.table{id = 1, x = 4, y = 42, w = 232, h = 170, rows = #files, cols = 3,
          cell = cell, heads = {"Name", "Size", "Date"}, sort = 1}  -- desc = true
function app.sort(id, col, desc) --[[ sort your rows ]] pda.draw_controls() end
pda.sort(1)                          -- 1, false: the column (nil: none) and the direction
pda.sort(1, 3, true)                 -- show an order you chose (nil: none)
pda.heads(1, {"Name", "Size", "When"})   -- new titles (nil: no header)

-- A list where several rows are chosen at once, for a batch action.
pda.list{id = 2, x = 4, y = 60, w = 232, h = 124, items = names, style = "multi"}
pda.checked(2)                       -- {2, 5}: the chosen rows
pda.checked(2, true)                 -- all (false: none); pda.checked(2, row, on) one

pda.list{id = 3, x = 4, y = 60, w = 232, h = 152, style = "tree",   -- a tree view
         items = {"folder\tPDA", "  folder\tbooks", "    note\tmoths.md"}}
pda.tabs{id = 4, x = 4, y = 40, w = 232, h = 16, style = "path",    -- a path bar
         items = {"Card", "PDA", "photos"}}
pda.field{id = 5, x = 4, y = 40, w = 232, style = "search", hint = "Filter trees"}
pda.hint(5, "Name")                  -- nil takes it away
```

Revision 34: `words = false` on a field (or `pda.words(id, false)`) turns off word
suggestions and spelling correction there (Settings ▸ Words), for text that is not made
of words: names, user and host names, addresses, codes. They are on by default; password
and number fields never have them.

- **Column titles** take a row above the table's rows, in bold; the column sorted by has
  an arrow (up: from the start, down: from the end). The table only shows the order:
  `sort(id, column, descending)` is where the app sorts its rows, then draws them again.
  A table starts unsorted; `sort =` and `desc =` show where the rows start.
- **Several chosen** (`"multi"`): a tap marks or unmarks a row and calls
  `control(id, row)`; the marked rows are drawn chosen. Marks are cleared when the items
  change. Not with `"checks"`, `"grid"`, `"outline"`, `"details"` or `"reorder"`.
- **Tree view** (`"tree"`, the same as `"outline icons"`): an outline whose items are
  `"icon\tText"` with dotted lines joining each item to its parent; arrows fold
  branches as in an outline.
- **Path bar** (tabs, `"path"`): the parts with arrows between them, the last in bold.
  A tap calls `control(id, part)` and nothing stays chosen: the app changes the items.
  When they do not fit, the first parts fold into `...`, which taps as the part just
  before those shown.
- **Hints** show in the small font while a field is empty, and are never its text.

#### Pictures (revision 24)

Check `pda.API_REVISION >= 24`. A **picture view** shows a PNG or JPEG file, fitted or
zoomed. `sdk/examples/pictures.pda` shows the pictures in its package.

```lua
pda.picture{id = 1, x = 0, y = 18, w = 240, h = 198, file = "pkg:images/map.png",
            style = "frame"}         -- "plain": no zoom buttons, no dragging
pda.set(1, "photo.jpg")              -- another picture: true, or false (it says why)
pda.set(1, 200)                      -- zoom: a percent of the picture's pixels; 0 fits it
pda.get(1)                           -- the zoom (0 = fitted)
local w, h = pda.picture_size("photo.jpg")  -- or nil and a message
```

- **Names**: a file in the app's folder (as `pda.file_*` names), or `pkg:` and a path in
  the app's own package (`"pkg:images/map.png"`, folders by `/`).
- **Kinds**: PNG (every colour type and depth; not interlaced) and baseline JPEG (as
  cameras write; not progressive), up to 8192 pixels a side. Shown in black and white,
  dithered, in every theme; transparent parts on white.
- **Fitted** (the start, and zoom 0): the whole picture in the view, centred, never
  enlarged. The **zoom buttons** at its bottom right step through fitted, 25, 50, 100,
  200, 400 and 800 % about the middle and call `control(id, zoom)`; the pen drags a
  zoomed picture. A `"plain"` view has neither: the app zooms with `pda.set`.
- Pictures over 393,216 pixels (768 × 512) are kept shrunk to that when loaded, about
  400 KB of the app heap; zooming further in enlarges its pixels.

#### QR codes and the symbol picker (revision 23)

Check `pda.API_REVISION >= 23`. `sdk/examples/qrcode.pda` uses both.

```lua
pda.qr{id = 2, x = 30, y = 42, w = 180, h = 160, text = "https://example.org"}
pda.set(2, "WIFI:T:WPA;S:Home;P:secret;;")  -- a new code at once
pda.style(2, "high")         -- "low", "quartile", "high"; 0 is medium (the default)
pda.get(2)                   -- its size in modules (21 = version 1 ... 177), 0 if none
local c = pda.pick_symbol()  -- the character tapped ("@", "#", ...), or nil
```

- The code is **black on white** in every theme, centred, as big as fits with its
  4-module quiet zone, each module a whole number of pixels. A code too big for the
  control says "Too small"; text too long for any code says "Too long" (up to 2,953
  bytes at low correction, 2,331 medium, 1,663 quartile, 1,273 high).
- The text is bytes as given: UTF-8 or ASCII, a web address, `WIFI:...`, `MECARD:...`
  or anything else a reader understands (`docs/qr.md` on the device side). Since revision
  70 any bytes, zeros too: a Lua string with binary in it (`string.pack`, `"\0"`) makes a
  binary code, such as a Matrix verification code.
- **Error correction**: a higher level survives more damage or a logo over the code, but
  makes a bigger code for the same text.
- `pda.pick_symbol()` shows a grid of the punctuation and symbols that are hard to write
  (ASCII `!` to `~`). The app types the character where it wants it. Every field also
  has the picker as **Symbols...** in the system's Edit menu (`/Y`).

#### Styled text and finding (revision 22)

Check `pda.API_REVISION >= 22`. A **text view** shows a few kilobytes of light Markdown,
wrapped and scrolled, with links: help pages, notes, a reader. `sdk/examples/help.pda`
is one.

```lua
pda.textview{id = 1, x = 0, y = 18, w = 240, h = 200, text = PAGE}  -- style = "frame"
pda.set(1, OTHER_PAGE)       -- new text (it goes back to the top); a number scrolls
pda.find(1, "battery", 1)    -- the next match: number, count (nil, 0 if none)
pda.find_bar(1)              -- the system's find bar for it
pda.find_nth(1, "the", 7)    -- revision 76: the 7th match highlighted (nil if fewer)
```

- **Markup**, as in Markdown: lines next to each other make one paragraph and a blank
  line starts the next. `# ` a heading (the large font), `## ` a smaller one with a rule
  under it, `- ` or `* ` a bullet, `1. ` a number (the rest hangs under its text), `> `
  a quote, `---` a rule. Lines indented under a list item carry it on. In a line:
  `**bold**`, `[link text](target)`, and `\` before a character to show it as it is.
- **Links**: a tap on one calls `control(id, target)` with the text between its
  brackets; the app decides what it means (another page, a file, a web address).
- **Scrolling**: a scroll bar shows when the text is taller than the view; the pen drags
  the text, and Up and Down scroll it a page. `pda.get(id)` is the scroll in pixels.
- **Finding**: `pda.find(id, text, dir)` works on text views and on any field (a field
  selects the match). `dir` 0 keeps the match shown if it still matches, else the next;
  1 the next; -1 the one before; both go round. It returns the match's number and how
  many there are. `pda.find_bar(id)` opens the system's bar at the bottom of the app
  area: type, then the arrows or Return; Done or a tap above it closes it. It offers
  what was looked for last.
- The text is copied onto the app heap (up to 32,767 bytes).

#### More styles (revision 13)

Check `pda.API_REVISION >= 13`. `sdk/examples/extras.pda` uses all of them.

```lua
pda.list{id = 1, x = 4, y = 40, w = 232, h = 92, style = "icons columns",
         items = {"mail\tInbox\t12", "flag\tFlagged\t3"}}
pda.field{id = 2, x = 60, y = 162, w = 172, h = 18, items = TOWNS, style = "suggest"}
pda.stepper{id = 3, x = 64, y = 68, w = 110, h = 20, min = 1, max = 5, style = "pages"}
```

| Control | `style` | |
|---|---|---|
| label | `"middle"` | One line too long is cut in the middle, `"/sd/PDA/bo...Hedges.txt"`, keeping the end in sight (file names). A wrapped label that leaves text out now always ends with `...`. |
| list | `"icons"` | Items `"icon\tText"`: a system icon before each row (rows are at least 18 pixels). Mixes with `"columns"` and `"checks"`; not with grid, outline or details. |
| list | `"reorder"` | Revision 16: a grip at each row's right; dragging it carries the row (a line shows where it goes; past the list's top or bottom edge it scrolls) and calls `row_moved(id, from, to)`. The app moves the item and calls `pda.items`. Mixes with the other bits; not with grid or outline. |
| popup | `"button"` | The trigger drawn as a rounded button, its arrow at the right end. |
| field | `"suggest"` | A boxed field that suggests as you type: the rest of the first of its `items` that starts with the text (any case) is shown chosen after the cursor. Return or a tap on it takes it. |
| | `"view"` | Read-only wrapped text in a frame with its own scroll bar (the arrows, the track or the thumb). Sets `multiline` and `readonly`. |
| stepper | `"inline"` | `[-] value [+]`. |
| | `"wheel"` | The value between two lines, the one before it above and the one after below, faint; tap them. Give it about three lines' height. |
| | `"pages"` | `< 2 of 5 >`: value of max, for paging. |
| progress | `"meter"` | A vertical bar filling upwards, with a tick at each quarter beside it. |
| | `"busy"` | Diagonal stripes for work of unknown length. There is no timer: each new value moves them a step, so `pda.set(id, n + 1)` as the work goes. |
| slider | `"hearts"`, `"dots"` | A rating like `"stars"`, with hearts or filled dots. |
| tabs | `"segment"` | A joined bar, the chosen tab dark. |
| | `"bottom"` | Folder tabs hanging under the page instead of above it. |
| scroll | `"arrows"` | Only the up and down arrows, one over the other. |

### Menus and dialogs

```lua
pda.menu{
  {"Record", {1, "New", "N"}, {2, "Delete..."}},
  {"Options", {10, "About"}},
}
```

Up to 4 menus of 10 items: `{id, label, [shortcut letter]}`. `pda.menu(nil)` removes them.
The menu button or a tap on the title opens them; a choice calls `app.menu(id)`. A
shortcut letter runs its item without opening the menu: the command stroke (a line up and
to the right in the writing area) then the letter, or Ctrl+letter on a keyboard. A form
with a text field also gets the system's **Edit** menu (Undo /U, Redo /Z, Cut /X, Copy /C, Paste /P,
Select All /S, Keyboard /K, Symbols /Y, Writing Help /G; on a keyboard Ctrl+Z undoes and
Ctrl+Shift+Z redoes) after its first menu, unless the app has a
menu called "Edit"; the system runs those items itself, and a letter the app's own menus
use is left off it (the app's item wins).

`pda.alert(title, [message], [buttons], [kind])` shows a modal alert and returns the
button pressed (1-based). `buttons` is `"OK"` (default) or `"Yes|No"` etc.; `kind` is
`"info"` (default), `"confirm"`, `"warning"` or `"error"`.

Revision 8 dialogs:

| Call | |
|---|---|
| `pda.prompt(title, [label], [text], [kind], [max])` | A one-line question with OK and Cancel; returns the text, or nil for Cancel. `kind` is `"text"` (default), `"password"` (shown as `*`s; `max` up to 63) or `"number"`; `max` characters (default 100, at most 255). |
| `pda.choose(title, items, [sel])` | Choose one of a list (8 rows show, more scroll; Up/Down move, Return is OK); returns its number, or nil. |
| `pda.choose_find(title, items, [{hint =, other =}])` | Revision 39: a long list (up to 5000) with a search line: typing leaves the items with every word typed somewhere in them, case and accents ignored. Returns the item's number and what was typed; `"other"` and what was typed for the button `other` (for something not in the list); or nil. |
| `pda.progress_open(title, [message])` | A progress box with a bar and Cancel, for long work. While it is open the pen is its own: the app gets no pen events. |
| `pda.progress_set(percent, [message])` | Moves the bar (0–100) and changes the line; returns false once Cancel was tapped (stop then). Each call keeps the watchdog from stopping a long job, so the work can run in one go (call it every second or so) or a step at a time from `pda.timer`. |
| `pda.progress_close()` | Takes the box away. |
| `pda.prompt_number(title, [label], [value], [min], [max])` | Revision 13. A whole number from `min` to `max` (default: any 32-bit number), typed or tapped on a keypad; its `-` changes the sign when `min` is below 0. A number out of range is not taken: the range shows dark under the field. Returns the number, or nil for Cancel. |
| `pda.clipboard([text])` | Revision 14. With `text`, puts it on the clipboard every app's Cut, Copy and Paste share (at most 16,383 bytes); without, returns what is there (`""` if nothing). Fields need none of this: their Edit menu and shortcut letters work by themselves. Text an app puts there itself is not kept in Edit ▸ Clipboard History..., which lists only what the user copied or cut in fields. |
| `pda.status(message, [ms])` | A one-line message on a dark bar along the bottom of the app area for `ms` (default 2000, at most 10000); then the app's `draw()` runs to paint that part again. `pda.status(nil)` takes it away now. |
| `pda.key_spots(places)` | Revision 65. What your app draws and the pen can tap, for devices with arrow keys and no touch screen: a list of up to 64 places, each `{x, y, w, h}`, or a grid of equal cells `{x, y, w, h, cols = 8, rows = 8}` (cells count from 1 along the rows). The arrows move a frame, drawn by the system, from one to the next and on to the controls, and OK calls `pen_down` and, let go, `pen_up` at its middle, so nothing else needs to change. Call it at the end of your drawing and whenever the places move: the list replaces the last one and the frame stays on the same numbers. `edges = "udlr"` (any of them): an arrow past that side comes to `key(name)` because there is more to scroll to; all four on one place makes the arrows yours (a map), and Back goes to the controls. `{}` takes them away, and so does `pda.clear_controls()`. Returns true on a device worked with keys, false with a touch screen, where it does nothing. Example: `sdk/examples/tiles.pda`. |
| `pda.key_spot([place, [cell]])` | Revision 65. The place and cell the frame is on (from 1), or nil: on a control. With arguments, puts it there and returns whether there is such a place. |
| `pda.toast(message, [action], [ms])` | Revision 54. A short message on a dark bar just above the bottom of the app area, over the app, with an action word at its right such as `"Undo"`; `ms` 0 or left out for 4000 with an action, 2500 without (at most 10000). Returns its id; then `toast(id, used)` says whether the action was tapped (`true`) or it went unused (its time ran out, a tap beside the action, a new message or a dialog), and `draw()` runs to paint under it. Taps elsewhere reach the app as usual. The way to delete: at once, keeping what an undo needs, with `pda.toast(name .. " deleted", "Undo")`. Example: `sdk/examples/crumbs.pda`. |

### Time

| Call | |
|---|---|
| `pda.now()` | Local time, seconds since 1970 (in the device's time zone). |
| `pda.date([t])` | `{year, month, day, hour, min, sec, wday}` for `t` (default now); `wday` 1 = Sunday. |
| `pda.format(what, [t])` | Revision 40: `t` (default now) as text, the way the user chose in Settings ▸ Date and Time: `"time"` (4:05 pm or 16:05), `"tight"` (4:05 or 16:05, for narrow columns), `"hour"` (4 pm or 16:00), `"date"` (12/13/26, 13/12/26, 13.12.26 or 2026-12-13), `"weekday"` (Sun 12/13/26), `"long"` (Dec 13, 2026 or 13 Dec 2026), `"day"` (Dec 13 or 13 Dec). For a time of day alone, `t` is its seconds after midnight. |
| `pda.time_style()` | Revision 40: the choices themselves, for text of your own: `{h24 =, order =, week =}`. `order` is `"mdy"`, `"dmy"`, `"dots"` or `"iso"` (only `"mdy"` puts the month first in words); `week` is the week's first day, 1 = Sunday as `wday`. Example: `sdk/examples/when.pda`. |
| `pda.millis()` | Milliseconds since boot. |
| `pda.timer(ms)` | Call `app.timer()` once after `ms`; `pda.timer()` cancels. Set it again from `timer()` to repeat. The device sleeps in between. |
| `os.time()`, `os.clock()` | Standard: UTC seconds; seconds since boot. |

### Files

Each app has a private folder for its own files (`PDA/appdata/<id>/` on the card; deleted with the
app). Names: up to 31 characters of letters, digits, `.`, `-`, `_`; no folders.
Writes are power-safe: a file holds the old or the new contents, never a mix.

| Call | |
|---|---|
| `pda.read(name, [offset, length])` → string, or nil + message | With `offset` (from 0, revision 32): `length` bytes from there (default: to the end, at most 1 MB); `""` at or past the end. For big files read a part at a time. |
| `pda.write(name, data)` → true, or nil + message | Up to 1 MB. |
| `pda.append(name, data)` → true, or nil + message | Revision 36: adds to the end, making the file if missing. Up to 1 MB a call. Not power-safe: write big files under a working name and `pda.rename` them when complete. |
| `pda.write_at(name, offset, data)` → true, or nil + message | Revision 36: writes over an existing file from `offset` (at most its size), growing it past its end. Not power-safe. |
| `pda.rename(from, to)` → true, or nil + message | Revision 36: replaces `to` if it is there. |
| `pda.delete(name)` → true, or nil + message | |
| `pda.files()` → list of names | |

The package folder itself is read-only, and only through `require`.

### System

| Call | |
|---|---|
| `pda.exit()` | Back to the launcher. |
| `pda.log(...)`, `print(...)` | To the debug log (USB serial; the simulator's console). Revision 48: also kept on the card, `PDA/logs/<id>.log`, added when the app stops (32 KB, then `<id>.old.log`). |
| `pda.last_crash()` | Revision 48: the report the system wrote when an error last stopped the app (`PDA/logs/<id>.crash.txt`: version, time, system revision, the error and its traceback, the last log lines), once; nil when there is none or it was read. Example: `sdk/examples/oops.pda`. |
| `pda.beep([hz], [ms])` | A tone on the buzzer, at most 2000 ms (default 2000 Hz, 100 ms), for games and tools. Silent when the user has sounds off or Do Not Disturb on, and in their quiet hours. |
| `pda.sound(name)` | Revision 38: one of the system's sounds: `"message"`, `"alarm"` (repeats until the user taps or presses anything, or a minute and a half), `"key"` (a tick, if the user wants ticks), `"none"` (silence). Heard, felt, both or neither, as the user chose in Settings ▸ Sounds. In quiet hours only `"alarm"` plays. |
| `pda.stay_awake(on)` | Revision 39: while `true`, Auto-off leaves the device on, for an app that is watched or heard without being touched. The battery lasts a day or two like that, not weeks: turn it off as soon as the work is done. The power button still works, below 5 % of battery Auto-off no longer waits, and it ends with the app. |
| `pda.mic_open()` | Revision 39: turns the microphone on (built in or a module's): `true`, or nil and why (`"not allowed"`, `"no microphone"`, `"out of memory"`). The manifest needs `"mic": true`, and the user is asked once. The sound comes to the app's `mic`. Example: `sdk/examples/noise.pda`. |
| `pda.mic_read([max])` | The samples waiting, the oldest first, as a string of 16-bit numbers (`string.unpack("<i2", s, i)`), 16000 a second. Only the last half second is kept. |
| `pda.mic_level()`, `pda.mic_close()` | The loudest of the last moment (0–100); turns it off (so does the app stopping). |
| `pda.play(name [, volume])` | Revision 49: plays a WAV file (IMA ADPCM or 16-bit PCM, one channel) on the speaker, built in or a module's: `name` as for pictures (a file in the app's folder, `"pkg:"` and a path in its package, or the file it was opened with); `volume` 0–100, or left out for the user's speaker volume. `true`, or nil and why (`"no speaker"`, `"not found"`, `"not a sound"`, `"microphone on"` (they share the link), `"out of memory"`, `"not now"` (the device is off)). Returns at once; `played` comes at the end. One at a time: another stops the first. For alerts use `pda.sound`, which follows the user's choices. Example: `sdk/examples/chimes.pda`. |
| `pda.ble_scan([service])` | Revision 50: looks for Bluetooth LE devices for a few seconds, only those advertising `service` if given (`"180d"`, Bluetooth's own 16-bit numbers, or a whole UUID): `true`, or nil and why (`"not allowed"`, `"not found"`: no Bluetooth). The manifest needs `"bluetooth": true` and the user is asked once; with Bluetooth off the user is asked to turn it on. `ble("scanned", n)` follows. Example: `sdk/examples/pulse.pda`. |
| `pda.ble_devices()` | What the last scan found, strongest first: `{{addr = "C4:11:22:33:44:55", name = "Fitness Band", rssi = -68}, ...}`. |
| `pda.ble_connect(addr)`, `pda.ble_disconnect()` | Connects to a device the last scan found (`ble("connected")` follows); disconnects (no `"gone"` for that). One device at a time, unpaired. |
| `pda.ble_read(service, characteristic)`, `pda.ble_write(service, characteristic, bytes [, "no response"])`, `pda.ble_subscribe(service, characteristic [, on])` | One operation at a time (`"busy"` while one runs); the answer comes to `ble`. Values are strings of bytes, up to 244. Everything ends when the app stops. |
| `pda.glance([text])` | Revision 51: the app's glance card: up to two lines (`"\n"` between), 80 bytes, shown above the launcher's icons and by apps such as Today when the user has turned glance cards on in Settings (off at first). Tapping the card opens the app. No text takes it away. Set it whenever it changes, also in a background run; it stays after the app stops. Example: `sdk/examples/fern.pda`. |
| `pda.glances()` | Revision 51: every app's card, the newest first: `{{app = "fern", name = "Fern", text = "...", changed = t}, ...}`; nil, `"off"` when the user has turned glance cards off. For an app like Today. |
| `pda.media_play(kind, names [, index [, from_ms]])` | Revision 53: plays a list of songs in the background, on the speaker, headphones or Bluetooth (never an audio module), and it goes on when the app stops or the screen goes off. `kind` is `"music"` (the card's `PDA/music/`), `"podcast"` (`PDA/podcasts/`), with up to three folders in a name, or `"app"` (the app's own folder). MP3, Opus (`.opus`, `.ogg`) and WAV; up to 1000 names; `index` from 1. `true`, or nil and why (`"not found"`, `"can't be played"`, `"not now"`, `"bad name"`). Podcasts keep their place: played again from where they stopped. The note in the launcher's title row opens Now Playing. Example: `sdk/examples/jukebox.pda`. |
| `pda.media_pause()`, `pda.media_resume()`, `pda.media_stop()`, `pda.media_skip([n])`, `pda.media_seek(ms)` | Revision 53: work the player whichever app started it; `resume`, `skip` (n songs on, -1 back, which restarts a song past its first 3 s) and `seek` give `true` or `false`. |
| `pda.media_status()` | Revision 53: `{state = "playing"/"paused"/"stopped", index, count, position, length` (ms)`, kind, name, owner` (the app's id)`, title, artist, album, track, format}`, only `state` when stopped. |
| `pda.media_tags(kind, name)` | Revision 53: `{title, artist, album, track, length` (ms)`, format` (`"mp3"`, `"opus"`, `"wav"`)`}` from the file's ID3 or Opus tags, or nil and why. |
| `pda.media_saved(kind, name)` | Revision 53: where a podcast was left in ms, `"finished"`, or nil if it was never played. Revision 74: audiobooks (`"audiobook"`, the card's `PDA/audiobooks/`, a folder a book, also for `pda.doc_list` and `pda.media_play`) keep their places too. |
| `pda.speech_voices()`, `pda.speech_open([tag])` | Revision 75: the system's voices on the card (`{"en-US", "de-DE", ...}`); loads one: none given, the user's own; `"es"`, that language's; or a whole tag. `true`, or nil and `"no voice"`, `"out of memory"` (a voice takes 2-2.5 MB: the 16 MB boards), `"damaged voice"`, `"not now"`. Only while the app is open. |
| `pda.speech_say(text, tag)`, `pda.speech_stop()`, `pda.speech_close()`, `pda.speech_queued()`, `pda.speech_speed([percent])` | Revision 75: queues a part (up to 480 bytes, best a sentence) with a number of the app's (0-32767): `true`, or nil and `"busy"` (say more at the next `speech("now", tag)`) or `"not open"`. `speech(what, tag)` is called with `"now"` as a part starts being heard, `"done"` when all is heard, `"stopped"` when the sound stopped by itself. `stop` drops what is queued; `close` gives the memory back; `speed` 50-200 sets it, no argument reads it. |
| `pda.speech_words(on)`, `pda.speech_word()` | Revision 76: after `speech_words(true)`, `speech("word", tag)` comes as the voice reaches each word; `speech_word()` gives the word heard now: the part's tag and its first and last places in the part's text (for `string.sub`), nil between parts. |
| `pda.say(text)`, `pda.say_more(text)`, `pda.say_mode()`, `pda.say_describe(on)` | Revision 77: the screen reader (Settings ▸ Comfort). `say` tells it what the app drew is or holds now (the newest wins; `say_more` adds); nothing happens while it is off. `say_mode()` is `"off"`, `"on"` or `"touch"`. After `say_describe(true)`, in touch to hear a first tap on the app's own drawing comes as `describe(x, y)`: answer with `pda.say`. The system's controls say themselves. |
| `pda.media_speed([percent])` | Revision 74: the speed of the list playing, 50 to 200 (the pitch kept), from where it is; no argument only reads it. A new list starts at 100. Returns the speed now. |
| `pda.radio_play(band [, khz])` | Revision 69: plays the radio, built in or a module (`pda.feature("radio")`). `band` is `"fm"`, `"am"`, `"sw"` or `"lw"`; frequencies are in kHz in every band (101.1 MHz is `101100`); no `khz`: where that band was last. `true`, or nil and `"no radio"` / `"bad frequency"`. It goes on after the app stops, until it or the user stops it; music and the radio take turns. |
| `pda.radio_tune(khz)`, `pda.radio_seek(dir)`, `pda.radio_step(dir)`, `pda.radio_stop()` | Revision 69: another frequency in the band playing; the next station up (`1`) or down (`-1`); one step; off. |
| `pda.radio_status()` | Revision 69: `{state = "off"/"starting"/"tuning"/"seeking"/"playing", band, khz, rssi` (dBuV)`, snr, station` (a station there)`, stereo, muted, sleep` (seconds left on the sleep timer, if one)`, pty, pi, name, text` (the station's RDS name and text, `""` until they come)`, owner}`. |
| `pda.radio_band(band)` | Revision 69: the band's lowest and highest frequency and its step, in kHz, for the user's region. |
| `pda.radio_presets()`, `pda.radio_add_preset(band, khz [, name])` | Revision 69: the user's stations (the Radio app's), `{{band, khz, name}, ...}`; adding one returns its place (from 1), or nil and `"full"` / `"no card"` / `"bad frequency"`. |
| `pda.download{url =, kind =, name = [, resume =, headers =]}` | Revision 53: fetches a big file straight to the card (`kind` `"podcast"`, `"music"` or `"app"`, as for `pda.media_play`), needing `"net": true` like `pda.fetch`. It is written to `name .. ".part"` and renamed when complete; with `resume = true` an earlier `.part` is continued (the server must allow it, else it starts again). `net(id, "progress", percent or nil)` as it comes, then `fetched(id, answer)` without a body. A network failure keeps the `.part`; an HTTP error removes it. |
| `pda.download_progress(id)` | Revision 53: bytes so far and in all (nil when the server did not say). |
| `pda.remove_document("podcast", name)` | Revision 53: deletes a podcast episode (stopping it if it plays); `true`, or nil and why. |
| `pda.play_stop()`, `pda.play_position()` | Stops it (no `played`); how far it has played in ms, or nil when nothing plays. It also stops when the app stops. |
| `pda.battery()` | Percent, or nil while unknown (no battery driver yet). |
| `pda.find_target()` | Revision 41: `file, position, text` when the user opened the app by tapping a match in Find (call it in `start`): the file's name, where in it the match is (from 1, for `string.sub`), and what was looked for. Nil when opened any other way. The manifest's `"find"` names the files. |
| `pda.title_icon(id, spec)` | Revision 42: offers icon `id` (0–3) for the launcher's title row, beside the battery and Wi-Fi: `spec = {bits = 64 hex digits or 32 bytes (16 x 16, two bytes a row, top bit leftmost), label = "its name", text = "a few characters beside it", on = true/false (drawn dark)}`. The user is asked once; `true` if it may show, `false` if not. Call it again to change it; it stays when the app stops and after a restart. `pda.title_icon(id, nil)` takes it away. The user chooses which show and on which side (launcher's Options ▸ Quick Buttons...); when the row is full, each side's icons go into one folder. Example: `sdk/examples/water.pda`. |
| `pda.title_icon_tapped()` | Revision 42: in `start`, the id of the title-row icon whose tap opened the app, or nil. |
| `pda.remind(slot, time, text)` | Revision 44: reminder `slot` (0–3; 0–63 since revision 72) rings at `time` (local, as `pda.now()`) with `text` (up to 39 bytes), also while the app is closed or the device is off: the system's alarm alert, titled with the app's name, with Snooze. Then the `reminder(slot)` callback runs, at once or after the app's next `start`. `true`, or nil and why (`"out of range or past"`, `"too many reminders"`). `pda.remind(slot)` clears it. A reminder rings once. Example: `sdk/examples/nudge.pda`. |
| `pda.reminder(slot)` | Revision 44: the time reminder `slot` is set for, or nil (none, or it rang). |
| `pda.background(minutes)` | Revision 44: run every `minutes` (at least 15) while the device is off; 0 stops. The manifest needs `"background": true`; the user is asked once. `true`, or nil and why. A run calls `start` with `pda.launch_reason() == "background"`: nothing shows, dialogs return as cancelled; do the work and call `pda.exit()` (stopped after 30 s anyway). |
| `pda.launch_reason()` | Revision 44: `"normal"`, or `"background"` in a background run. Revision 45: also `"open"` (started to open a link or file) and `"share"` (started with text sent to it): `pda.launch_text()` has it. |
| `pda.open(what)` | Revision 45: hands a link (`"mailto:ann@x.org?subject=Hi&body=..."`, `"sms:+1555..."`, `"https://..."`) or a file (a full `/sd/...` path, or a name in the app's own folder) to the app that opens it: Mail, Messages, Memo Pad, Reader, Photos, or a card app whose manifest lists it in `"opens"`; the user chooses when several can. That app starts when this one returns. `true`, `false` (the user cancelled), or nil and why (`"no app opens it"`, `"not now"` in a background run). Example: `sdk/examples/postcard.pda`. |
| `pda.share(text)` | Revision 45: offers text to the apps that take it (Send To): Memo Pad, To Do and Mail, and card apps whose manifest says `"receives": ["text"]`. Returns as `pda.open`. |
| `pda.memory()` | Revision 46: the app's Lua heap in bytes: `{total = ..., used = ..., peak = ..., largest = ...}`; `largest` is the biggest piece one allocation can get now. Garbage counts as used until collected (`collectgarbage()`). Example: `sdk/examples/room.pda`. |
| `pda.launch_text()` | Revision 45: the link, the file's full path or the text the app was started with, or nil. The same until the app stops. A file it was opened with may be read with `pda.read(path)` (and parts of it), never written. |
| `pda.qr_body()` | Revision 5: the body of the scanned code the app was opened with (a string, may be empty), or nil if it was opened normally. Readable until the app stops. |
| `pda.qr_field(key)` | Revision 5: a header field of that code, unescaped: `"KIND"`, `"TITLE"`, or your own `"X-..."` key; nil if absent. |
| `pda.module()` | Revision 7: the module plugged into the expansion connector, `{vendor, product, revision, flags, max_ma, baud, app, name, powered}`, or nil. Check `vendor` and `product` before talking to it (`docs/expansion.md` lists the known ones). |
| `pda.module_data()` | Revision 7: the module-specific bytes of its ID EEPROM (186, laid out by the module's maker) as a string, or nil. |
| `pda.i2c(addr, tx, [nrx])` | Revision 7: one transaction with a chip on the module: writes the string `tx` (may be `""`), then reads `nrx` bytes (0–256); returns them as a string (`""` when `nrx` is 0), or nil and `"no module"`, `"no answer"` or `"invalid"` (0x50, the module's ID, and the addresses of the device's own chips: on Rev 0 0x34, 0x48, 0x51). |
| `pda.uart_open([baud])`, `pda.uart_write(s)`, `pda.uart_read([max])` | Revision 7: the module's serial port. `uart_open` sets the speed (default: the module's own; it goes back when the app stops); `uart_write` returns the bytes taken; `uart_read` what arrived (`""` for nothing, up to `max`, 1024 by default). nil and `"busy"` for modules the system drives itself (Meshtastic, GPS, keyboard sled, fingerprint reader). A module powered only while its own app runs is powered by the first call until the app stops. Example: `sdk/examples/meter.pda` (the Maker module, `docs/maker.md`). |
| `pda.fetch(url \| {...})` | Revision 29: starts a web request and returns its id, or nil and why (`"denied"`, `"limit"`, `"invalid"`, `"nomem"`); the answer comes to `fetched(id, answer)`. A table may give `url`, `method` (default `"GET"`), `headers` (a table of names and values, or `"Name: value"` lines), `body` (a string, up to 256 KB), `max` (the largest body taken, default 256 KB, at most 1 MB; your Lua memory must hold it too), `redirects = false`, `cookies = false`, `raw = true` (a gzip body left packed). Addresses are `http://` or `https://`; https certificates must come from a trusted authority. Up to 4 requests and connections at once. Cookies are kept per app (lasting ones in your data folder as `.cookies`). Needs `"net": true` in the manifest. Example: `sdk/examples/fetch.pda`. |
| `pda.cancel(id)` | Revision 29: stops a request (no `fetched` comes) or closes a connection. |
| `pda.clear_cookies()` | Revision 29: forgets the app's cookies. |
| `pda.connect(host, port, [{tls=, tofu=}])` | Revision 29: opens a connection; returns its id, or nil and why. News comes to `net(id, what, error)`. `tls = true` for TLS with a trusted certificate; `tofu = true` (TLS too) for services that sign their own, such as Gemini: the first certificate seen for `host:port` is kept, and a different one later fails with `"cert_changed"`. |
| `pda.send(id, s)`, `pda.receive(id, [max])`, `pda.disconnect(id)` | Revision 29: `send` returns the bytes taken (fewer when the buffer is full: wait for `"sent"`); `receive` what arrived (`""` for nothing yet, up to `max`, 64 KB by default), or nil and `"closed"` once closed and empty; `disconnect` closes it. |
| `pda.records(kind)` | Revision 31: every record of `kind` (`"event"`, `"contact"`, `"todo"`; from revision 63 `"expense"`, a line of `expenses.csv`): a list of `{id =, changed =, sum =, private =, locked =}` in the file's order, or nil and why (`"not allowed"`, `"not found"` when there is no card, `"the file can't be read"`). `id` is the record's stable ID (iCalendar or vCard UID, the to-do's `"id"`), `changed` when it was last changed (UTC seconds, 0 if not known), `sum` a checksum of its text that changes when the record does (wherever it was changed), `locked` a private record while private records are hidden: leave it alone. Needs `"records": true` in the manifest. |
| `pda.record(kind, id)` | Revision 31: the record as text in its file's format: an iCalendar object (`BEGIN:VCALENDAR`, the zone it uses, the event and its moved dates), one vCard, or a to-do's JSON object as in `todo.json`. Or nil and why (`"not found"`, `"not allowed"`). |
| `pda.put_record(kind, text)` | Revision 31: adds the record, or replaces the one with the same ID (taken from the text; none: a new ID is given). Lines the device doesn't use (attendees, photos, `X-` lines) are kept. A replaced record moves to the end of its file. Returns the ID, or nil and why (`"invalid argument"` for text that is not one record of that kind). |
| `pda.delete_record(kind, id)` | Revision 31: deletes the record (an event with its moved dates). True, or nil and why. |
| `pda.read_records(kind, [first])` | Revision 63: the texts of every record from number `first` (1 by default) on, in `pda.records`' order (`""` for a locked one), or nil and why: one call instead of a `pda.record` for each. |
| `pda.documents(kind)` | Revision 32: the names of the files in a card folder, read only: `"map"` (`PDA/maps/`, maps made on a computer), `"book"` (`PDA/books/`) or `"track"` (`PDA/tracks/`, the GPS app's GPX tracks; needs `"tracks": true`, and the user is asked once). Not hidden files or subfolders. Revision 53 adds `"music"` (`PDA/music/`) and `"podcast"` (`PDA/podcasts/`): only MP3, Opus and WAV files, with folders in their names (up to three deep, sorted, at most 4000). Or nil and why (`"not allowed"`, `"not found"` when there is no card). |
| `pda.document_size(kind, name)` | Revision 32: the file's size in bytes, or nil and why. |
| `pda.read_document(kind, name, [offset, length])` | Revision 32: the file's bytes from `offset` (from 0; default 0), `length` of them (default: to the end, at most 1 MB); `""` at or past the end. Or nil and why (`"not found"`, `"not allowed"`, `"the file can't be read"` for a name with a folder in it). |
| `pda.save_document("book", title, text, [ext])` | Revision 30: saves `text` (up to 1 MB) as a new file in the card's `PDA/books/` for Reader, named from `title` (characters a file name can't hold become `-`, at most 63 bytes; " 2", " 3"... added when taken: nothing is replaced). `ext` is `".md"` (default) or `".txt"`. Returns the file name, or nil and why (`"no card"`, `"storage full"`, `"already exists"` when 99 are taken). |
| `pda.forget_cert(host, port)` | Revision 29: forgets the certificate kept for `host:port` (after asking the user: a changed certificate can mean someone is in the way). True if one was kept. |
| `pda.language([i])` | Revision 33: the user's `i`-th language (from 1) as a BCP 47 tag (`"de-CH"`), or nil past the end of their list (up to 4, in order; Settings ▸ Language). With no argument, the whole list as a table. There is always a first. |
| `pda.app_language()` | Revision 33: the language your app shows: one of the manifest's `"languages"`, the first the user has (also as a shorter form, `"de-CH"` → `"de"`, or one of yours that starts with theirs, `"pt"` → `"pt-BR"`), else your default. Chosen when the app starts. |
| `pda.tr(key, ...)` | Revision 33: `key`'s text in the app's language from `lang/<tag>.txt` in your package, else from your default language's file, else `key` itself. Arguments fill `{1}`..`{9}` (numbers become text). If the first argument is a whole number, `key.one`, `key.few`... is looked up first as the language's plural rules say (CLDR: English has `one`/`other`, Polish `one`/`few`/`many`, French puts 0 under `one`), then `key.other`. String files are UTF-8, up to 32 KB: `key = text` lines, `#` comment lines, spaces around `=` and at the end dropped, escapes `\n` `\t` `\\` `\{`. Keys: letters, digits, `_` and `.`. |
| `pda.feature(name)` | Revision 37: where the device has something: `"built-in"`, `"module"`, or nil when it isn't there. Names: `wifi`, `bluetooth`, `nfc`, `remote` (infrared remote control), `irbeam` (infrared beaming), `location`, `camera`, `microphone`, `speaker`, `mesh`, `cellular`, `climate`, `thermal`, `fingerprint`, `keyboard`, `serial`, `color`, `touch`, `light`, `card`, `modules` (the expansion connector); revision 38: `sound` (a buzzer), `vibrate` (a vibration motor); revision 69: `radio` (FM and AM). A feature can be there and switched off (Wi-Fi), or have no card in it. Ask for the feature, never for a module's number: some devices have it built in. |
| `pda.location()` | Revision 6: where the device is, from a built-in GPS or the GPS module. A table `{lat, lon, alt, speed, course, accuracy, sats, time, fix}` (degrees, metres, m/s, UTC seconds; `fix` is `"2d"` or `"3d"`; `alt`, `course` and `accuracy` may be nil) with a current fix; `false, heard` (satellites heard) while it searches; nil without a GPS. The first call turns it on until the app stops; call it from `timer()`, once a second. Example: `sdk/examples/where.pda`. |

### Games

Revision 66 (`docs/games.md`; the guide's "Making a game"). Maps and tilesets are Tiled's JSON files
(`.tmj`, `.tsj`), made in Almanac Studio or in Tiled. Names are as for pictures: `"pkg:level1.tmj"` in
your package, or a file in your folder. Positions (x, y, columns, rows) count from 0 as pixels do;
frames are Tiled's tile numbers (from 0); layers and objects count from 1. Everything loaded goes when
the app stops.

| Call | What it does |
|---|---|
| `pda.load_image(name)` | A PNG kept whole for drawing many times: its id, or nil and why. Colours are matched to the panel's (an ordered dither); a black-and-white screen shows its brightness dithered; pixels less than half opaque are not drawn. |
| `pda.image_size(id)`, `pda.free_image(id)` | Its width and height; letting it go. |
| `pda.draw_image(id, x, y, [sx, sy, w, h, [flip]])` | Draws the picture, or its part `sx, sy, w x h`, with its top left at `x, y`. `flip`: `"x"` mirrored, `"y"` upside down, `"t"` Tiled's diagonal flip (with `"x"` a quarter turn clockwise), or a tile number with Tiled's flip bits. |
| `pda.load_sheet(name, [frame_w, frame_h])` | A sprite sheet: a Tiled tileset (`.tsj`: the picture cut into frames, its animations, collision boxes and properties) or a PNG cut into `frame_w x frame_h` frames. Its id, or nil and why. |
| `pda.sheet_info(id)` | `{frame_w, frame_h, frames, cols, anims, image}`. |
| `pda.draw_frame(id, frame, x, y, [flip])` | Draws a frame (from 0) with its top left at `x, y`; `flip` as above. |
| `pda.anim(id, name)`, `pda.anim_frame(id, anim, ms, [loop])`, `pda.anim_ms(id, anim)` | An animation by name (the `name` property of the tile Tiled keeps it on), or nil; the frame it shows `ms` after it began (looping unless `loop` is false: then it holds its last frame); its whole length. |
| `pda.frame_box(id, frame)` | The frame's collision box from its top left: `x, y, w, h` (the first rectangle drawn in Tiled's collision editor, else the whole frame). |
| `pda.frame_prop(id, frame, key)` | A frame's property: a string, number, true/false, or nil. Tiled's class reads as `"class"`. |
| `pda.load_map(name)` | A Tiled map (`.tmj`, orthogonal; tile layers as arrays or base64 with zlib or gzip, object and image layers, groups; tilesets in the map or `.tsj` files beside it). Its id, or nil and why. |
| `pda.map_info(id)`, `pda.free_map(id)` | `{cols, rows, tile_w, tile_h, w, h, layers, objects}` (`w`, `h` in pixels); letting it go. |
| `pda.draw_map(id, cam_x, cam_y, [which, x, y, w, h])` | Draws the map with its point `cam_x, cam_y` at the view's top left; the view is the app area unless given. `which`: `"below"` (the default: every visible layer without the property `above`), `"above"` (those with `above` true, drawn after your sprites: treetops), or one layer (number or name). Object layers draw their visible tile objects; animated tiles move by themselves. |
| `pda.map_layer(id, name)`, `pda.show_layer(id, layer, [shown])` | A layer's number by name (or nil); showing or hiding it. |
| `pda.tile(id, layer, col, row)`, `pda.set_tile(id, layer, col, row, tile)` | The tile there (Tiled's global id with its flip bits `pda.FLIP_X`, `pda.FLIP_Y`, `pda.TURN`; 0 none); changing it (a door opening). |
| `pda.tile_prop(id, tile, key)`, `pda.map_prop(id, key)`, `pda.object_prop(id, object, key)` | Properties of a tile, the map, an object. |
| `pda.objects(id, [what])` | The objects of the object layers as a list of `{name, type, x, y, w, h, tile, id, layer, visible, index}`; with `what`, those whose name or class (type) it is. `x, y` is the top left, also for tile objects. |
| `pda.set_object(id, index, x, y, [visible])` | Moves an object, or hides it (`false`: a coin picked up). |
| `pda.solid(id, x, y)` | Whether the map's pixel is solid: a tile with the property `solid` true, or on a layer named `collision`. Tiles with `platform` true stop only what falls onto them. |
| `pda.move(id, box, dx, dy)` | Moves `box` (`{x=, y=, w=, h=}`, changed in place) `dx` across then `dy` down, stopping against solid tiles. Returns `{left, right, top, bottom}`, true for the sides that met one; `bottom` also when it rests on the ground without falling. |
| `pda.path(id, from_col, from_row, to_col, to_row, [diagonal])` | A way through tiles that are not solid: a list of `{col, row}` after the start up to the end (at most 256), or nil when there is none. |
| `pda.camera(id, x, y, cam_x, cam_y, [view_w, view_h])` | Where the camera goes to keep `x, y` in the middle third of the view, kept inside the map: `cam_x, cam_y`. `id` nil: no map, no limits. |
| `pda.frames(fps)` | Calls `frame(dt, n)` `fps` times a second (1-60; 0 stops). While frames run the device stays on, and the buttons that open apps, a phone's number keys and Back are the game's. |
| `pda.pad()`, `pda.held(name)` | The buttons held now: `{up, down, left, right, a, b, start}`. The arrows are also a phone's 2, 4, 6, 8 and a PDA's first two app buttons; A is OK, 5 or the fourth app button; B is Back, 0 or the third; Start is # or *. |
| `pda.pen()` | Where the pen is while it is down: `x, y`, else nil. |
| `pda.borrow_keys(name, ...)` | Revision 73: borrows buttons the system keeps while the app is open: `"app"` (a PDA's four front buttons, a phone's three shortcut keys), `"soft"` (a phone's soft keys), `"numbers"` (its 0-9, * and #), or single keys (`"app1"`, `"soft2"`, `"5"`, `"*"`). They arrive at `key(name)` and `key_up(name)` with those names and do nothing else; none given back. Returns the list of keys lent (those the device has). A table of names works too. Given back when the app closes; a dialog it opens has the keys as usual. Power, Home, the volume keys, OK, Back, Call and End are never lent. |
| `pda.keys_held()` | Revision 73: `{name = true}` for the arrows and borrowed keys held now. |
| `pda.tune(voice, notes, [loop])`, `pda.tune_stop([voice])`, `pda.tune_playing(voice)` | Plays music written as text on voice 0 (music) or 1-2 (effects): notes `C D E F G A B` with `#`/`+` or `-`, a length after them (1, 2, 4, 8, 16, 32; `.` adds half), `R` a rest, `O4` the octave (1-7), `<` `>` one down or up, `L8` the length of notes without one, `T120` the tempo, `V12` the loudness (0-15). With a speaker the voices play together; on a buzzer one at a time, effects first. Silent when sounds are off. A mistake in the notes is an error. |
| `pda.save_game(slot, text)`, `pda.load_game(slot)`, `pda.saved(slot)` | Saved games in slots 0-9 (up to 16 KB of text each, written whole or not at all; `nil` deletes); reading one back (nil when empty); when it was saved. |
| `pda.add_score(table, name, score, [lower_is_better])`, `pda.scores(table)` | High-score tables of the ten best (`table`: letters, digits, `-`, `_`): the new score's place (1-10) or nil; the list of `{name, score, when}`, best first. |
| `pda.particles(x, y, count, style)` | Throws `count` sparks from `x, y`: `style = {speed, angle, spread, gravity, life, size, color}` (pixels a second, degrees with 0 to the right and 90 up, degrees either side, pixels a second each second, ms, 1-4 pixels, a colour). |
| `pda.step_particles(dt)`, `pda.draw_particles([cam_x, cam_y])`, `pda.clear_particles()` | Moves them on by `dt` ms (returns how many are left); draws them with the camera taken off. Up to 256 at once. |

**Scenes** (`sdk/lua/scene.lua`, copied into the package; Almanac Studio's game starters have it): a
title, levels and a game over as files `scenes/<name>.lua`, each returning a table of the app's callbacks
plus `enter(...)` and `leave(to)`. `main.lua` ends `return require("scene").app{first = "title"}` (the
app's own callbacks in that table come first); `scene.go(name, ...)` starts another (frames stopped and
controls cleared, then its `enter`, the controls drawn and its `draw`), `scene.back()` the one before,
`scene.name()`, `scene.forget()`, and `scene.data`, a table they share. Almanac Studio's Run ▸ Run from
Scene starts at another scene by putting `scene_start.lua` into the copy it installs (`tests/ui/scenestart.txt`). Examples: the test games
`tests/ui/game/hopper.pda` and `tests/ui/game/scenes.pda` (`tests/ui/scenes.txt`).

## The sandbox

Available: the Lua base library, `string`, `table`, `math`, `utf8`, `coroutine`, and
`os.time()` / `os.clock()`. Not available: `io`, `debug`, `package`, the rest of `os`,
`dofile`, `loadfile`, `string.dump`, and precompiled (binary) chunks. `load` takes source
text only. `require(name)` loads `name.lua` from the package (`a.b` is `a/b.lua`) once.
`__gc` metamethods are refused (the OS cannot interrupt a finalizer); use `stop()` or
`<close>` variables to clean up.

An app cannot crash the device. The app is stopped, with an **App Error** alert giving
the reason, and the device returns to the launcher, if it:

- raises an error that it does not catch (the first line of the message is shown; the
  full traceback goes to the log);
- runs for more than **5 seconds** without returning to the OS ("not responding");
- uses more memory than the app heap: **2 MB** on the device (in PSRAM) and in the
  simulator (`--lua-heap KB` to try less);
- recurses too deeply (about 10,000 Lua levels, or 50 nested calls through C functions
  such as `pcall`, `string.gsub` callbacks or coroutines).

Each run of an app starts with a fresh Lua state: globals do not survive a restart, so
keep anything that matters in files.

<!-- ANCHOR_END: reference -->
## C API

`include/pda.h` declares the same functions for native code (`pda_text`, `pda_ctl_add`,
`pda_file_write`, ...), with events delivered as `pda_event_t` to the app's `event`
callback. Revision 3's controls are `PDA_CTL_REPEAT` .. `PDA_CTL_BITMAP` with
`pda_ctl_set_range`, `pda_ctl_set_date` / `get_date`, `pda_ctl_table` (a cell callback),
`pda_ctl_gadget` (a draw callback), `pda_ctl_link_scroll`, `pda_ctl_set_bitmap` and
`pda_ctl_set_tab`. Revision 4 adds memory for native apps: `pda_malloc`, `pda_realloc`
and `pda_free` (zeroed, 8-byte aligned blocks, all released when the app stops).
Revision 5 adds scanned codes: `pda_qr_body(out, cap)` and `pda_qr_field(key, out, cap)`
(each returns the whole length, or -1; with cap 0 just the length).
Revision 6 adds the location: `pda_location(&loc)` fills a `pda_location_t` (whole
numbers: degrees x 10^7, cm, cm/s, hundredths of a degree, decimetres; `PDA_LOC_*` flags)
and returns 1 with a fix, 0 while searching, `PDA_E_NOENT` without a GPS module
(`docs/gps.md`).
Revision 7 adds expansion modules: `pda_module_info(&m)` (a 64-byte `pda_module_t`),
`pda_module_data(out, cap)`, `pda_module_uart_open(baud)`, `pda_module_uart_write`,
`pda_module_uart_read`, `pda_module_i2c(addr, tx, ntx, rx, nrx)`, the event
`PDA_EVT_MODULE` (`id`: `PDA_MODULE_READY`, `_REMOVED`, `_INT`, `_DATA`) and the error
`PDA_E_BUSY` (`docs/maker.md`).
Revision 8 adds control styles: `pda_ctl_set_style(id, PDA_STYLE_*)` (each kind's own
values, the bit styles combined with `|`), the field flags `PDA_CTL_F_PASSWORD` and
`PDA_CTL_F_NUMBER`, check lists (`pda_ctl_set_checked` / `pda_ctl_get_checked`), icon
buttons through `pda_ctl_set_bitmap`, and dialogs: `pda_prompt`, `pda_choose`,
`pda_progress_open` / `_set` / `_close` and `pda_status`.
Revision 9 adds charts (`PDA_CTL_CHART`, values by `pda_ctl_set_data`, the scale by
`pda_ctl_set_range` with min == max for automatic), system icons (`PDA_CTL_ICON`,
`pda_ctl_set_value(id, PDA_ICON_*)`), month calendars (`PDA_CTL_MONTH`: `pda_ctl_set_date`
/ `get_date`, marked days by `pda_ctl_set_checked(id, day - 1, on)`, value = the day
chosen or 0 when the month changed), keypads (`PDA_CTL_KEYPAD`, they post
`PDA_EVT_CHAR`), and the styles `PDA_STYLE_LABEL_BADGE` / `_RULE` / `_RULE_DOTTED` /
`_GROUP` / `_DIGITS`, `PDA_STYLE_FIELD_SEARCH`, `PDA_STYLE_LIST_DETAILS`,
`PDA_STYLE_CHART_*` and `PDA_STYLE_KEYPAD_*`.
Revision 10 adds ink pads (`PDA_CTL_SKETCH`, `pda_ctl_get_bitmap`, `pda_ctl_set_bitmap` to
set or with NULL clear the ink), `pda_bitmap_save_png`, and the styles
`PDA_STYLE_BUTTON_HOLD`, `PDA_STYLE_PROGRESS_GAUGE` / `_DOTS`, `PDA_STYLE_SLIDER_STARS`,
`PDA_STYLE_LIST_GRID` / `_OUTLINE` (folds through `pda_ctl_set_checked`),
`PDA_STYLE_FIELD_COMBO` (choices by `pda_ctl_set_items` on the field),
`PDA_STYLE_TABS_TOOLBAR` and `PDA_STYLE_TABS_SWATCH`, and `PDA_STYLE_SKETCH_SIGN`.
Revision 11 adds the scroll pane: `PDA_CTL_PANE` (`PDA_STYLE_PANE_FRAME`), and
`pda_ctl_set_pane(id, pane, x, y)` to put a control in it at x, y of its content (add the
control at 0, 0 first, so its height is not cut to the screen's).
Revision 13 adds `pda_prompt_number(title, label, &value, min, max)` and the styles
`PDA_STYLE_LABEL_MIDDLE`, `PDA_STYLE_LIST_ICONS`, `PDA_STYLE_POPUP_BUTTON`,
`PDA_STYLE_FIELD_SUGGEST` (choices by `pda_ctl_set_items` on the field) / `_VIEW`,
`PDA_STYLE_STEPPER_INLINE` / `_WHEEL` / `_PAGES`, `PDA_STYLE_PROGRESS_METER` / `_BUSY`,
`PDA_STYLE_SLIDER_HEARTS` / `_ROUND`, `PDA_STYLE_TABS_SEGMENT` / `_BOTTOM` and
`PDA_STYLE_SCROLL_ARROWS`.
Revision 14 adds the clipboard, `pda_clipboard_set(text, len)` and
`pda_clipboard_get(buf, size)` (returns the whole length; `(NULL, 0)` asks it). With no
change to the API, fields gained text selection (drag across it, or tap a word twice),
one step of Undo (Undo again puts it back), the Edit menu and working shortcut letters;
since 2026-12-09, several steps of Undo and a Redo, still with no change to the API.
Revision 15 adds row menus: `pda_ctl_set_row_menu(id, items, count)` on a list or table
and the event `PDA_EVT_ROW_MENU` (`id`, `value` the row, `key` the item, `x` a table's
column; all from 0).
Revision 16 adds dragging rows: the list style `PDA_STYLE_LIST_REORDER` and the event
`PDA_EVT_ROW_MOVED` (`id`, `value` the row it was, `key` the row it should be; from 0).
Revision 18 adds `pda_notify()` (the notification list). Revision 71 adds
`pda_notify_sound(title, text, sound)`: the same, with the app's notification sound (`sound` NULL or
`""` for its default, a name from its manifest's `"sounds"`, a built-in one, or `"none"`); and
`pda_sound(PDA_SOUND_MESSAGE)` from an app now plays its notification sound.
Revision 19 adds settings pages: `pda_setting_int(key)` (a switch 0/1, a choice's index
from 0, a number), `pda_setting_text(key, out, cap)` (text, or a choice's name),
`pda_setting_set_int`, `pda_setting_set_text` and `pda_settings_open()`; the page is the
manifest's `"settings"` (above).
Revision 20 adds read-only summaries of the built-in apps' data: `pda_agenda()`,
`pda_todos()`, `pda_unread()`, `pda_forecast()`, `pda_power_history()`,
`pda_power_source()` and `pda_home_place()` with their structures (`pda_agenda_item_t`,
`pda_todo_item_t`, `pda_unread_t`, `pda_forecast_t`, `pda_power_event_t`, `pda_place_t`).
Temperatures are tenths of a degree C (`PDA_WX_NONE` when missing), times local as
`pda_time()`; lists come back in the caller's array.
Revision 21 adds cryptography: `pda_random_bytes()`, `pda_sha256()`, `pda_hmac_sha256()`,
`pda_pbkdf2_sha256()`, `pda_aes_gcm_seal()` / `pda_aes_gcm_open()` (AES-256-GCM, 12-byte
IV, 16-byte tag; open gives the new `PDA_E_AUTH` when anything was changed or the key is
wrong) and `pda_wipe()`. The system's own code, the same everywhere, so data sealed in the
simulator opens on the device.
Revision 22 adds styled text views: `PDA_CTL_TEXTVIEW` (`PDA_STYLE_TEXTVIEW_FRAME`),
`pda_ctl_set_long_text(id, text)` (copied, up to `PDA_LONG_TEXT_MAX`), the control event
with `value` = the tapped link's number (1..) and `pda_ctl_get_link(id, n, buf, cap)` for
its target; `pda_ctl_find(id, text, dir, &count)` for text views and fields, and
`pda_find_bar(id)`. `pda_ctl_get_value` / `set_value` are the scroll in pixels.
Holding the pen still on a field or a text view needs no code either (2026-12-17): a field
offers Select Word, Select All, Cut, Copy and Paste as they apply (never a password field's),
a text view Copy Text, Copy Code (a sign-in code found in it) and Select Text....
Revision 23 adds QR codes: `PDA_CTL_QR` (styles `PDA_STYLE_QR_LOW` / `_QUARTILE` /
`_HIGH`, default medium), its text through `pda_ctl_set_long_text()` (up to
`PDA_QR_MAX` bytes; the code is made at once, about 4 KB of the app heap), its size in
modules from `pda_ctl_get_value()`; and `pda_pick_symbol()`, the symbol picker (returns
the character, or 0). Revision 70 adds `pda_ctl_set_qr_bytes(id, data, len)`: the same
control's contents as any bytes, zeros too (a binary code, such as Matrix's verification
code); `pda_ctl_set_long_text()` stops at the first zero.
Revision 24 adds picture views: `PDA_CTL_PICTURE` (`PDA_STYLE_PICTURE_PLAIN`,
`PDA_STYLE_PICTURE_FRAME`), `pda_ctl_set_picture(id, name)` (a PNG or baseline JPEG from
the app's folder, or `"pkg:path"` in its package; NULL empties it), `pda_picture_size()`,
the zoom as the control's value (percent, 0 = fitted), and the error `PDA_E_FORMAT` for a
file the call cannot read.
Revision 25 adds column titles for tables, `pda_ctl_set_heads(id, heads)` (borrowed,
one per column; NULL: none), with `pda_ctl_set_sort()` / `pda_ctl_get_sort()` and the
event `PDA_EVT_SORT` (value = the column, key = 1 from the end); `PDA_STYLE_LIST_MULTI`
(several rows chosen: `pda_ctl_get_checked(id, -1)` counts them, `pda_ctl_set_checked(id,
-1, on)` sets all); tree views (`PDA_STYLE_LIST_OUTLINE | PDA_STYLE_LIST_ICONS`); path
bars (`PDA_STYLE_TABS_PATH`); and `pda_ctl_set_hint()` for fields.
Revision 26 adds the duration selector `PDA_CTL_DURATION` and the countdown
`PDA_CTL_COUNTDOWN` (value = seconds, up to `PDA_DURATION_MAX`; styles
`PDA_STYLE_DURATION_SECONDS`, `PDA_STYLE_COUNTDOWN_UP`, `PDA_STYLE_COUNTDOWN_DIGITS`),
`pda_ctl_set_running()` / `pda_ctl_get_running()`, the dialog `pda_prompt_duration()`,
and week strips (`PDA_STYLE_MONTH_WEEK`: marks 0..6 by place in the week; the arrows send
value 0).
Revision 27 adds two-sided screens: `PDA_CTL_SPLIT` (value = the side shown, 2 when side
by side; Back sends value 0; styles `PDA_STYLE_SPLIT_ONE` and `PDA_STYLE_SPLIT_BOTH`),
`pda_ctl_set_side()` and `pda_ctl_get_side()`.
Revision 29 adds the network: `pda_http_request(&req)` (a `pda_http_request_t`: url,
method, headers, body, max_bytes, `PDA_HTTP_F_*` flags) returns an id; `PDA_EVT_NET`
with `key` `PDA_NET_DONE` and `value` the status (or a `PDA_NET_E_*` error) follows; then
`pda_http_answer`, `pda_http_body`, `pda_http_header`, `pda_http_url`, and
`pda_http_close` to free it. Connections: `pda_net_open(host, port, PDA_NET_F_TLS |
PDA_NET_F_TOFU)`, `pda_net_write`, `pda_net_read`, `pda_net_close`, with `PDA_EVT_NET`
keys `PDA_NET_OPEN`, `_DATA`, `_SENT`, `_CLOSED`; `pda_net_forget_cert`,
`pda_http_clear_cookies`, and the error `PDA_E_DENIED` (no `"net": true`, or the user
said no).
Revision 30 adds `pda_save_document(PDA_DOC_BOOK, title, ".md" or ".txt", data, len,
saved, cap)`: a new file in the card's `PDA/books/` for Reader, named from the title, the
name used in `saved`; never replacing one.
Revision 31 adds the built-in apps' records for sync apps: `pda_records(kind, out, max)`
(`pda_rec_info_t`: ID, change time, checksum, `PDA_REC_F_PRIVATE` / `_LOCKED` / `_BIG`),
`pda_record_get`, `pda_record_put`, `pda_record_delete`, kinds `PDA_REC_EVENT`,
`PDA_REC_CONTACT`, `PDA_REC_TODO`, and the manifest's `"records": true` (asked once; else
`PDA_E_DENIED`).
Revision 32 adds reading the card's document folders, a part at a time:
`pda_doc_list(kind, index, name, cap)`, `pda_doc_size`, `pda_doc_read(kind, name, offset,
buf, cap)` for `PDA_DOC_BOOK`, `PDA_DOC_MAP` (`PDA/maps/`) and `PDA_DOC_TRACK`
(`PDA/tracks/`; the manifest's `"tracks": true`, asked once), and `pda_file_read_at` for
the app's own files.
Revision 33 adds languages: `pda_language(i, buf, len)` (the user's list),
`pda_app_language(buf, len)` and `pda_tr(key, buf, len, args)` (text from the package's
`lang/<tag>.txt`, `args` NULL-ended), `PDA_LANG_TAG_MAX`, and the manifest's
`"languages"` and `"names"`. All text, in every call, is UTF-8.
Revision 34 adds `pda_ctl_set_words(id, on)`: word suggestions and spelling correction
(Settings ▸ Words) on (the default) or off for one field.
Revision 35 adds text-view markup (no new functions): `: `, `:: `, `::: ` indented lines
whose wrapped lines hang (poetry), a line ending in `\` breaking the line, and spans
closed by `}`: `{r|...}` the emphasis colour (red in colour, plain in mono), `{s|...}`
small raised text, `{1|...}` `{2|...}` `{3|...}` marks (yellow, green, cyan behind the
text in colour; underline, box, dotted underline in mono). Escape `{` and `}` in plain
text with `\`. Revision 36 adds `pda_file_append(name, data, len)`,
`pda_file_write_at(name, offset, data, len)` and `pda_file_rename(from, to)` for files
too big to write whole (Lua `pda.append`, `pda.write_at`, `pda.rename`).
Revision 37 adds `pda_feature(PDA_FEAT_...)`, which answers `PDA_HERE_NO`,
`PDA_HERE_BUILTIN` or `PDA_HERE_MODULE`, and `PDA_EVT_FEATURE` (`id`: the feature, `value`:
where it is now) when that changes.
Revision 38 adds `pda_sound(PDA_SOUND_...)` (`NONE`, `KEY`, `MESSAGE`, `ALARM`) and the features
`PDA_FEAT_SOUND` and `PDA_FEAT_VIBRATE`.
Revision 17 adds `pda_body_font()` (Large text in Settings; multi-line fields and text
lists without a font follow it by themselves).
Native apps (`include/pda_native.h`) register with `PDA_APP(start, event, stop)` and
reach these functions through a table the system passes in; `sdk/native/` has the build
files and `sdk/templates/c` a new app. `PDA_API_VERSION` changes only when something
incompatible changes; additions bump `PDA_API_REVISION`.
Revision 39 adds `pda_choose_find` (it returns `PDA_CHOSE_NONE` or `PDA_CHOSE_OTHER` besides an
item), `pda_stay_awake`, and the microphone: `pda_mic_open`, `pda_mic_read`, `pda_mic_level`,
`pda_mic_close` and `PDA_EVT_MIC` (the manifest's `"mic": true`, asked once).
Revision 40 adds `pda_format_time` (`PDA_FMT_*`) and `pda_time_style` (`PDA_TS_*`, `PDA_ORDER_*`):
times and dates the way the user chose to write them.
Revision 41 adds `pda_find_target` (`pda_find_target_t`) and the manifest's `"find"`: the Find
button in an app's own files.
Revision 42 adds icons in the launcher's title row: `pda_title_icon_set`, `pda_title_icon_clear`
and `pda_title_icon_tapped` (`pda_title_icon_t`); the user is asked once.
Revision 43 adds text-view markup (no new functions): `{i|...}` italic (slanted), and a block
whose text starts with `{c|` (after its mark, as in `# {c|Title}`) centred line by line. Older
systems show both as plain text.
Revision 44 adds reminders and background runs: `pda_reminder_set`, `pda_reminder_get`
(`PDA_REMINDERS`, `PDA_EVT_REMINDER`; revision 72: `PDA_REMINDERS_MAX`, 64 per app), `pda_background_every` (the manifest's `"background":
true`, asked once) and `pda_launch_reason` (`PDA_LAUNCH_*`).
Revision 45 adds opening things in other apps: `pda_open` (a link or a file, to the app that
opens it), `pda_share` (text, to the apps that take it), `pda_launch_text` and
`PDA_LAUNCH_OPEN` / `PDA_LAUNCH_SHARE`; the manifest's `"opens"` and `"receives"`.
Revision 46 adds `pda_memory` (`pda_memory_t`: total, used, peak and largest, in bytes): for a C
or Rust app, `pda_malloc`'s memory and the app heap it grows into.
Revision 47 adds pictures for the app's own drawing: `pda_picture_decode` (a PNG or JPEG as
shades of grey fitted to a box) and `pda_gray` (draws them dithered).
Revision 48 keeps logs and crash reports on the card (`PDA/logs/`): `pda_log` lines go to
`<id>.log`, a crash to `<id>.crash.txt`; `pda_crash_report` lets a runtime of the app's own (a
Rust panic handler) write one, and `pda_last_crash` gives the app its last report once.
Revision 49 plays sounds: `pda_play` (a WAV file on the speaker, `PDA_EVT_PLAYED` at its end),
`pda_play_stop` and `pda_play_position`.
Revision 50 talks to Bluetooth LE devices: `pda_ble_scan`, `pda_ble_devices`, `pda_ble_connect`,
`pda_ble_disconnect`, `pda_ble_read`, `pda_ble_write`, `pda_ble_subscribe` and `pda_ble_value`,
answering in `PDA_EVT_BLE` (the manifest's `"bluetooth": true`, asked once).
Revision 51 adds glance cards: `pda_glance_set` (the app's card, two short lines) and
`pda_glances` (all of them, `PDA_E_DENIED` when the user has turned glance cards off).
Revision 52 adds `pda_time_utc` (UTC seconds, for login codes and servers' times; Lua's
`os.time()` has always given them).
Revision 53 plays music and podcasts in the background: `pda_media_play` (a list of MP3, Opus or WAV
files from `PDA_DOC_MUSIC`, `PDA_DOC_PODCAST` or the app's folder), `pda_media_pause`, `_resume`,
`_stop`, `_skip`, `_seek`, `_status`, `_tags`, `_saved_position`, news in `PDA_EVT_MEDIA`;
`pda_http_download` (a big file to the card, `PDA_NET_PROGRESS`, `pda_http_progress`, resuming) and
`pda_doc_remove` (podcasts). `pda_doc_list` lists `PDA_DOC_MUSIC` and `PDA_DOC_PODCAST` with folders.
Revision 66 is for games (`docs/games.md`): pictures kept whole (`pda_image_load`, `_size`, `_draw`
with `PDA_DRAW_FLIP_X`/`_Y`/`_TURN`, `_free`), sprite sheets from Tiled tilesets or a PNG
(`pda_sheet_load`, `_info`, `_draw`, `_anim`, `_anim_frame`, `_anim_ms`, `_box`, `_int`, `_text`), Tiled
maps (`pda_map_load`, `_info`, `_free`, `_layer`, `_layer_show`, `_draw` with `PDA_MAP_BELOW`/`_ABOVE`,
`_tile`, `_set_tile`, `_tile_int`, `_tile_text`, `_int`, `_text`, `_object`, `_find`, `_object_set`),
collisions (`pda_map_solid`, `pda_map_move` with `pda_box_t` and `PDA_HIT_*`), paths (`pda_map_path`),
the camera (`pda_camera_follow`), frames (`pda_game_frames`, `PDA_EVT_FRAME`: x = ms since the last,
value = the count), held buttons (`pda_game_pad`, `PDA_PAD_*`; `pda_game_pen`), tunes
(`pda_tune_play`, `_stop`, `_playing`), saved games (`pda_game_save`, `_load`, `_saved`), high scores
(`pda_scores_add`, `_get`) and particles (`pda_particles_emit`, `_step`, `_draw`, `_count`, `_clear`).
Revision 65 adds places for the keys of a device without a touch screen: `pda_key_spots(spots, count)`
(`pda_key_spot_t`: a rectangle, `cols` and `rows` of a grid, `PDA_SPOT_F_*`), `pda_key_spot_get`,
`pda_key_spot_go` and `PDA_EVT_SPOT` (id = the place, value = its cell or -1: on a control).
Revision 64 adds `pda_app_key(out)` (Lua `pda.app_key()`): 32 bytes of the app's own, the same each
time on this device, made from a secret in its internal memory, to seal what should not be read off
the card.
Revision 63 adds Expenses' records: `PDA_REC_EXPENSE` (Lua `"expense"`) for `pda_records` and the
other record calls, one line of `expenses.csv` each (`id,date,category,amount,payment,vendor,note`;
leave the ID out to add one), for budget apps; no change times, never private. And
`pda_records_read(kind, first, out, cap)` (Lua `pda.read_records(kind, [first])`): many records'
texts at once, each ended by a `'\0'`, without the file being read again for each.
Revision 62 adds date ranges: `PDA_CTL_DATE_RANGE` (made with `pda_ctl_add`),
`pda_ctl_set_date_range(id, first, last, max_days)`, `pda_ctl_get_date_range`,
`pda_prompt_date_range` (the picker alone) and two helpers on YYYYMMDD dates, `pda_date_add` and
`pda_days_between`.
Revision 61 adds rich-text fields: `PDA_CTL_F_RICH` for `pda_ctl_field`, `pda_field_format(id,
PDA_FMT_BOLD | _ITALIC | _STRIKE | _CODE | _HEADING | _LIST | _QUOTE)` (one at a time) and
`pda_field_formats` (what is at the cursor).
Revision 60 adds field checks: `pda_ctl_set_check(id, PDA_CHECK_REQUIRED | _NUMBER | _LENGTH |
_EMAIL, min, max)`, `pda_ctl_set_problem` (the app's own message), `pda_ctl_get_problem` and
`pda_form_check`; no events.
Revision 59 adds folding sections: `pda_ctl_section` (`PDA_CTL_SECTION`, `PDA_SECTION_OPEN`,
`PDA_SECTION_ALONE`, title borrowed), `pda_section_open`, `_is_open`, `_set_note` and
`pda_section_head_height`; controls join with `pda_ctl_set_tab(control, section_id, 0)`; news in
`PDA_EVT_CONTROL` (value 1 opened, 0 closed).
Revision 58 adds step-by-step pages: `pda_ctl_steps` (`PDA_CTL_STEPS`, titles borrowed),
`pda_steps_go`, `_current`, `_set_ready` and `_body`; controls join a step with `pda_ctl_set_tab`;
news in `PDA_EVT_CONTROL` (value = the step shown, key = `PDA_STEP_NEXT`, `_BACK` or `_DONE`).
Revision 57 adds token fields: `pda_ctl_tokens` (`PDA_CTL_TOKENS`), `pda_tokens_add` / `_get` /
`_remove` / `_clear` / `_count`, suggestions through `pda_ctl_set_items` and a hint through
`pda_ctl_set_hint`; news in `PDA_EVT_CONTROL`, one event per change (value = the token's index, key =
`PDA_TOK_ADDED`, `_REMOVED` or `_CHOSEN`).
Revision 56 adds day timelines: `pda_ctl_timeline` (`PDA_CTL_TIMELINE`, flags `PDA_TL_NOW`,
`PDA_TL_MOVE`), `pda_timeline_add` / `_set` / `_get` (item flags `PDA_TL_MARK`, `PDA_TL_FIXED`),
`_remove`, `_clear`, `_count`, `_choose`, `_chosen` and `_scroll`; news in `PDA_EVT_CONTROL` (value =
the item or -1, x = a minute, key = `PDA_TL_TAPPED`, `_CHOSEN`, `_MOVED` or `_RESIZED`).
Revision 55 adds editable grids: `pda_ctl_grid` (`PDA_CTL_GRID`), `pda_grid_set` / `_get`,
`pda_grid_set_rows`, `pda_grid_rows`, `pda_grid_insert_row`, `pda_grid_delete_row`,
`pda_grid_set_cursor` / `_get_cursor` and `pda_grid_lock_column`; news in `PDA_EVT_CONTROL` (value
= row, x = column, key 1 when the user changed the cell), `pda_ctl_set_heads` for sorting titles.
Revision 54 adds short messages with an action such as Undo: `pda_toast(message, action, ms)` returns
an id, and `PDA_EVT_TOAST` (id, value 1 if the action was tapped, else 0) and `PDA_EVT_REDRAW` follow.
