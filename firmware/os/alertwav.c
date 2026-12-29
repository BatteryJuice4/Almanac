/*
 * alertwav.c — a recorded alert sound or ringtone (alertwav.h). The file is read a block at a
 * time into hal_alert_area(): IO_MAX bytes as read, then up to STASH_MAX samples decoded.
 * Untested on hardware.
 */
#include "os/alertwav.h"

#include <string.h>

#include "hal.h"
#include "os/adpcm.h"
#include "os/aout.h"
#include "os/wav.h"

#define TAG "alertwav"

#define IO_MAX    4096u                     /* a block as read: wav.c takes IMA blocks to 4096 */
#define STASH_MAX ((IO_MAX - 4u) * 2u + 1u) /* an IMA block's samples: 8185 */
#define OUT_CHUNK 128                       /* frames made at a time */
#define AHEAD     (48 * 300)                /* at most 300 ms queued ahead */

typedef struct {
    uint8_t io[IO_MAX];
    int16_t stash[STASH_MAX]; /* decoded: mono samples, or left-right pairs */
    wav_info_t w;
    int fd;
    bool on, draining;
    uint32_t loop_frames;  /* starts again at its end until this many are sent; 0: once */
    uint32_t src;          /* the next frame of the file to decode */
    int stash_n, stash_at; /* frames in the stash, and the next one */
    uint32_t step, frac;   /* 16.16: file frames per output frame, and where between two */
    int16_t prev[2], cur[2];
    uint32_t sent; /* frames written to the output */
} alertwav_t;

_Static_assert(sizeof(alertwav_t) <= HAL_ALERT_SCRATCH_AT, "the player fits its part of the area");

static alertwav_t *s;

static bool area(void)
{
    if (!s) {
        size_t size = 0;
        void *a = hal_alert_area(&size);
        if (!a || size < sizeof(alertwav_t)) {
            return false;
        }
        s = (alertwav_t *)a;
        memset(s, 0, sizeof(*s));
        s->fd = -1;
    }
    return true;
}

static bool readable(const char *path, wav_info_t *w)
{
    return wav_info_music(path, w) && (w->format == WAV_FMT_PCM || w->format == WAV_FMT_IMA);
}

uint32_t alertwav_ms(const char *path)
{
    wav_info_t w;
    return path && path[0] && readable(path, &w) ? wav_ms(&w) : 0;
}

static bool read_at(uint32_t off, int len, int *got)
{
    *got = 0;
    if (hal_fs_seek(s->fd, off) != (int32_t)off) {
        return false;
    }
    int n = hal_fs_read(s->fd, s->io, len);
    *got = n < 0 ? 0 : n;
    return n > 0;
}

/* The next frames of the file into the stash; false at its end (or a read error). */
static bool refill(void)
{
    if (s->src >= s->w.samples) {
        return false;
    }
    int got;
    if (s->w.format == WAV_FMT_PCM) {
        uint32_t frame = s->w.align; /* 2 or 4 bytes */
        uint32_t left = s->w.samples - s->src;
        uint32_t want = IO_MAX / frame < left ? IO_MAX / frame : left;
        if (!read_at(s->w.data_off + s->src * frame, (int)(want * frame), &got) ||
            got < (int)frame) {
            return false;
        }
        int n = got / (int)frame, vals = n * s->w.channels;
        for (int i = 0; i < vals; i++) {
            s->stash[i] = (int16_t)(s->io[2 * i] | s->io[2 * i + 1] << 8);
        }
        s->stash_n = n;
        s->stash_at = 0;
        s->src += (uint32_t)n;
        return true;
    }
    /* IMA ADPCM, mono: a block of w.align bytes */
    uint32_t spb = (uint32_t)(s->w.align - 4) * 2u + 1u;
    uint32_t b = s->src / spb, off = b * s->w.align;
    if (off >= s->w.data_len) {
        return false;
    }
    uint32_t len = s->w.data_len - off < s->w.align ? s->w.data_len - off : s->w.align;
    if (!read_at(s->w.data_off + off, (int)len, &got) || got < 4 || s->io[2] > 88) {
        return false;
    }
    int n = adpcm_decode_n(s->io, got, s->stash, (int)STASH_MAX);
    int skip = (int)(s->src - b * spb);
    if (n <= skip) {
        return false;
    }
    uint32_t left = s->w.samples - s->src;
    s->stash_at = skip;
    s->stash_n = (uint32_t)(n - skip) > left ? skip + (int)left : n;
    s->src += (uint32_t)(s->stash_n - skip);
    return true;
}

