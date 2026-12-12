/* test_audio.c — voice memos (docs/audio.md): IMA ADPCM (os/adpcm.c), WAV files
 * (os/wav.c: our own, PCM and other block sizes, a header left behind by a power cut), the
 * audio link's payloads (os/aud_proto.c), memo links (apps/voice/voice_link.c), and the
 * PDA's service (os/audio.c) talking to the module's own code (modules/audio/src/audmod.c):
 * recording, lost blocks, playing with flow control, pausing and going on, our files and
 * others, the camera module's microphone without a speaker. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "apps/voice/voice_link.h"
#include "audmod.h"
#include "hal.h"
#include "os/adpcm.h"
#include "os/aud_proto.h"
#include "os/audio.h"
#include "os/exp.h"
#include "os/fs.h"
#include "os/wav.h"
#include "os/part.h"
#include "test.h"
#include "test_data.h"

int fake_exp_uart_feed(const uint8_t *data, int len);
int fake_exp_uart_sent(uint8_t *buf, int cap);

#define PI 3.14159265358979323846

static int16_t tone(uint32_t i, double amp)
{
    return (int16_t)lrint(amp * sin(2 * PI * 440.0 * i / 16000.0));
}

/* ---- ADPCM --------------------------------------------------------------------------- */

static void test_adpcm(void)
{
    int16_t in[ADPCM_SAMPLES * 4], out[ADPCM_SAMPLES];
    for (int i = 0; i < ADPCM_SAMPLES * 4; i++) {
        in[i] = tone((uint32_t)i, 12000);
    }
    adpcm_enc_t e = {0};
    uint8_t block[ADPCM_BLOCK];
    double sig = 0, err = 0;
    for (int b = 0; b < 4; b++) {
        adpcm_encode(&e, in + b * ADPCM_SAMPLES, block);
        CHECK_EQ(block[0] | block[1] << 8, (uint16_t)in[b * ADPCM_SAMPLES]); /* first sample kept */
        CHECK_EQ(adpcm_decode(block, ADPCM_BLOCK, out), ADPCM_SAMPLES);
        if (b == 0) {
            continue; /* the step size settles in the first block */
        }
        for (int i = 0; i < ADPCM_SAMPLES; i++) {
            double d = out[i] - in[b * ADPCM_SAMPLES + i];
            sig += (double)in[b * ADPCM_SAMPLES + i] * in[b * ADPCM_SAMPLES + i];
            err += d * d;
        }
    }
    double snr = 10 * log10(sig / err);
    printf("  ADPCM SNR on a 440 Hz tone: %.1f dB\n", snr);
    CHECK(snr > 25);
    /* Silence: an all-zero block decodes to zeros (the PDA fills lost blocks with it). */
    memset(block, 0, sizeof(block));
    CHECK_EQ(adpcm_decode(block, ADPCM_BLOCK, out), ADPCM_SAMPLES);
    int nonzero = 0;
    for (int i = 0; i < ADPCM_SAMPLES; i++) {
        nonzero += out[i] != 0;
    }
    CHECK_EQ(nonzero, 0);
    /* Short and broken blocks. */
    CHECK_EQ(adpcm_samples(4), 1);
    CHECK_EQ(adpcm_samples(10), 13);
    CHECK_EQ(adpcm_samples(3), 0);
    CHECK_EQ(adpcm_decode(block, 3, out), -1);
    block[2] = 89;
    CHECK_EQ(adpcm_decode(block, ADPCM_BLOCK, out), -1);
    /* Peaks */
    int16_t loud[2] = {0, -32768}, soft[2] = {100, -50};
    CHECK_EQ(adpcm_peak(loud, 2), 100);
    CHECK_EQ(adpcm_peak(soft, 2), 0);
}

/* ---- WAV files ----------------------------------------------------------------------- */

static uint32_t file_size(const char *p)
{
    hal_fs_entry_t st;
    return hal_fs_stat(p, &st) >= 0 ? st.size : 0;
}

