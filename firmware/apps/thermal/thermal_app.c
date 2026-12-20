/*
 * thermal_app — Thermal: the thermal camera module's app (docs/thermal.md). Opens when the
 * module is plugged in (its ID names "thermal").
 *
 * The module's 32 x 24 temperatures, smoothed (bilinear) to fill the picture and scaled
 * between the frame's coldest and hottest: white-hot dithering in mono, an "iron" ramp of
 * the panel's colours in colour. Markers show the hottest (+), the coldest (-) and the
 * spot (a tap on the picture moves it). Hold freezes the picture; Save writes a PNG and a
 * CSV of the temperatures to PDA/thermal/ on the card.
 *
 * All memory is on the app heap. Settings: "therm.rate" (THERM_RATE_*), "therm.f" (1:
 * °F), "therm.emis" (emissivity, percent).
 */
#include "apps/thermal/thermal_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/png_write.h"
#include "os/thermal.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/form.h"
#include "pda.h"

#define TAG      "thermal"
#define SAVE_DIR "/sd/PDA/thermal"
#define VIEW_Y   20
#define BAR_W    8
#define MIN_SPAN 200 /* 2 °C: a flat scene is not stretched into noise */
#define SAVE_W   320 /* the saved picture: 10 x the sensor */
#define SAVE_H   240
#define HOT_C    (THERM_W * THERM_H)

enum { ID_VIEW = 1, ID_READ, ID_HOLD, ID_SAVE, ID_RATE, ID_STATUS };
enum { CMD_UNITS = 1, CMD_EMIS, CMD_CENTRE, CMD_ABOUT };

static void view_draw(ui_widget_t *w);
static void read_draw(ui_widget_t *w);
static bool view_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_view_g = {view_draw, NULL, view_spot, 0};
static ui_gadget_t s_read_g = {read_draw, NULL};

static const char *const s_rate_items[THERM_RATES] = {"0.5 / s", "1 / s", "2 / s", "4 / s",
                                                      "8 / s"};

static ui_widget_t s_w0[] = {
    {ID_VIEW, UI_GADGET, 0, {0, VIEW_Y, 240, 150}, NULL, NULL, 0, &s_view_g, 0},
    {ID_READ, UI_GADGET, 0, {0, 176, 240, 18}, NULL, NULL, 0, &s_read_g, UI_A_BOTTOM | UI_A_WIDE},
    {ID_HOLD, UI_BUTTON, 0, {4, 200, 44, 16}, "Hold", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SAVE, UI_BUTTON, 0, {54, 200, 44, 16}, "Save", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_RATE, UI_POPUP, 0, {160, 200, 76, 16}, "", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_STATUS, UI_LABEL, 0, {4, 222, 232, 16}, "", NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE},
};
#define WN (int)(sizeof(s_w0) / sizeof(s_w0[0]))

static const ui_menu_item_t s_opt_items[] = {{CMD_UNITS, "Units...", 0},
                                             {CMD_EMIS, "Emissivity...", 0},
                                             {CMD_CENTRE, "Spot at Centre", 0},
                                             {0, NULL, 0},
                                             {CMD_ABOUT, "About Thermal", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 5}};
static const ui_menubar_t s_menubar = {s_menus, 1};

typedef struct {
    ui_widget_t w[WN];
    ui_form_t form;
    ui_list_t rate_list;
    void *mem;
    bool open;    /* a session with the module */
    int src; /* where it comes from (PDA_HERE_*) */
    bool started; /* START sent */
    bool hold;
    bool have; /* pic holds a frame */
    bool fahrenheit;
    int rate, emis;
    int scale;                 /* screen pixels per sensor pixel */
    ui_rect_t img;             /* the picture inside ID_VIEW */
    int spot_x, spot_y;        /* the spot, in sensor pixels */
    int16_t pic[THERM_PIXELS]; /* the frame shown (0.01 °C) */
    int16_t ambient;
    int lo, hi;     /* its coldest and hottest */
    int lo_i, hi_i; /* where they are */
    char status[64];
    uint8_t row[SAVE_W];
} app_t;

static app_t *s;

/* ---- Temperatures ---------------------------------------------------------------------- */

