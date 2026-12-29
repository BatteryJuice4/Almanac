/* test_fieldcheck.c — what field checks accept and the messages they give (ui/fieldcheck.c). */

#include <string.h>

#include "test.h"
#include "ui/fb.h"
#include "ui/fieldcheck.h"

static bool bad(const char *t, unsigned f, int mn, int mx, const char *want)
{
    char msg[UI_CHECK_MSG] = "";
    bool b = ui_check_text(t, f, mn, mx, msg, sizeof(msg));
    return b && (!want || !strcmp(msg, want));
}

int main(void)
{
    ui_fb_init();
    /* empty: only "needed" counts */
    CHECK(bad("", UI_CHECK_REQUIRED, 0, 0, "Required"));
    CHECK(bad("   ", UI_CHECK_REQUIRED, 0, 0, "Required"));
    CHECK(!bad("", UI_CHECK_NUMBER, 1, 9, NULL));
    CHECK(!bad("", UI_CHECK_EMAIL | UI_CHECK_LENGTH, 4, 8, NULL));
    /* numbers */
    CHECK(!bad("12", UI_CHECK_NUMBER, 12, 120, NULL));
    CHECK(!bad(" -5 ", UI_CHECK_NUMBER, -10, 0, NULL));
    CHECK(bad("9", UI_CHECK_NUMBER, 12, 120, "From 12 to 120"));
    CHECK(bad("121", UI_CHECK_NUMBER, 12, 120, NULL));
    CHECK(bad("1.5", UI_CHECK_NUMBER, 0, 9, "Not a number"));
    CHECK(bad("x", UI_CHECK_NUMBER, 0, 9, "Not a number"));
    CHECK(bad("-", UI_CHECK_NUMBER, 0, 9, "Not a number"));
    CHECK(bad("99999999999", UI_CHECK_NUMBER, 0, 2000000000, NULL));
    /* lengths count characters, not bytes */
    CHECK(!bad("Zoë", UI_CHECK_LENGTH, 2, 3, NULL));
    CHECK(bad("Zoë!", UI_CHECK_LENGTH, 2, 3, "2 to 3 characters"));
    CHECK(bad("abcdef", UI_CHECK_LENGTH, 0, 5, "Up to 5 characters"));
    /* email addresses */
    CHECK(!bad("ada@books.example", UI_CHECK_EMAIL, 0, 0, NULL));
    CHECK(bad("ada@books", UI_CHECK_EMAIL, 0, 0, "Not an email address"));
    CHECK(bad("@books.example", UI_CHECK_EMAIL, 0, 0, NULL));
    CHECK(bad("a@b@c.d", UI_CHECK_EMAIL, 0, 0, NULL));
    CHECK(bad("a b@c.d", UI_CHECK_EMAIL, 0, 0, NULL));
    CHECK(bad("a@b.", UI_CHECK_EMAIL, 0, 0, NULL));
    CHECK(bad("a@.b", UI_CHECK_EMAIL, 0, 0, NULL));
    /* "needed" before the rest */
    CHECK(bad("", UI_CHECK_REQUIRED | UI_CHECK_EMAIL, 0, 0, "Required"));
    TEST_MAIN_END();
}