static void test_wav(void)
{
    const char *p = "/sd/rec.wav";
    CHECK_EQ(wav_create(p, 16000), 0);
    CHECK_EQ(file_size(p), WAV_HDR);
    wav_info_t w;
    CHECK(wav_info(p, &w));
    CHECK_EQ(w.format, WAV_FMT_IMA);
    CHECK_EQ(w.samples, 0u);
    uint8_t blocks[3 * ADPCM_BLOCK];
    int16_t pcm[ADPCM_SAMPLES];
    adpcm_enc_t e = {0};
    for (int b = 0; b < 3; b++) {
        for (int i = 0; i < ADPCM_SAMPLES; i++) {
            pcm[i] = tone((uint32_t)(b * ADPCM_SAMPLES + i), 8000);
        }
        adpcm_encode(&e, pcm, blocks + b * ADPCM_BLOCK);
    }
    CHECK_EQ(wav_append(p, blocks, 2 * ADPCM_BLOCK), 0);
    CHECK_EQ(wav_append(p, blocks + 2 * ADPCM_BLOCK, ADPCM_BLOCK), 0);
    CHECK(wav_info(p, &w));
    CHECK_EQ(w.rate, 16000u);
    CHECK_EQ(w.align, ADPCM_BLOCK);
    CHECK_EQ(w.bits, 4);
    CHECK_EQ(w.data_off, (uint32_t)WAV_HDR);
    CHECK_EQ(w.data_len, 3u * ADPCM_BLOCK);
    CHECK_EQ(w.samples, 3u * ADPCM_SAMPLES);
    CHECK_EQ(wav_ms(&w), 3u * ADPCM_SAMPLES * 1000 / 16000);

    /* A power cut after an append but before the header was patched: the header still
     * says two blocks. The player reads the header's sizes; repair sets them from the
     * file's length. */
    uint8_t hdr[WAV_HDR];
    wav_header(hdr, 16000, 2 * ADPCM_BLOCK);
    int fd = hal_fs_open(p, HAL_FS_WRITE | HAL_FS_UPDATE);
    CHECK(fd >= 0);
    CHECK_EQ(hal_fs_write(fd, hdr, WAV_HDR), WAV_HDR);
    hal_fs_close(fd);
    CHECK_EQ(file_size(p), WAV_HDR + 3u * ADPCM_BLOCK); /* UPDATE keeps the rest */
    CHECK(wav_info(p, &w));
    CHECK_EQ(w.samples, 2u * ADPCM_SAMPLES);
    CHECK_EQ(wav_repair(p), 0);
    CHECK(wav_info(p, &w));
    CHECK_EQ(w.samples, 3u * ADPCM_SAMPLES);
    /* A header claiming more than the file holds: what is there plays. */
    wav_header(hdr, 16000, 10 * ADPCM_BLOCK);
    fd = hal_fs_open(p, HAL_FS_WRITE | HAL_FS_UPDATE);
    hal_fs_write(fd, hdr, WAV_HDR);
    hal_fs_close(fd);
    CHECK(wav_info(p, &w));
    CHECK_EQ(w.data_len, 3u * ADPCM_BLOCK);
    CHECK_EQ(w.samples, 3u * ADPCM_SAMPLES);
    /* UPDATE never creates a file. */
    CHECK(hal_fs_open("/sd/none.wav", HAL_FS_WRITE | HAL_FS_UPDATE) < 0);

    /* Files that are not ours: stereo, 8-bit, not a WAV. */
    static const uint8_t junk[64] = "RIFF....WAVEfmt ";
    fs_write_file("/sd/junk.wav", (const char *)junk, sizeof(junk));
    CHECK(!wav_info("/sd/junk.wav", &w));
    fs_write_file("/sd/text.wav", "hello", 5);
    CHECK(!wav_info("/sd/text.wav", &w));
}

