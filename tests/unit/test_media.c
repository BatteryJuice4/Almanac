/* test_media.c — the music player's decoders (os/media_dec.h) on the files of
 * tools/mkmediavec.sh (440 Hz left, 660 Hz right, two seconds): kinds, tags and lengths;
 * the whole file decoded at its rate with the right tones in the right channels; seeking;
 * damaged and cut files refused or ended without crashing. The podcast and audiobook places
 * of os/media.h, and the speed (os/stretch.h): length follows it, the pitch does not. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/media.h"
#include "os/media_dec.h"
#include "os/stretch.h"
#include <math.h>
#include "test.h"
#include "test_data.h"

static char g_file[64 * 1024];
static int g_file_n;
static uint64_t g_mem[(256 * 1024) / 8];

static void put(const char *name)
{
    char host[512], path[HAL_FS_PATH_MAX];
    snprintf(host, sizeof(host), "%s/tests/data/media/%s", PDA_TEST_ROOT, name);
    FILE *f = fopen(host, "rb");
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    g_file_n = (int)fread(g_file, 1, sizeof(g_file), f);
    fclose(f);
    snprintf(path, sizeof(path), "/sd/%s", name);
    CHECK_EQ(fs_write_file(path, g_file, g_file_n), 0);
}

/* Sign changes of one channel over n frames: about 2 x frequency x seconds. */
static int crossings(const int16_t *lr, int n, int ch, int16_t *last)
{
    int c = 0;
    for (int i = 0; i < n; i++) {
        int16_t v = lr[2 * i + ch];
        if ((v >= 0) != (*last >= 0)) {
            c++;
        }
        *last = v;
    }
    return c;
}

/* Decodes all of it: frames, and each channel's crossings. */
static long decode_all(media_dec_t *d, int *cl, int *cr, int *peak)
{
    static int16_t lr[2 * 1000];
    long total = 0;
    int16_t ll = 0, lrr = 0;
    *cl = *cr = *peak = 0;
    for (;;) {
        int n = media_dec_read(d, lr, 1000);
        if (n <= 0) {
            break;
        }
        *cl += crossings(lr, n, 0, &ll);
        *cr += crossings(lr, n, 1, &lrr);
        for (int i = 0; i < 2 * n; i++) {
            int v = abs(lr[i]);
            *peak = v > *peak ? v : *peak;
        }
        total += n;
    }
    return total;
}

static void check_file(const char *name, int format, bool stereo_tones, long rate, int len_ms, int slack_ms)
{
    char path[64];
    snprintf(path, sizeof(path), "/sd/%s", name);
    put(name);
    CHECK_EQ(media_format(path), format);
    media_tags_t t;
    CHECK_EQ(media_tags(path, &t), 0);
    CHECK_EQ(t.format, format);
    CHECK(abs(t.length_ms - len_ms) <= slack_ms);
    if (format != MEDIA_FMT_WAV) {
        CHECK(!strcmp(t.title, "Two Tones"));
        CHECK(!strcmp(t.artist, "Almanac Tests"));
        CHECK(!strcmp(t.album, "Vectors"));
        CHECK_EQ(t.track, 3);
    } else {
        CHECK(!strcmp(t.title, "tones")); /* the file's name */
    }
    CHECK(media_dec_size() <= sizeof(g_mem));
    media_dec_t *d = media_dec_open(g_mem, sizeof(g_mem), path);
    CHECK(d != NULL);
    if (!d) {
        return;
    }
    CHECK_EQ((long)media_dec_rate(d), rate);
    CHECK(abs((int)media_dec_len_ms(d) - len_ms) <= slack_ms);
    int cl, cr, peak;
    long frames = decode_all(d, &cl, &cr, &peak);
    long want = rate * len_ms / 1000;
    CHECK(labs(frames - want) <= rate * slack_ms / 1000);
    CHECK(peak > 3000); /* not silence */
    double secs = (double)frames / (double)rate;
    CHECK(abs(cl - (int)(2 * 440 * secs)) <= 80); /* low bit rates add a few near zero */
    if (stereo_tones) {
        CHECK(abs(cr - (int)(2 * 660 * secs)) <= 80);
    }
    CHECK(abs((int)media_dec_pos_ms(d) - len_ms) <= slack_ms);
    CHECK_EQ(media_dec_read(d, (int16_t *)g_file, 10), 0); /* the end stays the end */

    /* seeking: to 1 s, then half a second there sounds like the tones too */
    CHECK(media_dec_seek(d, 1000));
    CHECK(abs((int)media_dec_pos_ms(d) - 1000) <= 60);
    static int16_t lr[2 * 2000];
    int got = 0;
    while (got < (int)(rate / 4)) {
        int n = media_dec_read(d, lr + 2 * got, (int)(rate / 4) - got > 2000 - got ? 2000 - got : (int)(rate / 4) - got);
        if (n <= 0) {
            break;
        }
        got += n;
        if (got >= 2000) {
            break;
        }
    }
    CHECK(got > 0);
    int16_t last = lr[0];
    int c = crossings(lr, got, 0, &last);
    CHECK(abs(c - (int)(2.0 * 440.0 * got / rate)) <= 6);
    CHECK(abs((int)media_dec_pos_ms(d) - (1000 + (int)(got * 1000L / rate))) <= 60);
    CHECK(media_dec_seek(d, 0));
    CHECK(media_dec_pos_ms(d) <= 30);
    media_dec_close(d);
}

