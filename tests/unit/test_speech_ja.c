/* test_speech_ja.c — Japanese read aloud (os/speech_ja.c) against Open JTalk's own program.
 *
 * Each sentence (one piece: no punctuation inside) is made into sound and compared with what
 * Open JTalk 1.11 makes from it with the same settings (open_jtalk -s 16000 -p 80 -a 0.42):
 * the same number of samples, and the same samples (tests/data/ja/sound_ref.txt: the count,
 * the sum of the samples' sizes and a hash of them). On the PC hts_engine computes in double
 * precision as Open JTalk does, so they match exactly.
 *
 * Needs the dictionary and the voice (tools/getvoices.py DIR ja-JP): PDA_JA_DIC names the
 * ja-JP_dic.bin, the voice is beside it. Without them the test says so and passes.
 * PDA_JA_WAV=folder also writes each sentence's sound there as a WAV file, to listen to. */
#include <stdint.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

#include "fs_posix.h"
#include "hal.h"
#include "os/speech.h"
#include "os/speech_ja.h"
#include "test.h"

size_t sja_used(void);
void sja_limit(size_t bytes);
int sja_runs(void);

#define MAX_SAMPLES (SJA_RATE * 60)

static int16_t s_snd[MAX_SAMPLES];
static int s_pieces;

static void on_piece(int at, int len)
{
    (void)at;
    (void)len;
    s_pieces++;
}

static void write_wav(const char *dir, int k, const int16_t *x, int n)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/ja%02d.wav", dir, k);
    FILE *f = fopen(path, "wb");
    if (!f) {
        return;
    }
    uint32_t bytes = (uint32_t)n * 2u, rate = SJA_RATE, brate = SJA_RATE * 2u;
    uint32_t riff = 36u + bytes, fmt = 16;
    uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f);
    fwrite(&riff, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f);
    fwrite(&ch, 2, 1, f);
    fwrite(&rate, 4, 1, f);
    fwrite(&brate, 4, 1, f);
    fwrite(&align, 2, 1, f);
    fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&bytes, 4, 1, f);
    fwrite(x, 2, (size_t)n, f);
    fclose(f);
}

/* Says text; returns its sample count (into s_snd). */
static double s_max_step_ms; /* the longest step since it was zeroed (host time) */
static double s_total_ms;

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* Says len bytes of text; returns its sample count (into s_snd). */
static int say_n(const char *text, int len)
{
    sja_say(text, len, on_piece);
    int n = 0, got = 0, r, steps = 0;
    for (;;) {
        double t0 = now_ms();
        r = sja_step(s_snd + n, MAX_SAMPLES - n < 128 ? MAX_SAMPLES - n : 128, &got);
        double dt = now_ms() - t0;
        s_total_ms += dt;
        if (dt > s_max_step_ms) {
            s_max_step_ms = dt;
        }
        if (r != 1 || ++steps >= 2000000) {
            break;
        }
        n += got;
        if (n >= MAX_SAMPLES) { /* longer than the buffer (letters read one by one): enough */
            sja_reset();
            return n;
        }
    }
    n += got;
    CHECK_EQ(r, 0);
    return n;
}

