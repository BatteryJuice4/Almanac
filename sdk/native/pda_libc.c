/*
 * pda_libc.c — the C library's memory functions for native apps on the device: malloc() and
 * the rest take the app's own memory (pda_malloc), released when the app stops. newlib's
 * snprintf() refers to them too, so without these it would not link. Compiled into every C
 * app for the device (sdk/native/pda_app.cmake); left out by the linker when nothing uses it.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "pda_native.h"

struct _reent;

void *_malloc_r(struct _reent *r, size_t n)
{
    (void)r;
    return pda_malloc(n);
}

void _free_r(struct _reent *r, void *p)
{
    (void)r;
    pda_free(p);
}

void *_realloc_r(struct _reent *r, void *p, size_t n)
{
    (void)r;
    return pda_realloc(p, n);
}

void *_calloc_r(struct _reent *r, size_t n, size_t size)
{
    (void)r;
    if (size && n > SIZE_MAX / size) {
        return NULL;
    }
    void *p = pda_malloc(n * size);
    return p ? memset(p, 0, n * size) : NULL;
}

void *malloc(size_t n)
{
    return pda_malloc(n);
}

void free(void *p)
{
    pda_free(p);
}

void *realloc(void *p, size_t n)
{
    return pda_realloc(p, n);
}

void *calloc(size_t n, size_t size)
{
    return _calloc_r(NULL, n, size);
}
