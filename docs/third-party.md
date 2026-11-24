# Third-party code

| Component | Version | License | Used by | How |
|---|---|---|---|---|
| Raspberry Pi Pico SDK | 2.3.1 | BSD-3-Clause | firmware | submodule `third_party/pico-sdk` |
| TinyUSB (via Pico SDK) | as pinned by SDK 2.3.1 | MIT | firmware (USB composite: CDC console, MSC drive for sync, picotool reset interface; FreeRTOS OSAL, own task in `board/usb_pico.c`) | SDK sub-submodule |
| cyw43-driver (via Pico SDK), including the CYW43439 Wi-Fi firmware and CLM blobs | as pinned by SDK 2.3.1 | `LICENSE.RP` (George Robotics / Raspberry Pi): use and redistribution allowed only with Raspberry Pi semiconductor devices, which the RP2350 is (commercial use included). Binary redistribution must reproduce its copyright notice and disclaimer in the documentation. The driver's own `LICENSE` (non-commercial) does not apply to RP-chip use | firmware (Wi-Fi, `board/wifi_pico.c` through `pico_cyw43_arch_lwip_sys_freertos`) | SDK sub-submodule. **Action before shipping firmware to others:** include the `LICENSE.RP` notice in the release documentation |
| lwIP (via Pico SDK) | as pinned by SDK 2.3.1 | BSD-3-Clause | firmware (TCP/IP for Wi-Fi: DHCP, DNS, SNTP; options in `board/net/lwipopts.h`) | SDK sub-submodule, fetched by `tools/bootstrap.sh` |
| BTstack (via Pico SDK) | v1.8.x as pinned by SDK 2.3.1 | BlueKitchen's own license is **non-commercial**, but the SDK's `src/rp2_common/pico_btstack/LICENSE.RP` grants use, modification and distribution "with or integrated into" Raspberry Pi Pico W / Pico 2 W / RM2 and products derived from them (commercial use included). Rev 0 (a Pimoroni Pico Plus 2 W, which carries an RM2: confirm on its spec sheet) and Rev 1 (RM2) qualify; a board with a bare CYW43439 instead of the RM2 module would **not**. | firmware (Bluetooth LE, `board/bt_pico.c`) | SDK sub-submodule, fetched by `tools/bootstrap.sh`. **Keep the RM2 module on Rev 1** (or get a BlueKitchen license) |
| picotool | fetched by the SDK at build time | BSD-3-Clause | build tool | downloaded during configure |
| FreeRTOS-Kernel (raspberrypi fork) | commit 4f7299d | MIT | firmware | submodule `third_party/FreeRTOS-Kernel` |
| SDL2 / sdl2-compat | system | zlib | simulator only | system library |
| libpng | system | libpng license (permissive) | simulator only | system library |
| littlefs | v2.11.3 | BSD-3-Clause | firmware (internal flash file system) | submodule `third_party/littlefs` |
| FatFs (ChaN) | R0.16 + patch-1 (2025-09-13) + patch-2 (2026-07-10, CVE-2026-6682..6688) | FatFs license (1-clause BSD style) | firmware + sim (the /sd card volume, FAT12/16/32/exFAT) | vendored in `third_party/fatfs` (ff.c, ff.h, ffunicode.c, diskio.h; line endings converted to LF; patches applied, the .diff files kept beside them). Config: `firmware/drivers/ffconf.h`. R0.15a was tried first and rejected: it cannot load FAT32 FSInfo (fixed in R0.15b) |
| Lua | 5.4.7 (sha256 9fbf5e28…1e30, matches lua.org) | MIT | firmware + sim (app runtime) | vendored unmodified in `third_party/lua` (`src/` files, `LICENSE`, `README`). Build settings in `firmware/lua/lua_user.h` via the `LUA_USER_H` hook; liolib, loslib, loadlib, ldblib and linit are not compiled |
