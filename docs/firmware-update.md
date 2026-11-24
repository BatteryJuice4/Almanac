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

### Your data survives updates

Your memos, calendar, contacts, to-dos and installed apps are on the microSD card, which
a firmware update never touches. Internal flash holds only the firmware (at the bottom)
and the OS settings (LittleFS `/flash`, the top 1 MB of the 16 MB flash). A
UF2 file only rewrites the blocks it contains, so settings survive too. If a firmware
image ever grows into `/flash`, the firmware refuses to mount it and logs
`firmware ... overlaps the file systems` instead of corrupting it. Erasing the whole chip
(`picotool erase`) resets the settings.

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
