# Memory audit (2026-12-21)

Measured on the firmware build of 2026-12-21 (`build/pda.elf`, the default device rev0 on the Pico Plus 2 W,
`PDA_PSRAM_MB=8`, all nine languages) with `arm-none-eabi-size` and `arm-none-eabi-nm -S -l`. Repeat after big
changes: `arm-none-eabi-nm -S --size-sort -l build/pda.elf` lists every buffer with its file and line.

## Flash: fits each update slot with 3 MB to spare
- The image ends at `__flash_binary_end` = 0x104969a0: **4.59 MB** (code 2.19 MB, read-only data 2.34 MB: fonts,
  the nine languages' texts, the English word list, help pages, CA roots).
- Each A/B slot (`port/rp2350/partitions.json`) is 7,672 KB = 7.49 MB: **2.90 MB free, 39 %**.
- 2026-12-31: the nine languages' texts are packed (`docs/unicode.md`): **493 KB less flash** (text 5,714,384 ->
  5,221,096 bytes), 192 KB more PSRAM (`hal_tr_area`) while one is unpacked.

## PSRAM: 0.68 MB free in the 8 MB build (not the 2.3 MB CLAUDE.md said)
Static PSRAM ends at `__psram_end__` = 0x11752f00: **7.32 MB of 8 MB used, 0.68 MB free**. The note of
2026-12-08 (5.7 MB used) predates the kanji, linknet, templates, weather-watch, firmware-update, clipboard,
macro, hand-off and media areas and the PDA Link buffers. The 16 MB build adds 7.25 MB to the first five rows:
**14.6 MB of 16, 1.4 MB free**.

| Buffer | Size | Where |
|---|---|---|
| App heap (`hal_app_heap`) | 1,536 KB | areas.c, `PSRAM8_APP_HEAP` |
| Lua arena | 1,024 KB | `PSRAM8_LUA_HEAP` |
| Index cache (Date Book, Address) | 1,024 KB | `PSRAM8_IDX_AREA` |
| Word lists from the card | 1,024 KB | `PSRAM8_WORDS_AREA` |
| Kanji dictionary | 656 KB | `HAL_KANJI_AREA_BYTES` |
| TLS pool (mbedTLS: Mail, SSH, web) | 320 KB | port/rp2350/radio_net.c `s_pool` |
| App list (packages) | 256 KB | `PSRAM8_PKG_AREA` |
| Mail | 256 KB | `HAL_MAIL_AREA_BYTES` |
| Bluetooth beam buffer | 256 KB | port/rp2350/radio_bt.c `s_buf` |
| IrDA beam buffer | 256 KB | areas.c `hal_irda_buffer` |
| Media (music decoding) | 192 KB | `HAL_MEDIA_AREA_BYTES` |
| Weather alerts while off | 128 KB | `HAL_WXWATCH_AREA_BYTES` |
| Alert sounds: recordings, the chooser (2026-12-28) | 40 KB | `HAL_ALERT_AREA_BYTES` |
| Timers (999) and reminders (1000), out of SRAM (2026-12-29) | 192 KB | `HAL_SCHED_AREA_BYTES` |
| Clipboard history | 128 KB | `HAL_CLIP_AREA_BYTES` |
| Screen save area | 94 KB | `hal_ui_save_area` |
| PDA Link over Wi-Fi | 80 KB | `HAL_LINKNET_AREA_BYTES` |
| Controls table | 64 KB | `HAL_CTL_AREA_BYTES` |
| Network buffers | 60 KB | radio_net.c `s_bufs` |
| Firmware update, macros, hand-off, NFC, USB, cell, templates, and smaller | about 140 KB | |

**Ways to win room back** (none made; the user, 2026-12-25: not until PSRAM would affect the 16 MB build,
`docs/decisions.md`):
1. **One beam buffer** for Bluetooth and IrDA (only one beam runs at a time): saves 256 KB.
2. **Kanji and word lists sharing** the dictionaries' room, loaded by which is in use: saves up to 656 KB, at the
   cost of reloading when switching between Japanese and another language's suggestions.
3. **Clipboard history** at 32 KB (10 copies of 3 KB): saves 96 KB.
4. **Weather alerts while off** borrowing Mail's area (they never run together while off? to check): saves 128 KB.
5. A rule for new features: borrow the app heap while the feature's app runs, rather than adding an area.

## SRAM: about 63 KB free

**2026-12-31:** about 35 KB free now (`__end__` 0x20077560): FreeRTOS's heap grew by 20 KB for the speech worker's
stack on core 1 (`docs/voices.md` "Made on the other core").

`__end__` = 0x20070358: **449 KB of the 512 KB below the stacks** (`__HeapLimit` 0x20080000), so **63 KB free**
(the 220 KB of 2026-11-24 was before FreeRTOS's heap and the radios). The largest: FreeRTOS's heap
(`ucHeap`, 112 KB, the tasks' stacks), the framebuffer (`s_fb`, 47 KB), lwIP's pools (17 KB), and then many
buffers of 2-6 KB (`s_seal_buf`, `s_e`, `text.0`, `s_files`, `s_notes`, `s_card`, `s_work`...). Fine for now; a
big new buffer goes to PSRAM (§3 of CLAUDE.md), and a buffer only used while one app runs belongs on the app
heap.

## Stacks (2026-12-31)

`tools/stackuse.py` over a `-DPDA_STACK_REPORT=ON` build (Rev 0's default build; drivers it leaves out are
listed as such): each task's deepest chain of calls against its stack. Calls through pointers (an app's
`handle()`, Lua's C functions, callbacks) are not followed, so the UI task's real need is higher: Lua's native
code wants about 45 KB (`port.h`). On the board, `stacks` on the console gives what each really used.

| Task | Stack | Worst chain | Left | The deepest |
|---|---:|---:|---:|---|
| ui | 57344 | 23576 | 33768 | an MP3 frame (minimp3, 17 KB) under Now Playing |
| speech (core 1) | 20480 | 7664 | 12816 | Open JTalk reading a number (16 KB measured on the PC: 64-bit, unoptimized) |
| bench (bring-up, without the OS) | 12288 | 8480 | 3808 | opening the Japanese voice (hts_engine) |
| console | 6144 | 3592 | 2552 | |
| nfcl | 4096 | 1176 | 2920 | |
| tones, power, keys, touch, wheel | 1024-2048 | 224-352 | 736-1704 | |

Found by it: the bring-up's voice test ran on the console's 6 KB stack when the OS was not running, and the
Japanese voice needs about 9 KB there; it now gets a task of its own for the test (`port/common/bringup.c`).
