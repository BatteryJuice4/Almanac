/* test_amalloc.c — the app allocator behind pda_malloc: alignment, zeroing, reuse,
 * joining freed neighbours, realloc in place and by moving, bad frees, running out. */
#include <stdlib.h>
#include <string.h>

#include "os/amalloc.h"
#include "test.h"

static uint8_t s_pool[64 * 1024] __attribute__((aligned(8)));
static size_t s_used;
static int s_grows;

static void *grow(size_t n)
{
    if (s_used + n > sizeof(s_pool)) {
        return NULL;
    }
    void *p = s_pool + s_used;
    s_used += (n + 7) & ~(size_t)7;
    s_grows++;
    return p;
}

int main(void)
{
    amalloc_t a;
    amalloc_reset(&a, grow, 4096);
    uint8_t *p = amalloc(&a, 10);
    CHECK(p != NULL);
    CHECK_EQ((uintptr_t)p % 8, 0);
    for (int i = 0; i < 10; i++) {
        CHECK_EQ(p[i], 0);
    }
    memset(p, 0xAA, 10);
    uint8_t *q = amalloc(&a, 100);
    CHECK(q > p);
    CHECK_EQ(s_grows, 1); /* both from the first chunk */
    CHECK(afree(&a, p));
    uint8_t *r = amalloc(&a, 8); /* reuses p's place, zeroed */
    CHECK(r == p);
    CHECK_EQ(r[0], 0);
    CHECK(!afree(&a, r + 1)); /* not a block */
    CHECK(afree(&a, r));
    CHECK(!afree(&a, r)); /* double free caught */
    CHECK(afree(&a, NULL));

    /* Freed neighbours join: three blocks freed make room for one big one there. */
    amalloc_reset(&a, grow, 4096);
    s_used = 0;
    s_grows = 0;
    uint8_t *b1 = amalloc(&a, 100), *b2 = amalloc(&a, 100), *b3 = amalloc(&a, 100);
    uint8_t *keep = amalloc(&a, 100);
    CHECK(afree(&a, b1));
    CHECK(afree(&a, b3));
    CHECK(afree(&a, b2)); /* joins both sides */
    uint8_t *big = amalloc(&a, 300);
    CHECK(big == b1);
    CHECK(keep != NULL);

    /* realloc: in place into a free neighbour, keeping the contents. */
    amalloc_reset(&a, grow, 4096);
    s_used = 0;
    uint8_t *x = amalloc(&a, 16), *y = amalloc(&a, 16), *z = amalloc(&a, 16);
    memcpy(x, "hello world 1234", 16);
    CHECK(afree(&a, y));
    uint8_t *x2 = arealloc(&a, x, 30);
    CHECK(x2 == x);
    CHECK(!memcmp(x2, "hello world 1234", 16));
    CHECK_EQ(x2[20], 0);
    /* ...and by moving when blocked. */
    uint8_t *x3 = arealloc(&a, x2, 1000);
    CHECK(x3 != NULL && x3 != x2);
    CHECK(!memcmp(x3, "hello world 1234", 16));
    CHECK(z != NULL);
    CHECK(arealloc(&a, x3, 10) == x3); /* shrinking keeps it */
    CHECK(arealloc(&a, NULL, 5) != NULL);

    /* A request bigger than the chunk size gets its own chunk; running out gives NULL
     * and leaves the old block alone. */
    uint8_t *huge = amalloc(&a, 20000);
    CHECK(huge != NULL);
    CHECK(amalloc(&a, 1 << 20) == NULL);
    CHECK(arealloc(&a, huge, 1 << 20) == NULL);
    huge[19999] = 7;
    CHECK(afree(&a, huge));
    CHECK(a.in_use > 0);

    /* Many random allocations and frees keep the list consistent. */
    amalloc_reset(&a, grow, 1024);
    s_used = 0;
    void *slots[64] = {0};
    srand(7);
    for (int i = 0; i < 5000; i++) {
        int k = rand() % 64;
        if (slots[k]) {
            CHECK(afree(&a, slots[k]));
            slots[k] = NULL;
        } else {
            slots[k] = amalloc(&a, (size_t)(rand() % 300));
            CHECK(slots[k] != NULL);
        }
    }
    for (int k = 0; k < 64; k++) {
        CHECK(afree(&a, slots[k]));
    }
    CHECK_EQ(a.in_use, 0);
    TEST_MAIN_END();
}
