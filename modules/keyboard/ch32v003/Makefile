# Makefile — the keyboard sled's firmware (main.c) with ch32fun (MIT).
#
#   git clone https://github.com/cnlohr/ch32fun ../../../../ch32fun   # or set CH32FUN
#   make                 # any riscv*-elf-gcc on PATH (set PREFIX to choose one)
#   make flash           # with a WCH-LinkE on SWIO (ch32fun's minichlink)
#
# The sled's logic (../src) is shared with the simulator and tests/unit/test_kbd.c, and the
# link code with the PDA (firmware/os/kbd_proto.c).
# Built here with xPack GCC 15.2.0 (riscv-none-elf) and ch32fun 544a62e (2026-12-06); untested on hardware.

all : build

# main.c; the image to flash is main.bin (also main.hex, main.elf)
TARGET := main
CH32FUN ?= $(abspath ../../../../ch32fun/ch32fun)
TARGET_MCU ?= CH32V003

ADDITIONAL_C_FILES := ../src/sled.c ../src/keymap.c ../../../firmware/os/kbd_proto.c
EXTRA_CFLAGS := -I../../../firmware -I../src -DSLED_CAPS_LED=0

include $(CH32FUN)/ch32fun.mk

flash : cv_flash
clean : cv_clean