/* "34.1" (or in °F), from 0.01 °C. */
static void fmt_temp(char *out, int cap, int centi)
{
    int v = s->fahrenheit ? centi * 9 / 5 + 3200 : centi;
    int t = (v < 0 ? v - 5 : v + 5) / 10; /* tenths, rounded */
    snprintf(out, (size_t)cap, "%s%d.%d", t < 0 ? "-" : "", abs(t) / 10, abs(t) % 10);
}

/* "-0.05", from 0.01 °C: the saved files' form. */
static void fmt_centi(char *out, int cap, int v)
{
    snprintf(out, (size_t)cap, "%s%d.%02d", v < 0 ? "-" : "", abs(v) / 100, abs(v) % 100);
}

static void degree_mark(int x, int y, ui_color_t c) /* a small ring: the fonts have no ° */
{
    ui_fb_hline(x + 1, y, 2, c);
    ui_fb_hline(x + 1, y + 3, 2, c);
    ui_fb_vline(x, y + 1, 2, c);
    ui_fb_vline(x + 3, y + 1, 2, c);
}

/* A temperature with its unit; returns the x after it. */
static int draw_temp(const ui_font_t *f, int x, int y, int centi, bool unit, ui_color_t c)
{
    char b[16];
    fmt_temp(b, sizeof(b), centi);
    x = ui_text_draw(f, x, y, b, c);
    degree_mark(x + 1, y + 1, c);
    x += 6;
    if (unit) {
        x = ui_text_draw(f, x, y, s->fahrenheit ? "F" : "C", c);
    }
    return x;
}

static int temp_width(const ui_font_t *f, int centi, bool unit)
{
    char b[16];
    fmt_temp(b, sizeof(b), centi);
    return ui_text_width(f, b) + 6 + (unit ? ui_text_width(f, s->fahrenheit ? "F" : "C") : 0);
}

static void find_range(void)
{
    s->lo = s->hi = s->pic[0];
    s->lo_i = s->hi_i = 0;
    for (int i = 1; i < THERM_PIXELS; i++) {
        if (s->pic[i] < s->lo) {
            s->lo = s->pic[i];
            s->lo_i = i;
        }
        if (s->pic[i] > s->hi) {
            s->hi = s->pic[i];
            s->hi_i = i;
        }
    }
}

/* The scale's ends: the frame's range, at least MIN_SPAN wide. */
static void scale_ends(int *lo, int *hi)
{
    *lo = s->lo;
    *hi = s->hi;
    if (*hi - *lo < MIN_SPAN) {
        int mid = (*lo + *hi) / 2;
        *lo = mid - MIN_SPAN / 2;
        *hi = mid + MIN_SPAN / 2;
    }
}

/* Row y of a picture w x h, smoothed between the sensor's pixels: 0..4095 between lo and hi
 * at each of its w places. */
static void level_row(int y, int w, int h, int lo, int hi, int16_t *out)
{
    /* the centre of an output pixel in sensor pixels, less a half: fixed point 8.8 */
    int fy = ((2 * y + 1) * THERM_H * 128) / h - 128;
    fy = fy<0 ? 0 : fy>(THERM_H - 1) * 256 ? (THERM_H - 1) * 256 : fy;
    const int y0 = fy >> 8, ay = fy & 255;
    const int16_t *p = s->pic + y0 * THERM_W;
    const int16_t *q = y0 < THERM_H - 1 ? p + THERM_W : p;
    int32_t col[THERM_W + 1]; /* this row between the two sensor rows, times 256 */
    for (int i = 0; i < THERM_W; i++) {
        col[i] = p[i] * (256 - ay) + q[i] * ay;
    }
    col[THERM_W] = col[THERM_W - 1];
    const int span = hi - lo;
    for (int x = 0; x < w; x++) {
        int fx = ((2 * x + 1) * THERM_W * 128) / w - 128;
        fx = fx<0 ? 0 : fx>(THERM_W - 1) * 256 ? (THERM_W - 1) * 256 : fx;
        const int x0 = fx >> 8, ax = fx & 255;
        const int t = (int)(((int64_t)col[x0] * (256 - ax) + (int64_t)col[x0 + 1] * ax) >> 16);
        const int v = (t - lo) * 4095 / span; /* at most 65,535 x 4,095 */
        out[x] = (int16_t)(v < 0 ? 0 : v > 4095 ? 4095 : v);
    }
}

