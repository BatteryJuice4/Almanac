#include "lua/lua_heap.h"

#include <string.h>

struct lh_block {
    uint32_t prev_size; /* total size of the block before this one, 0 for the first */
    uint32_t size;      /* total size including this header; bit 0 = in use */
    /* Free blocks only: */
    lh_block_t *next, *prev;
};

#define HDR       8u
#define USED      1u
#define ALIGN8(n) (((n) + 7u) & ~(size_t)7u)
#define MIN_BLOCK ((uint32_t)ALIGN8(sizeof(lh_block_t)))
#define SMALL_MAX (LH_SMALL_BINS * 8u) /* 256: exact-size bins of 8-byte steps */

static inline uint32_t bsize(const lh_block_t *b)
{
    return b->size & ~USED;
}

static inline bool is_used(const lh_block_t *b)
{
    return (b->size & USED) != 0;
}

static inline lh_block_t *next_block(const lh_block_t *b)
{
    return (lh_block_t *)((uint8_t *)b + bsize(b));
}

static inline lh_block_t *prev_block(const lh_block_t *b)
{
    return b->prev_size ? (lh_block_t *)((uint8_t *)b - b->prev_size) : NULL;
}

static inline void *payload(lh_block_t *b)
{
    return (uint8_t *)b + HDR;
}

static inline lh_block_t *block_of(const void *p)
{
    return (lh_block_t *)((uint8_t *)p - HDR);
}

static int floor_log2(uint32_t v)
{
    int n = 0;
    while (v >>= 1) {
        n++;
    }
    return n;
}

static inline int ctz32(uint32_t v)
{
    return __builtin_ctz(v);
}

/* ---- Free lists ------------------------------------------------------------------------ */

static lh_block_t **bin_for(lua_heap_t *h, uint32_t size, uint32_t **map, int *bit)
{
    if (size <= SMALL_MAX) {
        *bit = (int)(size / 8u) - 1;
        *map = &h->small_map;
        return &h->small[*bit];
    }
    int l = floor_log2(size) - 8; /* 257..511 -> 0, 512..1023 -> 1, ... */
    if (l >= LH_LARGE_BINS) {
        l = LH_LARGE_BINS - 1;
    }
    *bit = l;
    *map = &h->large_map;
    return &h->large[l];
}

static void list_insert(lua_heap_t *h, lh_block_t *b)
{
    uint32_t *map;
    int bit;
    lh_block_t **head = bin_for(h, bsize(b), &map, &bit);
    b->prev = NULL;
    b->next = *head;
    if (*head) {
        (*head)->prev = b;
    }
    *head = b;
    *map |= 1u << bit;
}

static void list_remove(lua_heap_t *h, lh_block_t *b)
{
    uint32_t *map;
    int bit;
    lh_block_t **head = bin_for(h, bsize(b), &map, &bit);
    if (b->prev) {
        b->prev->next = b->next;
    } else {
        *head = b->next;
    }
    if (b->next) {
        b->next->prev = b->prev;
    }
    if (!*head) {
        *map &= ~(1u << bit);
    }
}

/* Marks `b` free, merges it with free neighbours and files it. */
static void release(lua_heap_t *h, lh_block_t *b)
{
    b->size = bsize(b);
    lh_block_t *n = next_block(b);
    if (!is_used(n)) {
        list_remove(h, n);
        b->size += bsize(n);
    }
    lh_block_t *p = prev_block(b);
    if (p && !is_used(p)) {
        list_remove(h, p);
        p->size += bsize(b);
        b = p;
    }
    next_block(b)->prev_size = bsize(b);
    list_insert(h, b);
}

/* Cuts `b` (in use) down to `need` bytes if the rest makes a block; frees the rest. */
static void trim(lua_heap_t *h, lh_block_t *b, uint32_t need)
{
    uint32_t sz = bsize(b);
    if (sz - need < MIN_BLOCK) {
        return;
    }
    b->size = need | USED;
    lh_block_t *rest = next_block(b);
    rest->prev_size = need;
    rest->size = (sz - need) | USED;
    next_block(rest)->prev_size = sz - need;
    release(h, rest);
}

static lh_block_t *find(lua_heap_t *h, uint32_t need)
{
    if (need <= SMALL_MAX) {
        uint32_t mask = h->small_map & (~0u << (need / 8u - 1));
        if (mask) {
            return h->small[ctz32(mask)];
        }
    }
    int l = 0;
    if (need > SMALL_MAX) {
        l = floor_log2(need) - 8;
        if (l >= LH_LARGE_BINS) {
            l = LH_LARGE_BINS - 1;
        }
        /* Blocks in the need's own class may be smaller: first fit. */
        for (lh_block_t *b = h->large[l]; b; b = b->next) {
            if (bsize(b) >= need) {
                return b;
            }
        }
        l++;
    }
    if (l >= LH_LARGE_BINS) {
        return NULL;
    }
    uint32_t mask = h->large_map & (~0u << l);
    if (!mask) {
        return NULL;
    }
    int bin = ctz32(mask);
    if (bin == LH_LARGE_BINS - 1) { /* the last class has no upper bound */
        for (lh_block_t *b = h->large[bin]; b; b = b->next) {
            if (bsize(b) >= need) {
                return b;
            }
        }
        return NULL;
    }
    return h->large[bin];
}

/* ---- API ------------------------------------------------------------------------------- */

