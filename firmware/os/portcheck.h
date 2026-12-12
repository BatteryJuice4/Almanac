/*
 * portcheck.h — the port check (docs/porting.md): does this device do what the OS needs from
 * it? Asked through hal.h only, so it is the same on every device and in the simulator.
 * Run it from the Hardware Test app (Check) or the console (`check`) after bringing up a
 * port, a part or a device.
 *
 * It changes nothing it finds: its files are its own and removed again, the clock is only
 * read. What needs a person (is the picture right, do the taps land) is Hardware Test's.
 */
#ifndef PDA_PORTCHECK_H
#define PDA_PORTCHECK_H

#include <stdbool.h>

typedef enum {
    PORTCHECK_OK,
    PORTCHECK_ABSENT, /* this device doesn't have it, and doesn't have to */
    PORTCHECK_FAILED, /* the OS can't rely on it */
} portcheck_verdict_t;

typedef struct {
    const char *what; /* "/flash" */
    portcheck_verdict_t verdict;
    const char *detail; /* "write, read, rename: 41 ms", or what went wrong */
} portcheck_line_t;

typedef struct {
    int ok, absent, failed;
} portcheck_sum_t;

/* Calls fn for each line as it is known. Takes about two seconds. */
void portcheck_run(void (*fn)(void *ctx, const portcheck_line_t *line), void *ctx,
                   portcheck_sum_t *sum);
const char *portcheck_verdict(portcheck_verdict_t v); /* "ok", "-", "FAILED" */

#endif
