/* amalloc.c — see amalloc.h. Each block starts with an 8-byte header: its size
 * (header included, a multiple of 8) and a tag that tells live blocks from free ones,
 * so a double free or a stray pointer is caught instead of corrupting the list. */
#include "os/amalloc.h"

#include <string.h>

#define TAG_USED 0xA110C8EDu
#define TAG_FREE 0xF4EEB10Cu
#define HDR      8u
#define MIN_BLK  16u

typedef struct {
    uint32_t size;
    uint32_t tag;
} hdr_t;

struct amalloc_free {
    hdr_t h;
    amalloc_free_t *next;
};

static size_t round8(size_t n)
{
    return (n + 7u) & ~(size_t)7u;
}

void amalloc_reset(amalloc_t *a, void *(*grow)(size_t), size_t chunk)
{
    memset(a, 0, sizeof(*a));
    a->grow = grow;
    a->chunk = chunk < 256 ? 256 : round8(chunk);
}

/* Puts block b (size bytes) into the free list in address order, joining neighbours. */
static void insert_free(amalloc_t *a, uint8_t *b, size_t size)
{
    amalloc_free_t *f = (amalloc_free_t *)b;
    f->h.size = (uint32_t)size;
    f->h.tag = TAG_FREE;
    amalloc_free_t **pp = &a->free, *prev = NULL;
    while (*pp && (uint8_t *)*pp < b) {
        prev = *pp;
        pp = &(*pp)->next;
    }
    f->next = *pp;
    *pp = f;
    if (f->next && b + f->h.size == (uint8_t *)f->next) { /* join the next one */
        f->h.size += f->next->h.size;
        f->next = f->next->next;
    }
    if (prev && (uint8_t *)prev + prev->h.size == b) { /* and the one before */
        prev->h.size += f->h.size;
        prev->next = f->next;
    }
}

void *amalloc(amalloc_t *a, size_t size)
{
    if (size > 0x7fffff00u) {
        return NULL;
    }
    size_t need = round8(size + HDR);
    if (need < MIN_BLK) {
        need = MIN_BLK;
    }
    for (int attempt = 0; attempt < 2; attempt++) {
        for (amalloc_free_t **pp = &a->free; *pp; pp = &(*pp)->next) {
            amalloc_free_t *f = *pp;
            if (f->h.size < need) {
                continue;
            }
            uint8_t *b = (uint8_t *)f;
            size_t left = f->h.size - need;
            if (left >= MIN_BLK) { /* split: the rest stays free */
                amalloc_free_t *rest = (amalloc_free_t *)(b + need);
                rest->h.size = (uint32_t)left;
                rest->h.tag = TAG_FREE;
                rest->next = f->next;
                *pp = rest;
            } else {
                need = f->h.size;
                *pp = f->next;
            }
            hdr_t *h = (hdr_t *)b;
            h->size = (uint32_t)need;
            h->tag = TAG_USED;
            a->in_use += need;
            if (a->in_use > a->peak) {
                a->peak = a->in_use;
            }
            void *p = b + HDR;
            memset(p, 0, need - HDR);
            return p;
        }
        if (attempt == 0) {
            size_t want = need > a->chunk ? need : a->chunk;
            uint8_t *m = a->grow ? (uint8_t *)a->grow(want) : NULL;
            if (!m && want > need) {
                want = need; /* a smaller chunk may still fit */
                m = a->grow ? (uint8_t *)a->grow(want) : NULL;
            }
            if (!m) {
                return NULL;
            }
            insert_free(a, m, want);
        }
    }
    return NULL;
}

static hdr_t *live(void *p)
{
    hdr_t *h = (hdr_t *)((uint8_t *)p - HDR);
    return h->tag == TAG_USED && h->size >= MIN_BLK && (h->size & 7u) == 0 ? h : NULL;
}

int afree(amalloc_t *a, void *p)
{
    if (!p) {
        return 1;
    }
    hdr_t *h = live(p);
    if (!h) {
        return 0;
    }
    a->in_use -= h->size;
    insert_free(a, (uint8_t *)h, h->size);
    return 1;
}

void *arealloc(amalloc_t *a, void *p, size_t size)
{
    if (!p) {
        return amalloc(a, size);
    }
    hdr_t *h = live(p);
    if (!h || size > 0x7fffff00u) {
        return NULL;
    }
    size_t need = round8(size + HDR);
    if (need < MIN_BLK) {
        need = MIN_BLK;
    }
    if (need <= h->size) {
        return p; /* shrinking: keep the block as it is */
    }
    /* Grow in place into a free neighbour right after it. */
    uint8_t *end = (uint8_t *)h + h->size;
    for (amalloc_free_t **pp = &a->free; *pp; pp = &(*pp)->next) {
        if ((uint8_t *)*pp == end && h->size + (*pp)->h.size >= need) {
            amalloc_free_t *f = *pp;
            size_t total = h->size + f->h.size, left = total - need;
            amalloc_free_t *next = f->next;
            size_t old = h->size;
            if (left >= MIN_BLK) {
                amalloc_free_t *rest = (amalloc_free_t *)((uint8_t *)h + need);
                rest->h.size = (uint32_t)left;
                rest->h.tag = TAG_FREE;
                rest->next = next;
                *pp = rest;
                h->size = (uint32_t)need;
            } else {
                *pp = next;
                h->size = (uint32_t)total;
            }
            memset((uint8_t *)h + old, 0, h->size - old);
            a->in_use += h->size - old;
            if (a->in_use > a->peak) {
                a->peak = a->in_use;
            }
            return p;
        }
    }
    void *q = amalloc(a, size);
    if (!q) {
        return NULL; /* p is untouched, as realloc does */
    }
    memcpy(q, p, h->size - HDR);
    afree(a, p);
    return q;
}

size_t amalloc_largest(const amalloc_t *a)
{
    size_t best = 0;
    for (const amalloc_free_t *f = a->free; f; f = f->next) {
        if (f->h.size > best) {
            best = f->h.size;
        }
    }
    return best > sizeof(hdr_t) ? best - sizeof(hdr_t) : 0;
}

size_t amalloc_spare(const amalloc_t *a)
{
    size_t n = 0;
    for (const amalloc_free_t *f = a->free; f; f = f->next) {
        n += f->h.size;
    }
    return n;
}