/* A 16-bit PCM WAV with a LIST chunk before "data" (as many programs write). */
static void write_pcm(const char *path, uint32_t rate, int n)
{
    static uint8_t f[44 + 26 + 2 * 20000];
    uint32_t data = (uint32_t)n * 2;
    memcpy(f, "RIFF", 4);
    uint32_t riff = 4 + 24 + 26 + 8 + data;
    memcpy(f + 4, &riff, 4);
    memcpy(f + 8, "WAVEfmt ", 8);
    uint32_t v = 16;
    memcpy(f + 16, &v, 4);
    uint16_t fmt[8] = {1, 1, 0, 0, 0, 0, 2, 16};
    memcpy(fmt + 2, &rate, 4);
    uint32_t bps = rate * 2;
    memcpy(fmt + 4, &bps, 4);
    memcpy(f + 20, fmt, 16);
    memcpy(f + 36, "LIST", 4);
    v = 17; /* odd: padded to 18 */
    memcpy(f + 40, &v, 4);
    memset(f + 44, 'x', 18);
    memcpy(f + 62, "data", 4);
    memcpy(f + 66, &data, 4);
    for (int i = 0; i < n; i++) {
        int16_t s = tone((uint32_t)i, 6000);
        memcpy(f + 70 + 2 * i, &s, 2);
    }
    fs_write_file(path, (const char *)f, 70 + (int)data);
}

/* An IMA ADPCM WAV with 1024-byte blocks (2041 samples each), as other recorders make. */
static void write_ima1024(const char *path, int blocks)
{
    static uint8_t f[60 + 1024 * 4];
    int spb = (1024 - 4) * 2 + 1;
    uint32_t data = (uint32_t)blocks * 1024;
    wav_header(f, 8000, data);
    f[32] = 0x00; /* block align 1024 */
    f[33] = 0x04;
    f[38] = (uint8_t)spb;
    f[39] = (uint8_t)(spb >> 8);
    uint32_t samples = (uint32_t)(blocks * spb);
    memcpy(f + 48, &samples, 4);
    for (int b = 0; b < blocks; b++) {
        uint8_t *blk = f + 60 + b * 1024;
        /* A 1024-byte block made by joining what our encoder makes: a start sample, the
         * step index, then nibbles (the encoder's state runs on). */
        static int16_t pcm[2041];
        for (int i = 0; i < spb; i++) {
            pcm[i] = tone((uint32_t)(b * spb + i), 5000);
        }
        int pred = pcm[0], idx = 20;
        blk[0] = (uint8_t)pred;
        blk[1] = (uint8_t)(pred >> 8);
        blk[2] = (uint8_t)idx;
        blk[3] = 0;
        memset(blk + 4, 0, 1020); /* silence after the first sample is fine for the test */
    }
    fs_write_file(path, (const char *)f, 60 + (int)data);
}

static void test_wav_other(void)
{
    wav_info_t w;
    write_pcm("/sd/pcm.wav", 22050, 20000);
    CHECK(wav_info("/sd/pcm.wav", &w));
    CHECK_EQ(w.format, WAV_FMT_PCM);
    CHECK_EQ(w.rate, 22050u);
    CHECK_EQ(w.data_off, 70u);
    CHECK_EQ(w.samples, 20000u);
    CHECK_EQ(wav_ms(&w), 20000u * 1000 / 22050);
    write_ima1024("/sd/ima1024.wav", 3);
    CHECK(wav_info("/sd/ima1024.wav", &w));
    CHECK_EQ(w.align, 1024);
    CHECK_EQ(w.samples, 3u * 2041);
    int16_t pcm[2041];
    uint8_t blk[1024] = {0x10, 0x00, 5, 0};
    CHECK_EQ(adpcm_decode_n(blk, 1024, pcm, 2041), 2041);
    CHECK_EQ(pcm[0], 16);
    CHECK_EQ(adpcm_decode_n(blk, 1024, pcm, 100), 100);
}

/* ---- The link ------------------------------------------------------------------------ */

