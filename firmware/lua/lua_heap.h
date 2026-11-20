/*
 * lua_heap.h — the app heap for Lua: a fixed arena with a segregated-fit allocator.
 *
 * Each running app gets the whole arena (hal_lua_arena(): PSRAM on the final board, SRAM
 * on boards without it) and it is reset when the app stops, so nothing an app does can
 * leak into the next one. Blocks carry an 8-byte header (previous block size, own size +
 * used bit); free blocks sit in exact-size lists up to 256 bytes and power-of-two lists
 * above, found through bitmaps, and merge with free neighbours when released. Payloads
 * are 8-byte aligned. No locking: one Lua state, one task.
 */
#ifndef PDA_LUA_HEAP_H
#define PDA_LUA_HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LH_SMALL_BINS 32 /* block sizes 8, 16, ... 256 bytes */
#define LH_LARGE_BINS 24 /* power-of-two classes above 256 bytes */

typedef struct lh_block lh_block_t;

typedef struct {
    uint8_t *base;
    size_t size;
    size_t used, peak; /* payload bytes handed out */
    size_t limit;      /* refuse to grow `used` past this (0 = whole arena) */
    uint32_t small_map, large_map;
    lh_block_t *small[LH_SMALL_BINS];
    lh_block_t *large[LH_LARGE_BINS];
} lua_heap_t;

/* Takes over `mem` (any alignment; >= 1 KB). */
void lh_init(lua_heap_t *h, void *mem, size_t size);
void *lh_alloc(lua_heap_t *h, size_t n);
void lh_free(lua_heap_t *h, void *p);
/* Like realloc: p == NULL allocates; n == 0 frees and returns NULL. On failure the old
 * block is untouched and NULL is returned. */
void *lh_realloc(lua_heap_t *h, void *p, size_t n);
/* Usable size of an allocated block. */
size_t lh_block_size(const void *p);
/* Largest single allocation that would succeed now. */
size_t lh_largest_free(const lua_heap_t *h);
/* Walks every block and list; false if anything is inconsistent (tests). */
bool lh_check(const lua_heap_t *h);

#endif /* PDA_LUA_HEAP_H */