/* The next frame of the file into cur (prev keeps the last); false at its end. */
static bool next_frame(void)
{
    if (s->stash_at >= s->stash_n) {
        if (!refill()) {
            if (!s->loop_frames || s->sent >= s->loop_frames || s->w.samples == 0) {
                return false;
            }
            s->src = 0; /* a ringtone: from the start again */
            if (!refill()) {
                return false;
            }
        }
    }
    s->prev[0] = s->cur[0];
    s->prev[1] = s->cur[1];
    if (s->w.channels == 2) {
        s->cur[0] = s->stash[2 * s->stash_at];
        s->cur[1] = s->stash[2 * s->stash_at + 1];
    } else {
        s->cur[0] = s->cur[1] = s->stash[s->stash_at];
    }
    s->stash_at++;
    return true;
}

static void finish(void)
{
    if (s->fd >= 0) {
        hal_fs_close(s->fd);
        s->fd = -1;
    }
    bool was = s->on;
    s->on = s->draining = false;
    if (was) {
        aout_stop();
    }
}

/* Writes what the output has room for, up to AHEAD; at the end, waits for the last of it
 * to be heard and lets the output go. */
static void pump(void)
{
    if (!s || !s->on) {
        return;
    }
    if (s->draining) {
        if (aout_played() >= s->sent) {
            finish();
        }
        return;
    }
    int16_t lr[OUT_CHUNK * 2];
    for (;;) {
        int room = aout_room();
        uint32_t queued = s->sent - aout_played();
        if (room < OUT_CHUNK || queued >= AHEAD) {
            return;
        }
        int n = 0;
        bool end = false;
        while (n < OUT_CHUNK) {
            while (s->frac >= 65536u) {
                s->frac -= 65536u;
                if (!next_frame()) {
                    end = true;
                    break;
                }
            }
            if (end) {
                break;
            }
            for (int c = 0; c < 2; c++) {
                int32_t d = s->cur[c] - s->prev[c];
                lr[n * 2 + c] = (int16_t)(s->prev[c] + (int32_t)(((int64_t)d * s->frac) >> 16));
            }
            s->frac += s->step;
            n++;
        }
        if (n) {
            s->sent += (uint32_t)aout_write(lr, n);
        }
        if (end) {
            s->draining = true;
            if (s->fd >= 0) {
                hal_fs_close(s->fd);
                s->fd = -1;
            }
            if (aout_played() >= s->sent) {
                finish();
            }
            return;
        }
    }
}

bool alertwav_play(const char *path, uint32_t loop_ms, int volume)
{
    alertwav_stop();
    if (!path || !path[0] || !area()) {
        return false;
    }
    wav_info_t w;
    if (!readable(path, &w) || w.samples == 0) {
        LOG_W(TAG, "%s: not a WAV this can play", path);
        return false;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    if (!aout_start()) {
        hal_fs_close(fd);
        return false;
    }
    aout_volume(volume < 0 ? 0 : volume > 100 ? 100 : volume);
    memset(s, 0, sizeof(*s));
    s->w = w;
    s->fd = fd;
    s->loop_frames = loop_ms > 0 ? (loop_ms > 600000u ? 600000u : loop_ms) * 48u : 0; /* 48 kHz */
    s->on = true;
    s->step = (uint32_t)(((uint64_t)w.rate << 16) / 48000u);
    s->frac = 65536u; /* the first frame is read before the first sample */
    if (next_frame()) {
        s->prev[0] = s->cur[0];
        s->prev[1] = s->cur[1];
        s->frac = 0;
    }
    LOG_I(TAG, "playing %s%s", path, loop_ms ? " (again and again)" : "");
    pump();
    return s->on;
}

void alertwav_stop(void)
{
    if (s && (s->on || s->fd >= 0)) {
        finish();
    }
}

bool alertwav_playing(void)
{
    if (s && s->on && s->draining && aout_played() >= s->sent) {
        finish(); /* no room news came after the last sample */
    }
    return s && s->on;
}

void alertwav_output_room(void)
{
    pump();
}

void alertwav_output_moved(void)
{
    alertwav_stop(); /* a ringtone never follows to another output by itself */
}
