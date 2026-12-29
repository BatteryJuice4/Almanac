/*
 * gps_app — GPS: where you are from the GPS module (docs/gps.md), the satellites it hears,
 * recording a track, and setting the clock from the satellites' time. Opens when the
 * module is plugged in (its ID names "gps").
 *
 * The work is done by the OS's GPS service (os/gps.c): this app only shows it, so a
 * recording goes on with the app closed and while the device dozes.
 *
 * Settings: "gps.coord" (0 degrees, 1 degrees and minutes, 2 degrees, minutes and
 * seconds), "gps.imperial" (1 = feet, miles and mph); "gps.every" belongs to the service.
 */
#include "apps/gps/gps_app.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/gps.h"
#include "os/os.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "pda.h"

#define POS_Y   18
#define POS_H   112
#define SKY_Y   132
#define SKY_H   56
#define TRK_Y   190
#define TRK_H   28
#define DEG     "\x01" /* drawn as a small ring: the fonts have no degree sign */

enum { ID_POS = 1, ID_SKY, ID_TRACK, ID_RECORD, ID_CLOCK, ID_EVERY };
enum { CMD_COORD = 1, CMD_UNITS, CMD_ABOUT };

static void pos_draw(ui_widget_t *w);
static void sky_draw(ui_widget_t *w);
static void track_draw(ui_widget_t *w);
static ui_gadget_t s_pos_g = {pos_draw, NULL};
static ui_gadget_t s_sky_g = {sky_draw, NULL};
static ui_gadget_t s_track_g = {track_draw, NULL};

