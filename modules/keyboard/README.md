# Keyboard sled firmware

The keyboard sled's own firmware: a WCH CH32V003 scans a 39-key thumb keyboard and sends
USB HID boot reports to the PDA over the expansion UART. Design, layout, link and pins:
[`docs/keyboard.md`](../../docs/keyboard.md).

| Folder | What |
|---|---|
| `src/` | What the sled does (`sled.c`) and its keys (`keymap.c`): pure C, no hardware. The simulator (`sim/kbd_fake.c`) and `tests/unit/test_kbd.c` run this same code |
| `ch32v003/` | The chip: pins, USART1, SysTick, standby (`main.c`), ch32fun settings and the Makefile |

The frames come from the PDA's own `firmware/os/kbd_proto.c`, so both ends always agree.

## Building (not yet done: untested on hardware, never compiled)

```bash
git clone https://github.com/cnlohr/ch32fun ../ch32fun     # beside this repository
cd modules/keyboard/ch32v003
make                    # riscv64-unknown-elf-gcc (Arch: riscv64-elf-gcc; or set PREFIX)
make flash              # a WCH-LinkE on SWIO (PD1)
```

Then write the module's ID EEPROM (a 24AA02 on the sled):

```bash
tools/mkmodid.py --vendor 1 --product 5 --ma 5 --baud 115200 --flags uart,int \
    --name "Keyboard Sled" -o sled-id.bin
```

The logic is tested on the PC (`ctest -R kbd`); on the chip, check at bring-up: the pins
and register names in `main.c`, the standby current and wake time, and the INT pulse.
