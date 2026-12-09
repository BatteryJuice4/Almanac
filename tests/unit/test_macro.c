/* test_macro.c — macro files' lines (os/macro_fmt.c): reading, writing, the title rule. */
#include <string.h>

#include "os/macro_fmt.h"
#include "test.h"

static void round_trip(const char *line)
{
    macro_step_t s;
    char out[MACRO_LINE_MAX];
    CHECK(macro_parse(line, &s));
    CHECK(macro_format(&s, out, sizeof(out)) > 0);
    if (strcmp(out, line) != 0) {
        fprintf(stderr, "round trip: [%s] -> [%s]\n", line, out);
        g_test_failures++;
    }
}

int main(void)
{
    macro_step_t s;
    CHECK(macro_parse("almanac-macro 1", &s));
    CHECK_EQ(s.kind, MACRO_HEADER);
    CHECK_EQ(s.id, 1);
    CHECK(macro_parse("name Shopping memo  ", &s));
    CHECK(strcmp(s.text, "Shopping memo") == 0);
    CHECK(macro_parse("app memo                      # open an app", &s));
    CHECK_EQ(s.kind, MACRO_APP);
    CHECK(strcmp(s.word, "memo") == 0);
    CHECK(macro_parse("in memo \"Memo Pad\"  # check", &s));
    CHECK(strcmp(s.text, "Memo Pad") == 0);
    CHECK(macro_parse("type \"Shopping\\nmilk # not a comment\\\"\"", &s));
    CHECK(strcmp(s.text, "Shopping\nmilk # not a comment\"") == 0);
    CHECK(macro_parse("row 12 3", &s));
    CHECK_EQ(s.id, 12);
    CHECK_EQ(s.row, 3);
    CHECK_EQ(s.col, -1);
    CHECK(macro_parse("row 12 3 1", &s));
    CHECK_EQ(s.col, 1);
    CHECK(macro_parse("pen 40,80 42,85 60,90", &s));
    CHECK_EQ(s.npts, 3);
    CHECK_EQ(s.py[2], 90);
    CHECK(macro_parse("", &s));
    CHECK_EQ(s.kind, MACRO_NONE);
    CHECK(macro_parse("   # just a comment", &s));
    CHECK_EQ(s.kind, MACRO_NONE);
    /* Not steps. */
    CHECK(!macro_parse("jump 3", &s));
    CHECK(!macro_parse("control", &s));
    CHECK(!macro_parse("control 0", &s));
    CHECK(!macro_parse("type unquoted", &s));
    CHECK(!macro_parse("type \"open", &s));
    CHECK(!macro_parse("row 1", &s));
    CHECK(!macro_parse("pen 1;2", &s));
    CHECK(!macro_parse("app memo extra", &s));

    round_trip("almanac-macro 1");
    round_trip("name Shopping memo");
    round_trip("app memo");
    round_trip("in memo \"Memo Pad\"");
    round_trip("control 7");
    round_trip("row 12 3");
    round_trip("row 12 3 1");
    round_trip("type \"Shopping\\nmilk\\t\\\\ \\\"x\\\"\"");
    round_trip("menu \"Record\" \"Beam Memo\"");
    round_trip("key home");
    round_trip("pen 40,80 42,85 60,90");
    round_trip("wait 1500");
    round_trip("control 3  # New");
    round_trip("type \"a # b\"  # note");
    CHECK(macro_parse("control 3   # New  ", &s));
    CHECK(strcmp(s.note, "New") == 0);
    CHECK(macro_parse("type \"a # b\"", &s));
    CHECK(s.note[0] == '\0');
    char d0[64];
    macro_describe(&s, d0, sizeof(d0));
    CHECK(macro_parse("control 3 # Done", &s));
    macro_describe(&s, d0, sizeof(d0));
    CHECK(strcmp(d0, "Tap Done") == 0);

    /* Titles: compared, except those with digits (dates, times). */
    CHECK(macro_title_matches("Memo Pad", "Memo Pad"));
    CHECK(!macro_title_matches("Memo Pad", "New Memo"));
    CHECK(macro_title_matches("Dec 9, 26", "Dec 10, 26"));
    CHECK(macro_title_matches("", NULL));

    char d[64];
    CHECK(macro_parse("type \"a long line of text to be cut short here\"", &s));
    macro_describe(&s, d, sizeof(d));
    CHECK(strncmp(d, "Type \"a long line", 17) == 0);
    CHECK(strstr(d, "...") != NULL);
    TEST_MAIN_END();
}
