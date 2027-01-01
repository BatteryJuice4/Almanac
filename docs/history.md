# Almanac: roadmap and history

Moved word for word from `CLAUDE.md` §7 on 2026-12-21 (it had grown to 1,400 lines). New work is added at
the end of "Current focus" below. The rules found here are gathered in `CLAUDE.md` §7.

## Roadmap (in this order)

Each phase lists what "done" means. Check boxes as they are completed.

### Current focus (agreed with the user 2026-11-22) — start here after a restart
Phases 0–8 are done in the simulator as far as they can go without the parts (their
hardware checks wait for the parts). Phase 4c (OS gaps) and Phase 4d (six new apps) are
done in the simulator. **Next, in this order (user, 2026-11-22, updated 2026-11-24):**
1. ~~Planned item 1 below:~~ the Pico Plus 2 W / Rev 1 build with PSRAM. **Done
   2026-11-24** (untested on hardware), then the app heap moved to PSRAM too.
2. **Phase 11: desktop companion app** (now). Record IDs and change times done
   2026-11-24; the Qt 6 app's first version (view and edit a card or folder) done
   2026-11-24 on Linux; two-way sync, backup/restore, installing apps and firmware
   done 2026-11-24; Bluetooth LE sync (PDA Link) done 2026-11-24 (tested against the
   simulator); import/export done 2026-11-24; Windows/macOS builds on CI done
   2026-12-01. Left: a sync test on all three systems by a person (Phase 11's "done when").
3. **Planned item 2 below:** Date Book and Address read records from the card. **Done
   2026-11-24** in the simulator (untested on hardware).
4. **Mail app (user, 2026-12-05), before more module work:** IMAP/SMTP over TLS on the
   device, several accounts, plain text, read/write/reply/forward, background checking,
   one `.eml` file per message on the card; Desktop/phone sync of the same folders later.
   Design and build order in `docs/mail.md` (`docs/decisions.md` 2026-12-05).
   **Done in the simulator 2026-12-05** (steps 1–5): `os/mime.c`, `os/mail_store.c`,
   `hal_net_*` (sim: OpenSSL, or the fake server `sim/mail_fake.c`), `os/mail.c` +
   `os/mail_acct.c`, the app `apps/mail`; `tests/unit/test_{mime,mail_store,mail}.c`,
   `tests/ui/mail.txt`. Step 6 written 2026-12-05 (untested on hardware): `port/rp2350/radio_net.c`
   (lwIP raw TCP + mbedTLS 3.6, STARTTLS, a net task on core 1, PSRAM buffers),
   `port/rp2350/net_tls.c` + Mozilla's roots `assets/gen/ca_roots.c` (`tools/mkcaroots.py`),
   checked on the PC by `tests/unit/test_tls.c`. Step 7 (checking while off) waits for
   Phase 2.
5. **Terminal app (user, 2026-12-05), before the camera module:** Local command line,
   Serial (Maker module), Telnet, SSH; width switchable (40/60/80 columns). Design and
   build order in `docs/terminal.md`. **Step 1 done in the simulator 2026-12-05:**
   `os/vt.c` (VT100/xterm emulator, `tests/unit/test_vt.c`), the `term` font,
   `apps/terminal` (Local: `term_shell.c`, card only; Serial: the Maker module 0x0009),
   `sim/serial_fake.c`, `tests/ui/terminal.txt`; text and background colours.
   **Step 2, Telnet, done in the simulator 2026-12-05:** `os/telnet.c`
   (`tests/unit/test_telnet.c`), the Hosts list and editor (`term_hosts.c`, hosts in
   `/flash/term.json`), `term_net.c`, the fake BBS `sim/telnet_fake.c` (`bbs.test`),
   `tests/ui/telnet.txt`. **Step 3, SSH, done in the simulator 2026-12-05:** libssh2
   1.11.1 (submodule `third_party/libssh2`, BSD-3, user's choice; mbedTLS back end, our
   port `firmware/ssh/`), `term_ssh.c` (questions asked in the terminal, host keys in
   `/flash/ssh/known_hosts`), SSH keys (`term_keys.c`: made on the device or imported from
   the card), `tests/ui/sshkeys.txt` and `tests/ssh/sshd_test.sh` (a local sshd; ctest
   `ssh.sshd`). No Ed25519. The mbedTLS pool is 320 KB and mutex-locked (shared with
   Mail). SSH keepalives (60 s) added 2026-12-05. Untested on hardware. Also 2026-12-05:
   Reader reads EPUB and HTML books (`docs/reader.md`). Then the camera module (item 6).
6. **Expansion modules (user, 2026-12-01), in the order of `docs/modules.md`:**
   ~~environment sensors~~ (**done 2026-12-01** in the simulator: the Air app), then
   **now: the camera module + QR codes** (decisions taken 2026-12-05, `docs/decisions.md`;
   QR spec `docs/qr.md`; link `docs/camera.md`; app installs by QR later). **Done in the
   simulator 2026-12-05:** the link and session (`os/cam_proto.c`, `os/camera.c`), the
   fake module `sim/camera_fake.c` (test pictures and scripted codes), `os/qr.c` (kinds,
   `WIFI:`/`MECARD:`/`ALMANAC:` parsers, parts; the module decodes, so no decoder on the
   PDA), the confirmations and actions `os/qr_act.c` (Wi-Fi, contact, event, to-do,
   memo, expense, installed apps through `pda.h` revision 5 `pda_qr_body`/`pda_qr_field`
   and the manifest's `"qr"`), the **Camera** app (`apps/camera`, photos as JPEG in
   `PDA/photos/`) and the **Photos** viewer (`apps/photos`, TJpgDec in
   `third_party/tjpgd`, `os/jpeg.c`); tests `tests/unit/test_{qr,cam_proto,jpeg}.c`,
   `tests/ui/{camera,photos}.txt`. Untested on hardware; the module's firmware was
   written 2026-12-08 (below). The Rust SDK has revision 5 too (`pda::qr_body`/`qr_field`, 2026-12-06).
   The EEPROM flag "power only while its app runs" (bit 4, `EXP_FLAG_APP_POWER`,
   `exp_app_starting/stopped`; the camera has it) and Wi-Fi remembering up to 8 networks
   (`os/net.c`, `/flash/wifi.json`, Wi-Fi ▸ Remembered Networks..., `tests/ui/wifinets.txt`,
   `tests/unit/test_net.c`) done 2026-12-06. **GPS done in the simulator 2026-12-06**
   (u-blox MAX-M10S, NMEA, no module MCU; `docs/gps.md`, `docs/decisions.md`): `os/nmea.c`,
   GPX tracks in `PDA/tracks/` (`os/gpx.c`, new `hal_fs_truncate`), the service `os/gps.c`
   (records in the background, `exp_keep_on`, survives a restart; turning off while
   recording **dozes**, `hal_power_doze`), the **GPS** app (`apps/gps`), `pda.h` revision 6
   `pda_location()` / Lua `pda.location()` (example `sdk/examples/where.pda`), the fake
   module `sim/gps_fake.c`; tests `tests/unit/test_{nmea,gpx}.c`, `tests/ui/gps.txt`.
   The Rust SDK has revision 6 too (`pda::location`, its `tests/where.pda`). Untested on
   hardware. **Keyboard sled done in the simulator 2026-12-06** (WCH CH32V003, USB HID
   boot reports over the UART into `os/hidkey.c`, a 39-key thumb QWERTY, no app;
   `docs/keyboard.md`): the link `os/kbd_proto.c`, the service `os/kbd.c` (SLEEP before
   turning off; the next key wakes the PDA through the module INT and is not typed; a lost
   release is let go after 800 ms, `hidkey_report_resent`), the sled's firmware
   `modules/keyboard/` (its logic in `src/`, shared with the fake `sim/kbd_fake.c`; the chip
   code `ch32v003/` compiles: xPack riscv-none-elf-gcc 15.2.0 in `../toolchains/`, ch32fun in
   `../ch32fun`, 4.1 KB of 16 KB flash; `modules/keyboard/README.md`); tests
   `tests/unit/test_kbd.c`, `tests/ui/kbdsled.txt`. Untested on hardware. **Audio module +
   Voice Memo done in the simulator 2026-12-06** (user: both the audio module (product
   0x0006, XIAO ESP32S3 + I2S mic + MAX98357A) and the camera module's mic; WAV IMA ADPCM
   16 kHz in `PDA/voice/`; memos link recordings; `docs/audio.md`): `os/adpcm.c`,
   `os/wav.c` (new `HAL_FS_UPDATE` open mode), the link `os/aud_proto.c` (camera frames,
   types 0x10-0x1F/0x90-0x9F), the service `os/audio.c`, the app `apps/voice` (memo links
   `voice_link.c`; Memo Pad's Record/Play Voice Note), the module's logic
   `modules/audio/src/audmod.c` shared with `sim/audio_fake.c`, its ESP-IDF firmware
   `modules/audio/esp32s3/` (compiles with ESP-IDF 5.5.6, 2026-12-08); tests
   `tests/unit/test_audio.c`, `tests/ui/voice.txt`. Untested on hardware. **Maker module
   + the module API for apps done in the simulator 2026-12-06** (user: the API for any
   module, I2C chips with no MCU, Meter as a Lua package; `docs/maker.md`): `pda.h`
   revision 7 (`pda_module_info/data/uart_*/i2c`, `PDA_EVT_MODULE`, `PDA_E_BUSY`; Lua
   `pda.module()`, `pda.i2c()`, `pda.uart_*`, the `module(what)` callback; UART refused for
   Meshtastic/GPS/keyboard, I2C refuses the PDA's own addresses, the first call powers a
   bit-4 module for the app: `exp_app_hold`), the module-specific ID data
   (`exp_id_set_data`, `tools/mkmodid.py --maker`), ADS1115 at 0x49 + TCA9534 at 0x20
   (`sim/maker_fake.c`, script `maker volts|pin`), **Meter** (`sdk/examples/meter.pda`,
   its driver `maker.lua`: Volts, Chart + CSV log, Pins), the guide's "Expansion modules"
   chapter, script `filehas`; tests `tests/unit/test_module.c`, `tests/ui/meter.txt`.
   The Rust SDK has revision 7 too (`pda::module`, its `tests/modtest.pda`). Untested on
   hardware. **Thermal camera done in the simulator 2026-12-06** (user: MLX90640 55°, an
   RP2350 on the module; product 0x0007; `docs/thermal.md`): the link `os/therm_proto.c`
   (two parts a frame, each ACKed), the session `os/thermal.c`, the module's logic
   `modules/thermal/src/` shared with `sim/thermal_fake.c`, its firmware
   `modules/thermal/rp2350/` (XIAO RP2350 + Melexis's library `third_party/mlx90640-library`,
   Apache-2.0, module only; compiles: 50.6 KB), the **Thermal** app (`apps/thermal`: PNG +
   CSV in `PDA/thermal/`, new `os/png_write.c`); tests `tests/unit/test_thermal.c`,
   `tests/ui/thermal.txt`. Untested on hardware. **Fingerprint reader + device lock done
   in the simulator 2026-12-06** (user: R503-type reader that matches prints itself, no
   MCU on the module; also a lock at power-on; product 0x0008; `docs/fingerprint.md`): the
   protocol `os/fp_proto.c`, the service `os/fprint.c`, the lock screen `os/lock.c`
   (Security ▸ Lock: At power-on; Fingerprints page), a finger answers any password
   question (`priv_unlock`, `ui_prompt_secret_hook`); **the password always works**; only
   the reader the fingers were added to is trusted (a secret in its notepad, `fp.pair`,
   2026-12-12); fake `sim/fprint_fake.c`; tests `tests/unit/test_fprint.c`, `tests/ui/fingerprint.txt`.
   Untested on hardware. **Cellular module + Messages done in the simulator 2026-12-07**
   (SMS only, a SIMCom A7670 Cat-1 modem driven by AT commands, no module MCU; product
   0x000A; choices confirmed by the user 2026-12-07, `docs/decisions.md`; `docs/cellular.md`):
   `os/sms_pdu.c` (3GPP SMS coding), the service `os/cell.c` (texts kept on the SIM until
   saved to `PDA/sms/messages.jsonl`, long texts joined, the modem left on while the PDA
   is off when Cellular is on: `exp_keep_on_from_boot`; buffers in `hal_cell_area()`),
   the app `apps/messages` (names and New's recipients from Address Book), the fake modem `sim/cell_fake.c`; tests
   `tests/unit/test_{sms,cell}.c`, `tests/ui/messages.txt`. Untested on hardware. All the
   modules in `docs/modules.md` are now done in the simulator. **The camera module's own
   firmware written and compiled 2026-12-08** (`modules/camera/`, README there): its link
   logic `modules/camera/src/cammod.c` (shared with `sim/camera_fake.c`, tested by
   `tests/unit/test_cammod.c`), the ESP-IDF 5.5.6 project `modules/camera/esp32s3/`
   (esp32-camera 2.2.0, quirc as the submodule `third_party/quirc`, the PDM microphone
   answering the audio link). The audio module's firmware compiles too. ESP-IDF lives on
   the laptop's main disk (`~/esp`, ESP32-S3 tools only). Untested on hardware.
7. **Weather app** (user, 2026-12-01; choices 2026-12-07, `docs/decisions.md`;
   `docs/weather.md`). **Done in the simulator 2026-12-08:** MET Norway or the US NWS (no
   key; asked on first run, a setting in Weather ▸ Preferences and Settings ▸ App Settings),
   OpenWeatherMap / Pirate Weather with the user's own key; the home city, another default
   city, or the GPS module's position. `os/http.c` (HTTPS GET), `os/wx.c` (parsers),
   `os/wx_city.c`, `os/weather.c` (service, MET Norway's caching rules, the last forecast in
   `PDA/.cache/weather.json`), `apps/weather`, `sim/weather_fake.c`; tests
   `tests/unit/test_{http,wx}.c`, `tests/ui/weather.txt`. Untested on hardware. The
   sensor module's app is Air. **Alerts, hours and indoor readings added 2026-12-08**
   (user): the NWS's and MET Norway's alerts (MetAlerts, Norway only) and Pirate
   Weather's, on the status line with their text; a day's hours (tap a day); the
   Environment Sensor module's temperature and humidity (`env_open_basic`, CO2 sensor off).
8. **More UI elements for app makers (user, 2026-12-08),** in four tiers, each one
   added-only `pda.h` revision. **Tier 1 done in the simulator 2026-12-08 (revision 8):**
   control styles through one call, `pda_ctl_set_style` (button default/square/small/
   icon, segmented push buttons, radio and switch check boxes, arrow repeat buttons,
   boxed fields, check lists and two-column lists, wrapped/heading/reversed labels,
   vertical/ticked/valued sliders, segmented and **chomp** progress bars), password and
   number fields, and dialogs `pda_prompt`, `pda_choose`, `pda_progress_*`, `pda_status`;
   Lua `style = "..."` and `pda.style/checked/prompt/choose/progress_*/status`; example
   `sdk/examples/styles.pda`, `tests/ui/styles.txt`; `docs/decisions.md` 2026-12-08.
   Rust SDK and Studio's form designer for Tier 1 done 2026-12-08 (their repos).
   **Tier 2 done in the simulator 2026-12-08 (revision 9):** charts (line/bar/dots/
   spark, `pda_ctl_set_data`), month calendars with marked days, keypads (digits/phone/
   hex, typing into the focused field), 24 original system icons (`assets/icons/`,
   `tools/iconconv.py`), label badge/divider/group box/seven-segment digits, search
   fields, detail lists; `ui/form_more.c`, `sdk/examples/widgets.pda`,
   `tests/ui/widgets.txt`. The Rust SDK (`tests/widgets.pda`, the same pictures) and
   Studio's designer have revision 9 too (2026-12-08).
   **Tier 3 done in the simulator 2026-12-08 (revision 10):** ink pads (`PDA_CTL_SKETCH`,
   `pda_ctl_get_bitmap`, `pda_bitmap_save_png`), hold buttons, gauges, page dots, star
   ratings, icon grids, outlines, combo fields, toolbars, colour/pattern swatches;
   `sdk/examples/toolkit.pda`, `tests/ui/toolkit.txt`. The Rust SDK (`tests/toolkit.pda`,
   the same pictures) and Studio's designer have revision 10 too (2026-12-08).
   **Tier 4 done in the simulator 2026-12-08 (revision 11):** the scroll pane
   (`PDA_CTL_PANE`, `pda_ctl_set_pane`, Lua `pane = id`; widgets keep screen rectangles
   that move as it scrolls, clipped to its view), `sdk/examples/longpage.pda`,
   `tests/ui/longpage.txt`. The Rust SDK (`tests/longpage.pda`, the same pictures) and
   Studio's designer (panes scrolled with the mouse wheel) have revision 11 too
   (2026-12-08). All four tiers are done. **Revision 12 (user, 2026-12-08): 256 controls
   at once** (32 before; every tab and pane counts), their tables in PSRAM
   (`hal_ctl_area()`, static SRAM -4.6 KB). **Tier 5 done in the simulator 2026-12-08
   (revision 13, user's choice of the items left over):** list icons, button popups,
   suggesting fields, text views, inline/wheel/page steppers, meters, busy bars, heart and
   dot ratings, segmented and bottom tabs, arrow scroll bars, middle-cut labels, and
   `pda_prompt_number`; `sdk/examples/extras.pda`, `tests/ui/extras.txt`. The Rust SDK
   (`tests/extras.pda`, the same pictures) and Studio's designer have revision 13 too.
9. **Next (user, 2026-12-08; `docs/decisions.md`), in this order:** UI: clipboard,
   selection and undo in fields (Edit menus, command stroke, Ctrl+letter), row menus (tap
   and hold), drag to reorder, larger text, a notification list; then **Files** (built
   in); then card apps in the new repo `../Almanac-Apps`: Today and Power Log first, then
   Password Keeper, Journal, Flashcards, Sky, **Cards** (Solitaire and Spider Solitaire,
   more card games later; it replaces the "patience game") and an original number puzzle. New `pda.h` revisions: a
   read-only summary API for card apps and an OS crypto API (PBKDF2, AES-256-GCM).
   **Added by the user 2026-12-08, after the notification list and before Files:** apps'
   settings pages in Settings ▸ App Settings (card apps describe theirs in the manifest; a copy in
   the app if it wants; plan in `docs/decisions.md`).
   **Editing done in the simulator 2026-12-08 (revision 14):** selection, clipboard and
   one-step undo in every field, the OS's Edit menu, the command stroke and Ctrl+letter
   running menu shortcuts (`ui/edit.c`, `pda_clipboard_set/get`, Lua `pda.clipboard`;
   `tests/ui/editing.txt`). **Row menus done in the simulator 2026-12-08 (revision 15):**
   hold a list or table row for its menu (`UI_F_HOLD`, `EVT_ROW_HOLD`, `ui_row_menu`;
   `pda_ctl_set_row_menu`, `PDA_EVT_ROW_MENU`, Lua `row_menu`); Beam and Delete on Memo
   Pad, To Do and Address rows; `sdk/examples/rows.pda`, `tests/ui/rowmenu.txt`. The Rust
   SDK (revisions 14 and 15, `tests/{cliptest,rows}.pda`) and Studio's designer (row
   menus) have them too. **Dragging rows done in the simulator 2026-12-08 (revision 16):**
   a grip on `"reorder"` lists carries a row (`UI_S_LIST_REORDER`, `EVT_ROW_MOVED`,
   `PDA_EVT_ROW_MOVED`, Lua `row_moved`); `tests/ui/reorder.txt`; the Rust SDK and Studio
   have it too. **Large text done in the simulator 2026-12-08 (revision 17):** Settings ▸
   Large text, the large font for multi-line fields, text lists, Memo/To Do/Address lists
   and Reader (`ui_font_body()`, `pda_body_font`); `tests/ui/largetext.txt`. **The
   notification list done in the simulator 2026-12-08 (revision 18):** missed alarms,
   texts, mail, mesh messages, weather alerts and card apps' (`pda_notify`), a bell on the
   silkscreen, the list `apps/notify`, kept in `/flash/notify.json` (`os/notify.c`);
   `tests/ui/notify.txt`. Then (user, 2026-12-08): clearing on opening as a system-wide
   choice and per app (`/flash/notifyset.json`, `tests/ui/notifyset.txt`), and weather
   alerts in the background while on, off by default (`os/wxwatch.c`,
   `tests/ui/wxwatch.txt`); the settings store holds 64 keys now. Then waking from off
   for background work (Phase 2 below, 2026-12-08). **Apps' settings pages done in the
   simulator 2026-12-08 (revision 19):** Settings ▸ App Settings lists built-in pages
   (`os_app_t.settings`: Mail, Weather) and card apps' pages from the manifest's
   `"settings"` (`os/appset.c`; `pda_setting_*`, `pda_settings_open`, Lua `pda.setting`,
   `pda.set_setting`, `pda.settings_page`); `sdk/examples/greeter.pda`,
   `tests/ui/appsettings.txt`. The Rust SDK (`pda::settings`, its `tests/settest.pda`)
   and Studio (Check Package reads the page with the device's parser; 4 KB manifests)
   have revision 19 too. **Files done in the simulator 2026-12-08** (`apps/files`: the
   card's folders, open in the app that keeps a file (`os_app_t.open_file`: Memo Pad,
   Reader, Photos) or as text, New Folder, Rename, Copy/Cut/Paste, Delete, Info, sort,
   hidden files; `tests/ui/files.txt`). **Summaries for card apps done in the simulator
   2026-12-08 (revision 20):** `pda_agenda`, `pda_todos`, `pda_unread`, `pda_forecast`,
   `pda_power_history`, `pda_power_source`, `pda_home_place` (`os/pda_summary.c`; Lua
   `pda.agenda` ...), the power history `os/powerlog.c` (`/flash/powerlog.bin`);
   `tests/ui/summary.txt`, `tests/unit/test_powerlog.c`. **Today and Power Log done
   2026-12-09** in the new local repo `../Almanac-Apps` (Lua; `os` submodule; its
   `tests/run.sh` reuses `$PDA_SIM_BUILD`; on GitHub since 2026-12-09). **Cryptography
   done in the simulator 2026-12-09 (revision 21):** PBKDF2, AES-256-GCM, random bytes,
   SHA-256/HMAC (`os/crypto.c`, our own code; `pda_pbkdf2_sha256`, `pda_aes_gcm_*`, Lua
   `pda.pbkdf2/encrypt/decrypt`); `tests/unit/test_crypto.c`, `tests/ui/crypto.txt`.
   **Password Keeper done 2026-12-09** as **Passwords** in `../Almanac-Apps` (Lua; vault
   format in its `main.lua`, `tools/vault.py` opens it on a PC); writing it found that
   `pda.clear_controls()` dropped the app's menus (fixed, `tests/ui/clearmenu.txt`).
   **Journal, Flashcards and Sky done 2026-12-09** there too (Journal: Markdown pages
   by date; Flashcards: Leitner boxes, Anki's plain-text decks; Sky: sun and moon from
   the Almanac's formulas, checked against NOAA's and 2026's eclipses; later also against
   PyEphem). **Cards and Tens done 2026-12-09** there too (Cards: Solitaire and Spider,
   numbered deals, undo, kept games, a game module per card game; Tens: our own number
   puzzle, paths of digits adding up to ten). Item 9 is done.
   **Item 10's first UI set, as three revisions (2026-12-09):** revision 22 done in the
   simulator: styled text views (`PDA_CTL_TEXTVIEW`, light Markdown with links,
   `ui/rich.c`), `pda_ctl_find` (views and fields) and the OS find bar `pda_find_bar`;
   `sdk/examples/help.pda`, `tests/ui/textview.txt`. Revision 23 done in the simulator:
   QR codes (`PDA_CTL_QR`, our own encoder `os/qrenc.c`, read back by quirc in
   `tests/unit/test_qrenc.c`) and the symbol picker (`pda_pick_symbol`, Edit ▸
   Symbols...); `sdk/examples/qrcode.pda`, `tests/ui/qrcode.txt`. Revision 24 done in the
   simulator: picture views (`PDA_CTL_PICTURE`, Lua `pda.picture`, zoom buttons and
   dragging, `pkg:` names for an app's own art), our own PNG reader `os/png.c`
   (`tests/unit/test_png.c`, vectors by `tools/mkpngvec.py`) and `PDA_E_FORMAT`;
   `sdk/examples/pictures.pda`, `tests/ui/pictures.txt`. The Rust SDK (`tests/{help,
   qrcode,pictures}.pda`, the same pictures) and Studio's designer (text views, QR codes,
   pictures) have revisions 22-24 too (2026-12-09). **Revision 25 done in the simulator
   2026-12-09:** sortable table columns (`pda_ctl_set_heads`, `PDA_EVT_SORT`), several rows
   chosen (`PDA_STYLE_LIST_MULTI`, row -1 in `pda_ctl_set/get_checked`), tree views
   (outline + icons), path bars (`PDA_STYLE_TABS_PATH`) and field hints
   (`pda_ctl_set_hint`); `sdk/examples/browse.pda`, `tests/ui/browse.txt`. The Rust SDK
   (`tests/browse.pda`, the same pictures) and Studio's designer have it too.
   **Revision 26 done in the simulator 2026-12-09:** duration selectors and the duration
   picker (`PDA_CTL_DURATION`, `pda_prompt_duration`, `ui_pick_duration`), countdowns and
   stopwatches (`PDA_CTL_COUNTDOWN`, `pda_ctl_set_running`; kept by the clock, redrawn
   each second through the app's timeout) and week strips (`PDA_STYLE_MONTH_WEEK`);
   `sdk/examples/timers.pda`, `tests/ui/timers.txt`. The Rust SDK (`tests/timers.pda`,
   the same pictures) and Studio's designer have it too.
   **Revision 27 done in the simulator 2026-12-09:** two-sided screens (`PDA_CTL_SPLIT`,
   `pda_ctl_set_side`/`get_side`): side by side from 320 pixels, else one side at a time
   with a Back bar; `sdk/examples/birds.pda`, `tests/ui/{birds,birdswide}.txt`. The Rust
   SDK (`tests/birds.pda`, the same pictures on both panels) and Studio's designer have
   it too. **Revision 28 done in the simulator 2026-12-09:** keyboard focus (Tab and
   Shift+Tab move a dotted ring through the controls, Enter/Space works them, arrows
   choose; `pda_ctl_get_focus`, Lua `pda.get_focus`); `sdk/examples/order.pda`,
   `tests/ui/order.txt`. The Rust SDK (`ctl::focused`, `tests/order.pda`, the same
   pictures) and Studio's designer (Show Tab Order, Earlier/Later in Tab Order) have it
   too. **Multi-step undo done in the simulator 2026-12-09:** a history of changes per
   field in PSRAM, Edit ▸ Redo (/Z), Ctrl+Z / Ctrl+Shift+Z; no `pda.h` change
   (`tests/ui/undo.txt`). Item 10's UI set is done. **App options in the launcher done
   in the simulator 2026-12-09** (user): hold an icon for Info, Category..., Settings...,
   Delete... (card apps) and a Stop item only while the app's background work runs
   (`os_app_t.bg_label/bg_stop`: GPS, Mail, Messages, Weather); `tests/ui/launcherhold.txt`.
   **Macros done in the simulator 2026-12-09** (user; format agreed the same day,
   `docs/decisions.md`): records the user's taps and typing and replays them, steps kept
   by meaning (app, control, row, menu, text; raw strokes only as a fallback) in plain
   text files in `PDA/macros/` (`os/macro_fmt.c`, the service `os/macro.c` hooked into
   `os_sys_handle`, the app `apps/macros`, a Stop mark on the silkscreen while recording);
   `tests/unit/test_macro.c`, `tests/ui/macros.txt`. **Beaming card apps** from the
   launcher's hold menu (Beam...) done in the simulator 2026-12-09 (user's choices: beam
   kind `app` with a plain file list, beams up to 256 KB in PSRAM, replace after asking
   with both versions; `os/beam_app.c`, `docs/beam.md`, `tests/ui/beamapp.txt`).
   **The network API for card apps done in the simulator 2026-12-09 (revision 29;**
   user's choices: start + event, a TLS connections API for Gemini with trust on first
   use, `"net": true` plus asking once, http:// allowed): `os/appnet.c`, `os/http.c`'s
   `http_request`, `os/cookie.c`, `os/gzip.c`, `hal_net_cert`; Lua `pda.fetch`/`connect`;
   `sdk/examples/fetch.pda`, `docs/network.md`, `sim/web_fake.c`, `tests/ui/network.txt`.
   **Revision 30 (user, 2026-12-09):** `pda_save_document` saves a copy for another app,
   so far a book for Reader in `PDA/books/` (Lua `pda.save_document`; Fetch's Save for
   Reader; `tests/ui/savedoc.txt`, `tests/unit/test_doc.c`). The simulator's `web serve`
   gives apps' tests their own pages. **Browser done 2026-12-09** in `../Almanac-Apps`
   (Rust, its first native app; the Rust SDK as its submodule `rust/`): web pages as text
   by our own HTML converter, Gemini, bookmarks, history, Find, Save for Reader, parts for
   long pages, characters no font draws mapped to ASCII (stage 1e). Untested on hardware.
   **New card apps are written in Rust** (user, 2026-12-09; the Lua apps stay Lua), code
   they share in crates in `../Almanac-Apps/crates/` (`webtext`: HTML, Gemtext, feeds).
   **Feeds done 2026-12-09** there (RSS and Atom as text, a site's feed found from its
   page, new items, Save for Reader, a settings page). Untested on hardware.
   **Revision 31 done in the simulator 2026-12-09** (user's choice: a card app plus a new
   API): the built-in apps' records for card apps, listed, read, replaced or added, and
   deleted by UID with a checksum each (`pda_records`, `pda_record_get/put/delete`;
   `os/pda_records.c`, manifest `"records": true` plus asking once, `/flash/recperm.txt`;
   Lua `pda.records` ...; `tests/ui/records.txt`). The Rust SDK (`pda::records`) and
   Studio (App Details' Records box, Check Package) have it too. Card apps' requests take
   methods of up to 15 letters (PROPFIND). The simulator's fake CalDAV/CardDAV server
   `dav.test` (`sim/dav_fake.c`, script `dav ...`). **DAV Sync done 2026-12-09** in
   `../Almanac-Apps` (Rust, `crates/dav`): Date Book, To Do and Address with a CalDAV and
   CardDAV server, both copies kept on a conflict. Untested on hardware.
   **Revision 32 done in the simulator 2026-12-09** (user's choice: shared folders): card
   apps list, size and read in parts the card's maps (`PDA/maps/`) and GPS tracks
   (`PDA/tracks/`, manifest `"tracks": true` plus asking once, `/flash/trackperm.txt`)
   and their own files (`pda_doc_list/size/read`, `pda_file_read_at`; `os/pda_docread.c`;
   Lua `pda.documents` ...; `tests/ui/docread.txt`); the launcher's Info lists three or
   more permissions behind Change.... The Rust SDK (`fs::documents`, `read_document`,
   `read_at`) and Studio (App Details' Tracks box) have it too. **Maps done 2026-12-10**
   in `../Almanac-Apps` (Rust, `crates/omap`; user's choices: vector maps made on a PC by
   its `tools/mkmap.py` from OpenStreetMap `.osm`/`.osm.pbf`, drawn by the device; GPS
   position, tracks, places and search, measuring). Writing it found that a dialog's
   typing reached the app as news of its own control 1 and could crash the OS (fixed,
   `tests/ui/promptid.txt`). Untested on hardware.
   **Dictionary done 2026-12-10** there too (Rust, `crates/dict`: a WordNet made into our
   own file on a PC by its `tools/mkdict.py` from WN-LMF XML, such as Open English
   WordNet; read in parts from the app's own folder with `pda_file_read_at`). Untested on
   hardware.
   **Habits done 2026-12-10** there too (Rust, `crates/habitbook`: habits due on days of
   the week, ticked off by day on a week strip, streaks that rest days don't break, a
   month's details; plain-text files in its own folder). Untested on hardware.
   **Sheets done 2026-12-10** there too (Rust, `crates/sheetcalc`: CSV files as
   spreadsheets in its own folder, formulas worked out when shown and saved as typed,
   rows and columns inserted, deleted and sorted with the formulas following). Untested
   on hardware.
   **Recipes done 2026-12-10** there too (Rust, `crates/recipebook`: Markdown recipes in
   its own folder, quantities scaled by servings, a shopping list added to To Do through
   the records API). Untested on hardware.
   **Chess, Mines and Mancala done 2026-12-10** there too (Rust; `crates/chessrules`: every
   rule, notation, an alpha-beta engine checked by the published perft counts;
   `crates/minefield`: numbered deals, a safe first tap; `crates/sowing`: the six-pit game
   and an engine). Their speed on the device is unknown. Untested on hardware.
   **Clock timers done in the simulator 2026-12-10:** Timers (8 named countdowns), Watch
   (stopwatch, laps) and Focus (work/break) views in the Clock, switched from its title
   row; a third alarm slot `ALARM_TIMER` (OK only, no Snooze), `/flash/timers.json`
   (`apps/clock/clock_timer.c`, `clock_views.c`; `tests/unit/test_clock_timer.c`,
   `tests/ui/{clocktimers,clockwatch}.txt`; `docs/decisions.md`). Untested on hardware.
   **Calculator modes done in the simulator 2026-12-10:** Sci (expressions with
   functions, degrees by default), RPN (four-level stack) and Prog (8-64 bits, four bases,
   bit operations) beside Basic, switched from the title row (`apps/calc/calc_modes.c`;
   `tests/unit/test_calc.c`, `tests/ui/calcmodes.txt`; `docs/decisions.md`). Untested on
   hardware. **Terminal's fish-like local shell done in the simulator 2026-12-10:**
   suggestions, Tab lists and colours as you type (faint text in `os/vt.c`), and a
   fish-like language (`apps/terminal/term_lang.c`: lists, `(command)`, if/while/for,
   functions, pipes, `> FILE`, scripts in `PDA/scripts/`; `tests/unit/test_tshell.c`,
   `tests/ui/termfish.txt`; `docs/terminal.md`). Untested on hardware. Item 10's built-ins
   are done; left of item 10: "Someday" only.
10. **After item 9 (user, 2026-12-08; `docs/decisions.md`), in this order:**
   - **UI elements** (each set an added-only `pda.h` revision): styled text view (links),
     find bar, zoomable image view, QR code display (our own encoder), symbol picker;
     sortable table columns, multi-select with batch actions, tree view, path bar, field
     hints; duration picker and countdown, week strip, two-pane layout, keyboard focus
     (Tab/arrows), multi-step undo.
   - ~~**Network API for card apps**~~ (done 2026-12-09, `pda.h` revision 29): HTTPS
     GET/POST, headers, redirects, size limit, gzip (`os/inflate.c`), per-app cookies,
     `"net": true` in the manifest; connections for Gemini.
   - **Card apps** (`../Almanac-Apps`): ~~**Browser**~~ (done 2026-12-09) in Rust (text HTML: headings, lists,
     links, tables as text, no CSS or JavaScript; bookmarks, history, find, save to
     Reader; later forms and images on request; **Gemini** `gemini://` too; our own
     parser), ~~Feeds (RSS/Atom)~~ (done 2026-12-09, Rust), ~~CalDAV/CardDAV sync~~ (DAV Sync, done 2026-12-09, Rust), ~~Offline Maps~~ (Maps, done 2026-12-10, Rust:
     OSM data on the card, GPS), ~~Dictionary (WordNet)~~ (done 2026-12-10, Rust), ~~Habits~~ (done 2026-12-10, Rust), ~~Sheets (CSV)~~ (done 2026-12-10, Rust), ~~Recipes~~ (done 2026-12-10, Rust), games: ~~chess, a
     mine-finding puzzle, mancala~~ (Chess, Mines, Mancala, done 2026-12-10, Rust).
   - **Built in:** ~~**Clock gains timers**~~ (done 2026-12-10: several named countdowns, a
     stopwatch, a work/break focus timer; not a separate app); ~~Calculator gains scientific, RPN and
     programmer modes~~ (done 2026-12-10). ~~**Terminal's local shell, fish-like**~~ (done 2026-12-10; user, 2026-12-08): suggestions
     as you type from history and completions (shown dim after the cursor, → accepts),
     Tab completing commands, options and paths with a list when several match, colour
     for valid/unknown commands; and **scripting** in a fish-like language (variables with
     `set`, `if`/`else`/`end`, `for ... in`, `while`, `function`, `(command)`
     substitution, `and`/`or`/`not`, pipes between built-in commands, `.fish`-style
     scripts on the card run by name). Our own code: fish is GPL-2.0, only its behaviour
     is followed (§9).
   - **Someday:** a graphical browser with images and JavaScript.
11. **Unicode and languages (user, 2026-12-10; `docs/unicode.md`, `docs/decisions.md`):**
   UTF-8 text with Latin letters first (Greek and Cyrillic next), a ranked language list
   in Settings, `pda.h` revision 33 (`pda_language`, `pda_app_language`, `pda_tr`,
   string files `lang/<tag>.txt`), manifest `"languages"` and `"names"`. In stages 1a-1e,
   then 2. Then the **Bible** card app (`../Almanac-Apps/docs/bible.md`: KJV, WEB, BSB, and
   any translation a user copies in, converted on the device).
   **Stages 1a and 1b done in the simulator 2026-12-10** (`ui/utf8.c`, fonts by code point
   ranges with accents built by `tools/fontconv.py`, `tests/ui/unicode.txt`). **Stage 1d's
   OS side done in the simulator 2026-12-10 (revision 33):** `os/lang.c` (known languages,
   matching, CLDR plurals, string files), Settings ▸ Language (`apps/language`; Settings'
   last row is now "More:"), the manifest keys read by `os/pkg.c`, Lua `pda.language`,
   `pda.app_language`, `pda.tr`; `sdk/examples/fruit.pda`, `tests/ui/language.txt`. **The
   Rust SDK (`pda::lang`, its `tests/fruit.txt`: the same pictures) and Studio (App Details'
   Languages and Names, Check Package reading the string files, Add String Files) done
   2026-12-10:** stage 1d is done. **Stage 1c done in the simulator 2026-12-10:** typing
   and editing accented letters (the keyboard's "àé" page and hold menu, accent strokes,
   AltGr dead keys, fields on whole characters; `ui/accent.c`, `tests/ui/accents.txt`).
   **Stage 1e done in the simulator 2026-12-10:** searching and sorting that ignore case
   and accents (`ui/textcmp.c`), the Terminal's cells holding code points, Reader and Mail
   showing text as written, the Apps repo's `webtext` keeping what the fonts draw
   (`tests/ui/{searching,termtext}.txt`). **Stage 2 done in the simulator 2026-12-10:**
   Greek and Cyrillic glyphs in every font (look-alikes shared with Latin, accented
   letters built by `tools/fontconv.py`; +22 KB flash), seven more languages in
   Settings with their plurals (`tests/ui/alphabets.txt`). **Greek and Cyrillic keyboard
   pages done in the simulator 2026-12-10** (from the "àé" page; holding a letter for
   tonos forms and the other Cyrillic languages' letters; `tests/ui/alphakbd.txt`), and
   the Apps repo's map and dictionary files moved to UTF-8 (version 2 of each, version 1
   still read). **Greek and Cyrillic handwriting done in the simulator 2026-12-10:** a
   letter set per alphabet in `ui/stroke.c`, offered by the user's languages with a switch
   in the writing area, accent strokes on them (`tests/ui/writealpha.txt`; 4.8 KB flash).
   **Word suggestions and spelling correction done in the simulator 2026-12-10** (user:
   each with its own switch; plan and build in `docs/words.md`): word lists in our own
   format (`tools/mkwords.py`, `os/words.c`), English built in from SCOWL (544 KB flash,
   `assets/words/en.words`), other languages' `.words` files on the card in PSRAM
   (`hal_words_area()`), the user's words in `PDA/words/mine.txt`; the rest of the likeliest
   word after the cursor in every field (→ or a tap), corrections on a word's end with
   Backspace to undo, learning, help for close handwriting calls; Settings ▸ Words
   (`apps/words`; setting `words`), `pda.h` revision 34 `pda_ctl_set_words` (Lua
   `words = false`); `tests/unit/test_words.c`, `tests/ui/words.txt`. Untested on
   hardware. **The Bible card app started 2026-12-10** in `../Almanac-Apps` (Rust,
   `crates/bible`; `docs/bible.md` there): the `.bible` format and its search index,
   `tools/mkbible` and `tools/getbibles.sh` (KJV, WEB, BSB from eBible.org's USFM),
   reading, Go To, translations at the same place, Search, Copy and Compare; then
   (2026-12-10) bookmarks, highlights and notes, revision 35's markup (raised verse
   numbers, poetry, red letters), and importing USFM files or zips on the device a step at
   a time (`crates/bible/src/convert.rs`, revision 36's calls; the PC's `mkbible` runs the
   same code); reading plans, a verse of the day and side by side; cross-references from
   OpenBible.info's data (CC BY 4.0, credited; user's choice; `tools/getxrefs.sh`).
   **OSIS, Zefania, USX and VPL/tab imports done 2026-12-11** (each turned into USFM text
   as it is read: `crates/bible/src/{formats,xml,emit,osis,zefania,usx,vpl}.rs`; zipped
   files inflated a piece at a time; title and language from the file; the search index's
   passes split themselves when a language has many word forms; checked against whole
   public-domain files, `tools/getformats.sh`). Untested on hardware.
12. **Device speed and the app store (user, 2026-12-10).** Running apps at the device's
   speed in the simulator and Studio: done 2026-12-10 (`docs/speed.md`). **The app
   store** (plan and the user's choices in `docs/store.md`): our own server and website
   in Rust (`../Almanac-Store`, new), sources the user adds (servers, GitHub repos),
   Ed25519-signed catalogs, open publishing of free apps (paid apps and plugins later),
   one-file `.pda` zip packages, a Store app built in. **Step 1's OS side done in the
   simulator 2026-12-10:** `os/pkgzip.c`, dropped `.pda` files installed,
   `tools/mkpda.py` (`tests/unit/test_pkgzip.c`, `tests/ui/pkgfile.txt`). `cargo pda pack` and
   Studio's Make Package File write `.pda` files. **Step 2 done 2026-12-10:** Ed25519
   checks and SHA-512 (`os/ed25519.c`, `os/sha512.c`), the catalog reader
   `os/store_idx.c`, and `../Almanac-Store` (Rust): `almanac-store keygen | build | verify`
   making signed static sources. **Step 3 done in the simulator 2026-12-10:** the
   **Store** app (`apps/store`, `os/store.c`: sources added after showing their key's
   fingerprint, signed lists cached in `PDA/.cache/store/`, pages, install, updates from
   the app's own source, remove; `tests/ui/store.txt`, `tests/unit/test_appstore.c`).
   **Step 4 done on this PC 2026-12-10:** `almanac-server` in `../Almanac-Store/server`
   (axum + SQLite: accounts, API tokens, publishing with the device's package checks, the
   signed source served at the site's root, the website; the simulator's Store installs
   from it; script command `realwait`). **Step 5 done 2026-12-10:** Studio's Project ▸
   Publish to Store... and Desktop's File ▸ App Store… (their repos). App origins moved to the
   card (`PDA/apps/.origins.json`, shared with Desktop; user, 2026-12-10). Store pages like
   Ubuntu Software (user, 2026-12-10): Apps / Installed / Updates tabs, Update All, each
   app's versions (with what's new) and sources to choose from (`docs/store.md`). Until the real
   store is online, `../Almanac-Store/tools/devstore.sh` runs one locally for testing.
   Left: paid apps and plugins (later), the real store's address, hosting and key, and
   its terms (`docs/licensing.md`).
   Untested on hardware. **Revisions 35 and 36 done in
   the simulator 2026-12-10** (user approved, for the Bible): text-view markup (`: `
   indents with hanging lines, `\` line breaks, spans `{r|}` red, `{s|}` small raised,
   `{1|}`-`{3|}` marks; `sdk/examples/verses.pda`, `tests/ui/richmarks.txt`) and big files
   in parts (`pda_file_append`, `pda_file_write_at`, `pda_file_rename`; Lua `pda.append`,
   `pda.write_at`, `pda.rename`).
13. **Other devices (user, 2026-12-11; plan and the user's answers in `docs/porting.md`):** easy porting (chip / part / device layers), features that apps get from a
   built-in part or a module alike, and on the RP2350B more work on core 1 and a higher clock
   only when needed. **Features done in the simulator 2026-12-12 (revision 37):**
   `os/part.c` finds a feature (`PDA_FEAT_*`) in a built-in part (`hal_features()`,
   `hal_part()`) or the module (preferred, unless the user chose otherwise in Settings ▸
   Parts, `apps/parts`); the services and apps use `part_*`; `pda_feature`,
   `PDA_EVT_FEATURE`, the manifest's `"uses"` (a message when a needed one is missing), Lua
   `pda.feature`; the simulator's `--builtin` and `--without` (`sim/parts_sim.c`);
   `tests/unit/test_part.c`, `tests/ui/parts.txt`. Never find a function by a module's
   product number: ask `part_src()`. Nothing new may count on a screen size or a number of
   buttons. Untested on hardware. The Store and Desktop show what an app needs and what
   is missing (the catalog's `"uses"`, `tests/ui/storeparts.txt`); the Rust SDK
   (`pda::feature`) and Studio (App Details, Check Package, Device ▸ Parts) have it too. **The three layers done 2026-12-12** (untested on hardware): `firmware/board/` is
   split into `port/rp2350/`, `drivers/` (on the new `hal/port.h`), `devices/{rev0,rev1,
   template}/` (`-DPDA_DEVICE=`) and `port/common/`; `firmware/parts.cmake` turns a device's
   list of parts into its build; `port/template/` and the guide `docs/porting.md`; the port
   check `os/portcheck.c` (console `check`, Hardware Test's Check); `HAL_VERSION`; the parts
   and the whole firmware tested on a PC with simulated chips (`tests/port/`). A change to
   `port.h` goes into `port/rp2350`, `port/esp32s3`, `port/template` and `tests/port/port_fake.c`.
   **Porting made easier 2026-12-12** (user; `docs/decisions.md`): `tools/device.py`
   (new/check/show/run/parts; ctest `tools.device`), each part's `pins.h:` list in its first
   comment (keep it true to the code), `port/<chip>/pins.json`, `docs/first-port.md`, the
   simulator's `--panel WxH`, and a trial port `port/esp32s3/` (compiles only; CI builds it
   with ESP-IDF). Ideas that need the user's word: `docs/suggestions.md`.
   Left: core 1 and the clock on the Rev 0 board.
14. **The suggestions agreed 2026-12-12** (user: "all ... sound perfect"; the list and order in
   `docs/decisions.md`). **Sound and vibration done in the simulator 2026-12-12 (`pda.h` revision
   38):** parts `buzzer_pwm` and `vibrate_pin`, the player `port/common/tones.c`, the service
   `os/sounds.c` (tick, message, alarm; Off/Vibrate/Sound/Both; quiet hours, when only alarms
   sound; Do Not Disturb, the launcher's bell, when nothing does, `tests/ui/dnd.txt`), Settings ▸ Sounds (`apps/sounds`), `pda_sound` (Lua `pda.sound`) and the
   features `sound` and `vibrate`; `tests/unit/test_sounds.c`, `tests/ui/sounds.txt`. Untested on
   hardware. The Rust SDK (`pda::sound`) has it too. **Done 2026-12-12 as well:** Studio's
   starters (a kept list, a form, a small game, in Lua, C and Rust) and its weekly look for a new
   version, Desktop's View ▸ Hide Private Records. **Parts for common color
   screens done 2026-12-12** (`lcd_mipi_spi`, `touch_ft6x36`, two new public driver repos;
   `tests/port/test_color.c`; `docs/display.md`; `HAL_VERSION` 2; untested on hardware). **Studio's
   downloads and Desktop's Pictures and Books tabs done 2026-12-14:** item 14 is done.
15. **All 20 ideas of 2026-12-13, and packages for several processors** (user: "do them all"; order
   in `docs/decisions.md`). Done in the simulator: the battery warning and turning off when empty
   (`os/lowbatt.c`, `tests/ui/lowbatt.txt`); choosing people in a big address book by typing
   (`ui_choose_find`, `apps/address/addr_pick.c`, `tests/ui/pickfind.txt`); native
   apps for several processors in one package (`app.bin` Arm, `app.riscv32.bin` RV32IMAC;
   `os/native_bin.c`, `tools/pdabuild.sh --for`, the store's `"machines"`, script `machine`;
   `tests/unit/test_native_rv.c` runs RISC-V code in an interpreter, `tests/ui/storecpu.txt`;
   never run on a RISC-V chip); **Trash** (`apps/trash`,
   `PDA/trash/`, 30 days: call `trash_*()` before deleting a record in any app;
   `tests/unit/test_trash.c`, `tests/ui/trash.txt`); **backups on the device** (`os/backup.c`,
   Settings ▸ Backup, `PDA/backup/<date>.zip` at 3 at night, the last seven; a new small file
   with the user's data belongs in its list, a secret setting in `keep_setting()`;
   `tests/unit/test_backup.c`, `tests/ui/backup.txt`);
   **repeating to-dos** (`"repeat"`, an RRULE, in `todo.json`; tick items off with
   `todo_db_tick()`, never by setting `done` alone; `tests/ui/todorepeat.txt`); **birthdays** (`apps/address/bday.c`,
   `ADDR_BDAY`, shown by Date Book and `pda_agenda`; `tests/ui/birthday.txt`); **pictures of the screen**
   (Home held with the pen plus a button, `os/screenpic.c`; a screen showing a private record calls
   `screenpic_secret()`; `tests/ui/screenpic.txt`); **saving one record of a big file** (`os/late.h`: `.new`
   files beside contacts.vcf, datebook.ics and expenses.csv; code that reads those files uses `late_open()` or calls
   `late_settle()` first; `tests/unit/test_late.c`). The OS's share of the ideas is done. **Studio's four** (speed figures in tests, Fill the Card, the first-app
   lesson, going back to an earlier moment) **and Desktop's four** (week view, printing, contact
   clean-up, what changed between backups) done 2026-12-13, their repos. **Card apps** (`../Almanac-Apps`, Rust): **Trips** (`crates/tripbook`),
   **Crossword** (`crates/crossgrid`, `.ipuz`) and **Time Sheet** (`crates/timelog`) done 2026-12-13,
   untested on hardware. **Revision 39 done in the simulator 2026-12-13:** `pda_choose_find`,
   `pda_stay_awake` (Auto-off waits) and the microphone for apps (`pda_mic_*`, `os/pda_mic.c`, the
   manifest's `"mic"`; permissions share `os/app_perm.c`); `sdk/examples/noise.pda`,
   `tests/ui/noise.txt`; the Rust SDK (`pda::mic`), Studio and the Store have it too. **Metronome**
   and **Tuner** (`crates/tones`) done 2026-12-13 in `../Almanac-Apps`. **Messages, Mesh, Expenses and
   Reader faster on a full card** 2026-12-13 (`docs/speed.md`; `expenses.csv` goes through `os/late.h` too).
   **The new Settings app done in the simulator 2026-12-13** (user: option A, one list in groups;
   `docs/settings.md`): each row shows its value, a line at the top and the Find button search
   settings by name, card apps' too. **A new setting gets a row in `k_rows[]` or a line in `k_subs[]`
   (`apps/settings/settings.c`)**, and a page of its own when it needs one (`set_pages.c`). New with it:
   24-hour clock, date order and the week's first day (`dt_set_style`; show a time or date only through
   `os/dt.h`'s format functions, and lay out weeks with `dt_week_col`), an app of the user's choice on
   each app button (`key.app1`..`4`), a Power page (history, days left, what wakes it while off), About
   and Reset; `hal_fs_space`. Option C (switches and an icon grid) is kept there for a later, bigger
   device. **Revision 40 done in the simulator 2026-12-13:** card apps write
   times and dates in the user's style (`pda_format_time`, `pda_time_style`; Lua `pda.format`;
   `sdk/examples/when.pda`, `tests/ui/when.txt`). **Transit done in the simulator 2026-12-13** in
   `../Almanac-Apps` (Rust, `crates/timetable`): timetables made from an agency's GTFS feed on a PC by its
   `tools/mktransit.py`, stops by name or GPS, what leaves next, journeys with changes. Item 15 is done.
   Untested on hardware.
16. **Asked for 2026-12-14, done in the simulator the same day** (`docs/decisions.md`): the
   **launcher's quick buttons** (`apps/launcher/launcher_panel.c`, `tests/ui/panel.txt`), in the title row
   beside the Do Not Disturb bell, which keeps its place (user: no row of their own): Wi-Fi, Bluetooth,
   airplane mode, Sounds, Cellular with a modem: tap, or hold for more; chosen in Options ▸ Quick
   Buttons... (`launch.panel`; Colors and Battery can be added). **Airplane mode** (`os/air.c`, also in
   Settings): the radios off and back as they were; **anything new that sends by itself asks `air_on()` or
   `air_stops()`**. Settings ▸ Sounds has the speaker's volume and the microphone's level when there is one.
   **Sketch Pad's inks** (`apps/sketch/sketch_ink.h`): seven grays and white on every screen, 27 mixes of the
   panel's colors on a color one, and a Wide pen; the files are unchanged. Untested on hardware.
17. **Nine improvements (user, 2026-12-14: "build all of your suggestions"), done in the simulator the same
   day** (`docs/decisions.md`): **Find in card apps** (`pda.h` revision 41: the manifest's `"find"`,
   `pda_find_target`; `os/find_apps.c`); the launcher finds apps by typing, **Favorites** and **Recent**
   (`os/recent.c`); **text shortcuts** (`os/shortcuts.c`, `PDA/words/shortcuts.txt`); **people linked to events
   and to-dos** (`apps/address/people.h`); the **snooze time**; **templates** for memos and events
   (`os/templates.h`, `PDA/templates/`); a **first-start welcome** (`apps/welcome`, the simulator's
   `--welcome`); **Help** in every built-in app (**a new built-in app gets a page in `assets/help/en.md`**); and
   **the system in Spanish, French, German and Japanese** (Italian, Portuguese, Polish, Ukrainian and Greek added 2026-12-17; `os/tr.h`, `docs/unicode.md`): the English text in the code is the
   key, **new texts get a row in `assets/lang/strings.tsv` (then `tools/trconv.py`), texts built in code use
   `tr()`, and a translated text never goes into a file, a setting or a comparison**. The translations are first
   versions nobody has checked; module apps, Terminal, Store and the Help pages are partly or all in English. **Japanese** has its own font
   (`ui/font_ja.c`, `tools/jafont.py`) romaji typing (`ui/kana.c`; `tests/ui/japanese.txt`), kana and flick keyboards (`tests/ui/{kanakbd,flick}.txt`), the keyboards' language key (`tests/ui/langkey.txt`); **kanji while
   typing** with a dictionary on the card (`os/kanji.c`, `tools/getkanji.sh`, `docs/kanji.md`; nothing in the flash).
   Untested on hardware.
18. **The launcher's title row (user, 2026-12-14), done in the simulator the same day:** the battery always there,
   its look chosen in Settings ▸ Power (`launch.batt`); card apps' icons beside the system's through `pda.h`
   revision 42 (`os/statusbar.c`, `PDA/apps/.status.txt`, asked once), left or right as the user chooses in Quick
   Buttons, a folder at each side when the row is full; `sdk/examples/water.pda`, `tests/ui/titlerow.txt`.
   The Rust SDK has revision 42 too (`pda::title_icon`, its `tests/water.pda`: the same pictures); Studio needs
   nothing new. Built-in apps' icons there too (unread mail, texts, mesh; GPS recording; next alarm; timer):
   `apps/launcher/launcher_sysicons.c`, `tests/ui/sysicons.txt`; **a new one is a line there**. Untested on hardware.
19. **The Browser gains Gopher, page styles and scripts (user, 2026-12-15), done in the simulator the same day**
   in `../Almanac-Apps` (Browser 1.1 and 1.2; `docs/decisions.md`): Gopher (the simulator's `gopher.test`), CSS's
   text-relevant rules (`crates/webtext`'s `dom.rs`, `css.rs`), JavaScript with Duktape (MIT; `crates/js`), CSS on and
   scripts off by default, a per-site choice. Untested on hardware.
20. **Italic and centred text in text views (user, 2026-12-16), done in the simulator the same day:** `pda.h`
   revision 43, markup only: `{i|...}` slanted (`ui_glyph_draw_slant`) and blocks starting `{c|` centred line
   by line (`ui/rich.c`); `sdk/examples/invite.pda`, `tests/ui/italic.txt`; the Browser shows CSS italic and
   centring with them. Untested on hardware.
21. **Ten things for app makers (user, 2026-12-16; order and plan in `docs/decisions.md`),** in this order:
   reminders and background runs, opening things in another app, the free memory, decoding pictures
   for an app's own drawing, a log and crash reports, Desktop syncing card apps' own files, playing
   sound, a compatibility check, Bluetooth LE for apps, and glance cards for Today and the launcher
   (**with a Settings switch, off by default**: user). **Reminders and background runs done in the
   simulator 2026-12-16 (revision 44):** `os/remind.c`, the alarm slot `ALARM_APP`, runs only while the
   device is off (`os.c`'s `background_apps`, screen dark, no dialogs, 30 s), `pda_reminder_set/get`,
   `pda_background_every`, `pda_launch_reason`, the manifest's `"background"`; `sdk/examples/nudge.pda`,
   `tests/ui/reminders.txt`. **Anything that draws or asks while `os_background()` must not show.**
   **Opening things in other apps done in the simulator 2026-12-16 (revision 45):** `os/open.c`,
   `pda_open` (links by scheme, files by extension), `pda_share` (Send To), `pda_launch_text`, the
   manifest's `"opens"` and `"receives"`; built-in apps through `os_app_t.opens`, `open_file` and
   `OS_APP_RECEIVES`, finding what they were handed with `open_take()`; Files and Memo Pad's Send To
   use it; `sdk/examples/postcard.pda`, `tests/ui/openwith.txt`. **The free memory done in the
   simulator 2026-12-16 (revision 46):** `pda_memory` (Lua `pda.memory`), `sdk/examples/room.pda`,
   `tests/ui/room.txt` (a screen test's `# lua-heap: KB` line fixes the Lua arena). **Pictures
   for the app's own drawing done in the simulator 2026-12-16 (revision 47):** `pda_picture_decode`,
   `pda_gray` (Lua `pda.decode_picture`, `pda.gray`), `sdk/examples/darkroom.pda`,
   `tests/ui/darkroom.txt`. **Logs and crash reports done in the simulator 2026-12-16 (revision
   48):** `os/applog.c` (`PDA/logs/<id>.log`, `<id>.crash.txt`), `pda_crash_report`,
   `pda_last_crash` (Lua `pda.last_crash`), `sdk/examples/oops.pda`, `tests/ui/crashreport.txt`.
   **Desktop syncs card apps' own files done 2026-12-16:** the manifest's `"sync"` (no `pda.h`
   change; Desktop's "App files" kind, Studio's App Details). **Playing sounds done in the
   simulator 2026-12-16 (revision 49):** `pda_play` (WAV files on the speaker), `PDA_EVT_PLAYED`,
   `pda_play_stop`, `pda_play_position` (`os/pda_play.c`; Lua `pda.play`, `played`),
   `sdk/examples/chimes.pda`, `tests/ui/chimes.txt`. **The compatibility check and the retirement
   policy done 2026-12-16** (`docs/compatibility.md`): `tools/compat.py` starts every SDK example
   (ctests `sdk.compat.8`/`.16`) and checks the function table against `sdk/native/pda_api.released`
   (**run `tools/compat.py --release` after publishing a revision**); the Apps repo runs it too.
   **Bluetooth LE for apps done in the simulator 2026-12-16 (revision 50, `HAL_VERSION` 4):**
   `pda_ble_*` and `PDA_EVT_BLE` (`os/pda_ble.c`; Lua `pda.ble_*`, `ble`), the HAL's GATT client
   `hal_bt_gatt_*` (BTstack in `port/rp2350/radio_bt.c`), the manifest's `"bluetooth"`, the fake
   heart-rate band `sim/ble_fake.c`, `sdk/examples/pulse.pda`, `tests/ui/pulse.txt`.
   **Glance cards done in the simulator 2026-12-16 (revision 51):** `pda_glance_set`, `pda_glances`
   (`os/glance.c`, `PDA/apps/.glance.txt`; Lua `pda.glance`, `pda.glances`), the launcher's strip
   above its icons, **Settings ▸ Glance Cards, off by default** (`glance.on`); `sdk/examples/fern.pda`,
   `tests/ui/glance.txt`. Item 21 is done.
   Untested on hardware.
22. **Sound output (user, 2026-12-16; `docs/audio-out.md`, `docs/decisions.md`), done in the simulator
   the same day:** a speaker and headphone jack on Rev 1 (TLV320DAC3100; part `audio_tlv320dac3100`,
   our driver repo `tlv320dac3100-driver`, I2S `port_i2s_*`, `HAL_VERSION` 5) and Bluetooth headphones,
   earbuds and speakers (A2DP + AVRCP, `port/rp2350/radio_a2dp.c`, `hal_bt_audio_*`). The router
   `os/aout.c`: the newest output wins, Settings ▸ Sounds and the launcher's Sounds button choose
   another; Voice Memo and `pda_play` play there, system beeps stay on the buzzer; no `pda.h` change.
   Settings ▸ Bluetooth pairs up to four (`bt.audio1`..`4`). `tests/ui/audioout.txt`,
   `tests/port/test_aout.c`. **Anything new that plays sound goes through `aout_*`.** Untested on hardware.
23. **All the suggestions of 2026-12-16 (user, 2026-12-17), in the order of `docs/decisions.md`
   2026-12-17:** Authenticator, safe mode, encrypted private records (recovery code), a music and
   podcast player (minimp3, libopus), Studio's language check; then the rest of the OS (updates over
   Wi-Fi in A/B flash slots, ...), UI elements, Desktop (Wi-Fi sync over PDA Link), Studio, the
   existing apps and eleven new card apps. Commits pushed as each part is done. **Authenticator done
   2026-12-17** in `../Almanac-Apps` (Rust, `crates/otp`; `pda.h` revision 52 `pda_time_utc`; scanned links go
   to the app that opens their scheme). **Safe mode done in the simulator 2026-12-17** (`os/safe.c`): the Up
   button held at the start (`evt_keys_held()`, `hal_keys_settle_ms()`), Settings ▸ Reset ▸ Restart... (new
   `hal_restart()`), or two starts in a row ending within a minute (`/flash/starting.txt`); no card apps,
   background runs or app reminders until a restart; `tests/ui/safemode.txt`. **Anything new that runs a card
   app by itself checks `safe_on()`.** **Encrypted private records done in the simulator 2026-12-17**
   (`os/seal.c`, `docs/private.md`): Security ▸ Encrypt, values sealed one at a time with AES-256-GCM,
   the key wrapped by the password, a 24-letter recovery code and a paired finger, forgotten at power-off;
   `tests/unit/test_seal.c`, `tests/ui/encrypt.txt`. **A new kind of record with a Private mark seals its
   values when `seal_enabled()` and never rewrites a shut one.** **Music and podcasts done in the simulator 2026-12-17**
   (`docs/music.md`): the OS's player `os/media.c` (MP3 by minimp3, Opus by libopus in fixed point, WAV;
   `os/media_dec.c`, `tests/unit/test_media.c`), playing on through doze, Now Playing (`apps/nowplaying`, the
   title row's note), `pda.h` revision 53 (`pda_media_*`, `PDA_EVT_MEDIA`, `pda_http_download`, music and
   podcasts in `pda_doc_list`, `pda_doc_remove`); `sdk/examples/jukebox.pda`, `tests/ui/music.txt`; the
   **Music** card app in `../Almanac-Apps` (Rust, `crates/musiclib`). **Studio's language check done
   2026-12-17:** Device ▸ In Every Language... (Studio's `languagesdialog.cpp`) from the device's
   `ui_note_cut()` (script `cuts clear|show|none`, `tests/ui/cuts.txt`); **text drawn cut short goes through
   `ui_text_draw_trunc` or calls `ui_note_cut()`**. **Updates over Wi-Fi done in the simulator 2026-12-17**
   (`docs/firmware-update.md`): the RP2350 boot ROM's A/B slots and "try before you buy" (`port/rp2350/fwslot.c`,
   `partitions.json`, written once by `tools/flash.sh --first`; `/flash` read through the untranslated XIP alias),
   `port_fw_*` / `hal_fw_*` (`HAL_VERSION` 6), signed update files (`os/fwimg.c`, `tools/mkfwu.py`), the service
   `os/fwupd.c` and Settings ▸ Software Update (`apps/update`); the simulator's slots `sim/fw_sim.c` (script `fw`);
   `tests/unit/test_fwimg.c`, `tests/ui/update.txt`. **Flash read outside the running image goes through
   `XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE`, never `XIP_BASE`.** An older `.fwu` from the card installs
   after a warning (user, 2026-12-17). **What used the battery done in the simulator 2026-12-17:**
   Settings ▸ Power ▸ Battery Use... (`os/battuse.c`, `apps/settings/set_battuse.c`; estimates from
   time × typical currents, kept by day in `/flash/battuse.bin`); `tests/unit/test_battuse.c`,
   `tests/ui/battuse.txt`. **Anything new that keeps the device awake by itself names itself with
   `battuse_hold()`.** **Quick note done in the simulator 2026-12-17:** the pen held still a second in
   the writing area (`EVT_QUICKNOTE`, opened only from the app loop) gives a note over any app, saved
   as a new memo (`apps/memo/memo_quick.c`, `memo_db_add`); `tests/ui/quicknote.txt`. **Clipboard history done in the simulator 2026-12-17:** Edit ▸ Clipboard
   History... (the last 10 copies in PSRAM, forgotten at power-off; `ui_clip_copy` for the user's copies,
   `ui_clip_set` for what apps put there, which stays out); `tests/ui/cliphist.txt`. **Holding the pen on text done in the simulator 2026-12-17** (user): a field's
   menu (`ui_field_hold_menu`: Select Word/All, Cut, Copy, Paste) in every field, and Copy Text / Copy Code /
   Select Text... on texts, mail and text views (`ui_text_hold_menu`, `ui_find_code`, `ui_text_select`);
   **text an app draws itself offers `ui_text_hold_menu` on a hold**; `tests/ui/{fieldhold,msghold,viewhold}.txt`.
   **Calendar subscriptions done in the simulator 2026-12-17:** Date Book ▸ Options ▸ Subscriptions... (up to 8
   web calendars in `PDA/calendars/`, read by Date Book's parser into dates files, shown read only in the
   day and month views and `pda_agenda`; `apps/datebook/dbk_sub.c`, `dbk_subs.c`; `tests/ui/calsub.txt`).
   **Memo checklists and `[[links]]` done in the simulator 2026-12-17:** `- [ ]` boxes ticked by a tap and
   links to other memos by title, drawn by fields with `ui_field_t.marks` (`ui/fieldmarks.c`, `EVT_FLD_LINK`);
   Back, Insert Link..., Linked From..., the Check Box button; no file format change; `tests/ui/memocheck.txt`.
   **To-do sub-items done in the simulator 2026-12-17:** `"parent"` in `todo.json` (one level), shown under their
   item with "2/5" and folding, ticked with it (unticked when it repeats: `todo_db_tick`), deleted with it;
   `tests/ui/todosub.txt`. **Comfort done in the simulator 2026-12-17:** Settings ▸ Comfort, bold text (the std
   font drawn with bold letters, `ui/font.c`), larger buttons (taps just outside count, bigger check boxes) and
   left-handed (scroll bars at the left, the writing area's buttons swapped); `ui_comfort_set`,
   `tests/ui/comfort.txt`. **Code that draws inside a gadget at fixed positions reads the gadget's rectangle**
   (left-handed moves it).
   **The system in Italian, Portuguese (Brazilian), Polish, Ukrainian and Greek done 2026-12-17** (five new columns in
   `assets/lang/strings.tsv`, +160 KB flash; `tests/ui/langs.txt`); first versions nobody has checked.
   **Item 7, UI elements:** **short messages with Undo done in the simulator 2026-12-17 (revision 54):**
   `ui/toast.c` (`ui_toast`, `EVT_TOAST`, drawn over every screen by `ui_fb_set_overlay`), Undo after deleting
   in Memo Pad and To Do (`trash_undo_begin`/`trash_undo`), `pda_toast` / `PDA_EVT_TOAST` (Lua `pda.toast`,
   `toast(id, used)`); `sdk/examples/crumbs.pda`, `tests/ui/{toast,crumbs}.txt`. **A new delete in a built-in
   app offers Undo this way rather than a second question.** **Editable grids done in the simulator 2026-12-17 (revision 55):**
   `ui/grid.c` (a table the toolkit fills, typed into in place), `pda_ctl_grid` / `pda_grid_*` (Lua `pda.grid`,
   `pda.cell`, `control(id, row, col, changed)`); `sdk/examples/scores.pda`, `tests/ui/grid.txt`.
   **Day timelines done in the simulator 2026-12-18 (revision 56):** `ui/timeline.c` (a gadget: hours down the
   left, items as blocks side by side where they overlap, a "now" line moved each minute, items dragged to
   another time or end by steps), `pda_ctl_timeline` / `pda_timeline_*` (Lua `pda.timeline`, `control(id, item,
   minute, what)`); `sdk/examples/dayplan.pda`, `tests/ui/timeline.txt`.
   **Token fields done in the simulator 2026-12-18 (revision 57):** `ui/tokens.c` (chips typed in place in a
   modal field, suggestions, Backspace and an x to take them out), `pda_ctl_tokens` / `pda_tokens_*` (Lua
   `pda.tokens`, `control(id, index, what, text)`); `sdk/examples/sendnote.pda`, `tests/ui/tokens.txt`. **A modal
   loop ended by a tap meant for something else hands it on with `ui_modal_pass_tap`** (never `evt_post` of the
   pen down alone: its pen up may be queued already).
   **Step-by-step pages done in the simulator 2026-12-18 (revision 58):** `ui/steps.c` (a heading with "2 of 4" and
   a strip, Back and Next/Done, Next greyed until a step is ready), controls on steps through `pda_ctl_set_tab`,
   `pda_ctl_steps` / `pda_steps_*` (Lua `pda.steps`, `steps = id, step = n`, `control(id, step, what)`);
   `sdk/examples/partyplan.pda`, `tests/ui/steps.txt`.
   **Folding sections done in the simulator 2026-12-18 (revision 59):** `ui/section.c` (a heading with a triangle
   and a note); while closed, its controls hide and those under it move up (`fold_relayout`, each control's
   `fold_dy`), so a scroll pane gets shorter; `pda_ctl_section` / `pda_section_*` (Lua `pda.section`,
   `section = id`); `sdk/examples/campsite.pda`, `tests/ui/sections.txt`. **The control slot table fills
   `hal_ctl_area()` to the byte: put a new per-kind field in the kind's own struct.**
   **Field checks done in the simulator 2026-12-18 (revision 60):** `ui/fieldcheck.c` (needed, number, length, email;
   the mark and message drawn through the form's `field_after` hook), checked when the cursor leaves a field and
   then as it is mended; `pda_ctl_set_check`, `pda_ctl_set_problem`, `pda_ctl_get_problem`, `pda_form_check` (Lua
   `check = {...}`, `pda.check`, `pda.problem`, `pda.get_problem`, `pda.check_form`); `sdk/examples/bookclub.pda`,
   `tests/ui/fieldcheck.txt`, `tests/unit/test_fieldcheck.c`.
   **Rich-text fields done in the simulator 2026-12-18 (revision 61):** `ui/fieldrich.c`: the text stays Markdown as
   typed, drawn as it reads with every character's width kept (bold twice a pixel apart, italic slanted, marks
   greyed); the OS's Format menu after Edit, `PDA_CTL_F_RICH`, `pda_field_format`, `pda_field_formats` (Lua
   `rich = true`, `pda.format_text`, `pda.text_formats`); `sdk/examples/notebook.pda`, `tests/ui/richtext.txt`,
   `tests/unit/test_fieldrich.c`.
   **Date ranges done in the simulator 2026-12-18 (revision 62):** `ui_pick_date_range` (`ui/pick.c`: First and
   Last day buttons, a band between, a limit), `PDA_CTL_DATE_RANGE`, `pda_ctl_set/get_date_range`,
   `pda_prompt_date_range`, `pda_date_add`, `pda_days_between` on YYYYMMDD dates (Lua `pda.daterange`,
   `pda.date_range`, `pda.date_add`, ...); `sdk/examples/getaway.pda`, `tests/ui/daterange.txt`. Item 7's UI
   elements are done.
   **Item 8, Desktop: Wi-Fi sync's device side done in the simulator 2026-12-18:** PDA Link over TCP port 4744,
   mDNS `_almanac-link._tcp`, pairing with a 6-digit code both users confirm, AES-256-GCM sessions (`os/linksec.c`,
   `os/x25519.c`, `os/linknet.c`; `docs/link.md` "Over Wi-Fi"), Settings ▸ Desktop Sync (`apps/desksync`, off by
   default), `HAL_VERSION` 7 (`hal_net_listen`/`advertise`...), the fake computer `sim/linkpc_fake.c` (script
   `desktop`), `--link-port`; `tests/unit/test_linksec.c`, `tests/ui/desksync.txt`. **`os/link.c` serves any
   transport (`link_tp_t`).**
   **Desktop's Device page, device side, 2026-12-18:** `os/devinfo.c` (JSON summary: battery and its history,
   space, OS version, apps) in `PDA/.device.json` at USB sync and after a link sync, and the link's `device` request.
   **Voice memo transcripts 2026-12-18:** Desktop transcribes with whisper.cpp on the PC into `PDA/voice/<name>.txt`;
   Voice Memo's Attach to New Memo includes the text, and renaming or deleting a recording carries it (`tests/ui/voicetext.txt`).
   **Calendar and contacts accounts 2026-12-18:** Desktop syncs Date Book, To Do and Address with CalDAV/CardDAV
   servers by DAV Sync's rules (its `src/dav.cpp`, `docs/dav.md`; no device change). **A change to the Apps repo's
   `crates/dav/src/plan.rs` goes into Desktop's `dav.cpp` too.**
   **Encrypted records on Desktop 2026-12-18:** File ▸ Unlock Private Records… (the password or recovery code) opens
   them in its tabs; every sync holds the key aside (`seal_hold`) and copies sealed records as stored
   (`addr_db_export_kept`, `dbk_db_export_kept`, `todo_db_parse` keeping a shut item; `docs/private.md`).
   **Item 9, Studio: battery cost 2026-12-18:** the Performance dock's battery line (Studio's `battery.cpp`) from
   `simlib_work_t`'s new `keeps_awake`, `wifi`, `bluetooth`, `background`, `light`, `net_requests`
   (`os_app_is_busy`, `appnet_requests`); the currents follow `os/battuse.h`: **change both together**.
   **Pretend web responses 2026-12-18:** the simulator's `web pretend URL FILE [STATUS] [TYPE]` answers any address
   from a file (`sim/web_fake.c`, `tests/ui/pretend.txt`), `simlib_options_t.commands` runs commands before the
   first app; Studio's Device ▸ Pretend Web keeps them in a project's `tests/pretend.txt`.
   **Screen-test comparison and the Store page preview 2026-12-18:** Studio's comparison views; `simlib_sign`
   (`sim/ed25519_sign.c`, simulator only: **never sign in the firmware**) signs Studio's one-app preview store.
   **Also 2026-12-18 (Studio's repo):** Reload Keeping State, the Card and Map docks, simulator command errors in the
   log (`script.c`'s `s_one_command`), and Studio in the OS's nine languages (short texts; its `i18n/strings.tsv`).
   Left of item 9: signed downloads and a release (the user decides), Run on Device over USB (needs the board).
   **Item 10, existing apps, done 2026-12-18** in `../Almanac-Apps`: Cards 1.1 (FreeCell, Pyramid, Golf), Sky 1.1
   (a star chart from the Yale Bright Star Catalogue), Maps 1.1 (directions on foot, by bicycle and by car: map file
   version 3 with the road graph, `crates/omap/src/route.rs`), Bible 1.2 (Listen: recordings in `PDA/music/Bible/`,
   `tools/getaudio.sh`), DAV Sync sending a to-do's parent as RELATED-TO; Browser's forms were done before (1.3).
   Untested on hardware.
   **Item 11, new card apps** (`../Almanac-Apps`, Rust), in the plan's order: **Wiki done 2026-12-18** (Kiwix's ZIM
   files in `PDA/appdata/wiki/`, `crates/zim`: our own reader and xz decoder, zstd by a copy of ruzstd (MIT) with
   the window cut to the content size; files of up to 2 GB, the system's 32-bit offsets). **Tides done 2026-12-18**
   (`crates/tidecalc`: NOAA's 37 constituents by Schureman's method, matching NOAA's predictions to 3 mm and 90 s;
   NOAA's 1,374 stations built in, downloaded once by name or nearby, or `.tide` files by hand). **Medicines done
   2026-12-18** (`crates/medbook`: doses by time and weekday or as needed, what is left, `taken.csv`; the app's four
   reminders always hold the next four dose times, refilled by an hourly background run while off). **Budget done
   2026-12-18** (`crates/budgetbook`: a month's limit per Expenses category, bars with the month's share gone, months
   from any day up to the 28th, limits suggested from three months; the spending is Expenses' own through `pda.h`
   revision 63, `PDA_REC_EXPENSE` and `pda_records_read`, many records in one call). **Workouts done 2026-12-18**
   (`crates/workoutlog`: workouts from routines or empty, sets as `60x8`, `x20`, `1:30`, `3.2km/18:40` in plain text,
   last time and the goal shown, the next set filled in, a rest countdown, progress charts). **Inventory done 2026-12-19**
   (`crates/stocklist`: things in `items.csv` with places, worth, warranties and a low mark; views, a report, a
   shopping list into To Do). **Chat's IRC done 2026-12-19** (`crates/ircchat`: networks, channel and private
   windows, `/commands`, mentions, reconnecting, logs; the simulator's IRC server `irc.test`, `sim/irc_fake.c`, script
   `irc ...`). **Chat's Mastodon done 2026-12-19** (Chat 1.2, `crates/mastoapi`: sign-in by QR code, timelines, threads,
   notices, private talks, writing; tested with `web pretend`, never signed in to a real server). **Its accounts' keys sealed
   on the card 2026-12-19** (Chat 1.3) through `pda.h` revision 64, `pda_app_key` (a key of the app's own from a secret in
   `/flash/appkey.bin`; `tests/ui/appkey.txt`), plus an optional password. **A card app that saves a token seals it so.** **Graph done 2026-12-19** (`crates/plotmath`: a graphing calculator, six functions of x
   written as on paper, trace, zeros, high and low points, meetings, slopes, areas, a table, degrees). **Outliner done 2026-12-19** (`crates/outlinedoc`: Markdown lists with the title as a
   heading, OPML in and out; found that apps' timers waited while the pen was held on a control: fixed). **Pixels done 2026-12-19** (`crates/pixelgrid`: pixel art up
   to 64 x 64 in 16 inks, PNG files with their titles inside, files made elsewhere never written over). **Melody done 2026-12-19** (`crates/stepseq`: a piano and a step
   sequencer, four parts in one-bar patterns, our own synthesizer for a speaker, fast turns on the beeper, WAV and
   MIDI files). **Traditional games done 2026-12-19** as two apps: Board Games (`crates/tabletop`: Reversi, Checkers,
   Go and Backgammon, against the Almanac or for two) and Number Puzzles (`crates/numgrid`: Sudoku and More or Less,
   made on the device, solved by reasoning alone). Untested on hardware. **Mood and Sleep done
   2026-12-19** (`crates/moodlog`: a face, the night's times, things the day had, a note; trends and what goes with
   what; a daily reminder). Item 11 is done.
**Devices to come (user, 2026-12-18): `docs/devices.md`**, a list of devices that may run this OS someday: a
**tablet** (a larger screen) and a **cellular flip phone** (small screen, T9 keypad, no writing area, microphone,
speaker, buzzer and vibration, voice calls). Keep new work from closing the door on them: no fixed screen size,
the writing area optional, everything reachable with keys.
**The flip phone's layout (user, 2026-12-19; `docs/phone.md`):** started in the simulator: `pda-sim --device phone`,
the key layer `os/keypad.c`, the status line and soft keys `ui/phonebar.c`, the lid `os/lid.c`, `hal_keypad()` and
`hal_lid_*`; `tests/ui/flip.txt` (a phone's test has a `# device: phone` line). **The built-in apps worked with keys
only 2026-12-19** (`ui_gadget_t.spot`, `ui_list_t.skip`, hints for keys in `os/tr_keys.c`: **a new "Tap ..." text gets a
row there**; `tests/ui/flipapps.txt`). Help in the keys'
words: `assets/help/en-keys.md`. **Words on the number keys 2026-12-19** (one press a letter, `ui/wordkeys.c`, `words_by_keys`; Greek and Cyrillic
letters too; `tests/ui/{flipwords,flipalpha}.txt`). **Voice calls done in the simulator 2026-12-19**
(user: rings over any app, the lid answers and hangs up, voicemail and speakerphone; `docs/phone.md` "Calls"): the service
`os/call.c` on `os/cell.c`'s modem, `apps/calls` (list, dialling, the call screen), `PDA/calls/calls.jsonl`, the Call key through
`call_set_here()`, emergency calls without a SIM and from the lock screen; `tests/ui/flipcalls.txt`, `tests/unit/test_cell.c`.
Untested on a real modem. **Links in styled text and day timelines by keys 2026-12-20** (`ui_gadget_t.key`,
`ui_rich_seen_link`; `tests/ui/fliptext.txt`): the card apps made of controls work, all 42 fit the screen.
**Places for the keys on screens apps draw themselves 2026-12-20 (revision 65,** user's choice): `ui/keyspots.c`,
`pda_key_spots/get/go`, `PDA_EVT_SPOT` (Lua `pda.key_spots`, `pda.key_spot`, `spot(place, cell)`; Rust `pda::spots`): a frame
the arrows move, OK the pen on it, edges that hand the arrows to the app; `tests/ui/flipspots.txt`. **An app that draws what
the user taps lists it there**, and while the frame is on a place typing and Back go to the app, not to a field. Every card
app works with the keys (`../Almanac-Apps`, `tests/flip*.txt`). **Kana on the number keys 2026-12-20** (`k_kana` in
`os/keypad.c`: rows of the kana table tapped through, * for ゛゜小, # あ / ア / 123, Down makes kanji; `tests/ui/flipkana.txt`). **A new dialog or screen must work with arrows, OK and the soft keys; one
that is not a form names them with `ui_soft_set()`.** Signing certificates wait until the device is sold (user).
**The phone's camera (built in, outside of the lid), standby and VoLTE 2026-12-20** (`docs/decisions.md`); then (user,
2026-12-20) **a closed phone sleeps in place** between events (Settings ▸ When Closed: Sleep, the default, or Doze;
`hal_power_nap()`, the board's waits for Phase 2), the small screen on or off and a side key showing it (`os/lid.c`), and a
**flashlight** (`os/torch.c`, part `torch_pwm`, `apps/flashlight`, Camera's flash; `docs/phone.md` "Flashlight");
`tests/ui/{flipclosed,fliptorch,torch}.txt`. Messages sends texts too long for 8 parts as numbered texts (`cell_send_long`).
24. **Making games (user, 2026-12-20: every suggestion; Tiled's format; the runtime in `pda.h`; plan and order in
   `docs/games.md`).** **The runtime done in the simulator 2026-12-20 (revision 66):** pictures kept whole, sprite sheets
   from Tiled tilesets, Tiled maps with collisions, paths and a camera, frames (`PDA_EVT_FRAME`) and held buttons
   (`pda_game_pad`: a phone's keys and a PDA's app buttons are the game's while frames run), tunes (MML), saves, high
   scores, particles (`os/game*.c`, `os/png.c`'s full-size row reader; Lua `lua/lua_game.c`, `frame(dt, n)`); the test
   game `tests/ui/game/` (`mkhopper.py` draws it), `tests/ui/{game,flipgame}.txt`. Untested on hardware. **Done
   2026-12-20 too:** the Rust SDK (`pda::game`), the simulator's `game ...` tools, Studio's map editor (Tiled maps, a grid
   of any size to snap to), sprite editor and Device ▸ Game, and **scenes** (`sdk/lua/scene.lua`, copied into a package;
   `tests/ui/scenes.txt`), Studio's three game starters (platformer, adventure, puzzle; Lua and Rust) and the guide's
   chapter "Making a game" (`sdk/docs/src/games.md`); then Studio's New Scene and Run from Scene (`scene_start.lua`),
   held keys in recorded tests and the frame rate in its Performance dock (`simlib_work_t.fps`). Item 24 is done.
Planned item 3 (optional apps from the card) waits for the app store, later.
**Targets (user, 2026-11-22/24):** Rev 1, tested on a **Pimoroni Pico Plus 2 W** (both
have 8 MB PSRAM and the RM2 radio on the same pins); Rev 0 uses a Pico Plus 2 W module.
The plain Pico 2 W is dropped. Memory: ~220 KB of static SRAM free. **PSRAM size
profiles** (user, 2026-12-08; `firmware/hal/psram_sizes.h`): `-DPDA_PSRAM_MB=8` (default:
the Pico Plus 2 W and Rev 0; app heap 1.5 MB, Lua arena 1 MB, index cache 1 MB, app list
256 KB, word lists 1 MB; 5.7 MB used, ~2.3 MB free for new features) or `16` (Rev 1; 4 MB /
3 MB / 2 MB / 1 MB / 2 MB; 12.9 MB used). The simulator's `--psram 8|16` (default 16, or `$PDA_SIM_PSRAM`);
the tests pass with both. New big buffers: keep the 8 MB build fitting. No set number of
installed apps (user, 2026-11-24).
Hardware testing (Phases 0–2 checks, 9) happens whenever the parts arrive.

**Planned (agreed with the user 2026-11-22, updated 2026-11-24):**
1. **Pico Plus 2 / Rev 1 build with PSRAM:** a board config that sets up the 8 MB PSRAM and
   moves the big, slow buffers there: Lua arena (128 KB → the planned 2 MB), USB MSC buffer
   (16 KB), framebuffer save area (28.8 KB). Frees ~170 KB SRAM. Written now, checked when
   a board arrives (untested on hardware until then). **Done 2026-11-24:** SDK
   `hardware_psram` with ID check, PSRAM required, graceful fallbacks if it fails, and
   the app heap moved to PSRAM at 2 MB (48 KB before): Date Book holds ~9,300 events and
   Address ~8,500 contacts instead of ~184 / ~169 (`docs/decisions.md` 2026-11-24).
   *(The old item 2, moving apps' static RAM onto the app heap, was dropped 2026-11-24:
   it only helped the Pico 2 W.)*
2. **Date Book and Address read records from the card (user, 2026-11-24):** keep
   only an index in RAM and read records from the card when needed, so there is no
   practical limit and the apps open fast even with huge files. **Done 2026-11-24**
   (user's choice "Card + memory"): `os/dbindex.c`, index files in the card's
   `PDA/.index/`, about 30,000 contacts / 20,000 events (8,500 / 9,300 before), days
   found by date, moved dates no longer limited to 64 (`docs/decisions.md`). The
   "memory" half, copies kept in PSRAM between app switches, done 2026-11-24 (`b1d852d`).
3. **Optional apps from the card (later, with an app store):** core apps (Date Book,
   Address, To Do, Memo, Calc, Clock, Settings, Security, beaming, launcher) stay built
   in. Games, Units and Tiles (already Lua), and later Expenses, Reader, IR Remote, Mesh
   could become card packages (Lua, or Phase 10 native), possibly preloaded on the card.
   Reasons: choice and app updates without firmware. Not for memory: built-in code runs
   from flash, and code loaded from the card has to sit in RAM.
   **Repositories (user, 2026-11-24):** built-in apps stay in this repo; card apps (only
   `pda.h`: Tiles, Units, later others) get their own repo when this work starts, and
   stay in `sdk/examples/` until then (`docs/decisions.md`).

### Phase 0 — Foundations
- [x] Repo skeleton, CMake for `sim/` and `firmware/`, `.clang-format`, CI build of both.
      (CI: `.github/workflows/build.yml` runs on every push to GitHub
      (github.com/BatteryJuice4/Almanac, since 2026-11-30; **public** since 2026-12-12): simulator + all tests (GCC 13,
      Ubuntu 24.04; a failed unit test gets a gdb backtrace) and the firmware. Green since
      2026-11-30.)
- [x] SDL simulator per §5a: 240×400 palette framebuffer window, mouse-as-stylus,
      keyboard buttons, headless mode with scripted input and screenshots.
- [ ] Firmware boots on the **bare Pico Plus 2 W** with no peripherals, enters serial-only
      test mode, and logs which devices are missing. (Code done and builds; needs a run
      on the board.)
- [ ] Bare Pico Plus 2 W smoke tests: both cores running FreeRTOS tasks, USB serial logging,
      Pstate sleep and wake from BOOTSEL or the always-on timer. (Code done: heartbeat
      tasks on each core, console `sleep <ms>`; needs a run on the board.)
- **Done when:** both targets build from a clean clone; the sim draws a test pattern in
  mono and color and saves a headless screenshot; the bare Pico Plus 2 W boots, reports both
  cores alive over USB serial, and survives a sleep/wake cycle.

### Phase 1 — Breadboard bring-up (Pico Plus 2 W + breakouts)
- [ ] Sharp memory LCD driver for the LS044Q7DH01 (SPI, VCOM via EXTCOMIN, partial line
      updates, turned to portrait). Verify the command format against its spec sheet.
      Keep the JDI 8-color mode possible for a later color panel.
      (Written 2026-11-25 from Sharp's spec LCP2111038A: our public driver repo
      `sharp-memory-lcd-driver`, submodule `third_party/sharp-memory-lcd-driver` (frames,
      rotation, changed lines only; `tests/unit/test_mip_lcd.c`), and `drivers/lcd_sharp.c`
      (PIO + DMA bus, power sequence, `-DPDA_LCD_FITTED=ON`); notes in `docs/display.md`.
      Pixel polarity and which edge is line 1 are not in the sheet: check on the panel.
      EXTCOMIN is the RTC's CLKOUT (below). Untested on hardware.)
- [ ] TSC2007 touch driver + calibration routine.
      (Written 2026-11-25 from TI's SBAS405A: our public driver repo `tsc2007-driver`,
      submodule `third_party/tsc2007-driver` (measurements, touch pressure, 3-point
      calibration; `tests/unit/test_tsc2007.c`), `drivers/touch_tsc2007.c` (pen task woken by
      PENIRQ, 100 samples/s only while touched) and the **Digitizer** screen
      (`apps/digitizer`, Settings ▸ Touch Screen, and at first start; calibration in settings
      via `os/touchcal.c`; `tests/ui/digitizer.txt`). Press threshold and X-plate
      resistance are placeholders until the panel is chosen. Untested on hardware.)
- [ ] TCA8418 keypad driver (9 buttons). Keep the button layer behind a HAL so Rev 1's
      direct-GPIO buttons drop in without app changes.
      (Written 2026-11-26 from TI's SCPS215G: our public driver repo `tca8418-driver`,
      submodule `third_party/tca8418-driver` (`tests/unit/test_tca8418.c`), and
      `drivers/keys_tca8418.c`: a **4 x 4 matrix** (ROW0-3 x COL0-3, diode footprints at all
      16 positions, fitted as needed; user, 2026-11-26) with the fitted buttons listed in
      `pins.h` `KEYPAD_MAP` (unlisted positions ignored), a task woken by INT (GP39), the
      EXP_3V3 switch (`board_tca_gpio_write`) and the status inputs
      (`board_tca_inputs`). Untested on hardware.)
- [ ] RV-3032-C7 RTC: time, alarms, 1 Hz CLKOUT, backup switchover + trickle charge.
      (Written 2026-11-25 from the Application Manual Rev. 1.3: our public driver repo
      `rv3032-driver`, submodule `third_party/rv3032-driver` (time, alarm, flags,
      temperature, CLKOUT, EEPROM configuration; `tests/unit/test_rv3032.c`), and
      `drivers/clock_rv3032.c` (`hal_rtc_*`, CLKOUT as the display's EXTCOMIN, off at power-on)
      on the new shared, locked I2C bus `port/rp2350/i2c.c`. Backup: Seiko CPH3225A
      supercap, charged from VDD through 7 kΩ (§8, 2026-11-25). Untested on hardware.)
- [ ] Battery % from the gated ADC divider (voltage → % lookup table for Li-ion).
      (Written 2026-11-26: `os/battery.c` (table, charging allowance;
      `tests/unit/test_battery.c`), `hal_battery_mv` from `drivers/power_bq25185.c` (divider
      read once a minute while awake, sense switch on only while reading), shown in
      Settings and returned by `pda_battery_percent()`. Table provisional until the real
      cell is measured. Untested on hardware.)
- [ ] BQ25185 charge-status pins read and shown (charging / full / on USB).
      (Written 2026-11-26 from TI's SLUSF65B: `drivers/bq25185.h` decodes STAT1/2 with the
      new USB sense line (TCA8418 ROW7, user, 2026-11-26) and the Qi status into
      `hal_power_source()` (new `HAL_PWR_FAULT`), status lines in the TCA8418's event
      queue so both edges arrive; `EVT_POWER` on every change; sim `power source ...
      fault`, `power battery MV`, `tests/ui/power.txt`. Untested on hardware.)
- [ ] Brightness wheel: power pin on → ADC sample → power pin off, a few times a second
      while awake, never while asleep. Smooth/debounce the reading, map it to backlight
      PWM, and save the level in settings.
      (Written 2026-11-26: `drivers/wheel_adc.c` reads the wheel every 250 ms while awake
      through the shared sense ADC, filters it (`drivers/wheel.h`: dead bands, hysteresis;
      `tests/unit/test_light.c`) and posts `EVT_WHEEL`; `os/light.c` sets the front light
      (`hal_light_set`, PWM on GP31, duty = level²), saves `light.level`, turns it off with
      the device; sim `wheel PCT|none`, `light is PCT`, `tests/ui/light.txt`. Front-light
      driver: TI TPS61160, §8 resolved, 2026-11-26. Untested on hardware.)
- [ ] FreeRTOS running, event queue delivering touch/key events.
- **Done when:** a test app shows touch coordinates, button names, time, and battery % on
  the real display.
  (The test app is written, 2026-11-26: **Hardware Test**, hidden, `app hwtest` on the
  console; `apps/hwtest`, `tests/ui/hwtest.txt`. It also shows the power source and the
  wheel/light, and draws the pen's trace to check calibration. Waits for the parts.)

### Phase 2 — Power management
**On hold until the Pico Plus 2 W arrives (user, 2026-11-26):** Phase 1 code is complete,
and Phase 2 is the next step, but it is written and tested *with the board in hand*, not
before. What it needs (all pins already in `pins.h`): Pstate sleep with powman wake on
PENIRQ (GP38), keypad INT (GP39; also carries USB VBUS, Qi and charger changes through
the TCA8418's event queue), RTC INT (GP44), expansion INT (GP2) and the NFC IRQ (GP7,
when "Wake on NFC tap" is on, `nfc_pico_sleep_prepare`); `hal_power_off` /
`hal_power_resume` on the board with the resume record in retained SRAM0;
`hal_power_can_off()` true once those are set up; stopping the power task's battery
reads and the wheel task's 4 Hz reads before sleeping; the light off, the display's
EXTCOMIN (RTC CLKOUT) kept running while the screen shows; when "off" (screen blanked)
the panel and its 5 V boost (GP30) off too, saving ≈ 90–100 µA. **Wake on NFC tap** (review,
2026-11-30): waking from Pstate reboots through `main()`, and the boot probe
(`nfc_pico_probe`) power-cycles the chip and `s_wake` is not persistent, so the tap that
woke it is lost: keep the wake state in `__persistent_data` and read the chip's wake-up
cause before the probe cuts its power. First tests on the bare board: wake from BOOTSEL and
the always-on timer, retained-RAM check, wake time < 100 ms.
**Written 2026-12-08 (untested on hardware; `docs/power.md`):** `port/common/power_off.c`
(`hal_power_off` into Pstate with the resume record in `__persistent_data`; powman slots
0-2 touch, keypad, RTC, slot 3 NFC when armed else the module INT; the RTC alarm plus the
AON timer; `hal_power_wake_cause`), and **background wakes** (`os/bgwake.c`: Mail's timed
checks and weather alerts by the RTC, the OS waking without the screen to run them;
`tests/ui/bgwake.txt`). Five wake lines for four slots: a 2N7002 from NFC IRQ onto keypad
INT decided by the user 2026-12-08, so slot 3 is always the module INT.
- [ ] Power manager: idle → Pstate with SRAM0 retained; wake on touch, keys, RTC alarm.
- [ ] Power gating for SD, IR, RM2, expansion.
- [ ] Measure and log sleep current.
- **Done when:** measured sleep current ≤ 0.3 mA on the breadboard rig (excluding breakout
  board LEDs/regulators, noted in the log) and the device wakes in < 100 ms.

### Phase 3 — UI toolkit (in simulator)
- [x] Framebuffer + dirty-rect partial updates. (Per-row dirty runs: the panel updates
      whole lines, so rows are the useful granularity.)
- [x] Original bitmap fonts (small, bold, large) at native resolution. (Plus std; sources
      in `assets/fonts/`, `tools/fontconv.py` generates `assets/gen/fonts.c`.)
- [x] Theme system (mono + color) and a Settings toggle that switches live.
- [x] Widgets from §4, menus, alerts, title tab.
- [x] Silkscreen area with soft buttons.
- [x] Launcher (app grid) in the Palm 3.x style. Categories (popup, Edit Categories,
      App > Category) and Sort Apps (A-Z default, Z-A, newest, oldest, largest, smallest,
      by category) added 2026-11-24; categories in the card's `PDA/launcher.json`.
      Apps' own categories (built-in apps' `os_app_t.categories`, a package's manifest
      `"categories"`; standard names in `pda.h` revision 2) file apps on a fresh device;
      the user's choice wins, "App's own" undoes it, deleted names are not made again
      (2026-11-24, `docs/decisions.md`).
- **Done when:** screenshot tests of every widget pass **in both mono and color themes**,
  and the launcher opens/closes a stub app. (Done 2026-11-18 in the simulator:
  `tests/ui/{controls,fields,lists,alerts,launcher,settings}.txt`.)

### Phase 4 — Storage and core apps
- [ ] LittleFS + microSD FAT; settings store. (All written: LittleFS on internal flash,
      settings store, microSD SPI driver + FatFs with FAT/exFAT. The SD stack is tested on
      the host against a simulated card and with `fsck.fat`; LittleFS and SD are untested
      on hardware.)
- [ ] Memo Pad, To Do List, Clock/Alarms, Calculator. (Done in the simulator with
      screenshot tests; hardware check pending.)
- [ ] Date Book and Address Book with `.ics` / `.vcf`. (Done in the simulator with
      screenshot and unit tests; hardware check pending.)
- [x] Graffiti-style recognizer + on-screen keyboard. (Done in the simulator: our own
      stroke set in `ui/stroke.c`, help chart, `tests/ui/{keyboard,writing}.txt`.)
- **Done when:** each app works in sim and on hardware; data survives power loss.

### Phase 5 — USB sync and firmware update
- [ ] USB mass storage exposing the data folder. (Done in code: the microSD card is the
      drive (data moved off internal flash for speed, see `docs/decisions.md`), SD SPI at
      25 MHz with 16 KB multi-block transfers, TinyUSB composite CDC + MSC in
      `port/rp2350/usb.c`, USB Sync screen (`tests/ui/usbsync.txt`). Untested on
      hardware; target ≥ 500 KB/s PC writes, check with `sdbench` and a PC copy.)
- [ ] UF2 update flow documented; BOOTSEL pinhole works. (Documented in
      `docs/firmware-update.md`; the pinhole needs the Rev 0 board.)
- **Done when:** editing a memo on the PC shows up on the device, and vice versa.

### Phase 6 — App platform
- [x] `pda.h` v1 frozen. (2026-11-20; implemented in `os/pda_api.c`, layout and values
      guarded at compile time by `os/pda_abi.c`.)
- [x] Lua VM with sandboxed bindings; app packages (`.pda` folder: `main.lua`,
      `icon.pbm`, `manifest.json`). (Lua 5.4.7, `firmware/lua/`; API reference in
      `sdk/README.md`; torture tests in `tests/unit/test_lua.c`.)
- [x] App manager: apps in the card's `PDA/apps/` are installed (copy them there); Delete
      App removes one. (`os/pkg.c`, `tests/ui/luaapp.txt`. Done in the simulator;
      hardware check pending.)
- [x] More controls (`pda.h` revision 3, user 2026-11-26): repeat button, scroll bar,
      table, gadget, date and time selectors, slider, progress bar, stepper, tabs, bitmap,
      in C and Lua (`sdk/README.md`; example `sdk/examples/controls.pda`,
      `tests/ui/newcontrols.txt`).
- [x] Control styles and more dialogs (`pda.h` revision 8, user 2026-12-08): see Current
      focus item 8 (`sdk/examples/styles.pda`, `tests/ui/styles.txt`).
- [x] Charts, month calendars, keypads, system icons and more styles (`pda.h` revision 9,
      2026-12-08): Current focus item 8 (`sdk/examples/widgets.pda`, `tests/ui/widgets.txt`).
- [x] Ink pads, hold buttons, gauges, ratings, grids, outlines, combo fields, toolbars,
      swatches (`pda.h` revision 10, 2026-12-08): `sdk/examples/toolkit.pda`.
- [x] Scroll panes (`pda.h` revision 11, 2026-12-08): `sdk/examples/longpage.pda`.
- [x] 256 controls at once (`pda.h` revision 12, 2026-12-08; 32 before).
- [x] More styles and a number dialog (`pda.h` revision 13, 2026-12-08):
      `sdk/examples/extras.pda`.
- **Done when:** a sample Lua app installs from SD, runs, and cannot crash the OS.

### Phase 7 — Radios and IR
- [ ] RM2 Wi-Fi/BT bring-up (power-gated, on demand). (Wi-Fi done in code: `port/rp2350/radio_wifi.c`
      on pico_cyw43_arch + lwIP/FreeRTOS, its own task on core 1; Settings ▸ Wi-Fi screen
      (`apps/wifi`, `tests/ui/wifi.txt`) with scan, join, up to 8 remembered networks (`/flash/wifi.json`, 2026-12-06), and Set
      Clock over SNTP; Wi-Fi On/Off is a saved user setting (`os/net.c`), turned off
      automatically for deep sleep and back on after waking; lost connections rejoin
      by themselves; console `wifi ...`.
      Untested on hardware.) **Beaming over infrared** (2026-11-26): IrDA SIR through a
      TFDU4101, our own protocol (`docs/beam.md` "Infrared"; `os/irlink.c`, `os/irbeam.c`,
      `port/rp2350/irda_pio.c` + `irda.pio`, sim `sim/irda_fake.c`, `tests/ui/irbeam.txt`,
      `tests/unit/test_irlink.c`); 2.6 KB of SRAM, its 8 KB buffer in PSRAM. Untested on
      hardware. Bluetooth LE: BTstack (`port/rp2350/radio_bt.c`, BLE only, shares
      the chip and radio task with Wi-Fi), saved On/Off and name (`os/bt.c`), Settings ▸
      Bluetooth screen (`apps/bluetooth`), **beaming between Almanacs** (`os/beam.c`,
      protocol in `docs/beam.md`; memos, contacts, events and to-do items from each
      app's Record menu), `tests/ui/{bluetooth,beam}.txt`, console `bt ...`. Untested
      on hardware. **Wireless keyboard**: one BLE keyboard (HID over GATT, boot protocol)
      paired from Settings ▸ Bluetooth with a passkey, reconnects by itself, typing and
      arrow keys everywhere (`os/hidkey.c`, `tests/unit/test_hidkey.c`,
      `tests/ui/btkeyboard.txt`); untested on hardware. **Phone link** (PDA side): pair a
      phone from Settings ▸ Bluetooth, protocol in `docs/link.md` (`os/link.c`): clock,
      notifications (Phone app), and sync of memos, contacts, events and to-dos on the
      Phone Sync screen (`apps/phonesync`); Web Bluetooth page `phone/web/` tested against
      the simulator (`tests/web/`, `tests/ui/phone.txt`); untested on hardware. Android
      companion app: later, on another computer.
- [ ] IR Remote app: learn and replay 38 kHz codes via PIO. (Done in the simulator:
      `apps/ir`, remotes as JSON in the card's `PDA/remotes/`, NEC recognised,
      `tests/ui/ir.txt`, `tests/unit/test_ir.c`. PIO driver `port/rp2350/ir_pio.c` + `ir.pio`
      written and builds; untested on hardware. Console `irsend <hex>`.)
- **Done when:** IR learns/replays a TV remote; Wi-Fi connects and disconnects cleanly
  with sleep current unchanged afterward.

### Phase 8 — Expansion modules
- [ ] Expansion bus driver, module detection via ID EEPROM, hot-plug handling. (Done in
      the simulator: `os/exp.c`, ID layout and connector in `docs/expansion.md`,
      `tools/mkmodid.py`, `tests/ui/expansion.txt`, `tests/unit/test_exp.c`. Board driver
      `drivers/modules_conn.c` written and builds; untested on hardware, and EXP_3V3 needs the
      Phase 1 TCA8418 driver.)
- [ ] Meshtastic module (XIAO nRF52840 + Wio-SX1262) + PDA Meshtastic client app over UART.
      (PDA side done in the simulator: our own bridge protocol `docs/meshtastic.md`
      (`os/mesh_proto.c`), service `os/mesh.c` (texts saved to the card's
      `PDA/mesh/messages.jsonl`, alerts, nodes), client `apps/mesh`, fake module
      `sim/mesh_fake.c`, `tests/ui/mesh.txt`, `tests/unit/test_mesh.c`. The module's
      bridge firmware is still to be written (`modules/meshtastic/`), on another computer.)
- [ ] **Environment Sensor module** (product 0x0004; SHT4x + BME280 + optional SCD41 on
      the expansion I2C; plan adopted by the user 2026-12-01, `docs/decisions.md`): our
      drivers `third_party/{sht4x,bme280,scd4x}-driver` (public repos), `hal_exp_i2c()` /
      `exp_i2c()`, `os/envsense.c`, the **Air** app (`apps/air`: readings, pressure
      trend, CO2, day/week graph, `PDA/air.csv` every 15 min while open; renamed from
      Weather, which is kept for the forecast app: Current focus item 7), sim module
      `sim/env_fake.c` (`exp insert env|env-basic`, `env temp ...`), `tests/ui/air.txt`,
      `tests/unit/test_{air,sht4x,bme280,scd4x}.c`. Done in the simulator; not yet:
      the module's schematic, logging while closed (needs an OS background timer + RTC
      wake, Phase 2), the SCD41's sleep current measured. Untested on hardware.
- [ ] Camera + QR, GPS, the keyboard sled, the audio module, the Maker module, the
      thermal camera, the fingerprint reader and the cellular module (done in the
      simulator, 2026-12-05/07, cellular in `docs/cellular.md`: `docs/camera.md`,
      `docs/gps.md`, `docs/keyboard.md`, `docs/audio.md`, `docs/maker.md`,
      `docs/thermal.md`, `docs/fingerprint.md`; the Maker brought the module API for apps,
      `pda.h` revision 7). The sled's chip bring-up is a
      checklist in `docs/keyboard.md` ("Bring-up checklist"). **Module ideas** (2026-12-01, plan
      adopted by the user the same day): `docs/modules.md`: camera + QR scanner (XIAO ESP32S3
      Sense; Camera, Photos, a QR service for Wi-Fi/contacts/events/memos/app installs),
      GPS, environment sensors, keyboard sled, audio, thermal camera, fingerprint, maker,
      cellular; with the shared OS work and the decisions to ask about first.
- **Done when:** plugging in the Meshtastic module launches the client; messages send and
  receive; unplugging is handled gracefully.

### Phase 9 — Custom hardware (see §10 for the PCB workflow)
- [ ] **Rev 0 carrier board:** Pico Plus 2 W soldered on as a module, plus all peripherals.
- [ ] Enclosure modeled around the Rev 0 KiCad STEP export; 3D-printed test fits.
- [ ] Bring-up on Rev 0; re-measure power.
- [ ] **Rev 1 main board:** bare RP2350 + RM2 + flash + PSRAM, 4-layer.
- [ ] Bring-up on Rev 1; re-measure power; final enclosure.
- **Done when:** the full device runs from its own battery on Rev 1 with sleep current
  ≤ 0.3 mA.

### Phase 10 — Native apps: C and Rust (user, 2026-11-26: Rust native first)
- When this needs `pda.h` v2 anyway, add the app's categories to `pda_app_t` too (agreed
  with the user 2026-11-24); until then native apps, like Lua apps, declare them in
  their manifest.
- [x] Native loader (2026-11-26, user's choices: a flat binary + function table, and
      `pda_malloc` in pda.h revision 4; `docs/decisions.md`): `app.bin` (`pda_native.h`:
      the image linked at address 0 with `--emit-relocs`, fixups for address words and
      Thumb MOVT, 64 KB load alignment when MOVT is used) loaded into the app heap
      (`os/native_bin.c`, `os/native_rt.c`, `port/common/native.c`, untested on hardware);
      the function table generated from pda.h in the append-only order of
      `sdk/native/pda_api.list` (`tools/pdaapi.py`); the simulator dlopens a private copy
      of `app.so` (the same source for the PC). Build: `sdk/native/pda_app.cmake`,
      `pda_app.ld`, `tools/mkpdabin.py`, `tools/pdabuild.sh`.
- [x] **Rust** (2026-11-26): the Almanac Rust SDK, its own repo `../Almanac-Rust` (os/ as
      a submodule): `pda-sys` (bindgen types + the table), the safe `pda` crate (App
      trait, `pda::app!`, controls, files...; pda_malloc allocator and a panic handler on
      the device, caught panics in the simulator), `cargo-pda` (`build --sim|--device`,
      `new`), Tally in Rust matching the Lua Tally's pictures (`tests/run.sh`). rustup is
      in `~/.rustup` / `~/.cargo` (the distribution's `/usr/bin/cargo` has no device
      target).
- [x] C template and example (2026-11-26): `sdk/templates/c`, `sdk/examples/tally-c.pda`
      (`tests/ui/tallyc.txt`: the same pictures as the Lua Tally). **Hedgerow** (2026-11-26),
      an original maze game in Rust (`../Almanac-Rust/examples/hedgerow.pda`), with a
      step-by-step guide in that repo's `docs/` ("Making a Game in Rust", user's choice:
      kept in the Rust repo, linked from `sdk/docs/src/native.md`). Almanac Studio makes
      and builds C and Rust projects (Phase 14). WebAssembly (e.g. WAMR) stays a later
      option.
- Native apps on the device: untested until the board arrives (XIP/PSRAM execution, the
      cache after loading code, the FPU; `port/common/native.c`).

### Phase 13 — Developer documentation (user, 2026-11-26)
- [ ] A doc site in `sdk/docs/` (Markdown built with mdBook, a build tool only): getting
      started, a first-app tutorial, events and the app's life, every control with
      simulator screenshots (generated by the screenshot tests, never by hand), drawing,
      files and storage, design guidelines (240 × 240 forms, anchors, mono first, Palm-like
      but original), packaging and installing, native C/Rust apps when Phase 10 lands.
      `sdk/README.md` stays the API reference it links to.
      (**Started 2026-11-26:** "Making Apps for Almanac", `sdk/docs/` (its README has the
      rules), all chapters above written in a first version (the native chapter rewritten
      when native apps landed, 2026-11-26); code quoted from tested examples by mdBook anchors (new tutorial app
      `sdk/examples/tally.pda`, `tests/ui/tally.txt`; Controls example gained a Basics
      tab); screenshots cropped from test references by `tools/docimages.py`
      (`sdk/docs/images.txt`, ctest `docs.images`); build `tools/docs.sh`. Builds clean
      with mdBook 0.5.4 (2026-11-26); pages checked in a browser. An "Almanac Studio" chapter (2026-11-26). 2026-12-01: "Control reference"
      (`control-fields.md`: every field, default and value of every control, checked
      against `firmware/lua/lua_pda.c`) and "Testing your app" (`testing.md`, quoting
      `sdk/examples/tests/tally.txt`, an app maker's test kept beside the app with its
      own `ref/`, ctest `sdk.example_test`; `copydir` now looks next to the script
      first). Still to do: review by a new reader.)

### Phase 14 — Almanac Studio, the app-making tool (user, 2026-11-26)
Like GB Studio or an IDE for this device. **Qt 6, C++, Linux/Windows/macOS, its own
repository** (`../Almanac-Studio`), like Almanac Desktop; never in this repo.
- [x] The simulator as a library (`os/`, `ui/`, `apps/`, `lua/` and a HAL that draws into
      a buffer instead of SDL), so Studio runs apps exactly as the device does, with the
      simulator's controls (time, battery, power source, NFC/IR fakes, panels).
      (Done 2026-11-26: `sim/simlib.h` + `pda_simlib`; the SDL window moved to
      `sim/front_sdl.c` behind `sim_front_t`, the HAL is `sim/hal_sim.c`, the boot loop
      `sim/boot.c`; the simulator's fakes through `simlib_command()` (script commands);
      `tests/unit/test_simlib.c`.)
- [ ] **First version done 2026-11-26** (`../Almanac-Studio`, its CLAUDE.md and README;
      `docs/decisions.md`): projects as `.pda` packages (template, open, SDK examples),
      Lua editor with highlighting and `pda.*` completion, Run / Restart / Stop on the
      embedded device with a syntax check first, console with clickable errors (file and
      line), simulator commands, panel and color, erase the device; tests run Tally and a
      failing app. Then (2026-11-26) icon editor, App Details (manifest), Check Package
      (the device's package rules) and Install to Card; then the **form designer**: forms
      are generated Lua (`forms/<name>.lua`, user's choice 2026-11-26, no new format or
      API; `docs/decisions.md`), shown live as the device draws them; then the
      **debugger** (breakpoints, stepping, call stack, variables) through
      `sim/debug.c` and the Lua runtime's line hook (unset on the device); then the
      designer's image control (bitmap editor, bits as hex in the generated Lua),
      several controls at once (align, same size, spread), and the Phase 13 guide in a
      Studio tab (read from `sdk/docs`, F1 on a `pda.*` call). Studio reads the guide's
      Markdown itself, so keep `sdk/docs/README.md`'s conventions or update Studio's
      `guide.cpp` with them.
      A forms file format, if the designer needs one, is a file format change: ask first.
- [x] A window like Godot's editor (user, 2026-12-11; Studio 0.7): a dark theme (Light
      as a choice), workspaces (Design, Script, Device, Guide), movable docks (Files,
      Scene, Controls, Inspector, Output, Problems, Debugger, Device), live Problems,
      Project Settings on one page, and a Project Manager start screen. Studio's
      CLAUDE.md "UI redesign".
- [x] Round 2 (user, 2026-12-11): Terminal and Device Shell tabs beside Output and
      Problems (`simlib_shell`); forms for C, Lua and Rust (`forms/<name>.form` plus
      generated code and handlers; `docs/decisions.md` 2026-12-11); code help over LSP
      (clangd, rust-analyzer); a test recorder and Tests tab (`simlib_run_script`, the
      SDK's script format); example previews from the screenshot tests; Find/Replace,
      Find in Files and a command palette; Help ▸ Build Tools; Copy Again, designer
      zoom, device screenshots. Studio's CLAUDE.md "Round 2".
- [x] Plugins for Studio, phases 1 to 4 (user, 2026-12-11): Lua in a sandbox plus helper
      programs; made in Studio itself (a Plugin project, Run loads it, tests, three
      examples). The guide's chapter is `sdk/docs/src/studio-plugins.md`: keep it in step
      with Studio's `docs/plugins.md`. Shared through the store (phase 4: `"kind":
      "plugin"`, `docs/store.md`; `../Almanac-Store`; Studio's Browse tab). Selling waits.
- [x] AI help (user, 2026-12-11; Studio's `docs/ai.md`): the tool server for AI programs (MCP,
      2026-12-11), then the **AI panel** (2026-12-12): a chat about the open project whose AI is a
      plugin (`studio.ai_provider`; Studio names no AI), changes to accept, usage and a monthly
      limit, `.aiignore`, Ask AI on problems, failed checks and forms. The guide's chapter is
      `sdk/docs/src/ai-providers.md`: keep it in step with Studio's `src/pluginai.cpp`. Tested
      with a pretend service only.
- [ ] Downloads (2026-12-14): an AppImage, a Windows installer and zip and a macOS disk image, made and
      started by every CI run (Studio's `packaging/`). An installed Studio has a copy of `sdk/`,
      `tests/ui/` and three of `tools/` beside it and sets `PDA_SIM_ROOT` (`sim_root_dir()`): a new file
      that Studio or the simulator reads while running must be in its `packaging/files.sh`. Unsigned;
      no release yet (the user decides).
- [x] C and Rust projects (2026-11-26, Phase 10): File ▸ New Project ▸ Language, Run builds
      with `tools/pdabuild.sh` first (errors open at their line), Install to Card builds
      `app.bin` and installs only what the device needs.

### Phase 4c — OS gaps (simulator first)
- [x] **Find**: the Find soft button searches memos, contacts, events and to-dos (and
      later Lua apps that opt in); results list, tap one to open it in its app.
      (Done 2026-11-22 in the simulator: `os/find.c` registry, results screen
      `apps/find`, `ui_prompt()` dialog, `tests/ui/find.txt`. Lua apps: not yet.)
- [x] **Auto-off / power manager logic** (software half of Phase 2): idle timer, Settings
      "Auto-off after 1/2/3 min", sleep on the power button, wake on tap, button, alarm,
      module INT; never during USB sync, a phone-link session or an active beam
      (`docs/link.md`). Simulated sleep logged with `--power-log`.
      (Done 2026-11-22 in the simulator: `os_power_off()` / auto-off in `os/os.c`,
      `hal_power_off()` + `hal_power_resume()` (the app to reopen and the alarm slots,
      incl. a snooze, kept in retained RAM), Settings ▸ Power ▸ Auto-off, `OS_APP_STAY_AWAKE`,
      `tests/ui/autooff.txt`, script `power state on|off`. **Board:** `hal_power_can_off()`
      returns false until the wake pins (PENIRQ, keypad INT, RTC INT) are in `pins.h` and
      set up as powman wake sources, so a bare board stays on.)
- [x] **Private records**: a password in Settings; mark memos/contacts/events/to-dos
      private; Show / Hide / Mask private records.
      (Done 2026-11-22 in the simulator, file formats agreed with the user: `os/priv.c`,
      `os/sha256.c`, Security app in the launcher (`apps/security`; like the IIIxe, not a
      Settings row), "Private" check box in each edit screen, masked/hidden rows, Find
      skips them, `ui_prompt_secret()`, `tests/ui/private.txt`, `tests/unit/test_priv.c`.)
- **Done when:** each has screenshot tests in mono and color, and Find + auto-off work
  on the bare Pico Plus 2 W where possible.

### Phase 4d — More built-in and Lua apps (original designs only, §9)
- [x] Sketch Pad: freehand drawing notes with the stylus, saved as images on the card.
      (Done 2026-11-22 in the simulator: `apps/sketch`, PNG files in the card's
      `PDA/sketches/` (format in `docs/decisions.md`), fine/bold pens, eraser, ink color in
      color mode, `tests/ui/sketch.txt`, `tests/unit/test_sketch.c`.)
- [x] A game in Lua (an original puzzle or a generic card game; not a copy of a specific
      game), doubling as an SDK example. (Done 2026-11-22: **Tiles**, a sliding-tile
      puzzle (traditional, public domain), `sdk/examples/tiles.pda`, `tests/ui/tiles.txt`.
      Installed by copying to the card like any Lua app.)
- [x] Expenses (date, amount, category; CSV export). (Done 2026-11-22 in the simulator:
      `apps/expense`, data in the card's `PDA/expenses.csv` (format in `expense_db.h` and
      `docs/decisions.md`), Export writes the period shown to `PDA/export/`,
      `tests/ui/expense.txt`, `tests/unit/test_expense.c`.)
- [x] Reader: long `.txt` / `.md` files from the card with bookmarks. (Done 2026-11-22 in
      the simulator: `apps/reader`, books in the card's `PDA/books/`, place and bookmarks in
      `PDA/books/bookmarks/<book>.json`, reads a few KB at a time (new `hal_fs_seek`),
      `tests/ui/reader.txt`, `tests/unit/test_reader.c`.) EPUB and HTML books added
      2026-12-05 (user): converted once to text in `PDA/books/.cache/`, chapters from the
      contents, our own `os/inflate.c` + `os/zip.c`; `docs/reader.md`, `tests/ui/epub.txt`,
      `tests/unit/test_book.c`.
- [x] World Clock (uses `os/tz.c`). (Done 2026-11-22 in the simulator: `apps/worldclock`,
      home plus four cities chosen from the built-in zones, saved as `wclock.1`..`4`,
      `tests/ui/worldclock.txt`.)
- [x] Unit converter (Lua, SDK example). (Done 2026-11-22: **Units**,
      `sdk/examples/units.pda`, `tests/ui/units.txt`.)
- **Done when:** each app has screenshot tests in mono and color.

### Phase 12 — NFC and wireless charging (agreed with the user 2026-11-24)
Internal, not modules. Decisions in `docs/decisions.md` (2026-11-24).
- [ ] NFC layer: HAL (`hal_nfc_*`), simulated NFC in the sim (fake tags and readers),
      tag model, NDEF, reading/writing NTAG/Ultralight, Type 4, MIFARE Classic with known
      keys, info for secure cards; emulation (the same responder code runs the sim's
      fake tags). Saved tags: `<name>.bin` + `<name>.json` in the card's `PDA/nfc/`.
      (Done 2026-11-24/25 in the simulator except MIFARE Classic's sectors (Crypto-1,
      from the paper): `os/{ndef,nfc_tag,nfc_emu,nfc_read,nfc_file}.c`, `sim/nfc_fake.c`,
      script `nfc tag|away|written|phone`, `tests/unit/test_nfc.c`.)
- [ ] NFC app: read, show, save, write, emulate saved tags. (Done 2026-11-25 in the
      simulator: `apps/nfc`, Utilities; acts as a saved tag read-only; writes links, text
      or a copy; `tests/ui/nfc.txt`. Untested on hardware.)
- [ ] Beam over NFC: small records straight over NFC (one device acts as a tag), bigger
      ones hand over to Bluetooth.
      (Done 2026-11-25 in the simulator: `os/nfcbeam.c`, each device acts as a writable
      "beam inbox" tag while on; beams up to 2 KB are written into it, bigger ones go
      over Bluetooth to the address in the inbox; Beam's dialog does both; protocol in
      `docs/beam.md`; `tests/ui/nfcbeam.txt`. Listening while on must be measured on
      hardware (§3 rule 7).)
- [ ] Settings: "Wake on NFC tap" (off by default); wireless charging status.
      (Done 2026-11-25 in the simulator: Settings ▸ NFC "Wake on tap" (`nfc.wake`, armed by
      the OS when turning off) and the power line under Auto-off; `hal_power_source()` +
      `EVT_POWER`, the pad and USB wake it; script `power source`, `tests/ui/power.txt`.
      Board: `drivers/power_bq25185.c` since 2026-11-26 (Phase 1), untested on hardware.)
- [ ] MIFARE Classic: read sectors with known keys (Crypto-1 from the published paper,
      no key cracking). (Done 2026-11-25 in the simulator: `os/mifare.c`, default keys
      plus the user's `PDA/nfc/keys.txt`, read into the NFC app; the sim emulates a Classic
      card (`sim/nfc_fake.c`) so the reader is tested against the cipher; cipher checked
      against the published trace and an end-to-end read in `tests/unit/test_nfc.c`,
      `tests/ui/nfc.txt`. Untested on real cards.)
- [ ] ST25R3916B driver (our own, from the datasheet); pins once the schematic has them
      (ask first, §6). Untested on hardware until the parts arrive. **Bring-up plan written
      2026-11-25 (user chose "driver plan only"): `docs/nfc-driver.md`** — SPI protocol,
      power-up, RF framing (the parity-pass-through mode MIFARE needs), card emulation,
      wake-up mode, IRQs, the `hal_nfc_*` mapping, and what must be verified against the
      datasheet first. (2026-11-25: the datasheet DS13541 Rev 8 was obtained and the
      driver's foundation written and host-tested. The driver is its own MIT-licensed repo
      (github.com/BatteryJuice4/st25r3916b-driver), vendored here as the submodule
      `third_party/st25r3916b-driver`: `include/st25r3916_regs.h` (full register map, commands,
      SPI framing from the datasheet) and `{include,src}/st25r3916.{h,c}` (a transport-injected
      core: register/FIFO/interrupt/command access and `st25r3916_probe()`, no Pico SDK or
      pins, tested by `tests/unit/test_st25r3916.c`). Change the driver upstream and move the
      submodule forward, not in place. The **NFC-A reader RF flows are written and host-tested**
      (2026-11-25): `st25r3916_field_on`/`field_off` (power-up, oscillator, regulators,
      field-on with guard time), `st25r3916_transceive` (FIFO TX/RX with CRC/parity/anticollision
      framing), `st25r3916_nfca_request`/`nfca_select` (REQA/WUPA + the anticollision/SELECT
      cascade → UID/ATQA/SAK), and **NFC-A card emulation** `st25r3916_listen_start`/`poll`/
      `respond`/`stop` (chip answers REQA/anticollision/SELECT from PT_Memory, host handles the
      higher-layer frames), and **wake-up mode** `st25r3916_wakeup_start`/`cause`/`stop`
      (low-power tag detection by periodic amplitude/phase measurement — the mechanism behind
      "Wake on NFC tap"), with the unit test's fake card, fake reader and measurement commands.
      There is also an **analog-config table** (`set_analog_config`/`apply_analog_config`): the
      RF flows apply a board-supplied `{event,reg,mask,value,space}` table at each event, so our
      antenna's receiver/modulation values go in `drivers/nfc_st25r3916.c`, not the shared driver.
      **Multi-card collision resolution** (bit-by-bit anticollision, `collided` flag) and
      `st25r3916_nfca_halt` (HLTA, to find each card in turn) were added 2026-11-25.
      **Other protocols** (2026-11-25): `field_on_tech`/`set_tech` (A/B up to 848 kbit/s,
      FeliCa 212/424), ISO 14443-B (`nfcb_poll`/`attrib`/`halt`), FeliCa (`nfcf_poll`) and
      ISO 15693 (`nfcv_inventory`/`transceive`, coded by the driver in stream mode); the
      assumptions to check on a chip are in the driver's README.
      **Board file** (2026-11-25): `drivers/nfc_st25r3916.c` implements `hal_nfc_*` on the driver
      (pins above, load-switched, IRQ semaphore, listen task, wake-on-tap hooks for Phase 2's
      power-off); without a chip it reports none, as before. Still to come: the board's own
      analog values for our antenna (tuned on hardware), and calling the wake hooks once
      turning off works (Phase 2).)
- **Done when:** on hardware, the app reads, writes, saves and emulates a tag a phone can
  read; a memo beams over NFC; the device charges on a pad; sleep current with wake on
  NFC tap is measured and logged.

### Phase 11 — Desktop companion app ("Almanac Desktop"; like JPilot)
Decided 2026-11-22 (`docs/decisions.md`): **Qt 6, C++**, one code base for Linux,
Windows and macOS. **Not Electron** (user's choice). Not Tauri: its
desktop webviews have no Web Bluetooth, so it would need native BLE code anyway.
- **Its own repository** (user, 2026-11-24): `../Almanac-Desktop`
  (github.com/BatteryJuice4/Almanac-Desktop, public since 2026-12-01), with
  its own CLAUDE.md, README and build. It pulls this repo in as a git submodule (`os/`),
  pinned to a commit, and builds the shared sources listed in `firmware/shared.cmake`.
  Keep the device OS and the desktop app in separate repos; never add desktop code here.
- Reuses the firmware's own C file-format code (`os/vtext.c`, `os/json.c`, the apps'
  `*_db.c`) so the PC and the device always agree on `.ics` / `.vcf` / `.md` / `.json`.
  That shared code must stay free of Pico SDK and UI dependencies. After changing it or a
  file format, move the desktop repo's `os` submodule forward and run its tests.
- Bluetooth sync uses Qt Bluetooth and the existing PDA Link protocol (`docs/link.md`).
- Qt is LGPLv3: link it dynamically, record it in `docs/third-party.md` and
  `docs/licensing.md` before shipping.
- Windows and macOS are built and tested by the desktop repo's GitHub Actions (since
  2026-12-01, which also makes and starts what people
  download, since 2026-12-12). `sim/fs_posix.c` builds with MinGW: keep it portable
  (no `fstatat`/`d_type`; rename replaces and remove takes empty folders on Windows too).
  Only Linux builds here. Qt dev packages need a few hundred MB:
  check free disk space first (the project drive had ~1.8 GB free on 2026-11-22).
- [x] Stable record IDs and change times (§8.4, approved 2026-11-22). (Done 2026-11-24 on
      the device side: `os/recid.c`; vCard UID + REV, iCalendar UID + LAST-MODIFIED/DTSTAMP,
      to-do `"id"` + `"changed"`, memos by file name and file time; `docs/decisions.md`.
      The To Do limit went from 100 to 1,000 items.)
- [ ] View and edit calendar, contacts, memos and to-dos from a folder or a mounted card.
      (First version done on Linux 2026-11-24: Qt 6 Widgets, one tab per app on the
      device's own `*_db.c` code, saves straight to the card; the desktop repo's README.
      Windows/macOS builds on CI since 2026-12-01. Repeats, alarms, undo, search in
      everything, the sync's changes shown first, Studio's look: 2026-12-12.)
- [x] The card's sketches, photos and books (2026-12-14): looking, copying out, adding books.
- [ ] Two-way sync over USB (card as a drive), keeping both copies on a conflict.
      (Done on Linux 2026-11-24: File ▸ Sync with Card, `src/sync.cpp` in the desktop
      repo, a merge on the first sync, `tests/test_sync.cpp`; checked when the device's USB drive
      works on hardware.)
- [x] Backup and restore of the card's `PDA/` folder. (Done on Linux 2026-11-24: dated
      plain-folder backups on the PC, restore backs the card up first and swaps the copy
      in only when complete; `src/backup.cpp` in the desktop repo.)
- [x] Install Lua apps (`.pda`) and firmware updates (UF2). (Done on Linux 2026-11-24:
      Apps on Card (list, install, delete with the device's `pkg.c`) and Update Firmware
      (UF2 checked, copied to the RP2350 boot drive); the copy to a real device is untested.)
- [x] Sync over Bluetooth LE (PDA Link). (Done 2026-11-24: File ▸ Sync over Bluetooth,
      `src/linksync.cpp` in the desktop repo, tested against `pda-sim`'s TCP bridge;
      untested with real Bluetooth hardware. Memos now keep their private mark over the
      link, `docs/decisions.md`.)
- [x] Import / export for Google, Outlook, Thunderbird (standard files). (Done 2026-11-24:
      File ▸ Import / Export, `src/transfer.cpp` in the desktop repo: .ics events and
      tasks, .vcf, CSV from each program, Outlook CSV out, memos as text files.)
- **Done when:** a memo, contact, event and to-do edited on each side ends up on both
  after a sync, on Linux, Windows and macOS.

---
25. **The lid screen's options in the simulator (2026-12-21; `docs/phone.md` "The lid screen"):** front-lit e-paper
   or a memory LCD; `hal_lid_kind/refresh/light*`, full refreshes against ghosting, the Lid light setting, the
   flat-battery picture; `tests/ui/fliplid.txt`. Also 2026-12-21: CLAUDE.md shortened (this file), fuzz testing
   (`tools/fuzz.sh`; two bugs fixed), the memory audit (`docs/memory-audit.md`).

26. **Tiles and home icons, `pda.h` revision 67 (2026-12-21, for the Home Assistant app; user: "make any needed new UI
   elements"):** `PDA_CTL_TILES` (`ui/tiles.c`): a grid of tiles in 1-4 columns, each a name, a state and a system icon,
   dark when on, dotted when it can't be used; a tap or a hold (600 ms) tells the app; rows scroll with a drag; on a
   phone each tile is a spot. `pda_ctl_tiles`, `pda_tiles_set/get/remove/count`; Lua `pda.tiles{}`, `pda.tile`,
   `pda.tiles_set/remove/count`; eight new system icons (bulb, plug, thermometer, blinds, play, fan, door, power).
   The on/off switch it also needed was there already (`PDA_STYLE_CHECK_SWITCH`). Example `sdk/examples/rooms.pda`,
   test `tests/ui/ctltiles.txt`.

27. **Product barcodes and scanning for apps, `pda.h` revision 68 (2026-12-21, for Inventory's barcode scanner; the
   overnight plan):** our own EAN-13 / UPC-A / EAN-8 reader on the camera module (`modules/camera/src/ean.c`, beside
   quirc; the protocol's symbology 4 = EAN-8 added), run by the simulator on its pictures too; `tests/unit/test_ean.c`
   (never a wrong read over a sweep of sizes, blur, ink spread, light and noise). `pda_scan_code` (`os/scan_dlg.c`): a
   dialog with the viewfinder for any app, the camera on only while it is open; Lua `pda.scan_code`. Camera's Scan mode
   shows a barcode's number with Copy. Example `sdk/examples/scanner.pda`, test `tests/ui/scancode.txt`; the module's
   firmware compiles with it (ESP-IDF 5.5). Untested on hardware.

28. **SFTP, a FileZilla-style app (2026-12-21; user: "a filezilla style app for viewing and downloading / uploading
   files between a computer and the SD card"; `docs/transfer.md`):** `apps/transfer/`: sites in `/flash/transfer.json`,
   tabs Card / Computer / Queue, folders sent whole, Replace / All / Skip, downloads through `.part`, rename / delete /
   new folder on the computer, a queue of 256 with cancel. Over libssh2's SFTP, non-blocking; what it shares with
   Terminal moved to `os/ssh_util.c`; `os_set_timeout_soon()` added so an app's timer does not push back the
   toolkit's (a held row's). Named SFTP in the launcher ("Transfer" is a bank transfer in the translations). Tests
   `tests/ui/transfer.txt` and `tests/ssh/sftp_test.sh` (a real OpenSSH server). Untested on hardware.

29. **The bring-up kit (2026-12-21, the overnight plan; `docs/bringup.md`):** the console's `bringup`
   (`port/common/bringup.c`): every part, the port check, tests that make the parts do something (light ramp,
   buzzer, motor, wheel, 64 KB through the card, a Wi-Fi scan), then the power states held for a set time,
   ending in Pstate if asked; `status` now says the last Pstate's length and retained-RAM result.
   `tools/bringup.py` drives it over USB serial, reads a PPK2 (`ppk2-api`) or asks for each reading, and
   writes `docs/bringup/<date>-<device>.md` and rows in `docs/power-log.md`. Tests: `unit.test_port`
   (`test_bringup`) and `tools.bringup` (a replay, and a live run over a pseudo-terminal). Untested on hardware.

30. **The flip phone's parts on paper (2026-12-21, the overnight plan; `docs/phone-parts.md`):** Cat-1bis modems
   with VoLTE (1.1-3 mA asleep) against 5G RedCap (voice optional), the chip and screens, standby estimates
   (1.5-2.9 mA: 500-960 mAh for two weeks of standby, about 1,500 mAh with light use), and the bigger risk:
   carriers' VoLTE acceptance, to test with the user's SIM on evaluation boards first. Nothing measured.

31. **Cost review (2026-12-21, the overnight plan; `docs/cost-review.md`):** a sheet of steps in the parts workbook
   ($145.74 → about $131 keeping everything with Rev 1 and batches of 50-100, $113 with NFC/Qi/IrDA as options,
   $87-105 with the 3.16" LS032 panel, which needs larger fonts); $100 needs a choice by the user.

32. **A first public release, prepared (2026-12-21, the overnight plan; nothing tagged or published):**
   `docs/releasing.md` (version numbers: OS 0.1.0, build number, `pda.h` revision, the release set; the checklist;
   the user's decisions), `CHANGELOG.md`, `CONTRIBUTING.md`, `NOTICES.txt` from `tools/notices.py` (ctest
   `tools.notices_up_to_date`), and a one-page project site in `site/` with pictures from the simulator
   (`tools/site.sh`).

33. **FM / AM radio (2026-12-25; user: "Your plan sounds perfect", the radio API in `pda.h` and the presets file
   approved; `docs/radio.md`):** the Si4735 driver from AN332 (`third_party/si4735-driver`, its own MIT repo, an RDS
   decoder with it; `tests/unit/test_si4735.c`), the service `os/radio.c` (regions and bands, presets in
   `PDA/radio/presets.json`, the signal and RDS once a second, dozing instead of off while it plays, taking turns with
   music, the sleep timer, `EVT_RADIO`), `pda.h` revision 69 (`pda_radio_*`, `PDA_FEAT_RADIO`, `PDA_EVT_RADIO`; Lua
   `pda.radio_*` and `radio(changed)`), the Radio app (`apps/radio`: band, seek and step, presets with Undo, scan,
   sleep timer, mute, region; its antenna in the title row while it plays), Clock's "Wake to radio" (the buzzer if
   the receiver fails; `exp_settle()` and `os_modal_wait_ms()` for it), the Radio module (product 0x000B) and a
   fake Si4735 in the simulator (`sim/radio_fake.c`: `exp insert radio`, script `radio ...`). Tests
   `tests/ui/radio.txt`, `tests/ui/radio_keys.txt` (the phone) and `tests/ui/radiowake.txt`. No schematic; untested on hardware.
34. **Waking with a module in (2026-12-25, user):** the Almanac goes back to the app the user had instead of opening
   the module's app again; Settings > Parts > "Open a module's app on waking" (off as it comes) brings the old way
   back (`os/exp.c`, `apps/parts`). Test `tests/ui/expwake.txt`. Untested on hardware.
35. **Bring-up from the card (2026-12-25; the no-hardware plan, item 1):** `PDA/bringup/run.txt` runs the
   console's `bringup` at the start without USB (beeps, a countdown, a time-stamped `log.txt`, the Pstate result
   on the next start); `tools/bringup.py --card-log --ppk2-csv` measures each state from the PPK2 app's
   recording; `port_wake_note()` in `port.h` (all four ports). `docs/bringup.md`. Untested on hardware.

36. **The no-hardware plan, items 2-4 (2026-12-25):** proposals for the front light, the Qi receiver and NFC near
   the coil (`docs/parts-proposals.md`); notes for the Radio module's board (`modules/radio/README.md`, no
   schematic: `hardware/` waits for the user); **encrypted Matrix rooms in Chat 1.6** (the Apps repo): vodozemac
   0.12 and matrix-pickle copied into `crates/matrixapi` and made to build without std (Apache-2.0, changes in their
   `ALMANAC.md`; 145 tests, among them vodozemac's checks against libolm), then `crates/matrixapi/src/e2ee.rs`:
   device and one-time keys, room keys by Olm, reading and writing Megolm lines, lines waiting for their key, saved
   sealed. Not yet: verification, cross-signing, key backup. Chat grew from 267 to 585 KB. `docs/licensing.md`.

37. **Cross-signing and verification in Chat 1.7 (2026-12-25, user; the Apps repo):** `crates/matrixapi`'s
   `ssss.rs` (secret storage, recovery keys, passphrases), `xsign.rs` (cross-signing identities, setting them up
   with the password, signing devices and people, secrets shared between the user's devices) and `verify.rs`
   (SAS: 7 emoji or numbers, by to-device messages or in a room). Chat: Options ▸ Encryption... (Set Up, Verify,
   Recovery Key), Matrix ▸ Verify Person..., lines from an unsigned device marked. Chat grew to 655 KB. Found on
   the way: **dialogs dropped an app's network news** (`EVT_APPNET`), so an app waiting for an answer while showing
   a dialog waited for ever; `ui/modal.c` now keeps up to 12 and posts them again when the dialog closes. Tests:
   the Apps repo's `tests/chat_matrix_keys.txt` and 7 matrixapi tests. Not tested against a real server or Element.

38. **Older Matrix lines and QR codes (2026-12-25; the Apps repo, Chat 1.8):** `crates/matrixapi/src/keys.rs`: a
   line waiting for its key is asked of the user's other verified devices and read from the server's key backup
   (one session at a time; its key from the recovery key or another device); keys are given to the user's own
   verified devices and added to the backup; lines read with a backup key are marked. `verify.rs`: verifying by
   showing a QR code (the protocol and tests; Chat does not offer it yet, since `PDA_CTL_QR` takes text and the
   code is binary). Chat sends requests waiting for one of its four places as soon as one frees. Chat 676 KB.
   Tests: the Apps repo's `tests/chat_matrix_backup.txt`, 7 more matrixapi tests. Not tested against a real
   server or Element.

39. **pda.h revision 70: QR codes of any bytes (2026-12-25, user):** `pda_ctl_set_qr_bytes(id, data, len)`
   (`PDA_CTL_QR`'s contents with zeros in them; `pda_ctl_set_long_text` stops at the first); Lua's `pda.qr` and
   `pda.set` on a code pass the string's bytes; the Rust SDK's `ctl::set_qr_bytes`. Test `tests/ui/qrbytes.txt`
   (its code read back with zbarimg). For **Chat 1.9** (the Apps repo): Matrix verification by QR code, a Verify
   screen with the code, Scanned, Emoji and Stop (`tests/chat_matrix_qr.txt`). Not tested against Element.

40. **Modules as cartridges; Rev 0 placement redrawn (2026-12-25, user):** the expansion connector is a card-edge
   cartridge slot at the top rear (Samtec HSEC8-120-01-L-RA, 2 x 20; the 18 signals with grounds between, 25-38
   reserved; `docs/expansion.md`), NFC and Qi one combined coil on the battery, the battery 10 mm lower for the
   module bay. `hardware/rev0`: gen.py (sheet 11's J9), footprints.py (the socket, pads placeholders), place.py,
   new pictures and STEP; ERC clean, DRC with no overlaps. Parts workbook: the slot priced ($156.21 Rev 0).

41. **The bottom edge, side keys, a stereo codec (2026-12-25, user):** USB-C centred on the final board (Rev 0
   keeps the module's own port), two speakers either side of it with the **TLV320DAC3101** (the driver gained
   `dac3100_set_chip`, upstream 47d8866, test `test_dac3101_stereo`; `AOUT_DAC3101` in `pins.h`), power and volume
   on the right side. Rev 0: `pins.h` KEYPAD_MAP gains KEY_VOL_UP (ROW0/COL3) and KEY_VOL_DOWN (ROW1/COL3); sheet
   06 and place.py put three B3U-3000P side switches at the right edge and the buzzer at the bottom edge; ERC
   clean, DRC with no overlaps, new pictures and STEP. Parts workbook: $157.58. The cartridge's size rules in
   `docs/expansion.md` from Samtec's drawings (card 2.2 mm above our board, not 1.25: the slot board is left for the
   user to confirm).

42. **The slot board, the case lip, the click detent; the headphone jack (2026-12-25, user):** `hardware/slot`
   (gen.py: schematic and first board; the HSEC8 socket on a 30 x 15 mm, 1.0 mm board with 40 castellated pads),
   footprints `SlotBoard_Castellated_40` and `SlotBoard_Land_40` (rev0/footprints.py); Rev 0's J9 is now the land
   pattern (netlist unchanged). ERC 0 on both boards; DRC: no overlaps (unrouted). The case covers the bay's lower
   10 mm and a click detent holds a module (`docs/expansion.md` size rules). The final board's headphone jack on the
   bottom edge near the left corner. Concept renders: the lip, a pulled-out view (`sheet-lip.png`), the jack.
   Parts workbook: the slot board, $159.08.

43. **Routing both boards, first pass (2026-12-26, user):** `hardware/tools/route.py` (Freerouting 2.6, portable
   Java 25 in `~/.local/opt`; leaves named nets and parts for the user, keeps copper off the edge, puts necked
   tracks back to their class's width), `pour.py` (ground on both layers), `stitch.py` (ground vias: a grid, one per
   cut-off piece, thermal vias in exposed pads, links to cut-off pins; never in a keep-out). **The slot board**
   is fully routed with ground poured: DRC 0 violations, 0 unconnected. **Rev 0**: every net but the user's
   routed except 14 signals in crowded spots, ground poured and stitched (about 540 vias); DRC has no copper
   violations; 79 items left open (the user's, the 14, and ground pieces shut in by tracks), listed in
   `hardware/rev0/README.md` "Routing". Not reviewed by the user.

44. **Rev 0 on 4 layers, routed again (2026-12-26, user):** the user chose 4 layers after the 2-layer pass
   (`docs/decisions.md`): In1.Cu a solid ground plane, In2.Cu signals, the antenna keep-out on all layers,
   clearance 0.15 mm. Freerouting on every net but the user's (2 h 34 min, then passes over the crowded U2 / U9 /
   U11 areas), new `hardware/tools/reach.py` (one pad to the rest of its net: grid search over the signal layers
   with vias) and `viagrid.py` (ground stitching and thermal vias on any layer count), ground poured on the outer
   layers with 724 vias to the plane. DRC: no copper violations; open are the user's sections and two signals left
   for the user (NFC_XTO at U11, KEY_RESET at U9). Parts workbook: the 4-layer board $3.50, base device $161.58.
   `hardware/rev0/README.md` "Routing". Not reviewed by the user.

45. **Rev 0 fully routed with fastroute (2026-12-27, user):** the modified fastroute from the routing project
   (`route_cli.py`, `--clear`, `protect_escapes`), five full runs with placement fixes between them: U11 (NFC)
   turned and its passives put beside their pins; the TPS63802 loop as TI's layout example, hand-drawn and locked;
   the charger's ISET/ILIM/TS parts on their pins' side; D16 and R28 off U9's escape paths; pin swaps on the TCA8418
   (EXP_DET COL6 / CHG_STAT2 ROW5, RTC_INT COL7 / CHG_STAT1 ROW4) in pins.h, gen.py, sheets 04 and 06. The best run
   finished with `reach.py`; new `hardware/tools/widen.py` (necked power tracks back toward their class width);
   VSYS, VCHG_IN and BAT_CONN (now in the Power class) at 0.4 mm; `viagrid.py` stitching and 15 thermal vias.
   **DRC: 0 unconnected, 0 copper violations**; parity unchanged (225). `hardware/rev0/README.md` "Routing",
   `docs/decisions.md`. Not reviewed by the user (the TPS63802 loop, J1 and the thermal pad wait for that).

46. **Rev 0 silkscreen, kicad-happy review, second placement and routing pass (2026-12-27, user):** new
   `hardware/tools/silk.py` (reference labels kept where clear, else moved to the nearest clear spot by the part);
   J9's outline off its pads; U1's antenna keep-out on all four layers. The kicad-happy PCB review found decoupling
   and power parts 5-48 mm from their pins (U2, U5, U6's inductor and diode, the load switches, U17/U18, C1/C2 and
   more): new `hardware/tools/near.py` moved 29 parts to 0.1-3 mm from their pins; three fiducials; the board
   re-routed with fastroute (two full runs, leftovers by hand and with `reach.py`, which no longer puts a via in or
   touching an SMD pad). **DRC: 0 unconnected, 0 copper violations, no via in a pad**; parity unchanged (225); the
   second review left only accepted findings (`hardware/rev0/README.md` "Routing"). Not reviewed by the user.
47. **Rev 0 layout approved by the user; JLCPCB assembly files** (2026-12-27): `hardware/rev0/fab/` holds
   `jlc_bom.csv` (186 parts, 66 kinds), `hand_fit.csv` (24 parts, 12 kinds) and `jlc_cpl.csv`, the pick-and-place
   file from new `hardware/tools/jlc_cpl.py` (the BOM's parts only; all on the top, so Economic assembly).
   Rotations are KiCad's: 52 parts listed in `orientation_check.csv` to check in JLCPCB's preview.
   Gerbers and drill (new `hardware/tools/jlc_gerbers.sh`): `fab/gerbers/` and `fab/gerbers.zip`, checked with
   kicad-happy's Gerber analyzer (complete, 80 x 130 mm, 1378 vias).
   `hardware/rev0/ORDERING.md`: the ordering checklist. Fixed on the way: the side keys SW1/SW4/SW8 carried the front
   keys' part number; now Omron B3U-3000P, LCSC C963349, as their footprint (schematic and `gen.py`).
48. **Slot board reviewed and its Gerbers made** (2026-12-28): ERC, DRC and parity clean (footprint fields synced);
   every kicad-happy analyzer, findings accepted in `hardware/slot/README.md`; castellations checked against JLCPCB's
   rules; `hardware/slot/fab/gerbers.zip` (`jlc_gerbers.sh` now handles 2-layer boards); ordering steps in
   `hardware/rev0/ORDERING.md` section 5.
49. **Slot board BOM and pick-and-place** (2026-12-28, user): JLCPCB fits the socket (`jlc_bom.py --assemble J1`);
   `jlc_cpl.py` now places each part by its body's centre (Fab outline), which also moved J5, J6 and U15 on the main
   board's CPL; ORDERING.md section 5 lists what differs (2 layers, 1.0 mm, castellated, Standard assembly, rails
   kept off the socket's side).
50. **Pre-order review of both boards and their fab files** (2026-12-28, user): `hardware/FAB-REVIEW.md`. Fixed: U15
   was the TFDU4101-TT3 (taped for top view) on a side-view footprint, now the TR3 (C222419); "Almanac Rev 0
   2026-12" on the back silkscreen; the board's footprints synced with the schematic (DNP, board-only, fields).
   Every LCSC number looked up (stock for 5 boards), CPL positions checked against the pads, fab files made again
   and compared. Verdict: ready to order.
51. **Rev 0 order set to 2 assembled boards** (2026-12-28, user): `hardware/rev0/ORDERING.md` and
   `hardware/FAB-REVIEW.md` (PCBA qty 2 for the main and slot boards; the fee figures corrected to $3.07 for 24
   non-preferred kinds, 12 preferred ones free). Case and button models open source, printed without supports
   (`docs/decisions.md`, `docs/licensing.md` section 5).
52. **Hardware licences** (2026-12-28, user): board designs CERN-OHL-S-2.0 (`hardware/LICENSE`), case and button
   models CC BY-SA 4.0 (`hardware/case/LICENSE`, `hardware/case/README.md` with the support-free rules); scope in
   `hardware/NOTICE.md`; README, CLAUDE.md §9 and `docs/licensing.md` updated. Texts from SPDX's license list.
53. **Rev 1 silkscreen plan and the logo** (2026-12-28, user): Source Location on Rev 1's silkscreen, the logo on
   the final sellable board (CLAUDE.md §10); name and logo kept outside the open licences (`hardware/NOTICE.md`,
   `docs/licensing.md` section 3).
54. **Rev 1 step 1, the schematic's chip-independent sheets** (2026-12-28, user): `hardware/rev1/gen.py` (Rev 0's
   unchanged blocks built by its own functions), the processor as a stand-in; power with USB-C, buttons on their own
   pins, the fixed 5.0 V TPS610997 (own DSBGA-6 footprint), sound (TLV320DAC3101, speakers, 4-pole jack with
   detection), radio (Si4732-A10, user's choice as the Si4735 isn't stocked). NFC stays the ST25R3916B; the
   BQ51013C stays on Rev 1 (user). Qi on the board (BQ51013C with the coil on a plug, FOD resistor places, QI_OFF to end charging).
   ERC clean. Waiting: the processor once the chip is chosen, then the outline.
55. **Rev 1's mechanical layout and the first test case** (2026-12-28, user): `hardware/rev1/mech.py` (checked
   against Rev 0's board), `hardware/case/case.py` (build123d: front shell, back shell with the bay, lip and detent,
   battery door, keys; STEP + STL in `hardware/case/rev1/`, checked against stand-ins), pictures in
   `hardware/case/img/`. Fourth hole to its corner, jack 13 mm in, case 18.0 mm (decisions 2026-12-28).
56. **Rev 1's open mechanical items** (2026-12-28, user): coil in the battery door with spring contacts on gold pads
   (J7, J121), speakers 2015BOXCF (PicoBlade plugs), thumbwheel Alps RK10J on the board at y 30, SMD side-view
   receiver TSOP75238TR, loopstick SL4X30MW100T in saddles, a detent test coupon. New footprints in
   `rev0/almanac.pretty`; `tools/kisch.py` lets a later board change a reused block's part (`_footprint`, ...).
57. **The coil tab** (2026-12-28, user): `hardware/coiltab`, the small board in Rev 1's battery door joining the coil
   to the main board's J121 and J7 through two spring blocks (C5200667, 2.54 mm, 7.0 mm working height). Placed and
   routed by `gen.py`; ERC 0, DRC 0 with parity; Gerbers and BOM in `fab/`. Not ordered.
58. **Rev 1 layout started** (2026-12-28, user): `hardware/rev1/place.py` + `layout.sh` place all 285 parts on a
   4-layer board from `mech.py`, with the processor block's area and the radio's keep-out kept free; decoupling
   moved to its pins (`tools/far.py`, new); DRC with parity clean apart from unrouted nets and three open items
   (`hardware/rev1/README.md`). The screen centred on the device (glass 1.4 mm right) the same day.

59. **Rev 1: USB-C tab, thermal vias, no buzzer, the d-pad's top** (2026-12-28, user): a 1.0 mm tab on the bottom
   edge under the USB-C (`mech.py` USB_TAB, `place.py`, the case's board stand-in) clears its legs to 1.25 mm;
   TI's 0.2 mm thermal vias kept in U130 and U101 by a rule in `rev1.kicad_dru`; the buzzer dropped from Rev 1
   (`rev0/gen.py` block10's `buzzer=False`, Rev 0's sheets unchanged; `devices/rev1/pins.h` and `device.cmake`
   updated), the vibration motor kept; the d-pad round with a cross groove and a centre dip (`case.py`, new
   renders and `img/rev1-keys.png`). ERC 0; DRC with parity: only unrouted nets and silkscreen notes.

60. **Alert sounds through the speaker** (2026-12-28, user): `port/common/tones.c` makes the tones as
   samples on the codec's speaker when a device has no buzzer or the user picks it; `hal_tone_outs()`,
   `hal_tone_out()`, `hal_tones_free()` (hal.h); `sound.out` and a Buzzer/Speaker choice on Settings ▸
   Sounds shown only on a device with both; alarms and calls stop an app's sound on the codec, other sounds
   wait; `PDA_FEAT_SOUND` is "Alert sounds". Tests: `test_aout` and `ui.sounds` (new pictures, no old ones
   changed). `docs/audio-out.md` "Alerts on the speaker". Untested on hardware.

61. **Apps' own notification sounds, the user's choice for each app, contacts' ringtones** (2026-12-28, user):
   `os/alertsnd.c` names every alert sound (built-in tunes, an app's own, the user's WAV files in
   `/sd/PDA/sounds`), `os/alertsnd_pick.c` the chooser (each sound plays as it is marked, `ui_choose_marked`),
   `os/alertwav.c` plays recordings on the speaker, `os/tune.c` reads tunes for alerts and games
   (`HAL_TONES_MAX` 8 → 64). `pda.h` revision 71: the manifest's `"sounds"` and `"notify_sound"`,
   `pda_notify_sound()`, Lua `pda.notify(title, text, sound)`. Settings ▸ Sounds ▸ Tones... (the system's
   message sound and ringtone), Settings ▸ Notifications ▸ Sounds... (each app's, App's own puts it back,
   `/flash/appsounds.json`, backed up), Address ▸ Edit Ringtone and Text tone (`X-ALMANAC-RINGTONE`,
   `X-ALMANAC-TEXTTONE` in contacts.vcf); calls ring with the caller's ringtone, texts with their text tone.
   Tests: `test_alertsnd`, `test_address`, `ui.alertsounds`; changed pictures: Address's edit screen (two rows),
   Sounds (Tones...), Notifications (Sounds...), About (revision 71). `docs/alert-sounds.md`. Untested on
   hardware.

62. **Alarm sounds** (2026-12-29, user): a sound for each Date Book event's alarm (Event Details ▸ Sound...,
   `X-ALMANAC-SOUND` in its VALARM, `DBK_T_SOUND`, `dbk_scan_alarm_sound()`), Date Book's default (Options ▸ Alarm
   Sound...), the Clock's (Sound: under the daily alarm), the system's (Tones... ▸ Alarms); `ALERTSND_ALARM`,
   `alarm_set_sound()`, `snd_alarm()`; recordings loop for a set time (`alertwav_play`'s `loop_ms`); a snooze keeps
   its sound through turning off. Choosers list Standard first. Tests: `test_alertsnd`, `test_datebook`,
   `ui.alarmsounds` (new); changed pictures: the Clock (a Sound row), Event Details (Sound...), Date Book's Options
   menu, Tones (Alarms), the ringtone chooser (Standard first). Untested on hardware.

63. **Timer sounds, more timers and reminders** (2026-12-29, user: "Let timers have their own alarm sound too",
   and a very high limit on alarms): a sound for each Clock timer (its editor's Sound:, `"sound"` in
   `/flash/timers.json`), the timers' sound (Clock ▸ Options ▸ Timer Sound..., setting `clock.timer_sound`, also
   the focus timer's), else the system's alarm sound; `ctimer_due_text()` works out the alert without a copy of
   every timer. Timers 8 → 999 (`CTIMER_MAX`), card apps' reminders 32 → 1000 in all (`REMIND_MAX`), both moved
   from SRAM into a new PSRAM area, `hal_sched_area()` (192 KB); `pda.h` revision 72: `PDA_REMINDERS_MAX` (64 per
   app; `PDA_REMINDERS` stays 4 for older apps). Tests: `test_clock_timer` (sounds), `ui.alarmsounds` (timers);
   changed pictures: the timer editor (a Sound row), About (revision 72). Untested on hardware.

64. **The Clock's alarms: a list** (2026-12-29, user: a very high limit on alarms): up to 999 alarms
   (`apps/clock/clock_alarm.c`, `CALARM_MAX`), each with a time, On, repeat days (none: once, it turns itself off
   after ringing), a label, a sound (Default = the Clock's, Options ▸ Alarm Sound...) and Wake to radio; kept one
   a line in `/flash/alarms.json` (in the backup) and read a line at a time to arm the next, so they take no
   memory while the Clock is closed; alarms at one minute ring together. The old daily alarm (`clock.alarm_on`,
   `clock.alarm`, `clock.radio`) moves into the file at the first start. The main view lists them (a box turns
   one on or off; Delete offers Undo). `alarm_set_radio()`; every armed slot's sound and Wake to radio are kept
   through turning off (`alarm.soundN`, `alarm.radioN`, written as it turns off): before, the alarm that woke
   the device rang with the system's sound (a fault of item 62). Tests: `test_clock_alarm` (new), `ui.clock`
   (rewritten), `ui.alarmsounds` (an alarm waking the device from off with its sound, the Clock's sound),
   `ui.radiowake`; changed pictures: the Clock's views and alerts' "Alarm" text in `clock_*`, `alarmsnd_clock_*`,
   `gps_clock_*`, `ja_clock_*`, `ls032_clock`, `settings_clockface_*`, `radiowake_*`, `notify_*`,
   `lowbatt_alarm_*`. Untested on hardware.

65. **Vibrate only, muted, Do Not Disturb per app** (2026-12-29, user): "Vibrate only" (spec `vibrate`) in every
   list of sounds, so a timer, an alarm, an event or a contact can vibrate without a sound; `none` is now nothing
   at all. The volume at 0 makes every alert vibrate only (a Clock alarm's Wake to radio too). Do Not Disturb asks
   each app's choice (Settings ▸ Sounds ▸ Apps...: Silent, Vibrate only, Sound; `/flash/dnd.json`, in the backup;
   at first silent, the Clock vibrating) for its notifications, reminders, alarms, timers, beeps and calls; quiet
   hours became its schedule (users who had them keep the Clock and Date Book ringing). `snd_allowed()`,
   `snd_play_app()`, `snd_alarm(app, spec)`, `snd_beep(app, ...)`, `alertsnd_dnd()`. Tests: `test_sounds`,
   `test_alertsnd`, `ui.sounds` (Apps..., the schedule), `ui.alarmsounds` (a vibrate-only timer, muted),
   `ui.radiowake` (muted: no radio), `ui.alertsounds`, `ui.dnd`; changed pictures: the Sounds page and every list
   of sounds (`sounds_*`, `dnd_settings_*`, `audioout_*`, `panel_audio_*`, `panel_sounds_*`, `alarmsnd_*pick*`,
   `alarmsnd_tones_*`, `alarmsnd_timer_*`, `alertsnd_*pick*`, `alertsnd_tones*`). Untested on hardware.

66. **Volumes and the volume bar** (2026-12-29, user): five volumes, as on Android (`os/volume.c`): media
   (`voice.volume`), notifications, ring, alarms and calls; each alert plays at its own (`os/sounds.c`), and one at
   0 makes its alerts only vibrate (alarms ring at the alarm volume, no longer a fixed 90). The side buttons change
   the one that matters now (`vol_active`: call, ring, a ringing alarm, media playing, else notifications) and show
   the volume bar (`ui/volbar.c`, new): a vertical bar at the right beside the buttons, over any screen and dialog
   (what is under it kept in `hal_volbar_area`, 48 KB of PSRAM), dragged to set; its icon shows every volume; gone
   2 s after the last press. Settings ▸ Sounds: Volumes... in place of the speaker's slider. During an incoming call
   the buttons set the ring volume instead of silencing it; a ringing alarm keeps ringing. Do Not Disturb's schedule
   now shows the crossed-out bell (`snd_dnd_now`, `snd_dnd_tick`, a wake at its start and end), and turning it off
   during the schedule keeps it off until the end. Tests: `ui.volume` (new), `test_sounds` (volumes), `ui.radiowake`
   (the alarm volume), `ui.alarmsounds`, `ui.sounds`, `ui.dnd`, `ui.alertsounds`; changed pictures: the Sounds page
   (`sounds_*`, `dnd_*`, `audioout_*`, `panel_audio_*`, `panel_sounds_*`), `flip_volume_*` (the bar, not a toast).
   Untested on hardware.

67. **The phone's keys on the volume bar; each output's media volume** (2026-12-29, user): while the bar shows, a
   phone's Left and Right choose the volume (every one showing), Up and Down set it, Back closes it, and the side
   keys change the one marked (`volbar_key`, `volbar_marked`). The speaker, the jack, the audio module and each
   Bluetooth device (by address) keep their own media volume (`vol_output_changed` from `os/aout.c`, settings
   `vol.out.*`): plugging headphones in or connecting earbuds brings back theirs, going back brings back the
   speaker's; headphones and earbuds start at 40 at most the first time. The script's `setting KEY is VALUE`.
   Tests: `ui.outvolume` (new), `ui.flip` (new pictures `flip_volkeys*`, `flip_volclosed*`). Untested on hardware.

68. **Wording pass** (2026-12-29, user): every on-screen text of the OS, the built-in apps and Settings, and both
   help guides (`assets/help/en.md`, `en-keys.md`), reworded in the style of Android / Pixel phones: short and
   plain, settings that show their state ("Wake on NFC tap", "Touch sounds", "Lock on Startup"), messages that say
   what happened and what to do ("Couldn't save the macro to the SD card."), "SD card" for the memory card, buttons
   in Title Case ("Restore", "Scan", "Continue", "Create"). About 700 texts that had no row in
   `assets/lang/strings.tsv` (so stayed English in every language) now have one, translated into the nine
   languages in the same voice: 2184 texts, 665 KB of translations. Messages that were drawn as fixed line pieces
   are one paragraph each, wrapped by `ui_draw_text_para()` (`ui/draw.h`, new): Photos, the Digitizer, Serial
   Settings, Learn Button, beaming, Mail's Bcc note, GPS, and Bluetooth's pairing screens. The apps' permission
   questions are "Allow %s to ...? You can change this later in the app's Info." Tools: `tools/reword.py
   CHANGES.tsv` (old, new and nine translations: replaces the C texts, the strings.tsv row and the test scripts'
   texts; adds a row for a text that had none) and `tools/sort_tr_keys.py`. Left in English on purpose: the
   Terminal's shell output, the port and driver diagnostics, protocol strings (IMAP, SMTP, HTTP) and samples;
   file-format keys are never reworded (the PNG text "Creation Time" that Sketch and Thermal write and read back).
   Every changed reference picture was regenerated and looked at (named in each commit). Firmware: 5.31 MB flash.

69. **Scroll bars on every list** (2026-12-29, user): a list holding more than it shows has a scroll bar in its
   right column (an arrow at each end, a thumb to drag, a tap above or below it a page) instead of two small
   arrows: Settings and its pages, pop-up lists, choosers, grids and outlines (`ui_list_bar_*` in `ui/form.h`,
   `ui_more_list_metrics`). Test: `lists.txt` drags the thumb (`list_dragged_*`); 44 pictures changed.

70. **Borrowed buttons** (2026-12-29, user; `pda.h` revision 73): while it is open an app can take the four front
   buttons (a phone's three shortcut keys) and a phone's soft keys and number keys as keys of its own
   (`pda_keys_borrow`, `pda_keys_held`, `PDA_KEY_APP1` ... `PDA_KEY_HASH`; Lua `pda.borrow_keys`,
   `pda.keys_held`), down and up, instead of opening apps, the menu or typing, as Palm games took the quick
   buttons. Given back when the app closes; a dialog the app opens has the keys as usual; a lent soft key's
   name leaves the phone's bar. Home, Power, the volume keys, OK, Back, Call and End are never lent
   (`os/keyborrow.c`). Tests: `ui.borrow` (new, `tests/ui/keys/borrow.pda`), `ui.flipborrow` (new). Untested on
   hardware.

71. **Read Aloud in Reader** (2026-12-29, user: "it doesn't have to sound amazing, but simply understandable"):
   text to speech with **SVOX Pico** (Android's Pico TTS, Apache-2.0, vendored in `third_party/svox-pico` with two
   marked changes), English (US and UK), German, Spanish, French and Italian. `os/speech.c` makes the sound a few
   ms at a time from the OS loop into a 2 s ring, upsampled from 16 to 48 kHz for `os/aout.h`, and tells the app
   which part is being heard (`EVT_SPEECH`); the device stays on while it speaks. Reader's Book menu has Read
   Aloud / Stop Reading (it reads from the page shown, a sentence at a time, and turns the pages as the voice
   reaches them; turning a page by hand reads on from there); Options has Reading Voice... and Reading Speed...
   (`reader.voice`, `speech.speed`). The voices are two files a language in `PDA/voices` on the card: US English
   in `assets/voices`, the others from `tools/getvoices.py` (pinned commit, SHA-256 checked). A voice and Pico's
   working memory take 1.9-2.5 MB of the app heap (measured), so Read Aloud works on the 16 MB board and says
   "Not enough memory" on the 8 MB test board (the user's 2026-12-25 rule: the 8 MB build may be tight). The
   simulator now plays the speaker's and Bluetooth's sound on the PC's speaker when a window is open
   (`sim/aout_fake.c`, `front_sdl.c`). Firmware: 5.55 MB flash (+0.23 MB). Test: `ui.readaloud` (new);
   `reader_menu_*` changed (the new item). Untested on hardware: whether an RP2350 keeps up in real time is not
   known (`docs/speed.md`).

72. **Audiobooks** (2026-12-29, user: "Tab in Music"; `pda.h` revision 74): the card's `PDA/audiobooks/`, a folder a
   book and its files the chapters (`PDA_DOC_AUDIOBOOK`), with places kept as for podcasts
   (`PDA/audiobooks/.positions.txt`), and the player's **speed**, 50-200 % with the pitch kept (`pda_media_speed`;
   Lua `pda.media_speed`): WSOLA in `os/stretch.c` before the resampling (`docs/music.md`). The player's memory grew
   16 KB (208 KB of PSRAM). The Music card app (`../Almanac-Apps`) has an Audiobooks tab: books with the chapter
   reached, chapters with what is heard, Play from where it was left, the speed (0.75x-2x). Tests: `test_media`
   (places, speed: length, pitch, no clicks), the Rust SDK's and the Apps' own. Untested on hardware.

73. **Text read aloud for apps** (2026-12-29, user: the Bible app reads a chapter aloud where its translation has no
   recording; `pda.h` revision 75): `pda_speech_voice`, `_open` (the user's voice, a language's or a tag), `_say`
   (parts with the app's tags), `_stop`, `_queued`, `_speed`, `_close` and `PDA_EVT_SPEECH` (now / done / stopped);
   Lua `pda.speech_*` and `speech(what, tag)`. The voice's memory comes from the app's own allocator
   (`speech_open_in` with `pda_malloc`), so closing it frees it whatever the app took since; it closes when the app
   stops (`os/pda_speech.c`). Bible 1.3 (`../Almanac-Apps`) uses it, with Music's player panel. Untested on hardware.

74. **The word heard, shown** (2026-12-29, user: in Reader and Bible the word being read aloud is
   highlighted; `pda.h` revision 76): `os/speech.c` puts Pico's `<mark>` before each word of a part
   (its place and length in the app's text), our hook in `third_party/svox-pico/picodata.c` reports
   each mark as it reaches the sound, and the word is said to be heard when the output plays that
   sample (`speech_word`, `SPEECH_EV_WORD`). Measured with a PC build: marks land at the words'
   starts and add no pauses. Reader draws the word in the selection's colours (`rt_span`) and turns
   the page as the voice reaches the next one; apps get `pda_speech_words` / `pda_speech_word` and
   `pda_ctl_find_nth` (a text view's nth match highlighted), Lua `pda.speech_words`, `speech_word`,
   `find_nth`. Bible 1.4 highlights the word in its chapter. Untested on hardware.

75. **Settings ▸ Voices** (2026-12-30, plan item 1): the six SVOX Pico voices listed, the ones not on
   the card downloaded over Wi-Fi from the pinned source `tools/getvoices.py` uses (`os/store.h`'s
   `store_get` into `name.part`, its SHA-256 checked, then renamed), or deleted; the reading voice
   (`reader.voice`, Automatic = the user's language) and speed (`speech.speed`) for every app, and
   Listen for a sample in each language (`apps/settings/set_voices.c`). Test `tests/ui/voices.txt`
   downloads through the simulator's `web pretend`. Untested on hardware.

76. **Read Aloud in Memo Pad and Mail** (2026-12-30, plan item 2): `os/readtext.c` reads text held
   in memory (parts tagged with their place, the voice opened at the start and closed at the
   end so its 2 MB of app heap come back); Reader's part splitting moved there. Memo Pad
   (Record ▸ Read Aloud, from the selection or the first line shown) shows the word heard as the
   field's selection (`ui_field_show_span`, `ui_field_top_at`) and stops at the first edit; Mail
   (Message ▸ Read Aloud) marks it in the body as Reader does and scrolls to it. Tests
   `memoread`, `mailread`. Browser 1.6 reads aloud too (Apps fa022e2, `crates/webtext/src/speak.rs`).
   A voice now opens again after one was closed (6b6f8efc: Pico left its files open). Untested on
   hardware.

77. **Now Playing laid out as the card apps' players** (2026-12-30, plan item 3): the place slider with
   the time played and the time left, then « -15s Pause +30s » (+30s past the end plays the next one),
   Stop beside Done. Test `music` jumps both ways. Untested on hardware.

78. **Read Aloud on the 8 MB board** (2026-12-30, plan item 4): Pico's memory protection hook
   (`picopal_mpr_alloc` in `os/speech_pal.c`; the engine's 1 MB through it, a fourth marked change in
   `third_party/svox-pico`) lets `os/speech.c` place the voice's files and engine apart; when the
   app heap is short they borrow the Lua arena (`lua_rt_lend`, taken back by a Lua app starting:
   `speech_reclaim`) and the index cache (`dbx_lend`). US English needs 770 KB of the heap there
   (2.5 MB before). The speech tests and Bible's pass with `--psram 8`. Untested on hardware.

79. **Screen reader** (2026-12-30, plan item 5): Settings ▸ Comfort ▸ Screen reader (`access.reader`).
   `ui/say.c` describes controls (Android's wording) and is told by the loops (`ui_say_event` for a
   tapped control, `ui_say_check` for another form or the Tab focus moving) and by menus, drop-down
   lists, alerts and toasts; `os/screenrd.c` speaks it through `speech_open_aside` (lent memory first,
   then `os_app_take_top`) or `speech_aside_say` in an app's quiet voice, its news to a listener so
   no app sees it. Simulator script `said`; test `screenreader` (Comfort refs changed: `comfort_*`,
   `flipapps_comfort`). Untested on hardware.

80. **Bring-up: the speech test** (2026-12-30, plan item 6): `@test speech` in the console's `bringup`
   (`speech_bench`: the voice's opening time, its use of the app heap, and the time a sentence's sound takes
   to make against its length; over 100 % fails), run in the OS loop through the new `os_job_post` /
   `os_job_done` (the console is its own task). Simulator script `speechbench`; `unit.test_port` checks the
   line (no voice on its card). Estimates in `docs/bringup.md`. Untested on hardware.

81. **pda.h revision 77: the screen reader for card apps, and touch to hear** (2026-12-30, second plan items 1
   and 2): `pda_say`, `pda_say_more`, `pda_say_mode`, `pda_say_describe`, `PDA_EVT_DESCRIBE` (`EVT_DESCRIBE`;
   Lua `pda.say*`, event `describe(x, y)`); `ui_say_pen` in both loops holds back a first tap and says what
   is there (`describe_at`: a dialog's own describer pushed by the menu, pop-up list and alert, else the
   form's control or list row, else the card app is asked), and lets a second tap through. Comfort's row is
   now Screen reader: Off / On / Touch to hear (`access.reader_touch`). Test `screenreader` grew (a Lua app
   in `tests/ui/screenreader/saytest.pda`). Untested on hardware.

82. **Speak Aloud** (2026-12-30, second plan item 3): `os/announce.c` (the time on a Volume down hold,
   `announce_msg` from `cell.c` and `mail.c`, `announce_remind` in `alarm.c` before the sound),
   `screenrd_announce` / `screenrd_saying` (the screen reader's voice with the reader off). Settings ▸
   Voices ▸ Speak Aloud... (`speak_app`, "speak.time", "speak.msgs", "speak.remind"; in Settings search).
   Test `speakaloud`. Untested on hardware.
83. **Rev 1: the bring-up row and a panel of two** (2026-12-30/31, second plan item 4; `hardware/rev1/README.md`):
   TP20-TP30 on sheet 2 (GND, 3V3, VSYS, VBAT, VBUS, 5V_LCD, SDA, SCL, DEBUG_TX/RX, GND) in one line on the
   back for a pogo-pin jig, DEBUG_TX/RX new pins of the processor's stand-in; `place.py --add` puts new parts on
   the board without redoing it; `panel.py` (KiKit) panels two boards with tabs clear of the edge parts. One
   footprint for both kinds of keys is not possible (no switch is pressed both ways); the front keys became the
   TS-1088-AR02016, a basic part (user, 2026-12-31; `place.py --add` also swaps changed footprints in place).
   Checks in `hardware/rev1/TESTING.md`.
84. **Voices for other languages: research** (2026-12-31, second plan item 5): `docs/voices.md`. Japanese usable
   (Open JTalk + hts_engine); Polish and Brazilian Portuguese possible with RHVoice without MAGE; Ukrainian,
   Greek and European Portuguese not yet. Nothing built.
85. **Japanese read aloud** (2026-12-31, the user's choice after item 84; `docs/voices.md` "Japanese"):
   `os/speech_ja.c` (Open JTalk 1.11's text processing and hts_engine 1.10, vendored BSD in `third_party/open-jtalk`
   and `third_party/hts-engine` with marked changes), `os/jmorph.c` (MeCab's analysis of the same dictionary, read
   from the card a page at a time), the seventh voice `ja-JP` in `os/speech.c` (memory in up to three regions:
   the app's and what Lua and the index cache lend), `tools/getvoices.py ja-JP` (the packed dictionary and the
   NIT M001 voice, CC BY 3.0), Settings ▸ Voices' Japanese row (copied from a computer), the bring-up's
   `speech-ja` line. Tests `test_jmorph` (MeCab's words for 28 sentences) and `test_speech_ja` (Open JTalk's own
   samples; float within 0.1 %; runs, breaths, running out of memory), both run with `PDA_JA_DIC`; `voices`.
   Float on the device (`PDA_HTS_FLOAT`). About 3.2 MB while open, 80 KB of flash. Untested on hardware.
86. **Japanese read aloud, hardened** (2026-12-31, continued): any text fits the memory (a run held to 700
   frames, and nonsense sound lengths, as of a 20-digit number, made again faster); a run's parameters a few
   dimensions per step (`HTS_PStreamSet_almanac_mlpg_step`, the same numbers), the longest step 38 → 8 ms in the
   simulator; `test_speech_ja` says odd text (emoji, broken UTF-8, other scripts, random bytes) and passes under
   AddressSanitizer and UBSan in float, and measures the longest step. Untested on hardware.
87. **The Japanese voice from Almanac Desktop** (2026-12-31): Desktop's File ▸ Add Japanese Voice (and
   `--add-japanese-voice CARD`) downloads Open JTalk's two files, checks them, packs the dictionary and writes the
   three files to the card's `PDA/voices`, the same bytes as `tools/getvoices.py` (checked with the real downloads);
   the help says so.
88. **Read aloud made on the other core** (2026-12-31, plan item 1; `docs/voices.md` "Made on the other core"):
   `hal_worker_start` / `hal_worker_wake` / `hal_mutex_*` (`hal.h`, HAL_VERSION 8; `port_task`'s `PORT_PRIO_WORK`
   puts it on core 1 of the RP2350, the other core of the ESP32-S3; a thread in the simulator with a window); Pico's
   and Japanese sound made there, the OS's loop only queuing text, playing and following the words, under two
   locks; headless scripts and the unit tests keep it in the loop. Stack 20 KB (16 KB measured for Japanese),
   FreeRTOS's heap 112 → 132 KB, about 35 KB of SRAM left. Untested on hardware.
89. **Fuzz tests for Japanese read aloud** (2026-12-31, plan item 3): `tests/fuzz/fuzz_ja.c` and `tools/fuzz.sh
   SECONDS ja` (`tools/mkfuzzseeds_ja.py`; `FUZZ_BUILD=DIR` builds elsewhere): damaged dictionary files always; with
   `PDA_JA_DIC`, text through the dictionary and the whole voice, and damaged voice files. It found undefined
   behaviour in hts_engine (a negative window index held in a `size_t`, two places; fixed, its README's change 6).
90. **Kanji readings in Reader** (2026-12-31, plan item 4; `docs/reader.md`): holding the pen on the page offers Copy
   Text and Select Text...; on a Japanese word with a kanji, **Show Reading...** shows its reading in hiragana and its
   dictionary form (`os/jreading.c`, with the Japanese voice's dictionary). `tests/ui/readerja.txt`,
   `tests/unit/test_jreading.c`. Untested on hardware.
91. **Fuzzing everything that comes from outside** (2026-12-31, plan item 1; `docs/fuzzing.md`): `fuzz_readers.c` gained
   15 readers: JPEG, WAV, MP3/Opus (tags and decoding), ADPCM, contacts, calendars (and web subscriptions), repeat
   rules, expenses, EPUB and HTML books, beams, the IrDA link, the modules' links, app packages, native apps' code and
   the sync link's sealed messages; each input gets the app heap to itself; `FUZZ_SHOW=1`. The card apps' crates
   that read the network got random-input tests (`../Almanac-Apps/crates/*/tests/noise.rs`); they found panics in
   `webtext`'s feed dates and two in `dav`'s server answers (fixed).
92. **Stack reports** (2026-12-31, plan item 2): `tools/stackuse.py` reads gcc's call graph (`-DPDA_STACK_REPORT=ON`,
   `-fcallgraph-info=su`), finds every task in the source and gives each one's deepest chain against its stack
   (recursion grouped and counted once; `--path`, `--top`); the console's `stacks` gives what each task really used
   (`port_task_stacks`, HAL_VERSION 9). It found the bring-up's voice test overflowing the console's stack when the
   OS was not running: it now runs on a task of its own. `docs/memory-audit.md` "Stacks". Untested on hardware.
93. **Wake budgets** (2026-12-31, plan item 3; `docs/power.md`): `tests/power/*.txt` (a day left alone, Mail every
   30 minutes, with no Wi-Fi, with its server down) run by `tools/wakebudget.py` in ctest (`power.*`): the device's
   starts and wakes counted from the simulator's power log against each script's budget, failing above it with what
   woke it. Today's figures pass; nothing woke it more than it should.
94. **Packed translations** (2026-12-31, plan item 4): each language's texts are a raw DEFLATE block in flash
   (`tools/trconv.py`, `tr_packed`), and `os/tr.c` unpacks the user's language into PSRAM (`hal_tr_area`) on the first
   text it is asked for: 493 KB less flash, lookups as fast as before; the one unpack is 0.5-0.6 ms on the PC (about
   16 ms estimated on the RP2350), never for English or a background wake that draws nothing. The help pages (50 KB,
   English) stay as they are. Untested on hardware.
95. **Readings kept open** (2026-12-31, plan item 5): Reader keeps the Japanese dictionary open from the first Show
   Reading until the book closes, Read Aloud starts or Reader stops (`jr_open`, `jr_close`; `jr_lookup` takes the
   kept one or NULL), with a cache of up to 384 pages (`jm_open_cache`: the cache's size is now chosen when opened;
   speech keeps 96). Measured: keeping it open with the old cache saved only about a tenth of the card reads (one
   sentence touches more pages than it held: half of them the connection costs); with 768 KB a new sentence reads
   about half as many, one seen before a tenth. Show Reading no longer leaves its result in the app heap.
   `docs/reader.md`. Untested on hardware.
96. **Reader words with keys alone** (2026-12-31, plan item 6; `docs/reader.md`): Options ▸ Preferences... (also
   Settings ▸ App Settings ▸ Reader, and the settings search) has "Select words with the arrow keys", **off by default**
   (the user: so stray presses don't distract). On, Left and Right step a selection through the page's words (Japanese:
   runs of kanji, hiragana or katakana), OK or Return opens the hold menu (Show Reading... on a Japanese word), Back puts
   it away; past the first or last word the arrows reach the controls. Test `tests/ui/readerkeys.txt` (phone); refs
   changed: appsettings_list (Reader listed), readaloud_options (Preferences... in the menu).
97. **A microphone on Rev 1** (2026-12-31, user; `docs/decisions.md`, `docs/audio-out.md`): sheet 13's codec is the
   TLV320AIC3110 (records; the headset's mic into MIC1LM), a T3902 PDM microphone (U104) on the board's front at the
   bottom edge to the processor, a duct and pinhole in the test case's back shell (`mech.py` MIC, `case.py`); sheet 11
   carries a module's call audio as PCM on slot pins 25-28 through U105 (`docs/expansion.md`). ERC clean; the case's
   check clean. Software still to write. Untested on hardware.
98. **Show Reading to Flashcards** (2026-12-31, plan item 7; `docs/reader.md`): Show Reading's dialog has Send To...
   beside OK (`open_share`): the dictionary form (or the word) and its reading on two lines. Flashcards 1.1 (Apps
   repo) takes text ("receives": ["text"]), asks for the deck and opens the new card filled in; it also reads cards
   aloud (a Speak button with a speaker; "Read cards aloud" in its Preferences, off by default), Japanese in the
   Japanese voice. Checked by hand in the simulator with the dictionary: 階段 → a card 階段 / かいだん, spoken.
