#!/usr/bin/env bash
# Fetch the pinned third-party code needed to build. Safe to re-run.
#   pico-sdk 2.3.1 (+ tinyusb, cyw43-driver only; btstack/lwip/mbedtls are not needed yet)
#   raspberrypi/FreeRTOS-Kernel (RP2350 SMP port)
set -euo pipefail
cd "$(dirname "$0")/.."
git submodule update --init --depth 1 third_party/pico-sdk
git submodule update --init third_party/FreeRTOS-Kernel
git -C third_party/pico-sdk submodule update --init --depth 1 lib/tinyusb lib/cyw43-driver
echo "third_party ready."
