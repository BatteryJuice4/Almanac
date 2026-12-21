/*
 * cam_app — Camera: the camera module's app (docs/camera.md). Opens when the module is
 * plugged in (its ID names "camera").
 *
 * Photo mode: the viewfinder (1 bit per pixel, dithered by the module) and Take, which
 * saves a JPEG to PDA/photos/YYYY-MM-DD_HHMMSS.jpg. Scan mode: codes the module decodes
 * are offered by os/qr_act.c (docs/qr.md); the parts of a multi-part ALMANAC: code are
 * collected first ("2 of 3 read"). A product barcode shows its number, to copy.
 *
 * All memory is on the app heap. Settings: "cam.size" (0 large, 1 medium, 2 small).
 */
#include "apps/camera/cam_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/camera.h"
#include "os/cfg.h"
#include "os/crc32.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/qr.h"
#include "os/qr_act.h"
#include "os/torch.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/phonebar.h"
#include "pda.h"

#define TAG        "camera"
#define PHOTOS_DIR "/sd/PDA/photos"
#define VIEW_Y     16
#define QUALITY    85

enum { ID_VIEW = 1, ID_PHOTO, ID_SCAN, ID_TAKE, ID_PHOTOS, ID_STATUS };
enum { CMD_SIZE = 1, CMD_ABOUT, CMD_PHOTOS, CMD_FLASH };

static void view_draw(ui_widget_t *w);
static ui_gadget_t s_view_g = {view_draw, NULL};

