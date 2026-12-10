/*
 * psram_sizes.h — the big PSRAM areas, by how much PSRAM the board has (user, 2026-12-08).
 *
 * PDA_PSRAM_MB is 8 (the Pico Plus 2 W test board and Rev 0; the default) or 16 (Rev 1,
 * docs/decisions.md 2026-12-08). The 8 MB build keeps ~3 MB free for new features so the
 * test board keeps working; the 16 MB build is at least as large as before everywhere.
 * firmware: cmake -DPDA_PSRAM_MB=16; simulator: --psram 8|16 (default 16).
 * Smaller areas fill up sooner, never fail differently: every user asks for the size.
 */
#ifndef PDA_HAL_PSRAM_SIZES_H
#define PDA_HAL_PSRAM_SIZES_H

#define PSRAM_KB(n) ((n) * 1024u)

/* Each profile: app heap, Lua arena, Date Book/Address index cache, installed-app list. */
#define PSRAM8_APP_HEAP  PSRAM_KB(1536)
#define PSRAM8_LUA_HEAP  PSRAM_KB(1024)
#define PSRAM8_IDX_AREA  PSRAM_KB(1024)
#define PSRAM8_PKG_AREA  PSRAM_KB(256) /* ~690 apps */
#define PSRAM8_WORDS_AREA PSRAM_KB(1024) /* word lists from the card (docs/words.md) */

#define PSRAM16_APP_HEAP PSRAM_KB(4096)
#define PSRAM16_LUA_HEAP PSRAM_KB(3072)
#define PSRAM16_IDX_AREA PSRAM_KB(2048)
#define PSRAM16_PKG_AREA PSRAM_KB(1024) /* ~2,700 apps */
#define PSRAM16_WORDS_AREA PSRAM_KB(2048)

#ifndef PDA_PSRAM_MB
#define PDA_PSRAM_MB 8
#endif

#if PDA_PSRAM_MB == 16
#define PSRAM_APP_HEAP_BYTES PSRAM16_APP_HEAP
#define PSRAM_LUA_HEAP_BYTES PSRAM16_LUA_HEAP
#define PSRAM_IDX_AREA_BYTES PSRAM16_IDX_AREA
#define PSRAM_PKG_AREA_BYTES PSRAM16_PKG_AREA
#define PSRAM_WORDS_AREA_BYTES PSRAM16_WORDS_AREA
#elif PDA_PSRAM_MB == 8
#define PSRAM_APP_HEAP_BYTES PSRAM8_APP_HEAP
#define PSRAM_LUA_HEAP_BYTES PSRAM8_LUA_HEAP
#define PSRAM_IDX_AREA_BYTES PSRAM8_IDX_AREA
#define PSRAM_PKG_AREA_BYTES PSRAM8_PKG_AREA
#define PSRAM_WORDS_AREA_BYTES PSRAM8_WORDS_AREA
#else
#error "PDA_PSRAM_MB must be 8 or 16"
#endif

#endif