void lh_init(lua_heap_t *h, void *mem, size_t size)
{
    memset(h, 0, sizeof(*h));
    uintptr_t a = ((uintptr_t)mem + 7u) & ~(uintptr_t)7u;
    size -= a - (uintptr_t)mem;
    size &= ~(size_t)7u;
    if (size > 0x7FFFFFF0u) {
        size = 0x7FFFFFF0u;
    }
    h->base = (uint8_t *)a;
    h->size = size;
    lh_block_t *first = (lh_block_t *)h->base;
    first->prev_size = 0;
    first->size = (uint32_t)(size - HDR) | USED;
    lh_block_t *end = next_block(first); /* sentinel: size 0, always in use */
    end->prev_size = bsize(first);
    end->size = USED;
    release(h, first);
}

static uint32_t need_for(size_t n)
{
    if (n > 0x7FFFFF00u) {
        return 0;
    }
    uint32_t need = (uint32_t)ALIGN8(n + HDR);
    return need < MIN_BLOCK ? MIN_BLOCK : need;
}

static bool within_limit(const lua_heap_t *h, size_t extra)
{
    return !h->limit || h->used + extra <= h->limit;
}

static void account(lua_heap_t *h, long delta)
{
    h->used = (size_t)((long)h->used + delta);
    if (h->used > h->peak) {
        h->peak = h->used;
    }
}

void *lh_alloc(lua_heap_t *h, size_t n)
{
    uint32_t need = need_for(n);
    if (!need || !within_limit(h, need - HDR)) {
        return NULL;
    }
    lh_block_t *b = find(h, need);
    if (!b) {
        return NULL;
    }
    list_remove(h, b);
    b->size |= USED;
    trim(h, b, need);
    account(h, (long)(bsize(b) - HDR));
    return payload(b);
}

void lh_free(lua_heap_t *h, void *p)
{
    if (!p) {
        return;
    }
    lh_block_t *b = block_of(p);
    account(h, -(long)(bsize(b) - HDR));
    release(h, b);
}

void *lh_realloc(lua_heap_t *h, void *p, size_t n)
{
    if (!p) {
        return lh_alloc(h, n);
    }
    if (n == 0) {
        lh_free(h, p);
        return NULL;
    }
    uint32_t need = need_for(n);
    if (!need) {
        return NULL;
    }
    lh_block_t *b = block_of(p);
    uint32_t cur = bsize(b);
    if (need <= cur) {
        trim(h, b, need);
        account(h, (long)bsize(b) - (long)cur);
        return p;
    }
    lh_block_t *nb = next_block(b);
    if (!is_used(nb) && cur + bsize(nb) >= need && within_limit(h, need - cur)) {
        list_remove(h, nb);
        b->size = (cur + bsize(nb)) | USED;
        next_block(b)->prev_size = bsize(b);
        trim(h, b, need);
        account(h, (long)bsize(b) - (long)cur);
        return p;
    }
    void *q = lh_alloc(h, n);
    if (!q) {
        return NULL;
    }
    memcpy(q, p, cur - HDR);
    lh_free(h, p);
    return q;
}

size_t lh_block_size(const void *p)
{
    return bsize(block_of(p)) - HDR;
}

size_t lh_largest_free(const lua_heap_t *h)
{
    uint32_t best = 0;
    for (int i = 0; i < LH_SMALL_BINS; i++) {
        if (h->small[i] && bsize(h->small[i]) > best) {
            best = bsize(h->small[i]);
        }
    }
    for (int i = 0; i < LH_LARGE_BINS; i++) {
        for (const lh_block_t *b = h->large[i]; b; b = b->next) {
            if (bsize(b) > best) {
                best = bsize(b);
            }
        }
    }
    return best > HDR ? best - HDR : 0;
}

bool lh_check(const lua_heap_t *h)
{
    size_t used = 0, nfree = 0, listed = 0;
    const lh_block_t *b = (const lh_block_t *)h->base, *prev = NULL;
    for (;;) {
        uint32_t sz = bsize(b);
        if ((uint8_t *)b < h->base || (uint8_t *)b >= h->base + h->size) {
            return false;
        }
        if (b->prev_size != (prev ? bsize(prev) : 0)) {
            return false;
        }
        if (sz == 0) {
            break; /* sentinel */
        }
        if (sz % 8u || sz < MIN_BLOCK) {
            return false;
        }
        if (is_used(b)) {
            used += sz - HDR;
        } else {
            nfree++;
            if (prev && !is_used(prev)) {
                return false; /* two free neighbours should have merged */
            }
        }
        prev = b;
        b = next_block(b);
    }
    if ((const uint8_t *)b + HDR != h->base + h->size || used != h->used) {
        return false;
    }
    for (int k = 0; k < 2; k++) {
        int bins = k ? LH_LARGE_BINS : LH_SMALL_BINS;
        for (int i = 0; i < bins; i++) {
            const lh_block_t *head = k ? h->large[i] : h->small[i];
            uint32_t map = k ? h->large_map : h->small_map;
            if (!head != !(map & (1u << i))) {
                return false;
            }
            const lh_block_t *pv = NULL;
            for (const lh_block_t *f = head; f; f = f->next) {
                uint32_t *m;
                int bit;
                if (is_used(f) || f->prev != pv ||
                    bin_for((lua_heap_t *)h, bsize(f), &m, &bit) !=
                        (k ? &((lua_heap_t *)h)->large[i] : &((lua_heap_t *)h)->small[i])) {
                    return false;
                }
                pv = f;
                if (++listed > nfree) {
                    return false;
                }
            }
        }
    }
    return listed == nfree;
}
