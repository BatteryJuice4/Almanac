/*
 * audio.c — recording and playing through an expansion module (audio.h).
 */
#include "os/audio.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/adpcm.h"
#include "os/aout.h"
#include "os/cam_proto.h"
#include "os/media.h"
#include "os/part.h"
#include "os/wav.h"

#define TAG          "audio"
#define REC_FLUSH    32   /* blocks kept before they go to the card (~1 s, 8 KB) */
#define GAP_FILL_MAX 64   /* a longer gap is not filled (the module restarted) */
#define ALIGN_MAX    2048 /* IMA ADPCM blocks this code can play */
#define STASH_MAX    ((ALIGN_MAX - 4) * 2 + 1)
#define LEVEL_EVERY  4 /* blocks between AUDIO_EV_LEVEL */
#define HEAR_EVERY   2 /* ... while listening */
#define OUT_N        256  /* frames made at a time for another output */
#define SRC_N        256  /* samples read from the file at a time for it */
#define OUT_LEVEL    6000 /* frames between AUDIO_EV_LEVEL (8 a second) */

typedef struct {
    audio_listener_t fn;
    cam_rx_t rx;
    uint8_t seq;
    bool ready;
    aud_info_t info;
    char err[64];
    int level;
    /* Recording */
    bool rec;
    char rec_path[HAL_FS_PATH_MAX];
    uint16_t rec_next;
    uint32_t rec_blocks;
    int lost;
    uint8_t buf[REC_FLUSH][ADPCM_BLOCK];
    int buf_n;
    /* Listening (rec is true as well, with no file) */
    int16_t *ring;
    int ring_cap, ring_at, ring_n;
    /* Playing */
    bool play, eof, end_sent;
    wav_info_t w;
    int fd;
    bool fast; /* our own blocks: sent as they are */
    uint32_t start_sample, src_sample;
    uint32_t pos_ms, len_ms;
    uint16_t next_n, last, played;
    uint8_t free;
    int volume;
    uint8_t peaks[32];
    /* Playing on another output (os/aout.h): out != AOUT_MODULE */
    int out;
    char path[HAL_FS_PATH_MAX];
    bool paused; /* by the headphones' button: their play button goes on */
    uint32_t step, pos; /* source samples per output frame, and between r0 and r1 (16.16) */
    int16_t r0, r1;
    uint32_t frames_left, frames_sent, level_at;
    int16_t src[SRC_N];
    int src_n, src_at;
    adpcm_enc_t enc;
    int16_t stash[STASH_MAX];
    int stash_n, stash_at;
    int16_t pcm[ADPCM_SAMPLES];
    uint8_t io[ALIGN_MAX];
} audio_t;

static audio_t *s;

/* Both directions go over one link: the microphone's, or without one the speaker's. */
static int feat(void)
{
    return part_src(PDA_FEAT_MICROPHONE) != PDA_HERE_NO ? PDA_FEAT_MICROPHONE : PDA_FEAT_SPEAKER;
}

static void tell(audio_ev_t ev)
{
    if (s && s->fn) {
        s->fn(ev);
    }
}

static void send(uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[CAM_FRAME_MAX];
    int n = cam_frame(type, s->seq++, p, len, f);
    if (n > 0) {
        part_uart_write(feat(), f, n);
    }
}

static void hello(void)
{
    uint8_t v = AUD_PROTO_VERSION;
    send(AUD_HELLO, &v, 1);
}

size_t audio_mem_size(void)
{
    return sizeof(audio_t);
}

void audio_open(void *mem, size_t cap, audio_listener_t fn)
{
    if (!mem || cap < sizeof(audio_t)) {
        s = NULL;
        return;
    }
    s = mem;
    memset(s, 0, sizeof(*s));
    s->fn = fn;
    s->fd = -1;
    s->volume = 70;
    cam_rx_init(&s->rx);
    if (part_powered(feat())) {
        hello();
    }
}

