# Makefile — the keyboard sled's firmware (main.c) with ch32fun (MIT).
#
#   git clone https://github.com/cnlohr/ch32fun ../../../../ch32fun   # or set CH32FUN
#   make                 # needs riscv64-unknown-elf-gcc (or set PREFIX)
#   make flash           # with a WCH-LinkE on SWIO (ch32fun's minichlink)
#
# The sled's logic (../src) is shared with the simulator and tests/unit/test_kbd.c, and the
# link code with the PDA (firmware/os/kbd_proto.c).
# UNTESTED: not yet built here (no RISC-V toolchain on the development PC).

TARGET := sled
CH32FUN ?= $(abspath ../../../../ch32fun/ch32fun)
TARGET_MCU ?= CH32V003

ADDITIONAL_C_FILES := ../src/sled.c ../src/keymap.c ../../../firmware/os/kbd_proto.c
EXTRA_CFLAGS := -I../../../firmware -I../src -DSLED_CAPS_LED=0

include $(CH32FUN)/ch32fun.mk

flash : cv_flash
clean : cv_clean
