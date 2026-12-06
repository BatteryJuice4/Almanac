# Keyboard sled firmware

The keyboard sled's own firmware: a WCH CH32V003 scans a 39-key thumb keyboard and sends
USB HID boot reports to the PDA over the expansion UART. Design, layout, link and pins:
[`docs/keyboard.md`](../../docs/keyboard.md).

| Folder | What |
|---|---|
| `src/` | What the sled does (`sled.c`) and its keys (`keymap.c`): pure C, no hardware. The simulator (`sim/kbd_fake.c`) and `tests/unit/test_kbd.c` run this same code |
| `ch32v003/` | The chip: pins, USART1, SysTick, standby (`main.c`), ch32fun settings and the Makefile |

The frames come from the PDA's own `firmware/os/kbd_proto.c`, so both ends always agree.

## Building

Built on 2026-12-06 with xPack GCC 15.2.0 (riscv-none-elf) and ch32fun 544a62e (2026-12-06): 4,100 B of the
chip's 16 KB flash, 288 B of its 2 KB RAM, no warnings. **Untested on hardware.**

```bash
git clone https://github.com/cnlohr/ch32fun ../ch32fun     # beside this repository
cd modules/keyboard/ch32v003
export PATH=$PWD/../../../../toolchains/xpack-riscv-none-elf-gcc-15.2.0-1/bin:$PATH
make                    # main.bin / main.hex; any riscv*-elf-gcc works (or set PREFIX)
make flash              # a WCH-LinkE on SWIO (PD1)
```

The toolchain is xPack's `riscv-none-elf-gcc` (github.com/xpack-dev-tools, a Linux x64
release tarball). On this PC only part of it is unpacked, in
`../toolchains/xpack-riscv-none-elf-gcc-15.2.0-1/` beside the repository (440 MB: the
RV32E libraries, no 64-bit ones, no C++, no gdb or docs). It needs `lto1`, because
ch32fun links with `-flto`.

Then write the module's ID EEPROM (a 24AA02 on the sled):

```bash
tools/mkmodid.py --vendor 1 --product 5 --ma 5 --baud 115200 --flags uart,int \
    --name "Keyboard Sled" -o sled-id.bin
```

The logic is tested on the PC (`ctest -R kbd`); on the chip, check at bring-up: the pins
and register names in `main.c`, the standby current and wake time, and the INT pulse.