bool audio_ready(void)
{
    return s && s->ready;
}

const aud_info_t *audio_info(void)
{
    return audio_ready() ? &s->info : NULL;
}

bool audio_can(unsigned caps)
{
    return audio_ready() && (s->info.caps & caps) == caps;
}

static bool local_out(int out)
{
    return out != AOUT_NONE && out != AOUT_MODULE;
}

bool audio_can_play(void)
{
    return s && (local_out(aout_current()) || audio_can(AUD_CAP_PLAY));
}

const char *audio_error(void)
{
    return s ? s->err : "";
}

int audio_level(void)
{
    return s ? s->level : 0;
}

/* ---- Recording ------------------------------------------------------------------------ */

static uint32_t blocks_ms(uint32_t blocks)
{
    return (uint32_t)((uint64_t)blocks * ADPCM_SAMPLES * 1000u / AUD_RATE);
}

static const char *fs_why(int rc)
{
    return rc == HAL_FS_ENOSPC   ? "The SD card is full."
           : rc == HAL_FS_ENOVOL ? "The card was taken out."
                                 : "The recording could not be saved.";
}

/* Writes the kept blocks to the card. False (recording stopped) if it failed. */
static bool flush(void)
{
    if (!s->buf_n) {
        return true;
    }
    int rc = wav_append(s->rec_path, s->buf[0], s->buf_n * ADPCM_BLOCK);
    s->buf_n = 0;
    if (rc < 0) {
        LOG_W(TAG, "recording: write failed (%d)", rc);
        snprintf(s->err, sizeof(s->err), "%s", fs_why(rc));
        return false;
    }
    return true;
}

static void stop_module_rec(void)
{
    uint8_t p[2] = {0, 0};
    send(AUD_RECORD, p, 2);
    s->rec = false;
}

static void hear_block(const uint8_t *block)
{
    int n = adpcm_decode(block, ADPCM_BLOCK, s->pcm);
    for (int i = 0; i < n; i++) {
        s->ring[(s->ring_at + s->ring_n) % s->ring_cap] = s->pcm[i];
        if (s->ring_n < s->ring_cap) {
            s->ring_n++;
        } else {
            s->ring_at = (s->ring_at + 1) % s->ring_cap;
        }
    }
    s->rec_blocks++;
}

static void keep_block(const uint8_t *block)
{
    memcpy(s->buf[s->buf_n++], block, ADPCM_BLOCK);
    s->rec_blocks++;
    if (s->buf_n == REC_FLUSH && !flush()) {
        stop_module_rec();
        tell(AUDIO_EV_STOPPED);
    }
}

static void got_block(const uint8_t *p, int len)
{
    uint16_t n;
    uint8_t peak;
    const uint8_t *block;
    if (!s->rec || !aud_unpack_block(p, len, &n, &peak, &block)) {
        return;
    }
    uint16_t gap = (uint16_t)(n - s->rec_next);
    if (s->ring) {
        s->rec_next = (uint16_t)(n + 1);
        s->level = peak;
        hear_block(block);
        if (s->rec_blocks % HEAR_EVERY == 0) {
            tell(AUDIO_EV_LEVEL);
        }
        return;
    }
    if (gap && gap <= GAP_FILL_MAX) {
        static const uint8_t silence[ADPCM_BLOCK]; /* all zero: silence in IMA ADPCM */
        s->lost += gap;
        for (int i = 0; i < gap && s->rec; i++) {
            keep_block(silence);
        }
    }
    s->rec_next = (uint16_t)(n + 1);
    s->level = peak;
    if (s->rec) {
        keep_block(block);
    }
    if (s->rec && s->rec_blocks % LEVEL_EVERY == 0) {
        tell(AUDIO_EV_LEVEL);
    }
}