static int say(const char *text)
{
    return say_n(text, (int)strlen(text));
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const char *dic = getenv("PDA_JA_DIC");
    if (!dic || !*dic) {
        printf("test_speech_ja: PDA_JA_DIC not set (tools/getvoices.py DIR ja-JP makes it): "
               "skipped\n");
        return 0;
    }
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", dic);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
    } else {
        strcpy(dir, ".");
    }
    fs_posix_set_sd_dir(dir);
    hal_fs_init();
    /* three regions apart, as on the 8 MB board (the app's memory, the Lua arena's, the index
     * cache's): the first with the base and 1 MB, then 1 MB, then the rest */
    size_t need = sja_need(), first = sja_base() + 1024 * 1024, second = 1024 * 1024;
    uint8_t *mem[3] = {malloc(first), malloc(second), malloc(need - first - second)};
    sja_mem_t reg[3] = {{mem[0], first}, {mem[1], second}, {mem[2], need - first - second}};
    CHECK_EQ(sja_open(reg, 3, "/sd/" SJA_DIC, "/sd/" SJA_VOICE), SPEECH_OK);
    printf("test_speech_ja: open: peak %lu KB, in use %lu KB\n", (unsigned long)(sja_peak() / 1024),
           (unsigned long)(sja_used() / 1024));

    FILE *f = fopen(PDA_TEST_ROOT "/tests/data/ja/sound_ref.txt", "r");
    CHECK(f != NULL);
    const char *wav = getenv("PDA_JA_WAV");
    char line[1024];
    int k = 0, n, one_run = 0;
    while (f && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = '\0';
        if (!line[0] || line[0] == '#') {
            continue;
        }
        /* count sum hash text */
        long want_n = 0;
        unsigned long long want_sum = 0, want_hash = 0;
        int off = 0;
        if (sscanf(line, "%ld %llu %llx %n", &want_n, &want_sum, &want_hash, &off) != 3) {
            continue;
        }
        const char *text = line + off;
        s_pieces = 0;
        n = say(text);
        unsigned long long sum = 0, hash = 1469598103934665603ULL;
        for (int i = 0; i < n; i++) {
            sum += (unsigned long long)(s_snd[i] < 0 ? -s_snd[i] : s_snd[i]);
            hash = (hash ^ (uint16_t)s_snd[i]) * 1099511628211ULL;
        }
        printf("%d %llu %llx %s  [%d runs, peak %lu KB, in use %lu KB]\n", n, sum, hash, text,
               sja_runs() + 1, (unsigned long)(sja_peak() / 1024),
               (unsigned long)(sja_used() / 1024));
        fflush(stdout);
        if (sja_runs() > 0) {
            /* said in runs (a long sentence), perhaps with a breath: about the same length */
            CHECK(n > want_n * 90 / 100 && n < want_n * 115 / 100);
        } else {
#ifdef PDA_HTS_FLOAT
            /* float: the same length, the same loudness within 0.1 % */
            CHECK_EQ(n, want_n);
            CHECK((double)sum > (double)want_sum * 0.999 && (double)sum < (double)want_sum * 1.001);
#else
            CHECK_EQ(n, want_n);
            CHECK(sum == want_sum);
            CHECK(hash == want_hash);
#endif
            one_run++;
        }
        CHECK_EQ(s_pieces, 1);
        if (wav) {
            write_wav(wav, k, s_snd, n);
        }
        k++;
    }
    if (f) {
        fclose(f);
    }
    CHECK(k >= 3);
    CHECK(one_run >= 3);
    printf("test_speech_ja: %d sentences; memory used at most %lu KB\n", k,
           (unsigned long)(sja_peak() / 1024));

    /* a long piece without punctuation (about 9 s): said in runs of at most 3 s each, the
     * memory bounded by a run, not the piece */
    size_t before = sja_peak();
    s_pieces = 0;
    n = say(
        "本日は晴天なり東京の街は朝から多くの人で賑わっており駅前の広場では季節の花が咲き誇っていて"
        "通り過ぎる人々の目を楽しませていますが午後からは天気が崩れるかもしれません");
    printf("test_speech_ja: a long piece: %d samples in %d runs, peak %lu KB\n", n, sja_runs() + 1,
           (unsigned long)(sja_peak() / 1024));
    CHECK(n > SJA_RATE * 6);
    CHECK(sja_runs() >= 2);
    CHECK_EQ(s_pieces, 1);
    CHECK(sja_peak() <= before + 256 * 1024);

    /* the longest step, against the sound made: the screen waits for a step */
    s_max_step_ms = s_total_ms = 0;
    n = say("本日は晴天なり、東京の街は朝から多くの人で賑わっております。");
    printf("test_speech_ja: %d ms of sound made in %.1f ms here; the longest step %.2f ms\n",
           n / (SJA_RATE / 1000), s_total_ms, s_max_step_ms);

    /* text from anywhere: odd characters, broken UTF-8, long runs, random bytes; said or
     * skipped, never a crash (run under AddressSanitizer too) */
    static const char *const k_odd[] = {
        "今日は😀です。🇯🇵",
        "\xff\xfe\x80" "abc\xc3",
        "日本\xe8",
        "\xe3\x81",
        "。。。、、！？",
        "\t\r\x01\x7f",
        "안녕하세요 Привет Γειά σου مرحبا",
        "１２３４５６７８９０１２３４５６７８９０円、3.14159、-42、1,000,000",
        "ｱｲｳｴｵ ｶﾞｷﾞ ﾊﾟﾋﾟ",
        "https://example.com/a?b=c&d=e#f mail@example.jp",
        "〒100-0001 東京都千代田区千代田1-1",
        "ヴァヴィヴェヴォ ㇰㇱㇲ ゐゑ 々〆〇",
    };
    for (size_t i = 0; i < sizeof(k_odd) / sizeof(k_odd[0]); i++) {
        say(k_odd[i]);
    }
    static char big[700];
    memset(big, 'a', sizeof(big) - 1); /* longer than a part: cut */
    say(big);
    for (size_t i = 0; i + 3 <= sizeof(big) - 1; i += 3) {
        memcpy(big + i, "あ", 3); /* 233 kana, no punctuation */
    }
    big[699] = '\0';
    say(big);
    uint32_t seed = 12345;
    for (int round = 0; round < 40; round++) {
        int len = 1 + (int)(seed % 600);
        for (int i = 0; i < len; i++) {
            seed = seed * 1103515245u + 12345u;
            uint8_t c = (uint8_t)(seed >> 16);
            /* mostly Japanese-looking lead bytes, some ASCII and junk */
            big[i] = (char)(round % 2 ? c : i % 3 ? 0x80 | (c & 0x3F) : 0xE0 | (c & 0x0F));
        }
        say_n(big, len);
    }
    printf("test_speech_ja: odd text said or skipped without trouble\n");

    /* a part of several pieces: each piece told */
    s_pieces = 0;
    n = say("今日は、良い天気ですね。散歩に行きましょう！");
    CHECK(n > SJA_RATE);
    CHECK_EQ(s_pieces, 3);
    /* stopped halfway: nothing more comes */
    sja_say("吾輩は猫である", 21, on_piece);
    int got;
    for (int i = 0; i < 40; i++) {
        sja_step(s_snd, 128, &got);
    }
    sja_reset();
    CHECK_EQ(sja_step(s_snd, 128, &got), 0);
    CHECK_EQ(got, 0);
    sja_close();
    /* too little memory: refused, not a crash */
    sja_mem_t small = {mem[0], sja_base() - 8};
    CHECK_EQ(sja_open(&small, 1, "/sd/" SJA_DIC, "/sd/" SJA_VOICE), SPEECH_NO_MEMORY);
    sja_mem_t half = {mem[0], first};
    CHECK_EQ(sja_open(&half, 1, "/sd/" SJA_DIC, "/sd/" SJA_VOICE), SPEECH_NO_MEMORY);
    /* out of memory inside the libraries: while the voice loads, then while a piece is made */
    sja_limit(1024 * 1024);
    CHECK_EQ(sja_open(reg, 3, "/sd/" SJA_DIC, "/sd/" SJA_VOICE), SPEECH_NO_MEMORY);
    sja_limit(1600 * 1024);
    CHECK_EQ(sja_open(reg, 3, "/sd/" SJA_DIC, "/sd/" SJA_VOICE), SPEECH_OK);
    sja_say("吾輩は猫である。名前はまだ無い。", 45, on_piece);
    int r = 1;
    for (int i = 0; i < 100000 && r == 1; i++) {
        r = sja_step(s_snd, 128, &got);
    }
    CHECK_EQ(r, -1);
    CHECK_EQ(sja_step(s_snd, 128, &got), -1);
    sja_close();
    sja_limit(0);
    /* and after that, all is well again */
    CHECK_EQ(sja_open(reg, 3, "/sd/" SJA_DIC, "/sd/" SJA_VOICE), SPEECH_OK);
    CHECK(say("名前はまだ無い。") > SJA_RATE / 2);
    sja_close();
    for (int i = 0; i < 3; i++) {
        free(mem[i]);
    }
    TEST_MAIN_END();
}
