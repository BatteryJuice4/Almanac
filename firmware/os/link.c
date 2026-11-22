#include "os/link.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/bt.h"
#include "os/os.h"
#include "ui/form.h"

#define TAG "link"

/* ---- Messages -------------------------------------------------------------------------- */

uint32_t link_crc32(uint32_t crc, const void *data, int len)
{
    const uint8_t *p = data;
    crc = ~crc;
    for (int i = 0; i < len; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static void copy_value(char *dst, int cap, const char *v, int n)
{
    if (n > cap - 1) {
        n = cap - 1;
    }
    memcpy(dst, v, (size_t)n);
    dst[n] = '\0';
}

bool link_parse(const uint8_t *data, int len, link_req_t *out)
{
    memset(out, 0, sizeof(*out));
    out->utc = -1;
    const char *p = (const char *)data, *end = p + len;
    static const char magic[] = "PDA-LINK ";
    if (len < (int)sizeof(magic) || memcmp(p, magic, sizeof(magic) - 1) != 0) {
        return false;
    }
    out->version = atoi(p + sizeof(magic) - 1);
    if (out->version < 1) {
        return false;
    }
    const char *nl = memchr(p, '\n', (size_t)(end - p));
    if (!nl) {
        return false;
    }
    p = nl + 1;
    int length = 0;
    for (;;) {
        nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) {
            return false; /* no blank line */
        }
        int n = (int)(nl - p);
        if (n > 0 && p[n - 1] == '\r') {
            n--;
        }
        if (n == 0) {
            p = nl + 1;
            break;
        }
        const char *colon = memchr(p, ':', (size_t)n);
        if (colon) {
            int kl = (int)(colon - p);
            const char *v = colon + 1;
            while (v < p + n && *v == ' ') {
                v++;
            }
            int vl = (int)(p + n - v);
            char num[24];
            copy_value(num, sizeof(num), v, vl);
#define KEY(k) (kl == (int)sizeof(k) - 1 && !memcmp(p, k, sizeof(k) - 1))
            if (KEY("op")) {
                copy_value(out->op, sizeof(out->op), v, vl);
            } else if (KEY("kind")) {
                copy_value(out->kind, sizeof(out->kind), v, vl);
            } else if (KEY("id")) {
                copy_value(out->id, sizeof(out->id), v, vl);
                out->has_id = true;
            } else if (KEY("rev")) {
                copy_value(out->rev, sizeof(out->rev), v, vl);
            } else if (KEY("client")) {
                copy_value(out->client, sizeof(out->client), v, vl);
            } else if (KEY("app")) {
                copy_value(out->app, sizeof(out->app), v, vl);
            } else if (KEY("title")) {
                copy_value(out->title, sizeof(out->title), v, vl);
            } else if (KEY("utc")) {
                out->utc = strtoll(num, NULL, 10);
            } else if (KEY("from")) {
                out->from = (int32_t)atol(num);
            } else if (KEY("length")) {
                length = atoi(num);
            } /* others: from a newer client; ignored */
#undef KEY
        }
        p = nl + 1;
    }
    if (length < 0 || length != (int)(end - p)) {
        return false;
    }
    out->body = p;
    out->len = length;
    return true;
}

static void put(link_out_t *o, const char *s, int n)
{
    if (o->len + n > o->cap) {
        o->full = true;
        return;
    }
    memcpy(o->buf + o->len, s, (size_t)n);
    o->len += n;
}

static void puts_(link_out_t *o, const char *s)
{
    put(o, s, (int)strlen(s));
}

void link_reply_begin(link_out_t *o, uint8_t *buf, int cap, bool ok)
{
    o->buf = buf;
    o->cap = cap;
    o->len = 0;
    o->full = false;
    puts_(o, "PDA-LINK 1\nstatus: ");
    puts_(o, ok ? "ok\n" : "error\n");
}

void link_reply_header(link_out_t *o, const char *key, const char *value)
{
    puts_(o, key);
    puts_(o, ": ");
    for (const char *c = value; *c; c++) { /* a value is one line */
        put(o, *c == '\n' || *c == '\r' ? " " : c, 1);
    }
    puts_(o, "\n");
}

void link_reply_int(link_out_t *o, const char *key, long long value)
{
    char v[24];
    snprintf(v, sizeof(v), "%lld", value);
    link_reply_header(o, key, v);
}

int link_reply_end(link_out_t *o, const char *body, int len)
{
    if (body && len > 0) {
        char v[16];
        snprintf(v, sizeof(v), "%d", len);
        link_reply_header(o, "length", v);
        puts_(o, "\n");
        if (o->full || o->len + len > o->cap) {
            return -1;
        }
        memmove(o->buf + o->len, body, (size_t)len); /* the body may be in this buffer */
        o->len += len;
    } else {
        puts_(o, "\n");
    }
    return o->full ? -1 : o->len;
}

int link_reply_error(uint8_t *buf, int cap, const char *error, const char *message)
{
    link_out_t o;
    link_reply_begin(&o, buf, cap, false);
    link_reply_header(&o, "error", error);
    if (message) {
        link_reply_header(&o, "message", message);
    }
    link_reply_int(&o, "api", LINK_VERSION);
    return link_reply_end(&o, NULL, 0);
}

/* ---- Notifications --------------------------------------------------------------------- */

static link_note_t s_notes[LINK_NOTES];
static int s_note_n;

int link_note_count(void)
{
    return s_note_n;
}

const link_note_t *link_note(int i)
{
    return i >= 0 && i < s_note_n ? &s_notes[i] : NULL;
}

void link_note_clear(void)
{
    s_note_n = 0;
}

static link_note_t *note_add(void)
{
    if (s_note_n < LINK_NOTES) {
        s_note_n++;
    }
    memmove(&s_notes[1], &s_notes[0], (size_t)(s_note_n - 1) * sizeof(s_notes[0]));
    memset(&s_notes[0], 0, sizeof(s_notes[0]));
    return &s_notes[0];
}

/* Shown once the response is on its way, so the phone is not kept waiting. */
static bool s_show_note;

static void show_note(void)
{
    const link_note_t *n = &s_notes[0];
    char title[40], msg[200];
    snprintf(title, sizeof(title), "%.38s", n->app[0] ? n->app : "Phone");
    if (n->title[0]) {
        snprintf(msg, sizeof(msg), "%.40s: %.150s", n->title, n->text);
    } else {
        snprintf(msg, sizeof(msg), "%.190s", n->text);
    }
    if (strlen(msg) >= 150) { /* the alert holds about this much */
        memcpy(msg + 146, "...", 4);
    }
    ui_alert(UI_ALERT_INFO, title, msg, "OK");
}

/* ---- Sync session ---------------------------------------------------------------------- */

static const os_app_t *s_sync_app;
static link_sync_fn s_sync_fn;
static bool s_sync_waiting;         /* sync-start answered when the screen opens */
static const os_app_t *s_return_to; /* the app open before the session */
static char s_sync_client[LINK_VALUE_MAX];

void link_set_sync_app(const os_app_t *app)
{
    s_sync_app = app;
}

const char *link_sync_client(void)
{
    return s_sync_client;
}

static void reply(int len)
{
    if (len < 0) { /* did not fit */
        int n = 0;
        uint8_t *buf = hal_bt_link_request(&n);
        len = buf ? link_reply_error(buf, HAL_BT_BEAM_MAX, "too-big", NULL) : 0;
    }
    hal_bt_link_reply(len);
}

static void reply_error(const char *error, const char *message)
{
    int len = 0;
    uint8_t *buf = hal_bt_link_request(&len);
    if (buf) {
        reply(link_reply_error(buf, HAL_BT_BEAM_MAX, error, message));
    }
}

void link_sync_open(link_sync_fn fn)
{
    s_sync_fn = fn;
    if (fn && s_sync_waiting) {
        s_sync_waiting = false;
        int len = 0;
        uint8_t *buf = hal_bt_link_request(&len);
        if (buf) {
            link_out_t o;
            link_reply_begin(&o, buf, HAL_BT_BEAM_MAX, true);
            reply(link_reply_end(&o, NULL, 0));
        }
    }
    if (!fn) {
        if (s_sync_waiting) { /* the screen could not open (no card...) */
            s_sync_waiting = false;
            reply_error("no-card", "The PDA could not open its sync screen.");
        }
        s_sync_client[0] = '\0';
    }
}

void link_sync_close_by_user(void)
{
    const os_app_t *back = s_return_to ? s_return_to : os_home();
    s_return_to = NULL;
    os_switch_app(back);
}

/* ---- Requests -------------------------------------------------------------------------- */

static link_req_t s_req;

static int answer_hello(uint8_t *buf)
{
    link_out_t o;
    link_reply_begin(&o, buf, HAL_BT_BEAM_MAX, true);
    link_reply_header(&o, "name", bt_name());
    link_reply_int(&o, "api", LINK_VERSION);
    link_reply_header(&o, "kinds", "memo contact event todo");
    link_reply_int(&o, "time", hal_rtc_get());
    link_reply_header(&o, "sync", s_sync_fn ? "open" : "closed");
    return link_reply_end(&o, NULL, 0);
}

bool link_handle(const evt_t *e)
{
    if (e->type != EVT_BT || e->ctl.id != HAL_BT_EV_LINK) {
        return false;
    }
    int len = 0;
    uint8_t *buf = hal_bt_link_request(&len);
    if (!buf) {
        return true;
    }
    if (!link_parse(buf, len, &s_req)) {
        LOG_W(TAG, "%d bytes that are not a request; refused", len);
        reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "bad-request", NULL));
        return true;
    }
    if (s_req.version > LINK_VERSION) {
        reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "bad-request", "newer protocol"));
        return true;
    }
    const char *op = s_req.op;
    LOG_I(TAG, "request: %s %s %s", op, s_req.kind, s_req.id);

    if (!strcmp(op, "hello")) {
        reply(answer_hello(buf));
    } else if (!strcmp(op, "time")) {
        if (s_req.utc < 946684800LL) { /* before 2000: not a clock */
            reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "bad-request", "utc missing"));
            return true;
        }
        hal_rtc_set(s_req.utc);
        LOG_I(TAG, "clock set from the phone");
        link_out_t o;
        link_reply_begin(&o, buf, HAL_BT_BEAM_MAX, true);
        reply(link_reply_end(&o, NULL, 0));
        evt_post_simple(EVT_REDRAW); /* clocks on screen */
    } else if (!strcmp(op, "notify")) {
        link_note_t *n = note_add();
        snprintf(n->app, sizeof(n->app), "%s", s_req.app);
        snprintf(n->title, sizeof(n->title), "%s", s_req.title);
        int tl = s_req.len < LINK_NOTE_TEXT ? s_req.len : LINK_NOTE_TEXT;
        memcpy(n->text, s_req.body ? s_req.body : "", (size_t)tl);
        n->text[tl] = '\0';
        for (char *c = n->text; *c; c++) {
            *c = (*c == '\r' || *c == '\t') ? ' ' : *c;
        }
        n->time = hal_rtc_get();
        link_out_t o;
        link_reply_begin(&o, buf, HAL_BT_BEAM_MAX, true);
        reply(link_reply_end(&o, NULL, 0));
        s_show_note = true;
    } else if (!strcmp(op, "sync-start")) {
        if (s_sync_fn) {
            link_out_t o;
            link_reply_begin(&o, buf, HAL_BT_BEAM_MAX, true);
            reply(link_reply_end(&o, NULL, 0));
        } else if (!s_sync_app) {
            reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "refused", NULL));
        } else if (!hal_fs_mounted("/sd")) {
            reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "no-card", "Insert the memory card."));
        } else {
            snprintf(s_sync_client, sizeof(s_sync_client), "%s",
                     s_req.client[0] ? s_req.client : "Phone");
            s_sync_waiting = true; /* answered by link_sync_open() */
            const os_app_t *cur = os_current_app();
            s_return_to = cur && cur != s_sync_app ? cur : NULL;
            os_switch_app(s_sync_app);
        }
    } else if (!strcmp(op, "sync-end")) {
        link_out_t o;
        link_reply_begin(&o, buf, HAL_BT_BEAM_MAX, true);
        reply(link_reply_end(&o, NULL, 0));
        if (s_sync_fn) {
            link_sync_close_by_user();
        }
    } else if (!strcmp(op, "list") || !strcmp(op, "get") || !strcmp(op, "put") ||
               !strcmp(op, "delete")) {
        if (!s_sync_fn) {
            reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "no-sync", NULL));
        } else {
            reply(s_sync_fn(&s_req, buf, HAL_BT_BEAM_MAX));
        }
    } else {
        reply(link_reply_error(buf, HAL_BT_BEAM_MAX, "bad-request", "unknown op"));
    }
    if (s_show_note) {
        s_show_note = false;
        show_note();
    }
    return true;
}
