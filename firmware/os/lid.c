/* lid.c — a phone's small outer screen (lid.h). */
#include "os/lid.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alarm.h"
#include "os/battery.h"
#include "os/call.h"
#include "os/cfg.h"
#include "os/cell.h"
#include "os/dt.h"
#include "os/notify.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"

#define LID_MAX 160 /* pixels a side at most */

typedef struct {
    char time[12], date[24], texts[24], news[40], alarm[16], caller[CALL_NAME_MAX];
    int batt, bars;
} lid_t;

static lid_t s_was;
static bool s_blank;          /* the small screen is blank (set off) */
static uint64_t s_show_until; /* lid_show(): shown until then */
static int s_partials;        /* e-paper: partial updates since the last full refresh */
static bool s_full_next;      /* e-paper: the next picture with a full refresh (just closed) */
static int s_light;           /* the lid light, as set */

#define SMALL_BYTES ((LID_MAX / 2) * 24 / 2)
#define LID_BYTES   (LID_MAX * LID_MAX / 2)

/* The pictures are made at the end of the save-behind area (PSRAM): dialogs fill it from its
 * start, and there is hardly one while the phone is closed. */
static uint8_t *room(void)
{
    size_t cap = 0;
    uint8_t *a = hal_ui_save_area(&cap);
    return a && cap >= LID_BYTES + SMALL_BYTES ? a + ((cap - LID_BYTES - SMALL_BYTES) & ~(size_t)3) : NULL;
}

static void fill(lid_t *l)
{
    memset(l, 0, sizeof(*l));
    dt_t d;
    dt_from_secs(tz_now(), &d);
    dt_format_time(d.hour, d.min, l->time, sizeof(l->time));
    dt_format_date_wday(d.year, d.month, d.day, l->date, sizeof(l->date));
    int texts = cell_unread(), notes = notify_count();
    if (texts > 0) {
        snprintf(l->texts, sizeof(l->texts), texts == 1 ? "%d text" : "%d texts", texts);
    }
    if (notes > 0) { /* the newest */
        snprintf(l->news, sizeof(l->news), "%s", notify_get(0)->title);
    }
    int64_t a = alarm_get(ALARM_CLOCK);
    if (a >= 0) {
        dt_from_secs(tz_local(a), &d);
        dt_format_time(d.hour, d.min, l->alarm, sizeof(l->alarm));
    }
    if (call_ringing()) {
        snprintf(l->caller, sizeof(l->caller), "%s", call_who());
    }
    l->batt = battery_percent();
    l->bars = cell_present() && cell_on() ? cell_bars() : -2;
}

/* s in letters twice as big, centred at y: drawn once small, then every pixel as four. */
static void big(uint8_t *px, uint8_t *small, int w, int y, const char *s)
{
    const ui_font_t *f = &ui_font_large;
    int sw = (w / 2) & ~1, sh = f->line_height;
    if (ui_text_width(f, s) > sw) {
        f = &ui_font_bold;
    }
    ui_fb_target(small, sw, sh);
    ui_fb_clear(UI_WHITE);
    ui_text_draw(f, (sw - ui_text_width(f, s)) / 2, 0, s, UI_BLACK);
    uint8_t row[LID_MAX / 2];
    for (int j = 0; j < sh; j++) {
        ui_fb_target(small, sw, sh);
        for (int i = 0; i < sw; i++) {
            row[i] = ui_fb_get_pixel(i, j);
        }
        ui_fb_target(px, w, LID_MAX);
        for (int i = 0; i < sw; i++) {
            if (row[i] != UI_WHITE) {
                ui_fb_fill_rect(i * 2, y + j * 2, 2, 2, UI_BLACK);
            }
        }
    }
}

static void center(const ui_font_t *f, int w, int y, const char *s)
{
    int tw = ui_text_width(f, s);
    ui_text_draw_trunc(f, tw > w - 8 ? 4 : (w - tw) / 2, y, s, w - 8, UI_BLACK);
}

/* Puts the picture up: on e-paper with a full refresh every LID_REFRESH_EVERY updates, after
 * closing, or when asked (full). */
static void put(const uint8_t *px, bool full)
{
    if (hal_lid_kind() == HAL_LID_EPAPER && (full || s_full_next || ++s_partials >= LID_REFRESH_EVERY)) {
        s_partials = 0;
        s_full_next = false;
        hal_lid_refresh(px);
    } else {
        hal_lid_flush(px);
    }
}

static void set_light(int pct)
{
    if (pct != s_light) {
        s_light = pct;
        hal_lid_light(pct);
    }
}

int lid_light_pct(void)
{
    return s_light;
}

bool lid_light_allowed(void)
{
    if (!hal_lid_light_present() || !hal_lid_closed()) {
        return false;
    }
    int mode = cfg_get_int("lid.light", 1);
    if (mode <= 0) {
        return false;
    }
    if (mode >= 2) {
        return true;
    }
    dt_t d;
    dt_from_secs(tz_now(), &d);
    return d.hour >= LID_NIGHT_FROM || d.hour < LID_NIGHT_TO;
}

/* Whether the light should be on now: allowed, and shown for a reason (a call, lid_show). */
static bool light_wanted(void)
{
    return lid_light_allowed() && (call_ringing() || hal_time_ms() < s_show_until);
}

bool lid_showing(void)
{
    int w, h;
    if (!hal_lid_info(&w, &h) || !hal_lid_closed()) {
        return false;
    }
    return cfg_get_bool("lid.screen", true) || call_ringing() || hal_time_ms() < s_show_until;
}

