# Firmware updates and USB sync

UNTESTED ON HARDWARE: this describes how the firmware is built to behave. Check it on
the bare Pico 2 W (or a Rev 0 board) before relying on it.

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

### Your data survives updates

A UF2 file only rewrites the flash blocks it contains, and the firmware sits at the
bottom of flash. The file systems sit at the top:

| Board | Firmware | `/data` (FAT, your files) | `/flash` (LittleFS, system) |
|---|---|---|---|
| Pico 2 W (4 MB) | first 2 MB | 1 MB | top 1 MB |
| Rev 1 (16 MB) | first 4 MB | 8 MB | top 4 MB |

If a firmware image ever grows into `/data`, the firmware refuses to mount anything
and logs `firmware ... overlaps the file systems` instead of corrupting them. Erasing
the whole chip (`picotool erase`) does remove everything.

## USB sync

Plugging the device into a computer (not a charger) opens the **USB Sync** screen. The
app that was open saves and closes first. The computer then sees a drive named
**PICOPDA** with your data:

```
memos/0001.md ...   Memo Pad, one Markdown file per memo
todo.json           To Do List
datebook.ics        Date Book (iCalendar)
contacts.vcf        Address Book (vCard)
```

Edit, add or delete files with any program. When done, **eject** the drive on the
computer (Eject / Safely Remove / unmount). The device then reloads everything and
returns to the launcher.

- While the drive is on the computer, the device does not touch it. That is why apps
  are closed during sync.
- **Disconnect** on the device (or Home) hides the drive without waiting for the
  computer. It asks first, because unsaved changes on the computer may be lost. After
  that the device works normally while still plugged in. Unplug and replug to sync again.
- Unplugging without ejecting is like pulling a USB stick. The device keeps whatever
  the computer had finished writing. Each 4 KB flash block is written in full or not at
  all (`drivers/nor_disk.h`).
- Installed apps and settings are not on this drive. They live in `/flash`. Apps are
  installed from the microSD card (launcher menu, **App ▸ Install from Card…**).
- The serial console stays available alongside the drive.