static void test_proto(void)
{
    aud_info_t in = {1, AUD_CAP_RECORD | AUD_CAP_PLAY, 16000, "Audio Module", "1.2.3"}, out;
    uint8_t p[300];
    int n = aud_pack_info(&in, p);
    CHECK(aud_unpack_info(p, n, &out));
    CHECK_EQ(out.caps, in.caps);
    CHECK_EQ(out.rate, 16000u);
    CHECK(!strcmp(out.name, "Audio Module"));
    CHECK(!aud_unpack_info(p, n - 1, &out));
    aud_credit_t c = {0xFFFF, 16, 300}, c2;
    n = aud_pack_credit(&c, p);
    CHECK(aud_unpack_credit(p, n, &c2));
    CHECK_EQ(c2.last, 0xFFFF);
    CHECK_EQ(c2.free, 16);
    CHECK_EQ(c2.played, 300);
    uint8_t block[ADPCM_BLOCK] = {1, 2, 3, 0};
    n = aud_pack_block(7, 55, block, p);
    uint16_t bn;
    uint8_t peak;
    const uint8_t *b;
    CHECK(aud_unpack_block(p, n, &bn, &peak, &b));
    CHECK_EQ(bn, 7);
    CHECK_EQ(peak, 55);
    CHECK_EQ(b[2], 3);
    CHECK(!aud_unpack_block(p, n - 1, &bn, &peak, &b));
    p[5] = 90; /* a step index past the table */
    CHECK(!aud_unpack_block(p, n, &bn, &peak, &b));
    int blen;
    n = aud_pack_data(9, block, 10, p);
    CHECK(aud_unpack_data(p, n, &bn, &b, &blen));
    CHECK_EQ(blen, 10);
    CHECK(!aud_unpack_data(p, 5, &bn, &b, &blen));
    CHECK(aud_is_type(AUD_HELLO) && aud_is_type(AUD_ERROR) && !aud_is_type(0x01) &&
          !aud_is_type(0x81));
}

/* ---- Memo links ---------------------------------------------------------------------- */

static void test_links(void)
{
    char link[300], file[80], text[600];
    CHECK(voice_link_make("2026-12-06_15-30-12.wav", 42400, link, sizeof(link)) > 0);
    CHECK(!strcmp(link,
                  "[Voice memo: 2026-12-06_15-30-12 (0:42)](../voice/2026-12-06_15-30-12.wav)"));
    CHECK(voice_link_make("Call (Ann) 100%.wav", 61000, link, sizeof(link)) > 0);
    CHECK(!strcmp(link,
                  "[Voice memo: Call (Ann) 100% (1:01)](../voice/Call%20%28Ann%29%20100%25.wav)"));
    snprintf(text, sizeof(text), "Shopping\nmilk\n%s\nend\n", link);
    CHECK(voice_link_find(text, file, sizeof(file)));
    CHECK(!strcmp(file, "Call (Ann) 100%.wav"));
    CHECK(!voice_link_find("no link [here](../memos/x.md)\n", file, sizeof(file)));
    CHECK(!voice_link_find("broken [Voice memo](../voice/\nx.wav)", file, sizeof(file)));

    /* Renaming: both links to the file change, labels too; a link elsewhere does not. */
    snprintf(text, sizeof(text),
             "Notes\n[Voice memo: a (0:05)](../voice/a.wav)\n[mine](../voice/a.wav) and "
             "[Voice memo: b (0:01)](../voice/b.wav)\n");
    CHECK_EQ(voice_link_rename(text, sizeof(text), "a.wav", "Meeting 1.wav"), 2);
    CHECK(!strcmp(text,
                  "Notes\n[Voice memo: Meeting 1 (0:05)](../voice/Meeting%201.wav)\n"
                  "[mine](../voice/Meeting%201.wav) and [Voice memo: b (0:01)](../voice/b.wav)\n"));
    CHECK_EQ(voice_link_rename(text, sizeof(text), "zzz.wav", "y.wav"), 0);
    char small[64] = "[Voice memo: a (0:05)](../voice/a.wav)";
    CHECK_EQ(voice_link_rename(small, sizeof(small), "a.wav", "a very long new name for it.wav"),
             -1);
}

/* ---- The service and the module ------------------------------------------------------ */

static audmod_t g_mod;
static uint32_t g_now;
static int g_drop; /* module frames to lose */
static int g_events[8];
static uint64_t g_played;   /* samples the speaker played */
static double g_amp = 8000; /* the microphone's sound */
static uint32_t g_mic_at;

static void mod_send(void *ctx, const uint8_t *f, int n)
{
    (void)ctx;
    if (g_drop > 0) {
        g_drop--;
        return;
    }
    CHECK_EQ(fake_exp_uart_feed(f, n), n);
}

static int mod_mic(void *ctx, int16_t *pcm, int n)
{
    (void)ctx;
    for (int i = 0; i < n; i++) {
        pcm[i] = tone(g_mic_at++, g_amp);
    }
    return n;
}

