/*
 * media.c — the music player (media.h). Files are decoded here (os/media_dec.c), turned to
 * the output's 48 kHz by straight-line interpolation (as audio.c does for voice memos) and
 * written as the output has room. Its memory is hal_media_area(): the decoder and the queue's
 * names. Faster or slower than 100 % the decoded frames go through os/stretch.c first.
 * Podcasts and audiobooks remember where each file was left (a places file in each folder).
 */
#include "os/media.h"
#include "os/radio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/audio.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/stretch.h"

#define TAG      "media"
#define POOL_MAX (64 * 1024) /* the queue's names */
#define PLACES_MAX (16 * 1024) /* the podcast places file: the newest are kept */
#define OUT_N    256         /* frames made at a time */
#define SRC_N    256         /* source frames read at a time */
#define SAVE_EVERY 30000u    /* a podcast's place, while it plays */
#define REWIND   3000        /* media_skip(-1) past this goes back to the start */

typedef struct {
    media_dec_t *dec;
    size_t dec_size;
    uint32_t name_at[MEDIA_QUEUE_MAX];
    char pool[POOL_MAX];
    /* the podcast places file, read and written again (PSRAM, not static SRAM) */
    char place_in[PLACES_MAX];
    char place_out[PLACES_MAX + 300];
    uint8_t scratch[MEDIA_DEC_SCRATCH]; /* media_dec's, for tags */
    int pool_n;
    int count, index;
    char dir[96];
    char owner[32];
    int kind;
    int state;
    char path[HAL_FS_PATH_MAX];
    media_tags_t tags;
    char err[80];
    /* the output */
    bool started;
    uint32_t sent;        /* frames written since aout_start() */
    uint32_t track_sent;  /* `sent` when this file's first frame went */
    uint32_t track_from;  /* ms this file started from */
    uint32_t step, pos;   /* source frames per output frame, and between r0 and r1 (16.16) */
    int16_t r0[2], r1[2];
    int16_t src[2 * SRC_N];
    int src_n, src_at;
    bool draining; /* the queue's end is written: stop once played */
    uint32_t paused_ms;
    uint32_t saved_at; /* hal_time_ms() of a podcast's last saved place */
    int speed;         /* percent (revision 74) */
    stretch_t st;      /* used when speed is not 100 */
} media_t;

static media_t *s;
static media_listener_t s_fn;

static void tell(int ev, int value)
{
    if (s_fn) {
        s_fn(ev, value);
    }
}

void media_listen(media_listener_t fn)
{
    s_fn = fn;
}

void media_init(void)
{
    size_t size = 0;
    uint8_t *area = hal_media_area(&size);
    size_t need = ((sizeof(media_t) + 7u) & ~(size_t)7u) + media_dec_size();
    if (!area || size < need) {
        LOG_W(TAG, "no memory for the player (%u of %u bytes)", (unsigned)size, (unsigned)need);
        s = NULL;
        return;
    }
    s = (media_t *)(void *)area;
    memset(s, 0, sizeof(*s));
    s->speed = 100;
    s->dec_size = size - ((sizeof(media_t) + 7u) & ~(size_t)7u);
    media_dec_scratch(s->scratch, (int)sizeof(s->scratch));
    LOG_I(TAG, "player: %u of %u KB", (unsigned)(need / 1024), (unsigned)(size / 1024));
}

/* ---- Podcasts' and audiobooks' places ------------------------------------------------------ */

/* Each folder's places file has lines "ms<TAB>name", the name under the folder; ms -2: finished.
 * The name of a file with a place kept (NULL: music), and its places file. */
static const char *place_name(const char *path, const char **file)
{
    static const struct {
        const char *dir, *file;
    } k[] = {{MEDIA_PODCAST_DIR, MEDIA_POS_FILE}, {MEDIA_BOOK_DIR, MEDIA_BOOK_POS_FILE}};
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        size_t n = strlen(k[i].dir);
        if (!strncmp(path, k[i].dir, n) && path[n] == '/') {
            if (file) {
                *file = k[i].file;
            }
            return path + n + 1;
        }
    }
    return NULL;
}

