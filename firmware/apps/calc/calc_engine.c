#include "apps/calc/calc_engine.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIMIT 1e12

void calc_init(calc_t *c)
{
    double mem = c->mem;
    memset(c, 0, sizeof(*c));
    c->mem = mem; /* C keeps memory, like most calculators */
}

static double current(const calc_t *c)
{
    return c->typing ? strtod(c->entry, NULL) : c->x;
}

static void set_result(calc_t *c, double v)
{
    c->typing = false;
    if (isnan(v) || fabs(v) >= LIMIT) {
        c->error = true;
        c->x = 0;
        return;
    }
    /* Round away binary noise (0.1 + 0.2) to the displayed precision. */
    char s[32];
    snprintf(s, sizeof(s), "%.*g", CALC_DIGITS, v);
    c->x = strtod(s, NULL);
}

static bool apply(calc_t *c, double a, char op, double b, double *out)
{
    switch (op) {
    case '+':
        *out = a + b;
        return true;
    case '-':
        *out = a - b;
        return true;
    case '*':
        *out = a * b;
        return true;
    case '/':
        if (b == 0) {
            c->error = true;
            return false;
        }
        *out = a / b;
        return true;
    default:
        *out = b;
        return true;
    }
}

static int digit_count(const char *s)
{
    int n = 0;
    for (; *s; s++) {
        n += *s >= '0' && *s <= '9';
    }
    return n;
}

static void start_typing(calc_t *c)
{
    if (!c->typing) {
        strcpy(c->entry, "0");
        c->typing = true;
    }
}

bool calc_key(calc_t *c, char key)
{
    if (key == 'C') {
        calc_init(c);
        return true;
    }
    if (c->error) {
        if ((key >= '0' && key <= '9') || key == '.') {
            calc_init(c); /* start over */
        } else {
            return strchr("+-*/=%nEbpmrc", key) != NULL;
        }
    }
    double v, r;
    switch (key) {
    case '0': case '1': case '2': case '3': case '4':
    case '5': case '6': case '7': case '8': case '9':
        start_typing(c);
        if (digit_count(c->entry) >= CALC_DIGITS) {
            return true;
        }
        if (!strcmp(c->entry, "0") || !strcmp(c->entry, "-0")) {
            c->entry[strlen(c->entry) - 1] = key;
        } else {
            size_t n = strlen(c->entry);
            c->entry[n] = key;
            c->entry[n + 1] = '\0';
        }
        return true;
    case '.':
        start_typing(c);
        if (!strchr(c->entry, '.')) {
            strcat(c->entry, ".");
        }
        return true;
    case '+': case '-': case '*': case '/':
        v = current(c);
        if (c->op && c->typing) {
            if (!apply(c, c->acc, c->op, v, &r)) {
                return true;
            }
            set_result(c, r);
            if (c->error) {
                return true;
            }
            v = c->x;
        }
        c->acc = v;
        c->x = v;
        c->op = key;
        c->typing = false;
        return true;
    case '=':
        if (c->op) {
            v = current(c);
            if (apply(c, c->acc, c->op, v, &r)) {
                c->last_op = c->op;
                c->last_val = v;
                set_result(c, r);
            }
            c->op = 0;
        } else if (c->last_op) {
            if (apply(c, current(c), c->last_op, c->last_val, &r)) {
                set_result(c, r);
            }
        } else {
            set_result(c, current(c));
        }
        return true;
    case '%':
        v = current(c);
        v = (c->op == '+' || c->op == '-') ? c->acc * v / 100 : v / 100;
        set_result(c, v);
        return true;
    case 'n':
        if (c->typing) {
            if (c->entry[0] == '-') {
                memmove(c->entry, c->entry + 1, strlen(c->entry));
            } else {
                memmove(c->entry + 1, c->entry, strlen(c->entry) + 1);
                c->entry[0] = '-';
            }
        } else {
            c->x = -c->x;
        }
        return true;
    case 'E':
        c->typing = true;
        strcpy(c->entry, "0");
        return true;
    case 'b':
        if (c->typing) {
            size_t n = strlen(c->entry);
            c->entry[n - 1] = '\0';
            if (!c->entry[0] || !strcmp(c->entry, "-")) {
                strcpy(c->entry, "0");
            }
        }
        return true;
    case 'p':
    case 'm':
        v = current(c);
        c->mem += key == 'p' ? v : -v;
        set_result(c, v);
        return true;
    case 'r':
        set_result(c, c->mem);
        return true;
    case 'c':
        c->mem = 0;
        return true;
    default:
        return false;
    }
}

const char *calc_display(calc_t *c)
{
    static char s[32];
    if (c->error) {
        return "Error";
    }
    if (c->typing) {
        return c->entry;
    }
    if (c->x == 0) {
        return "0"; /* never "-0" */
    }
    snprintf(s, sizeof(s), "%.*g", CALC_DIGITS, c->x);
    return s;
}

bool calc_has_memory(const calc_t *c)
{
    return c->mem != 0;
}
