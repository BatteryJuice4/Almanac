/* test_textcmp.c — searching and sorting with case and accents ignored (ui/textcmp.c). */

#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "ui/fb.h"
#include "ui/textcmp.h"

static void test_fold(void)
{
    uint32_t f[2];
    CHECK(ui_char_fold('A', f) == 1 && f[0] == 'a');
    CHECK(ui_char_fold(0xC9, f) == 1 && f[0] == 'e');  /* É */
    CHECK(ui_char_fold(0x17D, f) == 1 && f[0] == 'z'); /* Ž */
    CHECK(ui_char_fold(0xDF, f) == 2 && f[0] == 's' && f[1] == 's');
    CHECK(ui_char_fold(0xC6, f) == 2 && f[0] == 'a' && f[1] == 'e'); /* Æ */
    CHECK(ui_char_fold(0x301, f) == 0);                               /* combining acute */
    CHECK(ui_char_fold(0x2019, f) == 1 && f[0] == '\'');              /* ’ */
    CHECK(ui_char_fold(0x3C2, f) == 1 && f[0] == 0x3C3);              /* ς: σ */
    CHECK(ui_char_fold(0x416, f) == 1 && f[0] == 0x436);              /* Ж ж */
}

static void test_find(void)
{
    int at, len;
    CHECK(ui_str_find("Café au lait", "cafe", &at, &len) && at == 0 && len == 5);
    CHECK(ui_str_find("Le CAFÉ", "café", &at, &len) && at == 3 && len == 5);
    CHECK(ui_str_find("Große Straße", "strasse", &at, &len) && at == 7 && len == 7);
    CHECK(ui_str_find("Strasse", "straße", NULL, NULL));
    CHECK(ui_str_find("Ærø", "aero", NULL, NULL));
    CHECK(ui_str_find("cafe\xCC\x81!", "café!", NULL, NULL)); /* e + combining acute */
    CHECK(ui_str_find("don’t", "don't", NULL, NULL));
    CHECK(!ui_str_find("cafe", "caff", NULL, NULL));
    CHECK(!ui_str_find("", "a", NULL, NULL));
    CHECK(ui_str_find("abc", "", &at, &len) && at == 0 && len == 0);
    CHECK(ui_str_find_n("abcdef", 3, "cd", NULL, NULL) == false);
    CHECK(ui_str_find_n("abcdef", 4, "cd", &at, NULL) && at == 2);
    CHECK(ui_str_starts("Zürich", "zur", &len) && len == 4);
    CHECK(!ui_str_starts("Zug", "zur", NULL));
}

static int cmp(const void *a, const void *b)
{
    return ui_str_collate(*(const char *const *)a, *(const char *const *)b);
}

static void test_collate(void)
{
    const char *names[] = {"zebra", "Émile", "eve", "Eve", "émile", "apple", "Ève", "ölja", "oak"};
    const char *want[] = {"apple", "émile", "Émile", "eve", "Eve", "Ève", "oak", "ölja", "zebra"};
    qsort(names, 9, sizeof(names[0]), cmp);
    for (int i = 0; i < 9; i++) {
        CHECK(!strcmp(names[i], want[i]));
    }
    CHECK(ui_str_collate("abc", "abc") == 0);
    CHECK(ui_str_collate("ab", "abc") < 0);
    CHECK(ui_str_collate("", "a") < 0);
    CHECK(ui_str_collate("Straße", "Strasse") != 0); /* equal only if the same */
}

int main(void)
{
    ui_fb_init();
    test_fold();
    test_find();
    test_collate();
    TEST_MAIN_END();
}