static void test_files(void)
{
    check_file("cbr.mp3", MEDIA_FMT_MP3, true, 44100, 2000, 80);
    check_file("vbr.mp3", MEDIA_FMT_MP3, true, 44100, 2000, 80);
    check_file("tones.opus", MEDIA_FMT_OPUS, true, 48000, 2000, 30);
}

static void test_wav(void)
{
    char path[] = "/sd/tones.wav";
    put("tones.wav");
    CHECK_EQ(media_format(path), MEDIA_FMT_WAV);
    media_tags_t t;
    CHECK_EQ(media_tags(path, &t), 0);
    CHECK_EQ(t.length_ms, 500);
    CHECK(!strcmp(t.title, "tones"));
    media_dec_t *d = media_dec_open(g_mem, sizeof(g_mem), path);
    CHECK(d != NULL);
    if (!d) {
        return;
    }
    int cl, cr, peak;
    CHECK_EQ(decode_all(d, &cl, &cr, &peak), 4000);
    CHECK(abs(cl - 440) <= 4 && abs(cr - 440) <= 4);
    media_dec_close(d);
}

/* Cut at many lengths and with bytes changed: never a crash, and always an end. */
static void test_hostile(void)
{
    static const char *names[] = {"cbr.mp3", "tones.opus", "vbr.mp3"};
    static char orig[64 * 1024];
    for (int k = 0; k < 3; k++) {
        put(names[k]);
        int n = g_file_n;
        memcpy(orig, g_file, (size_t)n);
        for (int cut = 0; cut < n; cut += n / 23 + 1) {
            CHECK_EQ(fs_write_file("/sd/cut.bin", orig, cut), 0);
            media_tags_t t;
            media_tags("/sd/cut.bin", &t);
            media_dec_t *d = media_dec_open(g_mem, sizeof(g_mem), "/sd/cut.bin");
            if (d) {
                int cl, cr, peak;
                long f = decode_all(d, &cl, &cr, &peak);
                CHECK(f <= 48000L * 3);
                media_dec_seek(d, 1500);
                decode_all(d, &cl, &cr, &peak);
                media_dec_close(d);
            }
        }
        uint32_t x = 12345;
        for (int round = 0; round < 20; round++) {
            memcpy(g_file, orig, (size_t)n);
            for (int j = 0; j < 40; j++) {
                x = x * 1103515245u + 12345u;
                g_file[200 + (x >> 8) % (uint32_t)(n - 200)] = (char)(x >> 3);
            }
            CHECK_EQ(fs_write_file("/sd/bad.bin", g_file, n), 0);
            media_tags_t t;
            media_tags("/sd/bad.bin", &t);
            media_dec_t *d = media_dec_open(g_mem, sizeof(g_mem), "/sd/bad.bin");
            if (d) {
                int cl, cr, peak;
                CHECK(decode_all(d, &cl, &cr, &peak) <= 48000L * 3);
                media_dec_close(d);
            }
        }
    }
    CHECK(media_dec_open(g_mem, sizeof(g_mem), "/sd/none.mp3") == NULL);
    CHECK(media_dec_open(g_mem, 100, "/sd/cbr.mp3") == NULL); /* too little memory */
}

