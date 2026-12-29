/*
 * beam.c — beaming records between Almanacs (see beam.h, docs/beam.md).
 */
#include "os/beam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/beam_app.h"
#include "os/bt.h"
#include "os/irbeam.h"
#include "os/nfcbeam.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

#define TAG "beam"

#define BEAM_MAGIC "PDA-BEAM 1\n"

static const char *const s_kind_names[BEAM_KINDS] = {"memo", "contact", "event", "todo", "app"};
static const char *const s_kind_titles[BEAM_KINDS] = {"Memo", "Contact", "Event", "To Do", "App"};

/* An app's header lines ("id: ...\nversion: ...\n"), while one is being sent. */
static char s_extra[2 * BEAM_TITLE_MAX + 24];

static struct {
    const os_app_t *app;
    beam_store_fn store;
} s_recv[BEAM_KINDS];

static const char *s_alert_title = "Beam";

const char *beam_alert_title(void)
{
    return s_alert_title;
}

void beam_set_alert_title(const char *title)
{
    s_alert_title = title ? title : "Beam";
}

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
    int h = snprintf(hdr, sizeof(hdr), BEAM_MAGIC "kind: %s\ntitle: %s\n%sfrom: %s\nlength: %d\n\n",
                     s_kind_names[kind], t, kind == BEAM_APP ? s_extra : "", f, len);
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

static void set_extra(const char *id, const char *version)
{
    char i[BEAM_TITLE_MAX + 1], v[BEAM_TITLE_MAX + 1];
    clean(i, sizeof(i), id);
    clean(v, sizeof(v), version ? version : "");
    snprintf(s_extra, sizeof(s_extra), "id: %s\nversion: %s\n", i, v);
}