static const int s_every_secs[] = {1, 5, 15, 60};
static const char *const s_every_items[] = {"Every 1 s", "Every 5 s", "Every 15 s", "Every 1 min"};
static ui_list_t s_every_list = {s_every_items, 4, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_POS, UI_GADGET, 0, {0, POS_Y, 240, POS_H}, NULL, NULL, 0, &s_pos_g, UI_A_WIDE},
    {ID_SKY, UI_GADGET, 0, {4, SKY_Y, 232, SKY_H}, NULL, NULL, 0, &s_sky_g, UI_A_FILL},
    {ID_TRACK, UI_GADGET, 0, {0, TRK_Y, 240, TRK_H}, NULL, NULL, 0, &s_track_g, UI_A_BOTTOM | UI_A_WIDE},
    {ID_RECORD, UI_BUTTON, 0, {4, 221, 60, 16}, "Record", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CLOCK, UI_BUTTON, 0, {70, 221, 70, 16}, "Set Clock", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_EVERY, UI_POPUP, 0, {150, 221, 86, 16}, "Every 5 s", NULL, 0, &s_every_list,
     UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_opt_items[] = {{CMD_COORD, "Coordinates...", 0},
                                             {CMD_UNITS, "Units...", 0},
                                             {0, NULL, 0},
                                             {CMD_ABOUT, "About GPS", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 4}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "GPS",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

static int s_coord;
static bool s_imperial;

/* ---- Text ------------------------------------------------------------------------------ */

/* v / 10^dec as "12.345" (no floating point in printf on the device). */
static void fixed(char *out, int cap, int64_t v, int dec)
{
    int64_t p = 1;
    for (int i = 0; i < dec; i++) {
        p *= 10;
    }
    uint64_t a = (uint64_t)(v < 0 ? -v : v);
    if (dec) {
        snprintf(out, (size_t)cap, "%s%llu.%0*llu", v < 0 ? "-" : "", (unsigned long long)(a / (uint64_t)p),
                 dec, (unsigned long long)(a % (uint64_t)p));
    } else {
        snprintf(out, (size_t)cap, "%s%llu", v < 0 ? "-" : "", (unsigned long long)a);
    }
}

/* A latitude or longitude in the chosen format: "N 51.50080°", "N 51°30.048'", "N 51°30'02.9"". */
static void fmt_coord(double deg, bool lat, char *out, int cap)
{
    char h = lat ? (deg < 0 ? 'S' : 'N') : (deg < 0 ? 'W' : 'E');
    double a = fabs(deg);
    char n[24];
    if (s_coord == 0) {
        fixed(n, sizeof(n), llround(a * 100000.0), 5);
        snprintf(out, (size_t)cap, "%c %s" DEG, h, n);
    } else if (s_coord == 1) {
        int64_t mm = llround(a * 60000.0); /* thousandths of a minute */
        fixed(n, sizeof(n), mm % 60000, 3);
        snprintf(out, (size_t)cap, "%c %d" DEG "%s%s'", h, (int)(mm / 60000), mm % 60000 < 10000 ? "0" : "", n);
    } else {
        int64_t ds = llround(a * 36000.0); /* tenths of a second */
        fixed(n, sizeof(n), ds % 600, 1);
        snprintf(out, (size_t)cap, "%c %d" DEG "%02d'%s%s\"", h, (int)(ds / 36000), (int)(ds / 600 % 60),
                 ds % 600 < 100 ? "0" : "", n);
    }
}

static void fmt_alt(float m, char *out, int cap)
{
    fixed(out, cap, lroundf(s_imperial ? m * 3.28084f : m), 0);
    strncat(out, s_imperial ? " ft" : " m", (size_t)cap - strlen(out) - 1);
}

static void fmt_speed(float mps, char *out, int cap)
{
    fixed(out, cap, lroundf(mps * (s_imperial ? 22.3694f : 36.0f)), 1); /* tenths */
    strncat(out, s_imperial ? " mph" : " km/h", (size_t)cap - strlen(out) - 1);
}

static void fmt_dist(double m, char *out, int cap)
{
    if (s_imperial) {
        fixed(out, cap, llround(m / 16.09344), 2); /* hundredths of a mile */
        strncat(out, " mi", (size_t)cap - strlen(out) - 1);
    } else if (m < 1000) {
        fixed(out, cap, llround(m), 0);
        strncat(out, " m", (size_t)cap - strlen(out) - 1);
    } else {
        fixed(out, cap, llround(m / 10.0), 2);
        strncat(out, " km", (size_t)cap - strlen(out) - 1);
    }
}

static const char *compass(float deg)
{
    static const char *const names[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                        "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    return names[((int)lroundf(deg / 22.5f)) & 15];
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void ring(int x, int y, int size, ui_color_t c)
{
    ui_fb_hline(x + 1, y, size - 2, c);
    ui_fb_hline(x + 1, y + size - 1, size - 2, c);
    ui_fb_vline(x, y + 1, size - 2, c);
    ui_fb_vline(x + size - 1, y + 1, size - 2, c);
}

/* Text where DEG is a small ring. */
static int deg_width(const ui_font_t *f, const char *s)
{
    int w = 0, ring_w = f->height >= 18 ? 7 : 5;
    for (const char *p = s; *p;) {
        const char *q = strchr(p, '\x01');
        int n = q ? (int)(q - p) : (int)strlen(p);
        w += ui_text_width_n(f, p, n);
        if (!q) {
            break;
        }
        w += ring_w;
        p = q + 1;
    }
    return w;
}

static void deg_text(const ui_font_t *f, int x, int y, const char *s, ui_color_t c)
{
    int size = f->height >= 18 ? 5 : 4;
    char part[48];
    for (const char *p = s; *p;) {
        const char *q = strchr(p, '\x01');
        int n = q ? (int)(q - p) : (int)strlen(p);
        n = n < (int)sizeof(part) - 1 ? n : (int)sizeof(part) - 1;
        memcpy(part, p, (size_t)n);
        part[n] = '\0';
        ui_text_draw(f, x, y, part, c);
        x += ui_text_width_n(f, p, n);
        if (!q) {
            break;
        }
        ring(x + 1, y + 2, size, c);
        x += size + 2;
        p = q + 1;
    }
}

static void row(ui_rect_t r, int y, const char *label, const char *value)
{
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_text_draw(&ui_font_std, r.x + 8, y, label, fg);
    deg_text(&ui_font_bold, r.x + r.w - 8 - deg_width(&ui_font_bold, value), y, value, fg);
}

static void pos_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (!gps_present()) {
        ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y + 26, r.w, 16), "No GPS module", fg);
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 46, r.w, 14),
                              "Plug in the GPS module to see", fg);
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 60, r.w, 14), "where you are.", fg);
        return;
    }
    const nmea_fix_t *f = gps_fix();
    bool cur = gps_fix_current();
    int nsat, heard = 0;
    const nmea_sat_t *s = gps_sats(&nsat);
    for (int i = 0; i < nsat; i++) {
        heard += s[i].snr >= 0;
    }
    char buf[48], v[32];
    if (!gps_on()) {
        snprintf(buf, sizeof(buf), "Turning on...");
    } else if (cur) {
        snprintf(buf, sizeof(buf), "%s fix, %d satellite%s", f->fix == 2 ? "2D" : "3D", f->sats_used,
                 f->sats_used == 1 ? "" : "s");
    } else {
        snprintf(buf, sizeof(buf), "Searching: %d satellite%s heard", heard, heard == 1 ? "" : "s");
    }
    ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 1, r.w, 14), buf, fg);
    if (cur) {
        fmt_coord(f->lat, true, buf, sizeof(buf));
        deg_text(&ui_font_large, r.x + (r.w - deg_width(&ui_font_large, buf)) / 2, r.y + 16, buf, fg);
        fmt_coord(f->lon, false, buf, sizeof(buf));
        deg_text(&ui_font_large, r.x + (r.w - deg_width(&ui_font_large, buf)) / 2, r.y + 37, buf, fg);
    } else {
        ui_draw_text_centered(&ui_font_large, ui_rect(r.x, r.y + 26, r.w, 20), "--", fg);
    }
    int y = r.y + 60;
    if (cur && f->has_alt) {
        fmt_alt(f->alt_m, v, sizeof(v));
    } else {
        snprintf(v, sizeof(v), "--");
    }
    row(r, y, "Altitude", v);
    if (cur) {
        fmt_speed(f->speed_mps, v, sizeof(v));
        if (f->has_course && f->speed_mps >= 0.5f) {
            size_t n = strlen(v);
            snprintf(v + n, sizeof(v) - n, ", %s", compass(f->course_deg));
        }
    } else {
        snprintf(v, sizeof(v), "--");
    }
    row(r, y + 16, "Speed", v);
    if (cur && f->hdop > 0) { /* a rough figure: about 2.5 m for each unit of HDOP */
        int m = (int)lroundf(f->hdop * 2.5f * (s_imperial ? 3.28084f : 1.0f));
        snprintf(v, sizeof(v), "about %d %s", m < 1 ? 1 : m, s_imperial ? "ft" : "m");
    } else {
        snprintf(v, sizeof(v), "--");
    }
    row(r, y + 32, "Accuracy", v);
    ui_fb_hline(r.x + 4, r.y + r.h - 2, r.w - 8, ui_role(UI_ROLE_FRAME));
}

