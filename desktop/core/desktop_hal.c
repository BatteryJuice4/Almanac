/*
 * desktop_hal.c — the parts of the HAL that Almanac Desktop needs for real (the rest comes
 * from tests/unit/fake_hal.c, built with PDA_HOST_REAL): the computer's clock, good
 * random numbers for record IDs, a larger app heap for the record pools, and warnings
 * on stderr.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "hal.h"

/* Record pools are sized from the free heap; indexes are 16-bit, so 8 MB (about four
 * times the device's 2 MB) keeps them in range while holding far more than any card. */
#define DESKTOP_HEAP (8u * 1024u * 1024u)

void *hal_app_heap(size_t *size)
{
    static void *heap;
    if (!heap) {
        heap = calloc(1, DESKTOP_HEAP);
    }
    *size = heap ? DESKTOP_HEAP : 0;
    return heap;
}

int64_t hal_rtc_get(void)
{
    return (int64_t)time(NULL);
}

uint32_t hal_random(void)
{
    static FILE *f;
    static int tried;
    uint32_t v;
    if (!tried) {
        tried = 1;
        f = fopen("/dev/urandom", "rb");
        srand((unsigned)time(NULL) ^ (unsigned)clock());
    }
    if (f && fread(&v, sizeof(v), 1, f) == 1) {
        return v;
    }
    /* Fallback (Windows builds will use the system's generator here). */
    return ((uint32_t)rand() << 16) ^ (uint32_t)rand() ^ ((uint32_t)rand() << 8);
}

void hal_vlog(hal_log_level_t level, const char *tag, const char *fmt, va_list ap)
{
    if (level < HAL_LOG_WARN && !getenv("ALMANAC_DEBUG")) {
        return;
    }
    fprintf(stderr, "[%s] ", tag);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

void hal_log(hal_log_level_t level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    hal_vlog(level, tag, fmt, ap);
    va_end(ap);
}