void lid_show(void)
{
    s_show_until = hal_time_ms() + LID_SHOW_MS;
    lid_tick(true);
}

void lid_tick(bool force)
{
    int w, h;
    if (!hal_lid_info(&w, &h) || !hal_lid_closed() || w > LID_MAX || h > LID_MAX) {
        s_blank = false;
        s_full_next = true; /* open: the next closed picture clears the ghosts */
        set_light(0);
        return;
    }
    set_light(light_wanted() ? LID_LIGHT_PCT : 0);
    uint8_t *px = room();
    if (!px) {
        return;
    }
    if (!lid_showing()) { /* set off: blank, once (with a full refresh: no ghosts left) */
        if (!s_blank || force) {
            s_blank = true;
            memset(&s_was, 0, sizeof(s_was));
            ui_fb_target(px, w, h);
            ui_fb_clear(UI_WHITE);
            ui_fb_target(NULL, 0, 0);
            put(px, true);
        }
        return;
    }
    lid_t l;
    fill(&l);
    if (!force && !s_blank && !memcmp(&l, &s_was, sizeof(l))) {
        return;
    }
    s_blank = false;
    s_was = l;
    ui_fb_target(px, w, h);
    ui_fb_clear(UI_WHITE);
    /* the top line: signal and battery */
    for (int i = 0; l.bars > -2 && i < 4; i++) {
        int bh = i < l.bars ? 3 + i * 2 : 1;
        ui_fb_fill_rect(4 + i * 4, 13 - bh, 3, bh, UI_BLACK);
    }
    ui_fb_rect(w - 22, 4, 16, 9, UI_BLACK);
    ui_fb_fill_rect(w - 6, 7, 2, 3, UI_BLACK);
    ui_fb_fill_rect(w - 20, 6, l.batt > 0 ? (l.batt * 12 + 99) / 100 : 0, 5, UI_BLACK);
    if (l.alarm[0]) {
        center(&ui_font_small, w, 3, l.alarm);
    }
    ui_fb_target(NULL, 0, 0);
    big(px, px + LID_BYTES, w, 18, l.time);
    ui_fb_target(px, w, h);
    if (l.caller[0]) {
        center(&ui_font_std, w, 62, tr("Incoming call"));
        ui_fb_fill_rect(0, h - 46, w, 28, UI_BLACK);
        const ui_font_t *f = ui_font_fit(&ui_font_large, l.caller, w - 8);
        int tw = ui_text_width(f, l.caller);
        ui_text_draw_trunc(f, tw > w - 8 ? 4 : (w - tw) / 2, ui_text_center_y(f, h - 46, 28), l.caller, w - 8, UI_WHITE);
        center(&ui_font_small, w, h - 14, tr("Open to answer"));
        ui_fb_target(NULL, 0, 0);
        put(px, false);
        return;
    }
    center(&ui_font_std, w, 62, l.date);
    if (l.texts[0]) {
        center(&ui_font_bold, w, h - 40, l.texts);
    }
    if (l.news[0]) {
        center(&ui_font_std, w, h - 22, l.news);
    }
    ui_fb_target(NULL, 0, 0);
    put(px, false);
}

void lid_flat_battery(void)
{
    int w, h;
    uint8_t *px = room();
    if (!hal_lid_info(&w, &h) || w > LID_MAX || h > LID_MAX || !px) {
        return;
    }
    set_light(0);
    ui_fb_target(px, w, h);
    ui_fb_clear(UI_WHITE);
    /* a big empty battery, its last sliver, and a stroke through it */
    int bw = w * 5 / 8, bh = bw / 2, bx = (w - bw) / 2 - 3, by = h / 2 - bh + 4;
    for (int i = 0; i < 3; i++) {
        ui_fb_rect(bx + i, by + i, bw - 2 * i, bh - 2 * i, UI_BLACK);
    }
    ui_fb_fill_rect(bx + bw, by + bh / 3, 6, bh / 3, UI_BLACK);
    ui_fb_fill_rect(bx + 6, by + 6, 4, bh - 12, UI_BLACK);
    for (int i = -1; i <= 1; i++) {
        ui_fb_line(bx + bw / 2 + 10 + i, by - 6, bx + bw / 2 - 10 + i, by + bh + 6, UI_BLACK);
    }
    center(&ui_font_bold, w, by + bh + 14, tr("Please charge"));
    center(&ui_font_small, w, by + bh + 32, tr("The battery is empty."));
    ui_fb_target(NULL, 0, 0);
    s_blank = false;
    memset(&s_was, 0, sizeof(s_was));
    put(px, true);
}

int32_t lid_wait_ms(void)
{
    if (s_light && hal_time_ms() < s_show_until) { /* the light goes off when the showing ends */
        uint64_t now = hal_time_ms();
        int32_t end = (int32_t)(s_show_until - now);
        if (!lid_showing()) {
            return end;
        }
        int64_t into = tz_now() % 60;
        int32_t minute = (int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000);
        return end < minute ? end : minute;
    }
    if (!lid_showing()) {
        return -1;
    }
    int64_t into = tz_now() % 60;
    int32_t minute = (int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000);
    uint64_t now = hal_time_ms();
    if (!cfg_get_bool("lid.screen", true) && !call_ringing() && now < s_show_until) {
        int32_t end = (int32_t)(s_show_until - now); /* then it goes blank */
        return end < minute ? end : minute;
    }
    return minute;
}
