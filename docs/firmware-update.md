# Firmware updates and USB sync

UNTESTED ON HARDWARE: this describes how the firmware is built to behave. Check it on
a bare Pico Plus 2 W (or a Rev 0 board) before relying on it.

## Updating the firmware (UF2)

The RP2350's boot ROM has a USB bootloader that shows up as a drive named **RP2350**.
Copying a `.uf2` file onto it writes the firmware and reboots.

1. Build: `cmake --build build` gives `build/pda.uf2`.
2. Put the device in bootloader mode, any of these ways:
   - **Pinhole:** hold the BOOTSEL button (a pinhole on the case) while plugging in USB
     or pressing reset. This always works, even if the firmware is broken.
   - **picotool:** `tools/flash.sh` runs `picotool load -x build/pda.uf2 -f`. The `-f`
     asks the running firmware to reboot into the bootloader through its USB reset
     interface. It then loads, runs, and opens the serial console.
   - **Serial console:** type `bootsel`.
   - **1200 baud:** opening the serial port at 1200 baud and closing it does the same
     (what Arduino-style tools do).
3. Copy `pda.uf2` onto the **RP2350** drive (or let picotool do it). The device reboots
   into the new firmware.

### The first time: the partition table

Since 2026-12-17 the flash holds a **partition table** with two firmware slots, so updates can
come over Wi-Fi (below). Write it once per board, before the first firmware, with
`tools/flash.sh --first` (or by hand: `picotool partition create
firmware/port/rp2350/partitions.json pt.uf2`, then load `pt.uf2`). A board without it still runs
the firmware, but Settings ▸ Software Update says it can only be updated over USB.

With the table in place, a UF2 copied to the RP2350 drive goes into the slot that is **not**
running, and the boot ROM starts it as a trial, exactly like an update over Wi-Fi.

### Your data survives updates

Your memos, calendar, contacts, to-dos and installed apps are on the microSD card, which
a firmware update never touches. Internal flash holds the firmware and the OS settings
(LittleFS `/flash`). A UF2 file only rewrites the blocks it contains, so settings survive too.
If a firmware image ever grows into `/flash`, the firmware refuses to mount it and logs
`firmware ... overlaps the file systems` instead of corrupting it. Erasing the whole chip
(`picotool erase`) resets the settings and removes the partition table.

The 16 MB flash, from the bottom (`partitions.json`, `port.cmake`):

