# Almanac

A DIY handheld PDA in the spirit of the classic 1-bit stylus PDAs, built on the Raspberry Pi
RP2350. See `CLAUDE.md` for goals, hardware, rules, and the roadmap; `CONTRIBUTING.md` to help,
`CHANGELOG.md` for what each release holds, and `docs/releasing.md` for how releases are made.

## Quick start

```bash
git clone https://github.com/BatteryJuice4/Almanac.git && cd Almanac
tools/bootstrap.sh                       # pinned pico-sdk 2.3.1 + FreeRTOS (firmware only)

# Simulator (needs SDL2, libpng)
cmake -S sim -B build-sim -G Ninja && cmake --build build-sim
./build-sim/pda-sim
ctest --test-dir build-sim

# Firmware for a Pimoroni Pico Plus 2 W, the default board (needs arm-none-eabi-gcc + newlib)
cmake -S firmware -B build -G Ninja && cmake --build build
tools/flash.sh                           # picotool load + serial console
# Another device: -DPDA_DEVICE=<a folder in firmware/devices/>, docs/porting.md
```

The first firmware configure downloads and builds `picotool` (needs network and libusb).

Arch Linux packages: `cmake ninja sdl2-compat libpng arm-none-eabi-gcc arm-none-eabi-newlib libusb`.

## Layout

```
firmware/hal/      hal.h: the only hardware interface shared code may use; port.h: what a chip
                   must be able to do
firmware/devices/  one folder per device: its chip, parts and pins
firmware/drivers/  parts (display, touch, clock, card...), on any chip
firmware/port/     one folder per chip (rp2350), and what they share (common)
firmware/os/       event queue, UI loop
firmware/ui/       framebuffer, fonts, themes, widgets, menus, alerts, silkscreen
firmware/apps/     launcher, settings, stub apps, gallery (dev), testpattern (dev)
assets/            font sources and generated C (tools/fontconv.py)
sim/               SDL2 simulator (same os/ui/apps code)
tests/unit/        host unit tests (ctest)
tests/ui/          headless UI scripts; reference images in tests/ui/ref/
third_party/       pinned submodules: pico-sdk, FreeRTOS-Kernel
docs/              porting to other devices and chips, decisions, power log, third-party licenses
tools/             bootstrap and flashing scripts
```

## Firmware serial console

Connect to `/dev/ttyACM0` (115200, any baud works over USB CDC). Commands:
`help`, `status`, `check` (does this device do what the OS needs), `sleep <ms>` (Pstate with
SRAM0 retained), `tap <x> <y>`, `key <name>`,
`app <name>`, `reboot`, `bootsel`.

## Licence

GNU GPL version 3 or later ([LICENSE](LICENSE)): you may use, change, share and sell it, and who
passes on a changed version shares its source under the same licence. [EXCEPTIONS.md](EXCEPTIONS.md)
adds two permissions: it may be linked with the Pico's Bluetooth and Wi-Fi libraries, and
**apps and plugins you make with it may have any licence**, also closed or paid ones.
Contributions come under the same terms.
The chip drivers in `third_party/*-driver` are our own too, but MIT, in their own repositories;
everything else in `third_party/` keeps its authors' licence (`docs/third-party.md`).
The hardware is open too ([hardware/NOTICE.md](hardware/NOTICE.md)): the board designs are **CERN-OHL-S-2.0**, and
the 3D-printed case and button models **CC BY-SA 4.0**, so anyone may make and share their own colours and designs.
