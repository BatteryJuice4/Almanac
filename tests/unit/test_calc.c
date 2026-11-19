/* test_calc.c — calculator engine. */
#include <string.h>

#include "apps/calc/calc_engine.h"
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

int main(void)
{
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