/* ---- Drawing --------------------------------------------------------------------------- */

static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

/* The panel's colours from cold to hot: an "iron" ramp. */
static const ui_color_t IRON[] = {UI_BLACK, UI_BLUE, UI_MAGENTA, UI_RED, UI_YELLOW, UI_WHITE};
#define IRON_N (int)(sizeof(IRON) / sizeof(IRON[0]))

static ui_color_t shade(int level, int x, int y, bool in_color)
{
    int th = BAYER[y & 3][x & 3]; /* 0..15 */
    if (!in_color) {              /* white hot */
        return level * 17 / 4096 > th ? UI_WHITE : UI_BLACK;
    }
    int pos = level * (IRON_N - 1); /* 0 .. (IRON_N-1) * 4095 */
    int i = pos / 4096, frac = (pos % 4096) * 17 / 4096;
    if (i >= IRON_N - 1) {
        return IRON[IRON_N - 1];
    }
    return frac > th ? IRON[i + 1] : IRON[i];
}

/* A marker in black edged with white, so it shows on anything. kind: '+', '-', 'o'. */
static void marker(int cx, int cy, char kind)
{
    for (int pass = 0; pass < 2; pass++) {
        ui_color_t c = pass ? UI_BLACK : UI_WHITE;
        int o = pass ? 0 : 1;
        if (kind == '+' || kind == '-') {
            ui_fb_fill_rect(cx - 4 - o, cy - 1 - o, 9 + 2 * o, 3 + 2 * o, c);
        }
        if (kind == '+') {
            ui_fb_fill_rect(cx - 1 - o, cy - 4 - o, 3 + 2 * o, 9 + 2 * o, c);
        }
        if (kind == 'o') { /* a ring with a gap at its middle */
            ui_fb_rect(cx - 5 - o, cy - 5 - o, 11 + 2 * o, 11 + 2 * o, c);
            ui_fb_rect(cx - 4 + o, cy - 4 + o, 9 - 2 * o, 9 - 2 * o, c);
        }
    }
}

static void sensor_xy(int i, int *x, int *y)
{
    *x = s->img.x + (i % THERM_W) * s->scale + s->scale / 2;
    *y = s->img.y + (i / THERM_W) * s->scale + s->scale / 2;
}

static void view_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT), bg = ui_role(UI_ROLE_FORM_BG);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    ui_rect_t im = s->img;
    if (!s->have) {
        ui_fb_rect(im.x, im.y, im.w, im.h, ui_role(UI_ROLE_FRAME));
        int cy = im.y + im.h / 2;
        if (exp_state() != EXP_READY || !s->open) {
            ui_draw_text_centered(&ui_font_bold, ui_rect(im.x, cy - 20, im.w, 16),
                                  "No thermal camera", fg);
            ui_draw_text_centered(&ui_font_std, ui_rect(im.x, cy, im.w, 14),
                                  "Plug in the Thermal module.", fg);
        } else {
            ui_draw_text_centered(
                &ui_font_std, ui_rect(im.x, cy - 7, im.w, 14),
                thermal_ready() ? "Waiting for the picture..." : "Starting the camera...", fg);
        }
        return;
    }
    int lo, hi;
    scale_ends(&lo, &hi);
    int16_t levels[HAL_LCD_MAX_WIDTH];
    uint8_t color[HAL_LCD_MAX_WIDTH];
    const int iw = im.w < HAL_LCD_MAX_WIDTH ? im.w : HAL_LCD_MAX_WIDTH;
    const bool in_color = ui_theme_is_color();
    for (int y = 0; y < im.h; y++) {
        level_row(y, im.w, im.h, lo, hi, levels);
        for (int x = 0; x < iw; x++) {
            color[x] = (uint8_t)shade(levels[x], x, y, in_color);
        }
        ui_fb_pixels_row(im.x, im.y + y, iw, color);
    }
    int x, y;
    sensor_xy(s->lo_i, &x, &y);
    marker(x, y, '-');
    sensor_xy(s->hi_i, &x, &y);
    marker(x, y, '+');
    sensor_xy(s->spot_y * THERM_W + s->spot_x, &x, &y);
    marker(x, y, 'o');
    /* The scale: hottest at the top, with both ends' temperatures */
    int bx = im.x + im.w + 4;
    for (int yy = 0; yy < im.h; yy++) {
        int level = 4095 - yy * 4095 / (im.h - 1);
        for (int xx = 0; xx < BAR_W; xx++) {
            ui_fb_set_pixel(bx + xx, im.y + yy, shade(level, xx, yy, in_color));
        }
    }
    ui_fb_rect(bx - 1, im.y - 1, BAR_W + 2, im.h + 2, fg);
    int tx = bx + BAR_W + 3;
    draw_temp(&ui_font_small, tx, im.y, hi, false, fg);
    draw_temp(&ui_font_small, tx, im.y + im.h - 8, lo, false, fg);
    if (s->hold) {
        ui_draw_text_centered(&ui_font_small,
                              ui_rect(bx - 2, im.y + im.h / 2 - 5, r.x + r.w - bx + 2, 11), "HOLD",
                              fg);
    }
}

