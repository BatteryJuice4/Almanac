/*
 * amalloc.h — a small first-fit allocator for apps' pda_malloc / pda_realloc / pda_free
 * (pda.h revision 4). It takes memory in chunks from a `grow` function (the app heap,
 * which is all released when the app stops, so nothing here is ever given back) and
 * keeps a free list in address order, joining neighbours when blocks are freed.
 * Blocks are 8-byte aligned. Not thread-safe (apps run on the UI task).
 */
#ifndef PDA_OS_AMALLOC_H
#define PDA_OS_AMALLOC_H

#include <stddef.h>
#include <stdint.h>

typedef struct amalloc_free amalloc_free_t;

typedef struct {
    void *(*grow)(size_t size); /* at least `size` bytes, 8-byte aligned, or NULL */
    size_t chunk;               /* least to ask `grow` for (e.g. 64 KB) */
    amalloc_free_t *free;       /* free blocks in address order */
    size_t in_use;              /* bytes handed out (with headers) */
    size_t peak;
} amalloc_t;

/* Forgets everything (the memory behind it was released). */
void amalloc_reset(amalloc_t *a, void *(*grow)(size_t), size_t chunk);
void *amalloc(amalloc_t *a, size_t size);
void *arealloc(amalloc_t *a, void *p, size_t size);
/* Frees p (NULL is fine). A pointer that isn't a live block is ignored (and false). */
int afree(amalloc_t *a, void *p);

/* Bytes got from `grow` that are free now. */
size_t amalloc_spare(const amalloc_t *a);
/* The biggest free block got from `grow`, as a request can have it (0: none). */
size_t amalloc_largest(const amalloc_t *a);

#endif /* PDA_OS_AMALLOC_H */
