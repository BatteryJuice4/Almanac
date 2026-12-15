/* test_kanji.c — kana to kanji (os/kanji.c) with a small dictionary (tests/unit/kanji-src). */
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/kanji.h"
#include "test.h"
#include "test_data.h"

static kanji_seg_t s_seg[KANJI_SEGS];
static char s_opt[KANJI_OPTIONS][KANJI_TEXT];

/* The phrases of a conversion, "a|b|". */
static const char *conv(const char *kana)
{
    static char out[600];
    out[0] = '\0';
    int at = 0, n = kanji_convert(kana, (int)strlen(kana), s_seg, KANJI_SEGS);
    for (int i = 0; i < n; i++) {
        CHECK(s_seg[i].start == at); /* the phrases cover the kana */
        at += s_seg[i].len;
        strcat(strcat(out, s_seg[i].text), "|");
    }
    CHECK(n == 0 || at == (int)strlen(kana));
    return out;
}

static int option(const char *kana, const char *text)
{
    int n = kanji_options(kana, (int)strlen(kana), s_opt, KANJI_OPTIONS);
    for (int i = 0; i < n; i++) {
        if (!strcmp(s_opt[i], text)) {
            return i;
        }
    }
    return -1;
}

static void put(const char *path, const char *from, long cut)
{
    static char buf[64 * 1024];
    FILE *f = fopen(from, "rb");
    CHECK(f != NULL);
    long n = f ? (long)fread(buf, 1, sizeof(buf), f) : 0;
    if (f) {
        fclose(f);
    }
    n = cut && cut < n ? cut : n;
    CHECK(fs_write_file(path, buf, (int)n) >= 0);
}

#define IS(a, b) CHECK(!strcmp(conv(a), b))
#define DICT "/sd/PDA/words/ja.kanji"
#define FROM PDA_TEST_ROOT "/tests/unit/ja.kanji"

/* The suggestion for the kana while typing, "" for none; *word as kanji_predict gives it. */
static const char *predict(const char *kana, bool *word)
{
    static char out[KANJI_TEXT];
    char reading[KANJI_BYTES + 1];
    bool w;
    out[0] = '\0';
    int n = kanji_predict(kana, (int)strlen(kana), out, sizeof(out), reading, sizeof(reading), &w);
    CHECK(n == (int)strlen(out));
    if (word) {
        *word = w;
    }
    return n > 0 ? out : "";
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs("/sd/PDA/words");
    CHECK(!kanji_ready()); /* no dictionary: typing stays kana */
    IS("きょう", "");
    CHECK(option("きょう", "今日") < 0);

    put(DICT, FROM, 0);
    CHECK(kanji_ready());
    IS("きょうはてんきがいいです", "今日は|天気が|いいです|");
    IS("にほんご", "日本語|"); /* the longer word */
    IS("ともだちにあいます", "友達に|会います|");
    IS("キョウ", "今日|"); /* katakana read the same */
    IS("ぬ", "ぬ|");        /* no word: the kana */
    IS("きょうぬ", "今日|ぬ|");
    IS("abc", "");
    IS("きょう。", "");
    IS("", "");
    char lots[KANJI_BYTES + 4] = "";
    for (int i = 0; i < KANJI_READ; i++) {
        strcat(lots, "は");
    }
    CHECK(kanji_convert(lots, (int)strlen(lots), s_seg, KANJI_SEGS) >= 0);
    strcat(lots, "は");
    CHECK(kanji_convert(lots, (int)strlen(lots), s_seg, KANJI_SEGS) == 0); /* too long */

    CHECK(option("はし", "橋") == 0);
    CHECK(option("はし", "箸") == 1);
    CHECK(option("はし", "はし") > 1);
    CHECK(option("はし", "ハシ") > 1);
    CHECK(option("はしで", "箸で") == 1);

    bool word;
    CHECK(!strcmp(predict("きっさ", &word), "喫茶店")); /* a longer word */
    CHECK(!word);
    CHECK(!strcmp(predict("きっさてん", &word), "喫茶店")); /* as long, in kanji */
    CHECK(word);
    CHECK(!strcmp(predict("ともだ", NULL), "友達"));
    CHECK(!strcmp(predict("にほ", NULL), "日本")); /* likelier than the longer 日本語 */
    CHECK(!strcmp(predict("と", NULL), ""));         /* one kana: nothing */
    CHECK(!strcmp(predict("ありが", NULL), ""));     /* not in the dictionary */
    CHECK(!strcmp(predict("いい", NULL), "良い"));
    CHECK(!strcmp(predict("です", &word), ""));      /* only written as typed */
    CHECK(word);
    CHECK(!strcmp(predict("abc", NULL), ""));

    kanji_learn("はしで", 9, "箸で"); /* the word is learned, not the phrase */
    IS("はし", "箸|");
    IS("はしを", "箸を|");
    CHECK(option("はし", "橋") == 1);
    char mine[200];
    int n = fs_read_file("/sd/PDA/words/kanji.txt", mine, sizeof(mine) - 1);
    mine[n > 0 ? n : 0] = '\0';
    CHECK(!strcmp(mine, "はし\t箸\n"));
    kanji_learn("はし", 6, "橋"); /* changed their mind */
    IS("はし", "橋|");
    fs_write_file("/sd/PDA/words/kanji.txt", "かんじ\t漢字\nrubbish\n\t\n", 27); /* edited on a PC */
    IS("かんじ", "漢字|");

    /* Damaged files: no conversion, no crash. */
    static const long cuts[] = {1, 63, 70, 120, 200, 4096, 4200, 6000};
    for (unsigned i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
        put(DICT, FROM, cuts[i]);
        conv("きょうはてんきがいいです");
    }
    static char buf[64 * 1024];
    n = 0;
    FILE *f = fopen(FROM, "rb");
    if (f) {
        n = (int)fread(buf, 1, sizeof(buf), f);
        fclose(f);
    }
    unsigned rnd = 1;
    for (int t = 0; t < 400; t++) { /* bytes changed here and there */
        rnd = rnd * 1103515245u + 12345u;
        int at = (int)((rnd >> 8) % (unsigned)(t % 2 ? n : 200));
        char was = buf[at];
        buf[at] = (char)(rnd >> 20);
        fs_write_file(DICT, buf, n);
        conv("きょうはてんきがいいです");
        option("はしで", "x");
        predict("はし", NULL);
        buf[at] = was;
    }
    hal_fs_remove(DICT);
    CHECK(!kanji_ready());
    TEST_MAIN_END();
}
