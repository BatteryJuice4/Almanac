/*
 * notify.c — the notification list (notify.h). The entries live in PSRAM (the tail of
 * hal_clip_area) and are written to NOTIFY_FILE after every change: changes are rare (a
 * text, an alarm), and the file is what survives turning off.
 */
#include "os/notify.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"

#define TAG      "notify"
#define FILE_MAX (NOTIFY_MAX * 320)

static notify_t *s_list; /* NOTIFY_MAX, in PSRAM; NULL without it */
static int s_n;

_Static_assert(HAL_CLIP_AREA_BYTES - HAL_CLIP_NOTIFY_AT >= NOTIFY_MAX * sizeof(notify_t),
               "the notification list must fit its part of the clip area");

static bool area(void)
{
    if (!s_list) {
        size_t size = 0;
        char *a = hal_clip_area(&size);
        if (size >= HAL_CLIP_AREA_BYTES) {
            s_list = (notify_t *)(void *)(a + HAL_CLIP_NOTIFY_AT);
        }
    }
    return s_list != NULL;
}

static void save(void)
{
    fs_writer_t w;
    if (fs_writer_open(&w, NOTIFY_FILE) != 0) {
        LOG_W(TAG, "%s could not be written", NOTIFY_FILE);
        return;
    }
    fs_writer_puts(&w, "{\"notifications\":[");
    for (int i = 0; i < s_n; i++) {
        const notify_t *n = &s_list[i];
        fs_writer_printf(&w, "%s\n {\"when\":%lld,\"app\":", i ? "," : "", (long long)n->when);
        json_write_str(&w, n->app);
        fs_writer_puts(&w, ",\"title\":");
        json_write_str(&w, n->title);
        fs_writer_puts(&w, ",\"text\":");
        json_write_str(&w, n->text);
        fs_writer_puts(&w, n->seen ? ",\"seen\":true}" : "}");
    }
    fs_writer_puts(&w, "]}\n");
    fs_writer_commit(&w);
}

static void changed(void)
{
    save();
    evt_post_simple(EVT_NOTIFY); /* the silkscreen's mark */
}

void notify_init(void)
{
    s_n = 0;
    if (!area()) {
        return;
    }
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc(FILE_MAX);
    int len = text ? fs_read_file(NOTIFY_FILE, text, FILE_MAX) : -1;
    if (len > 0) {
        json_t j;
        char key[16];
        json_init(&j, text, (size_t)len);
        if (json_obj_begin(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (strcmp(key, "notifications") || !json_arr_begin(&j)) {
                    json_skip(&j);
                    continue;
                }
                while (json_arr_next(&j) && json_obj_begin(&j)) {
                    notify_t e;
                    memset(&e, 0, sizeof(e));
                    while (json_obj_key(&j, key, sizeof(key))) {
                        int32_t v;
                        if (!strcmp(key, "when") && json_get_int(&j, &v)) {
                            e.when = v;
                        } else if (!strcmp(key, "app")) {
                            json_get_str(&j, e.app, sizeof(e.app));
                        } else if (!strcmp(key, "title")) {
                            json_get_str(&j, e.title, sizeof(e.title));
                        } else if (!strcmp(key, "text")) {
                            json_get_str(&j, e.text, sizeof(e.text));
                        } else if (!strcmp(key, "seen")) {
                            json_get_bool(&j, &e.seen);
                        } else {
                            json_skip(&j);
                        }
                    }
                    if (s_n < NOTIFY_MAX && (e.title[0] || e.text[0])) {
                        s_list[s_n++] = e;
                    }
                }
            }
        }
        if (j.err) {
            LOG_W(TAG, "%s is damaged: %d read", NOTIFY_FILE, s_n);
        }
    }
    os_app_heap_release(mark);
}

void notify_post(const char *app, const char *title, const char *text)
{
    if (!area()) {
        return;
    }
    if (s_n == NOTIFY_MAX) {
        s_n--; /* the oldest goes */
    }
    memmove(&s_list[1], &s_list[0], sizeof(s_list[0]) * (size_t)s_n);
    notify_t *n = &s_list[0];
    memset(n, 0, sizeof(*n));
    n->when = hal_rtc_get();
    snprintf(n->app, sizeof(n->app), "%s", app ? app : "");
    snprintf(n->title, sizeof(n->title), "%s", title ? title : "");
    snprintf(n->text, sizeof(n->text), "%s", text ? text : "");
    for (char *p = n->text; *p; p++) {
        *p = *p == '\n' ? ' ' : *p; /* one line in the list */
    }
    s_n++;
    LOG_I(TAG, "%s: %s", n->app, n->title);
    changed();
}

int notify_count(void)
{
    return s_n;
}

int notify_unseen(void)
{
    int k = 0;
    for (int i = 0; i < s_n; i++) {
        k += !s_list[i].seen;
    }
    return k;
}

const notify_t *notify_get(int i)
{
    return i >= 0 && i < s_n ? &s_list[i] : NULL;
}

void notify_remove(int i)
{
    if (i < 0 || i >= s_n) {
        return;
    }
    memmove(&s_list[i], &s_list[i + 1], sizeof(s_list[0]) * (size_t)(s_n - i - 1));
    s_n--;
    changed();
}

void notify_clear(void)
{
    if (s_n) {
        s_n = 0;
        changed();
    }
}

void notify_clear_app(const char *app)
{
    int k = 0;
    for (int i = 0; i < s_n; i++) {
        if (strcmp(s_list[i].app, app)) {
            s_list[k++] = s_list[i];
        }
    }
    if (k != s_n) {
        s_n = k;
        changed();
    }
}

void notify_seen(void)
{
    bool any = false;
    for (int i = 0; i < s_n; i++) {
        any = any || !s_list[i].seen;
        s_list[i].seen = true;
    }
    if (any) {
        changed();
    }
}