static ui_widget_t s_w0[] = {
    {ID_VIEW, UI_GADGET, 0, {0, VIEW_Y, 240, 180}, NULL, NULL, 0, &s_view_g, 0},
    {ID_PHOTO, UI_PUSH, UI_F_ON, {4, 200, 42, 16}, "Photo", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_SCAN, UI_PUSH, 0, {48, 200, 38, 16}, "Scan", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_TAKE, UI_BUTTON, 0, {96, 199, 48, 18}, "Take", &ui_font_bold, 0, NULL,
     UI_A_BOTTOM | UI_A_HCENTER},
    {ID_PHOTOS, UI_BUTTON, 0, {182, 200, 54, 16}, "Photos", NULL, 0, NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
    {ID_STATUS, UI_LABEL, 0, {4, 222, 232, 14}, "", NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE},
};
#define WN (int)(sizeof(s_w0) / sizeof(s_w0[0]))

/* With a flashlight (os/torch.h), Flash: On or Off comes after Photo Size (setting camera.flash). */
static ui_menu_item_t s_opt_items[] = {
    {CMD_PHOTOS, "Photos", 0}, {CMD_SIZE, "Photo Size...", 0}, {0, NULL, 0},
    {CMD_ABOUT, "About Camera", 0}, {0, NULL, 0}};
static ui_menu_t s_menus[] = {{"Options", s_opt_items, 4}};

static void flash_item(void)
{
    if (!torch_present()) {
        return;
    }
    s_opt_items[2] = (ui_menu_item_t){CMD_FLASH, cfg_get_bool("camera.flash", false) ? "Flash: On" : "Flash: Off", 0};
    s_opt_items[3] = (ui_menu_item_t){0, NULL, 0};
    s_opt_items[4] = (ui_menu_item_t){CMD_ABOUT, "About Camera", 0};
    s_menus[0].count = 5;
}
static const ui_menubar_t s_menubar = {s_menus, 1};

static const struct {
    const char *name;
    int w, h;
} s_sizes[] = {{"Large (1600 x 1200)", 1600, 1200},
               {"Medium (1024 x 768)", 1024, 768},
               {"Small (640 x 480)", 640, 480}};

typedef struct {
    ui_widget_t w[WN];
    ui_form_t form;
    void *cam_mem;
    size_t cam_cap;
    bool open;     /* a session with the module */
    int src; /* where it comes from (PDA_HERE_*) */
    bool scanning;
    int vw, vh;    /* viewfinder size */
    int size;      /* s_sizes index */
    char status[64];
    char path[HAL_FS_PATH_MAX];
    /* multi-part codes */
    qr_join_t *join;
    char *join_buf, *joined;
    qr_alm_t first;     /* a joined code's header, while it is offered */
    uint32_t last_code; /* the last code offered (its CRC), not offered again at once */
} cam_t;

static cam_t *s;

/* ---- Drawing --------------------------------------------------------------------------- */

static void view_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    int fw = 0, fh = 0;
    const uint8_t *bits = s->open ? camera_frame(&fw, &fh) : NULL;
    if (bits && fw == r.w && fh == r.h) {
        /* the picture as it is: black and white in either theme */
        ui_fb_fill_rect(r.x, r.y, r.w, r.h, UI_WHITE);
        ui_fb_bitmap(r.x, r.y, bits, fw, fh, (fw + 7) / 8, UI_BLACK);
        if (s->scanning) { /* aiming corners: black, edged in white so they show on anything */
            int m = r.h / 6, l = r.h / 7;
            int side = r.h - 2 * m;
            int x0 = r.x + (r.w - side) / 2, y0 = r.y + m;
            for (int pass = 0; pass < 2; pass++) {
                ui_color_t c = pass ? UI_BLACK : UI_WHITE;
                int t = pass ? 3 : 5, o = pass ? 0 : 1; /* thickness, white margin */
                for (int cx = 0; cx < 2; cx++) {
                    for (int cy = 0; cy < 2; cy++) {
                        int x = cx ? x0 + side - l - o : x0 - o;
                        int y = cy ? y0 + side - t + o : y0 - o;
                        ui_fb_fill_rect(x, y, l + 2 * o, t, c); /* across */
                        x = cx ? x0 + side - t + o : x0 - o;
                        y = cy ? y0 + side - l - o : y0 - o;
                        ui_fb_fill_rect(x, y, t, l + 2 * o, c); /* down */
                    }
                }
            }
        }
        return;
    }
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_rect(r.x + 4, r.y + 2, r.w - 8, r.h - 4, ui_role(UI_ROLE_FRAME));
    int cy = r.y + r.h / 2;
    if (part_src(PDA_FEAT_CAMERA) == PDA_HERE_BUILTIN && !s->open) {
        ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, cy - 7, r.w, 16), tr("The camera is off"),
                              fg);
    } else if (part_src(PDA_FEAT_CAMERA) != PDA_HERE_BUILTIN && (exp_state() != EXP_READY || !s->open)) {
        ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, cy - 20, r.w, 16), "No camera module",
                              fg);
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, cy, r.w, 14),
                              "Plug in the Camera module.", fg);
    } else {
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, cy - 7, r.w, 14),
                              camera_ready() ? "Waiting for the picture..." : "Starting the camera...",
                              fg);
    }
}

static void set_status(const char *text)
{
    size_t n = strlen(text);
    n = n < sizeof(s->status) - 1 ? n : sizeof(s->status) - 1; /* cut to fit the line */
    memcpy(s->status, text, n);
    s->status[n] = '\0';
    ui_form_set_text(&s->form, ID_STATUS, s->status);
}

static void idle_status(void)
{
    if (!s->open) {
        set_status("");
    } else if (s->scanning) {
        int got = s->join ? qr_join_count(s->join) : 0;
        if (got) {
            char b[64];
            snprintf(b, sizeof(b), "%d of %d read. Show the next part.", got, s->join->first.parts);
            set_status(b);
        } else {
            set_status("Point the camera at a code.");
        }
    } else {
        set_status(camera_ready() ? "Ready." : "");
    }
}

static void show_mode(void)
{
    ui_form_show(&s->form, ID_TAKE, !s->scanning);
    if (hal_keypad() == HAL_KEYPAD_PHONE) { /* OK is the shutter (phone_key) */
        ui_phonebar_set_names("Menu", s->scanning ? "" : "Take", "Back");
    }
}

/* ---- The module ------------------------------------------------------------------------ */

static void listener(camera_ev_t ev);

