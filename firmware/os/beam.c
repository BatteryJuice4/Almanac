/*
 * beam.c — beaming records between Almanacs (see beam.h, docs/beam.md).
 */
#include "os/beam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/bt.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

#define TAG "beam"

#define BEAM_MAGIC "PDA-BEAM 1\n"

static const char *const s_kind_names[BEAM_KINDS] = {"memo", "contact", "event", "todo"};
static const char *const s_kind_titles[BEAM_KINDS] = {"Memo", "Contact", "Event", "To Do"};

static struct {
    const os_app_t *app;
    beam_store_fn store;
} s_recv[BEAM_KINDS];

void beam_register(beam_kind_t kind, const os_app_t *app, beam_store_fn store)
{
    if ((unsigned)kind < BEAM_KINDS) {
        s_recv[kind].app = app;
        s_recv[kind].store = store;
    }
}

/* ---- Format ---------------------------------------------------------------------------- */

/* Header values: one line, no control characters. */
static void clean(char *out, int cap, const char *in)
{
    int n = 0;
    for (; *in && n < cap - 1; in++) {
        out[n++] = (unsigned char)*in < ' ' ? ' ' : *in;
    }
    out[n] = '\0';
}

#define HEADER_ROOM 256 /* the header is under 200 bytes */

/* Writes the body with `fill` at buf + HEADER_ROOM, then the header, then moves the body
 * up behind the header. Returns the beam's length, or -1 if it does not fit. */
static int build_fill(uint8_t *buf, int cap, beam_kind_t kind, const char *title, const char *from,
                      beam_fill_fn fill, void *ctx)
{
    if (cap <= HEADER_ROOM) {
        return -1;
    }
    int len = fill((char *)buf + HEADER_ROOM, cap - HEADER_ROOM, ctx);
    if (len < 0) {
        return -1;
    }
    char t[BEAM_TITLE_MAX + 1], f[BEAM_TITLE_MAX + 1], hdr[HEADER_ROOM];
    clean(t, sizeof(t), title);
    clean(f, sizeof(f), from);
    int h = snprintf(hdr, sizeof(hdr), BEAM_MAGIC "kind: %s\ntitle: %s\nfrom: %s\nlength: %d\n\n",
                     s_kind_names[kind], t, f, len);
    if (h < 0 || h >= HEADER_ROOM) {
        return -1;
    }
    memmove(buf + h, buf + HEADER_ROOM, (size_t)len);
    memcpy(buf, hdr, (size_t)h);
    return h + len;
}

typedef struct {
    const char *body;
    int len;
} plain_t;

static int fill_plain(char *out, int cap, void *ctx)
{
    const plain_t *p = ctx;
    if (p->len > cap) {
        return -1;
    }
    memcpy(out, p->body, (size_t)p->len);
    return p->len;
}

int beam_build(uint8_t *buf, int cap, beam_kind_t kind, const char *title, const char *from,
               const char *body, int len)
{
    plain_t p = {body, len};
    return build_fill(buf, cap, kind, title, from, fill_plain, &p);
}

bool beam_parse(const uint8_t *data, int len, beam_info_t *out)
{
    const char *p = (const char *)data, *end = p + len;
    int ml = (int)strlen(BEAM_MAGIC);
    if (len < ml || memcmp(p, BEAM_MAGIC, (size_t)ml) != 0) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->kind = BEAM_KINDS;
    int length = -1;
    p += ml;
    for (;;) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) {
            return false;
        }
        if (nl == p) { /* blank line: the body follows */
            p++;
            break;
        }
        const char *colon = memchr(p, ':', (size_t)(nl - p));
        if (colon) {
            int kl = (int)(colon - p);
            const char *v = colon + 1;
            while (v < nl && *v == ' ') {
                v++;
            }
            int vl = (int)(nl - v);
            char val[BEAM_TITLE_MAX + 1];
            if (vl > BEAM_TITLE_MAX) {
                vl = BEAM_TITLE_MAX;
            }
            memcpy(val, v, (size_t)vl);
            val[vl] = '\0';
            if (kl == 4 && !memcmp(p, "kind", 4)) {
                for (int k = 0; k < BEAM_KINDS; k++) {
                    if (!strcmp(val, s_kind_names[k])) {
                        out->kind = (beam_kind_t)k;
                    }
                }
            } else if (kl == 5 && !memcmp(p, "title", 5)) {
                snprintf(out->title, sizeof(out->title), "%s", val);
            } else if (kl == 4 && !memcmp(p, "from", 4)) {
                snprintf(out->from, sizeof(out->from), "%s", val);
            } else if (kl == 6 && !memcmp(p, "length", 6)) {
                length = atoi(val);
            } /* other keys: from a newer version; ignored */
        }
        p = nl + 1;
    }
    if (length != (int)(end - p)) {
        return false; /* cut short */
    }
    out->body = p;
    out->len = length;
    return true;
}

/* ---- Sending --------------------------------------------------------------------------- */

enum { ID_TO = 1, ID_LIST, ID_STATUS, ID_SEND, ID_AGAIN, ID_CANCEL };