/* One bar per satellite heard: its signal; filled if used in the fix. */
static void sky_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT), bg = ui_role(UI_ROLE_FORM_BG);
    ui_color_t used_c = ui_theme_is_color() ? UI_GREEN : fg;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    int n;
    const nmea_sat_t *s = gps_sats(&n);
    const nmea_sat_t *show[24];
    int k = 0;
    for (int i = 0; i < n && k < 24; i++) {
        if (s[i].snr >= 0) {
            show[k++] = &s[i];
        }
    }
    if (!k) {
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 18, r.w, 14),
                              gps_on() ? "No satellites heard yet" : "", fg);
        return;
    }
    int top = r.y + 2, base = r.y + r.h - 12, h = base - top;
    int slot = r.w / (k < 12 ? 12 : k), bw = slot - 3;
    int x0 = r.x + (r.w - slot * k) / 2;
    for (int i = 0; i < k; i++) {
        int x = x0 + i * slot + 1;
        int bh = show[i]->snr * h / 50;
        bh = bh < 2 ? 2 : bh > h ? h : bh;
        if (show[i]->used) {
            ui_fb_fill_rect(x, base - bh, bw, bh, used_c);
        } else {
            ui_fb_rect(x, base - bh, bw, bh, fg);
        }
        char num[6];
        snprintf(num, sizeof(num), "%d", show[i]->prn);
        int tw = ui_text_width(&ui_font_small, num);
        if (tw <= slot) {
            ui_text_draw(&ui_font_small, x + (bw - tw) / 2, base + 2, num, fg);
        }
    }
    ui_fb_hline(r.x, base, r.w, ui_role(UI_ROLE_FRAME));
}

static void track_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_hline(r.x + 4, r.y, r.w - 8, ui_role(UI_ROLE_FRAME));
    const gps_track_t *t = gps_track();
    char buf[64], d[24];
    if (!gps_recording()) {
        ui_text_draw(&ui_font_std, r.x + 8, r.y + 3, "Not recording", fg);
        return;
    }
    snprintf(buf, sizeof(buf), "Recording %s", t->file);
    ui_text_draw(&ui_font_bold, r.x + 8, r.y + 2, buf, fg);
    fmt_dist(t->dist_m, d, sizeof(d));
    int64_t secs = t->last > t->start ? t->last - t->start : 0;
    snprintf(buf, sizeof(buf), "%lu point%s, %s, %d:%02d:%02d", (unsigned long)t->points,
             t->points == 1 ? "" : "s", d, (int)(secs / 3600), (int)(secs / 60 % 60), (int)(secs % 60));
    ui_text_draw(&ui_font_std, r.x + 8, r.y + 15, buf, fg);
}

