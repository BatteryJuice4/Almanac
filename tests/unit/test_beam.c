/* test_beam.c — the beam wire format (docs/beam.md). */
#include <string.h>

#include "hal.h"
#include "os/beam.h"
#include "test.h"

int main(void)
{
    static uint8_t buf[HAL_BT_BEAM_MAX];
    const char *memo = "Shopping list\nmilk, eggs\n";
    int n = beam_build(buf, sizeof(buf), BEAM_MEMO, "Shopping list", "Ray's\nPDA", memo,
                       (int)strlen(memo));
    CHECK(n > 0);
    const char *want = "PDA-BEAM 1\nkind: memo\ntitle: Shopping list\nfrom: Ray's PDA\n"
                       "length: 25\n\nShopping list\nmilk, eggs\n";
    CHECK_EQ(n, (int)strlen(want)); /* the newline in the name became a space */
    CHECK(memcmp(buf, want, (size_t)n) == 0);

    beam_info_t in;
    CHECK(beam_parse(buf, n, &in));
    CHECK_EQ(in.kind, BEAM_MEMO);
    CHECK(strcmp(in.title, "Shopping list") == 0);
    CHECK(strcmp(in.from, "Ray's PDA") == 0);
    CHECK_EQ(in.len, 25);
    CHECK(memcmp(in.body, memo, 25) == 0);

    /* Cut short, wrong magic, no blank line: refused. */
    CHECK(!beam_parse(buf, n - 1, &in));
    CHECK(!beam_parse((const uint8_t *)"PDA-BEAM 2\n\n", 12, &in));
    CHECK(!beam_parse((const uint8_t *)"PDA-BEAM 1\nkind: memo\n", 22, &in));

    /* A newer sender's extra keys are ignored; an unknown kind parses as BEAM_KINDS. */
    const char *v2 = "PDA-BEAM 1\nkind: song\ntitle: x\ncolor: red\nlength: 2\n\nhi";
    CHECK(beam_parse((const uint8_t *)v2, (int)strlen(v2), &in));
    CHECK_EQ(in.kind, BEAM_KINDS);
    CHECK_EQ(in.len, 2);

    /* Too big for the buffer. */
    CHECK_EQ(beam_build(buf, 64, BEAM_MEMO, "t", "f", memo, 60), -1);

    TEST_MAIN_END();
}
