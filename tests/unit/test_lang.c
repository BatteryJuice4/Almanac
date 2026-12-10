/* test_lang.c — the user's languages, choosing an app's language, plurals and string files
 * (os/lang.c). */
#include <string.h>

#include "os/cfg.h"
#include "os/lang.h"
#include "test.h"

#define CHECK_STR(a, b)                                                                            \
    do {                                                                                           \
        const char *sa_ = (a), *sb_ = (b);                                                         \
        if (strcmp(sa_, sb_)) {                                                                    \
            fprintf(stderr, "%s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, sa_, sb_);            \
            g_test_failures++;                                                                     \
        }                                                                                          \
    } while (0)

static void test_tags(void)
{
    CHECK(lang_tag_ok("en"));
    CHECK(lang_tag_ok("de-CH"));
    CHECK(lang_tag_ok("es-419"));
    CHECK(lang_tag_ok("sr-Latn"));
    CHECK(lang_tag_ok("sr_latn_RS"));
    CHECK(lang_tag_ok("de-CH-1996"));
    CHECK(lang_tag_ok("ast"));
    CHECK(!lang_tag_ok(""));
    CHECK(!lang_tag_ok("e"));
    CHECK(!lang_tag_ok("english"));
    CHECK(!lang_tag_ok("de-"));
    CHECK(!lang_tag_ok("de-C"));
    CHECK(!lang_tag_ok("de-CH-Latn")); /* script after region */
    CHECK(!lang_tag_ok("12"));
    CHECK(!lang_tag_ok("de,en"));
    CHECK(!lang_tag_ok("de-CH-abcdefghi")); /* too long */

    char t[LANG_TAG_MAX + 1];
    lang_tag_norm("DE_ch", t);
    CHECK_STR(t, "de-CH");
    lang_tag_norm("sr-latn-rs", t);
    CHECK_STR(t, "sr-Latn-RS");
    lang_tag_norm("ES-419", t);
    CHECK_STR(t, "es-419");

    CHECK(lang_info("de-ch") != NULL);
    CHECK_STR(lang_info("pt-br")->name, "Português (Brasil)");
    CHECK(lang_info("xx") == NULL);
    for (int i = 0; i < lang_known_count; i++) { /* every offered tag is well formed */
        CHECK(lang_tag_ok(lang_known[i].tag));
        lang_tag_norm(lang_known[i].tag, t);
        CHECK_STR(t, lang_known[i].tag);
    }
}

static void test_user(void)
{
    cfg_clear();
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    CHECK_EQ(lang_user(tags), 1);
    CHECK_STR(tags[0], "en");

    const char *set[] = {"de-ch", "de", "xx-!!", "DE", "en", "fr", "it"};
    lang_user_set(set, 7);
    CHECK_STR(cfg_get_str("lang", ""), "de-CH,de,en,fr"); /* bad and repeated left out */
    CHECK_EQ(lang_user(tags), 4);
    CHECK_STR(tags[0], "de-CH");
    CHECK_STR(tags[3], "fr");

    lang_user_set(set + 2, 1); /* nothing valid: English */
    CHECK_STR(cfg_get_str("lang", ""), "en");

    cfg_set_str("lang", "de-CH,,bad tag,es-419"); /* a damaged setting */
    CHECK_EQ(lang_user(tags), 2);
    CHECK_STR(tags[1], "es-419");
    cfg_clear();
}

static void test_pick(void)
{
    const char *app[] = {"en", "de", "pt-BR", "es-419", "fr-CA"};
    const char *w1[] = {"de-CH", "en"};
    CHECK_EQ(lang_pick(w1, 2, app, 5), 1); /* de-CH -> de */
    const char *w2[] = {"pt"};
    CHECK_EQ(lang_pick(w2, 1, app, 5), 2); /* pt takes the app's pt-BR */
    const char *w3[] = {"pt-PT", "fr"};
    CHECK_EQ(lang_pick(w3, 2, app, 5), 2); /* pt-PT -> pt -> pt-BR, before French */
    const char *w4[] = {"it", "nl"};
    CHECK_EQ(lang_pick(w4, 2, app, 5), 0); /* nothing: the app's default */
    const char *w5[] = {"it", "es"};
    CHECK_EQ(lang_pick(w5, 2, app, 5), 3); /* the second choice, regional */
    const char *w6[] = {"FR_ca"};
    CHECK_EQ(lang_pick(w6, 1, app, 5), 4); /* case and '_' */
    const char *app2[] = {"de", "de-CH"};
    CHECK_EQ(lang_pick(w1, 2, app2, 2), 1); /* the exact one wins */
    const char *w7[] = {"d"};
    CHECK_EQ(lang_pick(w7, 1, app2, 2), 0); /* "d" is not the start of "de" */
    CHECK_EQ(lang_pick(w1, 2, app, 0), 0);

    cfg_clear();
    const char *mine[] = {"fr-CA", "en"};
    lang_user_set(mine, 2);
    CHECK_EQ(lang_pick_user(app, 5), 4);
    cfg_clear();
}

static void test_plural(void)
{
    CHECK_EQ(lang_script("el"), LANG_SCRIPT_GREEK); /* alphabets, for the writing area */
    CHECK_EQ(lang_script("RU"), LANG_SCRIPT_CYRILLIC);
    CHECK_EQ(lang_script("sr"), LANG_SCRIPT_CYRILLIC);
    CHECK_EQ(lang_script("sr-Latn"), LANG_SCRIPT_LATIN);
    CHECK_EQ(lang_script("uk-UA"), LANG_SCRIPT_CYRILLIC);
    CHECK_EQ(lang_script("de-CH"), LANG_SCRIPT_LATIN);
    CHECK_EQ(lang_script("eli"), LANG_SCRIPT_LATIN);
    CHECK_EQ(lang_script(NULL), LANG_SCRIPT_LATIN);
    CHECK_STR(lang_plural("ru", 1), "one"); /* Russian: 1 21 101, 2-4, the rest */
    CHECK_STR(lang_plural("ru", 21), "one");
    CHECK_STR(lang_plural("ru", 11), "many");
    CHECK_STR(lang_plural("uk", 3), "few");
    CHECK_STR(lang_plural("uk", 13), "many");
    CHECK_STR(lang_plural("be", 25), "many");
    CHECK_STR(lang_plural("mk", 21), "one");
    CHECK_STR(lang_plural("mk", 11), "other");
    CHECK_STR(lang_plural("el", 1), "one");
    CHECK_STR(lang_plural("bg", 2), "other");
    CHECK(lang_info("RU") && !strcmp(lang_info("ru")->english, "Russian"));
    CHECK_STR(lang_plural("en", 1), "one");
    CHECK_STR(lang_plural("en", 0), "other");
    CHECK_STR(lang_plural("en-GB", 2), "other");
    CHECK_STR(lang_plural("fr", 0), "one");
    CHECK_STR(lang_plural("fr-CA", 2), "other");
    CHECK_STR(lang_plural("pt-BR", 0), "one");
    CHECK_STR(lang_plural("pt-PT", 0), "other");
    CHECK_STR(lang_plural("pl", 1), "one");
    CHECK_STR(lang_plural("pl", 3), "few");
    CHECK_STR(lang_plural("pl", 12), "many");
    CHECK_STR(lang_plural("pl", 22), "few");
    CHECK_STR(lang_plural("pl", 25), "many");
    CHECK_STR(lang_plural("cs", 4), "few");
    CHECK_STR(lang_plural("cs", 5), "other");
    CHECK_STR(lang_plural("hr", 21), "one");
    CHECK_STR(lang_plural("hr", 11), "other");
    CHECK_STR(lang_plural("sl", 102), "two");
    CHECK_STR(lang_plural("lt", 11), "other");
    CHECK_STR(lang_plural("lt", 23), "few");
    CHECK_STR(lang_plural("lv", 10), "zero");
    CHECK_STR(lang_plural("lv", 21), "one");
    CHECK_STR(lang_plural("ro", 19), "few");
    CHECK_STR(lang_plural("ro", 20), "other");
    CHECK_STR(lang_plural("cy", 6), "many");
    CHECK_STR(lang_plural("ga", 7), "many");
    CHECK_STR(lang_plural("id", 1), "other");
    CHECK_STR(lang_plural("is", 21), "one");
}

static void test_files(void)
{
    const char *f = "# Example, German\n"
                    "title = Bibel\n"
                    "  go_to=Gehe zu {1}  \r\n"
                    "\n"
                    "verses.one = {1} Vers\n"
                    "verses.other = {1} Verse\n"
                    "two = {2} und {1}\n"
                    "esc = a\\nb \\{1} \\\\ {9}\n"
                    "empty =\n"
                    "#hidden = no\n"
                    "last = no newline";
    int len = (int)strlen(f), n;
    const char *v = lang_find(f, len, "title", &n);
    CHECK(v && n == 5 && !memcmp(v, "Bibel", 5));
    v = lang_find(f, len, "go_to", &n);
    CHECK(v && n == 11 && !memcmp(v, "Gehe zu {1}", 11));
    CHECK(lang_find(f, len, "verses", &n) == NULL);
    CHECK(lang_find(f, len, "hidden", &n) == NULL);
    CHECK(lang_find(f, len, "#hidden", &n) == NULL);
    v = lang_find(f, len, "empty", &n);
    CHECK(v && n == 0);
    v = lang_find(f, len, "last", &n);
    CHECK(v && n == 10);

    char out[64];
    const char *args[] = {"Jona", "Ruth", NULL};
    v = lang_find(f, len, "two", &n);
    CHECK_EQ(lang_format(v, n, args, out, sizeof(out)), 13);
    CHECK_STR(out, "Ruth und Jona");
    v = lang_find(f, len, "esc", &n);
    lang_format(v, n, args, out, sizeof(out));
    CHECK_STR(out, "a\nb {1} \\ {9}"); /* escaped brace and a missing argument kept */
    lang_format(v, n, NULL, out, sizeof(out));
    CHECK_STR(out, "a\nb {1} \\ {9}");

    /* Cut to fit, never inside a character. */
    const char *u = "Gr\xC3\xB6\xC3\x9F"
                    "e";
    char small[5];
    CHECK_EQ(lang_format(u, (int)strlen(u), NULL, small, sizeof(small)), 4);
    CHECK_STR(small, "Gr\xC3\xB6");
    CHECK_EQ(lang_format(u, (int)strlen(u), NULL, small, 4), 2); /* not half of the o */
    CHECK_STR(small, "Gr");
    CHECK_EQ(lang_format(u, (int)strlen(u), NULL, small, 1), 0);
}

int main(void)
{
    test_tags();
    test_user();
    test_pick();
    test_plural();
    test_files();
    TEST_MAIN_END();
}