bool audio_record(const char *path, int gain)
{
    media_other_sound();
    if (!s) {
        return false;
    }
    if (!audio_can(AUD_CAP_RECORD) || s->rec || s->play) {
        if (!audio_can(AUD_CAP_RECORD)) {
            snprintf(s->err, sizeof(s->err), "No microphone.");
        }
        return false;
    }
    int rc = wav_create(path, AUD_RATE);
    if (rc < 0) {
        snprintf(s->err, sizeof(s->err), "%s", fs_why(rc));
        return false;
    }
    snprintf(s->rec_path, sizeof(s->rec_path), "%s", path);
    s->rec = true;
    s->rec_next = 0;
    s->rec_blocks = 0;
    s->lost = 0;
    s->buf_n = 0;
    s->level = 0;
    s->err[0] = '\0';
    uint8_t p[2] = {1, (uint8_t)(gain < 0 ? 0 : gain > 100 ? 100 : gain)};
    send(AUD_RECORD, p, 2);
    LOG_I(TAG, "recording into %s", path);
    return true;
}

bool audio_listen(int16_t *ring, int cap, int gain)
{
    if (!audio_can(AUD_CAP_RECORD) || s->play || (s->rec && !s->ring) || !ring || cap < 1) {
        return false;
    }
    s->ring = ring;
    s->ring_cap = cap;
    s->ring_at = s->ring_n = 0;
    s->rec = true;
    s->rec_next = 0;
    s->rec_blocks = 0;
    s->level = 0;
    uint8_t p[2] = {1, (uint8_t)(gain < 0 ? 0 : gain > 100 ? 100 : gain)};
    send(AUD_RECORD, p, 2);
    LOG_I(TAG, "listening");
    return true;
}

int audio_heard(int16_t *out, int max)
{
    if (!s || !s->ring) {
        return 0;
    }
    if (!out) {
        return s->ring_n;
    }
    int n = max < s->ring_n ? max : s->ring_n;
    for (int i = 0; i < n; i++) {
        out[i] = s->ring[(s->ring_at + i) % s->ring_cap];
    }
    s->ring_at = (s->ring_at + n) % s->ring_cap;
    s->ring_n -= n;
    return n;
}

uint32_t audio_record_stop(void)
{
    if (!s || !s->rec) {
        return s ? blocks_ms(s->rec_blocks) : 0;
    }
    stop_module_rec();
    flush();
    s->level = 0;
    LOG_I(TAG, "recorded %lu blocks (%d lost)", (unsigned long)s->rec_blocks, s->lost);
    return blocks_ms(s->rec_blocks);
}

bool audio_recording(void)
{
    return s && s->rec;
}

uint32_t audio_record_ms(void)
{
    return s ? blocks_ms(s->rec_blocks) : 0;
}

int audio_lost_blocks(void)
{
    return s ? s->lost : 0;
}

/* ---- Playing --------------------------------------------------------------------------- */

static uint32_t samples_ms(uint32_t n)
{
    return s->w.rate ? (uint32_t)((uint64_t)n * 1000u / s->w.rate) : 0;
}

static bool read_at(uint32_t off, void *buf, int len, int *got)
{
    *got = 0;
    if (hal_fs_seek(s->fd, off) != (int32_t)off) {
        return false;
    }
    int n = hal_fs_read(s->fd, buf, len);
    *got = n < 0 ? 0 : n;
    return n >= 0;
}

/* Up to `want` samples of the file from src_sample (the slow path: PCM, or IMA ADPCM in
 * blocks of another size). Returns how many. */
