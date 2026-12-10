/* test_calc.c — calculator engines: basic (calc_engine.c) and the scientific, RPN and
 * programmer modes (calc_modes.c). */
#include <stdio.h>
#include <string.h>

#include "apps/calc/calc_engine.h"
#include "apps/calc/calc_modes.h"
#include "test.h"

static calc_t c;

/* Feeds keys and returns the display. */
static const char *run(const char *keys)
{
    for (; *keys; keys++) {
        calc_key(&c, *keys);
    }
    return calc_display(&c);
}

#define EXPECT(keys, want)                                                                         \
    do {                                                                                           \
        memset(&c, 0, sizeof(c));                                                                  \
        const char *got_ = run(keys);                                                              \
        if (strcmp(got_, want) != 0) {                                                             \
            fprintf(stderr, "%s:%d: '%s' -> '%s', want '%s'\n", __FILE__, __LINE__, keys, got_,    \
                    want);                                                                         \
            g_test_failures++;                                                                     \
        }                                                                                          \
    } while (0)

/* Feeds space-separated keys to an engine. */
static void keys_sci(sci_t *s, const char *keys)
{
    char k[16];
    int n;
    while (sscanf(keys, "%15s%n", k, &n) == 1) {
        CHECK(sci_key(s, k));
        keys += n;
    }
}

static void keys_rpn(rpn_t *r, const char *keys)
{
    char k[16];
    int n;
    while (sscanf(keys, "%15s%n", k, &n) == 1) {
        CHECK(rpn_key(r, k));
        keys += n;
    }
}

static void keys_prog(prog_t *p, const char *keys)
{
    char k[16];
    int n;
    while (sscanf(keys, "%15s%n", k, &n) == 1) {
        CHECK(prog_key(p, k));
        keys += n;
    }
}

#define EVAL(expr, deg, want)                                                                      \
    do {                                                                                           \
        double v_ = 0;                                                                             \
        char b_[32];                                                                               \
        bool ok_ = sci_eval(expr, deg, 7, &v_);                                                    \
        snprintf(b_, sizeof(b_), ok_ ? "%.10g" : "Error", v_);                                     \
        if (strcmp(b_, want)) {                                                                    \
            printf("%s:%d: %s gave %s, not %s\n", __FILE__, __LINE__, expr, b_, want);              \
            g_test_failures++;                                                                        \
        }                                                                                          \
    } while (0)

static void test_sci(void)
{
    EVAL("2+3*4", false, "14");
    EVAL("(2+3)*4", false, "20");
    EVAL("2^3^2", false, "512"); /* right-associative */
    EVAL("-2^2", false, "-4");
    EVAL("2*-3", false, "-6");
    EVAL("2pi", false, "6.283185307");
    EVAL("3(4+1)", false, "15");
    EVAL("sin(30)", true, "0.5");
    EVAL("sin(180)", true, "0");
    EVAL("cos(pi)", false, "-1");
    EVAL("tan(90)", true, "Error");
    EVAL("asin(1)", true, "90");
    EVAL("sqrt(16)+ln(e)", false, "5");
    EVAL("log(1000)", false, "3");
    EVAL("5!", false, "120");
    EVAL("50%", false, "0.5");
    EVAL("1.5E3/3", false, "500");
    EVAL("ans*2", false, "14");
    EVAL("1/0", false, "Error");
    EVAL("sqrt(-1)", false, "Error");
    EVAL("2+", false, "Error");
    EVAL("0.1+0.2", false, "0.3");
    EVAL("10^(-2)", false, "0.01");

    sci_t s;
    memset(&s, 0, sizeof(s));
    s.deg = true;
    keys_sci(&s, "sin 3 0 ) + 2 sq =");
    CHECK(!strcmp(s.result, "4.5"));
    char shown[64];
    sci_show_expr(&s, shown, sizeof(shown));
    CHECK(!strcmp(shown, "sin(30)+2^2"));
    keys_sci(&s, "* 2 ="); /* an operator goes on from the answer */
    CHECK(!strcmp(s.expr, "ans*2"));
    CHECK(!strcmp(s.result, "9"));
    sci_show_expr(&s, shown, sizeof(shown));
    CHECK(!strcmp(shown, "Ans x 2"));
    keys_sci(&s, "1 + ( 2 ="); /* a digit starts again; the bracket is closed */
    CHECK(!strcmp(s.expr, "1+(2)"));
    CHECK(!strcmp(s.result, "3"));
    keys_sci(&s, "cos b"); /* a function and its bracket go together */
    CHECK(!strcmp(s.expr, ""));
    keys_sci(&s, "8 / 0 =");
    CHECK(s.error && !strcmp(s.result, "Error"));
    keys_sci(&s, "deg sin pi / 2 ="); /* radians now */
    CHECK(!s.deg && !strcmp(s.result, "1"));
    keys_sci(&s, "C");
    CHECK(!strcmp(s.expr, "") && s.ans == 1);
}