static const char *podcast_name(const char *path)
{
    return place_name(path, NULL);
}

int32_t media_saved_ms(const char *path)
{
    const char *pos_file = NULL;
    const char *name = place_name(path, &pos_file);
    if (!name) {
        return -1;
    }
    if (!s) {
        return -1;
    }
    char *buf = s->place_in;
    int n = hal_fs_open(pos_file, HAL_FS_READ);
    if (n < 0) {
        return -1;
    }
    int len = hal_fs_read(n, buf, PLACES_MAX - 1);
    hal_fs_close(n);
    if (len <= 0) {
        return -1;
    }
    buf[len] = '\0';
    for (char *line = buf; line && *line;) {
        char *next = strchr(line, '\n');
        if (next) {
            *next++ = '\0';
        }
        char *tab = strchr(line, '\t');
        if (tab && !strcmp(tab + 1, name)) {
            return (int32_t)strtol(line, NULL, 10);
        }
        line = next;
    }
    return -1;
}

static void save_place(const char *path, int32_t ms)
{
    const char *pos_file = NULL;
    const char *name = place_name(path, &pos_file);
    if (!name || !s) {
        return;
    }
    char *buf = s->place_in, *out = s->place_out;
    const int out_cap = PLACES_MAX + 300;
    int len = 0, fd = hal_fs_open(pos_file, HAL_FS_READ);
    if (fd >= 0) {
        len = hal_fs_read(fd, buf, PLACES_MAX - 1);
        hal_fs_close(fd);
    }
    buf[len > 0 ? len : 0] = '\0';
    int o = snprintf(out, (size_t)out_cap, "%ld\t%s\n", (long)ms, name);
    for (char *line = buf; *line && o < out_cap - 1;) {
        char *next = strchr(line, '\n');
        if (next) {
            *next++ = '\0';
        }
        char *tab = strchr(line, '\t');
        if (tab && strcmp(tab + 1, name) != 0) { /* the newest first; the oldest fall off */
            o += snprintf(out + o, (size_t)out_cap - (size_t)o, "%s\n", line);
        }
        if (!next) {
            break;
        }
        line = next;
    }
    if (o > PLACES_MAX - 1) {
        o = PLACES_MAX - 1;
        while (o > 0 && out[o - 1] != '\n') {
            o--;
        }
    }
    fs_write_file(pos_file, out, o); /* (the folder is there: the file played is in it) */
}

/* ---- The output -------------------------------------------------------------------------- */

static bool open_track(int i, uint32_t from_ms)
{
    if (s->dec) {
        media_dec_close(s->dec);
        s->dec = NULL;
    }
    s->index = i;
    snprintf(s->path, sizeof(s->path), "%s/%s", s->dir, s->pool + s->name_at[i]);
    media_tags(s->path, &s->tags);
    uint8_t *mem = (uint8_t *)s + ((sizeof(media_t) + 7u) & ~(size_t)7u);
    s->dec = media_dec_open(mem, s->dec_size, s->path);
    if (!s->dec) {
        snprintf(s->err, sizeof(s->err), "%s", "This file can't be played.");
        LOG_W(TAG, "can't play %s", s->path);
        return false;
    }
    if (from_ms && !media_dec_seek(s->dec, from_ms)) {
        from_ms = 0;
    }
    s->track_from = from_ms;
    s->track_sent = s->sent;
    s->step = (uint32_t)(((uint64_t)media_dec_rate(s->dec) << 16) / HAL_AOUT_RATE);
    s->src_n = s->src_at = 0;
    LOG_I(TAG, "playing %s from %lu ms", s->path, (unsigned long)from_ms);
    return true;
}

/* The next track that opens, from i on; false if none does. */
static bool open_from(int i, uint32_t from_ms)
{
    for (; i < s->count; i++) {
        if (open_track(i, from_ms)) {
            return true;
        }
        tell(MEDIA_EV_ERROR, i);
        from_ms = 0;
    }
    return false;
}