static void draw_all(void)
{
    s_w[3].text = gps_recording() ? "Stop" : "Record";
    int every = gps_every();
    for (int i = 0; i < 4; i++) {
        if (s_every_secs[i] == every) {
            s_every_list.sel = i;
            s_w[5].text = s_every_items[i];
        }
    }
    ui_form_draw(&s_form);
}

/* ---- App ------------------------------------------------------------------------------- */

static void choose(int cmd)
{
    int b;
    if (cmd == CMD_COORD) {
        b = ui_alert(UI_ALERT_CONFIRM, "Coordinates",
                     "Show positions in decimal degrees, degrees and minutes (DM), or degrees, "
                     "minutes and seconds (DMS)?",
                     "Decimal|DM|DMS|Cancel");
        if (b >= 0 && b < 3) {
            s_coord = b;
            cfg_set_int("gps.coord", b);
            cfg_save();
        }
    } else {
        b = ui_alert(UI_ALERT_CONFIRM, "Units", "Show heights, speeds and distances in:",
                     "Metric|Imperial|Cancel");
        if (b == 0 || b == 1) {
            s_imperial = b == 1;
            cfg_set_int("gps.imperial", b);
            cfg_save();
        }
    }
    draw_all();
}

static void record(void)
{
    if (gps_recording()) {
        const gps_track_t *t = gps_track();
        char msg[120], d[24];
        gps_record_stop();
        fmt_dist(t->dist_m, d, sizeof(d));
        snprintf(msg, sizeof(msg), "%lu point%s (%s) saved on the card in PDA/tracks:\n%s",
                 (unsigned long)t->points, t->points == 1 ? "" : "s", d, t->file);
        ui_alert(UI_ALERT_INFO, "Track Saved", msg, "OK");
    } else {
        const char *why = NULL;
        if (!gps_record_start(&why)) {
            ui_alert(UI_ALERT_WARNING, "Record", why ? why : "The track could not be started.", "OK");
        }
    }
    draw_all();
}

static void set_clock(void)
{
    if (gps_set_clock()) {
        ui_alert(UI_ALERT_INFO, "Set Clock", "The clock is set to the satellites' time.", "OK");
    } else {
        ui_alert(UI_ALERT_WARNING, "Set Clock",
                 "No fix yet. Go outside, where the sky is open, and try again.", "OK");
    }
    draw_all();
}

/* Once a second while there is a module: its fix goes stale if it falls silent. */
static void watch(void)
{
    os_set_timeout(gps_present() ? 1000 : -1);
}

static void gpsapp_start(void)
{
    s_coord = cfg_get_int("gps.coord", 0);
    s_coord = s_coord >= 0 && s_coord <= 2 ? s_coord : 0;
    s_imperial = cfg_get_int("gps.imperial", 0) != 0;
    draw_all();
    watch();
}

static void gpsapp_stop(void)
{
}

static void gpsapp_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        draw_all();
        return;
    }
    if (part_news(e)) {
        if (e->ctl.id == GPS_EV_UPDATE) {
            ui_form_draw_widget(&s_form, ID_POS);
            if (e->ctl.value & NMEA_GSV) {
                ui_form_draw_widget(&s_form, ID_SKY);
            }
            if (gps_recording()) {
                ui_form_draw_widget(&s_form, ID_TRACK);
            }
        } else if (e->ctl.id == EXP_EV_READY || e->ctl.id == EXP_EV_REMOVED) {
            draw_all(); /* a recording stops when the module goes */
            watch();
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_NIL:
        if (gps_present() && !gps_fix_current()) {
            ui_form_draw_widget(&s_form, ID_POS); /* gone quiet */
        }
        watch();
        break;
    case EVT_MENU:
        if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "GPS",
                     "Your position from the GPS module. Record saves a track (GPX) in "
                     "PDA/tracks on the card; it goes on in other apps and with the screen off, "
                     "until you tap Stop.",
                     "OK");
        } else {
            choose(e->ctl.id);
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_EVERY && e->ctl.value >= 0 && e->ctl.value < 4) {
            gps_set_every(s_every_secs[e->ctl.value]);
            cfg_save();
            draw_all();
        }
        break;
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_RECORD) {
            record();
        } else if (e->ctl.id == ID_CLOCK) {
            set_clock();
        }
        break;
    default:
        break;
    }
}

static const char *gps_bg_label(void)
{
    return gps_recording() ? "Stop Recording" : NULL;
}

const os_app_t gps_app = {
    .name = "gps",
    .title = "GPS",
    .start = gpsapp_start,
    .handle = gpsapp_handle,
    .stop = gpsapp_stop,
    .draw_icon = icon_gps,
    .categories = PDA_CAT_UTILITIES,
    .bg_label = gps_bg_label,
    .bg_stop = gps_record_stop,
};
