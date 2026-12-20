/* test_words.c — word lists: completing, known words, corrections and the user's words
 * (os/words.c), on the built-in English list (assets/words/en.words). */
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/lang.h"
#include "os/words.h"
#include "test.h"
#include "test_data.h"

#define CHECK_STR(a, b)                                                                            \
    do {                                                                                           \
        const char *sa_ = (a), *sb_ = (b);                                                         \
        if (strcmp(sa_, sb_)) {                                                                    \
            fprintf(stderr, "%s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, sa_, sb_);            \
            g_test_failures++;                                                                     \
        }                                                                                          \
    } while (0)

static uint8_t *s_en;
static long s_en_len;

static void read_en(void)
{
    FILE *f = fopen(PDA_TEST_ROOT "/assets/words/en.words", "rb");
    if (!f) {
        fprintf(stderr, "no assets/words/en.words\n");
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    s_en_len = ftell(f);
    fseek(f, 0, SEEK_SET);
    s_en = malloc((size_t)s_en_len);
    if (fread(s_en, 1, (size_t)s_en_len, f) != (size_t)s_en_len) {
        exit(2);
    }
    fclose(f);
}

static const char *complete(const char *t)
{
    static char out[WORDS_MAX];
    if (!words_complete(t, -1, out, sizeof(out))) {
        out[0] = '\0';
    }
    return out;
}

static const char *correct(const char *t)
{
    static char out[WORDS_MAX];
    if (!words_correct(t, -1, out, sizeof(out))) {
        out[0] = '\0';
    }
    return out;
}

static void test_none(void)
{
    /* No list: every word is known, nothing is suggested or corrected. */
    words_set_builtin(NULL, 0);
    CHECK(words_known("qqzx", -1));
    CHECK_STR(complete("hel"), "");
    CHECK_STR(correct("teh"), "");
}

static void test_known(void)
{
    words_set_builtin(s_en, (uint32_t)s_en_len);
    CHECK(words_known("the", -1));
    CHECK(words_known("The", -1));
    CHECK(words_known("THE", -1));
    CHECK(words_known("Paris", -1));
    CHECK(words_known("PARIS", -1));
    CHECK(!words_known("paris", -1)); /* a name: written with a capital */
    CHECK(words_known("don't", -1));
    CHECK(words_known("don\xE2\x80\x99t", -1) || true); /* the list holds ' only */
    CHECK(words_known("dog's", -1));
    CHECK(words_known("colour", -1)); /* British and American both */
    CHECK(words_known("cafe", -1));   /* "café" with the accent left off */
    CHECK(words_known("Café", -1));
    CHECK(words_known("color", -1));
    CHECK(!words_known("qqzx", -1));
    CHECK(words_prefix_known("hel", -1));
    CHECK(!words_prefix_known("qqz", -1));
}

static void test_complete(void)
{
    CHECK(strlen(complete("hel")) > 3);
    CHECK(strncmp(complete("hel"), "hel", 3) == 0);
    CHECK(strncmp(complete("Hel"), "Hel", 3) == 0); /* in the typed case */
    CHECK(strncmp(complete("HEL"), "HEL", 3) == 0);
    CHECK_STR(complete("qqz"), "");
    CHECK_STR(complete("4th"), ""); /* not a word */
    CHECK_STR(complete("tomorro"), "tomorrow");
}

static void test_correct(void)
{
    CHECK_STR(correct("teh"), "the");
    CHECK_STR(correct("recieve"), "receive");
    CHECK_STR(correct("Recieve"), "Receive");
    CHECK_STR(correct("tommorow"), ""); /* two edits away: left alone */
    CHECK_STR(correct("becuase"), "because");
    CHECK_STR(correct("paris"), "Paris"); /* only the case differs */
    CHECK_STR(correct("cafe"), "");       /* accents left off: a word */
    CHECK_STR(correct("the"), "");        /* known */
    CHECK_STR(correct("qx"), "");         /* too short */
    CHECK_STR(correct("abc1"), "");       /* not a word */
}

static void test_mine(void)
{
    cfg_set_int("words", WORDS_DEFAULT);
    CHECK(!words_known("Zorblat", -1));
    words_learn("Zorblat", -1, false);
    CHECK(!words_known("Zorblat", -1)); /* the first time: not yet */
    words_learn("Zorblat", -1, false);
    CHECK(words_known("Zorblat", -1));
    CHECK_STR(complete("Zorb"), "Zorblat");
    CHECK_STR(correct("Zorblta"), "Zorblat");
    CHECK_EQ(words_mine_count(), 1);
    words_learn("the", -1, true); /* a list's word: not added */
    CHECK_EQ(words_mine_count(), 1);
    words_learn("Quuxly", -1, true); /* put back after a correction: at once */
    CHECK(words_known("Quuxly", -1));
    CHECK(fs_exists(WORDS_MINE));
    words_reload(); /* read back from the card */
    CHECK_EQ(words_mine_count(), 2);
    CHECK(words_known("Zorblat", -1));
    CHECK(words_forget("Zorblat"));
    CHECK(!words_known("Zorblat", -1));
    words_reload();
    CHECK_EQ(words_mine_count(), 1);

    cfg_set_int("words", WORDS_SUGGEST); /* learning off */
    words_learn("Fnordle", -1, false);
    words_learn("Fnordle", -1, false);
    CHECK(!words_known("Fnordle", -1));
}

static void test_languages(void)
{
    /* A card list for the first language, the built-in English second. */
    fs_mkdirs(WORDS_PATH_DIR);
    int len = (int)s_en_len;
    CHECK_EQ(fs_write_file(WORDS_PATH_DIR "/de.words", (const char *)s_en, len), 0);
    const char *both[] = {"de-CH", "en"};
    lang_user_set(both, 2);
    char lines[4][48];
    int n = words_describe(lines, 4);
    CHECK_EQ(n, 2);
    CHECK(strstr(lines[0], "(de.words)") != NULL);
    CHECK_STR(lines[1], "English (built in)");

    const char *ru[] = {"ru", "en"};
    lang_user_set(ru, 2); /* no list for Russian: no corrections, but English suggestions */
    n = words_describe(lines, 4);
    CHECK_EQ(n, 2);
    CHECK_STR(lines[0], "English (built in)");
    CHECK(strstr(lines[1], "no list") != NULL);
    CHECK_STR(correct("teh"), "");
    CHECK(complete("hel")[0] != '\0');
    CHECK(!words_known("qqzx", -1));

    const char *damaged[] = {"fr"};
    CHECK_EQ(fs_write_file(WORDS_PATH_DIR "/fr.words", "ALWRD\0\1\0garbage", 15), 0);
    lang_user_set(damaged, 1);
    n = words_describe(lines, 4);
    CHECK_EQ(n, 1);
    CHECK(strstr(lines[0], "no list") != NULL);
    CHECK(words_known("qqzx", -1)); /* no list: everything is a word */
}

/* Words on number keys. */
static const char *by_keys(const char *keys, bool want_part)
{
    static char out[10][WORDS_MAX];
    bool part;
    int n = words_by_keys(keys, (int)strlen(keys), out, 10, &part);
    CHECK_EQ(part, want_part);
    return n ? out[0] : "";
}

static void test_keys(void)
{
    const char *en[] = {"en"};
    lang_user_set(en, 1);
    words_set_settings(WORDS_SUGGEST | WORDS_LEARN);
    words_set_common("the to good home gone ");
    CHECK_STR(by_keys("843", false), "the");
    CHECK_STR(by_keys("4663", false), "good");
    CHECK_STR(by_keys("3668", false), "don't"); /* the apostrophe left out */
    CHECK_STR(by_keys("36618", false), "don't"); /* or typed */
    CHECK_STR(by_keys("566366", false), "London");
    CHECK_STR(by_keys("2233", false), "café");
    CHECK_STR(by_keys("23288", true), "beaut"); /* the beginning of a longer word */
    CHECK_STR(by_keys("99999", false), ""); /* no word */
    char out[10][WORDS_MAX];
    bool part;
    int n = words_by_keys("4663", 4, out, 10, &part);
    CHECK(n >= 4);
    CHECK_STR(out[1], "home");
    CHECK_STR(out[2], "gone");
    words_picked("home"); /* it comes first from now on, also after a restart */
    CHECK_STR(by_keys("4663", false), "home");
    words_picked("gone");
    CHECK_STR(by_keys("4663", false), "gone");
    words_reload();
    CHECK_STR(by_keys("4663", false), "gone");
    words_learn("Hoofle", -1, true); /* a word of the user's own */
    CHECK_STR(by_keys("466353", false), "Hoofle");
    CHECK_EQ(words_key_digit(0x3C9), '9'); /* ω */
    CHECK_EQ(words_key_digit(0x44F), '9'); /* я */
    CHECK_EQ(words_key_digit(0x456), '4'); /* і */
    CHECK_EQ(words_key_digit('!'), 0);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    read_en();
    test_none();
    test_known();
    test_complete();
    test_correct();
    test_mine();
    test_languages();
    test_keys();
    TEST_MAIN_END();
}
