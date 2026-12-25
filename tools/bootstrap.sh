#!/usr/bin/env bash
# Fetch the pinned third-party code needed to build. Safe to re-run.
#   pico-sdk 2.3.1 (+ tinyusb, cyw43-driver, lwip, btstack; mbedtls is not needed yet)
#   raspberrypi/FreeRTOS-Kernel (RP2350 SMP port)
#   littlefs v2.11.3 (internal-flash file system)
set -euo pipefail
cd "$(dirname "$0")/.."
git submodule update --init --depth 1 third_party/pico-sdk
git submodule update --init third_party/FreeRTOS-Kernel
git submodule update --init --depth 1 third_party/littlefs
git submodule update --init --depth 1 third_party/st25r3916b-driver
git submodule update --init --depth 1 third_party/sharp-memory-lcd-driver
git submodule update --init --depth 1 third_party/rv3032-driver
git submodule update --init --depth 1 third_party/tsc2007-driver
git submodule update --init --depth 1 third_party/tca8418-driver
git submodule update --init --depth 1 third_party/mipi-dbi-lcd-driver third_party/ft6x36-driver
git submodule update --init --depth 1 third_party/sht4x-driver third_party/bme280-driver third_party/scd4x-driver
git submodule update --init --depth 1 third_party/si4735-driver
git submodule update --init --depth 1 third_party/libssh2
git -C third_party/pico-sdk submodule update --init --depth 1 lib/tinyusb lib/cyw43-driver lib/lwip lib/btstack lib/mbedtls
echo "third_party ready."
