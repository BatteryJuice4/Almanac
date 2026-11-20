/* test_lua_heap.c — the Lua arena allocator under random load. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua/lua_heap.h"
#include "test.h"

#define ARENA (256 * 1024)
#define SLOTS 600

static uint8_t s_mem[ARENA + 3];
static unsigned s_seed = 1;

static unsigned rnd(unsigned n)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return (s_seed >> 8) % n;
}

static size_t pick_size(void)
{
    unsigned r = rnd(100);
    if (r < 70) {
        return 1 + rnd(64); /* Lua: mostly small strings, tables, closures */
    }
    if (r < 95) {
        return 64 + rnd(1024);
    }
    return 1024 + rnd(16 * 1024);
}

int main(void)
{
    lua_heap_t h;
    lh_init(&h, s_mem + 3, ARENA); /* deliberately misaligned */
    CHECK(lh_check(&h));
    CHECK(((uintptr_t)h.base & 7) == 0);
    size_t empty = lh_largest_free(&h);
    CHECK(empty > ARENA - 64);

    static void *p[SLOTS];
    static size_t sz[SLOTS];
    static uint8_t tag[SLOTS];
    int fails = 0;
    for (int it = 0; it < 200000; it++) {
        int i = (int)rnd(SLOTS);
        unsigned op = rnd(3);
        if (p[i] && op == 0) {
            for (size_t k = 0; k < sz[i]; k++) {
                if (((uint8_t *)p[i])[k] != tag[i]) {
                    CHECK(!"block contents changed");
                    break;
                }
            }
            lh_free(&h, p[i]);
            p[i] = NULL;
        } else if (p[i] && op == 1) {
            size_t n = pick_size();
            void *q = lh_realloc(&h, p[i], n);
            if (q) {
                size_t keep = n < sz[i] ? n : sz[i];
                for (size_t k = 0; k < keep; k++) {
                    if (((uint8_t *)q)[k] != tag[i]) {
                        CHECK(!"realloc lost contents");
                        break;
                    }
                }
                memset(q, tag[i], n);
                p[i] = q;
                sz[i] = n;
            } else {
                fails++;
            }
        } else if (!p[i]) {
            size_t n = pick_size();
            p[i] = lh_alloc(&h, n);
            if (p[i]) {
                CHECK(((uintptr_t)p[i] & 7) == 0);
                CHECK(lh_block_size(p[i]) >= n);
                tag[i] = (uint8_t)rnd(256);
                memset(p[i], tag[i], n);
                sz[i] = n;
            } else {
                fails++;
            }
        }
        if (it % 5000 == 0 && !lh_check(&h)) {
            CHECK(!"heap inconsistent");
            break;
        }
    }
    CHECK(lh_check(&h));
    printf("random load: peak %zu of %d bytes, %d refusals\n", h.peak, ARENA, fails);
    for (int i = 0; i < SLOTS; i++) {
        lh_free(&h, p[i]);
        p[i] = NULL;
    }
    CHECK(lh_check(&h));
    CHECK_EQ(h.used, 0);
    CHECK_EQ(lh_largest_free(&h), empty); /* everything merged back into one block */

    /* Exhaustion, then everything back. */
    int n = 0;
    while (n < SLOTS && (p[n] = lh_alloc(&h, 1000)) != NULL) {
        n++;
    }
    CHECK(n > 200 && n < SLOTS);
    CHECK(lh_alloc(&h, 1000) == NULL);
    CHECK(lh_check(&h));
    for (int i = 0; i < n; i += 2) { /* free every other block: holes of 1000 */
        lh_free(&h, p[i]);
        p[i] = NULL;
    }
    CHECK(lh_alloc(&h, 4000) == NULL); /* fragmented: no hole is big enough */
    void *small = lh_alloc(&h, 900);
    CHECK(small != NULL); /* but a hole is reused */
    lh_free(&h, small);
    for (int i = 1; i < n; i += 2) {
        lh_free(&h, p[i]);
        p[i] = NULL;
    }
    CHECK(lh_check(&h));
    CHECK_EQ(lh_largest_free(&h), empty);

    /* Growing in place, and the limit. */
    void *a = lh_alloc(&h, 100);
    void *a2 = lh_realloc(&h, a, 5000);
    CHECK(a2 == a); /* the free space right after it is used */
    CHECK(lh_realloc(&h, a2, 1 << 30) == NULL);
    lh_free(&h, a2);
    h.limit = 10000;
    void *b = lh_alloc(&h, 6000);
    CHECK(b != NULL);
    CHECK(lh_alloc(&h, 6000) == NULL);
    CHECK(lh_realloc(&h, b, 12000) == NULL);
    CHECK(lh_realloc(&h, b, 9000) != NULL);
    CHECK(lh_check(&h));
    TEST_MAIN_END();
}