| Offset | Size | What |
|---|---|---|
| 0 | 8 KB | the partition table |
| 8 KB | 7672 KB | slot A |
| 7680 KB | 7672 KB | slot B (linked to A: an A/B pair) |
| 15352 KB | 8 KB | Bluetooth pairing keys (BTstack's flash bank) |
| 15360 KB | 1 MB | `/flash` (LittleFS) |

The firmware was 4.1 MB on 2026-12-17, so each slot has room for it to almost double.

## Updates over Wi-Fi

UNTESTED ON HARDWARE (the simulator runs all of it: `tests/ui/update.txt`).

Settings ▸ **Software Update** (`apps/update`, the service `os/fwupd.c`):

1. **Check Now** fetches `DEVICE.fwh` from the update address and checks its Ed25519 signature
   against the key built into the firmware (`PDA_UPDATE_KEY`). DEVICE is what the build calls
   itself, `PDA_FW_DEVICE`: the device and its PSRAM layout, e.g. `rev0-8`. A newer **build
   number** (`PDA_BUILD`, the repository's commit count unless a release sets it) is offered,
   with its notes. With **Look for updates every week** on (the default), the device checks
   by itself while Wi-Fi is connected (not in airplane mode) and posts a notification once
   for each new version.
2. **Download and Install** fetches the `.fwu` file into `PDA/.cache/update.fwu`, checks its
   header again, then writes the image into the slot that is not running: the first sector is
   erased first and written last, so a cut never leaves half an image that could start. Then
   it reads the slot back and compares its SHA-512 with the signed one.
3. **Restart Now** starts the new version with a flash-update reboot. Every image is built
   "try before you buy" (`PICO_CRT0_IMAGE_TYPE_TBYB`): the boot ROM runs it with its watchdog
   armed, and only an image that calls `rom_explicit_buy()` is kept. The OS does that 5 s
   after starting (`FWUPD_KEEP_MS`; the boot ROM allows about 16 s). If the new version
   crashes or hangs first, the chip starts the old one, which finds the note
   `/flash/update.txt` and says so in the notification list ("Update undone").
4. Equal builds, another device's images, images bigger than a slot and anything not signed by
   the key are refused. Without a built-in key nothing is installed this way. Over Wi-Fi only a
   newer build is ever offered.

**Install from Card...** (the page's Update menu, or opening a `.fwu` file in Files) does steps
2-4 with a file copied to the card. An **older** build from the card is installed after a
warning that installed apps may need the newer system (user, 2026-12-17). The note says
"older", and once the older version keeps itself it erases the first sector of the other slot:
the newer image there has the higher version and would otherwise be the boot ROM's choice at
the next start. **Update Address...** sets another address; the built-in
one is `PDA_UPDATE_URL`.

The boot ROM's choice at a normal start is the slot with the higher image version: the build
sets it to 1.`PDA_BUILD` (`PICO_CRT0_VERSION_MAJOR/MINOR`), so a kept update stays chosen. **To
check on the board:** that the boot ROM's A/B choice, the trial and its watchdog, and
`picotool load -x` with a partition table behave as the RP2350 datasheet describes ("Try before
you buy", "A/B versions"); that a flash-update reboot starts the slot asked for even when its
version is lower (a downgrade), and that erasing the other slot's first sector stops the boot
ROM choosing it; that reading `/flash` through `XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE`
works from slot B.

### The update file

`tools/mkfwu.py` makes them (it needs Python's `cryptography`):

```bash
tools/mkfwu.py keygen ~/almanac-update.key      # once: keep the key secret, give its .pub to CMake
cmake -S firmware -B build -DPDA_UPDATE_KEY=$(cat ~/almanac-update.key.pub) \
      -DPDA_UPDATE_URL=https://updates.example.org/almanac/
cmake --build build
tools/mkfwu.py make --key ~/almanac-update.key --device rev0-8 --version "$(git describe)" \
      --build "$(git rev-list --count HEAD)" --notes-file NOTES.txt --out site/ build/pda.bin
```

`site/` then holds `rev0-8.fwh` and `rev0-8-BUILD.fwu`: put them at the update address (any web
server with HTTPS). The format (`os/fwimg.h`): `AFWU`, the manifest's length (4 bytes,
little-endian), an Ed25519 signature of the manifest (64 bytes), the manifest (JSON: device,
version, build, size, the image's sha512, file, date, notes), then the image (`pda.bin`). The
`.fwh` is the same without the image. `tools/mkfwu.py show FILE --key KEY.pub` checks one.

The simulator trusts the test key in `tests/data/update/` (never a device); its "images" are
pretend ones (`--sim`), and `sim/fw_sim.c` plays the boot ROM (script `fw ...`, `sim/README.md`).
The real key and update address are not chosen yet (like the app store's, `docs/store.md`).

## USB sync

Plugging the device into a computer (not a charger) with a memory card inserted opens
the **USB Sync** screen. The app that was open saves and closes first. The computer then
sees the memory card as a drive. Everything of yours is in its `PDA` folder:

```
PDA/memos/0001.md ...   Memo Pad, one Markdown file per memo
PDA/todo.json           To Do List
PDA/datebook.ics        Date Book (iCalendar)
PDA/contacts.vcf        Address Book (vCard)
PDA/apps/<id>.pda/      installed apps: copy an app folder here to install it
PDA/appdata/<id>/       installed apps' own files
PDA/launcher.json       the launcher's categories (which app is in which)
PDA/remotes/            IR Remote
```

Edit, add or delete files with any program. When done, **eject** the drive on the
computer (Eject / Safely Remove / unmount). The device then reloads everything, lists
any new apps, and returns to the launcher.

- While the drive is on the computer, the device does not touch the card. That is why
  apps are closed during sync.
- **Disconnect** on the device (or Home) hides the drive without waiting for the
  computer. It asks first, because unsaved changes on the computer may be lost. After
  that the device works normally while still plugged in. Unplug and replug to sync again.
- Unplugging (or pulling the card) without ejecting is like pulling a USB stick: files
  the computer was still writing may be damaged. Eject first.
- Speed: the card runs at 25 MHz SPI and the drive moves 16 KB per transfer, aiming at
  500 KB/s or more for large files (USB full speed carries about 1 MB/s). **Not measured
  yet.** On the device, the serial console's `sdbench` times the card on its own.
- OS settings are not on the card; they stay in internal flash.
- The serial console stays available alongside the drive.