/* The next decoded frame into f; false at the queue's end. */
static bool raw_frame(int16_t f[2])
{
    while (s->src_at >= s->src_n) {
        int n = s->dec ? media_dec_read(s->dec, s->src, SRC_N) : 0;
        if (n > 0) {
            s->src_n = n;
            s->src_at = 0;
            break;
        }
        /* this file is done: the next one */
        if (podcast_name(s->path)) {
            save_place(s->path, MEDIA_FINISHED);
        }
        if (s->index + 1 >= s->count || !open_from(s->index + 1, 0)) {
            if (s->dec) {
                media_dec_close(s->dec);
                s->dec = NULL;
            }
            return false;
        }
        tell(MEDIA_EV_TRACK, s->index);
    }
    f[0] = s->src[2 * s->src_at];
    f[1] = s->src[2 * s->src_at + 1];
    s->src_at++;
    return true;
}

/* The next source frame: decoded, or stretched to the speed. */
static bool next_frame(int16_t f[2])
{
    return s->speed == 100 ? raw_frame(f) : stretch_frame(&s->st, f, raw_frame);
}

static void finish(void)
{
    aout_stop();
    s->started = false;
    s->draining = false;
    s->state = MEDIA_STOPPED;
    LOG_I(TAG, "the queue played to its end");
    tell(MEDIA_EV_STATE, MEDIA_STOPPED);
    tell(MEDIA_EV_ENDED, 0);
}

static void pump(void)
{
    if (!s || s->state != MEDIA_PLAYING || !s->started) {
        return;
    }
    int16_t lr[2 * OUT_N];
    while (!s->draining && aout_room() >= OUT_N) {
        int n = 0;
        for (; n < OUT_N; n++) {
            while (s->pos >= 0x10000u) {
                s->pos -= 0x10000u;
                s->r0[0] = s->r1[0];
                s->r0[1] = s->r1[1];
                if (!next_frame(s->r1)) {
                    s->draining = true;
                    break;
                }
            }
            if (s->draining) {
                break;
            }
            for (int c = 0; c < 2; c++) {
                lr[2 * n + c] = (int16_t)(s->r0[c] + (int)(((int64_t)(s->r1[c] - s->r0[c]) * s->pos) >> 16));
            }
            s->pos += s->step;
        }
        if (n > 0) {
            s->sent += (uint32_t)aout_write(lr, n);
        }
    }
    if (s->draining && aout_played() >= s->sent) {
        finish();
        return;
    }
    uint32_t now = (uint32_t)hal_time_ms();
    if (now - s->saved_at >= SAVE_EVERY && podcast_name(s->path)) {
        s->saved_at = now; /* a battery taken out loses at most this much */
        save_place(s->path, (int32_t)media_pos_ms());
    }
}

static bool start_output(void)
{
    if (aout_current() == AOUT_NONE || aout_current() == AOUT_MODULE) {
        snprintf(s->err, sizeof(s->err), "%s",
                 "Music plays through the built-in speaker, headphones or Bluetooth headphones.");
        return false;
    }
    if (audio_playing()) {
        audio_play_stop(); /* one sound at a time */
    }
    if (!aout_start()) {
        snprintf(s->err, sizeof(s->err), "%s", "The speaker did not start.");
        return false;
    }
    aout_volume(cfg_get_int("voice.volume", 70));
    s->started = true;
    s->sent = 0;
    s->track_sent = 0;
    s->pos = 0;
    s->draining = false;
    s->src_n = s->src_at = 0;
    if (s->speed != 100) {
        stretch_reset(&s->st, s->dec ? media_dec_rate(s->dec) : HAL_AOUT_RATE, s->speed);
    }
    if (!next_frame(s->r0) || !next_frame(s->r1)) {
        aout_stop();
        s->started = false;
        return false;
    }
    return true;
}

/* ---- The queue ----------------------------------------------------------------------------- */