static void module_changed(void)
{
    bool ready = part_powered(PDA_FEAT_CAMERA);
    int src = part_src(PDA_FEAT_CAMERA);
    if (s->open && src != s->src) { /* the built-in camera or a module took over */
        camera_close();
        s->open = false;
    }
    s->src = src;
    if (ready && !s->open) {
        camera_open(s->cam_mem, s->cam_cap, listener);
        s->open = true;
    } else if (!ready && s->open) {
        camera_close();
        s->open = false;
    }
    ui_form_draw_widget(&s->form, ID_VIEW);
    idle_status();
}

static void start_session(void)
{
    camera_preview(s->vw, s->vh);
    camera_scan(s->scanning);
}

static void forget_parts(void)
{
    if (s->join) {
        qr_join_init(s->join, s->join_buf);
    }
}

/* What the module saw: offered (a part is collected first). */
static void got_code(void)
{
    int n, sym;
    const char *text = camera_code(&n, &sym);
    uint32_t crc = crc32_update(0, text, n);
    if (n <= 0 || crc == s->last_code) {
        return; /* the same code again, still in front of the camera */
    }
    s->last_code = crc;
    if (sym == CAM_SYM_EAN13 || sym == CAM_SYM_EAN8) {
        /* a product barcode: its number, to copy (Inventory and other apps ask for one
         * themselves with pda_scan_code) */
        char b[96];
        snprintf(b, sizeof(b), "%.13s\n(%s)", text, sym == CAM_SYM_EAN8 ? "EAN-8" : n == 13 && text[0] == '0' ? "UPC-A" : "EAN-13");
        if (ui_alert(UI_ALERT_INFO, tr("Barcode"), b, tr("Copy|OK")) == 0) {
            ui_clip_set(sym == CAM_SYM_EAN13 && text[0] == '0' ? text + 1 : text, n);
        }
        ui_form_draw(&s->form);
        return;
    }
    if (qr_classify(text, n) == QR_ALMANAC) {
        qr_alm_t *a = &s->first; /* parsed into the app's memory (it is not small) */
        if (qr_parse_almanac(text, n, a) == QR_OK && a->parts > 1) {
            if (!s->join) {
                s->join = os_app_alloc(sizeof(qr_join_t));
                s->join_buf = os_app_alloc(QR_JOINED_MAX);
                s->joined = os_app_alloc(QR_JOINED_MAX + 1);
                if (!s->join || !s->join_buf || !s->joined) {
                    s->join = NULL;
                    set_status("Not enough memory for a code in parts.");
                    return;
                }
                qr_join_init(s->join, s->join_buf);
            }
            int rc = qr_join_add(s->join, a);
            if (rc == QR_EBIG) {
                set_status("That code holds too much.");
                return;
            }
            if (rc != QR_JOIN_DONE) {
                idle_status();
                return;
            }
            int jn = qr_join_body(s->join, s->joined, QR_JOINED_MAX + 1);
            s->first = s->join->first; /* kept: the join starts again */
            forget_parts();
            idle_status();
            bool done = qr_act_offer_almanac(&s->first, s->joined, jn);
            if (!done) {
                ui_form_draw(&s->form);
            }
            return;
        }
    }
    if (qr_act_offer(text, n)) {
        return; /* another app opens */
    }
    ui_form_draw(&s->form);
}

static void listener(camera_ev_t ev)
{
    char b[80];
    switch (ev) {
    case CAMERA_EV_INFO:
        LOG_I(TAG, "module: %s, firmware %s", camera_info()->sensor, camera_info()->firmware);
        start_session();
        idle_status();
        ui_form_draw_widget(&s->form, ID_VIEW);
        break;
    case CAMERA_EV_FRAME:
        ui_form_draw_widget(&s->form, ID_VIEW);
        break;
    case CAMERA_EV_PHOTO_MORE:
        torch_flash(false); /* the picture is taken: it is on its way */
        snprintf(b, sizeof(b), "Saving... %d%%", camera_photo_percent());
        set_status(b);
        break;
    case CAMERA_EV_PHOTO_DONE: {
        torch_flash(false);
        const char *name = strrchr(s->path, '/');
        snprintf(b, sizeof(b), "Saved %.60s", name ? name + 1 : s->path);
        set_status(b);
        LOG_I(TAG, "saved %s", s->path);
        break;
    }
    case CAMERA_EV_PHOTO_FAIL:
        torch_flash(false);
        set_status("");
        ui_alert(UI_ALERT_ERROR, "Camera", camera_error(), "OK");
        ui_form_draw(&s->form);
        break;
    case CAMERA_EV_CODE:
        got_code();
        break;
    case CAMERA_EV_ERROR:
        snprintf(b, sizeof(b), "Camera: %s", camera_error());
        set_status(b);
        break;
    }
}

