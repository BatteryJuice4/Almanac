/*
 * set_battuse — Settings ▸ Power ▸ Battery Use...: what used the battery today or over the
 * last seven days (os/battuse.h), each app, background job, radio and part with its share,
 * largest first; a tap tells how long it was on and how often it woke. Estimates: the
 * Almanac can't measure its current, so the page says so.
 */
#include <stdio.h>
#include <string.h>

#include "apps/settings/set_pages.h"
#include "os/battuse.h"
#include "os/os.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/form.h"
#include "ui/theme.h"

#define ROWS_MAX 48

enum { ID_TODAY = 1, ID_WEEK, ID_LIST, ID_NONE, ID_NOTE, ID_DONE };

static battuse_sum_t *s_sum;
static int s_n;
static uint64_t s_total;
static bool s_week;
static const char *s_rows[ROWS_MAX];
static void row_draw(int index, ui_rect_t r, bool selected);
static ui_list_t s_list = {.items = s_rows, .sel = -1, .draw_item = row_draw};

static ui_widget_t s_w[] = {
    {ID_TODAY, UI_PUSH, UI_F_ON, {6, 20, 60, 16}, "Today", NULL, 1, NULL, 0, UI_S_PUSH_SEGMENT},
    {ID_WEEK, UI_PUSH, 0, {66, 20, 60, 16}, "7 Days", NULL, 1, NULL, 0, UI_S_PUSH_SEGMENT},
    {ID_LIST, UI_LIST, 0, {0, 40, 240, 154}, NULL, NULL, 0, &s_list, UI_A_FILL},
    {ID_NONE, UI_LABEL, UI_F_CENTER, {20, 90, 200, 30}, "Nothing yet: it shows here after a while.",
     NULL, 0, NULL, UI_A_HCENTER | UI_A_VCENTER, UI_S_LABEL_WRAP},
    {ID_NOTE, UI_LABEL, 0, {6, 196, 228, 22},
     "Estimates from how long each part was on. Tap one for more.", &ui_font_small, 0, NULL,
     UI_A_BOTTOM | UI_A_WIDE, UI_S_LABEL_WRAP},
    {ID_DONE, UI_BUTTON, 0, {6, 220, 44, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Battery Use", .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0]))};

/* tenths of a percent of the total */
static int share(int i)
{
    return s_total ? (int)(s_sum[i].charge * 1000ull / s_total) : 0;
}

static void row_draw(int index, ui_rect_t r, bool selected)
{
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int pm = share(index);
    char pct[12];
    if (pm < 10) {
        snprintf(pct, sizeof(pct), "<1%%");
    } else {
        snprintf(pct, sizeof(pct), "%d%%", (pm + 5) / 10);
    }
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    int pw = 30, bar_w = r.w / 3;
    int bx = r.x + r.w - pw - bar_w - 6;
    ui_text_draw_trunc(&ui_font_std, r.x + 4, ty, tr(s_sum[index].name), bx - r.x - 10, fg);
    int fill = (bar_w * pm + 500) / 1000;
    int by = r.y + (r.h - 7) / 2;
    ui_fb_rect(bx, by, bar_w, 7, fg);
    if (fill > 0) {
        ui_fb_fill_rect(bx, by, fill, 7, fg);
    }
    int tw = ui_text_width(&ui_font_std, pct);
    ui_text_draw(&ui_font_std, r.x + r.w - tw - 4, ty, pct, fg);
}

static void fill(void)
{
    size_t mark = os_app_heap_mark();
    int days = s_week ? 7 : 1;
    battuse_day_t *d = os_app_alloc_raw((size_t)days * sizeof(*d));
    s_n = 0;
    s_total = 0;
    if (d && s_sum) {
        int got = battuse_read(d, days);
        s_n = battuse_sum(d, got, s_sum, ROWS_MAX, &s_total);
    }
    os_app_heap_release(mark); /* the days are summed: only s_sum stays */
    for (int i = 0; i < s_n; i++) {
        s_rows[i] = s_sum[i].name;
    }
    s_list.count = (int16_t)s_n;
    s_list.sel = -1;
    s_list.top = 0;
    ui_form_get(&s_form, ID_LIST)->flags = s_n ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_form, ID_NONE)->flags = (uint8_t)(UI_F_CENTER | (s_n ? UI_F_HIDDEN : 0));
}

static void show(void)
{
    fill();
    ui_form_draw(&s_form);
}

static void start(void)
{
    s_week = false;
    ui_form_get(&s_form, ID_TODAY)->flags = UI_F_ON;
    ui_form_get(&s_form, ID_WEEK)->flags = 0;
    s_sum = os_app_alloc_raw(ROWS_MAX * sizeof(*s_sum));
    battuse_save(false); /* up to now */
    show();
}

static void duration(uint32_t secs, char *out, size_t cap)
{
    if (secs < 60) {
        snprintf(out, cap, "%s", tr("under a minute"));
    } else if (secs < 3600) {
        snprintf(out, cap, tr("%u min"), (unsigned)(secs / 60));
    } else {
        snprintf(out, cap, tr("%u h %02u min"), (unsigned)(secs / 3600), (unsigned)(secs / 60 % 60));
    }
}

static void details(int i)
{
    const battuse_sum_t *s = &s_sum[i];
    char msg[320] = "", d[32], line[96];
    for (int k = BU_APP; k < BU_KINDS; k++) {
        if (!s->secs[k] && !(k == BU_BG && s->times)) {
            continue;
        }
        duration(s->secs[k], d, sizeof(d));
        if (k == BU_APP) {
            snprintf(line, sizeof(line), tr("On screen: %s"), d);
        } else if (k == BU_BG) {
            snprintf(line, sizeof(line),
                     s->times == 1 ? tr("In the background: %s, once") : tr("In the background: %s, %u times"),
                     d, (unsigned)s->times);
        } else if (k == BU_STANDBY) {
            snprintf(line, sizeof(line), tr(strcmp(s->name, "Standby") ? "Asleep: %s" : "Off: %s"), d);
        } else if (k == BU_CELL) {
            snprintf(line, sizeof(line), tr("On the network: %s"), d);
        } else {
            snprintf(line, sizeof(line), tr("On: %s"), d);
        }
        size_t n = strlen(msg);
        snprintf(msg + n, sizeof(msg) - n, "%s%s", n ? "\n" : "", line);
    }
    char title[BATTUSE_NAME + 8];
    snprintf(title, sizeof(title), "%s", tr(s->name));
    ui_alert(UI_ALERT_INFO, title, msg, "OK");
    ui_form_draw(&s_form);
}

static void handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_LIST && e->ctl.value >= 0 && e->ctl.value < s_n) {
        details(e->ctl.value);
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_TODAY:
    case ID_WEEK:
        if (s_week != (e->ctl.id == ID_WEEK)) {
            s_week = e->ctl.id == ID_WEEK;
            show();
        }
        break;
    case ID_DONE:
        os_switch_app(&power_app);
        break;
    default:
        break;
    }
}

const os_app_t battuse_app = {
    .name = "battuse",
    .title = "Battery Use",
    .start = start,
    .handle = handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
