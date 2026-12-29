/*
 * scan_dlg.c — reading one code with the camera, for any app (scan_dlg.h; pda_scan_code).
 *
 * An alert-style box over the app area: the viewfinder (4:3, dithered by the camera, with
 * aiming corners), a status line and Cancel. The camera is kept on (part_keep_on) while the
 * box is open, if it was not on already; its session (os/camera.c) runs on the memory the caller lends. Codes of kinds
 * not asked for are passed over with a word in the status line. Keys: Back or the left soft
 * key cancel; OK does the same as Cancel's button, the only one. Untested on hardware.
 */
#include "os/scan_dlg.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/camera.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"

#define TAG      "scan"
#define MARGIN   2
#define TITLE_H  17
#define BTN_H    18
#define VIEW_MAX 200 /* the viewfinder's width at most (150 high) */

enum { ID_VIEW = 1, ID_STATUS, ID_CANCEL };

static struct {
    bool open;     /* a camera session */
    int kinds;
    int got;       /* the kind read (0 none yet) */
    char *out;
    int cap;
    char status[64];
    void *mem;
    size_t mem_cap;
    ui_form_t *f;
} s;

static int view_w(void)
{
    int w = ui_fb_width() - 2 * MARGIN - 16;
    return w > VIEW_MAX ? VIEW_MAX : w;
}

size_t scan_dlg_mem_size(void)
{
    int w = view_w();
    return camera_mem_size(w, w * 3 / 4);
}

int scan_dlg_camera(void)
{
    return part_src(PDA_FEAT_CAMERA) != PDA_HERE_NO;
}

static void view_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    int fw = 0, fh = 0;
    const uint8_t *bits = s.open ? camera_frame(&fw, &fh) : NULL;
    if (bits && fw == r.w && fh == r.h) {
        ui_fb_fill_rect(r.x, r.y, r.w, r.h, UI_WHITE);
        ui_fb_bitmap(r.x, r.y, bits, fw, fh, (fw + 7) / 8, UI_BLACK);
        /* aiming corners, black edged in white; wide for a barcode, square for a QR code */
        int m = r.h / 6, l = r.h / 7;
        int ah = r.h - 2 * m, aw = s.kinds == SCAN_QR ? ah : r.w - 2 * m;
        int x0 = r.x + (r.w - aw) / 2, y0 = r.y + m;
        for (int pass = 0; pass < 2; pass++) {
            ui_color_t c = pass ? UI_BLACK : UI_WHITE;
            int t = pass ? 3 : 5, o = pass ? 0 : 1;
            for (int cx = 0; cx < 2; cx++) {
                for (int cy = 0; cy < 2; cy++) {
                    int x = cx ? x0 + aw - l - o : x0 - o;
                    int y = cy ? y0 + ah - t + o : y0 - o;
                    ui_fb_fill_rect(x, y, l + 2 * o, t, c);
                    x = cx ? x0 + aw - t + o : x0 - o;
                    y = cy ? y0 + ah - l - o : y0 - o;
                    ui_fb_fill_rect(x, y, t, l + 2 * o, c);
                }
            }
        }
        return;
    }
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FRAME));
    ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + r.h / 2 - 7, r.w, 14),
                          tr(camera_ready() ? "Waiting for the picture..." : "Starting the camera..."),
                          ui_role(UI_ROLE_TEXT));
}

static ui_gadget_t s_view_g = {view_draw, NULL};

static void set_status(const char *t)
{
    snprintf(s.status, sizeof(s.status), "%s", t);
    if (s.f) {
        ui_form_set_text(s.f, ID_STATUS, s.status);
    }
}

static void idle_status(void)
{
    set_status(tr(s.kinds == SCAN_QR        ? "Point the camera at a code."
                  : s.kinds == SCAN_PRODUCT ? "Point the camera at a barcode."
                                            : "Point the camera at a QR code or barcode."));
}

static void listener(camera_ev_t ev)
{
    switch (ev) {
    case CAMERA_EV_INFO:
        if (s.f) {
            ui_rect_t r = s.f->widgets[0].r;
            camera_preview(r.w, r.h);
        }
        camera_scan(true);
        idle_status();
        break;
    case CAMERA_EV_FRAME:
        if (s.f) {
            ui_form_draw_widget(s.f, ID_VIEW);
        }
        break;
    case CAMERA_EV_CODE: {
        int n, sym;
        const char *text = camera_code(&n, &sym);
        bool product = sym == CAM_SYM_EAN13 || sym == CAM_SYM_EAN8;
        bool want = s.kinds == 0 || (product && (s.kinds & SCAN_PRODUCT)) ||
                    (sym == CAM_SYM_QR && (s.kinds & SCAN_QR));
        if (!want) {
            set_status(tr(product ? "That's a barcode. Scan a QR code." : "That's a QR code. Scan a barcode."));
            break;
        }
        if (n < 0 || sym <= 0) {
            break;
        }
        int k = n < s.cap - 1 ? n : s.cap - 1;
        if (k > 0) {
            memcpy(s.out, text, (size_t)k);
        }
        if (s.cap > 0) {
            s.out[k > 0 ? k : 0] = '\0';
        }
        s.got = sym;
        break;
    }
    case CAMERA_EV_ERROR: {
        char b[64];
        snprintf(b, sizeof(b), "%s", camera_error());
        set_status(b);
        break;
    }
    default:
        break;
    }
}