/* PDA/photos/YYYY-MM-DD_HHMMSS.jpg, with -2, -3... if two are taken in one second. */
static bool photo_path(char *out, int cap)
{
    int64_t t = tz_now();
    int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
    int secs = (int)(t - days * 86400);
    int y, m, d;
    dt_civil_from_days((int32_t)days, &y, &m, &d);
    for (int i = 1; i < 100; i++) {
        char suffix[8] = "";
        if (i > 1) {
            snprintf(suffix, sizeof(suffix), "-%d", i);
        }
        snprintf(out, (size_t)cap, PHOTOS_DIR "/%04d-%02d-%02d_%02d%02d%02d%s.jpg", y, m, d,
                 secs / 3600, secs / 60 % 60, secs % 60, suffix);
        if (!fs_exists(out)) {
            return true;
        }
    }
    return false;
}

static void take(void)
{
    if (!s->open || !camera_ready() || camera_busy()) {
        return;
    }
    if (!hal_fs_mounted("/sd")) {
        ui_alert(UI_ALERT_ERROR, "Camera", "Insert the memory card to keep photos.", "OK");
        ui_form_draw(&s->form);
        return;
    }
    fs_mkdirs(PHOTOS_DIR);
    bool flash = torch_present() && cfg_get_bool("camera.flash", false) && !torch_on();
    torch_flash(flash); /* on before the module takes it; off when its data comes */
    if (!photo_path(s->path, sizeof(s->path)) ||
        !camera_capture(s->path, s_sizes[s->size].w, s_sizes[s->size].h, QUALITY)) {
        torch_flash(false);
        ui_alert(UI_ALERT_ERROR, "Camera", "The photo could not be started.", "OK");
        ui_form_draw(&s->form);
        return;
    }
    set_status("Taking the photo...");
}

static void set_mode(bool scan)
{
    if (scan == s->scanning) {
        return;
    }
    s->scanning = scan;
    s->last_code = 0;
    forget_parts();
    if (s->open) {
        camera_scan(scan);
    }
    show_mode();
    ui_form_draw_widget(&s->form, ID_VIEW);
    idle_status();
}

static void choose_size(void)
{
    int b = ui_alert(UI_ALERT_CONFIRM, "Photo Size", "Take photos at:", "Large|Medium|Small");
    if (b >= 0 && b < 3) {
        s->size = b;
        cfg_set_int("cam.size", b);
    }
    ui_form_draw(&s->form);
}

/* The UART data waiting after a modal dialog (which takes the events) is read now. */
static void drain(void)
{
    evt_t e = {.type = EVT_EXP};
    e.ctl.id = HAL_EXP_EV_UART;
    if (s->open) {
        camera_handle(&e);
    }
}

/* ---- App ------------------------------------------------------------------------------- */

