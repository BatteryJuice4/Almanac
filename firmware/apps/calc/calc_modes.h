/*
 * calc_modes.h — the Calculator's scientific, RPN and programmer engines (calc_modes.c).
 * No UI, so they are unit-tested on the host (tests/unit/test_calc.c). Each takes the
 * keypad's keys as short words ("7", "+", "sin", "enter") and gives the display's text.
 */
#ifndef PDA_APP_CALC_MODES_H
#define PDA_APP_CALC_MODES_H

#include <stdbool.h>
#include <stdint.h>

/* ---- Scientific: an expression typed in full, worked out on "=" -------------------------
 * Precedence (^ before * and /, before + and -), brackets (missing ones closed at "="),
 * implicit multiplication (2pi, 3(4)), unary minus, postfix ! and %, functions sin cos tan
 * asin acos atan ln log sqrt, constants pi and e, "ans" for the last result, "E" for a
 * number's exponent (1.5E3). Keys: digits "." "E" "+" "-" "*" "/" "^" "(" ")" "!" "%",
 * the function names (each adds its name and "("), "pi" "e" "ans", "sq" (adds "^2"),
 * "inv" (adds "^-1"), "exp" ("e^("), "pow10" ("10^("), "deg" (toggles degrees/radians),
 * "=" "b" (backspace) "C". After "=", a digit starts a new expression and an operator
 * continues from the answer. */
#define SCI_EXPR_MAX 80

typedef struct {
    char expr[SCI_EXPR_MAX + 1];
    char result[32]; /* the last result shown, "" before the first */
    double ans;
    bool deg;
    bool done;  /* "=" was pressed: expr is the one worked out */
    bool error; /* ... and it failed: result is "Error" */
} sci_t;

void sci_init(sci_t *s);
bool sci_key(sci_t *s, const char *key);
/* Works out an expression (also for tests): false on a syntax or maths error. */
bool sci_eval(const char *expr, bool deg, double ans, double *out);
/* The expression as shown: '*' as " x ", ans as Ans. */
void sci_show_expr(const sci_t *s, char *out, int cap);

/* ---- RPN: a four-level stack X Y Z T --------------------------------------------------
 * Keys: digits "." "enter" "+" "-" "*" "/" "chs" "swap" "roll" (down) "clx" "b"
 * (backspace while typing, else drop) "C" (clear all) "sqrt" "sq" "inv" "pow" (y^x)
 * "pct" (y * x / 100, Y kept) "lastx". A number typed after an operation pushes the
 * stack; after "enter" it replaces X. */
typedef struct {
    double s[4]; /* X, Y, Z, T */
    double lastx;
    char entry[24];
    bool typing;
    bool lift;
    bool error;
} rpn_t;

void rpn_init(rpn_t *r);
bool rpn_key(rpn_t *r, const char *key);
/* Level i (0 = X) as shown. */
void rpn_show(const rpn_t *r, int level, char *out, int cap);

/* ---- Programmer: whole numbers of 8, 16, 32 or 64 bits ---------------------------------
 * Immediate execution like the basic calculator. Keys: "0".."9" "A".."F" (only those
 * of the base), "+" "-" "*" "/" "mod" "and" "or" "xor" "shl" "shr" (by the next number),
 * "not" "neg" "rol" "ror" (by one), "=" "b" "CE" "AC" (all clear: "C" is a digit),
 * "hex" "dec" "oct" "bin" (the base typed and shown), "bits" (8 -> 16 -> 32 -> 64 -> 8).
 * Decimal shows signed values, the others the bits. Division by zero shows "Error" until
 * a digit or AC. */
typedef struct {
    uint64_t acc, x, last_val;
    char op, last_op;
    bool typing;
    bool error;
    uint8_t base; /* 2, 8, 10, 16 */
    uint8_t bits; /* 8, 16, 32, 64 */
} prog_t;

void prog_init(prog_t *p);
bool prog_key(prog_t *p, const char *key);
/* The value in a base: "-5", "FB", "373", "1111 1011" (binary in groups of four). */
void prog_show(const prog_t *p, int base, char *out, int cap);
/* Is this digit key usable in the current base? */
bool prog_digit_ok(const prog_t *p, const char *key);

#endif
