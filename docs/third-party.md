# Third-party code

| Component | Version | License | Used by | How |
|---|---|---|---|---|
| Raspberry Pi Pico SDK | 2.3.1 | BSD-3-Clause | firmware | submodule `third_party/pico-sdk` |
| TinyUSB (via Pico SDK) | as pinned by SDK 2.3.1 | MIT | firmware (USB CDC) | SDK sub-submodule |
| cyw43-driver (via Pico SDK) | as pinned by SDK 2.3.1 | Raspberry Pi license; free for use on RP-series MCUs only — review before Phase 7 | not linked yet | SDK sub-submodule |
| picotool | fetched by the SDK at build time | BSD-3-Clause | build tool | downloaded during configure |
| FreeRTOS-Kernel (raspberrypi fork) | commit 4f7299d | MIT | firmware | submodule `third_party/FreeRTOS-Kernel` |
| SDL2 / sdl2-compat | system | zlib | simulator only | system library |
| libpng | system | libpng license (permissive) | simulator only | system library |
| littlefs | v2.11.3 | BSD-3-Clause | firmware (internal flash file system) | submodule `third_party/littlefs` |