/* Spot, coldest and hottest under the picture. */
static void read_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (!s->have) {
        return;
    }
    int x = r.x + 4, y = r.y + 2;
    x = ui_text_draw(&ui_font_std, x, y, "Spot ", fg);
    x = draw_temp(&ui_font_bold, x, y, s->pic[s->spot_y * THERM_W + s->spot_x], true, fg);
    /* min and max to the right */
    int wmax = temp_width(&ui_font_std, s->hi, false),
        wmin = temp_width(&ui_font_std, s->lo, false);
    int right = r.x + r.w - 4;
    int xm = right - wmax;
    draw_temp(&ui_font_std, xm, y, s->hi, false, fg);
    xm -= ui_text_width(&ui_font_std, "+ ") + 1;
    ui_text_draw(&ui_font_std, xm, y, "+", fg);
    xm -= 8 + wmin;
    draw_temp(&ui_font_std, xm, y, s->lo, false, fg);
    xm -= ui_text_width(&ui_font_std, "- ") + 1;
    ui_text_draw(&ui_font_std, xm, y, "-", fg);
}

static void set_status(const char *text)
{
    size_t n = strlen(text);
    n = n < sizeof(s->status) - 1 ? n : sizeof(s->status) - 1;
    memcpy(s->status, text, n);
    s->status[n] = '\0';
    ui_form_set_text(&s->form, ID_STATUS, s->status);
}

static void idle_status(void)
{
    if (!s->open) {
        set_status("");
    } else if (s->hold) {
        set_status(tr("Held. Tap Live to go on."));
    } else if (!s->have) {
        set_status("");
    } else {
        char b[64], e[16];
        snprintf(e, sizeof(e), "%d.%02d", s->emis / 100, s->emis % 100);
        snprintf(b, sizeof(b), tr("Emissivity %s. Tap to move the spot."), e);
        set_status(b);
    }
}

/* A phone's arrows move the spot, two sensor pixels at a time. */
#define SPOT_STEP 2
#define SPOT_COLS (THERM_W / SPOT_STEP)

static bool view_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    (void)w;
    int side = SPOT_STEP * s->scale;
    *r = ui_rect(s->img.x + i % SPOT_COLS * side, s->img.y + i / SPOT_COLS * side, side, side);
    return s->have && i < SPOT_COLS * (THERM_H / SPOT_STEP);
}

static void draw_pic(void)
{
    ui_form_draw_widget(&s->form, ID_VIEW);
    ui_form_draw_widget(&s->form, ID_READ);
}

/* ---- The module ------------------------------------------------------------------------ */

static void start_frames(void)
{
    s->started = thermal_start(s->rate, s->emis);
}

static void listener(thermal_ev_t ev)
{
    switch (ev) {
    case THERMAL_EV_INFO:
        start_frames();
        ui_form_draw_widget(&s->form, ID_VIEW);
        break;
    case THERMAL_EV_FRAME:
        if (!s->hold) {
            int16_t amb;
            const int16_t *f = thermal_frame(&amb, NULL);
            memcpy(s->pic, f, sizeof(s->pic));
            s->ambient = amb;
            bool first = !s->have;
            s->have = true;
            find_range();
            draw_pic();
            if (first) {
                idle_status();
            }
        }
        break;
    case THERMAL_EV_ERROR: {
        int e = thermal_error();
        set_status(e == THERM_ERR_SENSOR  ? "The module's sensor does not answer."
                   : e == THERM_ERR_CALIB ? "The sensor's calibration could not be read."
                                          : "The module refused a request.");
        break;
    }
    }
}

