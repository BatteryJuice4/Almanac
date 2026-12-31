/* fuzz_ja.c — libFuzzer harness for Japanese read aloud: os/jmorph.c (our MeCab reader) and
 * os/speech_ja.c (Open JTalk and hts_engine). Any text an app reads aloud reaches it, and its two
 * files come from the card, so all of it must survive any bytes without a crash, a read or write
 * outside its buffers, undefined behaviour, or running for ever. Built only with -DPDA_FUZZ=ON and
 * clang (tools/fuzz.sh ja).
 *
 * The first byte picks what the rest is:
 *   0  a damaged dictionary file (jm_open on it; words looked up if it opens)
 *   1  text cut into words by the real dictionary (jm_begin / jm_step)
 *   2  text said by the whole voice (sja_say / sja_step), to its last sample
 *   3  a damaged voice file (sja_open with the real dictionary; a sentence said if it opens)
 * 1-3 need PDA_JA_DIC, the 107 MB dictionary made by tools/getvoices.py DIR ja-JP, with
 * ja-JP_m001.htsvoice beside it; without it they do nothing. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fs_posix.h"
#include "hal.h"
#include "os/jmorph.h"
#include "os/speech.h"
#include "os/speech_ja.h"

enum { M_DIC, M_WORDS, M_SAY, M_VOICE, M_COUNT };

static bool s_have;      /* the real dictionary and voice are there */
static void *s_jm_mem;   /* jm_open's memory: the real dictionary's */
static void *s_bad_mem;  /* ... and a damaged one's */
static jm_t *s_jm;       /* the real dictionary, open */
static sja_mem_t s_reg;  /* the voice's memory, in one region */
static bool s_voice;     /* the real voice is open */

/* bytes into the work folder's file `name` (the card's /sd/name) */
static void put_file(const char *dir, const char *name, const uint8_t *d, size_t n)
{
    char path[700];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(d, 1, n, f);
        fclose(f);
    }
}

static char s_dir[600];

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    (void)argc;
    (void)argv;
    /* a work folder as the card: links to the real files, and the damaged ones written there */
    const char *tmp = getenv("TMPDIR");
    snprintf(s_dir, sizeof(s_dir), "%s/fuzz_ja.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(s_dir)) {
        perror("fuzz_ja: mkdtemp");
        exit(1);
    }
    fs_posix_set_sd_dir(s_dir);
    hal_fs_init();
    s_jm_mem = malloc(jm_need());
    s_bad_mem = malloc(jm_need());
    s_reg.size = sja_need();
    s_reg.at = malloc(s_reg.size);
    const char *dic = getenv("PDA_JA_DIC");
    if (dic && *dic) {
        char voice[700], link[700];
        snprintf(voice, sizeof(voice), "%s", dic);
        char *slash = strrchr(voice, '/');
        snprintf(slash ? slash + 1 : voice, sizeof(voice) - (size_t)(slash ? slash + 1 - voice : 0), "%s",
                 SJA_VOICE);
        snprintf(link, sizeof(link), "%s/%s", s_dir, SJA_DIC);
        if (symlink(dic, link) == 0) {
            snprintf(link, sizeof(link), "%s/%s", s_dir, SJA_VOICE);
            s_have = symlink(voice, link) == 0 && access(voice, R_OK) == 0;
        }
    }
    if (s_have) {
        s_have = jm_open(&s_jm, s_jm_mem, "/sd/" SJA_DIC) == JM_OK;
    }
    fprintf(stderr, "fuzz_ja: work folder %s; %s\n", s_dir,
            s_have ? "the real dictionary and voice: all four kinds" : "PDA_JA_DIC not set: damaged dictionaries only");
    return 0;
}

static void open_voice(bool on)
{
    if (on && !s_voice) {
        s_voice = sja_open(&s_reg, 1, "/sd/" SJA_DIC, "/sd/" SJA_VOICE) == SPEECH_OK;
    } else if (!on && s_voice) {
        sja_close();
        s_voice = false;
    }
}

/* Says it (a bounded number of steps: one that never ends is a bug too), up to 2 seconds of sound:
 * past that the vocoder's work only slows the search (under the sanitizers it runs at about 2.5
 * times real time, and a run is stopped at 10 s), and the text's own paths are mode 1's. */
#define SAY_SAMPLES (2 * 48000)
static void say_all(const char *t, int n)
{
    int16_t buf[256];
    int got = 0;
    long total = 0;
    sja_say(t, n, NULL);
    for (int i = 0; i < 2000000 && total < SAY_SAMPLES && sja_step(buf, 256, &got) == 1; i++) {
        total += got;
    }
    sja_reset(); /* as Stop does, mid-part */
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1) {
        return 0;
    }
    int mode = data[0] % M_COUNT;
    const uint8_t *d = data + 1;
    size_t n = size - 1;
    if (mode == M_DIC) {
        put_file(s_dir, "bad_dic.bin", d, n);
        jm_t *m = NULL;
        if (jm_open(&m, s_bad_mem, "/sd/bad_dic.bin") == JM_OK) {
            static const char *const k_text[] = {"今日は良い天気ですね。", "ＡＢＣ１２３", "アイウ"};
            for (int i = 0; i < 3; i++) {
                if (jm_begin(m, k_text[i], (int)strlen(k_text[i])) == JM_OK) {
                    for (int k = 0; k < 100000 && jm_step(m) == 1; k++) {
                    }
                }
            }
            jm_close(m);
        }
        return 0;
    }
    if (!s_have) {
        return 0;
    }
    if (mode == M_WORDS) {
        int len = n > JM_TEXT_MAX ? JM_TEXT_MAX : (int)n;
        if (jm_begin(s_jm, (const char *)d, len) == JM_OK) {
            for (int k = 0; k < 1000000 && jm_step(s_jm) == 1; k++) {
            }
            for (int i = 0; i < jm_words(s_jm); i++) {
                (void)strlen(jm_word(s_jm, i));
            }
        }
    } else if (mode == M_SAY) {
        open_voice(true);
        if (s_voice) {
            say_all((const char *)d, n > SPEECH_PART ? SPEECH_PART : (int)n);
        }
    } else {
        open_voice(false); /* (one voice at a time) */
        put_file(s_dir, "bad_voice.htsvoice", d, n);
        if (sja_open(&s_reg, 1, "/sd/" SJA_DIC, "/sd/bad_voice.htsvoice") == SPEECH_OK) {
            say_all("今日は良い天気ですね。", (int)strlen("今日は良い天気ですね。"));
            sja_close();
        }
    }
    return 0;
}
