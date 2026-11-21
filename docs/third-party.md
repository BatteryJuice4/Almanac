# Third-party code

| Component | Version | License | Used by | How |
|---|---|---|---|---|
| Raspberry Pi Pico SDK | 2.3.1 | BSD-3-Clause | firmware | submodule `third_party/pico-sdk` |
| TinyUSB (via Pico SDK) | as pinned by SDK 2.3.1 | MIT | firmware (USB composite: CDC console, MSC drive for sync, picotool reset interface; FreeRTOS OSAL, own task in `board/usb_pico.c`) | SDK sub-submodule |
| cyw43-driver (via Pico SDK) | as pinned by SDK 2.3.1 | Raspberry Pi license; free for use on RP-series MCUs only — review before Phase 7 | not linked yet | SDK sub-submodule |
| picotool | fetched by the SDK at build time | BSD-3-Clause | build tool | downloaded during configure |
| FreeRTOS-Kernel (raspberrypi fork) | commit 4f7299d | MIT | firmware | submodule `third_party/FreeRTOS-Kernel` |
| SDL2 / sdl2-compat | system | zlib | simulator only | system library |
| libpng | system | libpng license (permissive) | simulator only | system library |
| littlefs | v2.11.3 | BSD-3-Clause | firmware (internal flash file system) | submodule `third_party/littlefs` |
| FatFs (ChaN) | R0.16 + patch-1 (2025-09-13) + patch-2 (2026-07-10, CVE-2026-6682..6688) | FatFs license (1-clause BSD style) | firmware + sim (/sd and /data volumes, FAT12/16/32/exFAT) | vendored in `third_party/fatfs` (ff.c, ff.h, ffunicode.c, diskio.h; line endings converted to LF; patches applied, the .diff files kept beside them). Config: `firmware/drivers/ffconf.h`. R0.15a was tried first and rejected: it cannot load FAT32 FSInfo (fixed in R0.15b) |
| Lua | 5.4.7 (sha256 9fbf5e28…1e30, matches lua.org) | MIT | firmware + sim (app runtime) | vendored unmodified in `third_party/lua` (`src/` files, `LICENSE`, `README`). Build settings in `firmware/lua/lua_user.h` via the `LUA_USER_H` hook; liolib, loslib, loadlib, ldblib and linit are not compiled |
