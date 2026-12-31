/* test_jmorph.c — os/jmorph.c's words against MeCab's own (tests/data/ja/mecab_ref.txt: each
 * "#" line a sentence as Open JTalk's text2mecab gives it, then MeCab's words for it, made with
 * Open JTalk 1.11's MeCab and dictionary).
 *
 * Needs the 107 MB dictionary, which is not in the repository: PDA_JA_DIC names a
 * ja-JP_dic.bin made by tools/getvoices.py; without it the test says so and passes. */
#include <stdlib.h>
#include <string.h>

#include "fs_posix.h"
#include "hal.h"
#include "os/jmorph.h"
#include "test.h"

static void *s_mem;

/* Cuts one sentence; checks the words against want[0..nwant). */
static void check_sentence(jm_t *m, const char *text, char **want, int nwant)
{
    CHECK_EQ(jm_begin(m, text, (int)strlen(text)), JM_OK);
    int r;
    while ((r = jm_step(m)) == 1) {
    }
    CHECK_EQ(r, 0);
    int n = jm_words(m);
    int bad = n != nwant;
    for (int i = 0; !bad && i < n; i++) {
        bad = strcmp(jm_word(m, i), want[i]) != 0;
    }
    if (bad) {
        fprintf(stderr, "sentence: %s\n  MeCab (%d):\n", text, nwant);
        for (int i = 0; i < nwant; i++) {
            fprintf(stderr, "    %s\n", want[i]);
        }
        fprintf(stderr, "  jmorph (%d):\n", n);
        for (int i = 0; i < n; i++) {
            fprintf(stderr, "    %s\n", jm_word(m, i));
        }
    }
    CHECK(!bad);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const char *dic = getenv("PDA_JA_DIC");
    if (!dic || !*dic) {
        printf(
            "test_jmorph: PDA_JA_DIC not set (tools/getvoices.py DIR ja-JP makes it): skipped\n");
        return 0;
    }
    /* the dictionary's folder as the card */
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", dic);
    char *slash = strrchr(dir, '/');
    const char *name = slash ? slash + 1 : dic;
    if (slash) {
        *slash = '\0';
    } else {
        strcpy(dir, ".");
    }
    fs_posix_set_sd_dir(dir);
    hal_fs_init();
    char path[600];
    snprintf(path, sizeof(path), "/sd/%s", name);

    s_mem = malloc(jm_need());
    jm_t *m = NULL;
    CHECK_EQ(jm_open(&m, s_mem, path), JM_OK);
    if (!m) {
        TEST_MAIN_END();
    }

    FILE *f = fopen(PDA_TEST_ROOT "/tests/data/ja/mecab_ref.txt", "r");
    CHECK(f != NULL);
    static char lines[400][512];
    char *want[400];
    char sentence[512] = "";
    int nwant = 0, sentences = 0;
    char buf[512];
    while (f && fgets(buf, sizeof(buf), f)) {
        buf[strcspn(buf, "\n")] = '\0';
        if (buf[0] == '#') {
            if (sentence[0]) {
                check_sentence(m, sentence, want, nwant);
                sentences++;
            }
            snprintf(sentence, sizeof(sentence), "%s", buf + 1);
            nwant = 0;
        } else if (nwant < 400) {
            snprintf(lines[nwant], sizeof(lines[0]), "%s", buf);
            want[nwant] = lines[nwant];
            nwant++;
        }
    }
    if (sentence[0]) {
        check_sentence(m, sentence, want, nwant);
        sentences++;
    }
    if (f) {
        fclose(f);
    }
    uint32_t reads, hits;
    jm_stats(m, &reads, &hits);
    printf("test_jmorph: %d sentences, %u pages read, %u found in the cache\n", sentences,
           (unsigned)reads, (unsigned)hits);
    CHECK(sentences >= 20);

    /* too long, and an empty sentence */
    static char big[JM_TEXT_MAX + 2];
    memset(big, 'a', sizeof(big) - 1);
    CHECK_EQ(jm_begin(m, big, (int)strlen(big)), JM_TOO_LONG);
    CHECK_EQ(jm_begin(m, "", 0), JM_OK);
    CHECK_EQ(jm_step(m), 0);
    CHECK_EQ(jm_words(m), 0);
    jm_close(m);
    free(s_mem);
    TEST_MAIN_END();
}