bool media_play(const char *dir, const char *const *names, int count, int index, uint32_t from_ms,
                const char *owner, int kind)
{
    if (!s) {
        return false;
    }
    if (s->state != MEDIA_STOPPED) {
        media_stop();
    }
    radio_other_sound(); /* music and the radio take turns */
    s->err[0] = '\0';
    if (count <= 0 || index < 0 || index >= count) {
        snprintf(s->err, sizeof(s->err), "%s", "Nothing to play.");
        return false;
    }
    s->count = 0;
    s->pool_n = 0;
    for (int i = 0; i < count && i < MEDIA_QUEUE_MAX; i++) {
        size_t n = strlen(names[i]) + 1;
        if (s->pool_n + (int)n > POOL_MAX) {
            break;
        }
        s->name_at[s->count++] = (uint32_t)s->pool_n;
        memcpy(s->pool + s->pool_n, names[i], n);
        s->pool_n += (int)n;
    }
    if (index >= s->count) {
        index = 0;
    }
    snprintf(s->dir, sizeof(s->dir), "%s", dir);
    snprintf(s->owner, sizeof(s->owner), "%s", owner ? owner : "");
    s->kind = kind;
    s->speed = 100; /* a new queue at its own speed */
    if (!open_from(index, from_ms)) {
        snprintf(s->err, sizeof(s->err), "%s", "These files can't be played.");
        return false;
    }
    s->state = MEDIA_PLAYING;
    if (!start_output()) {
        media_dec_close(s->dec);
        s->dec = NULL;
        s->state = MEDIA_STOPPED;
        return false;
    }
    pump();
    tell(MEDIA_EV_STATE, MEDIA_PLAYING);
    tell(MEDIA_EV_TRACK, s->index);
    return true;
}

uint32_t media_pos_ms(void)
{
    if (!s || !s->dec) {
        return s ? s->paused_ms : 0;
    }
    if (s->state != MEDIA_PLAYING || !s->started) {
        return s->paused_ms;
    }
    uint32_t played = aout_played();
    uint32_t in_track = played > s->track_sent ? played - s->track_sent : 0;
    return s->track_from + (uint32_t)((uint64_t)in_track * 10u * (uint32_t)s->speed / HAL_AOUT_RATE);
}

void media_set_speed(int percent)
{
    if (!s) {
        return;
    }
    percent = percent < STRETCH_MIN ? STRETCH_MIN : percent > STRETCH_MAX ? STRETCH_MAX : percent;
    if (percent == s->speed) {
        return;
    }
    if (s->state == MEDIA_PLAYING && s->started && s->dec) {
        uint32_t at = media_pos_ms(); /* from here at the new speed, with no jump */
        s->speed = percent;
        media_seek(at);
    } else {
        s->speed = percent;
    }
    LOG_I(TAG, "speed %d%%", percent);
}

int media_speed(void)
{
    return s ? s->speed : 100;
}

uint32_t media_len_ms(void)
{
    if (!s) {
        return 0;
    }
    uint32_t n = s->dec ? media_dec_len_ms(s->dec) : 0;
    return n ? n : (uint32_t)(s->tags.length_ms > 0 ? s->tags.length_ms : 0);
}

void media_pause(void)
{
    if (!s || s->state != MEDIA_PLAYING) {
        return;
    }
    s->paused_ms = media_pos_ms();
    aout_stop();
    s->started = false;
    s->state = MEDIA_PAUSED;
    save_place(s->path, (int32_t)s->paused_ms);
    LOG_I(TAG, "paused at %lu ms", (unsigned long)s->paused_ms);
    tell(MEDIA_EV_STATE, MEDIA_PAUSED);
}

bool media_resume(void)
{
    if (!s || s->state != MEDIA_PAUSED) {
        return false;
    }
    s->err[0] = '\0';
    if (!s->dec && !open_track(s->index, s->paused_ms)) {
        return false;
    }
    if (s->dec) {
        media_dec_seek(s->dec, s->paused_ms);
        s->track_from = s->paused_ms;
    }
    s->state = MEDIA_PLAYING;
    if (!start_output()) {
        s->state = MEDIA_PAUSED;
        tell(MEDIA_EV_ERROR, s->index);
        return false;
    }
    pump();
    tell(MEDIA_EV_STATE, MEDIA_PLAYING);
    return true;
}