static void module_changed(void)
{
    bool ready = part_powered(PDA_FEAT_THERMAL);
    int src = part_src(PDA_FEAT_THERMAL);
    if (s->open && src != s->src) { /* the built-in one or a module took over */
        thermal_close();
        s->open = false;
    }
    s->src = src;
    if (ready && !s->open) {
        thermal_open(s->mem, thermal_mem_size(), listener, (uint32_t)hal_time_ms());
        s->open = true;
        s->started = false;
        os_set_timeout(THERM_HELLO_MS);
    } else if (!ready && s->open) {
        thermal_close();
        s->open = false;
        s->have = false;
        s->hold = false;
        ui_form_set_text(&s->form, ID_HOLD, "Hold");
    }
    ui_form_draw(&s->form);
    idle_status();
}

/* The UART data waiting after a modal dialog (which takes the events) is read now. */
static void drain(void)
{
    if (s && s->open) {
        evt_t e = {.type = EVT_EXP};
        e.ctl.id = HAL_EXP_EV_UART;
        thermal_handle(&e);
    }
}

/* ---- Saving ---------------------------------------------------------------------------- */

/* A smooth iron palette for the saved picture: black, purple, red, orange, yellow, white. */
static void iron_rgb(int i, uint8_t *rgb)
{
    static const uint8_t STOP[6][3] = {{0, 0, 0},     {40, 0, 130},  {170, 0, 150},
                                       {235, 60, 20}, {255, 190, 0}, {255, 255, 255}};
    int pos = i * 5, k = pos / 255, f = pos % 255;
    if (k >= 5) {
        k = 4;
        f = 255;
    }
    for (int c = 0; c < 3; c++) {
        rgb[c] = (uint8_t)(STOP[k][c] + (STOP[k + 1][c] - STOP[k][c]) * f / 255);
    }
}

typedef struct {
    int lo, hi;
} save_ctx_t;

static void save_row(void *ctx, int y, uint8_t *row)
{
    save_ctx_t *c = ctx;
    int16_t level[SAVE_W];
    level_row(y, SAVE_W, SAVE_H, c->lo, c->hi, level);
    for (int x = 0; x < SAVE_W; x++) {
        row[x] = (uint8_t)(level[x] >> 4);
    }
}

/* PDA/thermal/YYYY-MM-DD_HHMMSS (no extension), with -2, -3... if taken in one second. */
static bool save_base(char *out, int cap)
{
    int64_t t = tz_now();
    int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
    int secs = (int)(t - days * 86400);
    int y, m, d;
    dt_civil_from_days((int32_t)days, &y, &m, &d);
    for (int i = 1; i < 100; i++) {
        char suffix[8] = "", png[HAL_FS_PATH_MAX];
        if (i > 1) {
            snprintf(suffix, sizeof(suffix), "-%d", i);
        }
        snprintf(out, (size_t)cap, SAVE_DIR "/%04d-%02d-%02d_%02d%02d%02d%s", y, m, d, secs / 3600,
                 secs / 60 % 60, secs % 60, suffix);
        snprintf(png, sizeof(png), "%s.png", out);
        if (!fs_exists(png)) {
            return true;
        }
    }
    return false;
}

static int save_csv(const char *path)
{
    fs_writer_t w;
    if (fs_writer_open(&w, path) < 0) {
        return HAL_FS_EIO;
    }
    char b[24];
    for (int y = 0; y < THERM_H; y++) {
        for (int x = 0; x < THERM_W; x++) {
            if (x) {
                fs_writer_puts(&w, ",");
            }
            fmt_centi(b, sizeof(b), s->pic[y * THERM_W + x]);
            fs_writer_puts(&w, b);
        }
        fs_writer_puts(&w, "\n");
    }
    return fs_writer_commit(&w);
}