static void test_places(void)
{
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir(MEDIA_PODCAST_DIR);
    CHECK_EQ(media_saved_ms(MEDIA_PODCAST_DIR "/Show/one.mp3"), -1);
    CHECK_EQ(media_saved_ms(MEDIA_MUSIC_DIR "/song.mp3"), -1); /* only podcasts */
    const char *pos = "1500\tShow/one.mp3\n-2\tShow/two.mp3\n";
    CHECK_EQ(fs_write_file(MEDIA_POS_FILE, pos, (int)strlen(pos)), 0);
    CHECK_EQ(media_saved_ms(MEDIA_PODCAST_DIR "/Show/one.mp3"), 1500);
    CHECK_EQ(media_saved_ms(MEDIA_PODCAST_DIR "/Show/two.mp3"), MEDIA_FINISHED);
    CHECK_EQ(media_saved_ms(MEDIA_PODCAST_DIR "/Show/three.mp3"), -1);
    hal_fs_mkdir(MEDIA_BOOK_DIR); /* audiobooks: their own places file */
    const char *bpos = "61000\tA Book/02 Two.mp3\n";
    CHECK_EQ(fs_write_file(MEDIA_BOOK_POS_FILE, bpos, (int)strlen(bpos)), 0);
    CHECK_EQ(media_saved_ms(MEDIA_BOOK_DIR "/A Book/02 Two.mp3"), 61000);
    CHECK_EQ(media_saved_ms(MEDIA_BOOK_DIR "/A Book/01 One.mp3"), -1);
    CHECK_EQ(media_saved_ms(MEDIA_PODCAST_DIR "/A Book/02 Two.mp3"), -1);
    CHECK_EQ(media_saved_ms("/sd/PDA/audiobooksX/a.mp3"), -1);
}

/* A tone (440 Hz left, 660 Hz right at 16 kHz) of g_src_len frames, for stretch_frame. */
static long g_src_at, g_src_len;
static bool tone(int16_t f[2])
{
    if (g_src_at >= g_src_len) {
        return false;
    }
    double t = (double)g_src_at++ / 16000.0;
    f[0] = (int16_t)(12000.0 * sin(6.283185307 * 440.0 * t));
    f[1] = (int16_t)(12000.0 * sin(6.283185307 * 660.0 * t));
    return true;
}

static stretch_t g_st;

static void test_speed(void)
{
    static const int speeds[] = {50, 75, 100, 150, 200};
    for (size_t k = 0; k < sizeof(speeds) / sizeof(speeds[0]); k++) {
        g_src_at = 0;
        g_src_len = 3 * 16000;
        stretch_reset(&g_st, 16000, speeds[k]);
        long n = 0, cross[2] = {0, 0};
        int16_t f[2], last[2] = {0, 0};
        int peak = 0, jump = 0;
        while (stretch_frame(&g_st, f, tone) && n < 10 * 16000) {
            if (n > 1000 && n < 16000 + 1000) { /* one second of steady output */
                for (int c = 0; c < 2; c++) {
                    cross[c] += (last[c] < 0) != (f[c] < 0);
                    peak = abs(f[c]) > peak ? abs(f[c]) : peak;
                    int j = abs(f[c] - last[c]);
                    jump = j > jump ? j : jump;
                }
            }
            last[0] = f[0];
            last[1] = f[1];
            n++;
        }
        long want = 3L * 16000 * 100 / speeds[k];
        CHECK(n > want - 1200 && n < want + 1200); /* the length follows the speed */
        CHECK(cross[0] > 860 && cross[0] < 900);   /* 440 Hz still: two crossings a cycle */
        CHECK(cross[1] > 1290 && cross[1] < 1350); /* 660 Hz */
        CHECK(peak > 9000 && peak < 16000);        /* about as loud, no overflow */
        CHECK(jump < 4500); /* no clicks where frames join (660 Hz steps up to ~3100) */
    }
    stretch_reset(&g_st, 99999, 999); /* out of range: held to the limits */
    CHECK_EQ(g_st.speed, STRETCH_MAX);
    g_src_at = g_src_len = 0;
    int16_t f[2];
    CHECK(!stretch_frame(&g_st, f, tone)); /* nothing in, nothing out */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    media_init(); /* its memory: the places' buffers and the tags' scratch */
    test_files();
    test_wav();
    test_hostile();
    test_places();
    test_speed();
    TEST_MAIN_END();
}