static void test_rpn(void)
{
    rpn_t r;
    char x[32], y[32];
    rpn_init(&r);
    keys_rpn(&r, "3 enter 4 +");
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "7"));
    keys_rpn(&r, "2 *"); /* a number after an operation pushes */
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "14"));
    rpn_init(&r);
    keys_rpn(&r, "1 enter 2 enter 3 enter 4"); /* T Z Y X = 1 2 3 4 */
    CHECK(r.s[3] == 1 && r.s[2] == 2 && r.s[1] == 3);
    keys_rpn(&r, "+ +"); /* 4+3, then 7+2; T stays 1 and copies down */
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "9"));
    CHECK(r.s[1] == 1 && r.s[2] == 1 && r.s[3] == 1);
    rpn_init(&r);
    keys_rpn(&r, "5 enter 2 swap -"); /* 2 - 5 */
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "-3"));
    keys_rpn(&r, "lastx"); /* X before the last operation: 5 */
    rpn_show(&r, 0, x, sizeof(x));
    rpn_show(&r, 1, y, sizeof(y));
    CHECK(!strcmp(x, "5") && !strcmp(y, "-3"));
    rpn_init(&r);
    keys_rpn(&r, "2 enter 1 0 pow");
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "1024"));
    keys_rpn(&r, "sqrt inv");
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "0.03125"));
    rpn_init(&r);
    keys_rpn(&r, "2 0 0 enter 1 5 pct"); /* 15 % of 200, Y kept */
    rpn_show(&r, 0, x, sizeof(x));
    rpn_show(&r, 1, y, sizeof(y));
    CHECK(!strcmp(x, "30") && !strcmp(y, "200"));
    keys_rpn(&r, "1 2 3 b chs"); /* typing: backspace and sign */
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "-12"));
    keys_rpn(&r, "enter 0 /");
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "Error"));
    keys_rpn(&r, "clx 4 +"); /* the error went, the stack kept: -12 + 4 */
    rpn_show(&r, 0, x, sizeof(x));
    CHECK(!strcmp(x, "-8"));
    keys_rpn(&r, "1 enter 2 roll"); /* roll down: X 2 goes to T */
    CHECK(r.s[3] == 2 && r.s[0] == 1);
    keys_rpn(&r, "b"); /* drop */
    CHECK(r.s[0] == -8 && r.s[1] == 30);
    CHECK(!rpn_key(&r, "zz"));
}