static void save(void)
{
    if (!s->have) {
        return;
    }
    if (!hal_fs_mounted("/sd")) {
        ui_alert(UI_ALERT_ERROR, "Thermal", "Insert the memory card to save pictures.", "OK");
        ui_form_draw(&s->form);
        return;
    }
    fs_mkdirs(SAVE_DIR);
    char base[HAL_FS_PATH_MAX - 4], png[HAL_FS_PATH_MAX], csv[HAL_FS_PATH_MAX];
    if (!save_base(base, sizeof(base))) {
        set_status("Could not save the picture.");
        return;
    }
    snprintf(png, sizeof(png), "%s.png", base);
    snprintf(csv, sizeof(csv), "%s.csv", base);
    uint8_t pal[256 * 3];
    for (int i = 0; i < 256; i++) {
        iron_rgb(i, pal + 3 * i);
    }
    save_ctx_t c;
    scale_ends(&c.lo, &c.hi);
    char lo[16], hi[16], em[16], when[48];
    fmt_centi(lo, sizeof(lo), c.lo);
    fmt_centi(hi, sizeof(hi), c.hi);
    snprintf(em, sizeof(em), "%d.%02d", s->emis / 100, s->emis % 100);
    int64_t t = tz_now();
    int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
    int secs = (int)(t - days * 86400), y, m, d;
    dt_civil_from_days((int32_t)days, &y, &m, &d);
    snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d:%02d", y, m, d, secs / 3600,
             secs / 60 % 60, secs % 60);
    const char *texts[] = {"Software",       "Almanac Thermal",
                           "Creation Time",  when,
                           "Scale Low (C)",  lo,
                           "Scale High (C)", hi,
                           "Emissivity",     em};
    int rc = png_write_indexed(png, SAVE_W, SAVE_H, pal, 256, texts, 5, save_row, &c, s->row);
    if (rc == 0) {
        rc = save_csv(csv);
        if (rc != 0) {
            hal_fs_remove(png); /* both or neither */
        }
    }
    if (rc != 0) {
        LOG_W(TAG, "save %s: %d", png, rc);
        set_status("Could not save the picture.");
        return;
    }
    char b[HAL_FS_PATH_MAX + 8]; /* set_status() cuts it to the line */
    snprintf(b, sizeof(b), "Saved %s.png", base + strlen(SAVE_DIR) + 1);
    set_status(b);
}

/* ---- Options --------------------------------------------------------------------------- */

static void choose_units(void)
{
    int b = ui_alert(UI_ALERT_CONFIRM, "Units", "Show temperatures in:", "Celsius|Fahrenheit");
    if (b == 0 || b == 1) {
        s->fahrenheit = b == 1;
        cfg_set_int("therm.f", b);
    }
    ui_form_draw(&s->form);
}

static void choose_emissivity(void)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%d.%02d", s->emis / 100, s->emis % 100);
    if (ui_prompt("Emissivity", "0.10 - 1.00:", buf, sizeof(buf))) {
        double v = atof(buf);
        int pct = (int)(v * 100.0 + 0.5);
        if (pct >= 10 && pct <= 100) {
            s->emis = pct;
            cfg_set_int("therm.emis", pct);
            if (s->open && thermal_ready()) {
                start_frames(); /* START again with the new value */
            }
        } else {
            ui_alert(UI_ALERT_ERROR, "Emissivity", "Enter a number from 0.10 to 1.00.", "OK");
        }
    }
    ui_form_draw(&s->form);
    idle_status();
}

static void set_hold(bool on)
{
    s->hold = on && s->have;
    ui_form_set_text(&s->form, ID_HOLD, s->hold ? "Live" : "Hold");
    ui_form_draw_widget(&s->form, ID_VIEW);
    idle_status();
}

/* ---- App ------------------------------------------------------------------------------- */

static void layout(void)
{
    ui_rect_t v = s->w[0].r;
    int room_w = v.w - 8 - BAR_W - 4 - 30; /* the scale and its numbers to the right */
    int sc = room_w / THERM_W;
    if (sc > (v.h - 2) / THERM_H) {
        sc = (v.h - 2) / THERM_H;
    }
    s->scale = sc < 1 ? 1 : sc;
    int iw = THERM_W * s->scale, ih = THERM_H * s->scale;
    int total = iw + 4 + BAR_W + 30;
    s->img = ui_rect(v.x + (v.w - total) / 2, v.y + (v.h - ih) / 2, iw, ih);
}