static int read_pcm(int16_t *out, int want)
{
    int have = 0;
    while (have < want && s->src_sample < s->w.samples) {
        if (s->w.format == WAV_FMT_PCM) {
            uint32_t left = s->w.samples - s->src_sample;
            int n = want - have < (int)left ? want - have : (int)left;
            int got;
            if (!read_at(s->w.data_off + s->src_sample * 2, s->io, n * 2, &got) || got < 2) {
                break;
            }
            n = got / 2;
            for (int i = 0; i < n; i++) {
                out[have + i] = (int16_t)(s->io[2 * i] | s->io[2 * i + 1] << 8);
            }
            have += n;
            s->src_sample += (uint32_t)n;
            continue;
        }
        if (s->stash_at >= s->stash_n) { /* the next IMA block */
            uint32_t spb = (uint32_t)(s->w.align - 4) * 2 + 1;
            uint32_t b = s->src_sample / spb;
            uint32_t off = b * s->w.align;
            if (off >= s->w.data_len) {
                break;
            }
            uint32_t len = s->w.data_len - off < s->w.align ? s->w.data_len - off : s->w.align;
            int got;
            if (!read_at(s->w.data_off + off, s->io, (int)len, &got) || got < 4 || s->io[2] > 88) {
                break;
            }
            int n = adpcm_decode_n(s->io, got, s->stash, STASH_MAX);
            if (n <= 0) {
                break;
            }
            s->stash_n = n;
            s->stash_at = (int)(s->src_sample - b * spb);
            if (s->stash_at >= n) {
                break;
            }
        }
        int n = s->stash_n - s->stash_at;
        uint32_t left = s->w.samples - s->src_sample;
        if (n > want - have) {
            n = want - have;
        }
        if ((uint32_t)n > left) {
            n = (int)left;
        }
        memcpy(out + have, s->stash + s->stash_at, (size_t)n * sizeof(out[0]));
        s->stash_at += n;
        have += n;
        s->src_sample += (uint32_t)n;
    }
    return have;
}

/* The next block to send into block (len in *blen). False at the end. */
static bool next_block(uint8_t *block, int *blen)
{
    if (s->fast) {
        uint32_t off = s->src_sample / ADPCM_SAMPLES * ADPCM_BLOCK;
        if (off + 4 > s->w.data_len) {
            return false;
        }
        uint32_t len = s->w.data_len - off < ADPCM_BLOCK ? s->w.data_len - off : ADPCM_BLOCK;
        int got;
        if (!read_at(s->w.data_off + off, block, (int)len, &got) || got < 4 || block[2] > 88) {
            return false;
        }
        *blen = got;
        s->src_sample += (uint32_t)adpcm_samples(got);
        return true;
    }
    int n = read_pcm(s->pcm, ADPCM_SAMPLES);
    if (n <= 0) {
        return false;
    }
    memset(s->pcm + n, 0, (size_t)(ADPCM_SAMPLES - n) * sizeof(s->pcm[0]));
    adpcm_encode(&s->enc, s->pcm, block);
    *blen = n == ADPCM_SAMPLES ? ADPCM_BLOCK : 4 + n / 2;
    return true;
}

static void close_file(void)
{
    if (s->fd >= 0) {
        hal_fs_close(s->fd);
        s->fd = -1;
    }
}

static uint32_t played_ms(void)
{
    uint32_t at = s->start_sample;
    if (local_out(s->out)) {
        uint32_t f = aout_played();
        f = f < s->frames_sent ? f : s->frames_sent;
        at += (uint32_t)((uint64_t)f * s->w.rate / HAL_AOUT_RATE);
    } else {
        at += (uint32_t)s->played * ADPCM_SAMPLES;
    }
    return samples_ms(at < s->w.samples ? at : s->w.samples);
}

/* ---- Playing on another output: the PDA decodes and converts to 48 kHz stereo --------- */

static int16_t next_src(void)
{
    if (s->src_at >= s->src_n) {
        s->src_n = read_pcm(s->src, SRC_N);
        s->src_at = 0;
        if (s->src_n <= 0) {
            s->src_n = 0;
            return 0; /* past the end: silence until the frames counted run out */
        }
    }
    return s->src[s->src_at++];
}

static void local_finish(void)
{
    s->play = false;
    s->level = 0;
    s->pos_ms = 0;
    aout_stop();
    close_file();
    tell(AUDIO_EV_PLAYED);
}

