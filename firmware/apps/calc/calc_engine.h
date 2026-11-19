/*
 * calc_engine.h — four-function calculator logic (immediate execution, like a pocket
 * calculator: 2 + 3 * 4 = 20). No UI, so it is unit-tested on the host.
 *
 * Keys: '0'..'9' '.'  '+' '-' '*' '/'  '=' '%'
 *       'n' change sign   'E' clear entry   'C' clear all   'b' backspace
 *       'p' M+   'm' M-   'r' MR   'c' MC
 * Repeated '=' repeats the last operation (5 + 2 = = gives 9). Results of 1e12 or more,
 * and division by zero, show "Error" until C (digits also start over).
 */
#ifndef PDA_APP_CALC_ENGINE_H
#define PDA_APP_CALC_ENGINE_H

#include <stdbool.h>

#define CALC_DIGITS 12

typedef struct {
    double acc;      /* left operand */
    double x;        /* value shown when not typing */
    double mem;      /* memory register */
    double last_val; /* for repeated '=' */
    char last_op;
    char op; /* pending operator, 0 = none */
    char entry[CALC_DIGITS + 4];
    bool typing; /* entry[] is being typed */
    bool error;
} calc_t;

void calc_init(calc_t *c);
/* Returns false for keys it does not know. */
bool calc_key(calc_t *c, char key);
/* Text for the display ("0", "-12.5", "Error"). */
const char *calc_display(calc_t *c);
bool calc_has_memory(const calc_t *c);

#endif