static void mod_speaker(void *ctx, const int16_t *pcm, int n, uint32_t rate)
{
    (void)ctx;
    (void)pcm;
    (void)rate;
    g_played += (uint64_t)n;
}

static void listener(audio_ev_t ev)
{
    g_events[ev]++;
}

/* Moves bytes both ways until nothing is left. */
static void shuttle(void)
{
    uint8_t b[4096];
    for (int round = 0; round < 50; round++) {
        int n = fake_exp_uart_sent(b, sizeof(b));
        if (n > 0) {
            audmod_rx(&g_mod, b, n, g_now);
        }
        evt_t e = {.type = EVT_EXP};
        e.ctl.id = HAL_EXP_EV_UART;
        audio_handle(&e);
        if (n <= 0) {
            uint8_t peek[1];
            if (fake_exp_uart_sent(peek, 0) == 0) {
                break;
            }
        }
    }
}

/* Runs the clock for ms, a millisecond at a time. */
static void run(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        g_now++;
        audmod_tick(&g_mod, g_now);
        shuttle();
    }
}

static void plug(uint8_t caps)
{
    audmod_hw_t hw = {mod_send, mod_mic, mod_speaker, NULL, NULL};
    audmod_init(&g_mod, &hw, caps, caps & AUD_CAP_PLAY ? "Audio Module" : "Camera mic", "t1");
    memset(g_events, 0, sizeof(g_events));
    evt_t e = {.type = EVT_EXP};
    e.ctl.id = EXP_EV_READY; /* the module started: HELLO */
    audio_handle(&e);
    shuttle();
}