static void pump_local(void)
{
    int16_t lr[2 * OUT_N];
    while (s->play && s->frames_left > 0) {
        int want = s->frames_left < OUT_N ? (int)s->frames_left : OUT_N;
        if (aout_room() < want) {
            break;
        }
        int peak = 0;
        for (int i = 0; i < want; i++) {
            while (s->pos >= 0x10000u) {
                s->pos -= 0x10000u;
                s->r0 = s->r1;
                s->r1 = next_src();
            }
            int v = s->r0 + (int)(((int64_t)(s->r1 - s->r0) * s->pos) >> 16);
            lr[2 * i] = lr[2 * i + 1] = (int16_t)v;
            v = v < 0 ? -v : v;
            peak = v > peak ? v : peak;
            s->pos += s->step;
        }
        int put = aout_write(lr, want);
        if (put <= 0) {
            break;
        }
        s->frames_left -= (uint32_t)put;
        s->frames_sent += (uint32_t)put;
        s->level = peak * 100 / 32768;
        if (s->frames_sent - s->level_at >= OUT_LEVEL) {
            s->level_at = s->frames_sent;
            tell(AUDIO_EV_LEVEL);
        }
    }
    if (s->play && s->frames_left == 0 && aout_played() >= s->frames_sent) {
        local_finish();
    }
}

static bool play_local(uint32_t from)
{
    s->out = aout_current();
    if (!aout_start()) {
        snprintf(s->err, sizeof(s->err), "%s", "The speaker did not start.");
        return false;
    }
    s->start_sample = s->src_sample = from;
    s->stash_n = s->stash_at = 0;
    s->src_n = s->src_at = 0;
    s->step = (uint32_t)(((uint64_t)s->w.rate << 16) / HAL_AOUT_RATE);
    s->pos = 0;
    s->frames_left =
        (uint32_t)(((uint64_t)(s->w.samples - from) * HAL_AOUT_RATE + s->w.rate - 1) / s->w.rate);
    s->frames_sent = s->level_at = 0;
    s->play = true;
    s->eof = s->end_sent = false;
    s->level = 0;
    s->err[0] = '\0';
    s->paused = false;
    s->r0 = next_src();
    s->r1 = next_src();
    aout_volume(s->volume);
    pump_local();
    return true;
}

/* Sends what the module has room for. */
static void pump(void)
{
    uint8_t block[ADPCM_BLOCK], p[2 + ADPCM_BLOCK];
    for (;;) {
        uint16_t in_flight = (uint16_t)(s->next_n - (uint16_t)(s->last + 1));
        if (s->eof || in_flight >= s->free) {
            break;
        }
        int blen;
        if (!next_block(block, &blen)) {
            s->eof = true;
            break;
        }
        int k = adpcm_decode(block, blen, s->pcm);
        s->peaks[s->next_n & 31] = (uint8_t)(k > 0 ? adpcm_peak(s->pcm, k) : 0);
        send(AUD_DATA, p, aud_pack_data(s->next_n, block, blen, p));
        s->next_n++;
    }
    if (s->eof && !s->end_sent) {
        send(AUD_END, NULL, 0);
        s->end_sent = true;
    }
}

