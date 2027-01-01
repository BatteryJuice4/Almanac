# Decisions

> Since 2026-12-21, "CLAUDE.md §7" in older entries means the roadmap now in `docs/history.md`.

Record of resolved questions. Newest first. Earlier decisions are listed in CLAUDE.md §8.

## 2026-11-22 — Plan after Phase 8, and the desktop app's toolkit

- Order (user agreed): OS gaps first (Find, auto-off, private records), then the
  desktop companion app, with new apps in between. Recorded in CLAUDE.md §7
  ("Current focus", Phases 4c, 4d, 11).
- **Desktop app: Qt 6 in C++**, reusing the firmware's C file-format code and Qt
  Bluetooth for PDA Link. **Electron rejected by the user.** Tauri not chosen (no Web
  Bluetooth in its webviews, so native BLE code would be needed anyway).
- Open: stable record IDs for two-way sync (CLAUDE.md §8.4), to be approved by the user
  before any file format changes.

## 2026-11-22 — Product name: "Almanac" (placeholder)

- "Pico PDA" is dropped because "Pico" and "Raspberry Pi" are Raspberry Pi Ltd trademarks.
  The user chose **Almanac** as the placeholder (other candidates: Octavo, Jotter,
  Sextant). Trademark clearance is still to do (`docs/licensing.md`).
- Changed everywhere users see it: UI text, the Bluetooth default name, USB strings
  (SCSI vendor "Almanac "), the Web Bluetooth page, the simulator window, docs and the
  SDK. Calendar files now say `PRODID:-//Almanac//...` and new event UIDs end
  `@almanac`; files written before keep working.
- Unchanged: the repo folder, code identifiers (`EXP_VENDOR_PICO_PDA`, `pda_*`),
  `pda.uf2`, protocol keywords (`PDA-LINK`) and older entries in this log.

## 2026-11-21 — Phase 8: Meshtastic client (PDA side)

- **Our own UART bridge protocol, version 1** (`docs/meshtastic.md`): frames with a 0xAA
  sync, a length, type, seq, payload and CRC-16/CCITT-FALSE; HELLO/INFO, SEND_TEXT/
  ACCEPTED/DELIVERY, GET_NODES/NODE/NODES_END, TEXT/GOT, NODE_UPDATE, ERROR. Text
  messages only for now (Meshtastic's primary channel and direct messages); positions,
  telemetry and channel settings can be added as new types without breaking version 1
  (unknown types are ignored).
- **The module keeps each received text until the PDA answers GOT**, which the PDA does
  only after the text is on the card. Nothing is lost while the PDA sleeps, is busy, or
  has its card out for a moment; repeats are dropped by packet id (the PDA remembers the
  last 32).
- **Messages live on the card** as JSON lines (`/sd/PDA/mesh/messages.jsonl`), appended;
  the app reads the newest 40 into the app heap. The always-running service
  (`os/mesh.c`) keeps only the module's info, up to 24 nodes and the id ring in SRAM;
  service and app together add 5.5 KB of static SRAM (499,116 of 532,480 B used). Each line carries the other node's name, so old messages read well
  without the module. File systems gained `HAL_FS_APPEND` for this.
- **New text alerts** appear over any app except the Mesh app (which just shows it).
- **Built in the simulator only**, against a fake module (`sim/mesh_fake.c`) that speaks
  the protocol. The module's bridge firmware (XIAO nRF52840, Meshtastic + our bridge,
  GPL-3.0 on the module only) is to be written later on another computer
  (`modules/meshtastic/`, not started).
- The last placeholder app is gone, so `apps/stub` was removed.

## 2026-11-21 — Phase 8: expansion bus and module detection

- **Rev 0 connector shares buses** (user's choice): I2C = the main bus (GP4/5), SPI = the
  microSD card's spi0 with its own CS (GP6), UART0 on GP0/GP1, EXP_INT GP2, EXP_DET GP3;
  EXP_3V3's load-switch enable and a spare signal on TCA8418 GPIOs. Five Pico pins, all
  PROVISIONAL. Rev 1 gives every signal its own pin.
- **Our own ID EEPROM layout** (24AA02 at 0x50, `docs/expansion.md`): magic `PDAX`,
  layout 1, vendor/product/revision, flags (UART, SPI, INT, open app), current, UART
  speed, the app to open and a product name, CRC-32. `tools/mkmodid.py` writes images.
- **Hot-plug:** the detect pin's edges are only hints; the OS reads the settled level,
  powers the module, reads its ID (3 tries), and then opens its app. Unknown modules are
  left unpowered with a message. Removal turns EXP_3V3 off and releases the pins; if the
  module's app is open the OS says so and goes to the launcher.
- **A ready module stays powered while the PDA sleeps**, so a radio can keep receiving and
  wake it through EXP_INT; its draw counts against the battery (power log).
- **SRAM:** +2.4 KB (UART ring buffers 1 KB each, the ID image): 493,612 of 532,480 B.

## 2026-11-21 — Phase 7 Bluetooth, third use: phone link (PDA side + Web Bluetooth page)

- **What works (simulator):** a phone pairs from Settings ▸ Bluetooth ▸ **Pair Phone**
  (passkey shown on the PDA, typed on the phone; refused at any other time). Over our own
  GATT service, protocol **PDA Link v1** (`docs/link.md`), it can set the clock, send
  notifications (shown at once, and the last 10 listed in the new **Phone** app), and
  sync memos, contacts, events and to-dos in their file formats (list / get / put /
  delete) while the PDA shows the **Phone Sync** screen (`apps/phonesync`). One phone at a
  time; Forget… unpairs the keyboard or the phone.
- **The PDA is the GATT server** (the phone or browser connects to it), so a Web
  Bluetooth page works with no app installed: `phone/web/` (Chrome on Android or a
  computer). Its protocol code (`pdalink.js`) is tested against the simulator through a
  TCP bridge (`phone socket PORT`, `tests/web/link_test.mjs`, ctest `web.pdalink`).
- **Android app deferred** (no Android SDK on this computer): it will be written later
  against `docs/link.md`, reusing the same service; the page already covers syncing.
- **Text messages with headers**, not binary: easy to debug and to write from JavaScript
  or Kotlin; the 8 KB beam buffer is shared (one message at a time, `busy` otherwise).
- **IDs:** memos by file name (stable); the others by position plus a revision (CRC-32 of
  the file), so a stale id is refused (`changed`) instead of touching the wrong item.
- **Sync owns the app heap** like USB Sync: the running app stops (and saves) when a
  session starts, and comes back at the end. Clock and notifications work at any time.
- **Security:** link characteristics need an authenticated (passkey) encrypted link, and
  the firmware also checks the connection's identity address is the paired phone's.
  Pairing outside the Pair Phone dialog is refused by disconnecting.
- **Not done yet:** the phone's real name (the PDA shows "Phone" after a hardware pairing;
  reading the phone's GAP name is a later improvement). Battery level in `hello` waits
  for the battery hardware. When the power manager gets an auto-off timer, it must not
  turn the PDA off during a sync session.
- **Power:** a connected phone keeps a BLE connection open at the interval the phone
  picks; measure with the PPK2 when hardware exists (logged as pending).
- **Memory:** firmware SRAM +4.9 KB (10 kept notifications of 345 B each, a third BLE
  connection): 491,216 of 532,480 B.
- **Untested on hardware**: the GATT server side in `board/bt_pico.c`.

## 2026-11-21 — Phase 7 Bluetooth, second use: wireless keyboard

- **What works:** one Bluetooth LE keyboard (HID over GATT, **boot protocol**) paired from
  Settings ▸ Bluetooth (Look, then tap a device marked "Keyboard"). The passkey is shown
  on the PDA and typed on the keyboard. Typing goes everywhere the stroke input does
  (`EVT_CHAR`); arrows, Esc (Home), F1-F4 (app buttons), Menu/F5 (menu) map to buttons;
  Left/Right move the cursor in a text field. Held keys repeat (500 ms, then every 70 ms).
  US layout only. Key map: `os/hidkey.h`.
- **Why boot protocol:** its 8-byte report is the same on every keyboard, so no HID
  report-descriptor parser is needed (flash and SRAM). Media keys, other layouts and
  keyboards that only offer report mode are left for later.
- **Coexistence with beaming:** BTstack now has 2 connection slots and 2 GATT clients
  (keyboard + beam), +1.3 KB SRAM. Bonding (and MITM) is asked for only while a keyboard
  pairs, so beams still leave no keys behind. The IO capability changed from "no input
  no output" to "display only": two Almanacs still pair "just works".
- **Reconnecting:** while Bluetooth is on and the keyboard is not connected, the
  controller's filter list waits for it, scanning 30 ms every 1.28 s (~2% duty). This
  costs current while Bluetooth is on; deep sleep turns Bluetooth off as before.
  **Unmeasured**: record it in `docs/power-log.md` when a board exists. Keyboards with
  private addresses: controller address resolution (`ENABLE_LE_PRIVACY_ADDRESS_RESOLUTION`).
- **Re-pairing** keeps the old keyboard until the new one has paired (then unpairs it).
  If a keyboard forgets this device (paired elsewhere), the PDA stops reconnecting and
  logs "pair it again".
- Untested on hardware; the simulator has a fake "Travel Keyboard" (`tests/ui/btkeyboard.txt`).

## 2026-11-21 — Meshtastic: GPL code stays on the module

- **User, 2026-11-21:** the Meshtastic firmware and its GPL-3.0 protobufs run **only on
  the expansion module's MCU**. The module also runs a small bridge of our own that
  talks to the PDA over the UART with **our own simple protocol** (to be specified in
  `modules/meshtastic/protocol.md` when Phase 8 starts). The PDA firmware contains no
  Meshtastic code or generated protobuf code, so it can still link BTstack.
- The module-side firmware is GPL-3.0 and ships with its source (docs/licensing.md).

## 2026-11-20 — Rev 1 keeps the RM2 radio module; licensing checklist

- **RM2, not a bare CYW43439 (user, 2026-11-20).** Rev 1 already planned the RM2; this
  makes it a firm requirement. Reasons:
  1. **License.** The BTstack terms in the Pico SDK (`pico_btstack/LICENSE.RP`) allow
     commercial use only with Pico W / Pico 2 W / RM2 and products derived from them.
     A bare CYW43439 would need a BlueKitchen commercial license or another Bluetooth
     stack.
  2. **Certification.** The RM2 is a pre-certified module (modular approvals; verify the
     regions), so the product needs only unintentional-emissions testing, not full radio
     certification in each region.
  3. **Design.** Its antenna and RF layout are done and proven. The Rev 1 layout only
     has to respect its keep-out (CLAUDE.md §10). The module costs a little more than
     the bare chip and its passives, but this is small next to certification costs.
- **RM2 pins (applied 2026-11-21, user: "whatever pins are best for the final product"):**
  the RM2 on Rev 1 uses the same RP2350 pins the Pico 2 W uses for its CYW43439
  (WL_ON GPIO23, data GPIO24, CS GPIO25, clock GPIO29), recorded in `board/pins.h`. The
  SDK's cyw43 driver and `board/wifi_pico.c` work unchanged, and on the RP2350B these
  are plain GPIOs that clash with neither the ADC pins (GPIO40-47) nor the PSRAM CS
  options.
- **Licensing:** everything that could stop a commercial sale is tracked in
  `docs/licensing.md` (software licenses, Meshtastic GPL, exFAT, radio and Bluetooth SIG
  certification, USB PID, trademarks such as "Pico", the NTP vendor zone). Update it
  whenever a library, radio, format, logo or name is added.

## 2026-11-20 — Phase 7 Bluetooth, first use: beaming

- **Order of uses (user, 2026-11-20):** beaming between Almanacs first, then a wireless
  keyboard, then a phone link, and others later.
- **Memory rule (user):** if the firmware needs more SRAM than the Pico 2 W, the
  Pimoroni Pico Plus 2 (test boards) or the final product has, then find another way:
  more RAM on the final product, or move what is in SRAM somewhere else (PSRAM). For now
  everything must fit the Pico 2 W's 520 KB.
- **Stack:** BTstack from the SDK (`pico_btstack_ble` + `pico_btstack_cyw43`), **BLE
  only** (Classic costs more memory; add it only for a feature that needs it), one
  connection at a time, small buffers (`board/bt/btstack_config.h`). License: allowed on
  the Pico 2 W and the RM2 under the SDK's `LICENSE.RP`; see `docs/third-party.md`.
- **One chip, one task:** Bluetooth shares the CYW43439 with Wi-Fi. The radio task
  (`wifi_pico.c`, `board/radio.h`) powers the chip when either is on. Wi-Fi off with
  Bluetooth on only takes the Wi-Fi interface down. The chip is off when both are off,
  and deep sleep turns both off without changing the user's settings.
- **Power:** Bluetooth On/Off is a saved user setting (`bt.on`), like Wi-Fi. While on,
  the device advertises (connectable, 1 s interval) so other PDAs find it. That draw is
  unmeasured and goes in `docs/power-log.md` with the board.
- **Beaming:** our own GATT service and format, specified in `docs/beam.md`. The link is
  encrypted with LE Secure Connections "just works" and no bonding: passive listeners
  can't read it, but there is no protection against an active man in the middle (no
  passkey). Version 1 sends memos, contacts, events and to-do items. A beam is at
  most 8 KB, received into one static 8 KB buffer that is shared with sending. The
  receiver is asked before anything is saved.
- **Pairing keys:** BTstack's flash bank (for bonded keyboards and phones later) would
  by default sit inside the LittleFS area (top 1 MB) and erase a sector there on first
  start. It is moved to the 8 KB just below LittleFS
  (`PICO_FLASH_BANK_STORAGE_OFFSET`). The firmware area shrinks by 8 KB, and
  `bt_pico.c` refuses to start Bluetooth if the firmware ever grows into it.
- **Not yet:** pairing UI (it comes with the keyboard), Classic Bluetooth, beaming apps
  (a `.pda` folder needs packing).

## 2026-11-20 — Phase 7 Wi-Fi bring-up

- **Stack:** the Pico SDK's `pico_cyw43_arch_lwip_sys_freertos` (CYW43439 driver + lwIP
  on FreeRTOS), the supported path for this chip, which is the same on the Pico 2 W and
  the RM2. Options in `firmware/board/net/lwipopts.h`: IPv4, DHCP, DNS, UDP/TCP, SNTP; no
  sockets API yet. Small pools (6 packet buffers, 6 KB heap); fine for scans, joining and
  SNTP, to be raised when an app needs throughput.
- **Power (§3), revised the same day at the user's request:** Wi-Fi On/Off is the user's
  choice, made with the On/Off buttons on the Wi-Fi screen and saved as `wifi.on`
  (`os/net.c`). Leaving the screen does not change it, and it outlasts restarts. The
  radio is still gated, not just idle: Off is `cyw43_arch_deinit()`, which drives
  WL_REG_ON low. **Deep sleep turns the radio off by itself** (`wifi_pico_sleep_off()`
  in `pwr_pstate.c`, which waits up to 30 s for a join in progress) without touching the
  setting. Waking from Pstate restarts the OS, which turns the radio back on and rejoins
  the remembered network. Light idle (WFI between events) leaves it on. The first
  version (radio on only while the screen was open) was dropped.
- **Remembered network and rejoining:** each time the radio comes up the OS scans and
  joins the remembered network if it is in range. If a connection drops, the driver
  rejoins it after 30 s, 60 s, 120 s, 240 s, then every 5 min, by waiting on its command
  queue with that timeout; nothing else wakes the CPU for Wi-Fi.
- **Threads and memory:** HAL calls only queue commands; a "wifi" task on core 1 does the
  slow work and posts EVT_WIFI. The cyw43 task (pinned to core 1) and lwIP's thread are
  created once on the first power-on and kept (lwIP cannot be shut down), so the
  FreeRTOS heap (raised 88 -> 100 KB) is used once and never freed. Cost: flash +310 KB
  (most of it the radio firmware), SRAM +36 KB in all; data+bss is now ~469 KB of 520 KB.
  **SRAM is now the tight resource on the Pico 2 W**; Rev 1's PSRAM is meant to take the
  128 KB Lua arena and the 48 KB app heap.
- **Security:** WPA/WPA2 (CYW43_AUTH_WPA2_MIXED_PSK) and open networks. WPA3-only networks
  are not supported yet. The remembered network's password is stored in plain text in
  `/flash/settings.json` (internal flash, not on the card the PC sees; since 2026-12-06
  `/flash/wifi.json`, up to 8 networks, below). Encrypting it
  would need a device key; not done.
- **Time:** Set Clock asks `pool.ntp.org` over SNTP and sets the RTC (UTC), then re-arms
  alarms. Nothing about the user is sent; the device only makes this request when asked.
- **Not found vs timeout:** the SDK reports a missing network as a timeout, so the driver
  calls it "out of range" when the name was not in the last scan.

## 2026-11-20 — Phase 7 IR Remote

- **Pins (provisional, user-approved):** GP14 = IR LED (PIO 38 kHz carrier into the
  940 nm LED's MOSFET gate), GP15 = receiver output (TSOP38238-style, active low),
  GP22 = receiver power. A GPIO powers the receiver directly through the datasheet's RC
  filter: its ~0.35 mA typical (0.45 mA max, Vishay TSOP382xx datasheet) is well inside a
  GPIO's drive, and it is off unless the Learn screen is open (CLAUDE.md §3). While it
  is off, GP15 has no pulls so nothing feeds the receiver through its internal pull-up.
- **Storage (user-approved):** one JSON file per remote in `PDA/remotes/<name>.json` with
  each button's raw mark/space microseconds and carrier; `"nec": "0x20DF10EF"` is added
  when the code is a NEC frame (bits written first-sent = top bit, as remote-code lists
  print them). Raw timings are what gets sent, so any protocol replays, not only NEC.
  Limits: 16 remotes, 24 buttons each, 300 timings per code, 24 KB per file.
- **Driver:** two PIO programs (`board/ir.pio`). Send: each FIFO word is a mark or space
  in carrier periods; the SM runs at 8x the carrier with a 3/8 duty cycle, fed by the
  "TX FIFO not full" interrupt (no DMA buffer, no busy-wait). Receive: counts in 1 us
  steps at 2 MHz, pushes each mark and space; a 30 ms gap ends a code (long enough for
  the mid-frame gaps of most AC remotes, short enough to stop before a NEC repeat 40 ms
  later). Glitches under 80 us are merged when the code is cleaned up.
- **Learning is one code at a time** with a Test button, rather than a "press and hold"
  repeat capture. Codes are sent once per tap (no repeat frames while held) for now.
- Open decision §8.3 (IrDA beaming) stays open; this is 38 kHz consumer IR only.

## 2026-11-20 — User data and apps on the microSD card (supersedes `/data` below)

- **Why:** the user asked for PC writes of at least 500 KB/s. Internal NOR flash cannot
  do it. The W25Q128JV erases a 4 KB block in ~45 ms (64 KB in ~150 ms, datasheet
  §9.6 AC characteristics, typical) and programs 256 B in ~0.4 ms, so even raw 64 KB
  writes top out near 260 KB/s, and the power-safe journal halves that. The internal
  `/data` FAT partition measured about 40 KB/s in the design estimate. The user offered
  the alternative of keeping everything of theirs on the card, which is what this does.
- **Layout now:** internal flash holds the firmware and LittleFS `/flash` (top 1 MB on
  the Pico 2 W) with OS settings only. The card holds a `PDA/` folder: `memos/`,
  `todo.json`, `datebook.ics`, `contacts.vcf`, `apps/<id>.pda/` (installed apps),
  `appdata/<id>/` (their files), `remotes/` (IR Remote). `drivers/nor_disk.c`, the
  `/data` partition and its test are removed; `fat_vol` keeps its volume argument with
  one volume, and formatting (FatFs mkfs) is now host-only.
- **USB sync shares the whole card** as a drive. The SD SPI clock goes from 12.5 to
  25 MHz (SD default-speed maximum), dropping to 12.5 MHz for good after an I/O error
  (long breadboard wires). MSC moves 16 KB per callback as one CMD25/CMD18 multi-block
  transfer. Estimate: ~650-750 KB/s for large files (USB full speed carries ~1 MB/s).
  **Not measured yet:** the console's `sdbench` and a PC copy test are pending hardware.
- **Installing apps = copying** `<id>.pda` into `PDA/apps/` (over USB sync or a card
  reader). Install from Card… is gone; Delete App… stays. Packages needing a newer API
  are skipped at scan. The launcher rescans after a sync and when the card comes or goes.
- **No card:** Memo Pad, To Do, Date Book and Address Book carry `OS_APP_NEEDS_CARD`; the
  OS shows "No Memory Card" instead of starting them (`tests/ui/nocard.txt`). Installed
  apps disappear from the launcher until the card is back. Clock, Calc, Settings and the
  launcher work without it. Alarms are re-armed from the calendar when it is readable.
- **pda.h v1 is unchanged.** App file writes stay replace-safe on FAT through the
  `x#` rename protocol in `fat_vol.c` (old or new file after a power cut), assuming the
  card itself does not tear a sector mid-write.
- **Trade-offs accepted:** user data needs a card (a card is now part of the base
  device); pulling the card while an app is open makes its saves fail (the app keeps
  running and shows the store as unwritable where it already does).

## 2026-11-20 — Phase 5 USB sync (`/data` superseded by the entry above)

- **User data moved to a FAT partition on internal flash, `/data`** (the user chose
  this over a virtual FAT drive generated from LittleFS, or copying through the microSD
  card). The PC sees it as a USB drive named `PICOPDA`. Layout: Pico 2 W (4 MB) gives
  2 MB to firmware, 1 MB to `/data` and 1 MB to LittleFS; Rev 1 (16 MB) gives 4 / 8 /
  4 MB. Clusters are 1 KB (2 KB on Rev 1), so small memos do not waste space. FAT12/16
  with an MBR partition, formatted on first boot. It is reformatted only if sector 0 has
  no boot signature, so a PC's own format is never wiped.
- **System files stay on LittleFS `/flash`:** settings, installed apps, and installed
  apps' private files, which moved from `/flash/data/apps/<id>` to `/flash/appdata/<id>`.
  That keeps the frozen pda.h promise that app file writes are atomic, and keeps apps'
  internals off the user's drive.
- **Power safety on NOR flash** (`drivers/nor_disk.c`): FAT rewrites 512-byte sectors and
  the flash erases 4 KB blocks. Every block rewrite goes through a journal: 8 spare slots
  in rotation plus a 2-block record log, and a mount finishes an interrupted write. So
  each block write is atomic and writes land in order. FAT cannot rename over a file,
  so `fat_vol_rename()` replaces in three steps: `x` -> `x#`, remove the old file, then
  `x#` -> `x`. A leftover `x#` is completed by the next open or stat of `x`, and a
  listing shows it under its real name. `tests/unit/test_nor.c` cuts power at every
  flash operation of a replace and checks the old or new file is always there; breaking
  the journal's replay makes it fail. Wear: two erases per block rewrite, roughly
  50,000 saves into one folder before its FAT block reaches the W25Q128JV's rated
  100,000 cycles. Wear spreading is a later improvement.
- **Sync flow:** when a computer configures the device (a charger never does), the OS
  stops the current app (it saves) and opens the USB Sync screen (`apps/sync`). The
  screen unmounts `/data` and only then lets the drive report a medium. Eject on the
  computer, unplugging, or Disconnect on the device (with a warning) hides the drive,
  remounts `/data`, re-arms alarms from the possibly edited calendar, and returns to the
  launcher. While shared, every `/data` call on the device fails with `HAL_FS_ENOVOL`,
  so nothing can corrupt the drive under the PC. The serial console stays up throughout.
- **USB stack:** TinyUSB runs in its own FreeRTOS task (OSAL FreeRTOS, blocking, no
  polling) as a composite device: CDC console, the Raspberry Pi reset interface (so
  `picotool -f` and 1200-baud BOOTSEL still work), and MSC. `pico_stdio_usb` was
  dropped: its writers call `tud_task()` themselves, which is unsafe next to
  mass-storage callbacks that erase flash. A 60-line stdio driver over CDC replaces it.
  The boot log now waits for a terminal inside the UI task, and only when a computer
  has configured the device. A battery or charger boot no longer waits 3 s.
- **USB IDs:** for now Raspberry Pi's VID with the SDK CDC PID (`2E8A:0009`) and
  bcdDevice 2.00, so picotool and `tools/flash.sh` keep working. A product needs its own
  PID (for example from pid.codes) before anything is distributed.
- **UF2 updates** are documented in `docs/firmware-update.md`. The file systems sit
  above the firmware and survive updates. A firmware that grows into them refuses to
  mount rather than corrupt them.

## 2026-11-20 — Phase 6 app platform (Lua)

- **Lua 5.4.7** (resolves open decision #4), vendored unmodified. Default number types
  (64-bit integers, double floats): standard semantics for app authors matter more than
  speed, and the M33's FPU is single precision anyway. Settings in `lua/lua_user.h`,
  which `lua.h` includes everywhere through `LUA_USER_H`.
- **App heap: 2 MB of the final board's 8 MB PSRAM** for the running Lua app, a fresh arena
  per run (`lua/lua_heap.c`: segregated free lists, coalescing, O(1) bins, no fixed
  per-object overhead beyond an 8-byte header). PSRAM's other 6 MB stay for framebuffers,
  app loading, the Meshtastic client's history and future needs. The bare Pico 2 W has no
  PSRAM, so it uses a 128 KB SRAM arena (`PDA_LUA_HEAP_SIZE`); the simulator uses 2 MB
  (`--lua-heap`).
- **Sandbox:** base (no `dofile`/`loadfile`; `load` text-only), string (no `dump`), table,
  math, utf8, coroutine, `os.time`/`os.clock`, and the `pda` module. No io, os, debug or
  package library and no bytecode, so an app cannot reach the file system, the VM
  internals, or a crafted-bytecode exploit. Files go through `pda.read/write` in
  `/flash/data/apps/<id>/` with strict names; `require` loads only package `.lua` files.
- **Crash containment** (`lua/lua_rt.c`): every callback runs under `lua_pcall` with a
  message handler. Errors, out of memory, Lua and C stack overflow stop the app with an
  "App Error" alert (first line of the message; traceback to the log), close its state,
  and return to the launcher. A panic longjmps out and abandons the state (its arena is
  reset anyway).
- **Watchdog:** a count hook every 1000 VM instructions stops a callback after 5 s of real
  time (time spent in a modal alert does not count) or 200 M instructions (the headless
  simulator's clock does not run while Lua does). Once tripped it fails at every
  instruction, so `pcall` cannot swallow it. The calls the OS makes for one event or
  redraw (a table's cells, gadgets, then the app's handler) share one budget
  (2026-11-30), so a slow cell function cannot hold the screen for 5 s per cell.
- **No `__gc` metamethods.** Lua runs finalizers with hooks disabled, so the watchdog
  could not stop one that loops, at GC time or at close. The sandbox's `setmetatable`
  refuses a metatable that has `__gc`; `<close>` variables (which do run with hooks)
  remain for cleanup.
- **C stack budget.** Lua runs on the UI task. `LUAI_MAXCCALLS` 50 (default 200) and
  `LUAL_BUFFERSIZE` 128 (512) bound the worst case; Cortex-M33 frame sizes from
  `-fstack-usage` put the deepest cycle (nested `string.gsub` callbacks, 55 levels with
  the error-handler allowance) near 45 KB. **The UI task stack is now 56 KB**
  (`configTOTAL_HEAP_SIZE` 88 KB). `tests/unit/test_lua.c` runs the torture cases on a
  painted stack and fails if the host high-water mark grows (70 KB optimized x86-64
  today). Re-measure with `uxTaskGetStackHighWaterMark` on hardware.
  `LUAI_MAXCCALLS` must stay a multiple of 10 (ldo.c's 10% error allowance is computed
  as `/ 10 * 11`). `LUAI_MAXSTACK` 10,000 slots so runaway recursion reports "stack
  overflow" before the heap runs out (each level also costs an ~80-byte CallInfo).
- **Packages:** `<id>.pda` folders with `main.lua`, `manifest.json` (`name`, `version`,
  `api`, `author`) and an optional 1-bit PBM icon (P1/P4, up to 32×32). Installed copies
  in `/flash/apps/`; install copies from `/sd/apps/` to `<id>.new` and then swaps it in,
  so a power cut never leaves a half-copied app (a stale `.new` is ignored and cleaned
  up). Reinstall keeps the app's data; delete removes it. Apps needing a newer
  `api` are refused. Launcher: built-in apps first, then packages by name; an **App** menu
  with Install from Card… and Delete App….
- **`pda.h` v1** drafted and implemented (`os/pda_api.c`) with static storage only: 32
  controls, 4 menus × 10 items, labels copied, field buffers and list items borrowed
  (the Lua binding anchors them in its registry). **Frozen** on 2026-11-20 with the
  user's approval. `os/pda_abi.c` pins every enum value, constant, struct layout and
  function signature with `_Static_assert`s, so an incompatible edit fails the build.
  From now on: additions bump `PDA_API_REVISION` (and add checks); removals or changed
  meaning need `PDA_API_VERSION` 2 and the user's approval.

## 2026-11-19 — Phase 4 storage

- **Storage HAL.** `hal.h` gained a small file API (`hal_fs_*`) on two volumes addressed
  by path: `/flash/...` (internal flash) and `/sd/...` (microSD). Fixed handle pools,
  no allocation. Simulator and unit tests: `sim/fs_posix.c` maps them to
  `<data-dir>/flash` and `<data-dir>/sd` (the card is "inserted" while its folder exists).
- **Internal flash uses LittleFS v2.11.3** (BSD-3, submodule `third_party/littlefs`),
  `firmware/board/fs_lfs.c`: the top 1 MB of the Pico 2 W's 4 MB flash
  (`PDA_FS_SIZE`), 4 KB blocks, `LFS_NO_MALLOC` with static caches, erase/program via
  `flash_safe_execute()`. It refuses to mount if the firmware image reaches the region.
  One SDK mutex serialises the UI task and the serial console. **Untested on hardware.**
- **Power-safe writes:** every save writes `<file>~` and renames it over the target
  (`os/fs.c`, `fs_writer_t`), so a power cut leaves the old or the new file, never half.
- **Data folder** `/flash/data/`: `memos/NNNN.md`, `todo.json`, `datebook.ics`,
  `contacts.vcf` (formats from CLAUDE.md §4).
- **Settings** live in `/flash/settings.json`, a flat JSON object of short dotted keys
  (`display.color`, ...). Kept in RAM; saved when an app stops, or right away by code
  that must not lose a change. Unknown keys survive a rewrite.
- **App heap** (`os_app_alloc`): 48 KB that the running app allocates from and that is
  released in full when it stops (mark/release for temporary buffers, no `free()`).
  Memo Pad and To Do keep their lists and file buffers there, so apps do not each hold
  SRAM all the time. It moves to PSRAM on boards that have it.
- **Memo Pad**: any `*.md` in `data/memos` is a memo; new ones are `NNNN.md`. The title is
  the first non-blank line without a leading `#`. Saved on Done, app switch, and 3 s
  after the last change. Memos over 4 KB (from a PC) open read-only, never cut.
- **To Do List**: `data/todo.json` is an array of `{text, done, priority 1-5, due
  "YYYY-MM-DD"}`. Other keys are ignored and not written back. Sorted by priority, then
  due date. A file that does not parse is shown read-only and never overwritten. Due
  dates are picked from No Date / Today / Tomorrow / One Week Later, or with the date
  picker (Choose Date...). Overdue items show "!" after the date.
- **Calculator**: immediate execution (2 + 3 x 4 = 20, like a pocket calculator), 12
  digits, results of 1e12 or more show Error. Memory is saved as `calc.mem`.
- **Alarms are an OS service** (`os/alarm.c`): one slot per owner (Clock, Date Book). The OS loop wakes for the earliest one and programs `hal_rtc_set_alarm()` for
  sleep. The alert appears over whatever app is open, with OK / Snooze (5 min). Slots
  live in RAM; owners re-arm them from settings at boot. An alarm that comes due while a
  menu or dialog is open rings when it closes.
- **Clock**: one daily alarm (`clock.alarm_on`, `clock.alarm` = minute of day), set with
  hour/minute -/+ buttons; Set Clock edits the RTC with -/+ per field. The face redraws
  once a minute. The buzzer/vibration call is a TODO until those drivers exist.
- **On-screen keyboard** lives in the silkscreen writing area (not a dialog): the
  "abc" / "123" corners open the letters or numbers/symbols layout, keys post
  `EVT_CHAR` straight into the focused field with the app still visible, Shift is
  one-shot, Hide (or switching apps) restores the writing area. Four rows of 29 px keys,
  23 px per key.
- **iCalendar / vCard files are edited without losing anything** (`os/vtext.c`). The
  reader unfolds lines and remembers each line's byte range. On save, records that
  weren't changed are copied from the old file byte for byte. A changed record is
  written from its fields and keeps every line the device doesn't use, copied as it was
  (LOCATION, ATTENDEE, PHOTO, X-..., VTIMEZONE, VTODO). After saving, the database is
  reloaded from the new file.
  A record with a property too long to edit, or (vCard) in quoted-printable or another
  charset, is view-only instead of being cut. Like todo.json, a file that doesn't parse
  or doesn't fit in memory is shown read-only and never overwritten. Both databases
  size themselves to whatever app heap is free (on the Pico 2 W about 210 events, up to
  21 of them with custom repeat rules, and 25 KB of text; or 300 cards with 29 KB), so
  PSRAM later raises the limits with no code change.
- **Date Book** (`data/datebook.ics`, iCalendar 2.0). Day view with 8:00-6:00 slots in
  12-hour form, untimed events first (diamond), a week bar in the title row, and a month
  view. Event details: description, date and time (pickers), alarm, repeat
  (None/Daily/Weekly/Monthly by date/Yearly), and note.
  - Repeat rules: every RRULE part of RFC 5545 is followed (`dbk_rule.c`): BYDAY with
    ordinals, BYMONTHDAY/BYMONTH lists, BYYEARDAY, BYWEEKNO, BYSETPOS, WKST, COUNT,
    UNTIL, and HOURLY/MINUTELY/SECONDLY. The device works in whole days: an event shows
    on each day with an occurrence, at DTSTART's time (BYHOUR/BYMINUTE don't add more
    times in a day). RDATE adds dates (PERIOD values are kept, not shown). Rules the
    form can make (every N days/weeks/months/years, weekdays, monthly "2nd Tuesday")
    are edited there; any other rule shows as "Monthly (custom)" etc., is kept exactly
    as written, and is replaced only if the user picks a different repeat. A rule with
    a list longer than 8 entries, or RSCALE/SKIP (RFC 7529), shows on its first date
    only and is kept.
  - Deleting one date of a repeating event adds an EXDATE. Editing a repeating event
    changes every date; moving its date moves the whole series. A date moved by another
    calendar (a VEVENT with the same UID and RECURRENCE-ID) replaces that date of the
    series; deleting the whole series removes its moved dates too.
  - Times: see "Time zones" below. Each event keeps its zone (TZID, UTC, or floating);
    an edited event keeps it, and the form shows and takes device local time.
  - Reminders use the first VALARM whose TRIGGER is relative to the start, before it.
    The next reminder is found by scanning the file with about 1 KB of static memory
    (no app heap), at boot, after one rings, after each save, and after Set Clock (new
    `alarm_rearm_all()`). Two reminders in the same minute show as one, with "+1".
- **Time zones** (`os/tz.c`). The RTC keeps UTC; everything shown is local time in the
  device's zone, picked in Settings from 67 built-in zones (saved as `clock.tz`, an IANA
  name) with today's daylight-saving rules in POSIX TZ form. No zone chosen = UTC, and
  new events stay floating as before. Past rule changes are not kept (not needed for a
  calendar's future dates). Changing the zone re-arms every alarm; the daily alarm stays
  at the same wall time across daylight-saving changes.
  - Calendar files: a TZID is read from the file's VTIMEZONE (Outlook names like
    "Eastern Standard Time" work), else from the built-in list by IANA name, else taken
    as device time. Each date of a repeating event is converted on its own, so a weekly
    9:00 New York call shows at 15:00 in Berlin, then 14:00 during the two weeks when
    only the US has changed clocks.
  - A VTIMEZONE is read as its latest STANDARD/DAYLIGHT rules (a yearly "nth weekday"
    or "weekday on or after day N" change). Up to 12 zones per file; an event in a 13th
    zone is view-only so its TZID isn't lost.
  - New timed events get the device's zone, and a VTIMEZONE for it is added at the end
    of the calendar if the file has none. UNTIL is written in UTC for zoned events, as
    RFC 5545 requires.
  - The `clock.utc_offset` setting is gone.
- **Address Book** (`data/contacts.vcf`; reads vCard 2.1, 3.0 and 4.0, writes 3.0 for
  new cards).
  - Fields: name parts (N), company (ORG), title, Work/Home/Mobile/Other phone, e-mail,
    one address, and note. A CELL number goes to Mobile; FAX, PAGER and untyped numbers
    go to Other. A second number of a kind goes to Other if it's free; otherwise it's
    kept but not shown.
  - Changed cards keep each property's original TYPE parameters. FN is rewritten only
    when the name changes.
  - The list is in name order (last name, else company), with Look Up. Editing is a
    table of labelled fields edited in place, plus a note page. A card emptied of all
    fields is deleted.
- **Sim scripts** gain `putfile`/`rmfile` (edit storage like a PC would; `putfile` makes
  missing folders) and `reboot`/`powercut`. `settime` takes local time in the current
  zone.
- **Handwriting recognizer** (`ui/stroke.c`). Our own single-stroke set, not derived
  from any existing PDA's stroke table: each letter is one stroke shaped like its
  lowercase handwritten form (loop + stem for a, cursive loop for l, \|/ path for x,
  L-shape or hooked t, ...); digits are ordinary handwritten digits written in the right
  half. Straight lines are gestures: right = space, left = backspace, down then left =
  return, up = shift (twice = caps lock, three times = off), tap = period. A stroke from
  the writing area up into the app area opens a help chart drawn from the templates
  themselves.
  - Matching: resample to 32 points, uniform scale (keeps aspect, so a line stays a
    line), centroid at the origin, mean point distance against each template, with the
    stroke also tried turned ±8° and ±16° for slanted writing. Direction matters. Above
    a distance of 0.17 the stroke is rejected (nothing typed).
  - Templates are path strings (lines and elliptical arcs) in flash; points are made on
    demand into static buffers, so no allocation and about 2 KB of RAM. The unit test
    writes every shape 45 ways (scale, aspect, slant, shear, jitter): 2 of 1845 are
    misread (limit 1%).
  - Sim scripts gain `write TEXT`, which draws each character's real stroke through the
    pen pipeline (capitals use the shift stroke), so UI tests exercise the recognizer.
- **microSD (FAT).** Three layers, the lower two plain C and tested on the host:
  - `drivers/sd_spi.c`: SD cards in SPI mode per the SD Physical Layer Simplified Spec
    v9.10 ch. 7: CMD0/CMD8/ACMD41/CMD58 start-up, SDHC/SDXC and v1/v2 SDSC (MMC
    rejected), CRC checking on (CMD59) with one retry on a CRC error, multi-block
    transfers. Busy waits poll for 1 ms, then sleep 1 ms between polls.
  - `drivers/fat_vol.c`: FatFs R0.16 (patched) over any block device, mirroring
    `hal_fs_*`. FAT12/16/32 and exFAT, UTF-8 long names (64-byte HAL limit; longer names
    are hidden from listings). FAT cannot rename over a file atomically, so rename removes
    the target first; `/sd` is for user files, the OS keeps its data on `/flash`.
  - `board/sd_pico.c`: SPI0 at 400 kHz for start-up, then 12.5 MHz (breadboard-safe;
    `PDA_SD_FAST_HZ`). The card is unpowered until the first `/sd` access, and powered
    down 3 s after the last handle closes and before Pstate sleep; while it is off,
    CS/SCK/MOSI are driven low and MISO floats with no pull (no back-powering). Card
    detect is read before each access (no interrupt); a pulled card makes open handles
    fail with `HAL_FS_ENOVOL`.
  - Pins (PROVISIONAL, approved 2026-11-19): SPI0 MISO GP16, CS GP17, SCK GP18,
    MOSI GP19; card detect GP20 (low = card in); power-gate enable GP21. SPI1 stays free
    for the display.
  - Tests: `test_sd` runs the driver against a simulated card (all card types, CRC
    faults, slow and stuck cards, removal) with FAT and exFAT on top; `sd.image_check`
    has `pda-sim --sd-image` write files to a self-formatted image and to a `mkfs.fat`
    image, then checks both with `fsck.fat`. That check found the R0.15a FSInfo bug.
  - UNTESTED ON HARDWARE. Sleep current with the card powered down still needs the PPK2
    (CLAUDE.md §3 rule 7).
- **Open for Phase 5:** USB mass storage needs a FAT volume, but internal data is on
  LittleFS. Options then: expose only the SD card, or keep a FAT image of the data folder
  for sync. The `/flash/data` path is the only place apps name, so either works.

## 2026-11-18 — Phase 3 UI toolkit

- **Fonts.** Two hand-drawn originals (`std`: cap height 10, line 16; `small`: cap 7,
  line 11). `bold` is std with strokes doubled to the right; `large` is small scaled 2x
  with EPX smoothing (cap 14, line 22). ASCII only for now.
- **Color theme** stays mostly black on white: blue titles/frames, cyan selection, red
  insertion point and warning icons, blue silkscreen ink. Launcher icons gain a few
  accent colors. Mono uses only black and white.
- **Insertion point does not blink**, so an idle text field never wakes the CPU.
- **Modal UI** (menus, alerts, popup lists) runs nested event loops, as the classic
  devices did, and restores the screen from one 28.8 KB save-behind buffer (app area
  rows). A nested modal that cannot get the buffer makes the app repaint instead.
- **Silkscreen layout** (y 240-399): a row of soft buttons Home / Menu / Calc / Find,
  then the writing area split letters | numbers with "abc" / "123" corners. Drawn by the
  OS; apps flagged `OS_APP_FULLSCREEN` (the test pattern) own it instead.
- **App buttons** 1-4 launch Date Book, Address, To Do, Memo Pad; the Calc soft button
  launches the calculator. Unwritten apps are stubs that say which phase brings them.
- **Launcher** shows the time in the title tab, refreshed once a minute. Short names
  (`label`) are used where a title does not fit ("Calc", "To Do"). No categories or
  battery gauge yet.
- Settings are not saved yet (storage arrives in Phase 4).

## 2026-11-18 — Phase 0 foundations

- **HAL location.** The HAL interface lives in `firmware/hal/hal.h` (a directory not listed
  in the original layout). Shared code (`os/`, `ui/`, `apps/`) includes only `hal.h`.
  Implementations: `firmware/board/hal_pico.c` and `sim/hal_sdl.c`.
- **Third-party code is pinned as git submodules** under `third_party/`: pico-sdk **2.3.1**
  (only the tinyusb and cyw43-driver sub-submodules are fetched) and
  `raspberrypi/FreeRTOS-Kernel` (RP2350 SMP port) at commit `4f7299d`. `tools/bootstrap.sh`
  fetches them. Environment variables `PICO_SDK_PATH` / `FREERTOS_KERNEL_PATH` still override.
- **Pstate sleep uses the SDK's `pico_low_power` library** (new in SDK 2.3) rather than raw
  powman register code. Retained data uses the SDK's `__persistent_data` section; the
  firmware refuses to sleep unless that section is entirely inside SRAM bank 0, and it
  requests a Pstate with only SRAM bank 0 powered.
- **Color indices are the panel's 3-bit RGB value** (R = bit 2, G = bit 1, B = bit 0;
  black = 0, white = 7), stored one per nibble. The driver can pack them directly.
- **Mono mapping:** in mono mode every color except white shows as black (rather than a
  luminance threshold), so text and lines drawn in any raw color stay visible on a white
  form. Theme roles (Phase 3) will handle the intended mono look; this rule only covers
  raw colors.
- **Simulator screenshots** are written and compared with libpng (system library,
  libpng license). Screenshots capture the simulated panel, not the framebuffer.
- **Headless simulator time is virtual** and the wall clock starts at 2026-01-01 00:00:00,
  so screenshot tests are deterministic.
- **The display is reported "not detectable"** at boot: the JDI panel is write-only SPI.
  The firmware treats it as absent until the Phase 1 driver exists.
- **Provisional pins:** I2C0 on GP4 (SDA) / GP5 (SCL), used only for boot-time probing.
  Not final; the full map is set with the Rev 0 schematic.
- **Provisional button set:** power, app1–app4, up, down, left, right (9 buttons).

## 2026-11-22 — Turning off (auto-off and the power button)

- Settings ▸ Auto-off: 1, 2 or 3 minutes (default 2, `power.auto_off` in seconds). Any
  pen, key or character input restarts the timer; so does an alert popping up by itself
  (an alarm, a beam), and an open dialog does not keep the device on.
- Off = Pstate (SRAM0 retained), which wakes by restarting the firmware. So the OS keeps
  a small record across it (`hal_power_off(wake_rtc, keep, len)`): the app to reopen and
  every alarm slot's time and label. Without it a snoozed alarm would be lost, and the
  alarm that wakes the device could be re-armed for the next day instead of ringing.
- Never off while USB sync or a phone sync session runs (`OS_APP_STAY_AWAKE`) or a beam is
  being sent; the timer starts again instead.
- Waking reopens the app that was open (not the app of the button pressed, unlike Palm).
- The board cannot turn off yet: the wake pins are not assigned (`pins.h`), and
  `pico_low_power` helpers take one pin or the timer, so several wake sources need powman
  registers set directly (RP2350 datasheet §6.2, POWMAN). Phase 1/2 hardware work.

## 2026-11-22 — Private records (file formats agreed with the user)

- Marks: `CLASS:PRIVATE` in `.ics` events and `.vcf` cards (standard; `CONFIDENTIAL` read
  as private too, `PUBLIC` dropped as the default); `"private": true` in `todo.json` items
  (and to-do beams); a first line `<!-- private -->` in a memo (hidden when the Markdown is
  rendered). Old files load unchanged; records gain the mark only when marked.
- Password: only a salt (from the RP2350 TRNG) and a 2000-round salted SHA-256 (128 bits
  kept) are stored in `/flash/settings.json` (`sec.salt`, `sec.hash`); own SHA-256 code.
  Removing the password sets the mode back to Show.
- Modes (`sec.private`): Show, Mask (grey bars that open after the password), Hide (left
  out of lists and month dots). Find lists private records only in Show mode. Showing more
  than before asks for the password; Mask or Hide need a password to be set first.
- Phone sync, beams and USB sync still carry private records (they go to the user's own
  devices), and the card is not encrypted: anyone with it can read them. The Security
  screen says so.
- The settings live in a launcher app "Security" (as on the IIIxe) rather than another
  row on the already full Settings screen.

## 2026-11-22 — Sketch Pad stores sketches as PNG

- One file per sketch, `PDA/sketches/NNNN.png`: 240×200, 4-bit indexed, the palette is
  the panel's 8 colors, and a `tEXt` "Creation Time" chunk names it in the list. Any PC
  image viewer opens it over USB sync (an open format, as CLAUDE.md §4 asks). PNG is
  patent-free, so `docs/licensing.md` needs no change.
- The device writes uncompressed ("stored") deflate blocks (about 24 KB a sketch, own
  code: CRC-32 from `os/crc32.c`, Adler-32), so no zlib or inflate code is needed. It opens
  only files of that kind; a sketch re-saved compressed by a PC program is listed but says
  it cannot be opened, and is left untouched. An inflate decoder could be added later.
- The canvas (24 KB) and the list live on the app heap; nothing new in static SRAM except
  a 270-byte file reader.
- Sketches save themselves 3 s after the pen lifts, on Done and when the app stops; a
  blank sketch is deleted rather than kept. Sketch Pad is after Phone in the launcher, so
  installed Lua apps now start on a fourth row (the launcher scrolls).

## 2026-11-22 — Expenses are kept as CSV

- `PDA/expenses.csv` (RFC 4180): `id,date,category,amount,payment,vendor,note`, ISO
  dates, amounts with a "." and two decimals, CRLF lines. A spreadsheet opens it as it
  is, so the store doubles as the "CSV export"; the Export menu also writes the period on
  screen to `PDA/export/expenses-<YYYY-MM | YYYY | all>.csv` for an expense report.
- Columns are found by header name, so a file re-saved by a spreadsheet (BOM, reordered
  columns, quoted "1,200.00") still loads; unknown columns are dropped on save. A file that
  cannot be read is shown read-only and never overwritten (as for `todo.json`).
- Each row has a 16-hex-digit `id` from the start (the record-ID plan, §8.4, approved
  2026-11-22), so Phase 11 sync needs no change to this format.
- No currency: amounts are plain numbers (a leading $, £, € or ¥ is accepted when typed or
  read). Up to 600 expenses (app-heap budget); Export and delete old ones beyond that.

## 2026-11-22 — Reader keeps books and places on the card

- Books are any `.txt` or `.md` files in `PDA/books/` (UTF-8; common punctuation and
  accented Latin letters are shown as ASCII, since the fonts are ASCII only; Markdown
  headings are bold, other Markdown is shown as written).
- Each book's place and bookmarks: `PDA/books/bookmarks/<book file name>.json`,
  `{"at": 1234, "marks": [{"at": 100, "name": "Chapter 2"}]}` with byte offsets into the
  file, so they move with the books folder and a PC can read them. A book that got shorter
  opens at its start.
- Only a 3 KB window of the book is in memory; the HAL gained `hal_fs_seek()` (FatFs
  `f_lseek`, LittleFS `lfs_file_seek`, stdio in the simulator) so pages read from any point.
  The previous page is found by laying out from an earlier line break.

## 2026-12-05 — Camera module decisions (user)

Asked before starting the camera module (`docs/modules.md` §1, "Decisions to make"):
- **Hardware:** design A, the Seeed XIAO ESP32S3 Sense, decoding QR codes on the module
  (already the plan, CLAUDE.md).
- **Photos:** JPEG files in a new card folder `PDA/photos/`, named by date and time
  (`2026-12-05_103000.jpg`), no subfolders.
- **QR codes:** standard formats first, plus our own `ALMANAC:` header (version 1) for
  built-in apps **and installed apps**: an app lists the kinds it takes in its manifest
  (`"qr": [...]`) and reads the code with `pda_qr_body()` / `pda_qr_field()`, `pda.h`
  revision 5. Spec: `docs/qr.md`.
- **Installing apps from a QR code: later**, with the app store (needs the single-file
  package format and HTTPS downloads); the header's `APP`/`VER`/`SHA256`/`URL` keys are
  reserved for it.
- **EEPROM flag approved:** a new flags bit "power only while its app runs"
  (`docs/expansion.md`); modules without it stay powered while plugged in, as before.
- **Several Wi-Fi networks approved:** up to 8 remembered in `/flash` (passwords never on
  the card); the strongest known one is joined.

Made while building it (2026-12-05, simulator):
- **JPEG decoding: TJpgDec R0.03** (ChaN; free for any use) for the Photos viewer: small
  (≈ 10 KB of working memory), decodes at 1/2..1/8 scale, so a 1600 × 1200 photo needs
  no big buffer. It cannot decode progressive JPEGs; those show a message. The camera
  module sends baseline JPEGs. Built with `-fwrapv` (its IDCT overflows on damaged files).
- **No QR decoder on the PDA** for now: the module decodes (design A), so `os/qr.c` only
  classifies and parses text. A decoder (`docs/third-party.md`) waits until a module
  without its own decoding needs one.
- **A scanned code crosses the app switch in the handoff area** (`hal_handoff_area`,
  20 KB; on the board the screen's save area in PSRAM), not in static SRAM. Static SRAM
  grew by 432 bytes for the whole camera work.
- **An installed app's `"qr"` list is read from its manifest when a code arrives**, not
  kept in the installed-app list: keeping it there made each entry bigger and lowered
  how many apps fit in the list's 1 MB.
- **Wi-Fi codes offer no memo**: they hold a password, and passwords never go on the
  card.
- **Failed records:** when an app cannot read a scanned record, it says so and nothing is
  added (the spec said "offered as a memo instead"; the confirmation's Memo button
  already does that, so the spec was changed to match).

## 2026-12-06 — Several remembered Wi-Fi networks (approved 2026-12-05)

- **Up to 8 networks in `/flash/wifi.json`** (`{"networks":[{"ssid":...,"pass":...}]}`,
  most recently joined by the user first; a new file, approved with the camera
  decisions). Not in the settings store: its strings hold 39 characters and it has 32
  keys, so a 63-character WPA password never fitted (the single remembered network
  before had that bug). Passwords stay in plain text on internal flash, never on the
  card, as before. The settings' old `wifi.ssid` / `wifi.pass` move into the file at the
  first start and are cleared.
- **Joining:** when the radio comes up, the **strongest** remembered network in range is
  joined (the scan lists the strongest first), not the latest; if it refuses (a changed
  password) or fails, the next strongest is tried.
- **The order** changes only when the user joins a network (Settings ▸ Wi-Fi, a scanned
  Wi-Fi code): it goes first, and a ninth network drops the last. Joining by itself does
  not reorder, so the radio coming up never writes flash.
- **UI:** Wi-Fi ▸ Remembered Networks... (replaces Forget Network): the list, and
  Forget... for one (which also leaves it if joined). The password dialog is filled in
  for any remembered network.
- The list is read from the file when needed, into the app heap for the moment, so it
  costs no static RAM in `os/net.c` (the dialog's names: 296 B).

## 2026-12-05 — Reader reads EPUB and HTML books

- User's request: a reader for `.txt` and EPUB files "and such". Reader already read `.txt`
  and `.md`; it now also takes `.epub` (2 and 3, without DRM) and `.htm` / `.html` /
  `.xhtml` (`docs/reader.md`).
- Such a book is turned into plain text once, the first time it is opened, and then read
  with the same paging, bookmarks and places as a `.txt` book (byte offsets into the text).
  Chapters come from the book's table of contents.
- New files on the card, a cache (not user data): `PDA/books/.cache/<book>` (the text)
  and `PDA/books/.cache/toc/<book>` (JSON: version, the book's size and time, title,
  chapters). Rebuilt when missing or out of date; safe to delete.
- DEFLATE and ZIP are our own code (`os/inflate.c`, `os/zip.c`, from RFC 1951 and
  PKWARE's APPNOTE), not a library: about 4 KB of flash, no new licence to track.
- Also fixed: an app that copies its widget templates at each start lost its anchoring on
  bigger panels the second time it opened (Reader, Expenses): `ui_form_set_widgets()`.

## 2026-11-22 — Static SRAM is full on the Pico 2 W

- After the Phase 4d apps, about 920 bytes of static SRAM are left before the 2 KB newlib
  heap (`__end__` vs 0x20080000). Expenses first overflowed it by 184 bytes.
- Big users: Lua arena 128 KB, FreeRTOS heap 100 KB, app heap 48 KB, framebuffer 48 KB plus
  its 28.8 KB save area, USB MSC buffer 16 KB.
- New apps keep their forms and buffers on the app heap. Freeing more needs the user's
  call (per the SRAM rule): e.g. measure and trim the FreeRTOS heap on the board, a smaller
  Lua arena on the bare Pico 2 W only, or boards with PSRAM (Pico Plus 2, Rev 1).

## 2026-11-22 — Target boards: Rev 1, with the Pico Plus 2 for testing

- The user chose the **Rev 1 board** (RP2350B + 8 MB APS6404L PSRAM) as the real target,
  with the **Pimoroni Pico Plus 2** (RP2350B, 8 MB PSRAM) as its test board. The bare
  Pico 2 W (no PSRAM) stays a smoke-test board: it must still build and boot, but features
  may be smaller there (e.g. the Lua arena) rather than holding the product back.
- So the SRAM limit above applies to the Pico 2 W build only. On the PSRAM boards, large
  buffers that need no speed (Lua arena, USB MSC buffer, framebuffer save area) go to PSRAM.

## 2026-11-24 — PSRAM build for the Pico Plus 2 W (and Rev 1)

- Test board: the **Pimoroni Pico Plus 2 W** (user, 2026-11-24): RP2350B, 16 MB flash,
  8 MB PSRAM (CS on GPIO47), RM2 radio on GPIO23/24/25/29 like Rev 1, so Wi-Fi and
  Bluetooth run unchanged. Build: `-DPICO_BOARD=pimoroni_pico_plus2_w_rp2350`.
- PSRAM comes from pico-sdk 2.3.1's own support, not our own driver: `hardware_psram`
  sets the chip up during boot, and the SDK's linker script maps `__uninitialized_psram()`
  sections to 0x11000000. `PICO_AUTO_DETECT_PSRAM_SIZE=1` reads the chip's ID first, so a
  missing or dead chip is reported (console `status`) instead of faulting. Any board whose
  header sets `PICO_PSRAM_SIZE_BYTES` gets `PDA_HAS_PSRAM` (firmware/CMakeLists.txt).
- In PSRAM: Lua arena **2 MB** (was 128 KB SRAM), framebuffer save area 28.8 KB
  (`hal_ui_save_area()`, new HAL call), USB MSC buffer 16 KB (only TinyUSB's
  `msc_device.c` gets the PSRAM section, so the console's buffers stay in SRAM).
  Static SRAM: ~172 KB free before the newlib heap (Pico 2 W: still ~920 bytes).
- If PSRAM fails: Lua apps refuse to start ("no memory for apps"), menus and dialogs
  repaint instead of restoring what was behind them, and the USB descriptors leave out
  the drive (console and reset interface stay).
- Pstate wake reboots through `main()`, so the SDK sets PSRAM up again; nothing in PSRAM
  needs to survive sleep. The SDK's flash writes save and restore the PSRAM (CS1) setup.
- Not moved yet: the 48 KB app heap and 100 KB FreeRTOS heap stay in SRAM (built-in apps
  use the app heap constantly; PSRAM is slower). The freed SRAM is room for them to grow.
- **Untested on hardware** until a Pico Plus 2 W arrives. Check then: `status` shows
  "PSRAM present, 8 MB", a Lua app runs, menus restore, and a USB copy reaches the target
  speed (the 16 KB MSC buffer now passes through the XIP cache).

## 2026-11-24 — Pico 2 W dropped; app heap in PSRAM

- **Pico 2 W no longer supported** (user): it has no PSRAM and won't be useful once the
  Pico Plus 2 W arrives. PSRAM is now required: the firmware build defaults to
  `pimoroni_pico_plus2_w_rp2350` and refuses a board header without PSRAM. The
  "no PSRAM" code paths are gone; the fallbacks for a *dead* PSRAM chip stay.
- **Rev 0 uses a Pimoroni Pico Plus 2 W module** instead of a Pico 2 W (user). To check
  before the schematic: footprint, height, which GPIOs it breaks out, and that its radio
  is an RM2 (BTstack license, `docs/licensing.md`). Parts list and cost estimate
  (`docs/Pico_PDA_Parts_List.xlsx`) still show the Pico 2 W.
- **Moving apps' static RAM onto the app heap is dropped** (user): it only helped the
  Pico 2 W, and Date Book and Address would have lost record room.
- **App heap: 48 KB SRAM → 2 MB PSRAM** (`hal_app_heap()`, user). Date Book and Address
  load every record into what is left of it, so they were limited to ~184 events /
  ~169 contacts (then read-only, never overwritten). Measured in the simulator with
  typical records: now ~9,300 events (a ~2.5 MB .ics) and ~8,500 contacts.
- Memory now: ~220 KB of static SRAM free; PSRAM holds app heap 2 MB, Lua arena 2 MB,
  save area 28.8 KB, USB MSC buffer 16 KB (~4 of 8 MB).
- To check on hardware: opening Date Book with a large calendar (the whole file is read,
  and `os_app_alloc()` zeroes the record pool, up to 2 MB of PSRAM writes), and list
  scrolling speed with records in PSRAM sharing the XIP cache with code.
- **Later (user):** Date Book and Address read records from the card, keeping only an
  index in RAM, for no practical limit and fast opening (Date Book, Address, Find,
  beaming, phone sync). CLAUDE.md §7 planned item 2.

## 2026-11-24 — Stable record IDs and change times (Phase 11, first item)

Approved by the user 2026-11-22 (CLAUDE.md §8.4); the base for two-way sync with Almanac
Desktop. Shared code: `os/recid.c`.

- **IDs** are random UUIDs (version 4), so the device, a second device and a computer never
  pick the same one. IDs written by other programs are kept as they are (up to 63 bytes;
  a longer to-do `"id"` is replaced).
- **Contacts** (`contacts.vcf`): vCard `UID` (kept raw, with its parameters) and `REV` =
  time of the last change on the device. A card without a UID gets one: on the next save
  a single `UID:` line is added after its `BEGIN:VCARD` line and everything else is
  still copied byte for byte (the inserted line uses the file's own line ending). New
  and edited cards, and cards marked private or not, get `REV`. A received card (beam,
  phone sync) whose UID is already in the file gets a new UID.
- **Events** (`datebook.ics`): iCalendar `UID` as before; new events now get a UUID
  (they were `<time>-<n>@almanac`, which two devices could repeat). A changed event gets
  `DTSTAMP` (RFC 5545: with no METHOD it is the last-revision time) and also
  `LAST-MODIFIED`, which calendar programs read. Events without a UID get one line, as
  for contacts. Received duplicates already got a `-beam...` suffix.
- **To-dos** (`todo.json`): `"id"` and `"changed"` (ISO 8601 UTC,
  `2026-11-24T15:30:00Z`). Items without an ID get one, written on the next save; a
  received item whose ID is in the list gets a new one. On save, only items whose
  contents (text, done, priority, due, private) changed since loading get a new
  `"changed"`.
- **Memos**: identified by file name; their change time is the file's own time, which
  FAT stamps from the clock on every write (local time, as FAT has no zone). No format
  change.
- **Clock not set** (no RTC yet, time counting from 1970): no change times are written,
  rather than wrong ones. (`DTSTAMP` is still written, as iCalendar requires it.)
- Older files load unchanged and gain IDs on their next save. Beams and phone sync carry
  the IDs and times, since they use the same formats. The PDA Link protocol still
  addresses items by position within a session.
- While here: the To Do list limit went from 100 to **1,000** items (the app heap is
  2 MB now).

## 2026-11-24 — Screen size: the 2.7" panel is too small; firmware for any panel

The user tried the 2.7" JDI panel at true size in the simulator and could barely read the
text. They want a 4.4"–8" screen with the same weeks of battery life and an update speed
like the memory-in-pixel panel's, buyable in bulk from a reputable seller. E-paper is
acceptable to them in principle, mono is fine.

- **Proposed: Sharp LS044Q7DH01** (4.4", 240 × 320 portrait, black and white, memory LCD).
  Its pixels are about twice the size of the 2.7"'s, so the same fonts read about 1.9×
  larger; the app area stays 240 × 240 and the silkscreen gets 80 rows. Not adopted yet:
  the user is trying it in the simulator (`--panel ls044`); it needs a 5 V boost (ask
  before changing the power design) and will raise the cost.
- **Ruled out:** e-paper (Good Display GDEY0583T81 5.83", 7.5" panels): 0.3 s partial
  updates, a flashing full refresh every few updates, no resistive touch for a stylus;
  JDI LPM044M141A 4.4" color: quote-only, JDI closing its Mobara plant (2025), and its
  small pixels bring back the small text; nothing 6–8" in memory-LCD form is sold in small
  quantities.
- **Firmware for any panel** (user): later versions or new devices will use other screens.
  The panel is now described at run time (`hal_lcd_info()`); the framebuffer and the
  silkscreen size themselves (tall and compact layouts); color is hidden on mono panels.
  Apps still use a 240 × 240 area; the plan to make them fit any size, including a
  `pda.h` change that needs the user's approval, is in `docs/display.md`.

## 2026-11-24 — Sharp LS044Q7DH01 adopted; pda.h revision 1 (screen size)

- The user tried the 4.4" panel at true size in the simulator ("practically perfect")
  and adopted it. It replaces the 2.7" JDI color panel on every board; it brings a 5 V
  boost and a higher display cost (base device may go over $100: re-estimate). The
  firmware and the simulator default to it; the existing UI tests stay on the 2.7"
  panel (where their references were made) until the apps fit any size.
- The user approved changing `pda.h` for screen sizes. Done as **revision 1** (an
  addition; v1 apps are unaffected): `pda_screen()` / Lua `pda.screen()` give the app's
  area, pixel pitch and whether the panel has color; a manifest with `"screen": "any"`
  gets the whole app area, other apps 240 × 240. The app area is 240 × 240 on both
  panels today; the rest of the plan is in `docs/display.md`.

## 2026-11-24 — Record limits raised for the 2 MB app heap

The app heap moved to PSRAM (2 MB, was 48 KB), so the limits that only existed to fit
the old heap went up (user's request). Lists and text that live on the app heap:

| Limit | Before | Now | Heap at the limit |
|---|---|---|---|
| Memos listed (`MEMO_MAX`) | 128 | 2,000 | ~146 KB list + 4 KB row map |
| Memo size (`MEMO_TEXT_MAX`) | 4 KB | 16 KB | 16 KB |
| Expenses (`EXP_MAX`, text pool) | 600 (20 KB) | 5,000 (160 KB) | ~240 KB |
| Sketches listed (`SKETCH_MAX`) | 128 | 500 | ~44 KB |
| Reader books listed (`MAX_BOOKS`) | 64 | 256 | ~19 KB |
| Launcher icons (`MAX_APPS`, pointers) | 32 | 64 | 256 B static |

Kept: installed Lua apps (`PKG_MAX` 24), whose table (icons, names) is static SRAM; it
grows with the app store work. (Superseded the same day: no set number of apps; see
"No limit on installed apps" below.) To-dos (1,000), contacts and events were already sized
for the big heap. Memos over 8 KB cannot be beamed or synced over the phone link (one
message is at most `HAL_BT_BEAM_MAX`, 8 KB): they answer `too-big` and stay on the card.
Static SRAM went down by 128 B (the memo row map moved to the heap).

## 2026-11-24 — Apps fit any app area: anchors (display plan steps 1, 2, 5)

User: screen-size work before more desktop work. The app area is now worked out from the
panel (square when that leaves an 18–30 mm silkscreen; 240 × 240 on both real panels),
and forms fit it with **anchors** instead of being rewritten as layout code: each widget
keeps its 240 × 240 design rectangle and says which edges it follows (`ui/form.h`). Why:
the ~300 widgets in 22 apps keep working unchanged on 240 × 240 (all reference images
identical), a new screen is still designed in one fixed size, and the result looks like
the classic PDA's stretched to the room. Rejected: a layout engine with rows/columns
(rewrites every form, more RAM and code); scaling the UI (forbidden by §2, blurry or
blocky on 1-bit panels).
- Anchors live in a new `anchor` byte (positional initializers may leave it out, so
  `-Wno-missing-field-initializers`); `flags` was tried and rejected because apps
  overwrite flags at run time. Cost: +1.6 KB static SRAM (4 bytes of padding a widget).
- Simulator test panel `ls032` (Sharp LS032B7DD02, 3.16", 336 × 536; datasheet figures to
  be checked) and `tests/ui/panel_ls032.txt`. The firmware keeps a 240 × 400 maximum.
- Found on the way: full-app-area save-behind always failed (asked for 241 rows), which
  hid modals drawing onto the screen before saving it (date/time picker, Wi-Fi password,
  IR New Remote); fixed.
- Step 3 (fonts and touch sizes by millimetres) is still to do: it needs bigger original
  fonts.

## 2026-11-24 — Desktop two-way sync (Phase 11)

Almanac Desktop syncs a copy of the data on the PC with the card (`desktop/src/sync.cpp`,
rules in `desktop/README.md`):
- Matched by the stable record IDs (2026-11-24 entry above); compared with a base kept
  after each sync: for every record, a checksum of the card's copy and of the PC's copy.
  Two checksums, not one, so the two sides writing the same record slightly differently
  (line endings, field order) never looks like a change.
- Conflicts keep both versions (the roadmap's rule): the card's keeps the ID; the PC's
  gets a new ID (memos a new file name, `NNNN-pc.md`) on both sides.
- The first sync is a merge (no deletions); a card holding under half of the records the
  last sync left there prompts Merge / Sync. This replaces a card ID file, which would
  have been a new file on the card (a file-format change).
- The base lives in the app's data folder (`sync/<hash of the PC folder>.tsv`), not on
  the card or in the PC copy's `PDA/` folder.
- Whole records move through the device's own code: export (stored bytes when unchanged)
  on one side, import (beaming's append) or `todo_db_parse` on the other, so unknown
  properties survive and both files stay ones the device reads. A file the device would
  open read-only is skipped on both sides with an error.

## 2026-11-24 — Almanac Desktop moved to its own repository

The user asked to keep the device OS and the desktop app in separate repositories.
`desktop/` moved, with its history, to `../Almanac-Desktop` (`git filter-repo
--subdirectory-filter desktop`). It includes this repo as a git submodule (`os/`), pinned
to a commit, because it builds the device's own file-format code (`firmware/shared.cmake`):
the desktop always builds against a known OS version, and moving it forward is a
deliberate step that must pass the desktop's tests. Paths such as `desktop/src/sync.cpp`
in the entries above now live at the top of that repo (`src/sync.cpp`). Both repos have
no remote yet; the submodule's URL changes to the GitHub one when they get remotes.

## 2026-11-24 — Where apps live: built-in apps here, card apps in their own repo later

The user agreed:
- **Built-in apps stay in this repository** (`firmware/apps/`). They are compiled into
  the firmware and use the OS's internal UI and storage code (`ui/`, `os/`), not
  `pda.h`; toolkit changes such as the anchors work touch every app at once; the
  simulator's screenshot tests need both; Almanac Desktop builds their `*_db.c`.
- **A separate repository for card apps**, created with the app store work (planned item
  3 in CLAUDE.md): apps installed from the card that use only `pda.h` (today Tiles and
  Units in `sdk/examples/`; later any app moved out of the firmware). They then build and
  release on their own, against the frozen app API. Until then they stay in
  `sdk/examples/`.

## 2026-11-24 — No limit on installed apps

The user does not want a set number of installed apps (apps are on the card). The
package list (`os/pkg.c`, ~290 bytes per app with its 32x32 icon) moved from a 24-entry
static SRAM table to a 1 MB PSRAM area (`hal_pkg_area()`), room for about 3,500 apps,
far more than a launcher can show; a card holding more lists the first ones found and
logs the rest. The launcher no longer copies the list (its 64-entry array is gone) and
Delete App builds its list on the app heap. Sorting uses `qsort`. Static SRAM fell by
about 10.4 KB (`__end__` 0x20048ca8 -> 0x20046310); PSRAM in use is now about 5 of 8 MB.
Tested with 101 apps (`tests/unit/test_lua.c`) and 80 in the simulator's launcher.

## 2026-11-24 — Launcher categories and sorting

The user asked for categories (like folders) and sorting in the launcher, with all apps
A to Z as the default. Built (`apps/launcher/launcher.c`, `launcher_cat.c`,
`launcher_db.c`; `tests/ui/launcher_cat.txt`, `tests/unit/test_launcher_db.c`):
- **The category popup** at the top right of the title bar: All, the user's categories,
  Unfiled, Edit Categories... (as Palm's launcher). **App > Category...** puts apps in
  categories (one each); **Edit Categories** adds, renames and deletes them (a deleted
  category's apps become Unfiled; up to 100 categories of 20 characters).
- **Options > Sort Apps...**: name A-Z (default) or Z-A, newest or oldest first, largest
  or smallest first, or by category (every app, under a heading per category in the
  user's order, Unfiled last, A-Z in each). The default order changed from "built-in apps
  in a fixed order, then installed apps" to A-Z.
- **File format (approved by the user):** `PDA/launcher.json` on the card, beside the
  apps (in desktop backups; Almanac Desktop can edit it). Layout in `launcher_db.h`:
  category names, and per app its category and when the device first listed it. A file
  that cannot be parsed makes categories read-only and is never overwritten; with no
  card, built-in apps show Unfiled.
- **Built-in apps count as oldest and smallest** (user's choice): they have no install
  date or file size. "Newest" is when the device first listed an installed app; size is
  the package folder's files, added up by `pkg_scan()` (`pkg_t.bytes`).
- The category shown and the order are system settings (`launch.cat`, `launch.sort`).
- 29 launcher reference images changed for the A-Z order and the popup; six test scripts
  that opened apps by tapping launcher positions now use `app NAME`.

## 2026-11-24 — PDA Link: memos carry their private mark

`get` of a memo used to leave out the `<!-- private -->` line and `put` kept the
memo's old private setting, so a private memo synced to Almanac Desktop over Bluetooth
arrived as an ordinary one. Memos now travel as in the file (docs/link.md says items are
in the card's formats): `get` starts a private memo with the mark line, and `put` makes
the memo private exactly when the text starts with it. Clients that pass memos through
unchanged (the Web Bluetooth page) keep private memos private.

## 2026-11-24 — Address keeps an index, not the whole file (planned item 2)

Address used to load every card's fields into the app heap (about 8,500 cards in 2 MB),
and read the whole file each time it opened. Now (user's choice: "Card + memory"):
- **In memory, only an index:** per card its place in the file, flags, and the strings
  the list and name order need (last, first, company, the phone shown in the list), about
  65 bytes a card, so about 30,000 cards fit. Other fields are read from the file when
  asked for, with the last four cards cached. A changed card is held in full until saved.
- **The index is saved on the card** in `PDA/.index/contacts.idx` (`os/dbindex.h`), a
  disposable cache (approved by the user): opening Address reads it instead of the whole
  file (20,000 cards: 57 ms against 200 ms on the PC; much more on the device's SD).
  It is used only while `contacts.vcf` still has the size, change time and CRC-32 of its
  first and last 4 KB that the index recorded; otherwise the file is read again and the
  index rewritten. A card the device appends (beam, phone sync) is recorded at the end
  of the index (the file's new stamp), so only that card is read on the next open;
  appends by anything else are never guessed at, the file is read again. A damaged or
  foreign index (CRC, layout tag) is ignored.
  Known gap: an edit in the middle of a file larger than 8 KB that keeps the size and
  is made within the same second (2 s on FAT) as the index was written is not noticed.
- **Saving** still writes a new file, copying unchanged cards byte for byte; the index
  is updated from where each card was written instead of reading the file again.
- Cards without a UID get an ID made from a random seed kept in the index and the card's
  place in the file (`recid_from_seed`), so the ID costs no memory and stays the same
  until the card is saved with it (as before: written on the next save).
- The file stays open between card reads (`addr_db_close()` closes it), so reading cards
  in file order is one pass; Find now searches in file order and lists hits in name order.
- New HAL field `hal_fs_entry_t.mtime` (seconds, any epoch; 0 if unknown, as on
  LittleFS) and `vt_seek()`.

## 2026-11-24 — Date Book keeps an index too (planned item 2)

Like Address (above), with what a calendar needs:
- **In memory:** every event's dates, times, repeat rule, flags and summary (the day,
  week and month views and the alarms need them all), plus a hash of its UID. Not in
  memory: the UID, note, RRULE text and the lines kept for saving; they are read from
  the file when asked for (four events cached). About 20,000 events fit (9,300 before).
- **Saved in `PDA/.index/datebook.idx`** with the same stamp rules. A received event is
  inserted before `END:VCALENDAR`, so after a beam the file is read again once.
- **Saving** updates the index from where each event and calendar line was written,
  instead of reading the file again; tests check after every save that memory matches
  a fresh read of the file and that saving again writes the same bytes.
- **Days are found by date:** single-date events are kept sorted by date, so a day view
  looks only at events within two days of it (zones) plus repeating and multi-day ones
  (two years of days over 18,000 events: 11 s before, 66 ms now, on the PC). Results
  keep their old order. After changing an event's dates through `dbk_db_get()`, call
  `dbk_db_set_text()` or save before listing days (the apps and the desktop do).
- **No limit on moved dates:** only the first 64 RECURRENCE-ID dates in a calendar used to
  be hidden from their series (later ones showed twice). Now all are; while loading,
  the series is found by its UID's hash, as the alarm scan already did.
- `dbk_db_find_uid()` (beam: open the received event) and `dbk_db_close()` are new;
  `dbk_event_t` lost `x_i`/`x_n` and gained `list`, `uid_hash` (and a 32-bit `ex_i`).

## 2026-11-24 — Index copies kept in PSRAM between app switches ("Card + memory")

The second half of the user's choice for planned item 2. `os/dbindex.c` keeps a copy of
each index in a new 2 MB PSRAM area (`hal_index_cache()`), filled when an index is saved
or read from the card. Reopening Date Book or Address then reads no index from the card
(on the device about a second for a 1.2 MB index over SPI; a PSRAM copy is far quicker).
- Same rules as the file: used only while the source has the stamp it was made for and
  the index file still exists (deleting `PDA/.index/` still resets everything). The
  device's own appends update the copy as they do the file.
- Checked: the area and each copy have a header CRC, and the parts' CRC is checked as
  they are read, so garbage after a power loss or a damaged copy falls back to the card.
- When the area is full the oldest copy goes. Two copies of about 1 MB each fit, so the
  largest calendars and address books (20,000 records each) may not both stay.
- PSRAM in use: about 7.1 of 8 MB (app heap 2, Lua 2, index copies 2, apps list 1, small
  buffers).
- `crc32_update()` now uses a 1 KB table in flash instead of 8 steps per byte (about
  6× faster), since every index load checks a CRC over the whole index.

## 2026-11-24 — Apps carry their own launcher categories

The user asked for apps to have a built-in list of categories, so the launcher files
them with no setup and app-store apps slot in. Agreed over two rounds of choices:
- **An ordered list, first one wins.** Each app lists up to 4 categories, best first.
  The launcher puts it under the first one the user has; if they have none of them, it
  makes the first one the user has not deleted, at the end of their list. No list:
  Unfiled.
- **Standard names plus the app's own.** `pda.h` revision 2 (no version change) adds
  `PDA_CAT_ORGANIZER` ... `PDA_CAT_SYSTEM`: Organizer, Utilities, Communication, Reading,
  Creative, Games, System. An app may add its own name (up to 20 characters).
- **Built-in apps:** `os_app_t.categories` ('\n'-separated): Organizer (Date Book,
  Address, To Do, Memo Pad, Expenses), Utilities (Calculator, Clock, World Clock, IR
  Remote), Communication (Mesh, Phone, Phone Sync), Reading (Reader), Creative (Sketch
  Pad), System (Settings, Security, Wi-Fi, Bluetooth, USB Sync). Tiles says Games and
  Units Utilities in their manifests.
- **Card apps (file format, approved):** `manifest.json` gains `"categories": [...]`;
  bad, repeated or extra names are left out. Native apps will use the same key; a
  `pda_app_t` field waits for the API v2 that Phase 10 needs anyway (user's choice).
- **The user's choice wins (file format, approved).** App ▸ Category stores a choice in
  `launcher.json` (`"category": ""` now means the user chose Unfiled; an unknown name
  counts as no choice). Its picker starts with **App's own**, which forgets the choice.
  Apps' own placements are not saved; they are worked out each time the launcher lists
  apps, so a changed manifest takes effect.
- **Deleted stays deleted (file format, approved).** `launcher.json` gains
  `"deleted": [...]`: categories the user deleted or renamed away, which apps must not
  bring back (oldest dropped past 100). Adding the name again by hand takes it off.
  Deleting a category sends its apps to their next own category, or Unfiled (the delete
  alert says so). Renaming one keeps the apps placed in it there, as the user's choice.
- On existing devices, apps never placed by hand move into their own categories the
  first time the launcher opens.
- The installed-app list holds about 2,900 apps instead of 3,500 (84 more bytes each).
- Firmware text +4.6 KB; SRAM +8 bytes. `tests/ui/launcher_cat.txt` was rewritten for a
  fresh device's categories; 16 references changed (lcat_assign, bycat, bycat_down,
  delete, edit, games, play, popup) and 6 are new (lcat_own, pick, play_popup).

## 2026-11-24 — Internal NFC and wireless charging (Phase 12)

The user plans internal NFC and wireless charging (not expansion modules), an NFC app
that reads, writes, saves and acts as tags, and NFC as a way to beam. Chosen with the
user:
- **NFC chip: ST ST25R3916B** (strongest reader and range; NFC-A/NFC-F tag emulation;
  low-level modes for custom protocols such as MIFARE Classic). The PN7160 was the
  alternative (simpler NCI driver, weaker range, no custom-protocol emulation).
- **Our own driver** from the datasheet, not ST's RFAL (proprietary ST license; see
  `docs/licensing.md`). Untested on hardware until the parts arrive.
- **Wake on NFC tap:** the chip's wake-up mode (periodic low-power card detection) can
  wake the MCU through its IRQ pin. A Settings option, **off by default**. Forum reports
  give a few µA for the chip and tens of µA for a tuned board (to be measured, §3.7).
- **The app copies everything the chip can:** NDEF data (read, write, save, emulate),
  raw memory of NTAG/Ultralight tags, MIFARE Classic with default or user-entered keys
  (no key cracking), and type/ID only for secure cards (bank cards, DESFire), which
  cannot be copied by any device. Whether emulation can present the original card's ID
  is to be confirmed in the datasheet; readers that check it may refuse a copy.
- **Saved tags (file format, approved):** in the card's `PDA/nfc/`, `<name>.bin` with the
  tag's memory image, and `<name>.json` with its type, ID, protocol bytes, known keys and
  a readable summary.
- **Beam over NFC: both ways.** Small records go straight over NFC (one device acts as
  a tag holding the record, the other reads it); bigger ones use NFC to swap Bluetooth
  details and then beam over Bluetooth as today.
- **Wireless charging:** a Qi receiver with a 5 V output feeds the BQ25185 input, ORed
  with USB, so there is one charger and run-from-the-pad works; a status pin tells the
  firmware. The firmware side is small (a wake source and a status shown with battery).
- **Design:** acting as a tag needs answers within a millisecond or two, so the
  emulation is a plain responder (no allocation) that the driver calls directly, not
  the UI event loop. The simulator's fake tags are that same responder, so the code
  that emulates tags is the code the reader is tested against.
- Pins are not assigned yet (the pin map needs the user's OK at schematic time).

## 2026-11-25 — NFC chip pins: its own SPI bus (Phase 12)

The ST25R3916B gets **spi1 to itself** (chosen with the user): GP10 SCK, GP11 MOSI, GP12
MISO, GP13 CS (a GPIO, active low), GP7 IRQ (active high; a Pstate wake pin once Phase 2
has them) and GP8 power enable for the chip's load switch. All PROVISIONAL in `pins.h`
until the Rev 0 schematic. GP9 and the ADC pins GP26–28 stay free.
- **Why not share the SD card's spi0:** the SD card runs SPI mode 0 and the chip mode 1, so
  every transfer would switch modes; worse, NFC traffic while the card is powered off would
  drive its MOSI/SCK and back-power it (§3 rule 5) unless the board adds a bus switch.
- **Power:** the chip is fully off (load switch) unless a read, a listen session or "Wake on
  NFC tap" needs it. Off, the SPI pins are high-impedance; MISO and IRQ keep pull-downs (a
  pull to ground cannot power the chip), so a bare board reads no chip rather than noise.
  The load switch's enable needs a pull-down on the board.
- `board/nfc_pico.c` implements `hal_nfc_*` on the driver: polls A, B, FeliCa and ISO 15693
  in that order, transceive with the CRC taken off, listen mode in its own task above the
  UI's priority, and `nfc_pico_sleep_prepare` / `nfc_pico_after_wake` for the power
  manager to call once turning off works (Phase 2). Untested on hardware.

## 2026-11-25 — Rev 0 pins for the Phase 1 devices

Chosen with the user, all PROVISIONAL in `pins.h`:
- **Display (LS044Q7DH01) on its own PIO-driven bus on header pins:** GP9 DISP, GP26 SCLK,
  GP27 SI, GP28 SCS (active high). Its own bus means no SPI mode switching and nothing
  driving a switched-off SD card or NFC chip (§3 rule 5). EXTCOMIN comes from the RTC's
  1 Hz CLKOUT, so it needs no GPIO and keeps toggling while the MCU sleeps.
- **The rest on the Pico Plus 2 W's inner pads:** GP30 5 V boost enable, GP31 front-light
  PWM, GP37 buzzer PWM, GP38 touch PENIRQ, GP39 keypad INT, GP44 RTC INT, GP40 battery ADC,
  GP41 wheel ADC, GP42 sense enable (divider and wheel together), GP46 vibration motor.
  Charger STAT1/STAT2 and Qi status go on spare TCA8418 inputs.
- **To confirm:** which GPIOs the inner pads carry comes from Pimoroni's board file
  (`pins.csv`: GP0–22, GP25–47) and the NuttX board page; Pimoroni's own pinout could not
  be fetched. Check against the board before soldering. GP43, GP45 and GP47 are used on the
  module (VSYS monitor, BOOT, PSRAM CS).
- **Correction:** on the RP2350B the ADC inputs are GP40–47; GP26–28 are plain GPIOs here
  (one external page labels them ADC0–2, which holds for the RP2350A only).
- **Open for Phase 2:** the RP2350's power manager has a limited number of GPIO wake
  inputs (to check in its datasheet); touch, keypad, RTC, NFC and the expansion INT/DET are
  more than that, so some will be wired-ORed into one wake line (as Rev 1 plans for its
  buttons). USB presence: the module's own VBUS sense is unclear (the sources disagree), so
  read it from the charger's status on our board.

## 2026-11-25 — Chip drivers in their own public repositories

The user asked for the drivers to live in separate repos on GitHub "so that others can
download and use them as well". Each portable driver is its own MIT-licensed public repo,
vendored here as a submodule in `third_party/` (built by `firmware/CMakeLists.txt`, its
test copied to `tests/unit/` and built by the simulator's CMake, fetched by
`tools/bootstrap.sh`):
- https://github.com/BatteryJuice4/st25r3916b-driver (NFC, since earlier today)
- https://github.com/BatteryJuice4/sharp-memory-lcd-driver (display). Made generic on the
  way out: pixels come from a callback (Almanac passes its 4-bit palette framebuffer in
  `board/lcd_pico.c`), plus 180° rotation and the serial VCOM flag for EXTMODE = L.
- https://github.com/BatteryJuice4/rv3032-driver (RTC)
- https://github.com/BatteryJuice4/tsc2007-driver (touch; with a 3-point calibration
  that suits any resistive panel)
- https://github.com/BatteryJuice4/tca8418-driver (keypad and GPIO expander)
The libraries take their bus as callbacks and contain no pins, RTOS or HAL; that glue is
in `firmware/board/*_pico.c`. A change to a driver is made upstream first. Datasheets are
not in any repo (copyright); local copies are in `~/Documents/Almanac/datasheets/`.

## 2026-11-25 — RV-3032-C7 set-up (Phase 1)

From the Application Manual Rev. 1.3; `board/rtc_pico.c`:
- **CLKOUT is the display's EXTCOMIN, 1 Hz, off at power-on.** As delivered the chip runs
  32.768 kHz on CLKOUT from power-on (§4.4), far above the panel's 20 Hz limit and into an
  unpowered panel. The first boot stores NCLKE = 1 and FD = 1 Hz in the chip's EEPROM
  (single-byte writes, only if different: "update all" would also rewrite the factory
  temperature reference and the password bytes). `lcd_pico.c` switches it with the RAM
  mirror's NCLKE, so the daily EEPROM refresh is turned off (EERD = 1), or it would stop
  CLKOUT at midnight. See CLAUDE.md §8 item 6 for the first-boot window.
- **Backup:** Direct Switching Mode; the supercap chosen below is charged from VDD.
- **Reading the time:** at boot, after setting it, then once a minute; between readings
  the microsecond timer counts, so `hal_rtc_get` costs no I2C. The hundredths register
  makes each reading good to ~10 ms. PORF/VLF ("time lost") are logged and cleared when
  the time is next set.
- **Alarm:** only minute, hour and day of month. `hal_rtc_set_alarm` programs the minute
  containing the time, so it fires up to 59 s early (a month early if further away); the
  OS checks the time when it wakes and re-arms. For Phase 2's power-off, sleep the rest
  of the minute on the always-on timer after an early RTC wake.
- **Shared I2C bus:** `board/i2c_pico.c` owns the main bus with a mutex (RTC now; touch,
  keypad and the expansion ID EEPROM, which moved onto it, share it).

## 2026-11-25 — Touch screen: TSC2007 and the Digitizer screen (Phase 1)

From TI's datasheet SBAS405A; driver `third_party/tsc2007-driver`, board glue
`board/touch_pico.c`:
- **Sampling:** a task sleeps on PENIRQ (GP38, falling edge) and reads X, Y, Z1, Z2 every
  10 ms only while the pen is down, then sleeps again; every reading ends with a PD = 00
  command so PENIRQ works and the chip powers down. The interrupt is off while reading
  (PENIRQ glitches then). The first reading of a press is dropped (settling).
- **Press or brush:** the touch resistance from the datasheet's Equation 1 must be below
  3 kΩ; the X-plate resistance (400 Ω) is a placeholder. Both are PROVISIONAL until the
  panel is chosen and tried.
- **Calibration:** three targets, at 10 %/10 %, 90 %/50 % and 50 %/90 % of the whole panel
  (silkscreen included, so the silkscreen buttons are accurate too). The integer 2 × 3
  matrix handles a panel mounted rotated or mirrored. Stored in settings as `touch.cal`,
  the six raw readings (the targets follow from the panel size); `os/touchcal.c` hands
  them to the HAL at start-up. Readings whose triangle is under a third of the expected
  area are rejected (two taps on one target).
- **Digitizer screen** (`apps/digitizer`, hidden): full screen with raw pen readings, so it
  works however wrong the old calibration is; opened from Settings ▸ Options ▸ Digitizer,
  and by itself at start-up on a device that has a touch controller but no calibration
  (Palm devices did the same on first start). Home leaves it unchanged, except on that
  first start. New HAL calls: `hal_touch_needs_cal`, `hal_touch_raw`, `hal_touch_set_cal`.
  The simulator's raw readings have Y flipped, so the test proves the mirror case.

## 2026-11-25 — RTC backup: Seiko CPH3225A supercap (MS621R as the replacement)

The user chose the **Seiko CPH3225A** (11 mF, 3.3 V, 3.2 × 2.5 × 0.9 mm, reflowable, ESR
about 160 Ω, rated −20 to +60 °C) on the RV-3032-C7's VBACKUP.
- **Why it is enough:** the main Li-ion keeps the RTC running for months as long as the
  firmware turns off with charge to spare, so the backup only bridges a battery swap or
  a flat battery; the time is set again over Wi-Fi, the phone link or USB anyway.
  11 mF × (3.05 − 1.3 V) / 260 nA (IBACKUP max, DSM) ≈ 20 h; ≈ 32 h at the typical
  165 nA. The supercap's own leakage is not in the figures found and shortens this.
- **Charging** (`board/rtc_pico.c`): Direct Switching Mode, trickle charger from VDD
  through the chip's Schottky (TCM = 01) and 7 kΩ (TCR = 10): about 3.05 V from 3.3 V,
  under the part's 3.3 V rating, about 0.45 mA at first, full in a few minutes (7 kΩ ×
  11 mF ≈ 77 s per time constant). The charge-pump modes (Level Switching Mode, up to
  4.5 V) must never be used with it. To check on the board: VBACKUP settles near 3.0 V
  and the backup carries the time over a battery swap; Seiko's recommended charging
  current for the CPH3225A.
- **Replacement, noted for later:** the **Seiko MS621R** rechargeable lithium cell (the
  reflowable version of the MS621FE; a few mAh, so a year or more of backup) if the
  supercap gives trouble, or for a later, upgraded or more rugged device. Its charging
  window, 2.8–3.3 V, takes the same ~3.05 V setting; confirm Seiko's charging resistor
  and current before switching.
- **Cost:** both Seiko parts are probably over the ~$1/unit flag (prices not checked);
  a 100 µF MLCC (JLCPCB basic) would be cheaper but holds the time only for minutes.
- **Schematic notes:** 100 nF on VBACKUP; EVI to VSS through 10 kΩ (must not float); a
  pull-up on INT; a series resistor on CLKOUT → EXTCOMIN, since a fresh RV-3032 outputs
  32.768 kHz from power-on until the firmware's first boot stores "off at power-on".

## 2026-11-26 — Rev 0 buttons: a 4 x 4 matrix on the TCA8418

The user may not fit all nine buttons, and wanted room for as many as could ever be
needed, on this device and later revisions. Agreed:
- **Hardware:** a 4 x 4 matrix on ROW0-3 x COL0-3 (8 of the chip's 18 pins), with a
  diode footprint at every position so any combination of buttons works (without diodes,
  three held buttons can make a fourth appear). Positions are fitted as needed; empty ones
  cost nothing (the chip idles at ~3 uA either way). ROW4-7 and COL4 stay spare; adding
  COL4 makes it 4 x 5 with no new chip.
- **Firmware:** `pins.h` `KEYPAD_MAP` lists the fitted buttons as (row, column, key
  code); unlisted positions are ignored, so a board with fewer buttons just has a shorter
  list. Default: today's nine (Power, the four app buttons, Up/Down/Left/Right) on rows
  0-2 x columns 0-2. Rev 1's buttons are on GPIO instead, with its own table; apps see
  the same key events. A new kind of button needs a new OS key code, and a `pda.h`
  addition (ask first) if apps should get it.
- **Driver notes** (SCPS215G): matrix keys are debounced by the chip's scan (25-40 ms);
  a GPI only gets 50 us, so buttons belong in the matrix. Status inputs have debounce off
  so their levels read correctly at any time. Three section tables in the datasheet print
  wrong register addresses; the register map (Table 9) is used. How GPIO_INT_STAT clears
  is not stated; check on a chip.


## 2026-11-26 — Battery level and charger status (Phase 1)

From TI's BQ25185 datasheet (SLUSF65B, Table 6-2) and the TCA8418's (SCPS215G 8.3.1.2).
- **USB sense line (user, 2026-11-26):** the charger's STAT1/STAT2 read HIGH/HIGH both
  on battery alone and when full on outside power, and the board's only VBUS signal is on
  the radio chip (off almost always). So USB VBUS goes, through a divider, to a spare
  TCA8418 input: **ROW7** (`pins.h` `TCA_VBUS_DET`), leaving ROW4-6 and COL4 for more
  buttons. It also gives the "wake on USB" of §3 rule 3 through the keypad INT. Schematic
  note: size the divider for the TCA8418's inputs (high above 0.7 × VCC, at most 3.6 V)
  over the USB range, e.g. 100 kΩ over 150 kΩ (3.0 V at 5 V, ~20 µA only while plugged in).
- **Edges:** the TCA8418's plain GPI interrupt fires on one edge only (8.6.2.14), so the
  status lines (STAT1/2, Qi, VBUS) are put in its event queue, which reports both edges
  (8.3.1.2); the keypad task hands them to the power task (`board/power_pico.c`).
- **Decoding** (`drivers/bq25185.h`): HIGH/HIGH + outside power = full, HIGH/LOW =
  charging, LOW/x = a fault (new `HAL_PWR_FAULT`: too hot or cold, input too high, safety
  timer; Settings says "Not charging: charger fault."). With no battery STAT2 toggles
  (6.3.10): the board then stops listening to it and reports the input alone.
- **Battery %** (`os/battery.c`): the gated 1 MΩ/1 MΩ divider is read about once a minute
  while awake and 3 s after plugging in or out (`hal_battery_mv`), and a voltage table for
  a LiCoO2 cell turns it into 0–100 % (0 % at 3.4 V, above the charger's 3.0 V cut-off);
  100 mV is taken off while charging, which stops at 99 % until the charger says done.
  The table and the 100 mV are **provisional**: check them with a discharge of the real
  BL-5C. `pda_battery_percent()` now returns it; Settings shows it on the power line.
- **Schematic notes:** the sense switch must be on the battery (high) side, or the ADC pin
  sits at battery voltage when off, above 3.3 V; 100 nF on the ADC pin (the 500 kΩ source
  can't feed the ADC's sampling by itself; settles in 250 ms); the ADC's reference is the
  3V3 rail, ±1 % ≈ ±40 mV.
- No public repo for this: the BQ25185 has no bus, and its "driver" is a four-row table.

## 2026-11-26 — Brightness wheel and front light (Phase 1)

- **Who does what:** the board reads the wheel (every 250 ms while awake, through the
  same gated sense supply as the battery divider), filters it and posts `EVT_WHEEL`; the
  OS (`os/light.c`) sets the front light and saves the level as `light.level`, so the
  light comes back at once after turning off and on, before the first reading. The light
  is off while the device is off. New HAL: `hal_wheel_level()`, `hal_light_set()`.
- **Filter** (`drivers/wheel.h`): 3 % dead band at each end so the stops give 0 and 100,
  1.2 % hysteresis so a wheel between two levels does not flicker.
- **Light:** PWM at 25 kHz (inaudible), duty = level² so the steps look even; 0 drives
  the pin low. Polarity and frequency are provisional until the front-light driver is
  chosen (§8 "Display lighting").
- **Schematic note:** the wheel's top must be fed from 3V3 through the sense switch
  (the ADC's reference), not from the battery, so the reading is a fraction of the
  supply; up to 10 nF on the wiper is fine (2 ms settle).
- No contrast control: the Sharp LS044Q7DH01 has none.

## 2026-11-26 — Front light: our own, starting with 4 corner LEDs

The LS044Q7DH01 is reflective; it needs a front light to be read in the dark.
- **Not Azumo's film.** Azumo (FLEx) makes a film for this exact panel (12561-06_A1):
  0.05 mm, one LED, 60 mA typ / 75 mA max at 2.95 V, 29 nits typ, LED tail on a Molex
  505110-0492 (Azumo spec 15743-01_A1, Apr 2024, preliminary). But DigiKey lists it at
  about $200–300 each with 32–42 week lead times: several times the device's budget.
- **Chosen (user): option A, our own.** In order:
  1. **Rev 0 starts with 4 white LEDs at the corners of the screen**, in the bezel,
     shining across the panel at a low angle. Simplest and cheapest; expect brighter
     corners and some glare, to be judged on the real panel.
  2. If that is not even enough: a thin (0.5–1 mm) acrylic light guide with an etched or
     printed dot pattern, lit from one edge by side-emitting LEDs (the e-reader method);
     prototypes laser-cut, a few patterns compared by eye.
- **Also look for the panel sold with a front light fitted** (easier, if it works out):
  one seller (Youritech) lists "LS044Q7DH01 with Front Light" at about $68 (search result
  snapshot, 2026-11-26; the page could not be read: rate-limited). Ask for its front-light
  specs (LED count, voltage, current, connector) and price at 10 before the schematic; if
  usable, give the board a connector for its LED tail.
- **Driver (at the schematic):** all LEDs dimmed together by the existing PWM on GP31
  (firmware unchanged: `board/light_pico.c`, duty = level²); each LED's current set on its
  own so one LED's forward voltage cannot hog the current; powered from the charger's
  system output, not the 3.3 V rail (a white LED needs ~2.9–3.2 V, too little margin to
  hold its current); off, drawing nothing, while the light is off (§3 rule 4). If simple
  resistors are used, the firmware can scale the duty by battery voltage
  (`hal_battery_mv`) so the brightness does not fade as the battery runs down. The driver
  part's PWM limits may change the firmware's 25 kHz.

## 2026-11-26 — Display details and its 5 V boost: TI TPS61099

From Sharp's LCP2111038A and TI's SLVSD88M. Closes open decision 1 (display details).
- **Panel:** 4.8–5.5 V on VDD and VDDA (one rail; VDD up first or together); 250 µW still,
  650 µW updating at 1 Hz (≈ 50 / 130 µA at 5 V, reference values); 3.3 V logic is fine;
  10-pin 0.5 mm FPC (SMK CFP-4610-0150F / Molex 51441-1093H); 1 µF on VDD and VDDA.
- **Boost (user, 2026-11-26): TI TPS61099**, fed from the charger's system output,
  enabled by GP30 (`PIN_LCD_BOOST_EN`): ≈ 1 µA quiescent, efficient at tens of µA, output
  disconnected when off. **Rev 0: adjustable TPS61099DRVR** (2 × 2 mm WSON, easy to build
  and rework) with a high-value feedback divider (~1–4 µA); **Rev 1: fixed 5.0 V
  TPS610997** (WCSP only, assembled by the factory; no divider). Sharp's own suggestions
  (S-8821, LM2750 charge pumps) were not chosen: built for a 3 V coin cell, and not as
  frugal at this load.
- **Budget:** about 90–100 µA from the battery while the screen shows: a third of the
  0.3 mA sleep target. "Off" blanks the screen anyway, so Phase 2 turns the boost off
  then (noted in CLAUDE.md Phase 2).
- **To check:** price and JLCPCB stock (it may be an "extended" part); the efficiency at
  ~50 µA from Figure 6-2 at the schematic.

## 2026-11-26 — Beaming over infrared (IrDA SIR), front-light driver, NFC/Qi placement

Approved by the user ("add IrDA beaming if that doesn't use a lot more SRAM"). Closes open
decision 2 (IR); front-light circuit and the NFC/Qi placement settle most of decisions 1
and 4.
- **IrDA: Vishay TFDU4101** (datasheet Rev. 2.5, 2024-04): complete SIR transceiver,
  9.6–115.2 kbit/s, ~1 m, 2.4–5.5 V, under 1 µA shut down. Pins (user): **GP32 TXD, GP33
  RXD, GP34 SD** (inner pads, to confirm on the printed pinout). SD high = shut down and the
  datasheet gives SD **no internal pull-up** (the 500 kΩ pull-up is on RXD, in shutdown),
  so the board needs **~100 kΩ from SD to 3V3**. Datasheet layout: R/C low-pass on VCC1,
  4.7 µF near the LED supply if the wiring is long, ≥ 12 pF on RXD. RXD echoes our own
  transmission: the driver ignores it while sending. In the top edge, next to the
  remote-control LED and receiver (those stay for TVs: SIR's 1.6 µs pulses are not a
  38 kHz carrier).
- **Encoding on PIO** (the RP2350's UARTs have no IrDA mode): `board/irda.pio`, a 16×
  encoder and a 32× decoder that samples each bit's window 7 times. **Our own protocol**
  (docs/beam.md "Infrared"), not IrLAP/IrOBEX: talking to old Palms and phones would need
  that stack, an estimated 6–10 KB; later if ever wanted.
- **SRAM: 2,640 bytes** measured (`__end__` 0x200472a0 → 0x20047cf0): two 1 KB rings and
  the link's state. The 8 KB beam buffer is in PSRAM (`hal_irda_buffer`). Frames are built
  on the UI task's stack (~1.2 KB of its 56 KB).
- **Front-light driver: TI TPS61160** boost LED driver (SLVS791) running the 4 corner LEDs
  as **one series string** (equal current in each). From VSYS (2.7–18 V in); current =
  0.2 V / RSET (≈ 20 Ω for 10 mA to start, tuned on the panel); PWM dimming on CTRL at
  5–100 kHz, so GP31's 25 kHz stands; under 1 µA with CTRL low, and the string (~11–12 V)
  cannot conduct from the battery, so no load switch. To check at the schematic: price,
  stock, and the CTRL start-up timing that selects PWM mode rather than its one-wire mode.
  A front-lit panel with a single LED (e.g. Youritech's, if chosen) would need a
  different driver: a boost cannot drive one LED below the battery's voltage.
- **NFC antenna and Qi coil:** separate parts on the back. The Qi coil centred over the
  battery with a ferrite sheet; the NFC loop on a small flex at the top end of the back
  with its own ferrite, not overlapping the coil (≥ ~10 mm apart to start, tuned on
  hardware). Firmware: NFC listening and Wake on NFC tap off while on a charging pad
  (`HAL_PWR_WIRELESS`), since the charger's field can trip NFC's detection: done in
  `os/nfcbeam.c` and `os/os.c`, tested in `tests/ui/power.txt`. To check at the schematic: the voltage the pad induces in the NFC
  antenna against the ST25R3916B's limits, protection in the matching network, and that
  the NFC loop stays out of the charger's foreign-object detection. A combined NFC + Qi
  module (NFC ring around the coil) is an option for Rev 1 once measured.

## 2026-11-26 — Parts list and cost estimate rebuilt

The parts list CLAUDE.md pointed to (`docs/Pico_PDA_Parts_List.xlsx`) was never in the
repository, so it was rebuilt as `docs/Almanac_Parts_List.xlsx` from every part decided so
far (Rev 0, a batch of 10, prices from 2026-11-26 distributor snapshots; estimates marked
in yellow, to replace with quotes). **Base device ≈ $146, $46 over the $100 target.** The
display ($64.38 at 10 from DigiKey, $66 with connector and boost) and the Pico Plus 2 W
module (~$20) are 59 %; NFC ($8.4), wireless charging ($5.9) and IrDA ($3.6) together add
$18. The "Savings ideas" sheet lists options with rough savings; none is chosen. Biggest
unknowns: the 4.4" resistive touch panel (no listing in that size: needs a vendor quote)
and JLCPCB's assembly fees (many parts are "extended").

## 2026-11-26 — More controls for apps; developer docs, Almanac Studio, Rust apps

The user asked for more UI elements for app makers, teaching documents, a GB Studio /
IDE-like tool, and Rust apps. Choices (user):
- **Controls added to `pda.h` (revision 3, additions only) and Lua:** the toolkit's
  existing repeat button, scroll bar, table and app-drawn gadget; date and time selector
  triggers that open the OS pickers; slider and progress bar; number stepper, tab row and
  bitmap image. **Built 2026-11-26:** `PDA_CTL_REPEAT` (7) .. `PDA_CTL_BITMAP` (17),
  `PDA_CTL_F_NO_TIME`, and `pda_ctl_set_range` / `set_date` / `get_date` / `table` /
  `set_rows` / `gadget` / `link_scroll` / `set_bitmap` / `set_tab`; values checked in
  `os/pda_abi.c`. Toolkit kinds `UI_SELECTOR`, `UI_SLIDER`, `UI_PROGRESS`, `UI_STEPPER`,
  `UI_TABS`, `UI_BITMAP` (`ui/form.c`) and a one-time mode of the time picker
  (`ui_pick_time_one`). Tables and gadgets call back into the app to draw: Lua callbacks
  run inside the running Lua call when there is one (an error unwinds to it), otherwise
  protected like any app callback. A tab row hides and shows the controls placed on its
  tabs by itself. Example `sdk/examples/controls.pda`, test `tests/ui/newcontrols.txt`.
  Cost: +16 KB flash, +408 bytes SRAM (each control slot is a union by kind).
- **Docs:** a site in `sdk/docs/` built with mdBook (build tool only, not shipped), its
  control screenshots generated by the simulator. CLAUDE.md Phase 13.
- **Almanac Studio:** a Qt 6 desktop app in its own repository embedding the simulator
  as a library. CLAUDE.md Phase 14.
- **Rust:** native ARM first (no_std, `pda-sys` from `pda.h` + a safe `pda` crate,
  position-independent apps loaded into PSRAM); WebAssembly stays a later option.
  CLAUDE.md Phase 10.

## 2026-11-26 — Almanac Studio's first version (Phase 14)

- **Where:** `../Almanac-Studio`, its own repo (no remote yet), the OS as the submodule
  `os/` (pinned; not recursive). Qt 6 Widgets (Core, Gui, Widgets; Test for its tests),
  C++17, the same Qt modules as Almanac Desktop, so `docs/third-party.md` only gained
  the name.
- **Apps run on the device's own code:** Studio links `sim/simlib.h` (`pda_simlib`'s
  sources from `sim/simlib.cmake`) with `firmware/shared.cmake`, on a worker thread;
  syntax checks use the device's Lua (`luaL_loadbufferx`, text only, chunk names
  `<id>/<file>` as on the device, so errors give file and line).
- **Projects are plain `.pda` packages**; nothing Studio-specific is stored in them.
  Run copies the package into the simulated card's `PDA/apps/` (the app's
  `PDA/appdata/` is kept), as a USB copy would. The simulated device lives in Studio's
  own data folder and keeps its data between runs (Device ▸ Erase starts it fresh).
- **Completion** lists the `pda.*` names read from `firmware/lua/lua_pda.c` at configure
  time, so it follows the API without a second list.
- Not yet: form designer (needs a forms format: ask first), icon and manifest editors,
  package and install to a real card, breakpoints, Windows/macOS.

## 2026-11-26 — Studio's form designer saves generated Lua (no new format)

- **User's choice** (of: generated Lua, JSON forms read on the device through a new
  `pda.form()`, Studio-only JSON plus generated Lua): **generated Lua**. Each form is a
  plain Lua module in the package, `forms/<name>.lua`, returning a table of control ids
  (`F.COUNT`) and `F.create(on)`, which makes the controls with the ordinary `pda.*`
  calls; `on` holds the app's functions a table or gadget names (`cell = on.scores`).
  The app uses it with `local form = require("forms.main")` and `form.create(...)` in
  `start()`.
- **No new file format and no API change**: the device runs it like any module; apps
  stay plain Lua; `pda.h` is untouched.
- **The Lua file is the only copy.** Studio marks the files it writes
  (`-- almanac-studio-form 1` near the top) and opens only those in the designer; it
  reads one back by running it with the device's Lua against a recording `pda` table,
  twice with different screen sizes, so a position that follows the screen's right or
  bottom edge (`x = W - 74`) or a size that fills it (`w = W - 8`) is recognised.
  Hand edits in a form file are replaced when the form is saved; app code goes in
  `main.lua`.
- **Anchors** for package apps are expressions on `pda.screen()` (forms designed at
  240 × 240 per CLAUDE.md §4); they matter only to apps with `"screen": "any"`.
- **Preview**: Studio installs a small package `studio-form` on its own simulated device
  (never on a real card) whose `main.lua` makes the form, so the designer shows the form
  as the device itself draws it.

## 2026-11-26 — Native apps (Phase 10): flat binary + function table; pda_malloc (user)

The user chose, when asked:
- **Format: a flat binary plus a function table**, not an ELF loader on the device. A
  native package is a `.pda` folder whose `manifest.json` has `"native": "app.bin"`
  (no `main.lua`). `app.bin` is a small header (magic, format version, API version and
  revision needed, image and zero-fill sizes, entry offset, relocation count), then the
  code and data (linked at address 0), then the relocation list. (Detail settled while
  building it: apps are linked normally with `--emit-relocs`, not as position-independent
  code, because Rust's prebuilt `core` addresses data with Thumb MOVW/MOVT pairs that a
  PIE link refuses. So an entry is a 32-bit address word, or a MOVT instruction whose
  value gets the load address's upper half; apps with MOVT entries carry a flag and are
  loaded at a multiple of 64 KB, which leaves the MOVW halves right as linked. The same
  path serves C.) The OS loads it into the
  app heap in PSRAM, applies the relocations and calls the entry with a **table of
  `pda_*` function pointers**; a generated stub file lets app source call `pda_text()`
  and the rest by name. The table's order is an append-only list
  (`sdk/native/pda_api.list`), so it follows `pda.h`'s compatibility rules. The
  simulator runs the same source built for the PC as a shared library (`app.so` in the
  package), through the same table and stubs.
- **`pda_malloc` / `pda_realloc` / `pda_free`** in `pda.h` revision 4 (additive): from
  the app heap, all released when the app stops. Needed for Rust's `alloc` and ordinary
  C code.
- **rustup** for the Cortex-M33 target (`thumbv8m.main-none-eabihf`), installed in
  `~/.rustup` (Arch's system Rust builds only for the PC).

Native code is not sandboxed: a native app can crash the device (the watchdog resets
it). The launcher says so nowhere yet; the docs do. `pda.h` has no floating-point or
variadic functions, so the RP2350 SDK's soft-float calling convention and Rust's
hard-float one agree on every call.

## 2026-12-01 — Expansion module plan adopted; the Environment Sensor module first (user)

The user approved the plan in `docs/modules.md` ("go with that"): its module list, the
suggested order (environment sensors, then the camera with QR codes, then GPS, then the
keyboard sled) and its recommendations, including for the camera: the Seeed XIAO ESP32S3
Sense design, photos as JPEG in `PDA/photos/`, the `ALMANAC:` QR header, app installs by
link + SHA-256, and a single-file app package. Each of those is still written down in
detail (a `docs/qr.md`, the package format) before it is built.

Built now, in the simulator (untested on hardware):

- **Environment Sensor module**, vendor 0x0001 product **0x0004**, app `air`, flags
  "open its app"; no UART. Chips on the expansion I2C: Sensirion **SHT4x** (0x44),
  Bosch **BME280** (0x76, SDO low), Sensirion **SCD41** (0x62, optional). Our own MIT
  drivers, each its own public repo and submodule (`sht4x-driver`, `bme280-driver`,
  `scd4x-driver`), written from the datasheets (SHT4x v6.4, BME280 DS001 rev 1.24,
  SCD4x v1.7; copies in `~/Documents/Almanac/datasheets/`, not committed).
- **HAL:** `hal_exp_i2c()` (a module's chips on the shared main bus) and `hal_delay_us()`
  (short waits a chip needs); `exp_i2c()` refuses the PDA's own addresses (0x34, 0x48,
  0x50, 0x51).
- **Air** app (`apps/air`; first called Weather Station, renamed the same day, below): readings, the 3-hour pressure trend, CO2 with
  a word (fresh < 800 ppm, fair < 1200, stuffy), a graph of the last day or week.
- **File:** `PDA/air.csv` on the card, `time,temp_c,humidity_pct,pressure_hpa,co2_ppm`,
  local time to the minute, empty fields for what was not measured; one row each 15
  minutes **while the app is open** (`apps/air/air_log.h`).
- **Power:** the SCD41 measures only while the app is open (about 15 mA, peaks to 205 mA)
  and is powered down when it closes. Its sleep current is not in the datasheet: measure
  it with the module (§3 rule 7) before the module ships; if it is too high, gate the
  SCD41 with a load switch on EXP_GPIO.

Not yet: logging while the app is closed or the device is off (needs an OS background
timer and an RTC wake, Phase 2), a module schematic, the "power only while its app runs"
EEPROM flag (with the camera module, which needs it), and the module API for Lua apps.

## 2026-12-01 — The sensor module's app is "Air"; a Weather app with forecasts later (user)

The Environment Sensor's app was renamed from Weather to **Air** (app id `air`, the
module's ID EEPROM names `air`, log `PDA/air.csv`, settings `air.f` / `air.inhg`), so
that **Weather** is free for a later app that shows the current weather and the forecast
from a web service over Wi-Fi. That app is planned, not started; when it starts, decide
the service (its terms, price, attribution and whether it needs a key go in
`docs/licensing.md`, as for any network service), HTTPS on the device (lwIP + mbedTLS,
memory in PSRAM) and the location (a city chosen by the user, or GPS when that module
exists). It may also show the Air module's indoor readings when the module is in.

## 2026-12-05 — Mail app: IMAP/SMTP on the device first, .eml files on the card (user)

Before more expansion-module work, an email app (`docs/mail.md`). The user's choices:
- **The device fetches and sends mail itself** over Wi-Fi (IMAP + SMTP over TLS);
  Almanac Desktop / phone-link sync of the same folders comes **later**, for accounts that
  only allow OAuth (Outlook.com). Palm's way (mail only through HotSync) was the
  alternative: no TLS on the device, any provider, but mail only when syncing.
  TLS on the device is shared with the planned Weather app.
- **One `.eml` file per message** (RFC 5322) in `PDA/mail/<account>/<folder>/`, a small
  `state.json` per server folder (UIDVALIDITY, unseen UIDs, pending changes), and a folder
  index in `PDA/.index/`. mbox was the alternative.
- First version: **read, write, reply, forward**; **plain text** (HTML turned into text,
  attachments listed only); **several accounts** (up to 4); **background checking**
  (every 15 min–4 h while awake; while off once Phase 2's RTC wake exists).
- Accounts and passwords in internal flash (`/flash/mail.json`), never on the card.
- Sign-in by password / app password only (no OAuth on the device). Certificates always
  checked against Mozilla's CA list; no "accept anyway".
- Simulator: POSIX sockets + OpenSSL (simulator only) and an in-process fake IMAP/SMTP
  server for tests. Device: lwIP `altcp_tls` + mbedTLS, buffers in PSRAM. **Changed when
  built (step 6):** lwIP raw TCP with mbedTLS on top instead of `altcp_tls`, which can only
  start TLS when connecting (STARTTLS needs it mid-way); trusted roots found through
  mbedTLS's CA callback from a table in flash; the FreeRTOS heap 100 → 112 KB for the
  net task.
- Preferences (user, 2026-12-05): "Sync automatically over Wi-Fi" (default on; off saves
  battery) and "Tell me about new mail" (default off).

## 2026-12-05 — Terminal app (user)

- Connects to: Local (a command line on the device), Serial, Telnet, SSH (all four, the
  user's choice), built in that order: the shared terminal with Local and Serial first.
- Width switchable in the app (user's choice): 40 / 60 / 80 columns (6, 4 and 3-pixel
  cells); a new original font `term` (3 pixels wide) for 60 and 80. The question said "53
  columns" for the narrow font; a 4-pixel cell gives 60.
- Serial goes through the Maker module (product 0x0009, proposed in `docs/modules.md`;
  its ID names the app `terminal`): the UART only opens for an identified module, and the
  USB-C port is device-only. New app flag `OS_APP_MODULE_OPTIONAL` keeps the Terminal open
  when the module is taken out.
- Local's commands reach only the card (`/sd`), never `/flash` with the passwords.
- SSH library: **libssh2** (user, 2026-12-05; BSD-3-Clause, its mbedTLS back end shares
  the firmware's mbedTLS 3.6 with Mail). Design: `docs/terminal.md`.
- Text and background colours (user, 2026-12-05): any two of the 8 panel colours; on the
  mono panel black on white or white on black.
- Telnet (2026-12-05): saved hosts (name, Telnet/SSH, host, port, SSH user and key name)
  in `/flash/term.json`, not on the card; no passwords saved. A one-time warning that
  Telnet is unencrypted ("Connect anyway?"), remembered in the same file. Terminal type
  `VT100`, window size sent (NAWS).
- SSH (2026-12-05), libssh2 1.11.1 on mbedTLS:
  - Questions (trust a host key, user, password, passphrase) are asked in the terminal,
    like OpenSSH, not in dialogs. Host keys go in `/flash/ssh/known_hosts`
    (`host port SHA256:...`); a changed key gets a warning and has to be trusted again.
  - Keys go in `/flash/ssh/keys/NAME` + `NAME.pub`. New keys are ECDSA P-256 made on the
    device, with the public half also written to the card (`PDA/ssh/NAME.pub`). Imports
    come from the card's `PDA/ssh/`, which the device then offers to clear.
  - No Ed25519 keys and no curve25519: libssh2's mbedTLS back end lacks them.
  - The mbedTLS pool is shared with Mail, so it grew to 320 KB of PSRAM and is now
    mutex-locked (`MBEDTLS_THREADING_ALT`).

## 2026-12-06 — GPS module (user)

- Receiver: **u-blox MAX-M10S** (user's choice over the cheaper Quectel L76K), no module
  MCU: NMEA 0183 at 9600 baud straight to the PDA's UART. Product id 0x0003, flags UART,
  open and power only while its app runs. Design: `docs/gps.md`.
- Tracks (user's choice): **GPX 1.1, one file per recording in `PDA/tracks/`**, named by
  the local date and time it started (`2026-12-06_101502.gpx`). The file always ends with
  its closing tags; adding points cuts them off and writes them again, which needed a new
  HAL call, `hal_fs_truncate` (LittleFS, FatFs, the host).
- Recording goes on in the background while Record is on (user's choice): the GPS service
  is in the OS (`os/gps.c`), the module is kept powered (`exp_keep_on`), points reach the
  card at least once a minute, and the recording survives a restart (`gps.track`).
  Turning off while recording **dozes** (screen and light off, the app stopped, the OS
  still reading the UART) rather than deep sleep, which would restart the OS on each wake
  and saves little next to the receiver's own current. The board's `hal_power_doze()`
  will turn the panel's boost off and slow the clock (Phase 2, to measure).
- Apps get the location now (user's choice): **`pda.h` revision 6**, `pda_location()`
  with a 32-byte `pda_location_t` of whole numbers (degrees × 10⁷, cm, cm/s, hundredths of
  a degree, decimetres, `PDA_LOC_*` flags); Lua `pda.location()`; the Rust SDK's
  `pda::location()`. The first call keeps the module on for the app until it stops.
  Example app: Where (`sdk/examples/where.pda`).
- Set Clock from the GPS time (UTC; the time zone stays the user's).

## 2026-12-06 — Keyboard sled (user)

- MCU: **WCH CH32V003** (user's choice over an RP2040: about $0.20, 16 KB flash, 2 KB
  RAM, a ~10 µA standby), programmed through SWIO with a WCH-LinkE; firmware on ch32fun
  (MIT). Product id 0x0005, flags UART + INT, no app, 115200 baud. Design:
  `docs/keyboard.md`.
- Link (user's choice): **USB HID boot reports over the module UART**, in frames laid out
  like the Meshtastic bridge's (`os/kbd_proto.c`), handed to the Bluetooth keyboard's
  `os/hidkey.c`, so typing works in every app and the PDA does not care about the layout.
  I2C polled on INT was the other option (it would keep the UART free but use the shared
  bus).
- Layout (user's choice): a **4-row thumb QWERTY**, 39 keys (5 × 8 matrix), Fn for digits
  and symbols, Fn + Shift for Caps Lock, Home and Menu keys, four arrows.
- Built now (user's choice): the PDA side, the simulator and **the sled's firmware**
  (`modules/keyboard/`), its logic shared with the simulator and the unit tests.
- Lost frames: the sled resends its report every 250 ms while keys are held and the PDA
  lets go after 800 ms without one (`hidkey_report_resent`; a Bluetooth keyboard's
  reports keep no time limit).
- Waking: the PDA sends SLEEP before turning off; the sled's next key pulls INT and is not
  typed; any byte from the PDA afterwards means it is awake again; the PDA greets the sled
  again whenever INT fires while it is awake. Matrix scanned by columns so the five rows
  and RX fit the CH32V003's eight EXTI lines; the Caps Lock light only if NRST becomes a
  GPIO (PD7). No change to `pda.h`, the pins, file formats or the PDA's power design.

## 2026-12-06 — Audio module and Voice Memo (user)

- **Hardware: both** (user): an audio module of our own (Seeed XIAO ESP32S3, ICS-43434 I2S
  microphone, MAX98357A amplifier and speaker, headphone jack; product 0x0006, 921,600
  baud, powered only while Voice Memo runs) and the camera module's microphone, record
  only. One audio link (`os/aud_proto.h`) on the camera link's frames, with its own types
  (0x10–0x1F / 0x90–0x9F) so the camera module can answer both.
- **Format: WAV, IMA ADPCM, 16 kHz mono** (user's choice; ~29 MB an hour): standard, plays
  on any PC, light on the UART (8.3 KB/s) and the card. Files in `PDA/voice/`, named by
  date and time, renamed freely. ADPCM is the public IMA algorithm (1992), our own code;
  no patents or licences involved.
- **Scope** (user): Voice Memo, the simulated modules and the module's firmware (ESP-IDF 5,
  Apache-2.0, on the module only). The firmware could not be compiled here (ESP-IDF needs
  ~2 GB; 0.7 GB free): written from the API documentation, its logic (`modules/audio/src`)
  tested on the PC.
- **Memos link to recordings** (user; a file format change): one Markdown link line,
  `[Voice memo: NAME (M:SS)](../voice/FILE.wav)`, with spaces, parentheses and % escaped.
  Memo Pad records a voice note into the open memo and plays the first one; Voice Memo makes
  a memo for a recording; renaming a recording updates every memo's links. Old memos are
  unchanged; a memo with a link is still a plain Markdown file.
- **File system:** a new open mode `HAL_FS_UPDATE` (change an existing file in place) on
  every back end (LittleFS, FatFs, the PC), so a recording's header is patched after each
  append; `wav_repair()` fixes a header a power cut left behind.
- Flow control on playback: the module reports the newest block taken, the room left and
  the blocks played; lost frames are skipped, lost recorded blocks become silence.
- No change to `pda.h`, the pins or the PDA's power design. Memory: the session (20.9 KB)
  and the list are on the app heap (PSRAM); static SRAM +496 B.

## 2026-12-06 — Maker module and the module API for apps (user)

- **Module API for any module** (user's choice over "Maker module only"): **`pda.h`
  revision 7**, `pda_module_info`, `pda_module_data` (the ID's module-specific bytes),
  `pda_module_uart_open/write/read`, `pda_module_i2c`, the event `PDA_EVT_MODULE`
  (ready, removed, INT, data) and the error `PDA_E_BUSY`; Lua `pda.module()`,
  `pda.module_data()`, `pda.uart_*`, `pda.i2c()` and the `module(what)` callback; the
  native table and the Rust SDK. I2C refuses the PDA's own addresses and the ID EEPROM;
  the UART is refused (busy) for modules an OS service reads (Meshtastic, GPS, keyboard
  sled). The first call powers a module with "power only while its app runs" for the app
  until it stops. No SPI (shared with the card) and no EXP_GPIO (too slow) for apps.
- **Parts: I2C chips, no MCU** (user's choice over a CH32V003): TI ADS1115 (0x49, 4 x 16
  bit) and TI TCA9534 (0x20, 8 pins, INT on EXP_INT), the serial port through two SN74LVC1T45
  with a selectable VREF, VIN behind a 1:11 divider; about $8-10 of parts. Nothing to
  program on the module; its driver is Lua in the app.
- **Module-specific ID data, layout 1** (the module's own bytes 66..251, `docs/maker.md`):
  the chips' addresses, each input's scale in thousandths and its label, so boards with
  other dividers need only another EEPROM image (`tools/mkmodid.py --maker`).
- **Meter as a Lua package** (user's choice over a built-in app): `sdk/examples/meter.pda`
  (Volts, Chart with a CSV log in its app folder, Pins), also the SDK's example of
  driving a module. The ID still names the Terminal as the module's app.
- No change to the pins, the PDA's power design, or any file format of the PDA's own
  data. Firmware: text +2.4 KB, static SRAM +8 B.

## 2026-12-06 — Thermal camera module (user)

- **Sensor: Melexis MLX90640, the 55° version (BAA)** (user's choice over the 16 × 12
  MLX90641 and the 110° BAB): 32 × 24 pixels, about $50–60.
- **An RP2350 on the module** (user's choice; a Seeed XIAO RP2350 for now) reads the
  sensor at up to 1 MHz on its own I2C and calculates the temperatures with Melexis's
  library (Apache-2.0, module only); the PDA gets finished temperatures over the UART at
  921,600 baud. Product 0x0007, powered only while its app runs.
- **The link** (`docs/thermal.md`): the camera link's framing with its own messages; a
  frame in two parts, **each acknowledged** before the next is sent, so the PDA's 1 KB
  UART buffer never overflows; a missing ACK gives that frame up after 200 ms.
- **The Thermal app** is built in (like Camera and GPS): smoothed picture, white-hot
  dithering in mono, an iron ramp of the panel's colours in colour, hottest / coldest /
  spot markers, Hold, rate 0.5–8 a second, °C/°F, emissivity.
- **New card folder `PDA/thermal/`** (a new kind of file the device writes): a picture as
  `YYYY-MM-DD_HHMMSS.png` (320 × 240, 8-bit indexed, an iron palette; uncompressed deflate
  blocks, any reader opens it) and `.csv` beside it (24 lines × 32 temperatures, °C, two
  decimals). Open formats; no change to any existing file. New `os/png_write.c`.
- No change to `pda.h`, the pins or the PDA's power design.

## 2026-12-06 — Fingerprint reader and the device lock (user)

- **An R503-type reader that stores and matches prints itself** (product 0x0008): prints
  never leave the module. **No MCU on the module:** the OS speaks the reader's documented
  serial protocol at 57,600 baud (`os/fp_proto.c`, `os/fprint.c`). Powered only when
  needed (flag bit 4, app `security`, `exp_keep_on`); a finger does not wake the device.
- **Also a new device lock** (user's choice over "private records only"): Security ▸
  Lock: At power-on (`sec.lock`, needs a password) shows the lock screen (`os/lock.c`, a
  hidden OS screen) every time the device turns on; Home, app buttons, Find and the USB
  drive do nothing while it shows. A known finger, or the password, unlocks it.
- **The password always works** (the rule in `docs/modules.md`): on the lock screen and in
  every password question for private records, with or without a reader. Adding or
  deleting fingers asks for the password only, never a finger.
- **5 wrong fingers** and only the password works until it is entered; the count is kept
  in the settings so restarting does not reset it.
- New settings keys: `sec.lock`, `fp.slots` (slots 0–9 in use), `fp.tries`, `fp.name.N`.
  No new files; the prints stay in the module. `ui_prompt_secret_hook()` lets something
  else answer a secret prompt.
- No change to `pda.h` (the module API's UART answers busy for the reader, like the GPS),
  the pins or the PDA's power design.

## 2026-12-07 — Cellular module and Messages (user)

The work was started in a session that ended before its decisions were written down.
**Confirmed by the user 2026-12-07:** SMS only on the A7670, the modem left on while the
PDA is off (Cellular off by default), and the file `PDA/sms/messages.jsonl`.

- **Text messages only** (SMS): no calls, no mobile data. App: **Messages**
  (`apps/messages`), service `os/cell.c`, product **0x000A**. `docs/cellular.md`.
- **A SIMCom A7670 LTE Cat-1 modem**, not the LTE-M / NB-IoT parts first suggested in
  `docs/modules.md` (SIM7080G, nRF9151): SMS over LTE-M depends on the carrier, Cat-1
  works with an ordinary phone SIM. **No MCU on the module:** the OS speaks the modem's
  AT commands (PDU mode, our own SMS coder `os/sms_pdu.c` from 3GPP TS 23.040/23.038).
- **Texts are deleted from the SIM only once saved on the card**, so a restart or a
  missing card loses nothing. Long texts are joined before saving.
- **While Cellular is on, the modem stays on while the PDA is off** (texts wake it on the
  module INT); `exp_keep_on_from_boot()` keeps the module powered across the restart
  that waking causes. This raises sleep current by roughly 1–3 mA *(check)* while
  Cellular is on, so **Cellular is off by default** (`cell.on`). Measure on hardware
  (§3 rule 7). Not a change to the PDA's own power design: the modem has its own supply
  from VBAT on the module.
- New file **`PDA/sms/messages.jsonl`** (one JSON line per text; format in
  `docs/cellular.md`), new settings `cell.on`, `cell.alert`, new HAL buffer
  `hal_cell_area()` (8 KB of PSRAM; the service costs ~2.5 KB of static SRAM).
- The PUK is never asked for on the PDA (a blocked SIM is unblocked in a phone).
- No change to `pda.h` (the module API answers busy for this module's UART, like the GPS)
  or the pins.

## 2026-12-07 — Weather app: MET Norway and the NWS, keys optional (user)

The forecast app planned on 2026-12-01 (`docs/weather.md`). The user's choices:
- **Services: the US National Weather Service and MET Norway**, both free with no key.
  The service is a **setting** (Weather ▸ Preferences, also Settings ▸ Options ▸
  Weather...), and Weather **asks on its first run**. With the NWS chosen, a place outside
  the US is asked of MET Norway, with a note on screen.
- **Services that need a key** (OpenWeatherMap, Pirate Weather) can be chosen when the
  user types their own key in Preferences. Claude's view, given when asked whether this
  is a good idea: yes, as an option; the keys are kept in the settings as plain text like
  Wi-Fi passwords, typing one with the stylus is tedious, and Almanac ships no key of its
  own (no account or terms for the maker).
- **Location: the home city first** (the device's time zone), **another city can be the
  default** (Preferences), and **the GPS module's position when it is plugged in** (and
  has a fix; a Preferences check box, on by default). The popup on the screen shows any
  built-in city for now. Coordinates for every time-zone city in `os/wx_city.c`.
- Built (2026-12-08, in the simulator): our own HTTPS GET client `os/http.c` (on
  `hal_net_*` and the mbedTLS already used by Mail), the parsers `os/wx.c` (no floating
  point; `json_get_dec` added to `os/json.c`), the service `os/weather.c`, the app
  `apps/weather`, fake servers `sim/weather_fake.c`. Requests name the app and its
  site in `User-Agent` (MET Norway's and the NWS's terms ask for it) and keep MET
  Norway's caching rules (`Expires`, `If-Modified-Since`).
- New settings `wx.svc`, `wx.key.owm`, `wx.key.pirate`, `wx.f`, `wx.city`, `wx.gps`; a
  cache file `PDA/.cache/weather.json` (the last forecast; safe to delete). No user data
  file, no change to `pda.h`, the pins or the power design. Static SRAM ~2.1 KB; the
  64 KB answer buffer is on the app heap (PSRAM).

## 2026-12-08 — Control styles and more dialogs: pda.h revision 8 (user)

The user asked for more UI elements for app makers, with versions of them, preferring
an option on one control to a new control where that uses less of the device. Claude
proposed four tiers; the user chose **Tier 1 first** and added a progress bar like the
*ILoveCandy* bar of Arch Linux's pacman (a mouth eating dots as it fills).
- **One call, `pda_ctl_set_style(id, style)`**, and a `style` byte in each widget: 0 is
  the classic look, so every existing app and screenshot is unchanged. Styles: button
  default (Return presses it) / square / small / icon; push segment; check radio /
  switch; repeat arrow up/down/left/right; field boxed; list checks / columns; label
  wrap / heading / reversed; slider vertical / ticks / value; progress segment /
  **chomp** (the name avoids any game's trademark). Label, list and slider styles are
  bits that combine. Field flags `PDA_CTL_F_PASSWORD` and `PDA_CTL_F_NUMBER`.
- **Check lists' marks** live on the app heap (one bit a row), set and read with
  `pda_ctl_set_checked` / `get_checked`; new items clear them.
- **Dialogs:** `pda_prompt` (text, password, number), `pda_choose` (a list), a progress
  box (`pda_progress_open` / `_set` / `_close`; modal across timer steps: while it is
  open the pen goes to it, so the work can run in one go or a step at a time; in Lua each
  `progress_set` also restarts the watchdog) and `pda_status` (a line along the bottom
  for a few seconds, then `PDA_EVT_REDRAW`; shares the one OS timeout with the app timer).
- Additions only: `PDA_API_REVISION` 8, the values checked in `os/pda_abi.c`, nine
  functions appended to `sdk/native/pda_api.list`. Lua: `style = "..."`, `password`,
  `number`, `pda.style`, `pda.checked`, `pda.prompt`, `pda.choose`, `pda.progress_*`,
  `pda.status`. Example `sdk/examples/styles.pda` (builds each tab's controls when it
  opens, as the 32-control limit needs), `tests/ui/styles.txt`, the guide's Controls,
  Menus and Control reference chapters. Static SRAM +568 bytes.
- Still to do for Tier 1: the Rust SDK and Almanac Studio's form designer (after this is
  committed, since both pin this repo). Tiers 2–4 later, each its own revision.
  (Both done 2026-12-08: Rust SDK `pda::ctl::set_style` etc. and `pda::dialog`, with a
  Rust port of the Styles example; Studio's designer has a style choice per control.)

## 2026-12-08 — Charts, calendars, keypads, icons: pda.h revision 9 (Tier 2)

The user asked to move on to Tier 2 after Tier 1. Choices made while building it:
- **Four new kinds** only where a style could not do it: `PDA_CTL_CHART` (line, bar,
  dots, spark; values copied to the app heap, at most 1024, set by the new
  `pda_ctl_set_data`; the scale by `pda_ctl_set_range`, min == max for automatic),
  `PDA_CTL_ICON` (`pda_ctl_set_value(id, PDA_ICON_*)`), `PDA_CTL_MONTH` (reuses
  `pda_ctl_set_date` / `get_date`, and `pda_ctl_set_checked(id, day - 1)` for marked days,
  so no new calls; marks are cleared when the month changes, as the app knows which days
  are busy) and `PDA_CTL_KEYPAD` (digits, phone, hex; it posts `PDA_EVT_CHAR`, so it
  types into the focused field with no app code).
- **The rest are styles** of existing kinds, costing nothing: label badge, divider
  (solid or dotted), group box (its inside left unpainted, so it is made before the
  controls it holds), seven-segment digits (drawn from rectangles, no font); field
  search (magnifier, clear button); list details (`"label\tvalue"`, bold labels).
  A label takes one shape (a 3-bit field in its style byte); the earlier bits still
  combine with align.
- **System icons:** 24 original 16 x 16 pictures in `assets/icons/system.txt` (text art),
  converted by `tools/iconconv.py` to `assets/gen/sysicons.c` (768 bytes of flash; a
  ctest fails if it is stale). No Bluetooth logo (a trademark). More may be appended in
  later revisions; numbers never change.
- Additions only: `PDA_API_REVISION` 9, values checked in `os/pda_abi.c`, one function
  appended to `sdk/native/pda_api.list`. Drawing in a new `ui/form_more.c`. Lua:
  `pda.chart`, `pda.month`, `pda.keypad`, `pda.icon`, the style names. Example
  `sdk/examples/widgets.pda`, `tests/ui/widgets.txt`, the guide's Controls and Control
  reference chapters. Static SRAM unchanged (the new state fits in the control slots).

## 2026-12-08 — Ink pads, toolbars, swatches and more styles: pda.h revision 10 (Tier 3)

The user asked to begin Tier 3 after Tier 2. Choices made while building it:
- **One new kind**, `PDA_CTL_SKETCH` (an ink pad), because it needs its own memory: its ink
  is a 1-bit buffer on the app heap, read with the new `pda_ctl_get_bitmap`, set or cleared
  with `pda_ctl_set_bitmap`, and saved by the new `pda_bitmap_save_png` (the OS's PNG
  writer; a signature is kept in an open format). Style "sign": a signature line.
- **Everything else is a style** of an existing kind: hold-to-confirm button (the repeat
  timer fills it for a second before it fires), gauge and page dots (progress), star
  rating (a slider bit), icon grid and outline (list bits; the outline's folds reuse the
  check-list bits, so the two do not combine), combo field (its choices through
  `pda_ctl_set_items` on the field, kept in the slot's unused fields; the arrow opens the
  system popup list), toolbar and swatches (tab rows). Lua makes the last two with
  `pda.toolbar` and `pda.swatch`, so their values read naturally (a button from 1, a
  colour 0-7).
- **Swatches** are the 8 panel colours in colour and 8 patterns in mono, under the same
  numbers, so an app need not know which the screen shows.
- The grid and toolbar find system icons by name: `tools/iconconv.py` now writes the names
  too (`ui_sysicon_names`).
- Additions only: `PDA_API_REVISION` 10, values checked in `os/pda_abi.c`, two functions
  appended to `sdk/native/pda_api.list`. Example `sdk/examples/toolkit.pda`,
  `tests/ui/toolkit.txt`, the guide's Controls and Control reference chapters.

## 2026-12-08 — Scroll panes: pda.h revision 11 (Tier 4)

The user asked to start Tier 4, the last of the four: "a form taller than the screen that
scrolls, for long settings pages". Choices made while building it:
- **A pane, not a scrolling form:** `PDA_CTL_PANE` is an area of the form, so a title,
  tab row or button row outside it stays put. Controls go in it with
  `pda_ctl_set_pane(id, pane, x, y)` (Lua: `pane = id` in any spec), at x, y of its
  content. No panes in panes.
- **The widgets keep screen rectangles.** A pane moves its widgets' `r.y` as it scrolls,
  so every widget's drawing and pen code works unchanged; `draw_widget` clips a widget to
  its pane's view, pen handling clips while the pen works one, and hit-testing ignores
  the parts scrolled out of sight. The widget's `pane` id fits in `ui_widget_t`'s padding
  (no size change). Popups open over the whole screen.
- **The content's height is measured** from the visible controls in the pane (plus 2), so
  hiding controls (tabs) shortens it; nothing to keep up to date by hand.
- **Scrolling:** its own 9-pixel scroll bar (the scroll bar's drawing, 16-pixel lines, a
  page = the view less 16), dragging the content, Up/Down a page (the first pane with
  more to show), and a focused field is scrolled into sight when focused or typed into.
  Value = pixels scrolled; no event for app code (nothing to redraw: the pane's content
  is controls, and gadgets in it are drawn by the OS).
- **The 32-control limit stays** (each control costs SRAM in `pda_api.c`'s tables). The
  example page uses 29. Raising it is the user's choice.
- Additions only: `PDA_API_REVISION` 11, `pda_ctl_set_pane` appended to
  `sdk/native/pda_api.list`, values checked in `os/pda_abi.c`. Example
  `sdk/examples/longpage.pda` (lays out from `pda.screen()`, `"screen": "any"`),
  `tests/ui/longpage.txt`, the guide's Controls and Control reference chapters. Static
  SRAM +16 bytes.

## 2026-12-08 — 256 controls at once: pda.h revision 12 (user)

The 32-control limit kept with the scroll pane (above) was raised at the user's request:
"Do different pages in an app all count together towards that limit? If so, raise it to
256." They do: an app has one form, and every control that exists at once counts, on
every tab and in every pane (only pages an app builds when it opens them, removing the
last page's, do not add up).
- **`PDA_MAX_CONTROLS` 256** (32 before), in revision 12: an app that makes more than 32
  checks `PDA_API_REVISION >= 12`. Apps written for 32 work unchanged.
- **The tables moved to PSRAM:** 256 widgets and records are about 37 KB (144 bytes a
  control), too much for the on-chip SRAM, so `os/pda_api.c` takes them from the new
  `hal_ctl_area()` (64 KB of PSRAM; a 64-bit PC needs more than the device). Static SRAM
  went down by 4.6 KB (the 32 that were there). Without PSRAM apps get no controls, but
  they could not run then anyway (their heap and the Lua arena are in PSRAM too).
- Form loops stay simple (linear, a pane's lookups quadratic at worst): 256 controls is
  fine for them. `tests/unit/test_lua.c` makes 256 and checks the 257th is refused.

## 2026-12-08 — Tier 5 of the UI elements: pda.h revision 13 (user)

The four tiers of the original list were done; the user chose all four groups of what
had been left out as Tier 5: choosing (list icons, button popups, suggestions as you
type), numbers and levels (meter, busy bar, inline / wheel / page steppers, heart and
dot ratings), text and layout (middle-cut labels, a text view with its own scroll bar,
segmented and bottom tabs, arrow-only scroll bars) and a number entry dialog.
- **All styles on existing kinds**, no new control kind: `pda_ctl_set_style` now takes
  styles for popups, steppers and scroll bars too. The "2 of 5" page indicator is a
  stepper style (it needs the stepper's taps and range), not a progress style.
- **Suggesting field** (`PDA_STYLE_FIELD_SUGGEST`): inline completion from the field's
  `pda_ctl_set_items` choices, the first that starts with the text in any case; Return
  or a tap on the highlighted rest takes it. No popup list (the combo field has one).
- **Busy bar** moves only when the app sets a new value: no timer animation, by the
  project's no-animation rule and to keep the CPU asleep.
- **Wrapped labels now end in "..."** when their text does not all fit (a change of
  behaviour, but no screen in the OS or the tests had an overflowing wrapped label; no
  reference image changed).
- **`pda_prompt_number(title, label, &value, min, max)`**: whole numbers only (int32), a
  keypad with a sign key (an internal keypad layout, `UI_S_KEYPAD_SIGNED`, not offered to
  apps), the range enforced in the dialog rather than by the app.
- `ui_field_t` gained the choices pointer and count: +304 bytes of static SRAM (the
  built-in apps' fields).

## 2026-12-08 — Next: five UI pieces, Files built in, eight card apps (user)

The user took all of the suggestions made after Tier 5:
- **UI, first, in this order:** clipboard, text selection and undo in fields (with Edit
  menus, working menu shortcut letters through a command stroke and Ctrl+letter on a
  keyboard); a menu on a list row (tap and hold); dragging list rows to reorder them;
  larger text (a Settings option); a notification list for missed alarms, texts, mail,
  mesh messages and weather alerts.
- **Files**, a file browser for the card, **built in** (the only new built-in app).
- **Card apps** (installed on the card, not built in): Today, Power Log, Password Keeper,
  Journal and habits, Flashcards, Sky, a patience card game and an original number
  puzzle. They live in a **new repository**, `../Almanac-Apps` (its own GitHub repo,
  `os/` as a submodule for its tests), as planned on 2026-11-24 "when this work starts";
  the SDK examples stay in `sdk/examples/`.
- **Data for card apps: a read-only summary API** in `pda.h` (today's agenda and to-dos,
  unread counts, the last forecast, battery and wake history, the home city's position),
  private records left out unless shown; apps still never see other apps' files.
- **Password Keeper's crypto is the OS's:** a key from a master password (PBKDF2) and
  AES-256-GCM through the firmware's mbedTLS, with a fingerprint able to stand in for
  the master password through an "ask the owner" call.

## 2026-12-08 — Editing text: selection, clipboard, undo, Edit menu, command letters (pda.h revision 14)

The first of the five UI pieces (entry above). Choices made while building it:
- **Selection** in every field: drag across text, or tap a word twice (within 400 ms).
  Typing or Backspace replaces it; Left/Right go to its ends. Password fields never select
  or copy. The selection is two offsets in `ui_field_t`; it counts only while the cursor
  is at one of its ends, so apps that set `cursor` themselves need no change.
- **Clipboard and undo** in 32 KB of PSRAM (`hal_clip_area`: 16 KB each), kept across app
  switches, lost on restart. Undo is **one step**: a run of typing is one step (a cursor
  move or tap ends it), and Undo swaps the text with the copy, so Undo again redoes.
- **The Edit menu** (Undo /U, Cut /X, Copy /C, Paste /P, Select All /S, Keyboard /K,
  Writing Help /G) is added by the OS (`ui/edit.c`) to any form with a visible editable
  field, after the app's first menu, unless the app has a menu named "Edit". The OS runs
  it on the focused field; the app only sees `EVT_FLD_CHANGED`. **The app's own letters
  win:** an Edit item whose letter an app menu uses shows no letter. Two built-in clashes
  were moved instead: Memo's Play Voice Note is now /L, Messages' SIM PIN has no letter.
- **Command letters:** a straight stroke up and to the right in the writing area (new
  `UI_STROKE_COMMAND`, shown as "Command" and in the stroke help) makes the next letter or
  digit a command (`EVT_COMMAND`); Ctrl, Alt or GUI + a letter on a keyboard (Bluetooth or
  the sled) does the same. The form runs the menu item with that letter, then the Edit
  letters. Lua and native apps' menu shortcuts now work with no change.
- **API, revision 14 (added only):** `pda_clipboard_set(text, len)`,
  `pda_clipboard_get(buf, size)`; Lua `pda.clipboard([text])`.

## 2026-12-08 — Row menus: hold a list or table row (pda.h revision 15)

The second UI piece. Choices made while building it:
- **A hold is the pen kept still (within 5 px) on a row for 500 ms** of a list or table
  marked `UI_F_HOLD`; the form times it with the held-pen tick it already had (no
  polling). It posts `EVT_ROW_HOLD` (row, and column for tables), and lifting the pen
  then selects nothing. A quick tap selects as before.
- **The menu is a small popup list beside the pen** (`ui_row_menu`); a table's held row
  shows dark while it is open (`ui_table_row_menu`). A tap outside closes it and sends
  nothing. Nothing on screen shows that rows can be held, so the guide says to keep the
  same commands in the app's menus.
- **Built in:** Memo Pad, To Do and Address lists get Beam and Delete... on their rows
  (private rows ask for the password first; read-only lists offer only Beam).
- **API, revision 15 (added only):** `pda_ctl_set_row_menu(id, items, count)` (items
  borrowed like `pda_ctl_set_items`') and `PDA_EVT_ROW_MENU` (`id`, `value` row, `key`
  item, `x` column); Lua `row_menu = {...}` on `pda.list`/`pda.table`, `pda.row_menu(id,
  items)`, and the callback `row_menu(id, row, item, [col])`, all from 1. Example
  `sdk/examples/rows.pda`, test `tests/ui/rowmenu.txt`.

## 2026-12-08 — Dragging list rows to a new place (pda.h revision 16)

The third UI piece. Choices made while building it:
- **A grip, not a hold:** a hold already opens the row menu, so dragging starts from a
  grip (three short lines) at the right of each row of a `UI_S_LIST_REORDER` list. The
  rest of the row taps and holds as before. Lists only: tables draw their own cells and
  rows in a grid or an outline do not move.
- **While carried** the row stays dark and a 2-pixel line shows the gap it will drop
  into; carrying it past the list's top or bottom edge scrolls a row every 100 ms (after
  400). A drop in its own place sends nothing.
- **The app moves the item:** items belong to the app, so the OS posts `EVT_ROW_MOVED`
  (from, to) and draws nothing new until the app gives the list its new items.
- **API, revision 16 (added only):** `PDA_STYLE_LIST_REORDER` (0x40), `PDA_EVT_ROW_MOVED`
  (`value` from, `key` to); Lua `style = "reorder"` and the callback
  `row_moved(id, from, to)`, from 1. The Rows example gained it (and two more items, so
  it scrolls); its row-menu references changed. Test `tests/ui/reorder.txt`.

## 2026-12-08 — Apps' settings pages in the Settings app (user; built: see below)

The user asked for apps to put their own settings page in the system's Settings app, as
on the iPhone, while keeping a copy inside the app if they want one. Planned as the sixth
UI piece, after the notification list and before Files. The plan (details to confirm
when it is built, since it changes the manifest and `pda.h`):
- **Settings ▸ Apps** lists every app with settings, built-in and card; a tap opens its
  page. The Options menu's Weather... item (today's one case) moves there.
- **Card apps describe their page in `manifest.json`** (`"settings"`: switches, choices,
  numbers and text, each with a key, a label and a default), so Settings draws it without
  starting the app, like an iPhone settings bundle. The values are kept in the app's own
  folder (`PDA/appdata/<app>/settings.json`).
- **Apps read and watch them** through a new `pda.h` revision (a value by key, an event
  when one changes) and can open the same page themselves (their own copy, "if they so
  decide").
- **Built-in apps** give Settings a function that draws their page, so one dialog serves
  both places.

## 2026-12-08 — Large text (pda.h revision 17)

The fourth UI piece. Choices made while building it:
- **One switch, Settings ▸ Large text** (`display.large_text`), under Mono/Color (in
  their place on a black-and-white panel); the hint line there went.
- **The existing 20-pixel large font** (small doubled with edge smoothing), about 10
  lines in the app area. A medium size (about 17 pixels) would need a new hand-drawn font;
  offered for later, not built.
- **What grows is what is read:** multi-line fields and plain text lists without a font
  of their own (card apps' included), Memo Pad's, To Do's and Address's lists (rows from
  the font's line height, paging by the rows that show), Memo Pad's editor and Reader's
  pages (Reader's own Small choice still wins). Titles, buttons, menus, one-line fields,
  popup lists and the Choose dialog keep the standard font: forms are laid out around
  them. Address keeps phone numbers standard so they fit.
- **API, revision 17 (added only):** `pda_body_font()`; Lua `pda.body_font()`. A change
  posts the redraw event. Test `tests/ui/largetext.txt`; every Settings picture changed.

## 2026-12-08 — The notification list (pda.h revision 18)

The fifth UI piece. Choices made while building it:
- **What goes in:** an alarm nobody answered (the device turned off, or another app took
  over while it rang), texts (Messages), new mail, mesh messages, weather alerts the last
  forecast did not have, and card apps' own (`pda_notify`). Answered alarms do not.
  Weather fetches only while its app is open, so its alerts come in then.
- **Where:** a bell with the count at the top right of the writing area, reversed while
  some are new; a tap opens the list (`apps/notify`, hidden): newest first, title, time and
  one line of text. Tap one to open its app; hold one for Open/Delete; Clear All.
- **Opening an app clears its notifications** (also when it opens by itself, such as Mesh
  when its module is plugged in): its screen now shows the news.
- **Kept in `/flash/notify.json`** (internal storage, as waking from deep sleep restarts
  the firmware; the card may be missing), at most 32, the oldest dropped; in memory in the
  PSRAM clip area (now 48 KB), no SRAM. The list can't open while the device is locked.
- **API, revision 18 (added only):** `pda_notify(title, text)`; Lua `pda.notify`.
  Tests `tests/ui/notify.txt`, `tests/unit/test_notify.c`; the alert pictures of Mail,
  Mesh, Messages and Weather now show the bell.

## 2026-12-08 — Clearing notifications, and weather alerts in the background (user)

The user asked for both after the notification list.
- **Clearing when an app opens** is a system-wide choice (Settings ▸ Options ▸
  Notifications..., also the list's Options ▸ Settings...; on by default) and, while that
  is off, each app's own (a check list of the launcher's apps, card apps included; off by
  default). The system-wide choice wins when on. Kept in `/flash/notifyset.json`
  (`{"clear":bool,"apps":[names]}`), not in the settings store, which holds 32 keys; that
  limit went to 64 at the same time (about 50 keys are in use across the apps, so a busy
  device could lose settings; +4.6 KB static SRAM). Each app's switch will also appear on
  its page in Settings ▸ Apps (the next piece).
- **Weather alerts in the background** (`os/wxwatch.c`, docs/weather.md): a switch in
  Weather ▸ Preferences, off by default; every 30 minutes while the device is on and Wi-Fi
  is connected, for the default place; nothing runs while it is off. An alert is told of
  once, whether the app or the check saw it first (`weather_alert_new`). Checking while
  the device is asleep needs Phase 2's RTC wake and a change to how the device turns off,
  so it waits for the user's go-ahead (power architecture, CLAUDE.md §6).
- The simulator's fake alerts now keep their times (set by `weather alert on`), as real
  alerts do.

## 2026-12-08 — Waking from off: background jobs and the four wake slots

User: "do what's necessary for waking from sleep (hardware and software wise)". Built
(untested on hardware; `docs/power.md`): `os/bgwake.c` schedules Mail's timed checks and
the weather-alert check by the RTC, kept through turning off; the OS wakes by timer for
them, runs without the screen and turns off again; `hal_power_wake_cause()`;
`board/power_off_pico.c` turns off into Pstate with the resume record in
`__persistent_data`, four powman GPIO slots plus the AON timer. Five wake lines for four
slots: slot 3 is the NFC IRQ while Wake on NFC tap is armed, otherwise the module INT.
**Decided by the user 2026-12-08:** a 2N7002 from the NFC IRQ pulls the keypad INT line,
so slot 3 is always the module INT (pins.h, `docs/power.md`).

## 2026-12-08 — Rev 1 PSRAM: 16 MB

User: plan on 16 MB of PSRAM for Rev 1 (Rev 0 stays at the Pico Plus 2 W's 8 MB). First
choice: ISSI **IS66WVS16M8** (16 MB QSPI/QPI, same 8 pins as the APS6404L, two 64 Mbit
dies). **The part may change** if it becomes unavailable or a better one appears (user):
the firmware must keep finding the size at boot and keep working with 8 MB, and the
choice is re-checked at the Rev 1 schematic. Before then: its datasheet (QPI commands,
page/tCEM limits, die boundary), the SDK's PSRAM ID check, stock and price in the parts
list. Flash stays at 16 MB (the RP2350's limit) and SRAM is fixed at 520 KB.

## 2026-12-08 — PSRAM size profiles; built-in apps stay built in

User: smaller areas on the 8 MB build so features keep fitting the Pico Plus 2 W, as
large or larger on 16 MB. `firmware/hal/psram_sizes.h`, `-DPDA_PSRAM_MB=8|16`
(`pico_override_psram_size` for 16), simulator `--psram`:

| Area | Before | 8 MB build | 16 MB build |
|---|---|---|---|
| App heap | 2 MB | 1.5 MB | 4 MB |
| Lua arena | 2 MB | 1 MB | 3 MB |
| Date Book/Address index cache | 2 MB | 1 MB | 2 MB |
| Installed-app list | 1 MB | 256 KB (~690 apps) | 1 MB |
| PSRAM used / free | 7.95 / 0.05 MB | 4.7 / 3.3 MB | 10.9 / 5.1 MB |

Also asked: which built-in apps could move to the card to free PSRAM. None should, for
PSRAM: built-in apps' code runs from flash (2.0 MB of 16 MB used) and they take PSRAM
only while open, from the app heap; an app on the card has its code loaded into PSRAM
(Lua arena or app heap), so moving it would cost PSRAM, not free it. The only fixed PSRAM
belonging to apps is for background services: Mail 256 KB, weather alerts 128 KB, NFC
16 KB, IrDA 8 KB, texts 8 KB. Card apps stay a choice for updates and choice (Planned
item 3), not for memory.

## 2026-12-08 — The next plan: UI elements, apps, a text browser

User: "let's do all of these suggestions ... right after the current plan." The list is
CLAUDE.md §7 Current focus item 10. Choices:
- **Browser:** a basic text browser, a **Rust** card app in `../Almanac-Apps`, with
  **Gemini** support. Needs a network API for card apps (new `pda.h` revision). The
  non-goal "no web browser" becomes "no full browser for now" (CLAUDE.md §1).
- **Someday:** a graphical browser with images and JavaScript (user). Not scheduled; a
  JavaScript engine would need its own licence check (§9) and a lot of the app heap.
- **Timers** go into the **Clock** app as new features, not a separate app (user).
- **Cards** card app: Solitaire (Klondike) and Spider Solitaire, built so more card games
  can be added later (user). It replaces the planned "patience game". Both are
  traditional games; our own art and code, no copied look from any existing program
  (§9).

## 2026-12-08 — Apps' settings pages (pda.h revision 19)

The sixth UI piece, built as planned above. Choices made while building it:
- **Settings ▸ Apps** is a row at the bottom of Settings ("Apps..."; also Options ▸ App
  Settings..., A). It lists, A-Z, the built-in apps with a page and the card apps whose
  manifest has one. The old "Almanac - Phase 8 preview" footer moved to Options ▸ About
  Almanac; Options ▸ Weather... went (Weather is in the list). Notifications... stays in
  Options: it's the system's, not an app's.
- **Built-in pages:** `os_app_t.settings`, a modal dialog: Mail (its Preferences, a new
  `mprefs_dialog()`) and Weather (its Preferences). The apps keep their own menu items.
- **Card apps' pages** (`os/appset.c`): the manifest's `"settings"`, up to 10 items of
  five types (heading, switch, choice, number, text), drawn as one form (a row each,
  OK/Cancel). A page with any mistake is not shown at all, rather than shown wrong.
  Values in `PDA/appdata/<id>/settings.json` (`{"key": value}`); missing or out-of-range
  values read as the defaults; numbers typed outside the range are kept to it. The
  manifest buffer grew from 1 KB to 4 KB (`APPSET_MANIFEST_MAX`, in the clip area's PSRAM
  with the parsed page: `HAL_CLIP_APPSET_AT`), so manifests may now be up to 4 KB.
- **API, revision 19 (added only):** `pda_setting_int`, `pda_setting_text`,
  `pda_setting_set_int`, `pda_setting_set_text`, `pda_settings_open`; Lua `pda.setting`
  (a choice gives its number from 1 and its name), `pda.set_setting`,
  `pda.settings_page`. No change event: the page is either the app's own (the call says
  whether something changed) or Settings' while the app isn't running.
- Example `sdk/examples/greeter.pda`, test `tests/ui/appsettings.txt`, the guide's
  "Files and data ▸ Settings". Every Settings picture changed (the Apps row);
  `weather_settings_prefs` had shown the wrong dialog since the Notifications item was
  added and now shows Weather's.

## 2026-12-08 — Terminal: fish-like suggestions and scripting (user; planned)

User: "add autocomplete to the terminal, similar to how FISH works ... as well as ...
scripting similar to how FISH works". Planned in CLAUDE.md §7 item 10 (built-in work):
suggestions while typing from history and completions (dim text after the cursor; →
or End accepts, Alt+→ one word), Tab completion of commands, options and paths (a list
when several match), command colouring; a fish-like script language for the local
shell (`set`, `if/else/end`, `for/in`, `while`, `function`, `(command)` substitution,
`and/or/not`, `$status`, pipes between built-ins, scripts on the card). Our own code:
fish itself is GPL-2.0 and stays out of the firmware (§9); only its behaviour is
followed. Details (script folder, how much of the language) to settle when it is built.

## 2026-12-08 — Files, the built-in file browser

Built as planned (entry "Next: five UI pieces, Files built in" above). Choices made while
building it:
- **Only the card** (`/sd`): internal flash holds the system's own files, and changing them
  by hand could break the device. Names starting with `.` (apps' caches and indexes) are
  hidden unless Options ▸ Show Hidden Files.
- **Opening a file** asks each built-in app in turn through a new optional
  `os_app_t.open_file(path)` (not `pda.h`; card apps can't claim files yet): Memo Pad
  takes `.md` files in `PDA/memos/`, Reader its books in `PDA/books/`, Photos JPEGs in
  `PDA/photos/`. Otherwise a file that looks like text (no NUL in its first 512 bytes)
  is shown read-only, its first 16 KB; anything else gets Info.
- **Copy / Cut and Paste** hold one file or folder until pasted; a copy may be pasted
  again, a cut once. A name in use gets " copy", " copy 2"... Folders are copied and
  deleted entry by entry (never listing and changing a folder at once), at most 12
  levels deep. A folder can't be pasted into itself.
- **Times:** the FAT driver now reports `mtime` as seconds since 1970 UTC (it was FAT's
  packed date), like the simulator, so Info can show the date. Nothing compared FAT
  times with anything but other FAT times except Mail's clean-up, which compares with
  the clock and was wrong on the card before.
- Files keeps its folder while the device runs, so coming back from Memo Pad or Reader
  lands in the same place; about 0.9 KB of static SRAM, the rest on the app heap.

## 2026-12-08 — Summaries for card apps (pda.h revision 20) and the power history

The read-only summary API planned above, for Today and Power Log. Choices made:
- **Calls:** `pda_agenda(from, days)` (events per day, untimed first, repeats expanded),
  `pda_todos(by, undated)` (unfinished, due by a day, late ones included), `pda_unread()`
  (mail, texts, mesh, notifications), `pda_forecast()` (Weather's last copy, never a
  fetch; °C in tenths with the user's °F choice as a flag, up to 7 days, the most
  severe alert in force), `pda_power_history()`, `pda_power_source()` and
  `pda_home_place()`. Lua gets tables with degrees as numbers and names for conditions
  and kinds. Times are local, as `pda_time()`. Not in this revision: address book
  birthdays, memos (left for later if an app needs them).
- **Privacy:** a private record is left out unless Security is in Show mode (as Find).
- **Memory:** each call loads the data onto the app heap above a mark and releases it
  before returning (as Find and Messages do); lists go into the caller's own array, so
  nothing is kept and the running app's memory is untouched.
- **The power history** is new: `/flash/powerlog.bin`, 8-byte records (time, kind,
  percent, millivolts) appended one at a time: a cold start, turning on, waking for an
  alarm or for background work, turning off (and dozing), plugging in and unplugging,
  and a reading every 30 minutes while on. Nothing is noted before the clock is set. On
  internal flash so it works without a card and while the card is shared over USB; when
  it passes 2,048 records the next start keeps the newest 1,024 (16 KB at most).
  LittleFS spreads the small appends; about 50 records a day of normal use.

## 2026-12-09: the card apps' repository, Today and Power Log

- Card apps live in `../Almanac-Apps` (MIT, like the driver and SDK repos), one
  `apps/<name>.pda` folder each, with the OS as the submodule `os/` like the other repos.
  Its tests run the OS's simulator headless (mono on the ls044, color on the jdi027) with
  references in its own `tests/ref/`; `$PDA_SIM_BUILD` reuses an OS checkout's build.
- **Today** and **Power Log** are Lua and use only revision 20's summaries. Today reads
  its data on start, on Refresh and at midnight (a timer), never on a polling timer (§3).
  Power Log estimates time left from the past week's drain off the charger.

## 2026-12-09: cryptography for apps (pda.h revision 21)

- Planned with the user 2026-12-08 for Password Keeper: PBKDF2 and AES-256-GCM, plus
  random bytes, SHA-256, HMAC-SHA-256 and a wipe; `PDA_E_AUTH` for a box that was
  changed or opened with the wrong key. Lua: `pda.pbkdf2`, `pda.encrypt` / `pda.decrypt`
  (a new random IV each time; the box is IV .. ciphertext .. tag), `pda.random_bytes`,
  `pda.sha256`, `pda.hmac`, `pda.hex` / `pda.unhex`.
- **Our own portable code** (`os/crypto.c`), not mbedTLS: the simulator builds mbedTLS
  only when the SDK's submodule is fetched, and the copies of the simulator inside the
  Rust SDK and Studio do not fetch it, yet card apps must behave the same in all of them.
  Checked against Python's hashlib and the cryptography package (OpenSSL) and NIST's GCM
  cases by `tests/unit/test_crypto.c` (`tools/mkcryptovec.py`); a box sealed in Python
  opens in the simulator (`tests/ui/crypto.txt`). GHASH is a masked bit-by-bit multiply
  and the tag compare has no early exit; the AES S-box is kept in SRAM.
- Random bytes: an HMAC-DRBG (SP 800-90A, SHA-256) reseeded with 512 bits from
  `hal_random()` (the RP2350's TRNG via the SDK's `get_rand_32`) on every call, since
  that source is not documented as cryptographic on its own.
- PBKDF2 runs in software: the Lua binding pauses the watchdog. Later, if counts that
  are safe enough take too long on the device, the RP2350's SHA-256 accelerator behind a
  HAL call (measure first; untested on hardware).
- Export rules for encryption are now tracked in `docs/licensing.md`.


## 2026-12-09 — Styled text views and finding (pda.h revision 22)

The first of item 10's UI sets, split into three added-only revisions so each is tested
before the next: 22 styled text and finding, 23 QR codes and the symbol picker, 24 the
zoomable image view. Choices made while building 22:
- **Markup:** a small Markdown subset, as in Markdown for paragraphs (lines next to each
  other join; a blank line starts the next): `#` / `##` headings, `-` / `*` bullets,
  numbered lines, `>` quotes, `---` rules, `**bold**`, `[text](target)`, backslash
  escapes. No italics or code spans: the fonts have no italic, and the Terminal font is too
  small to read in running text. A first try made every line break a break on the screen;
  long strings in an app's source then broke mid-sentence, so paragraphs join.
- **One walk** (`ui/rich.c`) places every displayed character; drawing, link hits, finding
  and "scroll this into view" are visitors of it, so they always agree. Nothing is cached
  but the height (the text is walked again for each draw; a few KB is quick).
- **Links** are only reported: the control event carries the link's number and
  `pda_ctl_get_link` its target (Lua gets the target directly). The app decides what a
  target means.
- **Finding** searches the displayed text (not the markup: `**` and link targets are not
  found), case ignored, up to 63 characters (KMP over the walk). It works on fields too
  (the match becomes the selection). The find bar is the OS's: a modal strip at the bottom
  of the app area, offering what was looked for last; Done or a tap above it closes it; a
  text view's highlight goes with it, a field keeps its selection.
- The text is copied onto the app heap (`pda_ctl_set_long_text`, up to 32,767 bytes); QR
  codes (revision 23) will reuse the call. Static SRAM +1 KB (the walk's and the search's
  state, kept off the stack; `__end__` 0x20054978).
- **Not yet:** characters beyond ASCII. The fonts are ASCII only; accented letters and
  symbols such as °, €, × need UTF-8 through the text code and new glyphs: a separate job
  (the symbol picker in revision 23 covers ASCII's hard-to-write characters).
- Tests: `tests/ui/textview.txt` (the Help Pages example and a field test app), 36 new
  references. `tests/ui/crypto.txt` now shows "revision 21 or later" instead of the
  number, so new revisions stop changing its picture (its two references changed).

## 2026-12-09 — QR codes and the symbol picker (pda.h revision 23)

The second of item 10's three revisions (plan in the revision 22 entry above).
- **QR codes are made by our own encoder** (`os/qrenc.c`, from ISO/IEC 18004): byte mode
  only (any text as bytes; numeric and alphanumeric modes would make some codes a little
  smaller, not worth the code), versions 1 to 40, the four levels, the mask picked by the
  standard's penalty rules. About 8 KB of working memory and 4 KB for the result, both on
  the app heap while the control lives; no static SRAM (+16 bytes in all,
  `__end__` 0x20054988).
- **Checked by decoding**: `tests/unit/test_qrenc.c` draws codes of every level and every
  version (each filled to its last byte at level L) and reads them back with quirc (ISC,
  already here for the camera module; test only, never in the firmware or simulator), which
  must give the same bytes, version and level. The screenshots of `tests/ui/qrcode.txt` were
  also read back by zxing-cpp (a second decoder, not kept in the repo).
- **The control** `PDA_CTL_QR = 25` takes its text through `pda_ctl_set_long_text` (no new
  call), its level through the style (default medium, the usual choice for screens), and
  draws black on white in every theme (readers need contrast; a colour theme's form
  background may be tinted), whole pixels a module, a 4-module quiet zone, as big as fits.
  "Too small" / "Too long" instead of a code that cannot be read or made.
- **The symbol picker** is a dialog of ASCII's 32 punctuation marks and symbols (the fonts
  are ASCII only, see revision 22's "Not yet"). `pda_pick_symbol()` returns the character
  for the app to use; the OS Edit menu gained **Symbols...** (`/Y`, after Keyboard), which
  types it into the focused field. The Edit menu now takes its length from its table (it
  was a fixed 8, which would have dropped Writing Help).
- Tests: `tests/ui/qrcode.txt` (the QR Code example, 16 references) and two more checks in
  `tests/ui/editing.txt` (the picker from the menu; `editing_menu_{mono,color}` changed for
  the new item).

## 2026-12-09 — Picture views and a PNG reader (pda.h revision 24)

The last of item 10's first three revisions.
- **PNG reader** `os/png.c`, our own from the PNG specification, on the existing
  `os/inflate.c`: every colour type and bit depth, palettes with transparency, a
  transparent colour; read row by row and shrunk by averaging as it goes, so a picture
  of any size up to 8192 pixels a side needs only two of its rows in memory (plus inflate's
  34 KB), all from the app heap. **Interlaced PNGs are refused** (`PDA_E_FORMAT`) for now:
  the passes would need the whole picture held at full size. Chunk CRCs and the zlib
  checksum are not checked (damage shows as an error or a damaged picture, never as
  reading out of bounds).
- **Checked against an independent encoder**: `tools/mkpngvec.py` writes 17 small PNGs
  with its own writer (every filter type in turn, IDAT split in 7-byte chunks, extra
  chunks) and the grey values each must give, worked out in Python, at full size and
  fitted; `tests/unit/test_png.c` also cuts a file at every length and changes every byte
  in turn (an error or the right picture, no crash).
- `os/image.c` tells PNG from JPEG by their first bytes and hands on to either reader.
- **The control** is `PDA_CTL_PICTURE = 26` (Lua `pda.picture`; `pda.image` has been the
  small 1-bit bitmap since revision 3). Names are the app's files, or `pkg:path` in its own
  package (each part a valid file name, so no `..`): apps can carry their art. The zoom is
  its value (a percent of the picture's own pixels, 0 = fitted); its own buttons step
  through fitted / 25 ... 800 % and post the control event; the pen drags. Pictures over
  393,216 pixels are kept shrunk (384 KB of the app heap at most); zooming past that
  enlarges pixels, a fair trade on a 240-pixel screen. Shown dithered black on white in
  every theme, like Photos (colour pictures in colour themes: later, if a colour panel
  comes).
- **New error** `PDA_E_FORMAT = -10`: a file is not in a format the call reads.
- No static SRAM (`__end__` unchanged, 0x20054988).
- Tests: `tests/unit/test_png.c`, `tests/ui/pictures.txt` (the Pictures example, 12
  references). The example's landscape is drawn by `tools/mkpictures.py`; its photo is the
  camera tests' own (`tests/ui/camera/make_pictures.py`).
- Not done here: Photos and Files opening PNG files (they could now; a later small step).

## 2026-12-09 — Sorting, several chosen, trees, path bars, hints (pda.h revision 25)

The first of item 10's second UI set (multi-step undo, keyboard focus and the rest
follow). All added-only; old apps see nothing new.
- **Sortable columns are titles on the existing table**, not a new control:
  `pda_ctl_set_heads` gives a header row; a tap on a title sets the order (a new column
  from the start, the same column the other way) and sends **`PDA_EVT_SORT`**, a new
  event rather than a control event, so an old table's taps keep their meaning. **The
  app sorts its own rows**: the table only knows how to draw them (cells are the app's),
  so the system could not compare them. `pda_ctl_set_sort` shows an order the app chose.
- **Several rows chosen** is a list bit, `PDA_STYLE_LIST_MULTI` (0x80, the last free bit of
  the list's style byte), keeping its marks where a check list keeps its own, so
  `pda_ctl_get/set_checked` read and set them. Row **-1** (refused before) now means
  every row: set all or none, or count the marks, which is what a batch action needs
  (Delete 3?) without a new function. Chosen rows are drawn dark with a line between
  neighbours so a run of them still reads as rows; a pressed row shows what it will be.
- **Tree view = outline + icons**, a mix refused before, so no style bit was spent:
  "icon\tText" items with dotted guide lines; folding is the outline's.
- **Path bar = tab row style 5**: tapped like the toolbar (nothing stays chosen; the app
  changes the items). Parts that do not fit fold into "..." from the start, which taps
  as the part before those shown, so going up still works.
- **Field hints** are drawn in the small font, not grey: a dithered grey (tried first,
  even with only a quarter of the pixels taken out) left small letters unreadable on the
  black-and-white panel. Smaller than typed text and gone at the first letter. The hint
  is copied into the field's slot text, unused by fields.
- Costs: 304 bytes of static SRAM (`__end__` 0x20054ab8; every built-in app's fields and
  tables carry the new members), no new buffers.

## 2026-12-09 — Durations, countdowns, week strips (pda.h revision 26)

The second of item 10's second UI set. All added-only.
- **Duration selector = a selector**, like the date and time ones: a dotted frame and a
  full-screen picker from the OS, so every app chooses lengths of time the same way. The
  picker has wheels (the stepper's wheel style) and eight quick choices, because most
  timers are round numbers. Values are **seconds** in an `int32_t`, the countdown's unit
  too, capped at 99:59:59 so `h:mm:ss` never needs a fourth digit pair.
- **Countdown = a label that keeps time**: its text is made from the clock
  (`hal_time_ms`) each time it is drawn, never by counting ticks, so it is right after the
  app was busy or the device slept. While one runs, the app's timeout is also set for the
  next whole second (`arm_timeout`), and the nil event that wakes redraws it; nothing
  wakes when none runs (power rule 6). Reaching 0 sends a control event (value 0), the
  only event it sends. It counts only while the app is open: ringing later is the alarm
  system's job, not a control's.
- **Week strip = a month calendar style** (`PDA_STYLE_MONTH_WEEK`), reusing its date,
  arrows, events and marks; marks are by place in the week (0..6) because a week crosses
  months, and the arrows clear them so stale marks never show on another week.
- Costs: 624 bytes of static SRAM (`__end__` 0x20054d28, mostly the picker's widgets);
  the countdown and duration state share the control slot's union.

## 2026-12-09 — Two sides, a list and its details (pda.h revision 27)

The third of item 10's second UI set. Added-only.
- **A split control, not a layout engine.** Apps lay themselves out from `pda_screen()`
  (no anchors in pda.h), so the OS only decides what changes with the screen's width:
  whether both sides fit (320 pixels or more: on the 336-pixel test panel the list gets
  134 and the details 201; on 240 neither side would be usable at half width) and, when
  not, which side shows. Controls join a side with `pda_ctl_set_side` and keep their
  place from its corner; a control too big for its side is cut to it, so a form designed
  for one side at a time still fits beside the list.
- **The app goes forward, the OS goes back.** Choosing a row means different things in
  each app, so the app shows the details (`pda_ctl_set_value(split, 1)`); Back is the
  same everywhere, so the split draws it and handles it, then tells the app (value 0).
  Side by side there is no Back and `pda_ctl_get_value` says 2, which is how an app knows
  not to switch.
- Visibility now follows containers: a control on a tab row's tab hides when the tab row
  itself is hidden (by the app or by a side), so tabs can sit on a side.
- Costs: no static SRAM (the control tables are in PSRAM; each slot gains about 12 bytes for its
  side and place).

## 2026-12-09 — Planned: app options in the launcher (hold an icon)

Asked by the user: holding an app's icon, as holding a Memo Pad row already does, opens a
list of options. Planned after keyboard focus and multi-step undo (the rest of item 10's
current UI set), before the network API; not built yet.
- **How it opens:** the pen held still on an icon for `UI_HOLD_MS` (500 ms, the row menus'
  time) shows that icon chosen and a menu beside it (`ui_row_menu`); a tap outside closes
  it, and a pen moved away before the time scrolls or does nothing, as now. A tap still
  opens the app.
- **Items, only those that apply to the app:**
  - **Info:** name, version, author, built in or on the card, size on the card, its
    categories (card apps: the `pda.h` revision it needs).
  - **Category...:** the App > Category dialog, already pointed at this app.
  - **Settings...:** its page in Settings > Apps, when it has one (built-in
    `os_app_t.settings`, or a card app's manifest `"settings"`).
  - **Delete...:** card apps only (built-in apps are part of the firmware), with App >
    Delete App's confirmation.
  - **Stop ...:** only while the app has background work running, named for what it
    stops: "Stop Recording" (GPS track), "Stop Checking" (a Mail check under way), "Turn
    Off Cellular" (the modem kept on while the PDA is off). Asks first.
- **Why no plain "Force stop":** as on a Palm, only one app runs; leaving an app stops
  it. What keeps going is OS services that belong to an app (`os/gps.c`, Mail's
  `bgwake` checks, `os/cell.c`, the mesh radio, `os/wxwatch.c`), so stopping means
  stopping that service, and the item appears only when one is running. Card apps (Lua,
  native) never run in the background, so they never get it.
- **Work:** hold detection in the launcher's grid gadget; two optional `os_app_t` hooks for
  built-in apps, `bg_active()` (the item's label, or NULL) and `bg_stop()`; a card app's
  details from `os/pkg.c`. No `pda.h` or file format change. Tests: `tests/ui/
  launcherhold.txt` in both themes (the menu for a built-in app, a card app, GPS while
  recording; Info; Delete).
- **To decide when it is built:** whether to add **Beam** (send a card app to another
  Almanac over IrDA/Bluetooth, as Palm's launcher did): the beaming protocol carries
  records today, not whole packages.

## 2026-12-09 — pda.h revision 28: keyboard focus

Item 10's "keyboard focus (Tab/arrows)". A keyboard's Tab and Shift+Tab now reach the OS
as `EVT_CHAR` `EVT_CH_TAB` ('\t') / `EVT_CH_BACKTAB` (0x19) (`os/hidkey.c`; before, Tab
typed nothing). Forms move a keyboard focus (`ui_form_t.kfocus`) through the controls that
take one, in the order they were added, round; a dotted ring 2 pixels outside the control
shows it from the first key until the pen touches the form. Enter or Space works it as a
tap (buttons, push buttons, check boxes, popups, selectors; a list's or table's chosen
row; a month's day); arrows choose a list's/table's row (not sent), change a tab row,
slider, stepper (sent) or a month's day. A field reached also takes the typing, and a
button reached takes it away (typing goes nowhere). Fields cannot hold a tab, so it is
never typed. Terminal: Tab goes to the remote end as before, Shift+Tab as `ESC [ Z`.
API: `pda_ctl_focus` now takes any reachable control; new `pda_ctl_get_focus`; Lua
`pda.get_focus()`. Example `sdk/examples/order.pda`, `tests/ui/order.txt`.

## 2026-12-09 — Planned: Macros, an app that records and replays what the user does

Asked by the user: record the user's taps and typing once, then replay them on request,
like the macro recorders of 1990s Macs. A built-in app plus an OS service; not built yet.
Planned after app options in the launcher, before the network API. "Macros" is a working
name (Apple's own recorder was MacroMaker: don't use that name, §9).
- **Why built in:** it must see and post events for every app, which card apps' sandbox
  forbids. The service (`os/macro.c`) sits in the OS's event loop (`os.c`): while
  recording it copies events as they are taken from the queue, and while playing it posts
  them back, one step at a time.
- **Steps by meaning, raw taps only as a fallback.** A recorded tap at x, y breaks as soon
  as a list scrolls or the panel differs, so the recorder stores what the tap did where
  it can: "open app Memo Pad" (not the launcher icon's place), "control 12 in form
  Edit" (buttons, check boxes, push buttons, popups and list rows by id and row, in
  built-in and card apps alike), "menu Record > New", "type 'Shopping list'", a
  hardware or silkscreen key. Strokes on an ink pad or in a gadget are kept as raw pen
  paths. Each step also notes the app and form it happened in.
- **Playing safely:** before each step it checks that the same app and form are showing
  (else it stops and says where); it waits for the screen to settle instead of
  replaying the recorded pauses (an option plays at the recorded speed); any pen touch
  or button press stops it; auto-off waits while it plays; at most a set number of steps
  (to stop loops).
- **Never recorded:** password and other secret fields, and anything in Security and
  the lock screen. Playing stops at a password question and lets the user answer it.
- **Recording:** Record in the app, then the launcher opens with a recording mark on the
  silkscreen; tapping the mark stops and asks for a name. Each macro is a plain text
  file in the card's `PDA/macros/` (one step a line, readable and editable on a PC;
  a new file format: the exact format is agreed with the user before it is built).
- **The app:** a list of macros (Run, Record, Rename, Delete, Beam later); a macro's
  steps listed, with deleting a step and changing a typed text or a pause; running one
  from the launcher's hold menu or its own icon is to decide then.
- **Later, if wanted:** run a macro at a time (an RTC alarm, as `os/bgwake.c` does),
  from a hardware button, from the Terminal's fish-like shell, or from card apps through
  a `pda.h` call (asks the user first); conditions and repeats belong in the shell's
  scripting, not here.
- **Tests:** unit tests of the step format and the matching; `tests/ui/macros.txt`
  records a memo being made, replays it, and checks a replay that stops when the screen
  differs, in both themes.

## 2026-12-09 — Multi-step undo and Redo in every field

Item 10's last UI element. Before, one step: a copy of the field's text, and undoing again
swapped it back. Now `ui/edit.c` keeps a history of steps in PSRAM (48 KB at
`HAL_CLIP_UNDO_AT`; the clip area grew from 48 to 96 KB): each step is the change only
(where, the text taken out, the text put in, the cursor before and after), found by
comparing a copy taken before the change (`ui_undo_note`) with the text after it
(`ui_undo_done`, new, called at once by every editing path, so the history never reads a
field later, when a dialog's field may be gone). A typing run is one step, each line
its own; typing over a selection joins the run. Every field has its own steps; Undo
takes the field's newest, Redo (new, Edit menu "Redo /Z") puts it back; a new change
drops the field's redo steps. A step is checked against the text before it is applied:
if the app changed the text another way, the field's steps are dropped. Starting an app
clears the history; the oldest steps go when it is full. On a keyboard, Ctrl+Z is Undo
(U) and Ctrl+Shift+Z Redo (Z), as on PCs. No `pda.h` change: card apps get it in their
fields, so the Rust SDK and Studio need nothing. Tests: `tests/unit/test_form.c`,
`tests/ui/undo.txt`; `editing.txt`'s menu pictures gained Redo.

## 2026-12-09 — App options in the launcher: built

The plan above (holding an icon), done in the simulator. The grid gadget is `UI_F_HOLD`
(holds now work on gadgets too: `EVT_ROW_HOLD`, value 0, the place from
`ui_form_hold_point`); the menu is `launcher_app_options()` (launcher_pkg.c): Info (an
alert: built in, or version, author, Lua/native, size, app interface version, and
category), Category... (the Category dialog for that app alone), Settings... (when it has
a page), Delete... (card apps, App > Delete App's confirmation) and the Stop item.
`os_app_t` gained `bg_label()` / `bg_stop()`: GPS "Stop Recording" (`gps_record_stop`),
Mail "Stop Checking" (while a check runs, `mail_cancel`), Messages "Turn Off Cellular"
(the modem kept on, `cell_set_on(false)`), Weather "Turn Off Alert Checks"
(`wxwatch_set_enabled(false)`); the Mesh radio has no switch of its own, so none. The
Stop item asks first. Beam is still to decide. Test: `tests/ui/launcherhold.txt`.

## 2026-12-09 — Macros: the file format agreed, and built

The user agreed the proposed format ("I like all of your suggestions on this just now.
Make it so"): one plain-text file per macro in the card's `PDA/macros/<name>.txt`, one
step a line, `#` starting a comment outside quotes:

```
almanac-macro 1
name Shopping memo
app memo  # Memo Pad
in memo "Memo Pad"
control 3  # New
in memo "New Memo"
type "Shopping\nmilk"
control 3  # Done
menu "Record" "Delete Memo..."
row 1 0 0
key home
pen 30,220 30,220
wait 1500
```

`app` opens an app by name; `in` checks the app and the screen's title (titles with
digits in them, a date or "Memo 1 of 2", are not compared); `control` taps a control by
id (a field gets the cursor at its end instead); `row` chooses a list or table row (a
table's column after it), or a row of the popup list open; `type` is text (`\n`, `\t`,
`\b`, `\"`, `\\`); `menu` is a menu item by its menu and label; `key` a button; `pen` a
raw stroke; `wait` milliseconds, used only when "Play at recorded speed" is on (at most
10 s). A comment after a step is its note: the recorder writes a control's label, a
list row's text or an app's title there, and the Macros app shows "Tap New" with it.
Lines are read and written by `os/macro_fmt.c` (`tests/unit/test_macro.c`).

Built in the simulator as planned. `os/macro.c` hears every event first in
`os_sys_handle()` (the OS loop's and every dialog's). Recording keeps steps by meaning:
a tap that stayed still on a button, push button, check box, popup trigger, field or
selector becomes `control`, one on a list or table row `row`; anything else (gadgets,
sliders, tabs, a drag, an alert's buttons) a raw `pen`. Menu choices come through a hook
in `ui/edit.c` (the menu bar and command letters alike), popup lists' choices through a
hook in `ui_popup_list`, and the button or launcher tap that opened an app is replaced by
`app`. Typing is gathered into one `type` until something else happens. Nothing is
recorded in Security, on the lock screen (`OS_APP_LOCKED`) or while a password field
shows. To know the screen, the UI keeps a stack of the forms showing
(`ui_form_active()`); dialogs with forms of their own call `ui_form_closed()` before
returning, so nothing points at a dialog that is gone.

Playback (`macro_play`) checks every line first, then takes one step each time the event
queue has emptied (one `EVT_MACRO` token, put back while other events wait), posting
taps marked as its own (`evt_t.pad`). A real tap, key or character stops it with a
message; a step that finds another app or screen, or no such control, row or menu item,
stops it and says which line. While a password field shows it waits for the user, then
goes on. Timed waits use the OS loop's timeout, not a busy wait. At most 2,000 steps a
run; the file at most 32 KB (`hal_macro_area()`, PSRAM).

The app (`apps/macros`, Utilities): the list, Run, Record (an alert explains, then the
launcher with a Stop mark on the writing area's divider; Stop asks for the name), Steps
(the steps in words, one can be deleted), and on holding a macro, or in its menu,
Rename... and Delete.... "Play at recorded speed" is kept until a restart only (the
settings store is nearly full). Not yet: holding is not recorded as a hold (a row menu
opened by holding replays as a tap), a step's note is not shown for tables and popups,
and the later ideas (timed runs, a hardware button, the shell, a `pda.h` call). Tests:
`tests/unit/test_macro.c`, `tests/ui/macros.txt`; adding the icon moved the launcher's
grid in other tests' pictures, and `launcherhold.txt` now holds Macros where it held
Memo Pad.

## 2026-12-09 — Beaming card apps from the launcher

The open question from the launcher's plan, answered by the user: add **Beam...** to a
card app's hold menu. The user chose, from the proposals:

- **Format:** a new beam kind `app` (`PDA-BEAM 1` stays: older receivers refuse an unknown
  kind with a message), with `id:` and `version:` header lines, and our own plain file
  list as the body: `file: <path> <length>`, the bytes, a newline, for each file
  (docs/beam.md). Not a ZIP.
- **Size:** beams up to **256 KB** (8 KB before), both beam buffers in PSRAM: Bluetooth's
  moved out of SRAM (static SRAM about 8 KB smaller), infrared's grew; 512 KB of PSRAM in
  all, which the 8 MB build has room for. Phone link messages keep their 8 KB limit
  (`HAL_BT_LINK_MAX`). Infrared chunk numbers count on past 255 (the link was already
  stop-and-wait, comparing them modulo 256).
- **Already installed:** ask, showing both versions; the app's data in
  `PDA/appdata/<id>/` is kept. A damaged package is refused before asking.

Built in the simulator: `os/beam_app.c` (pack, check, unpack, install by way of
`PDA/apps/.incoming`, the old copy moved aside until the new one is in place),
`beam_send_app`/`beam_build_app`, `beam_incoming()`, `pkg_remove_tree()`, the launcher's
Beam... (card apps only, before Delete...), and `bt receive app ID VERSION FOLDER` in the
simulator's scripts. Data never travels; hidden files are not sent. Tests:
`tests/unit/test_beam.c` (the header, the body's rules, a pack/unpack round trip),
`tests/ui/beamapp.txt`; `launcherhold.txt`'s card-app menu gained the item.

## 2026-12-09 — The network API for card apps (pda.h revision 29)

Planned in item 10 (HTTPS GET/POST, headers, redirects, a size limit, gzip, per-app
cookies, `"net": true`). The user chose, from the proposals:

- **Calls start and an event follows** (not blocking with a dialog): `pda_http_request`
  returns an id at once, `PDA_EVT_NET` with `PDA_NET_DONE` brings the answer; Lua
  `pda.fetch` and the `fetched(id, answer)` callback. Up to 4 at once per app.
- **A connections API too**, for Gemini (the text browser) and later protocols:
  `pda_net_open/write/read/close`, Lua `pda.connect/send/receive/disconnect` and the
  `net(id, what, error)` callback. The OS still checks certificates; for services that
  sign their own (Gemini) `PDA_NET_F_TOFU` trusts the first one per host:port and refuses
  a different one (`PDA_NET_E_CERT_CHANGED`) until the app calls `pda_net_forget_cert`
  after asking the user. A certificate from a trusted authority always passes and
  replaces the kept one.
- **Manifest and a question:** `"net": true` is required, and the first use asks "Let
  ... use the network?"; the answer is kept in `/flash/netperm.txt`, changed from the
  launcher's Info (Allow / Block Network), forgotten when the app is deleted.
- **http:// as well as https://** (old and text-friendly sites); https must still have a
  trusted certificate.

Choices made while building it: answers up to 256 KB by default, 1 MB at most; request
bodies up to 256 KB; 5 redirects; the app's headers only to the host first asked (a
redirect elsewhere drops them, so an Authorization never leaks); a 303, or a 301/302
after a POST, becomes a GET; cookies per app, the lasting ones kept as `.cookies` in the
app's data folder; gzip asked for and unpacked unless `PDA_HTTP_F_RAW`; everything on the
app heap and closed when the app stops; nothing in the background. Static SRAM +1 KB.
`HAL_NET_TLS_ANY` and `hal_net_cert()` are new in the HAL (board: an mbedTLS verify
callback, untested on hardware). Design: `docs/network.md`; example
`sdk/examples/fetch.pda` (web pages, a form, Gemini with links); guide chapter "The
network"; the simulator's `.test` servers (`sim/web_fake.c`); tests
`tests/unit/test_cookie.c` (cookies, gzip, header rules), `tests/unit/test_http.c`
(addresses, redirects, request text, HEAD, a growing body), `tests/ui/network.txt`.

## 2026-12-09 — Documents saved for other apps (pda.h revision 30)

Card apps write only in their own folder, so the Browser could not save a page for
Reader. The user chose a new call, added-only (revision 30), over keeping saved pages
inside the Browser or leaving saving out: `pda_save_document(kind, title, ext, data,
len, saved, cap)`, Lua `pda.save_document("book", title, text, [ext])`. The one kind so
far is `PDA_DOC_BOOK` (the card's `PDA/books/`, `.md` or `.txt`, up to 1 MB). The OS
makes the file name from the title (characters FAT cannot hold and control characters
become `-`, runs of spaces one space, no leading dots, 63 bytes cut at a whole UTF-8
character, "Untitled" if nothing is left) and adds " 2" ... " 99" when the name is
taken: it never replaces a file. No manifest key or question: the app writes only new
files, where the user will see them. Fetch's Page ▸ Save for Reader shows it;
`tests/unit/test_doc.c`, `tests/ui/savedoc.txt`. More kinds (memos, say) can come later
as new values.

## 2026-12-09 — The built-in apps' records for card apps (pda.h revision 31)

CalDAV/CardDAV sync was next, but card apps could only read summaries of Date Book and
To Do. Asked whether to build sync into the OS (like Mail) or give card apps an API, the
user chose the API, with the sync app in Rust in `../Almanac-Apps`. Revision 31,
added-only: `pda_records(kind, out, max)`, `pda_record_get(kind, id, out, cap)`,
`pda_record_put(kind, text, len, id_out, cap)`, `pda_record_delete(kind, id)`; Lua
`pda.records`, `pda.record`, `pda.put_record`, `pda.delete_record`. Choices made with it:

- **Whole records in the files' own formats**, found by the stable IDs of 2026-11-22
  (`os/recid.h`): an event is an iCalendar object (its VTIMEZONE, the VEVENT and the moved
  dates of its series), a contact one vCard, a to-do its JSON object. These are what
  CalDAV and CardDAV carry (to-dos become VTODOs in the app), and they go in through the
  apps' beaming import, so lines the device doesn't use (ATTENDEE, PHOTO, X-...) survive
  a round trip. Replacing is delete, save, add: a replaced record moves to the end of
  its file.
- **A checksum per record** (FNV-1a of its text, `sum`) beside the change time: many
  events from computers carry no LAST-MODIFIED, and a sync app needs to see changes made
  anywhere, the way a server's ETag works.
- **Permission like the network:** the manifest's `"records": true`, then one question
  ("Let ... read and change your calendar, contacts and to-dos? It could send them
  elsewhere."), kept in `/flash/recperm.txt`, changed in the launcher's Info (Block /
  Allow Records), forgotten when the app is deleted.
- **Private records** are listed (so a sync app does not take a missing one as deleted)
  but, while private records are hidden or masked, flagged locked and refused
  (PDA_E_DENIED), like Find. Memos are left out (they are files, not records, and
  CalDAV/CardDAV do not carry them).
- Each call loads the app's database above an app-heap mark and releases it (as the
  summaries do); changes are saved at once and re-arm the Date Book's alarm.

`os/pda_records.c`; `tests/ui/records.txt` (its test app `tests/ui/records/rectest.pda`).

## 2026-12-09 — Offline Maps: vector maps made on a computer; reading the card's maps and tracks (pda.h revision 32)

Offline Maps is the next card app. OpenStreetMap's own tile servers forbid bulk
downloading, so asked where the map data should come from, the user chose **vector maps
made on a computer**: a tool in `../Almanac-Apps` turns an OpenStreetMap extract into our
own compact file, and the device draws roads, water, parks and names itself (sharp on the
1-bit screen, street names searchable). First version (user's choice): the map with pan
and zoom, the GPS position, the GPS app's tracks, places and search, and measuring.

Card apps could only read whole files from their own folder, too little for maps of many
megabytes and with no way to the tracks. Asked about the API's shape, the user chose
**shared folders**. Revision 32, added-only: `pda_doc_list(kind, index, name, cap)`,
`pda_doc_size(kind, name)`, `pda_doc_read(kind, name, offset, buf, cap)` for
`PDA_DOC_BOOK`, `PDA_DOC_MAP` (`PDA/maps/`, new) and `PDA_DOC_TRACK` (`PDA/tracks/`), read
only, a folder's own files (no hidden files, subfolders or names with a folder in them);
and `pda_file_read_at` for the app's own files. Lua: `pda.documents`,
`pda.document_size`, `pda.read_document`, and `pda.read(name, offset, length)`.
Tracks are where the user has been: the manifest's `"tracks": true`, one question ("Let
... read your GPS tracks?"), kept in `/flash/trackperm.txt`, changed in the launcher's
Info and forgotten when the app is deleted. The Info now lists every permission an app
has; with three, its button is Change..., a list of Allow/Block choices.

`os/pda_docread.c`; `tests/ui/docread.txt` (its test app `tests/ui/docread/doctest.pda`).

## 2026-12-10 — Clock timers: Timers, Watch and Focus in the Clock; a timer alarm slot; /flash/timers.json

Item 10's first built-in: the Clock gains timers instead of a new app (the user's plan,
2026-12-08). A bar of push buttons in the Clock's title row switches between **Clock**
(time, date, daily alarm), **Timers** (up to 8 named countdowns, each started, paused and
reset on its own; New and Edit with a name and the duration picker), **Watch** (a
stopwatch with up to 20 laps, newest first) and **Focus** (work and break phases of set
lengths taking turns until stopped, with the rounds done). The Clock reopens on the view
last used.

- Timers and focus keep going with the Clock closed and the device off: their ends are
  UTC seconds and a third system alarm slot, `ALARM_TIMER`, wakes the device for the
  earliest (re-armed at boot, kept through turning off in the resume record, which grows
  to about 192 of its 256 bytes). Its alert is titled "Timer" and has only OK: there is
  nothing to snooze, and a snoozed slot would have left the timer unfinished. A missed
  one goes to the notification list as "Timer done".
- What is due is worked out at the time the slot was armed for, not when the alert is
  answered, so a timer that ends while another's alert is showing rings next.
- After a focus phase rings, the next starts by itself from the end of the last (from
  the alert's time if the device was off for longer than a phase).
- The stopwatch counts milliseconds while the OS runs and the RTC's whole seconds
  across turning off; its display redraws ten times a second only while it is running
  and on screen (timers and focus: once a second), never otherwise.
- The state is an OS file like `/flash/notify.json`, not user data:
  `/flash/timers.json` = `{"timers":[{"name","secs","end","left"}...],
  "focus":{"work","break","phase","end","rounds"}, "watch":{"on","acc","rtc","laps"}}`.

`apps/clock/clock_timer.c` (no drawing; `tests/unit/test_clock_timer.c`),
`apps/clock/clock_views.c`; `tests/ui/clocktimers.txt`, `tests/ui/clockwatch.txt`.

## 2026-12-10 — Calculator modes: Sci, RPN and Prog beside Basic

Item 10's second built-in. A bar in the Calculator's title row switches between four
modes; Basic keeps its keypad and behaviour exactly (immediate execution, memory in
`calc.mem`).

- **Sci** types the whole expression and works it out on "=": precedence, brackets
  (missing ones closed), implicit multiplication (2pi), unary minus, `!` and `%`, sin cos
  tan and their inverses, ln, log, square root, e^x, 10^x, x^2, x^y, 1/x, pi, e, Ans and an
  exponent key. A preview of the value shows while typing. Degrees by default (Deg/Rad
  key). After "=", a digit starts again and an operator goes on from Ans. Our own
  recursive-descent evaluator; ASCII names (sqrt, pi) because the fonts draw ASCII only.
- **RPN** is a four-level stack (X Y Z T, T copied down), Enter, x<>y, roll down, CLx,
  LastX, backspace that drops X when not typing, y^x, and % that keeps Y.
- **Prog** works on whole numbers of 8, 16, 32 or 64 bits in hex, decimal, octal or
  binary (only the base's digits usable), showing all four; decimal is signed (two's
  complement), the others show the bits. AND OR XOR NOT, shifts, rotates, MOD, +/-. All
  clear is AC there, since C is a digit.
- The mode and each mode's state last while the device is on, not across a restart (no
  new settings key; the store holds 64).

`apps/calc/calc_modes.c` (no drawing; `tests/unit/test_calc.c`), `apps/calc/calc.c`;
`tests/ui/calcmodes.txt`.

## 2026-12-10 — Terminal's local shell behaves like fish

Item 10's last built-in (user, 2026-12-08). Our own code following fish's behaviour;
fish is GPL-2.0 and none of its code or text is used (CLAUDE.md §9).

- **While typing:** an earlier command (or the only command a start can be) suggested
  faint after the cursor, taken with → / Ctrl-F / End; Tab completing commands, options
  and paths with a list when several match; known commands green, unknown ones red and
  underlined. The emulator gained SGR 2 (faint), shown as a dotted underline (blue in
  colour), because the terminal fonts' one-pixel strokes do not survive half-toning.
- **The language** is a subset of fish's: list variables with indexes and ranges, the
  product of words and lists, `(command)` and `"$(command)"`, `if`/`else if`/`else`,
  `while`, `for ... in`, `begin`, `function` with `$argv` and `set -l`, `and`/`or`/`not`,
  `&&`/`||`, pipes between the shell's own commands (blocks may take a pipe's text:
  `cat f | while read l ...`), `> FILE` and `>> FILE`, wildcards, and commands `set test
  math count seq string read grep wc sort head tail source functions`. `math` is our own
  evaluator (`%` is the remainder, `x` multiplies), not the Calculator's.
- **Scripts** are plain text files: a path, a `.fish` name, or `/PDA/scripts/NAME.fish` run
  by name. A script has its own variables; `source` shares the caller's.
- **Limits** because the shell runs in the UI task: 100,000 commands a line typed, 12
  nested calls, 16 KB through a pipe, 16 KB scripts. Its memory (~185 KB) is on the app
  heap, so static SRAM is unchanged but for 24 bytes.

`apps/terminal/term_lang.c` (`tests/unit/test_tshell.c`), `term_shell.c`, `os/vt.c`;
`tests/ui/termfish.txt`; `docs/terminal.md` "Local command line".

## 2026-12-10 — Unicode and languages: Latin first, a ranked language list, string files

User's request: Unicode and multi-language support; apps read the system language and
show theirs; apps list their languages in the manifest for a later app store. User's
choices: Latin letters first (Greek and Cyrillic next; right-to-left and Chinese,
Japanese, Korean later); apps first with the OS's own text ready to translate later; the
OS reads apps' text from per-language string files as well as giving them the language;
a ranked list of up to four languages in Settings.

- Text is UTF-8 everywhere; lengths stay in bytes; nothing cuts inside a character.
- Fonts stay our own bitmaps; accented letters are built by `tools/fontconv.py` from
  drawn marks without changing line spacing; missing letters fall back to the letter
  without accents, then a box.
- One settings key `lang` (BCP 47 tags, `de-CH,de,en`); manifest keys `"languages"` (the
  first is the app's default) and `"names"`; `pda.h` revision 33 `pda_language`,
  `pda_app_language`, `pda_tr`; string files `lang/<tag>.txt` in the package.

Design and stages: `docs/unicode.md`.

## 2026-12-10 — Maps and Dictionary files in UTF-8; Greek and Cyrillic keyboard pages

The user approved moving the card apps' own files to UTF-8 and adding keyboard pages
for the alphabets the fonts draw.

- `../Almanac-Apps`: map files version 2 (`tools/mkmap.py`, `crates/omap`) and
  dictionary files version 2 (`tools/mkdict.py`, `crates/dict`) store names and text in
  UTF-8 (NFC). The apps still read version 1. Dictionary keys drop Latin accents and
  are lower case by Unicode's rules, made the same way by the tool and the crate.
- Keyboard: Greek and Cyrillic pages reached from the "àé" page (its « » keys gave way;
  holding `,` or `"` still gives them). The Cyrillic page has twelve keys a row. The
  other Cyrillic languages' letters come from holding the nearest Russian letter. "abc"
  opens the letters page used last. Details: `docs/unicode.md` "Typing".

## 2026-12-10 — Greek and Cyrillic handwriting strokes

The user asked for strokes for the languages Settings can choose, unless they cost too
much memory. They cost about 4.8 KB of flash and 8 bytes of SRAM (templates are path
strings in flash), so all of them were made.

- One alphabet at a time: Latin, Greek or Cyrillic (`ui_stroke_set_alphabet`). The
  writing area offers the alphabets of the user's languages, the first language's first,
  with Latin always; a box at the top of the letters half switches. One set at a time
  keeps look-alike letters (Latin p, Cyrillic р, Greek ρ) from competing.
- Our own shapes, each like the handwritten lowercase letter, not taken from any other
  device's stroke set (§9). Cyrillic look-alikes of Latin letters share their strokes.
  Letters with marks come from the accent strokes and the "more" stroke, as in Latin.
- The accent table (`ui/accent.c`) takes UTF-8 base letters now, so the AltGr dead keys
  also give ά, ё, ї.

## 2026-12-10 — Word suggestions and spelling correction

The user asked whether a spelling suggestion / autocorrect feature with separate switches
was a good idea, then: "write the plan in docs first, then make it so". The plan and what
was built are `docs/words.md`.

- **Two switches, one key.** Suggest words (on), Correct spelling (off), Learn new words
  (on), kept as bits of one setting `words` (default 5), because the settings store
  holds 64 keys. The page is Settings ▸ Options ▸ Words... and Language's Words...
  (Settings had no room for another row).
- **English built in from SCOWL** 2020.12.07, sizes 10-50, 73,639 words in our own
  `ALWRD` format (544 KB of flash, read in place; flash has room: 16 MB, firmware now
  2.86 MB). Other languages: `.words` files on the card, read into a PSRAM area (1 MB on
  8 MB boards, 2 MB on 16 MB). No corrections without a list for the first language.
- **Suggestions shown highlighted** like suggestion fields, not with the planned dotted
  underline (it merged with the dotted line under plain fields); only at the end of a
  line; never for a word already known (SCOWL's coarse ranks offered "Hid" for "Hi").
- **A word with its accents left off is known** ("cafe"), a capital is not ("paris" →
  "Paris"). Backspace right after a correction undoes it and learns the word.
- **Off where words are not words:** `ui_field_t.no_words`, `pda_ctl_set_words` (`pda.h`
  revision 34, Lua `words = false`), set in Mail's address and account fields, the
  Terminal's host editor, Address's names/numbers/e-mail/Zip/Look Up, the Wi-Fi password
  and the weather key.
- **Handwriting:** when the runner-up letter scores within 0.02 and only it keeps the
  word a word's beginning, it is typed (`ui_stroke_recognize_alts`).
- Existing screenshots changed where tests type part of a word (suggestions now show):
  accents, keyboard, writing, writealpha, and the Settings and Language pages (Words...).

## 2026-12-10: Text-view markup and big files (pda.h revisions 35 and 36)

Approved by the user for the Bible card app (`../Almanac-Apps/docs/bible.md`).

- **Revision 35, markup only (no new functions):** `: `, `:: `, `::: ` lines indented one
  to three steps of 12 pixels with their wrapped lines hanging a step further (poetry);
  a line ending in a lone `\` breaks the line inside its block; spans `{x|...}` closed by
  `}` or the line's end, up to four nested: `r` the emphasis colour (red on colour
  screens, plain in mono: it is meaning that a mono screen can lose), `s` small raised
  text (verse numbers), `1`-`3` marks (yellow, green, cyan behind the text; in mono an
  underline, a box and a dotted underline). Other letters make spans that change
  nothing, so later revisions can add some. Older systems show the marks as typed:
  apps check the revision.
- **Revision 36:** `pda_file_append`, `pda_file_write_at` (no gaps: offset at most the
  size) and `pda_file_rename` (replaces the target). Unlike `pda_file_write` they are not
  power-safe; the pattern is a working name renamed into place when complete. Lua
  `pda.append`, `pda.write_at`, `pda.rename`. Example and test: `sdk/examples/verses.pda`,
  `tests/ui/richmarks.txt`; the file calls in `tests/unit/test_lua.c`.

## 2026-12-10: Running at the device's speed (simulator and Studio)

The user asked for the simulator and Almanac Studio to run apps at the device's real
speed, allowing for later, faster devices with other specs. Done as device profiles
(`sim/speed.c`, `docs/speed.md`): the OS thread's processor time between waits is
stretched by the ratio of `os/bench.c`'s score here to the device's, and the display bus,
card and flash add their times (interactive: sleeps; headless: the virtual clock).
Built in: `pc`, `picoplus2w`, `rev0`, `rev1`; a profile file describes any other device.
The RP2350's score is an estimate (from this PC's clock) until the firmware's new console
command `bench` runs on a board. Not an instruction-level emulator: much simpler, works
for C, Rust and Lua apps alike, and good enough to show what drags.

## 2026-12-10: The app store

Asked of the user over two rounds (plan: `docs/store.md`):
- **Our own web server**, online eventually, with a **website** to browse on a computer;
  the device pulls the catalog and checks for updates there. **Other sources** can be
  added: other people's servers and sites, and GitHub repositories (static files made by
  `almanac-store build`).
- **Signed catalogs** (Ed25519, our own verifier). The official key is built in, added
  sources' keys are pinned when added, and each package's SHA-256 is in the signed index.
- **Open publishing, free only:** an app goes live once the automatic checks pass, with
  no review. Paid apps and plugins (for apps, the OS, Studio, Desktop) come later; the
  catalog has `kind`, `for` and `price` for them.
- **One-file `.pda` zip packages** (file format approved: the folder's files at the zip's
  root, nothing outside it, 4 MB unpacked at most; unpacked to a temporary folder and
  swapped in), and a **Store app built into the firmware**.
- The server in **Rust**, in the new repository `../Almanac-Store`.
- **Where an app came from is on the card** (user, 2026-12-10: "Fix the 'Replace' to now
  be 'Update' ... via writing a small file on the card"): `PDA/apps/.origins.json`,
  `{"origins": {"<app id>": "<source url>"}}`, written by the device's Store and by
  Almanac Desktop through the same `os/store.c`, so an app Desktop installed from a
  source is offered as an update from it on the device, and the other way round. It was
  in `/flash/store.json` before (read from there while a card has no file, and moved at
  the next save); the sources stay on flash. A hidden name beside the apps: the launcher
  and Files skip it. Installing a package by hand (Desktop's Apps on Card) or deleting an
  app forgets its source.
- **Store pages like Ubuntu Software / the OpenStore** (user, 2026-12-10): an app's page
  shows its size, permissions, description and what's new (shown on a tap), and lets the
  user choose the version and, with two or more sources having it, the source. A
  Updates tab updates all apps or one. Answers to the questions asked: what's new is its
  own field per version (the website's form, Studio, the API's `changes`,
  `<id>.changes.md`); every version is listed in the app's page (checked through
  `page_sha256`), the newest 20; three tabs, Apps / Installed / Updates; Desktop gets the
  same in this round. Page format in `docs/store.md`.

## 2026-12-11: Forms for C, Lua and Rust apps (Almanac Studio)

- **User's choice** (of: a design file plus generated code, or generated code only): a
  **design file plus code**. `forms/<name>.form` is JSON written by Studio and read by
  Studio only; it is **never installed** (Studio's package lists skip it), so the device
  and `pda.h` don't change. Saving a form writes the project language's code: Lua
  `forms/<name>.lua` (as before, 2026-11-26), C `src/forms/<name>.c` + `.h`, Rust
  `src/forms/<name>.rs`. The C and Rust code makes the same calls, in the same order, as
  the Lua binding makes for the Lua module (Studio's `test_formcode` compares the
  screens). Lua forms made before keep working and gain a `.form` when saved.
- **Handlers for all three (user's choice):** each control kind's event calls a handler
  the app writes, through a dispatcher in the generated code: Lua `form.control(app, id,
  value, col)` calls `app.<handler>(value, col)`; C `<form>_form_control(id, value)` calls
  `on_<handler>(...)` (weak empty ones in the generated file); Rust
  `forms::<form>::control(app, id, value)` calls a method of the trait
  `forms::<form>::Events` (empty defaults). Names default to `<control>_<verb>`
  (tapped, changed, chosen, finished, drawn, linked, zoomed) and can be changed per
  control. The design file's format: `{"almanac-studio-form": 1, "title", "controls":
  [{kind, name, id, x, y, w, h, follow_x, follow_y, tabs, tab, pane, split, side,
  handler, props}], "preview"}`; a newer version number is refused.

## 2026-12-11: A faster chip for the final device; Rev 0 stays the test board

- The user found the RP2350 at the simulator's device speed too slow. Most of it was the
  simulator (fixed the same day, `docs/speed.md`), but a faster chip for the final board is
  now open. **Which one is not decided.** Compared in `docs/speed.md`; The user marked
  the Alif Ensemble E3 as a possible option and asked for something near the RP2350B's price:
  the **ESP32-S31** is the best option so far (agreed with the user the same day; not
  final), then SiFli's SF32LB56. **Ruled out** (user): Pine64's Ox64 / "Ox128"
  and its BL808 chip: too much current awake, three unlike cores, no source for the chip
  (`docs/speed.md`); not to be considered again.
- **Whatever is chosen, Rev 0 (the Pico Plus 2 W carrier) is kept for testing** (user):
  display, touch, buttons, radio, modules and the apps are checked on it, even though it is
  too slow for the final device. So the OS must keep building for the RP2350, and the chip's
  own code stays in `firmware/board/`.
- **The final board is ordered with all or most parts already soldered** (user), so BGA and
  other packages that can't be soldered by hand are no reason against a chip.
- Before choosing: run `bench` and the apps on Rev 0, then on the candidate's development
  board.

## 2026-12-11: plugins for Almanac Studio in the app store

The store's catalog had room for them since 2026-12-10 (`"kind": "plugin"`). Settled while
building it (`docs/store.md`, "Plugins for Almanac Studio"):

- One catalog, one page format and one set of ids for apps and plugins. Devices already
  skip the plugins.
- The package is a plain ZIP with the plugin's folder, not a `.pda`. Studio's users only
  ever see folders (user's choice).
- A plugin's summary and description are its own `description` and `README.md`: no notes to
  write twice.
- Updates come only from the store the plugin came from, as for apps. Studio fetches the
  stores' lists only when Manage Plugins is opened, never by itself at start.

## 2026-12-11: other devices, features, and more speed from the RP2350B (direction)

Asked for by the user; the plan and its open questions are in `docs/porting.md`:

- The OS will be open source and easy to move to other chips and devices.
- A device declares the parts it has, including those that only come as modules today. Apps ask
  the OS for a feature and use it from a built-in part or a module, whichever is there.
- The second core takes over more work if its present work doesn't suffer much, and the chip is
  overclocked only while that is needed.
- The RP2350's four cores can't run at once: each of its two sockets takes an Arm or a RISC-V
  core, and the other is held in reset (data sheet 3.9).

## 2026-12-12: features from a built-in part or a module (pda.h revision 37)

- The user's answers to `docs/porting.md`'s questions: the module is used when both are there,
  unless the user chose the built-in part in Settings; an app whose needed feature is missing
  still opens and the OS says what to plug in (the Store shows it before installing);
  overclocking is automatic with a "Save battery" setting; as few device requirements as possible.
- Added only: `pda_feature`, `PDA_FEAT_*`, `PDA_HERE_*`, `PDA_EVT_FEATURE`, the manifest's `"uses"`;
  Lua `pda.feature` and the `feature(name, where)` callback. Settings ▸ Options ▸ Parts.
- A module that brings what the app on the screen uses no longer opens its own app over it.

## 2026-12-12: licences

- The user wants forks to stay open, so not MIT except for the chip drivers: **GPL-3.0-or-later**
  for the OS, Desktop, Studio, the Rust SDK and the Apps, **AGPL-3.0-or-later** for the Store (a
  changed store run as a service must offer its source too).
- `EXCEPTIONS.md` adds two permissions under the GPL's section 7: linking with BTstack and
  cyw43-driver (plain GPL conflicts with both), and any licence for apps and plugins made with
  the SDK, which also covers the SDK's templates and examples they start from.
- Rust SDK, Apps and Store copies published earlier stay MIT for who has them.

## 2026-12-12: only the user's own fingerprint reader is trusted

- Any plugged-in reader could unlock the device with a stranger's finger. Asked for by the user:
  adding the first finger now writes a random secret into the reader's notepad, checked when the
  reader starts and before every match counts; its hash is the setting `fp.pair`. Fingers the
  device did not add are ignored. Limits in `docs/fingerprint.md` ("Whose reader is it?").
- Not used: the reader's own password (SetPwd). It is sent in plain text to whatever is plugged
  in, and losing it would make the reader useless for good.

## 2026-12-12: three layers: chips, parts, devices

- `firmware/board/` is gone. The chip's code is in `port/rp2350/`, the parts in `drivers/`, the wiring
  in `devices/<name>/` (no pin number changed), what every chip shares in `port/common/`. The guide
  is `docs/porting.md`.
- **`hal/port.h`** is new: all a port to another chip must write, with a version number
  (`HAL_VERSION`). The parts use only it, so they need no SDK.
- A device is a list of parts in CMake rather than a header of `#define`s as first sketched: the
  build must know the list anyway to pick files, and what isn't listed isn't linked at all (a
  device without a radio is 0.9 MB smaller).
- Rev 1's folder is a draft with Rev 0's pins until its schematic exists, and its chip is open.
- The parts and the whole firmware now run in tests on a PC with simulated chips
  (`tests/port/`). Moving the code this way showed two faults that only a fully fitted board
  would have met, both fixed: pin interrupts were switched on for whichever core a task happened
  to run on, while only core 0 handles them (pen and buttons could have gone dead), and the SDK
  allowed 4 shared interrupt handlers where a full board needs 8 or more (it would have stopped
  with an assert).
- `port check` (`os/portcheck.c`): the console's `check`, and Check in the Hardware Test app.

## 2026-12-12: Studio's AI panel and provider plugins

Built as agreed 2026-12-11 (Studio's `docs/ai.md`); these came up on the way:

- **A provider is plain Lua**, not a helper program: `studio.http` gained `stream`, a longer
  `timeout` and `stop`, so an AI plugin needs only `net`, not the right to run programs.
- **`net.local`**, a new permission, for `http://localhost`. The plugin for models on the user's own
  computer has it and not `net`, so it can't send anything out.
- **The example for a cloud service names no company.** It speaks "chat completions", which
  many services and most local model programs offer, at an address the user gives.
- Keys: the system's password store through `secret-tool` on Linux. Windows and macOS have
  none in Studio yet; a plugin is told so and keeps the key until Studio closes. A plugin
  being made has its own keys, so a copied project can't read an installed plugin's.
- **`.aiignore`** and hidden files hold for every AI, the panel's and MCP programs.
- A conversation is about one project and isn't saved.

## 2026-12-12: Porting made easier, and a trial port

User: "making porting easier, and better"; the list below was agreed the same day. What needs a
decision is in `docs/suggestions.md`, not built.

- **The parts describe themselves.** What a part needs in `pins.h` is a list in its file's first
  comment, and what a chip's pins can do is `port/<chip>/pins.json`. `tools/device.py` (`new`,
  `check`, `show`, `run`, `parts`) only reads these, so a new part or chip needs no change in it. A
  test keeps the lists and the code the same.
- **A part reserves its own I2C address** (`drv_i2c_there`, `hal_exp_i2c_own`); the fixed list in
  `os/exp.c` is gone. On Rev 0 the refused addresses are the same as before.
- **The simulator takes any panel** from 240 x 240 to 480 x 800: `--panel 320x480`.
- **Trial port to the ESP32-S3** (`firmware/port/esp32s3/`), because its SDK is on this PC and the
  ESP32-S31 isn't in that SDK yet. It compiles and links; what it taught is in `docs/porting.md`.
  It chooses nothing for the final board.
- **`docs/first-port.md`**: a first device step by step.
- The shared file code tries again for a second when Windows says a file is in use (found by
  Almanac Desktop's tests on Windows), and `.gitattributes` stops Windows from changing line endings,
  which broke the signed test stores.

## 2026-12-12: The OS made faster on any chip

User: "making the OS more efficient to try and speed up it's running on whatever chip we may
use". Figures and how to measure: `docs/speed.md`.

- **Only shared code and parts changed**, nothing for one chip, as the chip isn't chosen.
- **One change to Lua's own source** (`lvm.c`, marked ALMANAC): the interpreter counts loop turns
  and calls for the watchdog. A count hook, Lua's own way, slows every instruction. A runaway app
  is still stopped after 5 seconds; code that neither loops nor calls can't run away.
- **The display's frame has its own 10 KB of SRAM** (not PSRAM: the bus must never wait for it)
  and a small task, because the panel's select line has to drop as soon as a frame ends.
- `hal_lcd_info_t.turned` is new. Ports have nothing to do for it, so `HAL_VERSION` stays 1.
- Password checks stay slow on purpose.

## 2026-12-12: The suggestions gone over: what will be built

User, about the list in the three `docs/suggestions.md` files: "all your suggestions sound perfect.
Please do them". Taken as the advice given with each:

- **Now, in this order:** sound and vibration (below); wake lines active low on new boards
  (`docs/power.md`); the words about I2C addresses in `pda.h`; Studio's starter projects (a list with
  records, a form; then a drawing or game); Studio asking GitHub for a newer version once a week,
  after asking the user at first start; Desktop's View ▸ Hide Private Records, no password.
- **Then:** parts for common color screens (two new public driver repositories); downloads to install
  for Studio and Desktop, unsigned at first, said on the page; Desktop's week view with dated
  to-dos; Desktop showing the card's books, sketches and photos.
- **Later, each with what it waits for:** Run on Device over USB (the board), Desktop offering to
  sync (USB sync tried on the board), native apps on other processors (the final chip), a page of
  devices (a second device), Studio's project map, translations, Google/iCloud/CalDAV on the PC.

## 2026-12-12: Sound and vibration (pda.h revision 38)

- **Two parts**, `buzzer_pwm` and `vibrate_pin`, and one player for both (`port/common/tones.c`, a
  small task, so a ringing alarm keeps its rhythm while the OS draws). Nothing for a port to write.
- **The OS has three sounds** (`os/sounds.c`): a tick, a message, an alarm. The user chooses once for
  all of them in Settings ▸ Options ▸ Sounds: Off, Vibrate, Sound, Both (both at first). Ticks for
  taps are off at first. New settings: `sound.mode`, `sound.keys`, `sound.quiet`,
  `sound.quiet_from`, `sound.quiet_to`.
- **Quiet hours silence everything but alarms**, which the user set for that time on purpose.
- **Do Not Disturb** (user, same day: "a quick switch that turns off the sound and vibration until
  the switch is flipped back"): a bell in the launcher's title row; on, nothing is heard or felt,
  **alarms too**, until it is turned off. It survives a restart. A crossed-out bell on the silkscreen
  shows it in every app, and a tap on that turns it off. Also a check box in Settings ▸ Options ▸
  Sounds. Setting `sound.dnd`; the choice of sound or vibration and the quiet hours stay as they
  were. Alarms still open their window, and missed ones go to the notification list.
- **An alarm rings for at most 85 seconds**; the first tap or button silences it, and its window
  stays. Missed alarms go to the notification list as before.
- Alarms, timers, texts, mesh messages, weather alerts and new mail use them. Mail's own `alert`
  says only whether its alert is heard.
- **For apps: `pda_sound`**, not `pda_alert` as suggested: that name is the dialog's. `pda_beep` is
  heard at last. `pda_notify` stays silent; an app that wants a sound asks for it.
- The simulator plays them on the PC's speaker (the motor is a low hum) and logs them.
- Untested on hardware: loudness, the pitch the piezo is loudest at, and what the motor draws.

## 2026-12-12: Parts for common color screens

- **Two parts**, `lcd_mipi_spi` (ILI9341, ST7789, ILI9488 on SPI) and `touch_ft6x36` (FocalTech), on
  two new public MIT repositories of ours (`docs/display.md`). For people trying Almanac; our own
  device doesn't use them.
- **The display is only written to**, so like the Sharp part it says "can't be asked". Reading an
  identity over SPI differs from module to module, and many don't wire the pin.
- **`HAL_VERSION` 2:** an SPI bus may have no MISO pin (`PORT_NO_PIN`). All three ports have it.
- **The ILI9488 runs in its 8-color mode**, exactly the OS's palette: a sixth of the bytes of its
  usual format.
- A copy of the picture is kept in the big memory to find what changed (38 or 77 KB).
- Only the first finger is the pen; a second one counts once all have lifted.
- Not done: modules whose display, touch and card share one SPI bus, and XPT2046 touch.

## 2026-12-12: The OS repository is public

The user's word, once Almanac Desktop's downloads were ready: Desktop and Studio have this
code in them, and under the GPL whoever gets them must be able to get all the source. The whole
history was looked through first (no passwords, tokens, keys or private details). So anything
committed here is public at once: nothing personal, no data sheets, no keys, not even for a
moment. Building Desktop and Studio on GitHub needs no token any more.

## 2026-12-13: Index files are written later; Find's bug

Part of making the OS faster (`docs/speed.md`, "A full card"). No file format changed.

- **Index files** (`PDA/.index/`) of Address, Date Book and Messages are written from their copy in
  memory once the device has been idle for 1.5 s, and always before it turns off or hands the
  card to a computer. A power cut before that loses only the index: the next start reads the
  `.vcf` or `.ics` again, as after a change by a computer. The user's records are written at
  once, as before. Mail's index, which has no stamp to check it by, is still written at once.
- **`textnames.idx`** is new there: the names Messages found for its numbers, used until
  `contacts.vcf` changes. Private contacts are never in it.
- **Find found no contact** in an address book of more than 128 cards: the database had taken
  all the memory before Find asked for its own. Memory for a search is now taken first
  (`tests/ui/findmany.txt`). Anything that opens `addr_db` or `dbk_db` must do the same.

## 2026-12-13: All 20 new ideas, and apps for several kinds of processor

The user read the three `docs/suggestions.md` and said yes to all 20 ideas of 2026-12-13, and to
packages with code for several kinds of processor (Arm, RISC-V and others), so that devices made
later, by the user or by others, can run C and Rust apps. That settles what each idea said it needed
a yes for (files, folders, keys, buttons, levels). The order:

1. **OS:** the battery warning; type to find in long lists; packages for several processors; trash;
   backups on the device; repeating to-dos; birthdays; pictures of the screen; saving one record
   without the whole file.
2. **Studio:** speed figures in an app's tests and Fill the Card, the first-app lesson, going back to
   an earlier moment.
3. **Desktop:** contact clean-up, printing (with the week view agreed before), what changed by day.
4. **Card apps:** Trips, Crossword, Time Sheet, Metronome (and Tuner), Transit.

The work agreed on 2026-12-12 (Studio's downloads, Desktop's week view, books and pictures) goes on
beside it. Releases, and paying for signing, are still asked about first.

## 2026-12-13: The battery running out

`os/lowbatt.c`: a notification at 15 %, a dialog at 5 %, and at 2 % the device stops the app (which
saves) and turns itself off, also when Auto-off is never or something would keep it awake; a GPS
track is closed and saved first. Being empty must last 70 s, longer than the time between two
readings, because the voltage dips under load. Woken while still empty it says so and goes off after
20 s; alarms still ring. From 5 % down, Mail and weather alerts no longer wake it. Nothing of this
on outside power or without a battery reading. The levels are provisional until the real cell is
measured. Untested on hardware.

## 2026-12-13: Native apps for several processors in one package

- **One file for each processor**, beside each other: `app.bin` stays Arm's (every package made so
  far is right as it is), `app.riscv32.bin` is 32-bit RISC-V's. The manifest doesn't change. A
  device reads only its own file, so the others cost room on the card and no memory. Not chosen:
  one file with all of them (older systems could not read it, and tools would have to take it apart).
- **RISC-V is RV32IMAC with the ilp32 calls**, which the RP2350's own RISC-V cores, the ESP32-C
  and -P series and, by its data, the ESP32-S31 can run. Nothing in `pda.h` passes a floating-point
  number by value, so a system built for a chip with floating-point registers can call such an app.
- The header's reserved word is now the machine. Files for other machines than Arm have format 2, so
  an older system refuses one that was renamed to `app.bin`.
- **Not possible yet: the ESP32-S3** (Xtensa). It writes code at one address and runs it at another,
  which the loader would have to know; nobody needs it now.
- The store's lists say which processors a native app has code for (`"machines"`, `docs/store.md`).
- **Checked without a RISC-V board:** a test app loaded by the OS's own loader at several addresses
  and run in a small interpreter (`tests/native/README.md`). Never run on a real RISC-V chip.
- Found on the way: a C app that used `snprintf` did not link for the device. The C library's
  memory functions now take the app's memory (`sdk/native/pda_libc.c`), so `malloc` works too.

## 2026-12-13: Trash

Deleted memos, contacts, events, to-dos, sketches, photos and recordings are kept 30 days in the
card's `PDA/trash/`, one file each in the record's own format (`apps/trash/trash.h`), and the
**Trash** app puts them back. Choices made while building it:

- **The time, kind and private mark are in the file's name**, so the list opens no file to know
  them, and a computer can read the folder too. A private record keeps its own mark inside as well;
  Security's Mask and Hide apply to the list.
- A memo, sketch, photo or recording is moved there, so deleting a big recording is instant. Its
  room on the card is free only after Empty Trash or 30 days; the app shows how much that is.
- **Records come back with their own ID**, so a sync takes them for the same record.
- What a phone or a card app (DAV Sync) deletes goes there too: it guards against a bad sync.
- Delete Completed makes one entry for all the items. Deleting one date of a repeating event is not
  kept: it is a change to the event.
- Not kept: files deleted in Files, mail (it has a Trash folder of its own), apps.
- If the record can't be kept (a full card), the device asks whether to delete it for good.
- Old entries go when something is deleted or Trash is opened, at most once a day for the former. A
  clock that was never set deletes nothing.

## 2026-12-13: Backups on the device

Every night at 3 the device saves the small files in the card's `PDA/backup/2026-12-13.zip` and keeps
the last seven (`os/backup.h`). Settings ▸ Options ▸ Backup turns it off, makes one now, and puts
parts of one back. Choices made while building it:

- **A plain ZIP file**, stored without compression: one file to copy or write, and any computer
  opens it. Each file has a checksum, checked before anything is replaced.
- **What is in it:** contacts, events, to-dos, memos, expenses, the launcher's categories and the
  settings. Not photos, recordings, mail or books: they are big, and Trash guards the first two.
- **No secrets:** the settings' passwords, the lock, fingerprints, Wi-Fi and Bluetooth pairings are
  left out (the card can be read by anybody), and putting settings back leaves those alone. Records
  marked private are in it as they are on the card, which is not encrypted either.
- **No backup when nothing changed**, so the seven are seven different states, not seven copies of
  one quiet week. A change of settings alone doesn't count.
- **Putting back saves what is there now first**, so it can be undone. Memos made since then stay.
- It wakes the device without its screen and without Wi-Fi, a second or two a night (to be measured).
  If it could not wake (low battery), it is made the next time the device turns off.

## 2026-12-13: Repeating to-dos

A to-do in `todo.json` may have `"repeat"`, an iCalendar rule such as `"FREQ=WEEKLY;INTERVAL=2"`
(`apps/todo/todo_db.h`). Choices made while building it:

- **A calendar rule, not our own words**, so CalDAV servers understand it and a rule the device can't
  edit ("the first Monday") still works and is kept.
- **Ticking one off leaves a ticked copy** (a new item) and moves the item itself to its next date.
  The item keeps its ID: two copies of the list that both tick it off agree after a sync instead of
  each starting a series of its own. Clearing the copy's check box straight away takes it back.
- **"Every 3 days" counts from the day it was done** (the plants don't care when they were due);
  weeks, months, years and "every day" keep their own day, and go on from today if it was late.
- **The 31st** means the last day of a shorter month. The plain rule would skip that month.
- **An item another program ticked** still has its rule: the To Do List moves it on when it opens.
- Older firmware and older Desktop versions ignore the key and drop it when they save the list.

## 2026-12-13: Birthdays

Address has a Birthday line, kept as the vCard's standard `BDAY` (`apps/address/bday.h`). Date Book shows
the day's birthdays above its events ("Lars Holm turns 38") and a small cake in the month; tapping one
opens the contact. Card apps get them in `pda_agenda()`, so Today shows them too.

- **They are no events.** Nothing is written to `datebook.ics`: a changed or deleted contact is right
  everywhere at once, and a calendar server never sees them.
- **The year is optional** (`--0531`; Apple's "1604 means no year" is read). Text that is no date is kept.
- Typed as 5/31/1990, 5/31/90 or 5/31, the order the rest of the device uses.
- February 29 is shown on the 28th in other years.
- The address book's index has them (its version is 2 now, so it is built again once), so Date Book
  doesn't read every contact.
- No reminders yet: an event with an alarm does that for the people who need it.

## 2026-12-13: Pictures of the screen

Hold the silkscreen's **Home** with the pen and press any button but the power one: the whole screen is
saved as `PDA/photos/YYYY-MM-DD_HHMMSS.png` (`os/screenpic.c`). The screen blinks, and Home does nothing
when the pen lifts. The Photos app shows PNG pictures beside JPEG ones now.

- **Never with secrets on it.** Refused while a password is asked for and, until the app is closed, once
  it has shown a private record or a card app has decrypted something (`pda_aes_gcm_decrypt`: Passwords).
  It errs on the side of refusing: the app remembers that it *has* shown one, not where. Masked and
  hidden records don't count. The lock screen takes no buttons at all.
- A new screen that shows a private record must call `screenpic_secret()`, unless it asks `priv_masked()`
  or `priv_findable()` first, which do it.
- The file isn't compressed (as Thermal's): about 80 to 100 KB.
- Not while a dialog or menu is open: the silkscreen belongs to it then.

## 2026-12-13: Saving one record without writing the whole file

A save of the address book or the date book writes `contacts.vcf.new` or `datebook.ics.new` beside the
file: the new text, and a list of the parts that make up the file (`os/late.h`, which has the format).
The file itself is written from the two a piece at a time once the device has been left alone, and at
once before anything else sees it: USB Sync, turning off, a backup, the Files app, a beamed record.

- **Both databases save as before.** The parts are ranges of bytes, not records, so `addr_db.c` and
  `dbk_db.c` know nothing of it: their writer keeps what they copy as a part, and reading shows the file
  as it will be. The tests compare the result byte for byte with writing it whole.
- **As safe as before.** The `.new` file is complete or not there. A power cut at any point leaves
  either it and the old file, or the finished file.
- Files under 64 KB are written whole, as are saves with more than 64 parts or 64 KB of new text.
- **The one risk:** a card taken out of a *running* device within seconds of a change, and its file then
  changed by a program that doesn't know `.new` files. The changes can't be put in then. They are kept as
  `contacts.vcf.unsaved`, and a notification says so. Almanac Desktop puts them in when it opens the card
  (`late_settle`).
- The To Do List is still written whole: 1,000 items are about 80 KB.
- Six files can be open on the card at once now (four before). It all takes 1.8 KB of SRAM.

## 2026-12-13: `pda.h` revision 39 (user approved): a long list, staying awake, the microphone

- **`pda_choose_find`** is the address picker's dialog for any app. The app gives all its items; the OS
  does the matching, so every app finds "Café" by "cafe". 100 rows show at most.
- **`pda_stay_awake`** holds back Auto-off only. The power button still works, and from the "very low"
  warning (5 %) on Auto-off no longer waits. It ends with the app. An app that forgets to let go costs
  the user a day or two of battery; the guide says so, and nothing on the screen does yet.
- **The microphone** goes through `os/audio.c`, so a built-in one and a module's are the same to an app.
  The samples wait in the app's own memory (half a second, about 40 KB with the link's), and the
  microphone is on only between open and close.
- **A permission of its own:** the manifest's `"mic": true`, then the user's answer, asked once, kept in
  `/flash/micperm.txt` and changed in the launcher's Info, as for records and GPS tracks. The three share
  `os/app_perm.c` now. The Store names it too ("the microphone").
- Writing a recording to a file is left to apps; Voice Memo does it for people.
- Untested on hardware.

## 2026-12-13: The rest of the apps on a full card

Part of making the OS faster (`docs/speed.md`). File formats are the same, with one thing to know:

- **Texts marked read:** `"unread":true,` in `PDA/sms/messages.jsonl` is replaced by as many spaces, in its
  place. It is still JSON. Before, the whole log was written again for it. This write is not the
  copy-then-replace kind: losing power in the middle of it could harm the few hundred bytes around it,
  as with a WAV file's header.
- **Expenses' limit was wrong:** 5,000 rows were promised, but their texts had room for about 3,000 with a
  vendor and a note. Beyond that the app said "No expenses could be read" until the file was made
  shorter on a computer. There is room for 5,000 of the longest now (940 KB of the app's memory, taken
  only while it is open).
- **`expenses.csv` is saved beside** (`expenses.csv.new`, `os/late.h`) from 64 KB on. A file another program
  wrote is written whole the first time.
- Every line reader goes through `late_open()` now, so none can see a file without its latest changes.
- Old and new were compared on the same full card: the screens of Messages, Mesh and Reader are identical.
  Expenses' saving is checked by 400 rounds of random changes against writing every row
  (`tests/unit/test_expense.c`).

## 2026-12-13: The new Settings app (user's choice: option A)

Three designs were drawn. The user chose **one list in groups**, with each row's value and a search, and
asked to **keep option C** (switches and an icon grid) for a device where it fits better. Both are in
`docs/settings.md`. The additions offered with it were all taken: the 24-hour clock, date order and first
day of the week; an app of the user's choice on each app button; one Power page; a proper About; Reset;
settings found by the Find button.

- **At first nothing looks different:** 12 hours, month first, weeks from Sunday.
- **The buttons keep an app's name,** so a card app that is deleted gives the button back its own app.
- **Reset** leaves alone whatever can't be put back by choosing again: records, networks, paired devices,
  the password, and the time zone and languages, which are about the person rather than taste.
- **`hal_fs_space`** is new in the HAL (a disk's size and what is free). The storage parts here have it; one
  kept elsewhere must add it, so `HAL_VERSION` is 3.
- The settings store holds 80 keys (64 before).
- Untested on hardware.

## 2026-12-13: `pda.h` revision 40 (user approved): times and dates as the user writes them

- **`pda_format_time`** writes a time in one of seven forms, the ones the built-in apps use. An app that
  does nothing but call it follows Settings ▸ Date and Time.
- **`pda_time_style`** gives the three choices (24 hours, the order, the week's first day), for full month
  names and calendars. One function with a `which`, so a later choice needs no new one.
- An app already open doesn't hear of a change: it would have to be in Settings for that, so it starts anew.
- The week strip control keeps Sunday first. Its days are marked by place, and that can't change under
  apps that exist.

## 2026-12-13: Transit's timetable file (the app's own format)

- **Made on a PC from GTFS** by `../Almanac-Apps/tools/mktransit.py`, as Maps' and Dictionary's files are:
  a feed is hundreds of megabytes of text, and the device would need hours for it. A made-up city (2,700
  stops, 58,000 runs) comes to 700 KB.
- **Stops of one name within 300 m are one stop:** people look for "Market Place", not for its north side.
  The platform is shown where the feed has it.
- **Journeys are planned on the device** (the RAPTOR method, from its paper): up to five rides, walks of up to 400 m
  between them. For that city a search took 0.04 to 0.17 s on the laptop and read up to 1.5 MB of the card.
  The time on the device is not known: it needs the board.
- **Nothing is fetched:** no delays, and a timetable ends with its feed. The app says so, and finds saved
  stops again by name in the newer file.

## 2026-12-14: Studio's downloads; Desktop's Pictures and Books

- **An installed Studio carries its own copy of what it reads from this repository** (the SDK with its
  guide and examples, the screen tests' pictures, the build scripts), so nobody needs a checkout to make
  Lua apps. An AppImage is mounted at another place each time it starts, and a C project's build
  remembers paths, so it keeps the copy in the user's data folder and renews it with each version.
- **Desktop only looks at pictures and books**, apart from adding books: no new files or formats on the
  card. It reads how far a book was read from Reader's own place file. Deleting is left to the device,
  whose Trash keeps things 30 days.
- Voice memos, expenses, texts and tracks in Desktop wait for the user (its `docs/suggestions.md`).

## 2026-12-14: The launcher's quick buttons, airplane mode, Sketch Pad's inks

- **The buttons are in the title row, around the Do Not Disturb bell**, which stays where it was. A row of
  their own was tried first; the user didn't want one. A dark button is on. Things with a page of their own
  open it (Wi-Fi, Bluetooth, Sounds); plain switches switch (airplane mode, Do Not Disturb). Holding a
  button does the other, as holding an icon does. Done on a page opened from here comes back here.
- **Only what the device has is shown** (`part_src()`), and of that what the user chose. Beside a long
  category name they move together, and the last ones go when there is no room. Colors and the battery can
  be added, off at first to keep the row short.
- **Airplane mode turns off what sends by itself:** Wi-Fi, Bluetooth, the cellular modem (it leaves its
  network first), the Meshtastic module's power, NFC listening and waking by a tag. It is kept over a
  restart, and turning it off brings back what was on. Wi-Fi and Bluetooth can be turned on again meanwhile,
  as on a phone in a plane; the mesh and the modem can't. Infrared, GPS (it only receives) and reading a tag
  on purpose stay.
- **Sketch Pad's inks are patterns of the panel's own colors** (a 4 x 4 order for the grays, 2 x 2 mixes for
  the colors), kept in the picture as ordinary pixels: no change to the file, and Desktop and older firmware
  show them. A color picture on a black-and-white screen still shows every color as black.

## 2026-12-14: Nine improvements the user agreed to ("build all of your suggestions")

- **Getting to apps in the launcher.** Typing letters shows the apps with a word beginning with them (of all
  apps, whatever the category); Return opens the first. The category popup has **Favorites** (an icon's hold
  menu; `"favorite": true` in `launcher.json`) and **Recent** (the last twelve, `os/recent.c`, written to the
  flash only when turning off). **Home tapped in the launcher shows Recent, and again goes back**, so two taps
  on Home switch apps. Pop-up lists show up to twelve rows (ten before).
- **Text shortcuts** (`os/shortcuts.c`, Settings > Words > Shortcuts...): a code written as a word becomes its
  text in any field when a space, a return or punctuation ends it; Backspace right after puts the code back.
  Up to 100, in `PDA/words/shortcuts.txt` (code, a tab, the text with `\n`), in backups too; `{date}`,
  `{time}` and `{day}` are today's in the user's style. Off in password, number and "no words" fields (Mail's
  addresses), and independent of the Words switches.
- **Snooze:** Settings > Snooze is how long it waits (1 minute to 1 day, 5 minutes at first; `alarm.snooze`),
  and an alarm's third button, Later..., asks for a time this once. Cancel there means the usual time, so an
  alarm is never lost by accident.
- **Find in card apps (`pda.h` revision 41):** the manifest's `"find"` names the app's own text files and the
  OS searches them itself (`os/find_apps.c`). Chosen over starting each app to ask it: no app code runs for a
  search, so a slow or broken app can't hold Find up, and Lua and native apps are the same. Apps whose data
  isn't text (Passwords, the Bible's and Dictionary's own indexes) keep their own search. A match tapped opens
  the app, which asks `pda_find_target()` what to show.

- **People linked to events and to-dos:** a "With:" row on both forms: up to four people of Address for an
  event, one for a to-do. Tapping it opens their contact, starts a text to one of their numbers (with a
  cellular modem) or a mail (with an account), or takes them off. Files: an event's
  `CONTACT;X-ALMANAC-UID="<vCard UID>":Ada Okafor` (RFC 5545's own property; other programs' CONTACT lines with
  parameters are kept as they are), a to-do's `"contact": {"id", "name"}`, its last key. A link is found by the
  UID, else by the name if one contact has it; the name stays where the contact is not (`apps/address/people.h`).
  Date Book gives its memory up while Address is read, and reads its index again after. DAV Sync carries a
  to-do's person too (an older DAV Sync drops it when a to-do comes back from the server).
- **Templates:** Record > Save as Template... and New from Template... in Memo Pad and Date Book
  (`os/templates.h`): one small file each, `PDA/templates/memos/<name>.md` and
  `PDA/templates/events/<name>.json` (an event's fields without its date or repeat), at most 4 KB, 40 listed.
  `{date}`, `{time}` and `{day}` are filled in when one is used, as in text shortcuts. They are in the nightly
  backups (with the settings). A private record's template is not private: the device asks first.
- **A first-start welcome** (`apps/welcome`): language, place and time, writing, a password, getting around.
  Each answer is saved as it is given by the same code as its Settings page; choosing a language also sets how
  most of its speakers write times and dates. Shown when there is no settings file yet (`cfg_fresh()`), after
  the touch screen's calibration, until it is finished, skipped or left (`welcome.due`); so also after a Reset
  of the settings. Later: search Settings for "welcome". In the simulator a window shows it on a fresh device;
  headless runs only with `--welcome`. Found on the way: the first calibration ended in Settings instead of the
  launcher (fixed).
- **Help in each built-in app:** the last item of the last menu, added by the OS (`ui_set_help_hooks`), so apps
  need no code; an app without menus gets one for it, dialogs get none. The pages are `assets/help/<language>.md`,
  built in by `tools/helpconv.py` (14 KB). A new built-in app gets a page in `en.md`.
- **The system in Spanish, French and German** (`os/tr.h`, `assets/lang/strings.tsv`; docs/unicode.md "The
  system's own screens"). Chosen: the English text as the key, and the toolkit translating the firmware's
  constants as it draws them, instead of a number for every text and a call in every screen: the code stays
  readable, nothing can be forgotten silently (it shows in English), and the user's own words can't be
  translated by accident. Costs about 70 KB of flash. The translations are ours and unreviewed.
- **Japanese** (the user, the same evening; docs/unicode.md "Japanese"): the system in it, 6,760 characters built into
  the flash, and typing in romaji. The kanji are the first characters on the device not drawn by us: 6,000 can't
  be. Both fonts may be sold with a product (M+: "unlimited permission ... commercially"; Shinonome: public
  domain). One romaji engine in the field, rather than a page of kana keys, because the on-screen keys, writing
  and real keyboards then all work alike. Found on the way and fixed: text cut off inside a character showed
  boxes (Memo Pad's list; every font function now leaves such a character out), and the keyboard's Backspace was
  translated like the button "Back".
- **Kanji while typing** (user, 2026-12-14: on the card, or an option when building the OS; docs/kanji.md): **on the
  card**, so one firmware serves everybody and the dictionary can be big (20 MB, 740,000 readings). Made from
  Mozc's open-source dictionary by our own tool and read by our own code; its licences go inside the file. The
  neighbours' table is cut from 2,672 kinds of word to 500 classes to fit in memory. New file formats:
  `PDA/words/ja.kanji` and `PDA/words/kanji.txt` (the user's choices).
- **A kana keyboard and a language key** (user, 2026-12-14; docs/unicode.md): the whole kana table, because a pen can
  hit 19 x 15 pixel keys and nothing has to be learned; a globe on the letters pages (a tap: the next language's
  keyboard, held: the list), shown only with several alphabets so that one-language users keep the long space bar.
- **A flick keyboard** too (user, 2026-12-14), as a third Japanese keyboard in the language key's list: bigger keys for a
  finger, the way Japanese phones type. Only flicking, not tapping a key again for the next kana.
- **The Japanese follow-ups** (user, 2026-12-14: "make it so", after the list of what was next): a phrase's border moves
  from its list (← 短く, 長く →); a flick key tapped again within a second gives its next kana; suggestions while
  typing kana come from the kanji dictionary (common words only, up to four kana longer; `docs/kanji.md`). The
  Japanese keyboard last chosen is kept in the setting `kbd.ja`.
- **The battery and apps' icons in the launcher's title row** (user, 2026-12-14): the battery is always shown there
  now, as the user chooses in Settings ▸ Power (Icon and %, Icon, Percentage, Hidden; setting `launch.batt`), and
  is no longer a Quick Buttons choice. Card apps offer up to four icons each through `pda.h` revision 42
  (`pda_title_icon_set/clear/tapped`, Lua `pda.title_icon`; `os/statusbar.c`), asked once like the microphone
  (`/flash/statusperm.txt`, shown in the app's Info). The system's buttons stay in the middle; apps' icons go
  left or right of them as the user chooses in Quick Buttons; when the row is full each side's become one folder
  (a tap lists them). Before giving up a system button the battery shrinks to its icon. The icons are kept on
  the card in `PDA/apps/.status.txt` (a new file, tab-separated, written at app switches). Named "title icon"
  because `pda_status` was taken (revision 8's status line).
- **Built-in apps' icons in the title row** (user, 2026-12-14): unread mail, texts and mesh messages
  (a count), a GPS track recording, the Clock's next alarm and running timer; each only while it has
  something to say, with no question asked. Kept by `os/statusbar.c` as `@<app>` entries (English
  labels in the file, translated where shown) and filled in by the launcher
  (`apps/launcher/launcher_sysicons.c`), so the OS layer needs no app headers. Mail's count reads the
  card, so it is worked out when the launcher opens and when the notification list changes; the
  rest each minute. A side's folder holding one icon shows that icon without its text. Dialogs now
  keep the news events they swallow (notifications, Wi-Fi, Bluetooth, power, features) and the app
  loop posts them again when it is back (`ui_modal_post_missed`): the launcher missed a new mesh
  text that came with its alert.
- **The Browser gains Gopher, page styles and scripts** (user, 2026-12-15; the Apps repo's Browser 1.1 and
  1.2). Gopher: menus, text files and searches; files that are not text are not opened; the simulator's
  `gopher.test` (`sim/web_fake.c`). CSS (user's choice: "text-relevant rules"): hidden elements, display,
  bold, text-transform, white-space:pre, list markers, `::before`/`::after`, red-like colours as the text
  view's `{r|}` and highlights as `{1|}`; layout stays text in order; `@media` judged for a 360-pixel
  screen. Italic and centred text are understood but not shown: the text view has no italic font or centred
  lines (a later `pda.h` revision if wanted). JavaScript (user's choice: **Duktape**, MIT, ES5.1 with some
  ES2015; our own page model): **CSS on and JavaScript off by default**, both in Browser ▸ Preferences and
  Settings ▸ App Settings, and **a per-site choice** (Page ▸ JavaScript on This Site..., the app's
  `js_sites.txt`). Scripts get 1 MB of memory and 3 s at a time; pages over 256 KB, or over 12,000 elements,
  are read without styles or scripts. Duktape is in the Apps repo only (`crates/js`), not in the firmware.
  Untested on hardware: its speed and memory on the RP2350 are unknown.
- **Italic and centred text in text views** (user, 2026-12-16: "add the italic revision"; `pda.h` revision
  43, markup only). Two spans, chosen because older systems already ignore span letters they do not know, so
  the same text reads plainly there: `{i|...}` slants the glyphs (rows above the baseline moved right a pixel
  every 3-4 rows, `ui_glyph_draw_slant`; no italic font, no flash cost), and a block whose text starts `{c|`
  (after its mark, `# {c|Title}`) has each line centred (`ui/rich.c` holds a line back, up to 128
  characters, 2.5 KB of static SRAM, until its width is known). Japanese glyphs stay upright. Example
  `sdk/examples/invite.pda`, `tests/ui/italic.txt`. The Browser's CSS `font-style: italic`, `<em>`/`<i>`
  and `text-align: center` use them.

## 2026-12-16: Ten things for app makers (user: "do them all in your recommended order")

The user agreed to ten improvements for card apps and their makers, in this order: (1) reminders and
background runs, (2) opening things in another app, (4) the free memory, (3) decoding pictures for
the app's own drawing, (6) a log and crash reports, (7) Desktop syncing card apps' own files, then
(5) playing sound, (8) a compatibility check, (9) Bluetooth LE for apps and (10) glance cards for
Today and the launcher, **with a Settings switch to turn them off** (user: some people find such
cards more overstimulating than useful), off by default.

**(1) Reminders and background runs: `pda.h` revision 44.** Reminders (`pda_reminder_set/get`, four
per app, a time and up to 39 bytes of text) ring through a fourth alarm slot, `ALARM_APP`, so they
behave like the Clock's alarms (the device wakes from off; Snooze, Later...), titled with the app's
name (`alarm_set_namer`, so `alarm.c` stays free of the package code Desktop doesn't build). The app
gets `PDA_EVT_REMINDER` at once if open, else after its next start; one nobody answered goes into the
notification list. Background runs (`pda_background_every`, at least 15 minutes; the manifest's
`"background": true`, asked once, `/flash/bgperm.txt`) happen **only while the device is off**, in
the background wakes of `os/bgwake.c` after the system's jobs: `run_app()` with the screen dark
(`ui_fb_flush` does nothing while `os_background()`), dialogs returning as cancelled
(`ui_modal_get`), no alarms rung over it, stopped after 30 s, on `pda_exit()`, on a tap or when an
alarm comes due (the device then wakes properly). `pda_launch_reason()` tells the app. Schedules in
`/flash/appsched.txt` (`os/remind.c`); the resume record grew to 248 of 256 bytes with the fourth
slot. Example `sdk/examples/nudge.pda`, `tests/ui/reminders.txt`. Untested on hardware.

**(2) Opening things in other apps: `pda.h` revision 45.** `pda_open` hands a link (by its scheme) or
a file (by its extension) to the app that opens it; `pda_share` offers text to the apps that take it
(Send To). Built-in apps say what they open in `os_app_t.opens` (Mail `mailto:`, with the link's
subject and body; Messages `sms:`), files through their existing `open_file` (Memo Pad, Reader,
Photos), and `OS_APP_RECEIVES` for text (Memo Pad: a new memo, To Do: a new item, Mail: a new
message). Card apps list them in the manifest, `"opens"` (up to 8 schemes and extensions) and
`"receives": ["text"]`; no permission is asked, since the user chooses each time. Several apps: the
user chooses (Open With / Send To; Send To always asks, so the user sees where text goes); the
asking app is never offered itself. The chosen app starts when the current one stops and finds the
thing with `open_take()` (built-in) or `pda_launch_reason()` + `pda_launch_text()` (card apps); a
file it was opened with may be read by its full path, never written (`read_path` in `pda_api.c`).
Files now opens through `open_thing`, so it offers card apps for their files too; Memo Pad gained
Record > Send To.... Nothing is kept across a restart. `os/open.c`, example
`sdk/examples/postcard.pda`, `tests/ui/openwith.txt`. Untested on hardware.

**(3) The app's memory: `pda.h` revision 46.** `pda_memory(pda_memory_t *)`: total, used, peak and
the largest single block, in bytes. For a Lua app its Lua heap (`lua_rt.c` registers
`pda_rt_set_memory_hook` while the state lives, so `pda_api.c`, which Desktop builds too, needs no
Lua), for a C or Rust app `pda_malloc`'s blocks plus what is left of the app heap
(`amalloc_largest`). Apps use it to size what they load at once, as devices' memory differs.
Screen tests can fix the Lua arena with a `# lua-heap: KB` line, so pictures that show it stay the
same under `--psram 8`. Example `sdk/examples/room.pda`, `tests/ui/room.txt`.

**(4) Pictures for the app's own drawing: `pda.h` revision 47.** `pda_picture_decode` gives a PNG or
JPEG as shades of grey fitted to a box, through the picture control's own readers (`os/image.c`:
our PNG reader and TJpgDec), named as for picture controls (now also the file the app was opened
with); `pda_gray` draws grey pixels dithered black on white (`jpeg_dither`, a row of error terms
from the app heap), as the picture control does, in both themes. Grey only for now: colour panels
are a later device's matter, and the readers make grey. Example `sdk/examples/darkroom.pda`
(changes the picture in Lua), `tests/ui/darkroom.txt`.

**(5) Logs and crash reports: `pda.h` revision 48.** `os/applog.c`: a card app's `pda_log` lines go
to a 2 KB ring (static, so it outlives the app heap) and are added to `PDA/logs/<id>.log` when it
stops (one card write per run, not per line; over 32 KB it becomes `<id>.old.log`). A Lua error
(`lua_rt.c` `die`, with the whole traceback, tabs as two spaces), a native app that cannot start,
or `pda_crash_report` (the Rust SDK's panic handler, before the device restarts) write
`PDA/logs/<id>.crash.txt` at once: app, id, version, time, system version and revision, reason,
the last 1 KB of the log. `pda_last_crash` gives it to the app once (then it is
`<id>.crash.old.txt`, kept for Desktop). Plain text so anyone can read and send it; nothing leaves
the device by itself. Example `sdk/examples/oops.pda` (mails the report with revision 45's
`pda_open`), `tests/ui/crashreport.txt`.

**(7) Sound for apps: `pda.h` revision 49.** `pda_play(name, volume)` plays a WAV file (what
`os/wav.c` reads: IMA ADPCM or 16-bit PCM, mono, 4-48 kHz on the audio module) through the audio
service on the speaker, built in or a module's; the name as for pictures (app folder, `pkg:`, the
launch file); volume -1 is the user's speaker volume (`voice.volume`, Settings ▸ Sounds).
Asynchronous: `PDA_EVT_PLAYED` (Lua `played(why)`) at the end, or with a `PDA_E_*` when the
speaker went away; `pda_play_stop` (no event) and `pda_play_position`. Choices: one sound at a time
(another stops the first); the session (the audio service's memory) is the app's and is opened only
while a sound plays, so the link is off between sounds; the microphone and playing share the
link and refuse each other (`PDA_E_BUSY`); not while the device is off (`PDA_E_DENIED`). Do Not
Disturb and quiet hours don't apply, because playing is the app's own content with the user
there; alerts stay with `pda_sound`. No streaming of samples from the app yet (`os/pda_play.c`,
`sdk/examples/chimes.pda`, `tests/ui/chimes.txt`).

**(8) The compatibility check and the retirement policy** (`docs/compatibility.md`). Within
version 1 only additions; deprecated things keep working for all of version 1; anything is
retired only by a `PDA_API_VERSION 2`, announced 12 months ahead, with version 1 apps run for at
least 2 years after (a layer over the new API); an immediate restriction only for the user's
safety, through answers apps already handle (`PDA_E_DENIED`). Checked by `tools/compat.py`: every
SDK example installs, starts and stays open with no crash report (ctests `sdk.compat.8` and
`.16`, all simulated modules built in; new script command `running NAME`), and the function table
only grows against `sdk/native/pda_api.released` (updated by `--release` after a revision is
published). The Apps repository runs it over its apps.

**(9) Bluetooth LE for apps: `pda.h` revision 50, `HAL_VERSION` 4.** A GATT client: `pda_ble_scan`
(optionally by advertised service), `pda_ble_devices`, `pda_ble_connect` by address from the last
scan, `pda_ble_read` / `_write` (with or without response) / `_subscribe`, `pda_ble_value`; every
answer in `PDA_EVT_BLE` (key `PDA_BLE_*`), Lua `ble(what, ...)` with the bytes handed over. Choices:
the manifest's `"bluetooth": true` plus asking once (`/flash/bleperm.txt`, the launcher's Info);
Bluetooth off: the user is asked to turn it on (allowed in airplane mode, as Bluetooth itself is);
one device at a time, unpaired (pairing for apps later if a device needs it); one operation at a time;
up to 8 notifications kept; never in the background; Almanacs and keyboards are left out of apps'
scans. HAL: `hal_bt_gatt_*` and the advertised `uuids` in `hal_bt_dev_t`; on the RP2350 BTstack's
GATT client with the required security level lowered to LEVEL_0 while an app's device is connected
(it is global in BTstack 1.8; a beam sent meanwhile may fail; to check on hardware). The simulator's
"Fitness Band" is a heart-rate sensor (`sim/ble_fake.c`, script `ble ...`);
`sdk/examples/pulse.pda`, `tests/ui/pulse.txt`.

**(10) Glance cards: `pda.h` revision 51.** Each card app may keep one card, up to two lines and 80
bytes (`pda_glance_set`), kept in `PDA/apps/.glance.txt` (`os/glance.c`, format in `glance.h`) so
it outlives the app and background runs can change it. **Settings ▸ Glance Cards, off by default**
(user: some people find such cards more overstimulating than useful); while it is off apps still
set their cards, but the launcher shows none and `pda_glances` answers `PDA_E_DENIED`, so Today
shows none either. With it on, the launcher shows a strip of cards above its icons (48 pixels,
the newest first, as many across as fit at 108 pixels or more, arrows for the rest; one card
alone takes the width), the grid moving down under it; a tap opens the card's app. No
permission is asked: a card shows only in the launcher, and only if the user wants cards at all.
No built-in app has a card yet (Today already gathers their news). `sdk/examples/fern.pda`,
`tests/ui/glance.txt`; the script's `putfile` gains `\t`.

**(6) Desktop syncs card apps' own files: the manifest's `"sync"`.** No `pda.h` change: the device
only stores the files. `"sync": ["*.md", "notes/*.txt"]` names files in the app's folder
(`PDA/appdata/<id>/`, paths with `*` and `?`, `*` within a folder; hidden files and `..` never).
Almanac Desktop's USB sync reads the card's manifests and syncs those files as a seventh kind,
"App files" (`records.h` `KApp`, by path, like Mail's files), two-way: a file changed on both sides
is kept twice, the PC's copy as `<name>-pc.<ext>`; a deletion follows as for records. The
Bluetooth sync leaves them out (the PDA Link carries records only). Studio's App Details has the
key.

## 2026-12-16: Sound output: a speaker and headphone jack on Rev 1, and Bluetooth headphones

The user asked for a headphone jack and for Bluetooth headphones, earbuds and speakers as
sound outputs. Their answers to four questions:

- **A codec with a speaker too**: a TI TLV320DAC3100 (about $2.50-3.50) drives headphones and a
  small built-in speaker (about $1): over the $1 line of CLAUDE.md §2, chosen knowingly.
- **Rev 1 only**: Rev 0 and its pins are unchanged. Rev 1's codec pins are chosen with its
  schematic (CLAUDE.md §6: asked first); no device lists the part yet.
- **A2DP now**: Classic Bluetooth in BTstack (A2DP source, SBC, AVRCP), pairing in Settings ▸
  Bluetooth; untested on hardware.
- **The newest output wins, and the user can choose another**: in Settings ▸ Sounds and from the
  launcher's Sounds button.

How (`docs/audio-out.md`): the router `os/aout.c` picks the output and Voice Memo and apps'
`pda_play` play to it; the system's own beeps stay on the buzzer. No `pda.h` change (apps'
`pda_feature(PDA_FEAT_SPEAKER)` now counts any output). `HAL_VERSION` 5: `hal_aout_*` (the codec
part `audio_tlv320dac3100`, our MIT driver repository `tlv320dac3100-driver`), `hal_bt_audio_*`,
and `port_i2s_*` in `port.h`. Up to four headphones remembered (`bt.audio1`..`4`).

## 2026-12-16: No USB-C audio adapters

The user asked whether a USB-C audio adapter could be an output too, then decided it is **not worth
it**: the USB port stays device-only (charging and sync). Active adapters would need the Almanac to be
a USB host with 5 V on the port (a role chip and a switch, about $1-2, Rev 1 only; no charging or sync
meanwhile), our own USB audio host code (TinyUSB has none) and isochronous transfers in the RP2350's
host driver (missing in TinyUSB); passive analog adapters would need an analog switch from the codec to
the USB-C pins. The Rev 1 jack and Bluetooth headphones cover sound output (docs/audio-out.md).

## 2026-12-17: The suggestions of 2026-12-16, all of them, in this order

The user asked for every suggestion of 2026-12-16 ("I love all of these suggestions... build all of
your suggestions and in your recommended order"), and approved the `pda.h` revisions, file formats
and the boot change they need. Their answers to four questions:

- **Encrypted private records: a recovery code.** The key comes from the Security password
  (PBKDF2); turning encryption on shows a 24-letter recovery code once. The password or the code
  opens the records, a paired fingerprint reader too; without them they are gone.
- **Updates over Wi-Fi: two flash slots.** The RP2350's own A/B partitions: the new version goes into
  the unused slot, is checked with an Ed25519 signature, and the device goes back to the old one if
  the new one does not start. Changes the flash layout and the UF2 flow (docs/firmware-update.md).
- **Desktop sync over Wi-Fi: PDA Link over TCP**, found by mDNS, paired once with a 6-digit code on
  the device, encrypted with a key from the pairing.
- **Decoders: minimp3** (CC0; MP3), **libopus + Ogg** (BSD; Opus podcasts), **zstd's decoder**
  (BSD) and **xz-embedded** (public domain) for Kiwix ZIM files. Each checked on the bench for speed.

The order (Claude's recommendation, accepted):
1. **Authenticator** card app (TOTP/HOTP; HMAC-SHA1 in its own crate).
2. **Safe mode** (a button held at start: no card apps, background runs or macros).
3. **Encrypted private records** (above).
4. **Music and podcast player** (MP3/Opus/WAV through `aout_*`; a card app with Feeds' code).
5. **Studio: the language check** (the app in each of its languages, cut-off text flagged).
6. The rest of the OS: updates over Wi-Fi, what used the battery, quick note, clipboard history,
   calendar subscriptions, memo checklists and `[[links]]`, to-do sub-items, comfort settings
   (left-handed, larger buttons, bold text), Italian, Portuguese, Polish, Ukrainian and Greek.
7. UI elements (`pda.h` revisions): short messages with Undo, editable grids, day timelines, token
   fields, step-by-step pages, folding sections, field checks, rich-text editing, date ranges.
8. Desktop: sync over Wi-Fi, a device page, encrypted backups, voice memos (local transcription only),
   a command-line tool, CalDAV/CardDAV accounts.
9. Studio: language check (5), battery cost estimate, pretend web responses, screen-test
   comparison, Store page preview, reload keeping state, a card panel, command errors in Output;
   then `docs/suggestions.md`'s: a project map, Studio translated, signed downloads and a release
   (the user decides on publishing), Run on Device over USB (with the board).
10. Existing apps: more solitaire games in Cards, a star chart in Sky, routes in Maps, forms in
    Browser, audio in Bible (where recordings are free to use).
11. New card apps: offline wiki (Kiwix ZIM), tides, medication reminders, budget, workouts, inventory,
    chat (IRC, later Mastodon), graphing calculator, outliner, pixel art, piano and sequencer,
    traditional games (Go, checkers, backgammon, reversi, number puzzles), mood/sleep log.

Commits are pushed as each part is done and tested (user: "push all commits").

## 2026-12-17: The language check, as built (item 5)

Studio's **Device ▸ In Every Language...** draws the app's first screen once per language of its
manifest, each in a Studio process of its own (`--draw-screen --lang TAG`: `setting lang TAG,en`, the
packages read again, the app started), on the device's own panel only (its words are the ones that must
fit; On Every Screen covers the other panels). The device itself tells what it cut: `ui_note_cut()` from
`ui_text_draw_trunc`, a wrapped label's last line and a control's text over 63 bytes (now cut on a
character's edge), heard through `ui_set_cut_hook` (nothing listens on the device) by the simulator's
`cuts` command. Checking what the device does, not guessing from text widths in Studio, keeps fonts,
the small-font fallback for translations and wrapping exactly as they are. Only the first screen:
screens behind taps need a test script (`cuts none` in a screen test).

## 2026-12-17: Encrypted private records, as built

Item 3 of the 2026-12-17 list (`docs/private.md`). Choices made while building it:
- **Values, not whole records:** each value of a private record is sealed on its own
  (`@@SEALED1:`), so Address's and Date Book's byte-offset indexes and the files' shape stay as
  they are. Dates, repeats, UIDs and change times stay open: Date Book must find a day's events
  without the key, and sync needs the UIDs. Indexes leave private names blank.
- **One key, wrapped three ways** (password, recovery code, a paired finger), in
  `PDA/private-key.txt` plus a copy in internal flash; forgotten at power-off.
- **Shut records are never rewritten from fields:** edits refuse them, saves copy them byte for
  byte, beaming and Phone Sync refuse them. Turning encryption off stops (and stays on) if any
  record cannot be opened.
- **The password cannot be removed while encryption is on;** a forgotten one is replaced
  through the recovery code.
- The key file is in the device's nightly backup with the data.
- Not done: Almanac Desktop asking for the password (it reads shut records as empty), and a PC
  tool to open sealed records.

## 2026-12-17: Music and podcasts, as built

Item 4 of the 2026-12-17 list (`docs/music.md`). Choices made while building it:

- **The player is in the OS**, not the card app, so music goes on when the app closes and while
  the device dozes; any app works it through `pda.h` revision 53, and Now Playing (hidden, opened
  by a note in the launcher's title row) works it without the app.
- **Never on an audio module:** its link carries voice-memo ADPCM, not 48 kHz stereo.
- **One volume** for voice memos, `pda_play` and music (`voice.volume`, Settings ▸ Sounds).
- **Downloads go straight to the card** (`pda_http_download`) through a `.part` file, resumed with
  `Range:`; the 1 MB body limit of `pda_http_request` stays for everything else.
- **Podcast places are a small text file** in the podcasts folder (a new file format, approved
  with the plan): milliseconds, a tab, the name; -2 = finished. Desktop can read it later.
- Opus is built in fixed point from its decoder sources only (`firmware/media.cmake` reads the
  lists from Opus's own `.mk` files); both decoders compile out when their submodules are
  missing, so Desktop's CI is unaffected.
- **Corrected the same day:** `PDA_MEDIA_FINISHED` was -2, the value of `PDA_E_NOENT`, so an
  episode never played read as finished (found by the Music card app's test). It is now
  `0x7FFFFFFF` (a place at the very end). Revision 53 had been published a few hours before and
  no app outside these repositories used it, so the revision number stays.


## 2026-12-17: Updates over Wi-Fi, as built (item 6, first part)

The user's choice: two flash slots, Ed25519 signatures, going back by itself. Built on the RP2350
boot ROM's own A/B partitions and "try before you buy" rather than a bootloader of our own: the
boot ROM already maps either slot to the same address, arms a watchdog for a new image's first
start, and starts the old one when it isn't kept, so no code of ours runs before the firmware and
nothing new can brick the board. What was decided along the way:

- **Flash layout** (a format change approved with the plan): a partition table at the bottom, two
  slots of 7672 KB, then the Bluetooth keys and `/flash` where they were (`partitions.json`).
  `/flash` is now read through the XIP alias that is not translated, because the boot ROM maps
  the running slot to `XIP_BASE`. Written once by `tools/flash.sh --first`; a board without it
  works as before, updating over USB only.
- **Every image is a trial image** (`PICO_CRT0_IMAGE_TYPE_TBYB`), so a UF2 dropped on the boot
  drive gets the same safety as an update over Wi-Fi. Its version is 1.`PDA_BUILD` (the commit
  count) so the newer image is the boot ROM's choice once kept. It keeps itself 5 s after the OS
  starts; a crash later than that is safe mode's business (`os/safe.c`), not the update's.
- **What is signed**: a small JSON manifest holding the image's SHA-512 (`os/fwimg.h`), not the
  image, so a device can see what is new from a few hundred bytes (`DEVICE.fwh`) and the same
  header starts the `.fwu` file. Its key is built in (`PDA_UPDATE_KEY`); a build without one
  installs nothing this way. The signature is ours (the store's `os/ed25519.c`), not the boot ROM's
  secure boot, which would burn a key into the chip's OTP for good.
- **The download goes to the card first** (`PDA/.cache/update.fwu`), then into the slot, then the
  slot is read back and its sum compared: a broken download never touches the flash, and the
  same path installs a `.fwu` copied to the card or opened from Files.
- **Only newer builds over Wi-Fi.** From the card an older one too (user, 2026-12-17), after a
  warning that apps may count on the newer system: the newer image left in the other slot would
  win the boot ROM's choice at the next start, so keeping a downgrade erases its first sector
  (the simulator's slots behave the same, and the test checks a restart after it).
- **Checking by itself** once a week while Wi-Fi is connected, on by default (a security update
  should not wait for someone to look), with a switch on the page; it asks nothing while in
  airplane mode or running in the background, and posts a notification once per version.
- HAL_VERSION 6: `port_fw_*`. The ESP32-S3 trial port has none yet (ESP-IDF's own OTA slots
  would fit the same calls).
- The real update address and key wait, like the store's, for the user (`PDA_UPDATE_URL`,
  `PDA_UPDATE_KEY`). The simulator trusts the test key in `tests/data/update/`.

## 2026-12-17: What used the battery, as built (item 6)

Settings ▸ Power ▸ **Battery Use...** (`apps/settings/set_battuse.c`, `os/battuse.c`): what used
the battery today or over seven days, largest share first, a tap telling how long each was on and
how often it ran in the background.

- **Estimates, said so on the page.** There is no fuel gauge (the battery divider only gives a
  voltage), so a share is the time each thing was on times a typical current (`BATTUSE_MA_*`:
  25 mA awake, 20 mA in the background, 20 mA for the light at full and Wi-Fi, 3 mA Bluetooth,
  0.3 mA off). They are placeholders until the board is measured with the Power Profiler, then
  set per device.
- **Who is counted:** the app on screen (by its title), each background job (Mail, Weather
  alerts, Backup; jobs running together share the time), card apps' background runs, dozing for
  GPS or music, the radios, the front light by its level², a powered module by its name, and the
  time off as Standby, counted when it wakes.
- **Kept by day** in `/flash/battuse.bin`: fourteen fixed blocks (one per day, reused after two
  weeks), today's held in RAM (776 bytes) and written every 10 minutes and when turning off. A
  crash loses at most those minutes.
- No `pda.h` change: Power Log (a card app) could have it later through a summary call.

## 2026-12-17: Quick note, as built (item 6)

A note from anywhere (`apps/memo/memo_quick.c`): **the pen held still in the writing area for a
second** opens a small note over whatever is showing; Save keeps it as a new memo and the app
underneath is left as it was (the note saves and puts back the rows it covers).

- **Why a hold:** every stroke shape already means a letter or an edit, and a command letter is
  the app's. A still pen in the writing area meant nothing (a tap is a period, but a tap is
  short), so it takes nothing away. Writing cancels it: the pen moving more than 4 pixels.
- **Never over a dialog:** the writing area posts `EVT_QUICKNOTE`, and only the app loop opens
  the note (`os_set_quick_note`); a dialog ignores it. Not over the lock screen, nor while the
  device runs in the background.
- **Saved without Memo Pad open** (`memo_db_add`: the next number from the folder itself, so it
  needs none of Memo Pad's list memory); Memo Pad's list, when open underneath, shows it at once.
- Its text (4 KB) is borrowed from the app heap of the app underneath for as long as the note is
  open, which is safe because that app is waiting meanwhile.

## 2026-12-17: Clipboard history, as built (item 6)

Edit ▸ **Clipboard History...** in every field (`ui/edit.c`): the last ten texts copied or cut,
newest first, one line each; the one chosen is pasted and becomes the clipboard.

- **Only the user's copies.** Copy and Cut in fields go in (`ui_clip_copy`); text an app puts on
  the clipboard itself (`ui_clip_set`, `pda_clipboard_set`) does not, because that is how
  Passwords hands over a password, and a password list shouldn't fill up with them. Password
  fields were never copied.
- **In memory only, forgotten at power-off** (`ui_clip_copies_clear()` in `power_off_now`, the
  bytes wiped): nothing copied from a private record waits on the card or in the next session.
- 32 KB of PSRAM after the undo history (`HAL_CLIP_COPIES_AT`; the clipboard area grows from 96
  to 128 KB). A copy too long to fit with the others pushes the oldest out.
- Copying the same text again moves it to the top rather than listing it twice.
- No `pda.h` change. The menu item's letter is V, dropped (like the other Edit letters) in apps
  whose own menus use it, as Memo Pad's do.

## 2026-12-17: Holding the pen on text to copy and paste (user)

The user asked for a menu when the pen is held inside a text field (select, select all, copy,
paste) usable in nearly any app: a sign-in code from a text into a field, a name or address from a
message into the Browser or Address Book.

- **Fields** (`ui_field_hold_menu`, `ui/edit.c`; started in `ui/form.c` when the pen stays within
  5 pixels for `UI_HOLD_MS`): Select Word (without the punctuation around it, so "482913." gives the
  digits), Select All, Cut, Copy, Paste and Clipboard History..., each only when it applies; after
  a Select the menu comes again to copy. Read-only fields offer no Cut or Paste; password fields
  nothing. Every field has it: built-in apps, Lua, C and Rust card apps, dialogs.
- **Text an app draws** (`ui_text_hold_menu`): Copy Text, **Copy Code NNNNNN** when
  `ui_find_code` finds one (4-8 digits, perhaps "482 913", not inside a word, a phone number, a
  time, a date or an amount) and Select Text..., a window with the text in a read-only field to
  hold and copy from (`ui_text_select`). Used by Messages' texts, Mail's body and every styled text
  view (`ui_rich_plain` gives a view's text without markup), so the Browser, Feeds, Reader-like card
  apps get it with no change.
- Dragging still selects in fields and scrolls views; only a still pen opens the menu.
- No `pda.h` change.

## 2026-12-17: Calendar subscriptions, as built (item 6)

Date Book's **Options ▸ Subscriptions...** (`apps/datebook/dbk_subs.c`, files in `dbk_sub.h`): up to
eight calendars from the web (https://, http://, webcal://), shown beside the user's events, read only.

- **Kept apart from datebook.ics.** Each calendar is downloaded as it is to `PDA/calendars/<id>.ics`
  (an ordinary file a PC can open); the list is `PDA/calendars/subscriptions.json` (id, name, url, every,
  shown, updated). Nothing subscribed is ever written into the user's own calendar, so Desktop's and DAV
  Sync's syncs never see them.
- **Read by Date Book's own parser** (`dbk_db_load_file`: read only, no index), so repeats, time zones,
  exceptions and moved dates work as in the user's calendar. It writes a small dates file
  (`PDA/.cache/calendars/<id>.bin`, a cache: from a month back to 400 days ahead, at most 6,000 dates,
  descriptions cut at 600 bytes) that the day view, the month marks and `pda_agenda` read. It is made
  again after a download, a month later, or in another time zone.
- **Rows** look like events with the calendar's name small at the right; an untimed one has an open
  diamond. A tap shows its details (no editing; no alarms for subscribed events).
- **Updates:** when Date Book opens with Wi-Fi connected and a calendar is due (every 6 hours, day
  (the default) or week, or only when asked), or with Refresh. Not in the background yet: a later step
  can join Mail's and the weather's timed wakes (`os/bgwake.c`). Airplane mode stops them.
- The calendar's own name (X-WR-CALNAME) names it, else its host; Rename changes it.
- No `pda.h` change: card apps see subscribed dates through `pda_agenda`.

## 2026-12-17: Holding on a selection keeps it (user)

Text chosen the usual way (dragging over it) used to be let go by the pen coming down, so a hold
could not copy it. Now a hold **on the chosen text** brings it back and the field's menu offers Cut
and Copy for it (`ui/form.c`: the selection is noted at pen down and restored when the hold fires
within it). A tap still lets it go at once, as before; a hold elsewhere in the field is a hold
there (Paste at that place, Select Word), not on the old selection.

## 2026-12-17: Memo checklists and [[links]], as built

Item 6 of the 2026-12-17 list. **No file format change:** memos stay Markdown, and the marks are the
ones computer note programs already read: GitHub's task lists (`- [ ] `, `- [x] `, also `*`, up to
eight spaces of indent) and Obsidian's wiki links (`[[Name]]`, `[[Name|shown]]`, `[[Name#heading]]`;
the name is matched against memo titles, the first line, case and accents aside).

- **In the field, not a separate view:** `ui_field_t.marks` (`ui/fieldmarks.c`) draws the box over
  the letters `- [ ]` and underlines links, but the text stays as typed, so the cursor, selection,
  undo and Desktop's copy all work on the same characters. A tap on a box ticks it (one step to
  undo); a tap on a link posts `EVT_FLD_LINK`; Return carries the box to the next line and on an
  empty box line ends the list. Only Memo Pad turns it on; apps could have it in a later `pda.h`
  revision.
- **A tap on a link opens it** (editing its name: tap just after it, or the arrows). A link to no memo
  offers to make one titled with the name; **Back** (the Done button's place) walks back up to eight
  memos. **Insert Link...** chooses a memo by typing; **Linked From...** reads every memo (no index:
  memos are small and few enough).
- **The Check Box button** (and Record ▸ Check Box, /O) boxes the line with the cursor, or every
  line chosen, or takes the boxes away when the first has one.
- Record Voice Note's shortcut moved from /V to /R: /V is Edit's Clipboard History since that was added.

## 2026-12-17: To-do sub-items, as built

Item 6 of the 2026-12-17 list. **File format (approved with the plan):** a sub-item is an ordinary
item in `todo.json` with `"parent": "<the item's id>"`; one level only (a sub-item's own sub-items,
from another program, are shown as items of their own); a parent missing from the list makes the
sub-item an item of its own. Older devices and programs ignore the key (and drop it when they write
the file back). It matches iCalendar's RELATED-TO for to-dos, so DAV Sync can carry it later.

- **Ticking an item ticks its sub-items** (`todo_db_tick`, so every way of ticking does it); a
  **repeating** item unticks them instead, its steps ready for the next time. Ticking a sub-item does
  not tick its item: the last step may not be the end of the job.
- **Shown under their item** in the list, indented with a corner, sorted among themselves as the list
  is; the item shows "2/5" and a fold mark in a column that is there only when some item has
  sub-items (lists without them look as before). Folding lasts while To Do is open, not saved.
- **Made from** a row's hold menu (New Sub-item; Sub-item of... for an item without its own; Not a
  Sub-item) and the item form's Record ▸ New Sub-item (/I), which keeps the item first. A new one
  starts with its item's priority and private mark.
- **Deleting** an item deletes its sub-items too (after saying how many), each into Trash; Delete
  Completed leaves no sub-item pointing at an item it removed. Beaming one item leaves `parent` out.

## 2026-12-17: Comfort settings, as built (item 6)

Settings ▸ Comfort (`comfort_app` in `apps/settings/set_pages.c`), three switches, all off by default,
kept as `display.bold`, `display.big` and `display.left` and applied by `os_apply_style()` through
`ui_comfort_set()` (`ui/theme.h`). No `pda.h` change: card apps get them through the toolkit.

- **Bold text:** the standard font is drawn with the bold one's letters. `ui/font.c` swaps the font
  (`letters()`) wherever glyphs or bits are read, so widths and pictures always agree; the bold font has
  the same height, so no form moves, but some text is a little wider and may be cut short (it goes
  through `ui_text_draw_trunc`). Small and large fonts stay as they are.
- **Larger buttons:** a tap up to 5 pixels outside a button, push button, check box, popup, selector,
  stepper or scroll bar works it when it lands on nothing else (`hit_widget` in `ui/form.c`: the
  nearest such control wins), and lifting the pen that close still counts. Plain check boxes are drawn
  15 pixels instead of 12. Lists, fields and gadgets are not widened: they fill their space already.
- **Left-handed:** in `ui_form_layout`, a scroll bar at one edge of the screen whose neighbours all reach
  the other edge (the list or table it scrolls) changes sides with them; anything else beside it keeps
  it where it is, so forms are never rearranged in ways nobody designed. Text views and styled text
  views draw their own bar at the left. The writing area's buttons swap sides (Calc and Find by the
  left hand, Home and Menu by the right; the tall layout's row is reversed). An app that draws at fixed
  positions inside a gadget must read the gadget's rectangle (the launcher's grid does now).

## 2026-12-17: Five more system languages, as built (item 6)

Italian, Portuguese, Polish, Ukrainian and Greek are five new columns in `assets/lang/strings.tsv`, all 1,203
texts each; no code change but the Language page's note, which lists the languages and got taller. About
160 KB more flash (Greek and Cyrillic letters take two bytes). The fonts already had every letter needed.
Choices: Italian "tu", Brazilian Portuguese ("você", Ajustes, Excluir), Polish "ty", Ukrainian the polite
"ви", Greek the plural, as phone systems in those languages mostly do. Polish and Ukrainian count with more
than two forms, so a "%d hours" text uses an abbreviation ("godz.", "год") or "Pozycje: %d", which fit any
number; a fuller fix would be a plural-aware `tr_n()` (later, if native speakers ask). Like the other
translations these are first versions that need a native speaker's reading; the Help pages stay English.

## 2026-12-17: Short messages with Undo, as built (item 7, `pda.h` revision 54)

- **The toolkit:** `ui/toast.c` (`ui_toast(text, action, ms)`): a dark bar just above the bottom of
  the app area, over whatever the app draws, with an action word at its right. 4 s with an action,
  2.5 s without, at most 10 s. It is drawn again by `ui_fb_flush`'s new overlay hook when the rows
  under it change, so apps need not know it is there. A tap on the action posts `EVT_TOAST` value 1;
  its time, a tap beside the action, a new message or a dialog opening give value 0; `EVT_REDRAW`
  follows either way. Other taps reach the app. Changing apps takes it away silently. A dialog
  (`ui_fb_save_rows`) closes it first, so the dialog's saved rows never hold the bar; its news comes
  when the app loop gets events back (`ui_modal_post_missed`).
- **Built in:** Memo Pad and To Do delete at once as before (after the same question) and then show
  "Memo deleted" / "Item deleted" with Undo. Undo takes the step back out of Trash:
  `trash_undo_begin()` before a delete records the files it puts there (up to 16), `trash_undo()`
  moves a moved file back or removes the record files (To Do puts its items back itself from copies
  on the app heap, sub-items too). Private memos and shut (encrypted) items: a memo is a file and
  comes back as it was; a shut to-do gets no Undo (its copy cannot be rewritten). Address and Date
  Book keep their question only for now.
- **For apps:** `pda_toast(message, action, ms)` returns an id; `PDA_EVT_TOAST` (id, value). Lua
  `pda.toast` and the callback `toast(id, used)`; `sdk/examples/crumbs.pda`, `tests/ui/crumbs.txt`,
  `tests/ui/toast.txt`.

## 2026-12-17: Editable grids, as built (item 7, `pda.h` revision 55)

- **The toolkit:** `ui/grid.c`: a grid is a `UI_TABLE` whose cells (`ui_grid_t`, 64 bytes each, up
  to 4096 cells and 16 columns, the caller's memory) the toolkit draws with dotted lines, one cell
  current. Editing in place is a modal loop with a one-line `ui_field_t` over the cell, so selection,
  clipboard, undo, accents and word suggestions work as in any field. Return ends and moves down,
  Tab across (to the next unlocked cell); a tap elsewhere ends it and is posted again. A character
  written or typed while a grid was the last thing tapped (and no field has the focus) starts an
  edit replacing the text, the way spreadsheets do, so handwriting fills cells without a second tap;
  Backspace empties the cell. Numbers are drawn at the right. Titles sort the rows in the toolkit
  (numbers as numbers, words by `ui_str_collate`, empty cells last; stable), work memory on the app
  heap. Two helpers in form.c: `ui_table_cell_rect`, `ui_table_show_row`.
- **For apps:** `pda_ctl_grid` (cells on the app heap) and `pda_grid_*`; `PDA_EVT_CONTROL` with value
  = row, x = column, key 1 when the user changed the cell (0: the current cell moved). Lua
  `pda.grid{...}` (with `cells`, `locked`, `heads`), `pda.cell`, `pda.grid_rows/insert/delete/cursor/
  lock`, `control(id, row, col, changed)`. `sdk/examples/scores.pda`, `tests/ui/grid.txt`. The
  simulator's `type` takes `\t` for Tab now.
- No built-in app uses it yet; the Sheets card app could move onto it later.

## 2026-12-18: Day timelines, as built (item 7, `pda.h` revision 56)

- **The toolkit:** `ui/timeline.c`: a `UI_GADGET` with its own drawing and pen handling (no new
  widget kind): the hours of `first_hour`..`last_hour` down the left in the user's time style
  (`dt_format_hour`), a line each hour and a dotted one each half hour, 26 pixels an hour (the std
  font's line + 10, so a half hour holds two lines of small text). Items are blocks with the title
  and, when there is room, their times; a block is drawn at least one line tall, and items that
  overlap as drawn share the columns of their run (each takes the first free column at its start,
  the way calendars do). A mark is a bar at the block's left in the accent role. The "now" line is
  drawn under the blocks so their titles stay readable, with an arrow in the hours' gutter; the
  OS moves it each minute through the app's timeout (`tl_due`/`tl_tick` beside the countdowns').
- **The pen:** a drag of more than 4 pixels on an empty part scrolls; a tap there gives the minute
  under the pen, rounded down to the step. A tap on a block chooses it. With `PDA_TL_MOVE`, dragging
  a block moves it by whole steps (kept inside the day), its bottom 5 pixels move its end; near the
  top or bottom edge the day scrolls under it. Fixed items are only chosen. The news is packed into
  the posted event (item + 1 | what << 8) so two quick gestures never mix.
- **For apps:** `pda_ctl_timeline` (64 items on the app heap, 47-byte titles), `pda_timeline_add`
  / `_set` / `_get` / `_remove` / `_clear` / `_count` / `_choose` / `_chosen` / `_scroll`;
  `PDA_EVT_CONTROL` with value = item or -1, x = minute, key = `PDA_TL_TAPPED` / `_CHOSEN` /
  `_MOVED` / `_RESIZED` (the item already has its new times). Lua `pda.timeline{...}` (times as
  minutes or `"H:MM"`), `pda.timeline_*`, `control(id, item, minute, what)` with `what` a word.
  `sdk/examples/dayplan.pda`, `tests/ui/timeline.txt`.
- Date Book keeps its own day view for now (its rows, untimed events and repeats are its own);
  moving it onto the timeline is a later choice.

## 2026-12-18: Token fields, as built (item 7, `pda.h` revision 57)

- **The toolkit:** `ui/tokens.c`, a `UI_GADGET` like the timeline: chips (rounded, the std font) that
  wrap from line to line and the room after them; more lines than fit scroll to show the room (or the
  chosen chip). Typing is the grid's way: a modal loop with a one-line field (`UI_S_FIELD_SUGGEST`,
  the app's choices from `pda_ctl_set_items`) in the room, so editing, accents and suggestions are a
  field's. Return, Tab, a comma or a semicolon ends a token; Return takes the suggestion. A chosen
  chip widens for its x (the layout may move; the user sees where the x went). Duplicates are
  refused with case and accents ignored (`ui_str_starts` both ways).
- **Taps while typing:** a tap on a chip of the same box ends the typing and chooses it; a tap
  outside is handed on. That showed a fault the grid shared: the pen down was posted again behind
  its own pen up (the simulator's `tap`, and on the device a slow redraw, queue both at once), so a
  button stayed pressed. `ui_modal_wait_up` / `ui_modal_pass_tap` now wait for the pen up and post
  both in order (grid.c uses it too); a token field posts the tap after its news, so the app hears
  of the last token before the button that ended it.
- **Focus:** a tap on a token field takes the typing focus from fields; while a token is chosen,
  written characters go to it (Backspace takes it out, a letter starts typing). A tap elsewhere lets
  the chosen token go.
- **For apps:** `pda_ctl_tokens`, `pda_tokens_add/get/remove/clear/count`; news one event per change
  (value = index, key = `PDA_TOK_ADDED/REMOVED/CHOSEN`). Lua `pda.tokens{...}` (`tokens`, `suggest`,
  `hint`), `pda.tokens_*`, `control(id, index, what, text)`. `sdk/examples/sendnote.pda`,
  `tests/ui/tokens.txt`. Mail and Messages' recipients could use it later.

## 2026-12-18: Step-by-step pages, as built (item 7, `pda.h` revision 58)

- **The toolkit:** `ui/steps.c`, a `UI_GADGET` over the whole page that draws only its heading (the
  step's title in bold, "2 of 4", a strip with a piece per step, those reached filled) and its
  buttons (Back at the left from step 2 on, Next at the right with the default button's thick frame,
  Done on the last step), drawn by the toolkit's own button code so they look like every other
  button (and follow Comfort's larger buttons). It does not paint the page between, so the controls
  stay; they come after it in the form, so taps reach them first (hit tests run from the last
  control). A step not ready greys Next or Done (half its pixels in the background colour) and
  taps on it do nothing.
- **Controls on steps:** the tab row's mechanism: `pda_ctl_set_tab(control, steps_id, step)`
  (`apply_shown` asks the steps control for its current step), so hiding, showing and the keyboard
  focus work as for tabs. Lua takes `steps = id, step = n` as well as `tabs`/`tab`.
- **For apps:** `pda_ctl_steps` (titles borrowed), `pda_steps_go/current/set_ready/body`;
  `PDA_EVT_CONTROL` with value = the step shown and key = `PDA_STEP_NEXT/BACK/DONE`; Done leaves
  the last step shown, for the app to save and go on. "Back", "Next", "Done" and "%d of %d" were
  translated already. `sdk/examples/partyplan.pda`, `tests/ui/steps.txt`. The welcome screens and
  Settings' set-up pages could use it later.

## 2026-12-18: Folding sections, as built (item 7, `pda.h` revision 59)

- **The toolkit:** `ui/section.c`, a `UI_GADGET` as tall as the heading: a triangle (down open,
  right closed), the title in bold cut short to fit, a note at the right (apps keep a count there,
  so a closed section still says something), a line under; dark while pressed.
- **Folding:** done by `pda_api.c`, which owns the controls. The app lays the form out as if all
  were open. Each control remembers how far closed sections moved it (`fold_dy` in its slot, which
  fitted in the slot's padding), so its "all open" place is `r.y - fold_dy` whatever a pane's
  scrolling or `pda_ctl_move` did since; `fold_relayout` works out every control's move from the
  closed sections above it in the same pane (or outside panes) and applies the difference. That
  keeps it right whatever order the app made things in: it runs before the form's first draw and
  after every fold. A pane measures its content from its visible controls, so it gets shorter by
  itself. Members join through the tab mechanism (`pda_ctl_set_tab(control, section, 0)`, Lua
  `section = id`); a section can't join a section.
- **Focus:** a fold that hides the field with the cursor takes the cursor away (typing went into
  the hidden field before; the screen test checks it).
- **One at a time:** `PDA_SECTION_ALONE` closes the other `ALONE` sections on opening, without
  news for them (the app can ask `pda_section_is_open`). Its flag lives in the section's own
  struct: the control table's 64 KB is full to the byte.
- `sdk/examples/campsite.pda` (four sections in a scroll pane), `tests/ui/sections.txt`.

## 2026-12-18: Field checks, as built (item 7, `pda.h` revision 60)

- **When:** a field is checked once the cursor has left it (or `pda_form_check` ran), and from
  then on after every event, so a message goes as soon as the text is mended. Before that,
  nothing nags while the user is still typing for the first time. `pda_form_check` puts the cursor
  in the first field with a problem on the page (above, then left; in a pane, scrolled to it).
- **What:** needed, a whole number in a range, a length in characters (UTF-8 counted), an email
  address (something@something.something, no spaces); `ui/fieldcheck.c`, unit-tested by
  `tests/unit/test_fieldcheck.c`. NUMBER and LENGTH share min/max, so not both. The app's own
  message (`pda_ctl_set_problem`) goes first and stays until the app clears it. The six messages
  have rows in `strings.tsv` (all ten languages).
- **Look:** the field's dotted line becomes a solid 2-pixel line, a "!" in a rounded square at the
  right of its first line, the message in the small font under the field, running to the app
  area's right edge so a narrow field's message still fits; drawn in the alert-icon role (red in
  colour). The form calls a new `field_after` hook after drawing any field, so the mark survives
  every redraw (typing, scrolling, focus). A message that goes clears its strip and draws again
  any control under it.
- **Storage:** 64 checks in a table on the app heap from the first check (the control table has
  no room left), emptied with the controls.
- No events: apps that want to know ask `pda_ctl_get_problem`. `sdk/examples/bookclub.pda`,
  `tests/ui/fieldcheck.txt`.

## 2026-12-18: Rich-text fields, as built (item 7, `pda.h` revision 61)

- **The text stays Markdown, exactly as typed:** no new file format, Memo Pad's `.md` files and
  Desktop read the same; only the drawing changes. The alternative (hiding the marks, styled runs
  kept apart from the text) would have needed a format of its own and a field whose cursor maps
  over hidden characters.
- **Every character keeps its width:** a field measures with one font, so styles that would change
  widths (a bigger heading font) were left out. Bold is the line drawn twice a pixel apart,
  italic the same glyphs slanted (`ui_glyph_draw_slant`), struck a line through, code a box;
  headings bold; list marks drawn as a bullet and quote marks as a bar over their letters; other
  marks greyed (half their pixels). Wrapping, the cursor, taps, selection and undo are a plain
  field's, untouched. `ui/fieldrich.c`, drawn over each line's plain text in `draw_field`.
- **Reading:** per paragraph; `**`/`__` bold, `*`/`_` italic (not inside words, not with a space
  inside the mark), `~~`, backticks (nothing inside code), `# `, `- `/`* `/`+ `, `> `; Memo's
  `- [ ]` boxes stay Memo's. An unclosed mark is plain text. `tests/unit/test_fieldrich.c`.
- **Commands:** marks around the selection, or taken away when they are just outside it, or
  inside it at both ends (a double tap chooses the word with its marks), or around the cursor's
  span; an empty pair at the cursor otherwise. Line kinds go on every line touched, or come off
  when all have it (another kind is replaced). One undo step each.
- **Where:** the OS's Format menu after Edit while a rich field has the cursor (B and I as
  letters unless the app's menus use them; the command stroke works), and
  `pda_field_format`/`pda_field_formats` for an app's own toolbar. Lua: `rich = true`,
  `pda.format_text`, `pda.text_formats` (`pda.format` already formats times). Seven menu words in
  `strings.tsv`. Memo Pad could turn it on later (a choice for the user).
- `sdk/examples/notebook.pda`, `tests/ui/richtext.txt`.

## 2026-12-18: Date ranges, as built (item 7, `pda.h` revision 62)

The last of item 7's UI elements.
- **Dates as YYYYMMDD whole numbers** (`20270612`): readable in a debugger and a file, sorted
  correctly as numbers, and free of time zones; `pda_date_add` and `pda_days_between` do the day
  arithmetic apps would otherwise each write. 1970 to 2099, like the date selector. Lua reads them
  past its usual ±100,000 limit (`check_ymd`).
- **The picker** (`ui_pick_date_range` in `ui/pick.c`): a month with arrows rather than the date
  picker's year and twelve month buttons, to make room for the two ends: **First day** and **Last
  day** as push buttons that say which end the next tap sets. A tap sets the first and goes on to
  the last; a tap before the first day moves the first (so two taps always make a range, in either
  order of thinking). The band is a line over and under the days between, from the middle of each
  end, so it reads in mono; the ends are filled. The count ("4 days") at the bottom.
- **A limit** (`max_days`): a last day past it stops at the limit, as a booking form would.
- **The selector** is a `UI_SELECTOR` like the date selector, "first – last" with an en dash, one
  date when they are the same day. A new range sends `PDA_EVT_CONTROL` value 1; Lua's
  `control(id, first, last)`.
- `sdk/examples/getaway.pda`, `tests/ui/daterange.txt`. Four words in `strings.tsv`.

## 2026-12-18: Wi-Fi sync for Desktop, as built (device side)

The user's choice of 2026-12-17 (PDA Link over TCP, mDNS, paired once with a code, encrypted)
built in the OS; protocol in `docs/link.md` "Over Wi-Fi".

- **Cryptography is ours** (`os/x25519.c` on `os/fe25519.h`, the field code moved out of
  `os/ed25519.c`; `os/linksec.c` for the pairing and the sealed frames, with AES-256-GCM and
  HMAC-SHA256 from `os/crypto.c`), so Desktop uses the same C through `firmware/shared.cmake`.
  No new library.
- **Numeric comparison with a commitment**, both users confirm: six digits, as Bluetooth's. A
  computer cannot pair unless the device's Pair Computer dialog is open.
- **HAL_VERSION 7:** `hal_net_listen`, `hal_net_unlisten`, `hal_net_peer`, `hal_net_advertise`,
  `HAL_NET_EV_ACCEPT`, a third connection (`HAL_NET_MAX` 3) and `hal_linknet_area()` (80 KB of
  PSRAM: the frames in and out). The RP2350 port uses lwIP's `tcp_listen` and its mDNS responder
  (`pico_lwip_mdns`, BSD like the rest of lwIP; `LWIP_IGMP`). Untested on hardware.
- **`os/link.c` serves any transport** (`link_tp_t`; Bluetooth and Wi-Fi): one sync session at a
  time, the other gets `busy`. The Phone Sync screen says "Desktop Sync" with a laptop for a
  computer, and tells the user when it goes away.
- **Settings ▸ Desktop Sync** (`apps/desksync`): On/Off, the address, Pair Computer..., the paired
  computers (up to four, `/flash/linkpc.txt`) and Forget. Off by default.
- Tests: `tests/unit/test_linksec.c` (RFC 7748's vectors, a go-between, replayed and changed
  frames), `tests/ui/desksync.txt` with the fake computer `sim/linkpc_fake.c` (script `desktop`).

## 2026-12-18: A list of devices to come

The user asked for a list of the devices (and kinds of devices) that might run Almanac someday:
first a **tablet** (a larger screen; little else changes), then a **cellular flip phone** (small
screen, T9-style keypad, no writing area on the screen, microphone, speaker, buzzer and vibration,
cellular). Kept in `docs/devices.md` with what the OS has already and what each still needs (keys-only
use of every app, T9 entry and voice calls for the phone; a panel and layouts for the tablet). No dates.

## 2026-12-18: Desktop's Device page, the device side

Plan item 8's "device page" (battery history, card space, installed apps and updates in one place).
The device describes itself in one JSON object (`os/devinfo.c`, `docs/link.md` "Device summary"): a
new file on the card, `PDA/.device.json`, written when USB sync starts and after a sync over the
link, and a new link request `device` that answers it any time. The power history is cut to 14
days and to what fits a Bluetooth message. Desktop's page reads the file, asks for a fresh one over
Wi-Fi or Bluetooth, and finds app updates in the store lists it already has.

## 2026-12-18: Voice memos to text in Desktop

Plan item 8's "voice memos (local transcription only)". Desktop uses **whisper.cpp** (MIT, a
submodule there, CPU only, built optimised even in debug builds) with a Whisper model the user
downloads once from Hugging Face (Tiny to Small, English-only or any language; Base, English by
default; or a model file of their own). Nothing recorded leaves the PC. The text is a new file on
the card, `PDA/voice/<name>.txt` beside the recording (`docs/audio.md` "Transcripts"), so the
device can use it: Voice Memo's Attach to New Memo includes it, and renaming or deleting a
recording carries its text along. Desktop's Voice tab lists the recordings with their text,
transcribes chosen ones or all without text in the background, lets the text be corrected, and
makes a memo with a link and the text, as the device's Attach to New Memo does.


## 2026-12-18: Calendar and contacts accounts in Desktop

Plan item 8's "CalDAV/CardDAV accounts". Desktop syncs the open folder's Date Book, To Do and
Address with a CalDAV/CardDAV server itself (Qt Network and Qt Xml, no new library), finding the
collections through `.well-known`, the principal and its homes. **The rules are DAV Sync's**
(`../Almanac-Apps/crates/dav/src/plan.rs`), ported line for line, so a record synced by the device
and by Desktop is treated alike: a change beats a deletion, both copies are kept when both sides
changed, first syncs are matched by UID with the newer winning. Private records are sent only when
the account says so; encrypted (sealed) ones never. Passwords are kept in Desktop's settings when
the user chooses (as mail programs do) or asked for each time. Nothing changed on the device or in
any file format; a to-do's `"parent"` goes out as `RELATED-TO` (Desktop's import/export too).
Google's CalDAV (OAuth) is not supported.

## 2026-12-18: Encrypted private records on Desktop

Plan item 8's last part. Desktop runs the device's own sealing code: File ▸ Unlock Private
Records… takes the Security password or the recovery code, the key stays in memory only (forgotten
by Lock, quitting or opening another card), and the tabs show and edit the records, sealed again on
saving. **Every sync holds the key aside** (`seal_hold`, new): records travel sealed exactly as
stored, never written open into the computer's folder or sent to a calendar server, and the sync's
checksums stay stable. Doing so found that a card with encryption on could not be synced to a folder
at all (the beaming exports refuse sealed records), so the database code gained "kept" exports that
copy them as stored, and `todo_db_parse` keeps a sealed item to add it back as it was. The command
line opens them with `$ALMANAC_PRIVATE_PASSWORD`.

## 2026-12-18: Expenses' records for card apps (pda.h revision 63)

Plan item 11's Budget card app is built on Expenses rather than keeping spending of its own, so
nothing is typed twice. Card apps could not read `expenses.csv` (the records API had events,
contacts and to-dos), so **revision 63 adds one value, `PDA_REC_EXPENSE`**, to the same calls and
the same permission: a record is one line of `expenses.csv` in its column order without the line
end, the ID first (left out to add one). Expenses have no change times and no Private mark; a
deleted one goes to no Trash, as in the app. The permission question now names expenses too.
`exp_db_parse_row` reads a row's ID, and `exp_db_put` keeps a new row's own ID when no row has it
(a scanned code with an ID keeps it as well). The file format is unchanged.
One function came with it, `pda_records_read(kind, first, out, cap)`: the records calls read
the file again each time, so reading a thousand expenses one `pda_record_get` at a time would
read it a thousand times; this gives many records' texts in one call (each ended by a `'\0'`,
a locked one empty).

## 2026-12-19: Keys kept in the device for card apps (pda.h revision 64), and Chat's account keys sealed

Card apps can only write to the card, so anything they save is as readable as the card. The user asked
for Chat's Mastodon account key not to be plain text, and chose **both** protections offered: a key from
the device always, and a password of the user's as well if they want one.

- **`pda_app_key(out)`** (Lua `pda.app_key()`, Rust `pda::crypto::app_key()`): HMAC-SHA-256 of
  `"almanac app key 1:<id>"` with 32 random bytes in `/flash/appkey.bin`, made the first time an app asks.
  Each app gets its own key and never the secret. The file is not on the card and not in
  `os/backup.c`'s list; Settings ▸ Reset doesn't touch it (it has only settings). A failed read gives
  `PDA_E_IO` and never a new secret. Restoring a card onto another Almanac means signing in again.
- It protects a card that is lost, copied or backed up. It does **not** protect against somebody with the
  whole device: the flash chip can be read out over BOOTSEL, and any package with the same id gets the same
  key. Hence the optional password.
- **Chat** (its `keys.rs`): the tokens are sealed with a random key, itself sealed in `key.txt` with the app's
  key, or with HMAC(app key, PBKDF2(password)) when there is a password, so changing the password rewrites
  one small file, and the password can't be guessed from the card alone.

## 2026-12-19: The flip phone's layout and its mode in the simulator

- **The user's choices:** a 2.8" 240 × 320 screen; no touch; number keys, two soft keys, a 4-way pad
  with OK, Call, End, Back, side volume keys and three shortcut keys; a small black-and-white lid
  screen. Signing certificates for Studio wait until the device is sold.
- **As built** (`docs/phone.md`): raw keys become the events apps already know (`os/keypad.c`), so
  apps and `pda.h` did not change. App row 0 stays 0: the status line is kept as the framebuffer's
  last rows and shown first. A closed phone dozes rather than turning off, so texts arrive.
- `hal_keypad()` and `hal_lid_*` are new in `hal.h`. `port/common` answers "none" for every port, so
  `HAL_VERSION` stays as it is.
- **Not decided:** chip, modem, parts, voice calls.

## 2026-12-19: Voice calls on the flip phone

- **The user's choices:** an incoming call rings and opens the call screen over whatever app is in use;
  opening the lid answers and closing it hangs up; voicemail and the speakerphone belong in the first version.
- **Voice never passes through the processor.** The modem's codec goes to the earpiece, speaker and
  microphone, so calls work while the OS is busy and need no new HAL. A cellular *module* on a handheld
  therefore has no calls: Calls is offered only with the phone's keys and a modem (`OS_APP_NEEDS_CALLS`).
- **New file:** `PDA/calls/calls.jsonl` (`docs/phone.md`). No `pda.h` change and no `HAL_VERSION` change.
- **`+CLCC` is the truth.** The modem reports changes by itself and is asked every 5 s, so one lost line
  can't leave a finished call on the screen. "NO CARRIER" while two callers are there says nothing about
  which one left, so then it asks.
- **Closing a ringing phone silences it** and does not decline, so opening it can still answer.
- The commands are from the A7670's manual and 3GPP TS 27.007, from memory, untested on a modem.

## 2026-12-20: Places for the keys in card apps (`pda.h` revision 65)

The user's choice (asked the same day): a call in the public API, rather than each app drawing its own
frame, or leaving such apps to the phone's pointer.
- **`pda_key_spots`**: the app lists what it draws and the pen can tap: rectangles, or grids of equal
  cells, 64 at most. The system moves a frame with the arrows, between the places and on to the
  controls by the same rule as between controls.
- **OK is the pen** at the frame's middle, down while the key is down, so holding works too (a mine
  flagged, a menu) and apps keep one path for taps.
- **Edges**: past a side with more to scroll to, the arrow comes to the app as a key. All four on one
  place is a map; Back then leaves it for the controls.
- **The frame** is laid over the picture as it is sent (like the pointer), so no app has to redraw
  under it: two dark pixels between light ones, around the outside of places smaller than 16 pixels.
- With a touch screen the call does nothing and returns 0. A keyboard's arrows there do not use it yet.
- `ui/keyspots.c`; `sdk/examples/tiles.pda`, `tests/ui/flipspots.txt` (`tests/ui/keyspots/places.pda`).
- Found on the way: the ring under a control near row 240 left its bottom line behind in an app given
  240 rows.

## 2026-12-20: The flip phone's camera and its standby time

The user's choices, after a plan was talked through the same day:
- **Camera: option A**, the camera module's own board (an ESP32-S3 and a 2-5 MP sensor) inside
  the phone, running `modules/camera/` over a UART with its own power switch. The OS sees it as a
  built-in part, so nothing in the link, the apps or `pda.h` changes. About $4-6 a phone.
  Rejected: the sensor wired straight to the main chip (the RP2350 has no camera interface, and the
  JPEG and QR work would land on it).
- **On the outside of the lid**: facing away from the user while the phone is open. **No front camera** (user,
  2026-12-20): with the phone closed the lid camera faces the user.
- **Standby: at least two weeks** with the modem listening for calls and texts; the battery's size
  follows the whole phone's size. PSM and long eDRX are not used (they would delay calls by minutes).
- **VoLTE is required**: calls without it need 2G or 3G, which are switched off in many countries. A
  modem without VoLTE on the carriers' lists is ruled out.
- **Ready for 5G-only areas**: the modem on its own board or a common footprint so a RedCap (5G NR
  Light, VoNR) module can replace it; `os/cell.c` and `os/call.c` keep to the standard 3GPP AT
  commands (27.007 / 27.005), with a module's own commands behind a small table; nothing assumes 2G/3G.

## 2026-12-20: A closed phone sleeps; the small screen's settings; a flashlight

The user's choices (after Battery Use showed a closed phone dozing at about 20 mA):
- **Real sleep while closed**, as a **setting**: Settings ▸ When Closed, **Sleep** (the default) or
  **Doze**. Sleep stops the processor in place between events (`hal_power_nap()`, new in `hal.h`), all
  memory and pins kept, so nothing restarts and a call rings at once; it wakes for the modem, the lid, a
  side key, USB, the charger and the RTC (the small screen's minute, alarms). Chosen over turning off
  with an OS restart (Pstate) each minute and each text: slower to ring and more work each time.
  Music, a GPS track or a call keep it dozing awake. The board's `hal_power_nap()` waits for Phase 2.
- **The small screen on or off** while closed (`lid.screen`), and **whether a side key shows it**
  (`lid.keywake`) for 10 s; a ringing call always shows. With the small screen on, the side keys stay
  the volume. Two settings rather than one with three choices (the user's pick).
- **A flashlight**: a white flash LED beside the lens on the outside of the lid with a small flash
  driver (SGM3140 / AW3641 class) on the main chip's pins, so it works without the camera board on
  (rejected: on the camera board, which would have to be powered; a plain LED and transistor, dimmer,
  no flash). Turned on from the launcher's quick button (on a phone, its Options menu: no quick
  buttons there), a side key held a second while closed, the Flashlight app (`apps/flashlight`), and
  Camera's **Flash: On**. Three brightnesses. The part `torch_pwm` and `hal_torch_*`; no `pda.h` change.
  `docs/phone.md` "The lid" and "Flashlight".

## 2026-12-20: Making games (Studio and `pda.h` revision 66)

The user asked for every suggestion made for game makers: a tilemap editor with a resizable grid and
snapping, a sprite editor with animation, a game runtime on the device (maps, sprites, collisions, the
camera), a game loop and held buttons, tunes and effects, scenes, game tools in Studio (boxes, frame
rate, slow motion, frame by frame, recorded keys), saves and high scores, starters and a guide chapter,
then particles and paths. Their answers: **Tiled's format** for maps and tilesets (`.tmj` / `.tsj`, so maps
open in Tiled too), the runtime **in `pda.h`** (revision 66: one fast implementation for Lua, C and Rust),
and the order left to Claude: the runtime first. Plan: `docs/games.md`.

## 2026-12-21: The flip phone's lid screen: e-paper preferred

The user asked whether e-paper would suit the phone's screens. **Main screen: no** (typing, scrolling and the
call timer need fast changes; slow updates, ghosting and the refresh's flash, slow in the cold; the PDA ruled it
out for the same reasons, 2026-11-24). **Lid screen: e-paper preferred** (user: a flat-battery picture that
stays with no power, readable in sunlight). It costs less than a memory LCD (about $6 against $7-9.50) and the
power differs by under 1 % of the standby budget. The part is chosen with the phone's other parts. Details and
the firmware work: `docs/phone.md` "The lid screen: e-paper or memory LCD".

**Then (user, 2026-12-21):** two lid-screen options, **front-lit e-paper** (the one hoped for) and **a memory
LCD**; **test both**, and both may be sold as options, perhaps as **kits** instead of finished phones. Plain
e-paper is not an option. One firmware for either: the lid panel is a part chosen in the device's parts list
and in Settings ▸ Parts; the e-paper's front light is its own part (`lid_light_pwm`).


## 2026-12-21: Morning answers: the schematic, US carriers, the price, the name

- **Rev 0 schematic: go ahead** (user). It is drawn block by block, as CLAUDE.md §10 says; the plan and the
  order of the blocks are in `hardware/rev0/README.md`.
- **Phone modem: the United States first**, where it will be sold, and **as many carriers as possible**
  (user). The modem must be certified on AT&T, T-Mobile and Verizon, with VoLTE on each; `docs/phone-parts.md`
  "For the United States".
- **Price: the current one is acceptable for the full device** (user). The 4.4" screen stays, and NFC, Qi and
  IrDA stay built in: they matter to what the device is for. **Cheaper versions come later**, perhaps an
  "Almanac Lite" with fewer parts built in; `docs/cost-review.md`'s savings are kept for it. The "under
  $100" target in CLAUDE.md §2 now belongs to that later version.
- **Name: Almanac is kept** (user); no longer a placeholder. The web address, and the trademark search, come
  later (`docs/licensing.md`).

## 2026-12-21: The Pico Plus 2 W has no inner pads (a finding; the new pin plan waits for the user)

Starting the Rev 0 schematic, Pimoroni's own schematic and pinout showed that the module brings out **only
GP0-GP22 and GP26-GP28** on its 40 edge pins. GP30-GP39, GP44 and GP46 are not connected; the "inner pads"
of the 2026-11-25 plan came from a NuttX page and a `pins.csv` that were wrong for this board (they were marked
"to confirm"). GP26-GP28 are joined to the ADC pins GP40-GP42 through 1 kΩ. A plan that fits all signals in the
26 pins (an 8-bit I2C expander for the slow enables, three inputs onto the TCA8418, a shared wake line, one pin
for both infrared transmitters) and a question on how the module is powered are in `hardware/rev0/README.md`.
`pins.h` is unchanged until the user decides.

## 2026-12-21: Rev 0's pin plan and module power approved; small items; names; carrier notes

- **The 26-pin plan in `hardware/rev0/README.md` is approved for Rev 0 only** (user). Rev 0 is the test board;
  **Rev 1 (the bare RP2350B, GP0-GP47) goes back to the earlier plan** with the 13 signals on their own pins
  (boost enable, front light, IrDA, buzzer, touch and keypad interrupts, RTC interrupt, battery and wheel ADC,
  sense enable, vibration), as first hoped. `pins.h` changes with the schematic (CLAUDE.md §10 rule 6):
  `devices/rev1/pins.h` then keeps today's map instead of including Rev 0's.
- **Module power: whatever is best for enough power and the least draw** (user). Chosen: **option A**, our
  3.3 V (the TPS63802, up to 2 A, ample for the radio's bursts of about 0.3-0.4 A) into the module's 3V3 pin,
  **3V3_EN held low** so its LDO is off (saves its 60 µA), and **the module's VSYS pin left unconnected**
  (joining it to the charger's output would let USB, through the module's diode, push back into the charger).
  Bulk capacitors at the module's 3V3 pin for the radio. The leak back through the off LDO into the module's
  VSYS sense divider (about 12 µA estimated) is measured at bring-up; if it matters, remove one resistor of
  that divider on the module (we read the battery with our own divider). Details in the README.
- **"SFTP"** stays the file-transfer app's name (user: "perfect").
- **Inventory's barcode column** in `items.csv` is approved (user; a file-format addition, written only when
  used, old files still load).
- **The meter header** in Rev 0's battery line is approved (user; block 2).
- **Home Assistant, Matrix and wallabag:** the user asked for other wording to swap in when the device is
  sold. Options (and Mastodon's) are in `docs/licensing.md` "Names to swap in before selling"; nothing changes
  until then.
- **Carrier certification:** notes for later, for when there is time and before the phone is sold:
  `docs/carrier-approval.md` (FCC, SAR, hearing aids, 911, PTCRB, each carrier's approval and VoLTE, WEA, the
  IMEI range).
- **Disk space** (user asked): old Claude Code versions in mise and build caches were cleared before KiCad is
  installed.

## 2026-12-21: Rev 0 schematic block 1 drawn (a draft)

The module and the skeleton (`hardware/rev0/sheets/01_module.kicad_sch`, KiCad 10): the module powered as
chosen (option A), I2C pull-ups, test points; ERC clean except the GPIOs later blocks wire. Found while drawing:
the module also pulls 3V3_EN up to VSYS with 100 kΩ, so option A's leak is about 40 µA, not 12 (still below the
LDO's 60 µA); two resistors on the module can be removed if the measurement says so (`hardware/rev0/README.md`).
Each later block wires its own pins and changes `pins.h` in the same commit.

## 2026-12-21: Rev 0 schematic block 2, power (a draft)

`hardware/rev0/sheets/02_power.kicad_sch`: USB and Qi through Schottky diodes into the BQ25185 (4.2 V, 500 mA
input, 400 mA charge, NTC at the battery), the TPS63802 for 3.3 V, the battery connector with its ESD diode and
the meter header, the switched battery divider, and the TCA6408A power-switch expander (moved into this block
from block 6). Firmware in the same commit: expander pins as ordinary pin numbers (`PORT_XPIN`, `hal/port.h`,
`port/common/xpin.c`), so the drivers needed no change; Rev 0's `pins.h` moves the enables and the battery
reading; Rev 1 gets its own copy of the earlier map. The display's chip select stays on GP22 and the buzzer is
to take GP20 (a swap of two plain outputs within the approved plan). Details: `hardware/rev0/README.md`.
kicad-happy installed (user allowed it) and run; findings triaged there.

## 2026-12-21: Rev 0 schematic block 3, the display and the front light (a draft)

`hardware/rev0/sheets/03_display.kicad_sch`: the LS044Q7DH01's FPC, the TPS61099 5 V boost (2M/499k divider,
2 uA instead of TI's 4 uA), EXTCOMIN through 10k from the RTC, and the TPS61160 front light at 10 mA full scale
(20 ohm; the LED current was open, CLAUDE.md §8 item 1: a first choice, easy to change). Pins: display on
GP8/GP9/GP22, front light GP27; the display's SCS and the buzzer swap GP20 and GP22 (both plain outputs: GP20
stays the card detect until block 7). The ADC twins of GP26/GP27 are floated by their drivers. Details:
`hardware/rev0/README.md`.

## 2026-12-21: Rev 0 is mine to decide; block 4, the clock

The user: "Do whatever you think needed (pin and CAD wise) for this first Rev 0 board since it's just for
testing. Rev 1 is where the exact hardware ... matters more." So Rev 0's blocks go on without a go-ahead each,
and the display's SCS stays on GP22 with the buzzer to take GP20.

Block 4 (`hardware/rev0/sheets/04_clock.kicad_sch`): the RV-3032-C7 with the CPH3225A supercap, as planned
(application manual 8.3); INT on the TCA8418's ROW4 as the approved pin plan said (`TCA_RTC_INT`), so the
clock driver can now take its INT from a TCA8418 pin.

## 2026-12-21: Rev 0 block 5, touch; PENIRQ on GP2, the module's INT on the TCA8418

`hardware/rev0/sheets/05_touch.kicad_sch`: the TSC2007 and the touch panel's connector. A change to the
approved Rev 0 plan, under the user's free hand for Rev 0: PENIRQ takes GP2 alone instead of sharing GP3 with
the keypad's INT, and the expansion INT moves to the TCA8418's COL8 (the connector's spare EXP_GPIO is not
wired on Rev 0; Rev 1 keeps both on their own pins). It avoids two drivers sharing one watched pin, which no
port supports yet. `docs/expansion.md` and `hardware/rev0/README.md` updated.

## 2026-12-21: Rev 0 block 6, buttons

`hardware/rev0/sheets/06_buttons.kicad_sch`: the TCA8418 with the 4 x 4 matrix (switch + diode at every
position, 9 fitted), INT as WAKE_INT on GP3, and its spare pins as the approved plan lists them. Module detect
moved to ROW5 (`TCA_EXP_DET`; `modules_conn.c` reads it there).

## 2026-12-21: Rev 0 block 7, the microSD card

`hardware/rev0/sheets/07_card.kicad_sch`: a TPS22917 load switch (not the TPS22916: its 0.78 mm WCSP is hard to
assemble on a carrier), the DM3AT socket in SPI mode with series resistors and pull-ups to the switched supply,
card detect on the TCA8418's ROW6 with an external 1M pull-up (the TCA8418's own would draw 31 uA with a card
in). `card_sd.c` reads detect from the TCA8418 (`TCA_SD_DET`).

## 2026-12-21: Rev 0 block 8, NFC

`hardware/rev0/sheets/08_nfc.kicad_sch`: the ST25R3916B from its datasheet's differential circuit, on a
TPS22917 load switch, with the antenna network's values as starting points to tune with the real antenna, and
the 2N7002 that lets IRQ pull WAKE_INT low (wake on NFC tap).

## 2026-12-21: Rev 0 block 9, infrared

`hardware/rev0/sheets/09_infrared.kicad_sch`: the remote's LED on its own load switch and an AO3400A, the TSOP38238
receiver fed from the expander, the TFDU4101 from Vishay's recommended circuit. IrDA TXD and the remote LED share
GP14 on Rev 0 (no pin left): the two PIO drivers take turns (`ir_pio.c`, `irda_pio.c`); IrDA RXD is GP21.
Rev 1 keeps separate pins.

## 2026-12-21: Rev 0 block 10, buzzer, vibration and wheel

`hardware/rev0/sheets/10_sound.kicad_sch`: a magnetic buzzer on GP20 and the vibration motor on the TCA8418's
COL4, each through an AO3400A with a diode across the coil; the brightness wheel fed from SENSE_EN into GP26.
`vibrate_pin.c` can drive a TCA8418 pin (`TCA_VIBRATE`).

## 2026-12-21: Rev 0 block 11, the module connector

`hardware/rev0/sheets/11_modules.kicad_sch`: a 2 x 9 2.54 mm header with a set pin order (`docs/expansion.md`),
EXP_3V3 from a TPS22917, and the module's lines isolated while it is off (BSS138 switches on I2C, 74LVC125A
buffers powered from EXP_3V3 on SPI, the UART and INT), so a module never depends on the firmware alone to
avoid back-powering (CLAUDE.md §3 rule 5). ESD at the connector. Rev 0 has no current limit on EXP_3V3.

## 2026-12-21: Rev 0 block 12, Qi; the schematic drawn

`hardware/rev0/sheets/12_qi.kicad_sch`: Rev 0 takes a ready-made 5 V Qi receiver module on a connector rather
than a receiver chip, which is still open for the final board (CLAUDE.md §8 item 3); a divider reports "power
present" on the TCA8418's COL5. All 12 blocks are drawn: ERC has 0 findings; kicad-happy 0 errors, 3 accepted
warnings (`hardware/rev0/README.md`).

## 2026-12-21: Rev 0 footprints

Every part on the Rev 0 board has a footprint: four of our own from the makers' land patterns
(`hardware/rev0/almanac.pretty`, `footprints.py`), the panel's connector changed to the Molex 54548-1071 (lower
contact, as Sharp asks; Sharp's Molex 51441 is obsolete), and the brightness wheel moved to a 3-pin connector so
the case can take any thumbwheel.

## 2026-12-21: Rev 0 LCSC numbers

Every Rev 0 part has an LCSC number (one table in `hardware/rev0/gen.py`) but the module, the panel's connector,
the backup supercap and the off-board thumbwheel, each noted. Substitutes chosen for stock: the front light's
inductor (Sunlord SWPA3015S220MT for the obsolete NR3015T220M), the NFC crystal (CL 10 pF, load capacitors 15 pF),
the IR LED (Everlight IR26-21C), the RV-3032-C7 grade LCSC sells. Details in `hardware/rev0/README.md`.

## 2026-12-21: Rev 0 assembly fee cut (user: "yes, do the hand-fit parts and make the changes")

JLCPCB's extended-part setup fee cut from 40 kinds to 23 (about $120 to $70 an order). Easy parts fitted by hand
(`Fit` = `hand`, `hardware/tools/jlc_bom.py` leaves them out of the JLCPCB BOM). Value changes for basic or
preferred parts, Rev 0 only: charge current 400 -> 300 mA (ISET 1k), front light 10 -> 9.1 mA (22 ohm), the
3.3 V divider (220k + 200k)/75k, the panel's 5 V divider (1M + 1M)/470k = 5.26 V (the panel takes 4.8-5.5 V),
2N7002 for BSS138 on the module's I2C, H5VLD3B for PESD5V0S1BA. Details in `hardware/rev0/README.md`.

## 2026-12-21: Rev 0 placement, a draft (user: "go ahead with the part placement")

`hardware/rev0/rev0.kicad_pcb` made from the schematic by `hardware/rev0/place.py` and every part placed. A
proposal, since the outline, connector positions and holes are the user's (CLAUDE.md §10 rule 7): an 80 x 130 mm
2-layer board behind the panel; machine-placed parts all on the screen side (one-sided assembly), hand-fitted ones
(module, connectors, buzzer) on the back with the battery bay; the module's USB-C at the bottom edge and its antenna
end kept free of copper. Details and what is still to check in `hardware/rev0/README.md` ("Placement").

## 2026-12-25: an FM/AM radio, built in and as a module (user: "Your plan sounds perfect")

A radio receiver: the Skyworks **Si4735-D60** (FM with RDS, AM, shortwave, longwave; I2C at 0x11). **Built in on the
full device** (Rev 1: its audio into the TLV320DAC3100, the headphone cable as the FM antenna, a ferrite loopstick for
AM, power-gated), and **a module** (product 0x000B: the chip, its own amplifier and jack, an ID EEPROM) for the cheaper
"Almanac Lite" and for Rev 0, which has no codec; Rev 0's schematic stays as it is. One OS service and one Radio app
for both, found with `part_src()`. **Approved by the user:** card apps get a radio API in `pda.h` (revision 69, with
Lua and the Rust SDK), and a new presets file, `PDA/radio/presets.json`. The driver is its own public MIT repository
(`github.com/BatteryJuice4/si4735-driver`, `third_party/si4735-driver`). Details: `docs/radio.md`.

## 2026-12-25: waking with a module in goes back to the user's app (user)

A module with the "open its app" flag that is already plugged in when the Almanac wakes from off used to open its app
again on every wake. The user: waking goes back to the app they were using, with an OS setting to change it.
**Settings > Parts > "Open a module's app on waking"**, off as it comes (`exp.open_on_wake`, `EXP_OPEN_ON_WAKE` in
`os/exp.h`); plugging a module in still opens its app. Test `tests/ui/expwake.txt`.

## 2026-12-25: PSRAM savings wait for the 16 MB build (user)
The 8 MB build has about 0.68 MB of static PSRAM free (`docs/memory-audit.md`). The user: don't spend effort on
PSRAM until it would actually affect the **16 MB** version (Rev 1; 1.4 MB free there). The four ways to win room
back in the audit stay listed but are not to be raised or built until then. Card apps are not part of this
figure: they load into the app heap only while they run (Chat 1.9's 677 KB passes its tests with the 8 MB profile).

## 2026-12-25: The final chip, the parts proposals, an own web address (user)
- **Final chip: the Espressif ESP32-S31, provisionally** (§8 item 4; `docs/speed.md`). Confirmed only after a
  development board has run the OS's port and given real speed and sleep figures; Rev 1 is not redrawn around it
  before then. Boards seen: Espressif's ESP32-S31-Function-CoreBoard-1 (no price found yet), Waveshare's
  ESP32-S31-Touch-LCD-4.3C (about $46-55). Rev 0 with the Pico Plus 2 W stays the test board.
- **Parts proposals accepted** (`docs/parts-proposals.md`):
  - **Front light: QT Brightek QBLP617-IW** (side view, 5 mA sort), four in series on the TPS61160, 22 Ω sense
    resistor (9.1 mA, tuned on the board). Azumo's front-lit panel is asked for a quote only for a batch of 100+.
  - **Qi receiver for the final board: TI BQ51013C** (Rev 0 keeps the ready-made 5 V module on J10).
  - **NFC beside the Qi coil:** a low-capacitance clamp pair on the antenna lines, ST's reference matching values,
    and the four-state scope check at Rev 0 bring-up. Open before it is drawn: the clamp's voltage. The antenna
    side of the matching network rings well above the 3.3 V supply, so a 5 V part at J7 would clip the NFC signal;
    the part is chosen from the antenna's swing (ST's matching tool, AN5592), or the clamp sits on the chip's side.
- **Web address: the project gets its own** (rather than GitHub Pages' address). Before buying: the trademark search
  (`docs/licensing.md` §3). Free on 2026-12-25: almanacpda.com, almanacpda.org, almanacpda.dev, almanacdevice.com,
  almanachandheld.com, almanacos.org, almanacos.dev, getalmanac.org. Taken: almanac.com, almanac.dev,
  almanac.computer, almanac.tools. A first look found no live "Almanac" registration for software or handhelds in
  the US (Apple's VISUAL ALMANAC, 1989, and Accrue's ALMANAC, 2016, both cancelled; Trademarkia, to confirm in the
  USPTO's own search); the EU, UK and Canada are still to search.

## 2026-12-25: Modules slot in like cartridges; NFC and Qi stacked on the back (user)
- **The expansion connector is a card-edge slot** at the **top rear**, behind the infrared parts, so a module slides
  in like a game cartridge; the module's own board edge is the plug. (No USB-C module connector was ever recorded;
  the parts list had it "TBD". A USB-C one was set aside: a charger or PC cable plugged in by mistake would put
  5-20 V on the bus pins, and a port shaped like USB that isn't USB breaks USB-IF's rules.) The 18 signals of
  `docs/expansion.md` stay; on the module's edge the GND fingers are longest (they meet first) and EXP_DET's
  shortest (it meets last), so a module is powered only once it is fully in. Still to choose: the socket part
  (parallel to the board, opening at the top edge), the cartridge's size and the case's slot.
- **The main USB-C stays at the bottom edge** (as drawn).
- **NFC and Qi share one place: a combined coil, centred on the back over the battery** (user), so two Almanacs held
  back to back, or an Almanac and a phone, line up for beaming. This **replaces the 2026-11-26 placement** (separate,
  the NFC loop at the top of the back, which the cartridge slot now takes). Ready-made combined coils exist:
  Würth WE-WPCC (760308 series, Qi 5/15 W + NFC on one ferrite) and TDK's WR...-NF receivers (one listed as being
  discontinued). The clamps, the four-state check and "NFC listening off on a pad" stay. Rev 0: its Qi part is a
  ready-made module with its own coil, so either the module's coil is replaced by a combined coil's Qi winding, or
  Rev 0 keeps the module's coil with an NFC loop laid around it; chosen with the parts in hand.

## 2026-12-25: The cartridge slot's part; Rev 0 placement redrawn
The slot is a **Samtec HSEC8-120-01-L-RA** right-angle card-edge socket (2 x 20 at 0.8 mm, a 1.6 mm module board
lying parallel to ours; LCSC C4808067, about $11.47; KiCad has only the vertical HSEC8, and the MECF "Horizontal"
footprints are vertical sockets too). The 18 signals of version 1 keep their meaning, with grounds between the
groups and 25-38 reserved (`docs/expansion.md`). Over $1: for the final board, look for a cheaper right-angle
card-edge socket (or 2 x 10, HSEC8-110, $8.52) before the pin-out is frozen. Rev 0's placement is redrawn around
it (`hardware/rev0/README.md` "Redrawn 2026-12-25"); the outline, holes and USB-C are unchanged, and still wait for
the user's approval with the new pictures.
- **Plating (user, 2026-12-25):** the final board's slot is the **-S** version (30 µ" gold on the contacts) for
  cartridges swapped often; Rev 0 may use the in-stock -L (10 µ"). Footprint from Samtec's recommended PCB layout
  (`hsec8-1xx-xx-x-ra-xx-xx-footprint.pdf`, rev AA), which replaced the placeholder pads.

## 2026-12-25: The bottom edge, the side keys and the thickness (user)
- **USB-C centred on the bottom edge on the final board**, for desktop docking stations later. **Rev 0 keeps its
  port at the bottom right:** it is the Pico Plus 2 W module's own USB-C, and centring it would put the module's
  RM2 antenna under the battery.
- **Two speakers on the bottom edge, one either side of the USB-C** (so a hand doesn't cover them), driven in stereo by
  a **TI TLV320DAC3101** in place of the mono TLV320DAC3100 (checked: SLAS666B, two 1.29 W class-D drivers into
  8 Ω, the same headphone driver and jack detection; LCSC C2651664, $1.78, ~11,800 in stock, against $1.88 and 329).
  Not pin-for-pin with the DAC3100 (the speaker pins and supplies differ): Rev 1's schematic is drawn for it. The
  driver runs both chips (`dac3100_set_chip`, upstream 47d8866; `AOUT_DAC3101` in `pins.h`). Rev 0 keeps its
  buzzer, moved to the bottom edge near the centre so the case can lead it to a bottom grille.
- **Power, volume + and volume − on the right side**: vol + at the top, vol − below, power below them, like most
  phones; **no power button on the front**; the brightness wheel stays on the left. Rev 0: three Omron B3U-3000P
  side-pressed switches (LCSC C963349, $0.46) at the board's right edge on the back, on matrix places
  ROW0/COL3 (vol +) and ROW1/COL3 (vol −) as well as the power key's ROW0/COL0 (`pins.h` KEYPAD_MAP). The OS already
  had `KEY_VOL_UP`/`KEY_VOL_DOWN` (used by the phone and the voice volume).
- **The device is 17-18 mm thick** (17.5 mm drawn), for a 10 mm module bay behind the board.
- **The slot board, checked against Samtec's drawing:** the HSEC8-RA holds the card's centre line 3.00 mm above the
  board it sits on (`hsec8-1xx-xx-x-ra-xx-xx-mkt.pdf` Fig. 1), so a module's inner face is already about 2.2 mm
  above ours. The first estimate (about 1.25 mm) was wrong, and the slot board was proposed to make up the
  difference. With a 0.2-0.5 mm plastic sheet as the floor, a module still has 1.4-1.7 mm for parts on its inner
  face without a slot board. **Left for the user to choose:** the socket straight on the main board (as drawn, no extra
  parts) or the approved slot board (taller inner-face parts, about 1.5-2.5 mm more under the card, but a 40-pin
  board-to-board connector and a second small board, and less room on the outer face in 17.5 mm).

## 2026-12-25: The headphone jack's place (user)
The final board's 3.5 mm headphone jack goes on the **bottom edge near the left corner**, about 10 mm in from the
side (seen from the front), beside the left speaker grille. It had been planned since 2026-12-16 but never placed.
Why there: the bottom edge has about 15 mm free at each end beside the USB-C and the grilles (a jack needs 6-7 mm
of width, 5 mm of thickness and 12-14 mm of depth); the cable leads down into a pocket, as on most phones; it
hangs straight as the FM radio's antenna; and on the left it is away from the power and volume keys on the right.
Rev 0 has no codec, so no jack (its sound goes through the audio module or Bluetooth). Shown in the concept
renders (`hardware/concept/`).

## 2026-12-25: The slot board, the case lip and the click detent (user)
- **The slot board is built** (the user: if it gives module makers more freedom). It is **soldered**, not plugged
  in: a 1.0 mm board carrying the socket, with 40 castellated pads soldered to the main board's J9. It lifts the
  cartridge 1 mm (inner-face parts up to about 2.6 mm), and a later socket needs only a new slot board. A plug-in
  slot board (a board-to-board connector) was set aside: about 4 mm inner but a 19 mm device, or 3 mm outer at
  17.5 mm. **The device stays 17.5 mm.** Estimated $1.50 a board (over the $1 line: accepted with the choice).
  `hardware/slot`.
- **The back of the case covers the lower half of the bay (about 10 mm)**, like a Game Boy Advance over its
  cartridges, so a heavy module can't lever on the socket or the board. Under the lip a cartridge is 1.4 mm
  thinner (outer-face parts up to 3.1 mm there, 4.5 mm above it).
- **A click detent holds a module in**: springy tabs on the bay's side walls catch a notch in each side of the
  cartridge's shell; it clicks in and comes out with a firm pull, no button. Sizes in `docs/expansion.md`.

## 2026-12-25: Rev 0's outline and holes approved (user)
Rev 0's board outline (80 x 130 mm, 2 layers, 1.6 mm, 3 mm corners) and its four M2 mounting holes at (3.5, 3.5),
(76.5, 3.5), (3.5, 126.5) and (52.5, 126.5) mm (from the top-left, seen from the front) are **approved**, with the
placement as drawn that day: the cartridge slot board at the top of the back, the side keys at the right edge, the
module's USB-C at the bottom right. They change only with the user's say (CLAUDE.md §10 rule 7). Next for Rev 0:
routing the non-critical nets, the user's critical sections (CLAUDE.md §10), the slot board's routing, then the
checks before ordering.

## 2026-12-26: Rev 0 becomes a 4-layer board (user)
The first 2-layer routing left 34 pieces of ground pour shut in by tracks, about 18 ground pins out of reach and
14 signals unrouted. **Rev 0 is now 4 layers** (the user): F.Cu (parts, signals), **In1.Cu a solid ground plane**
(layer type power), In2.Cu signals, B.Cu signals and ground pour; 1.6 mm, JLCPCB's standard 4-layer stack. Every
ground pin gets a via to the plane, and the outer pours only shield. The RM2 antenna keep-out now covers all four
layers. The outline, holes and placement approved 2026-12-25 are unchanged. Cost: the board row in the parts
workbook is now $3.50 (about $35 for 10 at JLCPCB; was a $1 2-layer estimate), so the base device is $161.58.
CLAUDE.md §10's "Rev 0 (2-layer OK)" is updated. Clearance is now 0.15 mm (JLCPCB allows about 0.1): at 0.2 the
charger's 0.4 mm-pitch pins had no room for a track.

## 2026-12-27: Rev 0 fully routed with fastroute; placement fixes and four keypad-chip pin swaps
The user asked for the whole board to be routed without hand work if possible, the parts CLAUDE.md §10 leaves to the
user included, with the user able to route some of it if needed. Rev 0 is now **fully routed: 0 unconnected, 0
copper DRC violations**, using the modified fastroute from the separate routing project (its note:
`hardware/rev0/routing-notes.md`, not committed). The connections left open before were placement faults, not
crowding: parts on the wrong side of the pin they serve. Fixed (Rev 0 pins and CAD are ours to choose,
2026-12-21):
- **U11 (NFC)** turned so its SPI side faces the Pico, with every passive beside its own pin (crystal, VD/VA/VRF/VAM
  and AGD caps, EMC filter, RFI caps).
- **TPS63802 loop** laid out as TI's example (SLVSEU9 section 10): L1 across SW1/SW2, Cin at VIN, Cout at VOUT;
  drawn by hand and locked. **Charger**: ISET/ILIM/TS parts on their pins' side in pin order; VSYS and VCHG_IN
  at 0.4 mm. **BAT_CONN** added to the Power net class (it was 0.2 mm, carrying the battery current).
- **U9 (TCA8418)**: **EXP_DET to COL6 and CHG_STAT2 to ROW5; RTC_INT to COL7 and CHG_STAT1 to ROW4**, so each signal
  leaves the chip on the side facing its other end (the user approved the first swap; the second is the same fix).
  `firmware/devices/rev0/pins.h` (`TCA_EXP_DET` 14, `TCA_CHG_STAT2` 5, `TCA_RTC_INT` 15, `TCA_CHG_STAT1` 4),
  gen.py and sheets 04/06; the drivers read the pins by name, so no other OS code changes; simulator tests pass and
  the firmware builds. Keypad diode D16 and KEY_RESET's pull-up R28 moved off U9's escape paths.
- **For the user to review**: the TPS63802 loop, J1 / BAT_CONN and the charger's thermal pad (§10's list as it
  applies to Rev 0, where the module carries the RP2350's regulator, QSPI, RM2 and USB). Details in
  `hardware/rev0/README.md` "Routing".

## 2026-12-28: assemble 2 Rev 0 boards; cases and buttons printed, models open source (user)
- **Rev 0: JLCPCB assembles 2 of the 5 boards** (and 2 slot boards). Two are enough for testing; the feeder fees are
  the same for any quantity ($3.07 per non-preferred extended kind on Economic, 24 kinds, about $74; 12 more are
  "preferred" and free), so the saving is the parts for 3 boards, about $83. **The NFC parts stay with JLCPCB**, not
  hand-fitted: a fault in NFC must not be blamed on hand soldering. `hardware/rev0/ORDERING.md`.
- **Cases:** the user prints the first Rev 1 cases in **PETG and/or ASA** (both survive falls better than PLA; ASA
  looks smoother). Later, **colours and variants are sold separately and printed and shipped by a service** (Slant 3D
  offers PETG, not ASA, so the colours offered there are ones that look good in PETG). **Swappable button packs** in
  other colours, printed the same way. **The models must print without supports**: services charge for, or refuse,
  support removal.
- **All 3D models (case, buttons) are open source**, so people can show off their own colours, cases and button
  designs: **CC BY-SA 4.0** (`hardware/case/LICENSE`). **The board designs: CERN-OHL-S-2.0** (`hardware/LICENSE`;
  scope in `hardware/NOTICE.md`; the generating scripts stay GPL-3.0-or-later). User, 2026-12-28.

## 2026-12-28: Rev 1's silkscreen and the logo (user)
- **Rev 1's silkscreen carries the Source Location**, `github.com/BatteryJuice4/Almanac`, with the name and revision
  (CERN-OHL-S asks for it where practical).
- **The Almanac logo** (to design) goes on the **final, sellable board** once the device is sold. The open licences
  don't cover the name or logo (`hardware/NOTICE.md`), so changed designs sold by others can't carry it.

## 2026-12-28: Rev 1 keeps Rev 0's NFC and Qi pair (user; Qi part reversed the same day, below)
- **Rev 1 uses the same NFC chip and Qi receiver as Rev 0:** the ST25R3916B and the ready-made 5 V Qi receiver
  module (J10, coil included), so both boards test one known pair and a fault found on Rev 0 applies to Rev 1.
- **The BQ51013C receiver on the board** (decided 2026-12-25) moves to the final board.
- Still open: the NFC clamps' voltage, from the antenna's swing measured on Rev 0 (`docs/parts-proposals.md`).

## 2026-12-28: the BQ51013C stays on Rev 1 after all (user)
- **Rev 1 gets the BQ51013C Qi receiver on the board** with the stacked NFC + Qi coil, as decided 2026-12-25. Reason:
  Rev 1 is the last test before the final board and the unit shown to backers on a crowdfunding page, so it should
  be the final design. This replaces the Qi half of the entry above; NFC stays the ST25R3916B on both boards.

## 2026-12-28: Rev 1's radio chip is the Si4732-A10 (user)
- **JLCPCB doesn't stock the Si4735-D60**, so Rev 1 uses its sibling **Si4732-A10** (SOIC-16, LCSC C2155558, about
  2,600 in stock, $2.73): the same bands (FM with RDS, AM, SW, LW), commands and I2C address, so the driver and the
  Radio app stay as they are. The other choices offered were JLCPCB buying the Si4735 elsewhere, or fitting it by hand.
- Drawn with Skyworks AN383's headphone antenna (LMATCH on the cable's ground, 2.5 kOhm beads on the other
  conductors) and its loopstick circuit; the radio's rail is switched off with its I2C isolated by two BSS138.

## 2026-12-28: Rev 1's mechanical layout and the test case (user)
- **Everything the case touches is where Rev 0 and the decisions put it** (`hardware/rev1/mech.py`, checked against
  `rev0.kicad_pcb`): the outline, the screen, the app keys and d-pad, the side keys, the wheel, the card slot, the
  infrared window, the cartridge slot, bay and lip, the battery and coil. New on Rev 1: USB-C centred, the two
  speakers either side, the headphone jack.
- **Mounting holes:** Rev 0's fourth hole at (52.5, 126.5) made room for its plug-in module; Rev 1 has none, so it
  goes back to the corner (76.5, 126.5), clear of the right speaker. **The headphone jack moves 3 mm further in**,
  13 mm from the case's left side instead of 10 (user's choice over three screws and a clip): the bottom-left corner
  can't hold both a screw post and the jack at 10 mm (the Date Book key on the front, the jack on the back).
- **The case is 18.0 mm thick**, the top of the user's 17-18 mm: the 17.5 mm drawn left no room for the resistive
  touch layer (about 1 mm) on the panel. Board front 11.6 + 2.2 under the panel + 1.64 panel + 1.0 touch + 0.3
  gasket + 1.2 front wall.
- **The screen window moves 1.4 mm left** of the glass's centre: Sharp's fig. 8-1 puts the active area 1.4 mm
  toward the edge away from the FPC (on the right). **Changed the same day (user):** the picture looked off-centre,
  so the glass moves 1.4 mm right instead (board x 3.8-79.0) and the picture and the window sit on the device's
  centre line (x 40). Rev 1's display connector and the panel's pocket follow `mech.py` PANEL at the layout.
- **Rules for Rev 1's layout found while modelling:** the USB-C's front 1.6 mm past the board edge (or a plug won't go
  fully in through the case); the board's centre under the d-pad (40, 116) free of parts (the pad's pivot rests
  there); 5.6 mm round the four holes free on both faces (the screw posts); the infrared receiver and the parts at
  the top edge under 5.2 mm on the front.
- Still open then: the speaker part, the thumbwheel part, a cradle for the AM loopstick, the coil's place, the
  infrared receiver's height, the detent's force. Settled the same day (next entry).

## 2026-12-28: Rev 1's open mechanical items (user: "solve all of the Still open things we can")
- **The NFC + Qi coil goes in the battery door** (user's choice of three): glued inside the door in a printed frame,
  so a battery swap leaves it in place. Its four leads go to a small tab on a pedestal of the door carrying two
  2-pin spring blocks (YZ188815093P-02025-03, LCSC C5200667, 2.5 mm pitch, 7.0 mm working height, through-hole,
  soldered to the tab with the coil's leads), which press on **gold pads** on the board's back: Rev 1's J121 (Qi)
  and J7 (NFC) become two pads each, no part fitted. The door's opening reaches 7 mm below the cell for them; the
  cell's lower rib is on the door; the latch moves right of the tab. The tab is a small board (ENIG): drawn the same
  day, `hardware/coiltab`, 24 x 6.5 mm, 0.8 mm. Its spring blocks' drawing gives a **2.54 mm** pitch (the pads on
  the main board follow: `ContactPads_1x02_P2.54mm`) and **120 g per pin**: about 4.7 N on the door for the four,
  for the latch to hold (lighter pins as the fallback). The door's opening now reaches 8.5 mm below the cell.
- **Speakers: Xinghuaxin 2015BOXCF-2P1.25** (LCSC C49247025, 8 ohm 1 W, 20 x 15 x 4.2, 609 in stock). Its drawing
  shows the openings on a 20 mm side, so each lies with that side along the bottom edge into a short duct to the
  grille (check the port on a sample). It comes with a 1.25 mm plug on 120 mm leads: **J102/J103 become Molex
  PicoBlade 53261-0271** (LCSC C177225) instead of JST SH.
- **Thumbwheel: Alps RK10J11R0A0H** (LCSC C470766, 10k, 14 mm knob, reflow), on the board's back, the knob 1 mm out
  of the left side, the housing in a pocket of the wall. **It moves from y 22 to y 30:** at 22 the knob would hit
  the module bay's wall. RV1 is on the board on Rev 1, J11 not fitted. 10k draws 0.33 mA only while it is read.
- **Infrared receiver: Vishay TSOP75238TR** (LCSC C511498), the SMD side-view member of the TSOP382 family (same
  AGC, same pins and filter): 3.0 mm tall where the TSOP38238 stands 8.3 mm and only 5.2 mm is free. Moved to
  x 60 inside the window. The TFDU4101 is 4.0 mm tall, so the window's notch is now 4.4 mm deep.
- **AM loopstick: Jiaxin SL4X30MW100T** (AN383 Table 17, the one for portable radios: 4 x 30 mm rod, 100 turns), in
  two printed saddles below the battery door; not at LCSC, bought from Jiaxin or a marketplace, its leads crimped
  for J120 (JST SH).
- **Detent force:** can only be found by printing: `case.py` writes `rev1/detent-coupon.stl`, four pieces of the
  bay with bumps 0.4, 0.6, 0.8 and 1.0 mm deep and a cartridge edge to push through them.
- The new footprints (TSOP75 side view, RK10J, contact pads) are in `rev0/almanac.pretty`, drawn from the makers'
  drawings: check each again before Rev 1's layout. ERC clean; case check clean.

## 2026-12-28: Rev 1's layout begins with the placement (user: "Start the Rev 1 board layout")
- The processor is still not chosen, so the layout starts with the **placement of everything else** and **keeps an
  area free for the processor block**: front, x 48-78, y 60-98 (about 30 x 38 mm, room for the RP2350B with its
  flash, PSRAM, crystal and regulator, or an ESP32-S31), with the radio antenna's keep-out at the right edge on all
  four layers where Rev 0's module had it. Routing waits for the chip: its pins decide most routes.
- Blocks sit beside what they serve: NFC (U11) and Qi (U130) next to the coil's contact pads J7 / J121 (short
  antenna lines), the charger and buck-boost by the battery plug, the codec and radio on the back between the jack
  (the FM antenna), the speaker plugs and the loopstick.
- To decide: the USB-C's shell legs 0.25 mm from the edge (or 1.35 mm overhang), the Qi footprint's 0.2 mm vias,
  and where the buzzer sounds out (or drop it). `hardware/rev1/README.md`.

## 2026-12-28: Rev 1's USB-C tab, thermal vias, buzzer and d-pad (user)
- **USB-C:** the board gets a **tab, 12 x 1.0 mm, under the USB-C** (x 34-46, 0.5 mm round corners), so the socket
  keeps its place (face 1.6 mm past the main edge) and its front shell legs, 0.25 mm from the old edge, get
  1.25 mm of board (rule 0.5). The case's inside wall is 1.4 mm beyond the edge, and nothing else of the case sits
  there (the speaker ducts are 11 mm or more from the centre). An outline change, asked for by the user.
- **Qi chip (and codec) thermal pads:** "whichever is safest and best for the part" (user). TI's own land patterns
  are kept, with their 0.2 mm vias in the thermal pad, for the BQ51013C and the TLV320DAC3101: the Qi chip turns
  the coil's losses into heat in its rectifier and regulator, and TI's pattern is what its thermal figures assume.
  Bigger 0.3 mm vias in a pad this small would wick more solder out of it. A rule in `rev1.kicad_dru` allows 0.2 mm
  in those two parts only. JLCPCB makes 0.2 mm holes; small holes may cost a little extra on the quote.
- **Buzzer:** the CUI CMT-8504 is a magnetic buzzer: it beeps but does not vibrate. So Rev 1 **drops it** and keeps the
  **coin vibration motor** (J8, already on the board: a pager/phone-style shaker). Alert sounds go through the
  speakers (firmware to write, `docs/audio-out.md`). Rev 0 keeps its buzzer.
- **D-pad:** stays round, with a **cross groove** on its top (old game-pad style) and a **dip in the middle**. A
  groove rather than a raised cross, because the cap prints top face down and a raised cross would need supports.

## 2026-12-28: Alert sounds through the speaker, a buzzer still supported (user)
- "Write the firmware for alert sounds through the speakers... a future version may have a buzzer, so it should
  remain an option in the firmware and only shown as an option in the OS if a buzzer is installed" (user).
- Alerts play on a buzzer or on the built-in speaker, whichever the device has (`hal_tone_outs()`). The choice
  (Settings ▸ Sounds, "Alerts: Buzzer / Speaker", setting `sound.out`) is shown only on a device that has a buzzer
  **and** a speaker: with only a buzzer, or only the speaker (Rev 1), there is nothing to choose. The buzzer at first.
- On the speaker an alarm or a call stops an app's sound on the codec (the app hears it paused); a message, a beep or a
  tick is not heard over it. Alarms at volume 90, the rest at the Speaker volume, never under 30. Always the speaker,
  so an alarm rings with headphones in. `docs/audio-out.md` "Alerts on the speaker".

## 2026-12-28: Apps' own notification sounds, the user's sound for each app, contacts' ringtones (user)
- "Let's also allow for apps to set their own notification sounds, as well as the user to set an override sound to
  play for a given app's notification (in the system settings) and also the option to put an app's notification
  sound back to the app's set default (not just the OS's default). Also, let's make setting ringtones and message
  notification sounds for each contact possible" (user).
- Asked and answered the same day: sounds are **tunes and recordings** (a recording plays on the speaker, its tune
  or the system's sound standing in on a buzzer); contacts keep theirs as **`X-ALMANAC-RINGTONE` and
  `X-ALMANAC-TEXTTONE`** lines in contacts.vcf (a file format change, approved); apps get **`pda.h` revision 71**
  (the manifest's `"sounds"` and `"notify_sound"`, `pda_notify_sound()`), and built-in apps their defaults the
  same way (Mail: Chime, Mesh: Chirp).
- What plays: the user's choice for the app, else the app's choice, else the app's own default, else the system's;
  an app that asks for no sound is not overridden. A text: the contact's text tone first; a call: the contact's
  ringtone, else the system's. The user's choices for apps in `/flash/appsounds.json` (backed up; emptied by
  Settings' reset of Notifications). `docs/alert-sounds.md`.

## 2026-12-29: Alarm sounds: Date Book events, Date Book, the Clock (user)
- "Add a ringtone choice to Date Book alarms too" (user). Asked the same day and answered: **each event may have its
  own sound, with a Date Book default** (a file format change, approved: an `X-ALMANAC-SOUND` line inside the event's
  `VALARM` in datebook.ics; other calendar programs keep it), and **the Clock's alarm gets a sound choice too**
  (setting `clock.alarm_sound`).
- The system gets an alarm sound as well (Settings ▸ Sounds ▸ Tones..., setting `sound.alarm`, the standard beeps at
  first). What rings: the event's, else Date Book's (Options ▸ Alarm Sound..., `datebook.alarm_sound`), else the
  system's; the Clock's, else the system's. A snoozed alarm keeps its sound through turning off in a setting, as the
  record kept through turning off has no room. `docs/alert-sounds.md`.

## 2026-12-29: Timer sounds; a list of Clock alarms; very high limits (user)
- "Let timers have their own alarm sound too. Also, is there a limit on how many alarms can be created? If so, make
  sure it's a very high limit" (user). The limits then: the Clock had one daily alarm, 8 timers, card apps 32
  reminders in all (4 each); Date Book events none. Asked the same day and answered:
  - **The Clock gets a list of alarms, up to 999**, each with a time, on/off, repeat days (or once), a label and a
    sound, kept in a new file `/flash/alarms.json` (the old daily alarm moves into it) and read when needed.
  - **Timers: a sound each, with a default for timers** (Clock ▸ Options ▸ Timer Sound..., `clock.timer_sound`; a
    `"sound"` key per timer in `/flash/timers.json`), the focus timer using the default.
  - **Timers up to 999, reminders up to 1000 in all and 64 per app**: `pda.h` revision 72 adds
    `PDA_REMINDERS_MAX` (64); `PDA_REMINDERS` keeps its value 4, as a constant's value never changes within an
    API version. Timers and reminders moved from SRAM into a PSRAM area (`hal_sched_area()`).

## 2026-12-29: Vibrate only, muted, and Do Not Disturb for each app (user)

The user asked for timers and alarms to be able to vibrate without sound, for that to be what
happens with the volume muted, and for Do Not Disturb to let chosen apps through, each with
vibrate only or sound (e.g. Clock alarms vibrating, a stocks or weather app still heard, the rest
silent). Choices (user): **muted = the volume at 0** (every alert vibrates only, alarms too);
**one choice per app** (Silent, Vibrate only, Sound) for all its alerts, kept in
`/flash/dnd.json`; **quiet hours become Do Not Disturb's schedule** (those who had them keep the
Clock and Date Book ringing); apps not chosen are **silent**, the **Clock vibrates** at first, and a
muted Wake to radio alarm **vibrates** instead of playing the radio. Also: "Vibrate only" is in
every list of sounds, and "None" no longer vibrates. `docs/alert-sounds.md`.

## 2026-12-29: Volumes, the volume bar, the schedule's bell (user)

The user asked for the crossed-out bell during Do Not Disturb's schedule, a vertical volume bar
when a volume button is pressed (gone a couple of seconds after the last press), and several
volumes (media, notification, call, ring) with the buttons changing the one that matters now, as
on Android. Choices (user): with nothing playing the buttons change **notifications**; a fifth
volume, **alarms**; **each volume at 0 mutes only its own alerts** (they vibrate); the bar can be
**dragged, and its icon shows every volume**. While a call comes in the buttons set the ring
volume (they silenced it before). `os/volume.h`, `ui/volbar.h`, `docs/alert-sounds.md`.

## 2026-12-29: The phone's keys on the volume bar; a media volume for each output (user)

While the bar shows, a phone's **Left/Right choose the volume and Up/Down set it** (Back
closes it). Each output **remembers only its media volume** (as Android), **each Bluetooth
device its own** (by address), and **headphones and earbuds start at 40** the first time to
protect hearing; the speaker and the module keep the current level.

## 2026-12-29: Wording in the style of Android / Pixel phones (user)

The user asked for the system's wording to read like a professional phone or tablet (NFC's "Does
not wake it" was the example). Choices (user): **Android / Pixel style** (short, plain, friendly;
a setting shows its state; a message says what happened and what to do; buttons stay Title Case);
**everything, the help pages too**; **all nine languages translated in the same voice**; done
**area by area** without a list to approve first. Card apps (`../Almanac-Apps`) were not part of
it. Rules kept: file-format keys (PNG text keywords, settings keys, JSON names) are never reworded;
the Terminal's shell output stays English like a real terminal; a message is one translatable
text, never pieces drawn on fixed lines (`ui_draw_text_para()`). `docs/history.md` item 68.

## 2026-12-29: Scroll bars on every list; apps borrow the front buttons (user)

The user asked for Settings' list to have a scroll bar with a thumb, so a long list doesn't need
many taps on its arrows; chosen: **every list that had only arrows** gets one (Settings, its
pages, pop-up lists, choosers). And for apps to **borrow the four front buttons** while open, as
Palm IIIxe games used the quick buttons: `pda.h` revision 73, separate keys with press, release
and "held now", given back when the app closes, **no permission prompt**; Home and Power stay the
system's. **On the phone** an app may borrow the shortcut keys, the soft keys and the number keys.

## 2026-12-29: Read Aloud with SVOX Pico (user)

The user asked for Reader to read books aloud, "simply understandable is fine"; chosen from the
options offered: **SVOX Pico** (Apache-2.0; English, German, Spanish, French, Italian; about 1 MB
of voice data a language on the SD card). Built: `os/speech.c` and Reader's Read Aloud. Memory: a
voice takes 1.9-2.5 MB with Pico's working memory, borrowed from the app heap while reading, so it
runs on the 16 MB board (Rev 1) and not on the 8 MB test board, under the 2026-12-25 rule (don't
spend PSRAM on the 8 MB build). Making it fit 8 MB later would mean reading the voice from flash
in place (a flash area of about 1.5 MB per voice) rather than into RAM.

## 2026-12-29: Audiobooks as a tab in Music (user)

Asked whether there was an audiobooks app, the user chose **an Audiobooks tab in the Music card
app** from the options offered: one folder a book in `PDA/audiobooks/`, its files the chapters,
playing on from where it was left, and a **speed control**; MP3 and Opus now, **M4B/AAC only after
a licence check**. What it needed from the OS became `pda.h` revision 74 (`PDA_DOC_AUDIOBOOK`,
places kept as for podcasts, `pda_media_speed`); the speed keeps the pitch (WSOLA, `os/stretch.c`),
50-200 %, belongs to the list playing, and Music offers 0.75x to 2x.

## 2026-12-29: The Bible app listens with Music's controls, and reads aloud where there is no recording (user)

The user asked for the Bible app to have the same player as Music (« -15s Pause +30s », the place
slider) and text to speech as a backup when a translation or edition has no recording. That
needed apps to reach the system's voices: `pda.h` revision 75 (`pda_speech_*`, `PDA_EVT_SPEECH`).
Choices made: a recording is found for a translation by its folder's name (`PDA/music/Bible/WEB`
for the WEB), else the one chosen; a chapter missing from it is read aloud; the voice follows the
translation's language; reading aloud stops when the Bible app closes (a recording goes on); while
reading aloud -/+ step a verse back or on and the slider moves by verses. Like Reader's, it needs
the 16 MB board's memory.

## 2026-12-29: The word read aloud is highlighted (user)

The user asked for Reader and Bible to highlight the word being read aloud. SVOX Pico has no
word-timing call, but its text takes `<mark name="..."/>` tags, which travel through its stages
with the sound; the last stage dropped them. A small hook there (`picodata_mark_hook`, a marked
change to the vendored source) reports each mark in step with the samples, so the OS knows the
word heard to within a 20 ms tick. Measured on a PC build first: the marks land at the words'
starts and add no pauses. For card apps, `pda.h` revision 76 (`pda_speech_words`,
`pda_speech_word`, `PDA_SPEECH_EV_WORD`, which comes only once asked for so older apps never see
it; and `pda_ctl_find_nth`, so Bible can highlight one occurrence of a word in its text view).

## 2026-12-30: Seven items (user), and Read Aloud on the 8 MB board

Asked what to work on next, the user chose all seven suggestions, in order: Settings ▸ Voices
(download the other voices on the device), Read Aloud in Memo Pad, Mail and the Browser, Now
Playing's « -15s Pause +30s », Read Aloud on the 8 MB board, a screen reader, Rev 1 blocks or
bring-up preparation, and clearing the simulator's test data (asking about anything the user may
have added). For the 8 MB board (item 4) measurements on a PC build showed what a voice needs:
its two files (0.8-1.4 MB), Pico's engine (a fixed 1,000,000 bytes, most of it buffers for a
sentence of up to 40 s) and 19 KB of its own; loading the files in pieces is not possible (Pico
keeps pointers into them), and making the engine smaller would cut a long sentence's sound. What
was done instead: Pico's own memory protection hook gives each of the three big blocks to the OS
(`picopal_mpr_alloc`, and the engine through it: a fourth marked change), and when the app heap
cannot hold them all the biggest go into memory nobody uses while it reads, the Lua arena (when
no Lua app runs; a Lua app starting takes it back and the reading stops) and Date Book and
Address's index cache (written to the card first, read from the card meanwhile). A voice then
needs 0.6-0.8 MB of the app heap. No PSRAM is added (the 2026-12-25 rule), the 16 MB board works
as before, and the voices sound the same.

## 2026-12-30: The screen reader (plan item 5)

Built as a check box in Settings ▸ Comfort, off by default. It **speaks and does not change what
a tap does** (no "tap once to hear, twice to act" as TalkBack has): the user asked for a setting
that reads what is selected or tapped, and changing every control's behaviour would be a much
bigger change to decide on its own. What it says follows Android's wording ("Save, button",
"Alarm, checked", "Record menu"). Its voice is placed so that it never takes memory an app is
using: Pico's blocks go into the Lua arena and the index cache first (all of it on the 16 MB
board, where the voice then stays loaded between apps), the rest from the far end of the app
heap (0.6 MB with US English on the 8 MB board), which the app's own allocations stop short of
while it is lent. An app's open voice is used while the app is quiet (Reader after Stop
Reading), and the screen reader is silent while an app reads aloud. Untested on hardware: how
long a voice takes to load from the card decides whether keeping it loaded longer is worth it.

## 2026-12-30: Five more items (user), and pda.h revision 77

Asked what next after the seven items, the user approved all five suggestions: the screen reader
for card apps (with the `pda.h` change it needs), a "touch to hear" mode, speaking the time and
arriving messages, Rev 1's open choices (a test-point row, panelizing two boards, one footprint
for the side and front keys) and research into voices for the languages SVOX lacks.
Items 1 and 2 share revision 77: `pda_say` / `pda_say_more` (the app says what its own drawing
is or holds now), `pda_say_mode` (off, on, touch to hear) and `pda_say_describe` +
`PDA_EVT_DESCRIBE` (in touch to hear, a first tap on the app's own drawing asks it). Touch to hear
is a third choice of the Comfort page's Screen reader (Off / On / Touch to hear; a pen's only):
a first tap in the app area says what is there and nothing else, a second tap within 0.8 s and
24 px acts as a tap; the writing area and its buttons work as ever, so writing still works.
Not done (as TalkBack has): dragging the pen to hear what passes under it, and a double tap
anywhere acting on the last thing heard.
Item 3 (2026-12-30): Speak Aloud, a page opened from Voices (a new row in Settings' list would
have moved every row below it): **Say the time** (Volume down held 1 s says the time and date;
with it on, a short press lowers the volume when let go instead of when pressed), **Read messages
aloud** (a text's sender and words, only "New text message" while locked; for mail only who
from, never the subject), **Read alarms aloud** (the alarm's title and text before its sound,
which would cut the voice off; a tap skips it, 15 s at most). All in the screen reader's voice,
on or off, and only while the screen is on: a voice takes a second to open and its memory, and
a closed flip phone's side key held is still the flashlight.

Item 4 (2026-12-31): Rev 1's bring-up row (TP20-TP30, one line on the back by the right edge) and
a panel of two boards (`hardware/rev1/panel.py`, KiKit) are built. One footprint for both kinds of
keys is not possible: no switch is pressed both from the top and from the side.
**Rev 1's front keys: XKB TS-1088-AR02016** (user, 2026-12-31; LCSC C720477, a JLCPCB basic
part, 3.9 x 3.0 x 2.0 mm) in place of the PTS810 (extended, $0.58): about $4 a board less and no
extended-part fee for that kind. The switch is 0.5 mm lower, so the test case's front buttons are
0.5 mm longer (`mech.py` SWITCH_H). Rev 0 keeps the PTS810 (hand-fitted, layout approved). The
side keys stay the B3U-3000P (no basic side-pressed switch).
Item 5 (2026-12-31): research into voices for Japanese, Portuguese, Polish, Ukrainian and Greek,
in `docs/voices.md`. Usable now: Japanese (Open JTalk + hts_engine, BSD; a CC BY 3.0 voice).
Possible after checks: Polish (Natan, CC0) and Brazilian Portuguese (Letícia, CC BY-SA) with
RHVoice built without its GPL-3 MAGE part. Not usable now: Ukrainian (unclear licences), Greek and
European Portuguese (nothing found; our own HTS voice from CSS10 is the way open). Nothing built:
which to build is the user's choice.
**Japanese read aloud built** (user, 2026-12-31: "build Japanese first"; Polish and Portuguese only
noted, `docs/voices.md` "Decided"). Choices made while building, recorded in `docs/voices.md`:
our own MeCab reader (`os/jmorph.c`, the dictionary stays on the card, 107 MB) rather than MeCab
itself; one packed dictionary file (the HAL keeps at most 8 files open); 16 kHz like Pico, float on
the device; a long piece made in runs of about 2 s and a breath added after a particle past 20
morae (the voice makes nonsense lengths of long breath groups, as Open JTalk itself does); the
dictionary is made on a computer, not downloaded on the device (Settings says so).

## 2026-12-31: A microphone on Rev 1 and the final device (user)

The user: calls shouldn't depend on a cellular module's own microphone, which wouldn't line up with the mouth.
Asked and answered:
- **How:** the TLV320AIC3110 in place of the TLV320DAC3101 (same QFN-32 and pins except 4 and 13-15; a mono ADC, so a
  headset's microphone records too), plus a **digital MEMS microphone straight to the processor** (chosen: TDK T3902,
  PDM, LCSC C3171752, about $1.56; the Linkeeper parts at $0.26-0.46 have no datasheet to read). Not chosen: keeping
  the DAC3101 with only the MEMS microphone (no headset mic); an analog microphone on the codec (its inputs are
  taken by the radio and the headset).
- **No earpiece:** calls are on the speakers, a wired headset or Bluetooth.
- **One microphone, on the bottom edge** (not two for noise reduction): on the board's front beside the USB-C, a duct
  to a pinhole; 3.5 mm from the right grille, so speakerphone needs an echo canceller in software.
- **Call audio over the slot as PCM** on pins 25-28 (not analog lines), the module always the clock's master
  (`docs/expansion.md`). Rev 0 unchanged.
Cost: the AIC3110 about $0.80 more than the DAC3101, the microphone $1.56, the buffer, ESD and passives about $0.40:
about $2.80 a board. Still to do: the driver's recording side, the PDM decoder, the PCM bridge and the echo
canceller (with the chip), the ID EEPROM flag for a module with PCM (with the cellular module's hardware).
