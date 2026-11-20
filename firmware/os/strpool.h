/*
 * strpool.h — a string pool for databases on the app heap. A record keeps one offset to
 * a run of NUL-terminated strings ("uid\0summary\0note\0"). Changing a record adds a new
 * run; the old one stays until the database is reloaded, which packs the pool again.
 */
#ifndef PDA_OS_STRPOOL_H
#define PDA_OS_STRPOOL_H

#include <stdbool.h>
#include <stdint.h>

#define SP_NONE UINT32_MAX

typedef struct {
    char *buf;
    uint32_t cap, len;
} sp_t;

/* Adds n strings (NULL = "") as one run. Returns its offset, or SP_NONE if full. */
uint32_t sp_add(sp_t *p, const char *const *strs, int n);
/* String `index` of the run at `off` ("" for SP_NONE). */
const char *sp_get(const sp_t *p, uint32_t off, int index);

#endif
