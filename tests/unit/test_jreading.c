/* test_jreading.c — a Japanese word's reading (os/jreading.c): the word under a byte, its reading
 * in hiragana, its dictionary form; none for kana words or text that isn't Japanese; and without
 * the dictionary, JR_NO_DIC.
 *
 * Needs the 107 MB dictionary, which is not in the repository: PDA_JA_DIC names a ja-JP_dic.bin
 * made by tools/getvoices.py; without it only the parts that need no dictionary are tested. */
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "fs_posix.h"
#include "hal.h"
#include "os/jreading.h"
#include "test.h"

#include <sys/stat.h>

#define CHECK_STR(a, b)                                                                            \
    do {                                                                                           \
        if (strcmp((a), (b)) != 0) {                                                               \
            fprintf(stderr, "%s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b));            \
        }                                                                                          \
        CHECK(strcmp((a), (b)) == 0);                                                              \
    } while (0)

static jr_t *s_jr; /* NULL: opened for each look-up */

/* The word holding the first byte of `word` in `text`. */
static int look(const char *text, const char *word, jr_word_t *w)
{
    const char *p = strstr(text, word);
    CHECK(p != NULL);
    return jr_lookup(s_jr, text, (int)strlen(text), p ? (int)(p - text) + 1 : 0,
                     w); /* (inside the character) */
}

static void words(const char *k_text)
{
    jr_word_t w;
    CHECK_EQ(look(k_text, "階段", &w), JR_OK);
    CHECK_STR(w.surface, "階段");
    CHECK_STR(w.reading, "かいだん");
    CHECK_STR(w.base, "");
    CHECK_EQ(w.len, (int)strlen("階段"));
    CHECK_EQ(w.at, (int)(strstr(k_text, "階段") - k_text));

    CHECK_EQ(look(k_text, "磨い", &w), JR_OK); /* a verb's form: its dictionary form too */
    CHECK_STR(w.surface, "磨い");
    CHECK_STR(w.reading, "みがい");
    CHECK_STR(w.base, "磨く");
    CHECK_STR(w.base_reading, "みがく");

    CHECK_EQ(look(k_text, "レンズ", &w), JR_OK); /* katakana: nothing to add */
    CHECK_STR(w.surface, "レンズ");
    CHECK_STR(w.reading, "");

    CHECK_EQ(look(k_text, "灯台", &w), JR_OK);
    CHECK(w.reading[0] != '\0');
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    /* a card of our own: PDA/voices holding the dictionary, if there is one */
    char dir[] = "/tmp/test_jreading.XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char path[700];
    snprintf(path, sizeof(path), "%s/PDA", dir);
    mkdir(path, 0700);
    snprintf(path, sizeof(path), "%s/PDA/voices", dir);
    mkdir(path, 0700);
    fs_posix_set_sd_dir(dir);
    hal_fs_init();

    static const char k_text[] = "灯台守は毎晩夕暮れに長い階段を上り、大きなレンズを磨いた。Hello";
    jr_word_t w;
    CHECK(jr_is_japanese(k_text, (int)strlen(k_text), 0));
    CHECK(!jr_is_japanese(k_text, (int)strlen(k_text), (int)(strstr(k_text, "Hello") - k_text)));
    CHECK_EQ(look(k_text, "Hello", &w), JR_NONE);
    int n = (int)strlen(k_text);
    CHECK(jr_near_kanji(k_text, n, (int)(strstr(k_text, "階") - k_text)));
    CHECK(jr_near_kanji(k_text, n, (int)(strstr(k_text, "磨い") - k_text) + 3)); /* い, after 磨 */
    CHECK(!jr_near_kanji(k_text, n, (int)(strstr(k_text, "レンズ") - k_text) + 3));
    CHECK(!jr_near_kanji(k_text, n, (int)(strstr(k_text, "Hello") - k_text)));
    CHECK_EQ(look(k_text, "階段", &w), JR_NO_DIC);
    static uint64_t s_mem[(2u * 1024u * 1024u) / 8u];
    size_t size = jr_size(sizeof(s_mem));
    CHECK(size > 0 && size <= sizeof(s_mem));
    CHECK_EQ(jr_size(64u * 1024u), 0u); /* too little */
    CHECK_EQ(jr_open(&s_jr, s_mem, size), JR_NO_DIC);
    CHECK(s_jr == NULL);

    const char *dic = getenv("PDA_JA_DIC");
    if (!dic || !*dic) {
        printf("test_jreading: PDA_JA_DIC not set (tools/getvoices.py DIR ja-JP makes it): the "
               "rest skipped\n");
        TEST_MAIN_END();
    }
    snprintf(path, sizeof(path), "%s/PDA/voices/ja-JP_dic.bin", dir);
    CHECK_EQ(symlink(dic, path), 0);

    words(k_text);                                /* opened for each */
    CHECK_EQ(jr_open(&s_jr, s_mem, size), JR_OK); /* kept open: the same answers */
    CHECK(s_jr != NULL);
    words(k_text);
    words(k_text);
    CHECK_EQ(look(k_text, "Hello", &w), JR_NONE);
    jr_close(s_jr);
    s_jr = NULL;

    unlink(path);
    TEST_MAIN_END();
}