bool audio_play(const char *path, uint32_t from_ms, int volume)
{
    if (!s) {
        return false;
    }
    media_other_sound(); /* one sound at a time: the music waits */
    int out = aout_current();
    if (!local_out(out) && !audio_can(AUD_CAP_PLAY)) {
        snprintf(s->err, sizeof(s->err), "%s",
                 audio_ready() ? "This module has no speaker." : "No audio module.");
        return false;
    }
    if (s->rec) {
        return false;
    }
    if (s->play) {
        audio_play_stop();
    }
    if (!wav_info(path, &s->w) || (s->w.format == WAV_FMT_IMA && s->w.align > ALIGN_MAX)) {
        snprintf(s->err, sizeof(s->err), "This sound file can't be played.");
        return false;
    }
    s->fd = hal_fs_open(path, HAL_FS_READ);
    if (s->fd < 0) {
        snprintf(s->err, sizeof(s->err), "The file could not be read.");
        return false;
    }
    s->fast = s->w.format == WAV_FMT_IMA && s->w.align == ADPCM_BLOCK;
    s->len_ms = wav_ms(&s->w);
    uint32_t from = (uint32_t)((uint64_t)from_ms * s->w.rate / 1000u);
    if (from >= s->w.samples) {
        from = 0;
    }
    snprintf(s->path, sizeof(s->path), "%s", path);
    s->volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    if (local_out(out)) {
        if (!play_local(from)) {
            close_file();
            return false;
        }
        LOG_I(TAG, "playing %s from %lu ms on %s", path, (unsigned long)samples_ms(from),
              aout_name(out));
        return true;
    }
    s->out = AOUT_MODULE;
    if (s->fast) { /* the nearest block: a position from audio_play_stop() is one exactly */
        from = (from + ADPCM_SAMPLES / 2) / ADPCM_SAMPLES * ADPCM_SAMPLES;
        if (from >= s->w.samples) {
            from = 0;
        }
    }
    s->start_sample = s->src_sample = from;
    s->stash_n = s->stash_at = 0;
    s->enc.index = 0;
    s->next_n = 0;
    s->last = 0xFFFF;
    s->free = 0; /* until the module's first CREDIT */
    s->played = 0;
    s->eof = s->end_sent = false;
    s->volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    s->level = 0;
    s->err[0] = '\0';
    s->play = true;
    uint8_t p[5] = {(uint8_t)s->volume};
    cam_put32(p + 1, s->w.rate);
    send(AUD_PLAY, p, 5);
    LOG_I(TAG, "playing %s from %lu ms", path, (unsigned long)samples_ms(from));
    return true;
}

uint32_t audio_play_stop(void)
{
    if (!s || !s->play) {
        if (s) {
            s->paused = false;
        }
        return s ? s->pos_ms : 0;
    }
    s->pos_ms = played_ms();
    if (local_out(s->out)) {
        aout_stop();
    } else {
        send(AUD_STOP, NULL, 0);
    }
    s->play = false;
    s->paused = false;
    s->level = 0;
    close_file();
    return s->pos_ms;
}

bool audio_playing(void)
{
    return s && s->play;
}

uint32_t audio_play_ms(void)
{
    return !s ? 0 : s->play ? played_ms() : s->pos_ms;
}

uint32_t audio_play_len_ms(void)
{
    return s ? s->len_ms : 0;
}

void audio_volume(int volume)
{
    if (!s) {
        return;
    }
    s->volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    if (s->play && local_out(s->out)) {
        aout_volume(s->volume);
    } else if (s->play) {
        uint8_t v = (uint8_t)s->volume;
        send(AUD_VOLUME, &v, 1);
    }
}

/* ---- The link -------------------------------------------------------------------------- */

void audio_output_room(void)
{
    if (s && s->play && local_out(s->out)) {
        pump_local();
    }
}

void audio_output_moved(void)
{
    if (!s || !s->play) {
        return;
    }
    audio_play_stop();
    LOG_I(TAG, "the sound moved: stopped at %lu ms", (unsigned long)s->pos_ms);
    tell(AUDIO_EV_PAUSED);
}

void audio_output_key(int key)
{
    if (!s) {
        return;
    }
    if (s->play && (key == HAL_AOUT_KEY_PAUSE || key == HAL_AOUT_KEY_PLAY)) {
        audio_play_stop();
        s->paused = true;
        tell(AUDIO_EV_PAUSED);
    } else if (!s->play && s->paused && key == HAL_AOUT_KEY_PLAY && s->path[0]) {
        s->paused = false;
        char path[HAL_FS_PATH_MAX];
        snprintf(path, sizeof(path), "%s", s->path);
        if (audio_play(path, s->pos_ms, s->volume)) {
            tell(AUDIO_EV_LEVEL);
        }
    }
}