static void test_service(void)
{
    static uint8_t mem[64 * 1024];
    CHECK(audio_mem_size() <= sizeof(mem));
    printf("  audio session: %u bytes of the app heap\n", (unsigned)audio_mem_size());
    audio_open(mem, sizeof(mem), listener);
    CHECK(!audio_ready());
    plug(AUD_CAP_RECORD | AUD_CAP_PLAY);
    CHECK(audio_ready());
    CHECK_EQ(g_events[AUDIO_EV_INFO], 1);
    CHECK(audio_can(AUD_CAP_PLAY));
    CHECK(!strcmp(audio_info()->name, "Audio Module"));

    /* Record 3 s: 95 blocks. The level follows the microphone. */
    hal_fs_mkdir("/sd/PDA");
    const char *p = "/sd/PDA/v1.wav";
    CHECK(audio_record(p, 50));
    CHECK(audio_recording());
    run(3000);
    CHECK(audio_level() > 15);
    CHECK(g_events[AUDIO_EV_LEVEL] > 10);
    uint32_t ms = audio_record_stop();
    CHECK(ms >= 2950 && ms <= 3000);
    CHECK(!audio_recording());
    run(50);
    wav_info_t w;
    CHECK(wav_info(p, &w));
    CHECK_EQ(w.samples, 95u * ADPCM_SAMPLES);
    CHECK_EQ(audio_lost_blocks(), 0);

    /* Lost frames while recording: filled with silence, so the length stays true. */
    const char *p2 = "/sd/PDA/v2.wav";
    CHECK(audio_record(p2, 50));
    run(500);
    g_drop = 3;
    run(500);
    audio_record_stop();
    CHECK_EQ(audio_lost_blocks(), 3);
    CHECK(wav_info(p2, &w));
    CHECK(wav_ms(&w) >= 960 && wav_ms(&w) <= 1000);

    /* Play it all: the module plays at its own pace, asking for more (credit). */
    g_played = 0;
    CHECK(audio_play(p, 0, 80));
    CHECK(audio_playing());
    CHECK_EQ(audio_play_len_ms(),
             wav_ms(&(wav_info_t){.rate = 16000, .samples = 95 * ADPCM_SAMPLES}));
    run(1000);
    CHECK(audio_play_ms() >= 900 && audio_play_ms() <= 1100);
    CHECK(audio_level() > 0);
    CHECK(g_mod.qcount <= AUDMOD_QUEUE);
    run(2500);
    CHECK(!audio_playing());
    CHECK_EQ(g_events[AUDIO_EV_PLAYED], 1);
    CHECK_EQ(g_played, 95u * ADPCM_SAMPLES);

    /* Pause after a second and go on: every sample plays once (from the paused block). */
    g_played = 0;
    CHECK(audio_play(p, 0, 80));
    run(1000);
    uint32_t at = audio_play_stop();
    CHECK(!audio_playing());
    CHECK(at >= 900 && at <= 1100);
    uint64_t first = g_played;
    run(100);
    CHECK_EQ(g_played, first); /* stopped at once */
    CHECK(audio_play(p, at, 80));
    run(3000);
    CHECK(!audio_playing());
    CHECK_EQ(g_played, 95u * ADPCM_SAMPLES); /* nothing twice, nothing left out */

    /* A lost DATA frame: the PDA goes on from the module's next CREDIT. */
    g_played = 0;
    CHECK(audio_play(p, 0, 80));
    run(20);
    uint8_t sink[4096];
    fake_exp_uart_sent(sink, sizeof(sink)); /* what the PDA just sent is lost */
    run(4000);
    CHECK(!audio_playing());
    CHECK(g_played > 80u * ADPCM_SAMPLES);

    /* Other files: 16-bit PCM at 22.05 kHz and IMA ADPCM in 1024-byte blocks. */
    write_pcm("/sd/PDA/pcm.wav", 22050, 20000);
    g_played = 0;
    CHECK(audio_play("/sd/PDA/pcm.wav", 0, 50));
    run(1200);
    CHECK_EQ(g_mod.rate, 22050u); /* PLAY told it the file's rate */
    CHECK(!audio_playing());
    CHECK(g_played >= 20000 && g_played < 20000 + ADPCM_SAMPLES);
    write_ima1024("/sd/PDA/ima.wav", 3);
    g_played = 0;
    CHECK(audio_play("/sd/PDA/ima.wav", 0, 50));
    run(1000);
    CHECK(!audio_playing());
    CHECK(g_played >= 3u * 2041 && g_played < 3u * 2041 + ADPCM_SAMPLES);
    CHECK(!audio_play("/sd/PDA/none.wav", 0, 50));
    CHECK(audio_error()[0]);

    /* Volume while playing reaches the module. */
    CHECK(audio_play(p, 0, 30));
    run(10);
    CHECK_EQ(g_mod.volume, 30);
    audio_volume(90);
    shuttle();
    CHECK_EQ(g_mod.volume, 90);
    audio_play_stop();
    run(10);

    /* The module goes away while recording: what was recorded is kept. */
    CHECK(audio_record("/sd/PDA/v3.wav", 50));
    run(1500);
    evt_t e = {.type = EVT_EXP};
    e.ctl.id = EXP_EV_REMOVED;
    const exp_module_t mod = {.vendor = EXP_VENDOR_PICO_PDA, .product = EXP_PRODUCT_AUDIO};
    part_module_out();
    audio_handle(&e);
    part_module_in(&mod);
    CHECK(!audio_recording());
    CHECK(!audio_ready());
    CHECK(wav_info("/sd/PDA/v3.wav", &w));
    CHECK(wav_ms(&w) >= 1400);

    /* The camera module: a microphone, no speaker. */
    plug(AUD_CAP_RECORD);
    CHECK(audio_can(AUD_CAP_RECORD));
    CHECK(!audio_can(AUD_CAP_PLAY));
    CHECK(!audio_play(p, 0, 50));
    CHECK(!strcmp(audio_error(), "This module has no speaker."));
    CHECK(audio_record("/sd/PDA/v4.wav", 50));
    run(1000);
    audio_close(); /* closing keeps the recording */
    CHECK(wav_info("/sd/PDA/v4.wav", &w));
    CHECK(wav_ms(&w) >= 900);
    run(50);
    CHECK(!g_mod.rec); /* the module was told to stop */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    static const exp_module_t mod = {.vendor = EXP_VENDOR_PICO_PDA, .product = EXP_PRODUCT_AUDIO};
    part_module_in(&mod); /* the services talk to the module that is in */
    test_adpcm();
    test_wav();
    test_wav_other();
    test_proto();
    test_links();
    test_service();
    TEST_MAIN_END();
}