static hal_bt_dev_t s_devs[HAL_BT_SCAN_MAX];
static const char *s_items[HAL_BT_SCAN_MAX];
static char s_to[64], s_status[48], s_form_title[24];
static ui_list_t s_list = {.items = s_items, .sel = -1};
static ui_widget_t s_w[] = {
    {ID_TO, UI_LABEL, 0, {6, 22, 228, 14}, s_to, NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST, UI_LIST, 0, {6, 40, 228, 146}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_STATUS, UI_LABEL, 0, {6, 194, 228, 14}, s_status, NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE},
    {ID_SEND, UI_BUTTON, 0, {6, 216, 44, 16}, "Send", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_AGAIN, UI_BUTTON, 0, {56, 216, 74, 16}, "Look Again", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {136, 216, 52, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static void list_note(ui_form_t *f);
static ui_form_t s_form = {.title = s_form_title, .widgets = s_w, .count = 6, .draw = list_note};

/* Inside the empty list after a scan: what to check on the other device. */
static void list_note(ui_form_t *f)
{
    (void)f;
    if (s_list.count == 0 && !strcmp(s_status, "No Almanacs found.")) {
        ui_color_t c = ui_role(UI_ROLE_TEXT);
        ui_text_draw(&ui_font_std, 12, 46, "Check that the other Almanac is", c);
        ui_text_draw(&ui_font_std, 12, 60, "nearby, with Bluetooth on.", c);
    }
}

static void scan_done(void)
{
    int n = hal_bt_devices(s_devs, HAL_BT_SCAN_MAX);
    s_list.count = 0;
    for (int i = 0; i < n; i++) {
        if (s_devs[i].pda) { /* scan(true) found only these; keep the check */
            s_devs[s_list.count] = s_devs[i];
            s_items[s_list.count] =
                s_devs[s_list.count].name[0] ? s_devs[s_list.count].name : "(no name)";
            s_list.count++;
        }
    }
    s_list.top = 0;
    s_list.sel = s_list.count > 0 ? 0 : -1;
    if (s_list.count == 0) {
        snprintf(s_status, sizeof(s_status), "No Almanacs found.");
    } else {
        snprintf(s_status, sizeof(s_status), "Pick one and tap Send.");
    }
}

static void sync(void)
{
    int st = hal_bt_state();
    bool idle = st == HAL_BT_READY;
    s_w[3].flags = idle && s_list.sel >= 0 ? 0 : UI_F_DISABLED;
    s_w[4].flags = idle ? 0 : UI_F_DISABLED;
    s_w[5].flags = st == HAL_BT_SENDING ? UI_F_DISABLED : 0;
}

static void redraw(void)
{
    sync();
    ui_form_draw(&s_form);
}

static void start_scan(void)
{
    s_list.count = 0;
    s_list.sel = -1;
    snprintf(s_status, sizeof(s_status), "Looking for Almanacs...");
    hal_bt_scan(true);
}

/* Fills the beam buffer and sends to the selected device. */
static bool send_to(beam_kind_t kind, const char *title, beam_fill_fn fill, void *ctx)
{
    uint8_t *buf = hal_bt_beam_buffer();
    if (!buf) {
        ui_alert(UI_ALERT_ERROR, "Beam", "A beam received just now is waiting. Try again.", "OK");
        return false;
    }
    int n = build_fill(buf, HAL_BT_BEAM_MAX, kind, title, bt_name(), fill, ctx);
    if (n < 0 || !hal_bt_beam_send(&s_devs[s_list.sel], n)) {
        hal_bt_beam_done();
        ui_alert(UI_ALERT_ERROR, "Beam", "Could not start sending.", "OK");
        return false;
    }
    snprintf(s_status, sizeof(s_status), "Sending to %.24s...", s_items[s_list.sel]);
    return true;
}

static const char *send_error(int rc)
{
    switch (rc) {
    case HAL_BT_E_NOT_FOUND:
        return "did not answer. Is it still nearby, with Bluetooth on?";
    case HAL_BT_E_BUSY:
        return "is busy with another beam. Try again in a moment.";
    case HAL_BT_E_TOO_BIG:
        return "cannot take something this big.";
    default:
        return "did not get it. Try again.";
    }
}

bool beam_send(beam_kind_t kind, const char *title, const char *body, int len)
{
    plain_t p = {body, len};
    return beam_send_fill(kind, title, fill_plain, &p);
}

bool beam_send_fill(beam_kind_t kind, const char *title, beam_fill_fn fill, void *ctx)
{
    char msg[120];
    if ((unsigned)kind >= BEAM_KINDS) {
        return false;
    }
    /* Too big? Try it in the beam buffer (free unless a beam is waiting to be answered). */
    uint8_t *trial = hal_bt_beam_buffer();
    if (trial) {
        int n = build_fill(trial, HAL_BT_BEAM_MAX, kind, title, "", fill, ctx);
        hal_bt_beam_done();
        if (n < 0) {
            snprintf(msg, sizeof(msg), "This %s is too big to beam (%d KB at most).",
                     kind == BEAM_TODO ? "item" : s_kind_names[kind], HAL_BT_BEAM_MAX / 1024 - 1);
            ui_alert(UI_ALERT_ERROR, "Beam", msg, "OK");
            return false;
        }
    }
    if (hal_bt_state() == HAL_BT_OFF) {
        if (ui_alert(UI_ALERT_CONFIRM, "Beam", "Bluetooth is off. Turn it on to beam?",
                     "Turn On|Cancel") != 0) {
            return false;
        }
        bt_set_enabled(true);
    }

    snprintf(s_form_title, sizeof(s_form_title), "Beam %s", s_kind_titles[kind]);
    char t[28];
    clean(t, sizeof(t), title[0] ? title : "Untitled");
    snprintf(s_to, sizeof(s_to), "Send \"%s\" to:", t);
    s_list.count = 0;
    s_list.sel = -1;
    s_form.track = -1;
    s_form.focus = 0;
    if (hal_bt_state() == HAL_BT_READY) {
        start_scan();
    } else {
        snprintf(s_status, sizeof(s_status), "Starting Bluetooth...");
    }
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    redraw();

    bool sent = false, done = false;
    evt_t e;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            redraw();
        } else if (e.type == EVT_BT) {
            if (e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_READY && s_list.count == 0 &&
                !strcmp(s_status, "Starting Bluetooth...")) {
                start_scan();
            } else if (e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_OFF) {
                snprintf(s_status, sizeof(s_status), "Bluetooth is off.");
            } else if (e.ctl.id == HAL_BT_EV_SCAN) {
                scan_done();
            } else if (e.ctl.id == HAL_BT_EV_SENT) {
                if (e.ctl.value == HAL_BT_OK) {
                    snprintf(msg, sizeof(msg), "Sent \"%s\" to %.24s.", t, s_items[s_list.sel]);
                    redraw();
                    ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
                    sent = done = true;
                    continue;
                }
                snprintf(msg, sizeof(msg), "%.24s %s", s_items[s_list.sel],
                         send_error(e.ctl.value));
                snprintf(s_status, sizeof(s_status), "Not sent.");
                redraw();
                ui_alert(UI_ALERT_ERROR, "Beam", msg, "OK");
            }
            redraw();
        } else if (ui_form_handle(&s_form, &e)) {
            if (e.type == EVT_LST_SELECT) {
                redraw();
            }
        } else if (e.type == EVT_LST_SELECT) {
            redraw();
        } else if (e.type == EVT_CTL_SELECT) {
            if (e.ctl.id == ID_CANCEL) {
                done = true;
            } else if (e.ctl.id == ID_AGAIN) {
                start_scan();
                redraw();
            } else if (e.ctl.id == ID_SEND && s_list.sel >= 0) {
                send_to(kind, title, fill, ctx);
                redraw();
            }
        }
    }
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    return sent;
}

/* ---- Receiving ------------------------------------------------------------------------- */

static beam_info_t s_in;

/* Between apps: the app that takes this kind saves it. */
static void store_pending(void)
{
    beam_store_fn store = s_recv[s_in.kind].store;
    if (store && store(s_in.body, s_in.len)) {
        LOG_I(TAG, "saved %s \"%s\" from %s", s_kind_names[s_in.kind], s_in.title, s_in.from);
    }
    hal_bt_beam_done();
}

bool beam_handle(const evt_t *e)
{
    if (e->type != EVT_BT || e->ctl.id != HAL_BT_EV_RECEIVED) {
        return false;
    }
    int len = 0;
    const uint8_t *data = hal_bt_beam_received(&len);
    if (!data) {
        return true;
    }
    char msg[160];
    if (!beam_parse(data, len, &s_in)) {
        LOG_W(TAG, "received %d bytes that are not a beam; dropped", len);
        hal_bt_beam_done();
        return true;
    }
    const char *from = s_in.from[0] ? s_in.from : "Another device";
    if (s_in.kind >= BEAM_KINDS || !s_recv[s_in.kind].app) {
        snprintf(msg, sizeof(msg), "%.24s sent something this device cannot receive yet.", from);
        hal_bt_beam_done();
        ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
        return true;
    }
    const os_app_t *app = s_recv[s_in.kind].app;
    snprintf(msg, sizeof(msg), "Accept the %s \"%.28s\" from %.24s into %s?",
             s_in.kind == BEAM_TODO ? "item" : s_kind_names[s_in.kind],
             s_in.title[0] ? s_in.title : "Untitled", from, app->title);
    if (ui_alert(UI_ALERT_CONFIRM, "Beam", msg, "Yes|No") != 0) {
        LOG_I(TAG, "declined %s from %s", s_kind_names[s_in.kind], from);
        hal_bt_beam_done();
        return true;
    }
    if (!hal_fs_mounted("/sd")) {
        hal_bt_beam_done();
        ui_alert(UI_ALERT_ERROR, "Beam", "Insert the memory card to keep it.", "OK");
        return true;
    }
    os_switch_app_after(app, store_pending); /* the running app stops and saves first */
    return true;
}