void media_stop(void)
{
    if (!s || s->state == MEDIA_STOPPED) {
        return;
    }
    if (s->state == MEDIA_PLAYING) {
        s->paused_ms = media_pos_ms();
        aout_stop();
    }
    save_place(s->path, (int32_t)s->paused_ms);
    s->started = false;
    if (s->dec) {
        media_dec_close(s->dec);
        s->dec = NULL;
    }
    s->state = MEDIA_STOPPED;
    LOG_I(TAG, "stopped");
    tell(MEDIA_EV_STATE, MEDIA_STOPPED);
}

bool media_skip(int delta)
{
    if (!s || s->state == MEDIA_STOPPED) {
        return false;
    }
    int i = s->index + delta;
    if (delta < 0 && media_pos_ms() > REWIND) {
        i = s->index; /* back to this one's start */
    }
    if (i < 0) {
        i = 0;
    }
    if (i >= s->count) {
        return false;
    }
    bool was = s->state == MEDIA_PLAYING;
    if (was) {
        aout_stop();
        s->started = false;
    }
    if (podcast_name(s->path) && i != s->index) {
        save_place(s->path, (int32_t)media_pos_ms());
    }
    if (!open_from(i, 0)) {
        s->state = MEDIA_STOPPED;
        tell(MEDIA_EV_STATE, MEDIA_STOPPED);
        return false;
    }
    s->paused_ms = 0;
    tell(MEDIA_EV_TRACK, s->index);
    if (was && start_output()) {
        pump();
    } else if (was) {
        s->state = MEDIA_PAUSED;
        tell(MEDIA_EV_STATE, MEDIA_PAUSED);
    }
    return true;
}

bool media_seek(uint32_t ms)
{
    if (!s || s->state == MEDIA_STOPPED || !s->dec) {
        return false;
    }
    if (s->state == MEDIA_PAUSED) {
        s->paused_ms = ms;
        return true;
    }
    aout_stop();
    s->started = false;
    media_dec_seek(s->dec, ms);
    s->track_from = ms;
    if (!start_output()) {
        s->state = MEDIA_PAUSED;
        s->paused_ms = ms;
        tell(MEDIA_EV_STATE, MEDIA_PAUSED);
        return false;
    }
    s->track_from = ms;
    pump();
    return true;
}

void media_volume_changed(void)
{
    if (s && s->started) {
        aout_volume(cfg_get_int("voice.volume", 70));
    }
}

int media_state(void)
{
    return s ? s->state : MEDIA_STOPPED;
}

bool media_playing(void)
{
    return s && s->state == MEDIA_PLAYING;
}

bool media_has_queue(void)
{
    return s && s->state != MEDIA_STOPPED;
}

int media_index(void)
{
    return s ? s->index : 0;
}

int media_count(void)
{
    return s && s->state != MEDIA_STOPPED ? s->count : 0;
}

const char *media_name(int i)
{
    return s && i >= 0 && i < s->count ? s->pool + s->name_at[i] : "";
}

const char *media_path(void)
{
    return s ? s->path : "";
}

const char *media_owner(void)
{
    return s ? s->owner : "";
}

int media_kind(void)
{
    return s ? s->kind : 0;
}

const media_tags_t *media_now(void)
{
    static const media_tags_t none;
    return s ? &s->tags : &none;
}

const char *media_error(void)
{
    return s ? s->err : "Not enough memory to play.";
}

/* ---- From the outputs ----------------------------------------------------------------------- */

void media_output_room(void)
{
    pump();
}

void media_output_moved(void)
{
    if (media_playing()) {
        media_pause(); /* headphones out: never on the speaker by surprise */
    }
}

bool media_output_key(int key)
{
    if (!media_has_queue()) {
        return false;
    }
    switch (key) {
    case HAL_AOUT_KEY_PLAY:
        if (s->state == MEDIA_PAUSED) {
            media_resume();
        } else {
            media_pause(); /* one button on many headsets */
        }
        return true;
    case HAL_AOUT_KEY_PAUSE:
        media_pause();
        return true;
    case HAL_AOUT_KEY_NEXT:
        media_skip(1);
        return true;
    case HAL_AOUT_KEY_PREV:
        media_skip(-1);
        return true;
    default:
        return false;
    }
}

void media_other_sound(void)
{
    media_pause();
}