static void test_prog(void)
{
    prog_t p;
    char s[96];
    memset(&p, 0, sizeof(p));
    prog_init(&p); /* decimal, 32 bits */
    keys_prog(&p, "2 5 5 + 1 =");
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "100"));
    prog_show(&p, 2, s, sizeof(s));
    CHECK(!strcmp(s, "0001 0000 0000"));
    prog_show(&p, 8, s, sizeof(s));
    CHECK(!strcmp(s, "400"));
    keys_prog(&p, "AC 5 neg");
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "-5"));
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "FFFFFFFB"));
    keys_prog(&p, "bits bits"); /* 32 -> 64 -> 8 */
    CHECK(p.bits == 8);
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "FB"));
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "-5"));
    keys_prog(&p, "AC hex F F and 0 F =");
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "F"));
    keys_prog(&p, "shl 4 ="); /* 0xF0 */
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "F0"));
    keys_prog(&p, "rol"); /* 8 bits: 1110 0001 */
    prog_show(&p, 2, s, sizeof(s));
    CHECK(!strcmp(s, "1110 0001"));
    keys_prog(&p, "not");
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "1E"));
    keys_prog(&p, "AC 1 2 3"); /* 0x123 does not fit 8 bits: the 3 is refused */
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "12"));
    CHECK(!prog_digit_ok(&p, "G") && prog_digit_ok(&p, "F"));
    keys_prog(&p, "dec"); /* the value stays */
    CHECK(!prog_digit_ok(&p, "A"));
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "18"));
    keys_prog(&p, "AC 1 2 7 +"); /* 8-bit signed decimal: 127 fits, 128 doesn't */
    keys_prog(&p, "1 ="); /* wraps to -128 */
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "-128"));
    keys_prog(&p, "AC 7 neg / 2 ="); /* signed division in decimal */
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "-3"));
    keys_prog(&p, "AC 7 mod 0 =");
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "Error"));
    keys_prog(&p, "+ 1"); /* still the error until a digit or C */
    prog_show(&p, 10, s, sizeof(s));
    CHECK(!strcmp(s, "1"));
    keys_prog(&p, "AC hex C 0 ="); /* C is a digit in hex */
    prog_show(&p, 16, s, sizeof(s));
    CHECK(!strcmp(s, "C0"));
}

int main(void)
{
    test_sci();
    test_rpn();
    test_prog();

    EXPECT("", "0");
    EXPECT("0007", "7");
    EXPECT("12.5", "12.5");
    EXPECT("1..2", "1.2");
    EXPECT(".5", "0.5");
    EXPECT("2+3=", "5");
    EXPECT("2+3*4=", "20"); /* immediate execution */
    EXPECT("2+3*", "5");    /* intermediate result shown */
    EXPECT("9-12=", "-3");
    EXPECT("7/2=", "3.5");
    EXPECT("1/3=", "0.333333333333");
    EXPECT(".1+.2=", "0.3"); /* no binary noise */
    EXPECT("5+2==", "9");    /* repeated = */
    EXPECT("5*-3=", "2");    /* second operator replaces the first */
    EXPECT("8/0=", "Error");
    EXPECT("8/0=5", "5"); /* digits start over after an error */
    EXPECT("8/0=+", "Error");
    EXPECT("999999999999*10=", "Error"); /* >= 1e12 */
    EXPECT("1234567890123", "123456789012"); /* 12 digits max */
    EXPECT("50+10%", "5");   /* percent of the left operand for + / - */
    EXPECT("50+10%=", "55");
    EXPECT("200*5%=", "10");
    EXPECT("5n", "-5");
    EXPECT("5nn", "5");
    EXPECT("0n", "-0"); /* sign shows while typing */
    EXPECT("2+3=n", "-5");
    EXPECT("123b", "12");
    EXPECT("1bb", "0");
    EXPECT("5n" "b", "0");
    EXPECT("2+5E3=", "5"); /* CE clears just the entry */
    EXPECT("2+5C", "0");
    EXPECT("6p", "6");
    EXPECT("6p" "C" "r", "6");      /* memory survives C */
    EXPECT("6p" "2m" "r", "4");
    EXPECT("6p" "c" "r", "0");
    EXPECT("4pC3+r=", "7");
    EXPECT("1e", "1"); /* unknown keys are ignored */

    memset(&c, 0, sizeof(c));
    CHECK(!calc_key(&c, 'z'));
    run("4p");
    CHECK(calc_has_memory(&c));

    TEST_MAIN_END();
}