static void got_credit(const uint8_t *p, int len)
{
    aud_credit_t c;
    if (!s->play || local_out(s->out) || !aud_unpack_credit(p, len, &c)) {
        return;
    }
    bool moved = c.played != s->played;
    s->last = c.last;
    s->free = c.free;
    s->played = c.played;
    if (moved && s->played) {
        s->level = s->peaks[(s->played - 1) & 31];
        if (s->played % LEVEL_EVERY == 0) {
            tell(AUDIO_EV_LEVEL);
        }
    }
    pump();
}

static void got_done(const uint8_t *p, int len)
{
    if (!s->play || local_out(s->out)) {
        return; /* the answer to our own STOP */
    }
    if (len >= 2) {
        s->played = cam_get16(p);
    }
    s->play = false;
    s->level = 0;
    close_file();
    bool end = s->eof;
    s->pos_ms = end ? 0 : played_ms();
    tell(end ? AUDIO_EV_PLAYED : AUDIO_EV_LEVEL);
}

static void message(uint8_t type, const uint8_t *p, int len)
{
    switch (type) {
    case AUD_INFO:
        if (aud_unpack_info(p, len, &s->info)) {
            s->ready = true;
            LOG_I(TAG, "%s (%s): %s%s", s->info.name, s->info.firmware,
                  s->info.caps & AUD_CAP_RECORD ? "microphone " : "",
                  s->info.caps & AUD_CAP_PLAY ? "speaker" : "");
            tell(AUDIO_EV_INFO);
        }
        break;
    case AUD_BLOCK:
        got_block(p, len);
        break;
    case AUD_CREDIT:
        got_credit(p, len);
        break;
    case AUD_DONE:
        got_done(p, len);
        break;
    case AUD_ERROR: {
        int n = len - 1 < (int)sizeof(s->err) - 1 ? len - 1 : (int)sizeof(s->err) - 1;
        if (n < 0) {
            n = 0;
        }
        memcpy(s->err, p + 1, (size_t)n);
        s->err[n] = '\0';
        LOG_W(TAG, "module: %s", s->err);
        if (s->play && !local_out(s->out)) {
            s->play = false;
            close_file();
        }
        if (s->rec) {
            s->rec = false;
            flush();
        }
        tell(AUDIO_EV_ERROR);
        break;
    }
    default:
        break; /* another link's messages (the camera module's) */
    }
}

static void gone(void)
{
    if (s->rec) {
        s->rec = false;
        flush();
        snprintf(s->err, sizeof(s->err), "The module was taken out.");
    }
    if (s->play && !local_out(s->out)) {
        s->play = false;
        s->pos_ms = played_ms();
        close_file();
    }
    s->ready = false;
    s->level = 0;
}

void audio_handle(const evt_t *e)
{
    if (!s || !part_news(e)) {
        return;
    }
    int ev = part_event(e, PDA_FEAT_MICROPHONE);
    ev = ev ? ev : part_event(e, PDA_FEAT_SPEAKER);
    if (ev == EXP_EV_READY) {
        gone(); /* the module starts afresh */
        cam_rx_init(&s->rx);
        hello();
    } else if (ev == EXP_EV_REMOVED) {
        gone();
    } else if (e->ctl.id == HAL_EXP_EV_UART) {
        uint8_t buf[256];
        int n;
        while (s && (n = part_uart_read(feat(), buf, sizeof(buf))) > 0) {
            for (int i = 0; i < n && s; i++) {
                if (cam_rx_byte(&s->rx, buf[i])) {
                    message(s->rx.type, s->rx.payload, s->rx.len);
                }
            }
        }
    }
}

void audio_close(void)
{
    if (!s) {
        return;
    }
    if (s->rec) {
        audio_record_stop();
    }
    if (s->play) {
        audio_play_stop();
    }
    s = NULL;
}