static void cam_start(void)
{
    flash_item();
    s = os_app_alloc(sizeof(*s));
    int aw = ui_fb_width(), ah = ui_app_height();
    int vw = aw, vh = aw * 3 / 4;
    if (vh > ah - VIEW_Y - 44) { /* a short app area: the viewfinder fits its height */
        vh = ah - VIEW_Y - 44;
        vw = vh * 4 / 3;
    }
    size_t need = s ? camera_mem_size(vw, vh) : 0;
    void *mem = s ? os_app_alloc(need) : NULL;
    if (!s || !mem) {
        ui_alert(UI_ALERT_ERROR, "Camera", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    memset(s, 0, sizeof(*s));
    s->cam_mem = mem;
    s->cam_cap = need;
    s->vw = vw;
    s->vh = vh;
    memcpy(s->w, s_w0, sizeof(s_w0));
    s->w[0].r = ui_rect((aw - vw) / 2, VIEW_Y, vw, vh); /* sized here, so not anchored */
    s->w[WN - 1].text = s->status;
    s->form = (ui_form_t){.title = "Camera", .widgets = s->w, .count = WN, .menu = &s_menubar};
    s->size = cfg_get_int("cam.size", 0);
    if (s->size < 0 || s->size > 2) {
        s->size = 0;
    }
    show_mode();
    ui_form_draw(&s->form);
    module_changed();
}

static void open_photos(void)
{
    const os_app_t *photos = apps_find("photos");
    if (photos) {
        os_switch_app(photos);
    }
}

/* A phone's keys (docs/phone.md): OK or Up takes the photo, Left and Right choose Photo or Scan;
 * the rest is in the menu. True: done with. */
static bool phone_key(const evt_t *e)
{
    if (hal_keypad() != HAL_KEYPAD_PHONE || ui_modal_open()) {
        return false;
    }
    if (e->type == EVT_CHAR && e->key.code == '\n') {
        if (!s->scanning) {
            take();
        }
        return true;
    }
    if (e->type == EVT_KEY_DOWN) {
        switch (e->key.code) {
        case KEY_UP:
            if (!s->scanning) {
                take();
            }
            return true;
        case KEY_DOWN:
            return true;
        case KEY_LEFT:
        case KEY_RIGHT:
            set_mode(e->key.code == KEY_RIGHT);
            ui_form_set_on(&s->form, s->scanning ? ID_SCAN : ID_PHOTO, true);
            return true;
        default:
            break;
        }
    }
    return false;
}

static void cam_handle(const evt_t *e)
{
    if (!s) {
        return;
    }
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s->form);
        return;
    }
    if (part_news(e)) {
        if (e->ctl.id == EXP_EV_READY || e->ctl.id == EXP_EV_REMOVED) {
            module_changed();
        } else if (e->ctl.id == HAL_EXP_EV_UART && s->open) {
            camera_handle(e);
        }
        return;
    }
    if (phone_key(e)) {
        drain();
        return;
    }
    if (ui_form_handle(&s->form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_TAKE) {
            take();
        } else if (e->ctl.id == ID_PHOTO || e->ctl.id == ID_SCAN) {
            set_mode(e->ctl.id == ID_SCAN);
        } else if (e->ctl.id == ID_PHOTOS) {
            open_photos();
        }
        break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP && !s->scanning) { /* a hardware button takes the photo */
            take();
        }
        break;
    case EVT_MENU:
        if (e->ctl.id == CMD_PHOTOS) {
            open_photos();
        } else if (e->ctl.id == CMD_SIZE) {
            choose_size();
        } else if (e->ctl.id == CMD_FLASH) {
            cfg_set_bool("camera.flash", !cfg_get_bool("camera.flash", false));
            cfg_save();
            flash_item();
            set_status(cfg_get_bool("camera.flash", false) ? tr("Flash on") : tr("Flash off"));
        } else if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "About Camera",
                     "Photos are saved as JPEG files in PDA/photos on the card. Scan reads QR "
                     "codes: Wi-Fi networks, contacts, events and more.",
                     "OK");
            ui_form_draw(&s->form);
        }
        break;
    default:
        break;
    }
    drain();
}

static void cam_stop(void)
{
    torch_flash(false);
    if (s && s->open) {
        camera_close();
    }
    s = NULL;
}

const os_app_t camera_app = {
    .name = "camera",
    .title = "Camera",
    .start = cam_start,
    .handle = cam_handle,
    .stop = cam_stop,
    .draw_icon = icon_camera,
    .categories = PDA_CAT_UTILITIES,
};