static void th_start(void)
{
    s = os_app_alloc(sizeof(*s));
    void *mem = s ? os_app_alloc(thermal_mem_size()) : NULL;
    if (!s || !mem) {
        ui_alert(UI_ALERT_ERROR, "Thermal", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    memset(s, 0, sizeof(*s));
    s->mem = mem;
    memcpy(s->w, s_w0, sizeof(s_w0));
    int aw = ui_fb_width(), ah = ui_app_height();
    /* the picture fills what the buttons leave */
    s->w[0].r = ui_rect(0, VIEW_Y, aw, ah - VIEW_Y - 66);
    s->rate = cfg_get_int("therm.rate", THERM_RATE_2);
    s->rate = s->rate >= 0 && s->rate < THERM_RATES ? s->rate : THERM_RATE_2;
    s->emis = cfg_get_int("therm.emis", 95);
    s->emis = s->emis >= 10 && s->emis <= 100 ? s->emis : 95;
    s->fahrenheit = cfg_get_int("therm.f", 0) == 1;
    s->spot_x = THERM_W / 2;
    s->spot_y = THERM_H / 2;
    s->rate_list = (ui_list_t){s_rate_items, THERM_RATES, (int16_t)s->rate, 0, NULL};
    s->w[4].data = &s->rate_list;
    s->w[4].text = s_rate_items[s->rate];
    s->w[WN - 1].text = s->status;
    s->form = (ui_form_t){.title = "Thermal", .widgets = s->w, .count = WN, .menu = &s_menubar};
    layout();
    ui_form_draw(&s->form);
    module_changed();
}

static void th_handle(const evt_t *e)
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
            thermal_handle(e);
        }
        return;
    }
    if (e->type == EVT_PEN_DOWN && s->have && ui_rect_contains(&s->img, e->pen.x, e->pen.y)) {
        s->spot_x = (e->pen.x - s->img.x) / s->scale;
        s->spot_y = (e->pen.y - s->img.y) / s->scale;
        draw_pic();
        return;
    }
    if (ui_form_handle(&s->form, e)) {
        if (e->type == EVT_KEY_DOWN && s->form.kring && s->form.kfocus == ID_VIEW) {
            s->spot_x = s_view_g.at % SPOT_COLS * SPOT_STEP + SPOT_STEP / 2;
            s->spot_y = s_view_g.at / SPOT_COLS * SPOT_STEP + SPOT_STEP / 2;
            draw_pic();
        }
        drain();
        return;
    }
    switch (e->type) {
    case EVT_NIL:
        if (s->open) {
            thermal_tick((uint32_t)hal_time_ms());
            os_set_timeout(THERM_HELLO_MS);
        }
        break;
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_HOLD) {
            set_hold(!s->hold);
        } else if (e->ctl.id == ID_SAVE) {
            save();
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_RATE && e->ctl.value >= 0 && e->ctl.value < THERM_RATES) {
            s->rate = e->ctl.value;
            cfg_set_int("therm.rate", s->rate);
            ui_form_set_text(&s->form, ID_RATE, s_rate_items[s->rate]);
            if (s->open && thermal_ready()) {
                start_frames();
            }
        }
        break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP) { /* a hardware button holds or goes live */
            set_hold(!s->hold);
        }
        break;
    case EVT_MENU:
        if (e->ctl.id == CMD_UNITS) {
            choose_units();
        } else if (e->ctl.id == CMD_EMIS) {
            choose_emissivity();
        } else if (e->ctl.id == CMD_CENTRE) {
            s->spot_x = THERM_W / 2;
            s->spot_y = THERM_H / 2;
            draw_pic();
        } else if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "About Thermal",
                     "Temperatures from the Thermal camera module (32 x 24, 55 degrees). "
                     "Emissivity: 0.95 suits skin, paint, wood and most surfaces; shiny metal "
                     "reads too cold. "
                     "Save writes a picture (PNG) and the temperatures (CSV) to PDA/thermal "
                     "on the card.",
                     "OK");
            ui_form_draw(&s->form);
        }
        break;
    default:
        break;
    }
    drain();
}

static void th_stop(void)
{
    if (s && s->open) {
        thermal_close();
    }
    s = NULL;
}

const os_app_t thermal_app = {
    .name = "thermal",
    .title = "Thermal",
    .start = th_start,
    .handle = th_handle,
    .stop = th_stop,
    .draw_icon = icon_thermal,
    .categories = PDA_CAT_UTILITIES,
};