/* Starts or ends the session as the camera comes and goes. */
static void camera_changed(void)
{
    bool ready = part_powered(PDA_FEAT_CAMERA);
    if (ready && !s.open) {
        camera_open(s.mem, s.mem_cap, listener);
        s.open = true;
    } else if (!ready && s.open) {
        camera_close();
        s.open = false;
    }
    if (s.f) {
        ui_form_draw_widget(s.f, ID_VIEW);
    }
}

int scan_dlg_run(const char *title, int kinds, char *out, int cap, void *mem, size_t mem_cap)
{
    if (!scan_dlg_camera() || !mem || mem_cap < scan_dlg_mem_size() || !out || cap <= 0) {
        return 0;
    }
    memset(&s, 0, sizeof(s));
    s.kinds = kinds & (SCAN_QR | SCAN_PRODUCT);
    s.out = out;
    s.cap = cap;
    s.mem = mem;
    s.mem_cap = mem_cap;
    out[0] = '\0';

    int vw = view_w(), vh = vw * 3 / 4;
    int h = TITLE_H + 6 + vh + 4 + 14 + 6 + BTN_H + 8;
    int ah = ui_app_height();
    if (h > ah - 2 * MARGIN) { /* a short app area: a smaller viewfinder */
        vh = ah - 2 * MARGIN - (h - vh);
        vw = vh * 4 / 3;
        h = ah - 2 * MARGIN;
    }
    ui_rect_t r = {MARGIN, (int16_t)(ah - MARGIN - h), (int16_t)(ui_fb_width() - 2 * MARGIN), (int16_t)h};
    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + TITLE_H, r.w - 4, r.h - TITLE_H - 2, ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, TITLE_H),
                          title && title[0] ? title : tr("Scan"), ui_role(UI_ROLE_TITLE_TEXT));
    int vy = r.y + TITLE_H + 6;
    int by = r.y + r.h - 8 - BTN_H;
    const char *cancel = tr("Cancel");
    int cw = ui_text_width(&ui_font_std, cancel) + 16;
    ui_widget_t w[3] = {
        {.id = ID_VIEW, .kind = UI_GADGET, .r = ui_rect(r.x + (r.w - vw) / 2, vy, vw, vh), .data = &s_view_g},
        {.id = ID_STATUS, .kind = UI_LABEL, .r = ui_rect(r.x + 8, vy + vh + 4, r.w - 16, 14), .text = s.status},
        {.id = ID_CANCEL, .kind = UI_BUTTON, .r = ui_rect(r.x + 8, by, cw, BTN_H), .text = cancel,
         .style = UI_S_BUTTON_DEFAULT},
    };
    ui_form_t f = {.widgets = w, .count = 3, .track = -1};
    s.f = &f;
    idle_status();
    for (int i = 0; i < 3; i++) {
        ui_widget_draw(&f, &w[i], false);
    }
    static const ui_soft_t soft = {"Cancel", "", ""};
    ui_soft_set(&soft);
    LOG_I(TAG, "scanning (kinds %d)", s.kinds);
    /* kept on for the dialog, unless something else has it on already (a module has one
     * switch for all its parts: switching it off after would cut that off) */
    bool was_on = part_powered(PDA_FEAT_CAMERA);
    if (!was_on) {
        part_keep_on(PDA_FEAT_CAMERA, true);
    }
    camera_changed();

    evt_t e;
    while (!s.got && ui_modal_get(&e, -1)) {
        if (part_news(&e)) {
            if (e.ctl.id == EXP_EV_READY || e.ctl.id == EXP_EV_REMOVED) {
                camera_changed();
                if (!scan_dlg_camera()) {
                    break; /* the camera module was taken out */
                }
            } else if (e.ctl.id == HAL_EXP_EV_UART && s.open) {
                camera_handle(&e);
            }
            continue;
        }
        if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_SOFT1 || e.key.code == KEY_BACK)) {
            break;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_CANCEL) {
            break;
        }
    }
    if (s.open) {
        camera_close();
        s.open = false;
    }
    if (!was_on) {
        part_keep_on(PDA_FEAT_CAMERA, false);
    }
    ui_soft_set(NULL);
    ui_form_closed(&f);
    s.f = NULL;
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    LOG_I(TAG, s.got ? "read a code (kind %d)" : "cancelled", s.got);
    return s.got;
}
