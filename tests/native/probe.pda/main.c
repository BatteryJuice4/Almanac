/* Probe: see tests/native/README.md. Every check it makes ends up in a pda_title(). */
#include <stdio.h> /* (the small C library prints no long long and no floats) */
#include <string.h>

#include "pda_native.h"

static const char *const k_names[] = {"zero", "one", "two", "three", "four", "five"};
static const char *s_who = "Probe"; /* an address in writable data */
static int s_taps;                  /* zero-filled */
static char s_buf[64];
static int (*s_op)(int, int); /* a function's address, set at run time */

static int add(int a, int b) { return a + b; }
static int mul(int a, int b) { return a * b; }
static int (*const k_ops[])(int, int) = {add, mul};

static int pick(int v)
{
    switch (v) { /* a jump table */
    case 0: return 11;
    case 1: return 7;
    case 2: return 320;
    case 3: return -5;
    case 4: return 1000003;
    case 5: return 42;
    default: return 0;
    }
}

static void start(void)
{
    s_op = k_ops[s_taps == 0];
    char *m = pda_malloc(32);
    strcpy(m, s_who);
    long long big = (long long)s_op(123456, 1000) * 1000; /* 64-bit arithmetic */
    snprintf(s_buf, sizeof(s_buf), "%s %s %d %ld %08lx", m, k_names[5], pick(4) % 1000,
             (long)(big / 7 % 1000003), (unsigned long)0xdeadbeefu >> 4);
    pda_free(m);
    pda_title(s_buf);
    pda_round_rect(1, 2, 3, 4, 5, PDA_ROLE_TEXT);
}

static void event(const pda_event_t *e)
{
    if (e->type == PDA_EVT_PEN_DOWN) {
        s_taps += e->x;
        snprintf(s_buf, sizeof(s_buf), "%s at %d,%d: %d, %d", k_names[e->x % 6], e->x, e->y, s_taps,
                 pick(e->y % 6));
        pda_title(s_buf);
    }
}

static void stop(void)
{
    pda_title(s_taps ? "bye" : "unused");
}

PDA_APP(start, event, stop);
