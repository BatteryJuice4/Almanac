/*
 * pda_media.c — pda.h revision 53: card apps work the music player (os/media.h). Names are
 * the card's music or podcasts (PDA_DOC_MUSIC / PDA_DOC_PODCAST, folders allowed) or the
 * app's own files (kind 0). What the player does is news for the app that started it.
 */
#include "os/pda_media.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "os/media.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "pda.h"

#define NEWS_MAX 8

static struct {
    int8_t key;
    int16_t value;
} s_news[NEWS_MAX];
static int s_news_n;

static void listener(int ev, int value)
{
    const char *id = pda_rt_id();
    if (!id[0] || strcmp(id, media_owner()) != 0) {
        return; /* only the app that started it, while it runs */
    }
    if (s_news_n == NEWS_MAX) { /* the oldest goes */
        memmove(&s_news[0], &s_news[1], sizeof(s_news[0]) * (NEWS_MAX - 1));
        s_news_n--;
    }
    s_news[s_news_n].key = (int8_t)ev;
    s_news[s_news_n].value = (int16_t)value;
    s_news_n++;
    evt_post_ctl(EVT_EXP, 0, 0); /* no part's: it reaches the app's loop */
}

void pda_media_init(void)
{
    media_listen(listener);
}

bool pda_media_news(pda_event_t *out)
{
    if (!s_news_n) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_MEDIA;
    out->key = s_news[0].key;
    out->value = s_news[0].value;
    memmove(&s_news[0], &s_news[1], sizeof(s_news[0]) * (size_t)(s_news_n - 1));
    s_news_n--;
    return true;
}

void pda_media_remind(void)
{
    if (s_news_n) {
        evt_post_ctl(EVT_EXP, 0, 0);
    }
}

void pda_media_app_stopped(void)
{
    s_news_n = 0; /* the music goes on */
}

/* The folder of a kind, for names that may have folders (kind 0: the app's own, none). */
static const char *kind_dir(int kind, bool *deep)
{
    *deep = true;
    switch (kind) {
    case 0:
        *deep = false;
        return pda_rt_data_dir();
    case PDA_DOC_MUSIC:
        return MEDIA_MUSIC_DIR;
    case PDA_DOC_PODCAST:
        return MEDIA_PODCAST_DIR;
    case PDA_DOC_AUDIOBOOK:
        return MEDIA_BOOK_DIR;
    default:
        return NULL;
    }
}

static bool part_ok(const char *p, size_t n)
{
    if (n == 0 || n > 120 || p[0] == '.') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (p[i] == '\\' || (unsigned char)p[i] < 32) {
            return false;
        }
    }
    return true;
}

static bool name_ok(const char *name, bool deep)
{
    if (!name || !name[0] || strlen(name) > 200) {
        return false;
    }
    int parts = 0;
    for (const char *p = name;;) {
        const char *slash = strchr(p, '/');
        size_t l = slash ? (size_t)(slash - p) : strlen(p);
        if (!part_ok(p, l) || ++parts > (deep ? 4 : 1)) {
            return false;
        }
        if (!slash) {
            return true;
        }
        p = slash + 1;
    }
}

int pda_media_path(int kind, const char *name, char *out, int cap)
{
    bool deep;
    const char *dir = kind_dir(kind, &deep);
    if (!dir || !dir[0] || !name_ok(name, deep) || snprintf(out, (size_t)cap, "%s/%s", dir, name) >= cap) {
        return PDA_E_INVAL;
    }
    return PDA_OK;
}

int pda_media_play(int kind, const char *const *names, int count, int index, int32_t from_ms)
{
    if (os_background()) {
        return PDA_E_DENIED;
    }
    bool deep;
    const char *dir = kind_dir(kind, &deep);
    if (!dir || !dir[0] || !names || count <= 0 || count > PDA_MEDIA_QUEUE_MAX || index < 0 ||
        index >= count || from_ms < 0) {
        return PDA_E_INVAL;
    }
    for (int i = 0; i < count; i++) {
        if (!name_ok(names[i], deep)) {
            return PDA_E_INVAL;
        }
    }
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", dir, names[index]);
    hal_fs_entry_t e;
    if (hal_fs_stat(path, &e) < 0) {
        return PDA_E_NOENT;
    }
    if (!media_play(dir, names, count, index, (uint32_t)from_ms, pda_rt_id(), kind)) {
        const char *why = media_error();
        return strstr(why, "can't be played") ? PDA_E_FORMAT : PDA_E_NOENT;
    }
    return PDA_OK;
}

void pda_media_pause(void)
{
    media_pause();
}

int pda_media_resume(void)
{
    if (os_background()) {
        return PDA_E_DENIED;
    }
    return media_resume() ? PDA_OK : PDA_E_NOENT;
}

void pda_media_stop(void)
{
    media_stop();
}

int pda_media_skip(int delta)
{
    return media_skip(delta) ? PDA_OK : PDA_E_NOENT;
}

int pda_media_seek(int32_t ms)
{
    if (ms < 0) {
        return PDA_E_INVAL;
    }
    return media_seek((uint32_t)ms) ? PDA_OK : PDA_E_NOENT;
}

static void copy_tags(pda_media_tags_t *out, const media_tags_t *t)
{
    memset(out, 0, sizeof(*out));
    snprintf(out->title, sizeof(out->title), "%s", t->title);
    snprintf(out->artist, sizeof(out->artist), "%s", t->artist);
    snprintf(out->album, sizeof(out->album), "%s", t->album);
    out->track = t->track;
    out->length_ms = t->length_ms;
    out->format = t->format;
}

int pda_media_status(pda_media_status_t *out)
{
    if (!out) {
        return PDA_E_INVAL;
    }
    memset(out, 0, sizeof(*out));
    out->state = media_state();
    if (out->state == PDA_MEDIA_STOPPED) {
        return PDA_OK;
    }
    out->index = media_index();
    out->count = media_count();
    out->position_ms = (int32_t)media_pos_ms();
    out->length_ms = (int32_t)media_len_ms();
    out->kind = media_kind();
    snprintf(out->name, sizeof(out->name), "%s", media_name(media_index()));
    snprintf(out->owner, sizeof(out->owner), "%s", media_owner());
    copy_tags(&out->tags, media_now());
    return PDA_OK;
}

int pda_media_tags(int kind, const char *name, pda_media_tags_t *out)
{
    char path[HAL_FS_PATH_MAX];
    if (!out || pda_media_path(kind, name, path, sizeof(path)) < 0) {
        return PDA_E_INVAL;
    }
    media_tags_t t;
    int rc = media_tags(path, &t);
    if (rc == -1) {
        return PDA_E_FORMAT;
    }
    if (rc < 0) {
        return PDA_E_NOENT;
    }
    copy_tags(out, &t);
    return PDA_OK;
}

int pda_media_speed(int percent)
{
    if (percent != 0 && (percent < 50 || percent > 200)) {
        return PDA_E_INVAL;
    }
    if (percent) {
        media_set_speed(percent);
    }
    return media_speed();
}

int pda_media_saved_position(int kind, const char *name)
{
    char path[HAL_FS_PATH_MAX];
    if (pda_media_path(kind, name, path, sizeof(path)) < 0) {
        return PDA_E_INVAL;
    }
    int32_t ms = media_saved_ms(path);
    return ms == MEDIA_FINISHED ? PDA_MEDIA_FINISHED : ms < 0 ? PDA_E_NOENT : (int)ms;
}