int beam_build_app(uint8_t *buf, int cap, const char *id, const char *title, const char *version,
                   const char *from, const char *body, int len)
{
    set_extra(id, version);
    return beam_build(buf, cap, BEAM_APP, title, from, body, len);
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
            } else if (kl == 2 && !memcmp(p, "id", 2)) {
                snprintf(out->id, sizeof(out->id), "%s", val);
            } else if (kl == 7 && !memcmp(p, "version", 7)) {
                snprintf(out->version, sizeof(out->version), "%s", val);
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

#define NFC_LOOK_MS 250 /* how often the dialog looks for an Almanac held to this one */

enum { ID_TO = 1, ID_NFC, ID_LIST, ID_STATUS, ID_SEND, ID_AGAIN, ID_CANCEL };

static hal_bt_dev_t s_devs[HAL_BT_SCAN_MAX];
static const char *s_items[HAL_BT_SCAN_MAX];
static char s_to[64], s_status[48], s_form_title[24];
static char s_dest[HAL_BT_NAME_MAX + 1]; /* who the beam being sent goes to */
static bool s_nfc;                       /* this device has NFC: hold-to-send too */
static bool s_ir;                        /* this device has IrDA: point-to-send too */
static hal_bt_dev_t s_handover;          /* NFC said: send to this one over Bluetooth */
static bool s_handover_wait;             /* ...once Bluetooth is ready */
static ui_list_t s_list = {.items = s_items, .sel = -1};
static ui_widget_t s_w[] = {
    {ID_TO, UI_LABEL, 0, {6, 22, 228, 14}, s_to, NULL, 0, NULL, UI_A_WIDE},
    {ID_NFC, UI_LABEL, 0, {6, 36, 228, 14}, "Hold the devices back to back, or choose one:", NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST, UI_LIST, 0, {6, 40, 228, 146}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_STATUS, UI_LABEL, 0, {6, 194, 228, 14}, s_status, NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE},
    {ID_SEND, UI_BUTTON, 0, {6, 216, 44, 16}, "Send", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_AGAIN, UI_BUTTON, 0, {56, 216, 74, 16}, "Scan Again", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {136, 216, 52, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static void list_note(ui_form_t *f);
static ui_form_t s_form = {.title = s_form_title, .widgets = s_w, .count = 7, .draw = list_note};

/* Inside the empty list: what to do. */
static void list_note(ui_form_t *f)
{
    (void)f;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    int y = s_w[2].r.y + 6;
    if (s_list.count == 0 && !strcmp(s_status, "No Almanacs found.")) {
        ui_draw_text_para(&ui_font_std, ui_rect(12, y, s_w[2].r.w - 16, 42),
                          "Make sure the other Almanac is nearby, with Bluetooth on.", c, false);
    } else if (s_list.count == 0 && hal_bt_state() == HAL_BT_OFF) {
        ui_draw_text_para(&ui_font_std, ui_rect(12, y, s_w[2].r.w - 16, 42),
                          "Bluetooth is off. Tap Turn On Bluetooth to find Almanacs farther away.", c,
                          false);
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
                s_devs[s_list.count].name[0] ? s_devs[s_list.count].name : "(Unnamed)";
            s_list.count++;
        }
    }
    s_list.top = 0;
    s_list.sel = s_list.count > 0 ? 0 : -1;
    if (s_list.count == 0) {
        snprintf(s_status, sizeof(s_status), "No Almanacs found.");
    } else {
        snprintf(s_status, sizeof(s_status), "%s", tr("Pick one and tap Send."));
    }
}

static void sync(void)
{
    int st = hal_bt_state();
    bool idle = st == HAL_BT_READY && !s_handover_wait;
    s_w[4].flags = idle && s_list.sel >= 0 ? 0 : UI_F_DISABLED;
    s_w[5].text = st == HAL_BT_OFF ? "Turn On Bluetooth" : "Scan Again";
    s_w[5].r.w = st == HAL_BT_OFF ? 84 : 74;
    s_w[5].flags = idle || st == HAL_BT_OFF ? 0 : UI_F_DISABLED;
    s_w[6].r.x = (int16_t)(s_w[5].r.x + s_w[5].r.w + 6);
    s_w[6].flags = st == HAL_BT_SENDING ? UI_F_DISABLED : 0;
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

/* Fills the beam buffer and sends it over Bluetooth to `to`. */
static bool send_to(const hal_bt_dev_t *to, beam_kind_t kind, const char *title, beam_fill_fn fill,
                    void *ctx)
{
    uint8_t *buf = hal_bt_beam_buffer();
    if (!buf) {
        ui_alert(UI_ALERT_ERROR, "Beam", "An incoming item is waiting. Try again.", "OK");
        return false;
    }
    int n = build_fill(buf, HAL_BT_BEAM_MAX, kind, title, bt_name(), fill, ctx);
    if (n < 0 || !hal_bt_beam_send(to, n)) {
        hal_bt_beam_done();
        ui_alert(UI_ALERT_ERROR, "Beam", "Couldn't start sending.", "OK");
        return false;
    }
    snprintf(s_dest, sizeof(s_dest), "%s", to->name[0] ? to->name : "the other Almanac");
    snprintf(s_status, sizeof(s_status), "Sending to %.24s...", s_dest);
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

/* Starts looking for an Almanac in front of this one (infrared). */
static bool ir_start(beam_kind_t kind, const char *title, beam_fill_fn fill, void *ctx)
{
    uint8_t *buf = irbeam_buffer();
    if (!buf) {
        return false; /* a beam received over IR is waiting to be answered */
    }
    int n = build_fill(buf, HAL_IRDA_BEAM_MAX, kind, title, bt_name(), fill, ctx);
    return n > 0 && irbeam_send(n);
}

/* News from the infrared link. True when the dialog is finished. */
static bool ir_news(beam_kind_t kind, const char *title, beam_fill_fn fill, void *ctx,
                    const char *t, bool *sent)
{
    char msg[120];
    switch (irbeam_result()) {
    case IRL_PEER:
        snprintf(s_status, sizeof(s_status), "Sending to %.24s...", irbeam_peer());
        redraw();
        return false;
    case IRL_SENT:
        snprintf(msg, sizeof(msg), "Sent \"%s\" to %.24s.", t, irbeam_peer());
        ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
        *sent = true;
        return true;
    case IRL_BUSY:
        snprintf(msg, sizeof(msg), "%.24s %s",
                 irbeam_peer()[0] ? irbeam_peer() : "The other Almanac", send_error(HAL_BT_E_BUSY));
        ui_alert(UI_ALERT_ERROR, "Beam", msg, "OK");
        s_ir = false; /* it would only say so again: Bluetooth or NFC from here */
        s_status[0] = '\0';
        redraw();
        return false;
    case IRL_TOO_BIG:
        snprintf(msg, sizeof(msg), "%.24s %s", irbeam_peer(), send_error(HAL_BT_E_TOO_BIG));
        ui_alert(UI_ALERT_ERROR, "Beam", msg, "OK");
        s_ir = false;
        s_status[0] = '\0';
        redraw();
        return false;
    case IRL_FAILED:
        snprintf(s_status, sizeof(s_status), "Lost it. Keep them pointed at each other.");
        redraw();
        ir_start(kind, title, fill, ctx); /* look again */
        return false;
    default:
        return false;
    }
}

/* One look for an Almanac held to this one (NFC). True when the dialog is finished. */
static bool nfc_look(beam_kind_t kind, const char *title, beam_fill_fn fill, void *ctx, const char *t,
                     bool *sent)
{
    char msg[120];
    if (s_handover_wait || hal_bt_state() == HAL_BT_SENDING) {
        return false;
    }
    uint8_t *buf = hal_bt_beam_buffer();
    if (!buf) {
        return false; /* a received beam is waiting to be answered */
    }
    int n = build_fill(buf, HAL_BT_BEAM_MAX, kind, title, bt_name(), fill, ctx);
    hal_bt_dev_t peer;
    int rc = n < 0 ? NFCB_FAILED : nfcbeam_send(buf, n, &peer);
    hal_bt_beam_done();
    switch (rc) {
    case NFCB_SENT:
        snprintf(msg, sizeof(msg), "Sent \"%s\" to %.24s.", t, peer.name);
        ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
        *sent = true;
        return true;
    case NFCB_HANDOVER:
        s_handover = peer;
        if (hal_bt_state() == HAL_BT_READY) {
            send_to(&s_handover, kind, title, fill, ctx);
        } else {
            s_handover_wait = true;
            snprintf(s_dest, sizeof(s_dest), "%s", peer.name);
            snprintf(s_status, sizeof(s_status), "Too big for NFC: starting Bluetooth...");
            if (hal_bt_state() == HAL_BT_OFF) {
                bt_set_enabled(true);
            }
        }
        redraw();
        return false;
    case NFCB_NO_BT:
        snprintf(msg, sizeof(msg), "This is too big for NFC. Turn on Bluetooth on %.24s and try again.",
                 peer.name);
        ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
        return false;
    case NFCB_LOST:
        snprintf(s_status, sizeof(s_status), "Hold them still...");
        ui_form_draw_widget(&s_form, ID_STATUS);
        return false;
    case NFCB_NOT_ALMANAC:
        snprintf(s_status, sizeof(s_status), "That is not an Almanac.");
        ui_form_draw_widget(&s_form, ID_STATUS);
        return false;
    default:
        return false;
    }
}

bool beam_send(beam_kind_t kind, const char *title, const char *body, int len)
{
    plain_t p = {body, len};
    return beam_send_fill(kind, title, fill_plain, &p);
}

bool beam_send_app(const char *id, const char *title, const char *version, beam_fill_fn fill,
                   void *ctx)
{
    set_extra(id, version);
    return beam_send_fill(BEAM_APP, title, fill, ctx);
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
    s_nfc = hal_nfc_present();
    s_ir = irbeam_present();
    if (!s_nfc && !s_ir && hal_bt_state() == HAL_BT_OFF) {
        if (ui_alert(UI_ALERT_CONFIRM, "Beam", "Bluetooth is off. Turn it on to send?",
                     "Turn On|Cancel") != 0) {
            return false;
        }
        bt_set_enabled(true);
    }

    snprintf(s_form_title, sizeof(s_form_title), "Beam %s", s_kind_titles[kind]);
    char t[28];
    clean(t, sizeof(t), title[0] ? title : "Untitled");
    bool hint = s_nfc || s_ir;
    snprintf(s_to, sizeof(s_to), "Send \"%s\"%s", t, hint ? "." : " to:");
    s_w[1].text = s_nfc && s_ir ? "Point at it, touch backs, or choose:"
                  : s_ir        ? "Point at the other device, or choose one:"
                                : "Hold the devices back to back, or choose one:";
    s_w[1].flags = hint ? 0 : UI_F_HIDDEN;
    s_w[2].r.y = (int16_t)(hint ? 54 : 40);
    s_w[2].r.h = (int16_t)(hint ? 132 : 146);
    s_list.count = 0;
    s_list.sel = -1;
    s_handover_wait = false;
    s_status[0] = '\0';
    s_form.track = -1;
    s_form.focus = 0;
    if (hal_bt_state() == HAL_BT_READY) {
        start_scan();
    } else if (hal_bt_state() != HAL_BT_OFF) {
        snprintf(s_status, sizeof(s_status), "Starting Bluetooth...");
    }
    if (s_nfc) {
        nfcbeam_pause(); /* this device reads now, instead of waiting to be written */
    }
    if (s_ir && !ir_start(kind, title, fill, ctx)) {
        s_ir = false;
    }
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    redraw();

    bool sent = false, done = false;
    uint64_t nfc_next = hal_time_ms();
    evt_t e;
    for (;;) {
        int32_t wait = -1;
        if (s_nfc) {
            uint64_t now = hal_time_ms();
            wait = nfc_next > now ? (int32_t)(nfc_next - now) : 0;
        }
        int ir_due = s_ir ? irbeam_due_ms() : -1;
        if (ir_due >= 0 && (wait < 0 || ir_due < wait)) {
            wait = ir_due;
        }
        if (done || !ui_modal_get(&e, wait)) {
            break;
        }
        if (e.type == EVT_NIL || e.type == EVT_IRDA) {
            if (s_ir) {
                if (e.type == EVT_NIL) {
                    irbeam_tick();
                }
                done = ir_news(kind, title, fill, ctx, t, &sent);
            }
            if (!done && e.type == EVT_NIL && s_nfc && hal_time_ms() >= nfc_next) {
                nfc_next = hal_time_ms() + NFC_LOOK_MS;
                done = !irbeam_sending() && nfc_look(kind, title, fill, ctx, t, &sent);
            }
        } else if (e.type == EVT_REDRAW) {
            redraw();
        } else if (e.type == EVT_BT) {
            if (e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_READY && s_handover_wait) {
                s_handover_wait = false;
                send_to(&s_handover, kind, title, fill, ctx);
            } else if (e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_READY && s_list.count == 0 &&
                       !strcmp(s_status, "Starting Bluetooth...")) {
                start_scan();
            } else if (e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_OFF) {
                snprintf(s_status, sizeof(s_status), "Bluetooth is off.");
            } else if (e.ctl.id == HAL_BT_EV_SCAN) {
                scan_done();
            } else if (e.ctl.id == HAL_BT_EV_SENT) {
                if (e.ctl.value == HAL_BT_OK) {
                    snprintf(msg, sizeof(msg), "Sent \"%s\" to %.24s.", t, s_dest);
                    redraw();
                    ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
                    sent = done = true;
                    continue;
                }
                snprintf(msg, sizeof(msg), "%.24s %s", s_dest, send_error(e.ctl.value));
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
            } else if (e.ctl.id == ID_AGAIN && hal_bt_state() == HAL_BT_OFF) {
                bt_set_enabled(true);
                snprintf(s_status, sizeof(s_status), "Starting Bluetooth...");
                redraw();
            } else if (e.ctl.id == ID_AGAIN) {
                start_scan();
                redraw();
            } else if (e.ctl.id == ID_SEND && s_list.sel >= 0) {
                irbeam_cancel(); /* one way at a time */
                s_ir = false;
                send_to(&s_devs[s_list.sel], kind, title, fill, ctx);
                redraw();
            }
        }
    }
    if (s_nfc) {
        nfcbeam_resume();
    }
    irbeam_cancel();
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    return sent;
}

/* ---- Receiving ------------------------------------------------------------------------- */

static beam_info_t s_in;
static void (*s_in_done)(void);
static bool s_in_open; /* an offer is under way (beam_offer_open) */

const beam_info_t *beam_incoming(void)
{
    return &s_in;
}

bool beam_offer_open(void)
{
    return s_in_open;
}

static void answered(void)
{
    void (*done)(void) = s_in_done;
    s_in_done = NULL;
    s_in_open = false;
    if (done) {
        done();
    }
}

/* Between apps: the app that takes this kind saves it. */
static void store_pending(void)
{
    beam_store_fn store = s_recv[s_in.kind].store;
    if (store && store(s_in.body, s_in.len)) {
        LOG_I(TAG, "saved %s \"%s\" from %s", s_kind_names[s_in.kind], s_in.title, s_in.from);
    }
    answered();
}

void beam_offer(const uint8_t *data, int len, void (*done)(void))
{
    char msg[160];
    if (s_in_open) {
        /* Its alert would be nested in the open one and share s_in: turn it away. */
        LOG_W(TAG, "a beam arrived while another is being offered; turned away");
        if (done) {
            done();
        }
        return;
    }
    s_in_open = true;
    s_in_done = done;
    if (!beam_parse(data, len, &s_in)) {
        LOG_W(TAG, "received %d bytes that are not a beam; dropped", len);
        answered();
        return;
    }
    const char *from = s_in.from[0] ? s_in.from : "Another device";
    if (s_in.kind >= BEAM_KINDS || !s_recv[s_in.kind].app) {
        snprintf(msg, sizeof(msg), "%.24s sent something this device cannot receive yet.", from);
        answered();
        ui_alert(UI_ALERT_INFO, "Beam", msg, "OK");
        return;
    }
    if (s_in.kind == BEAM_APP && !beam_app_check(s_in.body, s_in.len)) {
        snprintf(msg, sizeof(msg), "%.24s sent an app that is damaged; it was not kept.", from);
        answered();
        ui_alert(UI_ALERT_ERROR, "Beam", msg, "OK");
        return;
    }
    const os_app_t *app = s_recv[s_in.kind].app;
    if (s_in.kind == BEAM_APP) {
        beam_app_question(&s_in, from, msg, sizeof(msg));
    } else {
        snprintf(msg, sizeof(msg), "Accept the %s \"%.28s\" from %.24s into %s?",
                 s_in.kind == BEAM_TODO ? "item" : s_kind_names[s_in.kind],
                 s_in.title[0] ? s_in.title : "Untitled", from, app->title);
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Beam", msg, "Yes|No") != 0) {
        LOG_I(TAG, "declined %s from %s", s_kind_names[s_in.kind], from);
        answered();
        return;
    }
    if (!hal_fs_mounted("/sd")) {
        answered();
        ui_alert(UI_ALERT_ERROR, "Beam", "Insert an SD card to save it.", "OK");
        return;
    }
    os_switch_app_after(app, store_pending); /* the running app stops and saves first */
}

bool beam_handle(const evt_t *e)
{
    if (e->type != EVT_BT || e->ctl.id != HAL_BT_EV_RECEIVED) {
        return false;
    }
    int len = 0;
    const uint8_t *data = hal_bt_beam_received(&len);
    if (data) {
        beam_offer(data, len, hal_bt_beam_done);
    }
    return true;
}
