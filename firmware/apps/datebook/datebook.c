/*
 * datebook — Date Book: a day view with hourly slots, a month view, and event details.
 *
 * Day view: untimed events first, then the day's events merged with empty slots from
 * 8:00 to 6:00 (12-hour, as on the classic devices). Tap an event to open it, an empty
 * slot to add an event at that hour. The week bar in the title row jumps between days;
 * the up/down buttons step a day (a month in month view).
 *
 * Every change is saved at once to data/datebook.ics (dbk_db.c), and the system alarm is
 * re-armed for the next reminder. Event Details > Record > Beam Event sends the event to
 * another Almanac; an event beamed here is added and its day shown.
 *
 * Contacts' birthdays (apps/address/bday.h) are shown above a day's events; they are no
 * events, and tapping one opens the contact.
 */
#include "apps/datebook/datebook.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/address.h"
#include "apps/address/bday.h"
#include "apps/datebook/dbk_db.h"
#include "apps/datebook/dbk_sub.h"
#include "apps/datebook/dbk_subs.h"
#include "apps/icons.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/alertsnd.h"
#include "os/beam.h"
#include "os/qr_act.h"
#include "os/find.h"
#include "os/priv.h"
#include "os/screenpic.h"
#include "os/dt.h"
#include "os/json.h"
#include "os/shortcuts.h"
#include "os/templates.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/form.h"
#include "ui/pick.h"
#include "pda.h"

#define TAG "datebook"

enum {
    CMD_NEW = 1,
    CMD_DELETE,
    CMD_BEAM,
    CMD_GOTO,
    CMD_ABOUT,
    CMD_TPL_NEW,
    CMD_TPL_SAVE,
    CMD_SUBS,
    CMD_SOUND,
};

#define ROW_H      16
#define LIST_Y     19
#define LIST_ROWS  12
#define FIRST_SLOT 8  /* 8:00 */
#define LAST_SLOT  18 /* 6:00 pm */
#define MAX_ROWS   64

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static int32_t s_day; /* the day being viewed */
static int s_month_y, s_month_m;

typedef struct {
    int16_t ev;  /* event index, -1 for an empty slot, ROW_BDAY - i for birthday i */
    int16_t min; /* slot time, or the event's local start that day (DBK_UNTIMED) */
} row_t;

#define ROW_BDAY (-2)
#define ROW_SUB  (-10000) /* ROW_SUB - j: s_subrefs[j], a subscribed calendar's date */
#define IS_SUB(ev)  ((ev) <= ROW_SUB)
#define IS_BDAY(ev) ((ev) <= ROW_BDAY && (ev) > ROW_SUB)
static const bday_t *s_bdays; /* on the app heap */
static int s_nbdays;

static row_t s_rows[MAX_ROWS];
static uint32_t s_subrefs[MAX_ROWS]; /* the day's subscribed dates (dbk_sub_day) */
static size_t s_sub_mark;            /* the app heap before the subscriptions */
static int s_nrows;

/* Event form. */
static int s_cur = -1; /* event being edited, -1 = new */
static int32_t s_occ;  /* the date it was opened on */
static dbk_event_t s_work;
static char *s_desc, *s_note; /* on the app heap */

static int32_t today(void)
{
    return dt_day_of(tz_now());
}

static void save(void)
{
    if (dbk_db_save() < 0) {
        ui_alert(UI_ALERT_ERROR, "Date Book", "Changes could not be saved. Storage may be full.",
                 "OK");
    }
    dbk_arm_alarm();
}

/* ---- Shared bottom row ----------------------------------------------------------------- */

enum {
    ID_TABLE = 1,
    ID_TABLE_SCROLL,
    ID_WEEK,
    ID_DAYV,
    ID_MONV,
    ID_NEW,
    ID_GOTO,
    ID_RO,
    ID_GRID,
    ID_PREV,
    ID_NEXT,
    ID_TODAY,
};

static const ui_menu_item_t s_rec_items[] = {{CMD_NEW, "New Event", 'N'},
                                             {CMD_TPL_NEW, "New from Template...", 'T'}};
static const ui_menu_item_t s_opt_items[] = {{CMD_GOTO, "Go to Date...", 'G'},
                                             {CMD_SUBS, "Subscriptions...", 0},
                                             {CMD_SOUND, "Alarm Sound...", 0},
                                             {CMD_ABOUT, "About Date Book", 0}};
static const ui_menu_t s_menus[] = {{"Record", s_rec_items, 2}, {"Options", s_opt_items, 4}};
static const ui_menubar_t s_menubar = {s_menus, 2};

/* ---- Day view -------------------------------------------------------------------------- */

static void day_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void week_draw(ui_widget_t *w);
static bool week_handle(ui_widget_t *w, const evt_t *e);

static const uint8_t s_cols[] = {44, 0};
static ui_table_t s_table = {0, 2, 0, -1, ROW_H, s_cols, day_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;
static bool week_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_week = {week_draw, week_handle, week_spot, 0};
static char s_day_title[16];

static ui_widget_t s_day_w[] = {
    {ID_TABLE, UI_TABLE, 0, {0, LIST_Y, 229, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_WEEK, UI_GADGET, 0, {102, 0, 138, 15}, NULL, NULL, 0, &s_week},
    {ID_DAYV, UI_PUSH, UI_F_ON, {4, 220, 34, 18}, "Day", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_MONV, UI_PUSH, 0, {37, 220, 46, 18}, "Month", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_NEW, UI_BUTTON, 0, {90, 220, 38, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_GOTO, UI_BUTTON, 0, {134, 220, 46, 18}, "Go To", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_RO,
     UI_LABEL,
     UI_F_RIGHT | UI_F_HIDDEN,
     {182, 224, 56, 11},
     "Read-only",
     &ui_font_small,
     0,
     NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static ui_form_t s_day_form = {
    .title = s_day_title,
    .widgets = s_day_w,
    .count = (int)(sizeof(s_day_w) / sizeof(s_day_w[0])),
    .menu = &s_menubar,
};

static void draw_bell(int x, int y, ui_color_t c)
{
    /* 7 x 8 bell. */
    ui_fb_hline(x + 3, y, 1, c);
    ui_fb_hline(x + 2, y + 1, 3, c);
    ui_fb_hline(x + 1, y + 2, 5, c);
    ui_fb_hline(x + 1, y + 3, 5, c);
    ui_fb_hline(x + 1, y + 4, 5, c);
    ui_fb_hline(x, y + 5, 7, c);
    ui_fb_hline(x + 3, y + 7, 1, c);
}

/* A cake with a candle, 9 x 9. */
static void draw_cake(int x, int y, ui_color_t c)
{
    ui_fb_hline(x + 4, y, 1, c);
    ui_fb_hline(x + 4, y + 2, 1, c);
    ui_fb_hline(x + 4, y + 3, 1, c);
    ui_fb_hline(x + 1, y + 4, 7, c);
    ui_fb_hline(x, y + 5, 1, c);
    ui_fb_hline(x + 8, y + 5, 1, c);
    ui_fb_fill_rect(x, y + 6, 9, 3, c);
}

static void short_time(int min, char *out, int cap)
{
    dt_format_time_tight((min / 60) % 24, min % 60, out, cap);
}

static void day_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    if (row >= s_nrows) {
        return;
    }
    const row_t *rw = &s_rows[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    int ty = ui_text_center_y(f, r.y, r.h);
    const dbk_event_t *e = rw->ev >= 0 ? dbk_db_get(rw->ev) : NULL;
    char s[16];
    if (IS_SUB(rw->ev)) { /* a subscribed calendar's: its name small at the right */
        uint32_t ref = s_subrefs[ROW_SUB - rw->ev];
        if (col == 0) {
            if (rw->min == DBK_UNTIMED) {
                int cx = r.x + 20, cy = r.y + r.h / 2; /* an open diamond */
                for (int i = 0; i < 4; i++) {
                    ui_fb_set_pixel(cx - i, cy - 3 + i, fg);
                    ui_fb_set_pixel(cx + i, cy - 3 + i, fg);
                    ui_fb_set_pixel(cx - i, cy + 3 - i, fg);
                    ui_fb_set_pixel(cx + i, cy + 3 - i, fg);
                }
            } else {
                short_time(rw->min, s, sizeof(s));
                ui_text_draw(f, r.x + r.w - 4 - ui_text_width(f, s), ty, s, fg);
            }
            return;
        }
        const char *cal = dbk_sub_cal_name(ref);
        int cw = ui_text_width(&ui_font_small, cal);
        cw = cw > r.w / 3 ? r.w / 3 : cw;
        ui_text_draw_trunc(&ui_font_small, r.x + r.w - 3 - cw, ui_text_center_y(&ui_font_small, r.y, r.h), cal,
                           cw, ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_ACCENT));
        const char *t = dbk_sub_summary(ref);
        ui_text_draw_trunc(f, r.x + 2, ty, *t ? t : "(no description)", r.w - cw - 10, fg);
        return;
    }
    if (rw->ev <= ROW_BDAY) {
        const bday_t *b = &s_bdays[ROW_BDAY - rw->ev];
        if (col == 0) {
            draw_cake(r.x + 16, r.y + 3, fg);
        } else if (priv_masked(b->priv)) {
            priv_draw_mask(r);
        } else {
            char title[BDAY_NAME + 16];
            bday_title(b, s_day, title, sizeof(title));
            ui_text_draw_trunc(f, r.x + 2, ty, title, r.w - 6, fg);
        }
        return;
    }
    if (col == 0) {
        if (e && rw->min == DBK_UNTIMED) {
            /* Diamond for an untimed event. */
            int cx = r.x + 20, cy = r.y + r.h / 2;
            for (int i = 0; i < 4; i++) {
                ui_fb_hline(cx - i, cy - 3 + i, 2 * i + 1, fg);
                ui_fb_hline(cx - i, cy + 3 - i, 2 * i + 1, fg);
            }
            return;
        }
        short_time(rw->min, s, sizeof(s));
        ui_text_draw(e ? &ui_font_bold : f, r.x + r.w - 4 - ui_text_width(e ? &ui_font_bold : f, s),
                     ty, s, fg);
        return;
    }
    if (!e) {
        ui_draw_dotted_hline(r.x + 2, r.y + r.h - 2, r.w - 4, ui_role(UI_ROLE_FIELD_LINE));
        return;
    }
    if (priv_masked(e->flags & DBK_F_PRIVATE)) {
        priv_draw_mask(r);
        return;
    }
    int right = r.x + r.w - 2;
    if (e->alarm != DBK_NO_ALARM) {
        draw_bell(right - 8, r.y + 4, fg);
        right -= 11;
    }
    const char *t = dbk_db_text(rw->ev, DBK_T_SUMMARY);
    ui_text_draw_trunc(f, r.x + 2, ty, *t ? t : "(no description)", right - r.x - 4, fg);
}

static void build_rows(void)
{
    int16_t idx[MAX_ROWS], st[MAX_ROWS];
    int n = dbk_db_day(s_day, idx, st, MAX_ROWS);
    int k = 0;
    for (int j = 0; j < n; j++) { /* Hide mode leaves private events out (os/priv.h) */
        if (priv_listed(dbk_db_get(idx[j])->flags & DBK_F_PRIVATE)) {
            idx[k] = idx[j];
            st[k++] = st[j];
        }
    }
    n = k;
    uint32_t refs[MAX_ROWS];
    int ns = dbk_sub_day(s_day, refs, MAX_ROWS - n);
    for (int j = 0; j < ns; j++) { /* subscribed dates among the events, by time */
        s_subrefs[j] = refs[j];
        int16_t at = dbk_sub_get(refs[j])->start;
        int p = n++;
        while (p > 0 && st[p - 1] > at) {
            idx[p] = idx[p - 1];
            st[p] = st[p - 1];
            p--;
        }
        idx[p] = (int16_t)(ROW_SUB - j);
        st[p] = at;
    }
    s_nrows = 0;
    for (int b = bday_on(s_bdays, s_nbdays, s_day, 0); b >= 0 && s_nrows < MAX_ROWS / 2;
         b = bday_on(s_bdays, s_nbdays, s_day, b + 1)) {
        if (priv_listed(s_bdays[b].priv)) {
            s_rows[s_nrows++] = (row_t){(int16_t)(ROW_BDAY - b), DBK_UNTIMED};
        }
    }
    int i = 0;
    while (i < n && st[i] == DBK_UNTIMED && s_nrows < MAX_ROWS) {
        s_rows[s_nrows++] = (row_t){idx[i], st[i]};
        i++;
    }
    for (int h = FIRST_SLOT; h <= LAST_SLOT && s_nrows < MAX_ROWS; h++) {
        while (i < n && st[i] < h * 60 && s_nrows < MAX_ROWS) {
            s_rows[s_nrows++] = (row_t){idx[i], st[i]};
            i++;
        }
        if (!(i < n && st[i] < (h + 1) * 60) && s_nrows < MAX_ROWS) {
            s_rows[s_nrows++] = (row_t){-1, (int16_t)(h * 60)};
        }
        while (i < n && st[i] < (h + 1) * 60 && s_nrows < MAX_ROWS) {
            s_rows[s_nrows++] = (row_t){idx[i], st[i]};
            i++;
        }
    }
    while (i < n && s_nrows < MAX_ROWS) {
        s_rows[s_nrows++] = (row_t){idx[i], st[i]};
        i++;
    }
}

/* Week bar: < S M T W T F S > */
#define WK_ARROW 13
#define WK_CELL  16

static void week_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_color_t ink = ui_role(UI_ROLE_TEXT);
    ui_draw_arrow_right(r.x + r.w - 9, r.y + 3, 9, ink);
    /* Left arrow: mirror of the right one. */
    for (int i = 0; i < 5; i++) {
        ui_fb_vline(r.x + 3 + i, r.y + 7 - i, 2 * i + 1, ink);
    }
    int y, m, d;
    dt_civil_from_days(s_day, &y, &m, &d);
    int cur = dt_week_col(dt_weekday(y, m, d));
    int32_t t = today();
    for (int i = 0; i < 7; i++) {
        ui_rect_t c = ui_rect(r.x + WK_ARROW + i * WK_CELL, r.y, WK_CELL, r.h);
        bool sel = i == cur;
        if (sel) {
            ui_fb_fill_rect(c.x + 1, c.y + 1, c.w - 2, c.h - 2, ui_role(UI_ROLE_SELECT_BG));
        }
        const char *s = ui_wday_letter(dt_col_wday(i));
        ui_draw_text_centered(&ui_font_bold, c, s,
                              ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
        if (s_day - cur + i == t) {
            ui_fb_hline(c.x + 3, c.y + c.h - 1, c.w - 6, ui_role(UI_ROLE_ACCENT));
        }
    }
}

static void show_day(int32_t day);

static bool week_handle(ui_widget_t *w, const evt_t *e)
{
    if (e->type != EVT_PEN_UP || !ui_rect_contains(&w->r, e->pen.x, e->pen.y)) {
        return true;
    }
    int x = e->pen.x - w->r.x;
    int y, m, d;
    dt_civil_from_days(s_day, &y, &m, &d);
    int cur = dt_week_col(dt_weekday(y, m, d));
    if (x < WK_ARROW) {
        show_day(s_day - 7);
    } else if (x >= WK_ARROW + 7 * WK_CELL) {
        show_day(s_day + 7);
    } else {
        show_day(s_day - cur + (x - WK_ARROW) / WK_CELL);
    }
    return true;
}

/* The keys' places: the week before, its days, the week after. */
static bool week_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    int x = i == 0 ? 0 : WK_ARROW + (i - 1) * WK_CELL;
    *r = ui_rect(w->r.x + x, w->r.y, i == 0 || i == 8 ? w->r.w - WK_ARROW - 7 * WK_CELL : WK_CELL,
                 w->r.h);
    return i <= 8;
}

static void set_ro_label(ui_widget_t *w)
{
    w->flags = dbk_db_writable() ? (UI_F_RIGHT | UI_F_HIDDEN) : UI_F_RIGHT;
}

static void show_day(int32_t day)
{
    if (day < 0) {
        day = 0;
    }
    s_day = day;
    s_form = &s_day_form;
    int y, m, d;
    dt_civil_from_days(day, &y, &m, &d);
    char md[16];
    dt_format_month_day(m, d, md, sizeof(md));
    snprintf(s_day_title, sizeof(s_day_title), dt_order() == DT_MDY ? "%s, %02d" : "%s %02d", md,
             y % 100);
    build_rows();
    s_table.rows = (int16_t)s_nrows;
    s_table.sel = -1;
    s_table.top = 0;
    ui_form_set_on(&s_day_form, ID_DAYV, true);
    set_ro_label(&s_day_w[7]);
    s_day_w[5].flags = dbk_db_writable() ? 0 : UI_F_DISABLED;
    ui_form_draw(&s_day_form);
}

/* ---- Month view ------------------------------------------------------------------------ */

#define M_X    1
#define M_Y    19
#define M_HEAD 14
/* Cells are 34 x 30 in the 240 x 240 design; the grid (anchored) shares out a bigger area. */
#define M_CW_DESIGN 34
#define M_CH_DESIGN 30
#define M_CW        (s_month_w[0].r.w / 7)
#define M_CH        ((s_month_w[0].r.h - M_HEAD) / 6)

static void month_draw_grid(ui_widget_t *w);
static bool month_handle(ui_widget_t *w, const evt_t *e);
static bool month_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_mgrid = {month_draw_grid, month_handle, month_spot, 0};
static char s_month_title[20];

static ui_widget_t s_month_w[] = {
    {ID_GRID, UI_GADGET, 0, {M_X, M_Y, 7 * M_CW_DESIGN, M_HEAD + 6 * M_CH_DESIGN}, NULL, NULL, 0, &s_mgrid, UI_A_WIDE | UI_A_TALL},
    {ID_PREV, UI_REPEAT, 0, {194, 0, 20, 14}, "<", &ui_font_bold, 0, NULL, UI_A_RIGHT},
    {ID_NEXT, UI_REPEAT, 0, {218, 0, 20, 14}, ">", &ui_font_bold, 0, NULL, UI_A_RIGHT},
    {ID_DAYV, UI_PUSH, 0, {4, 220, 34, 18}, "Day", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_MONV, UI_PUSH, UI_F_ON, {37, 220, 46, 18}, "Month", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_TODAY, UI_BUTTON, 0, {90, 220, 46, 18}, "Today", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_GOTO, UI_BUTTON, 0, {142, 220, 46, 18}, "Go To", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_month_form = {
    .title = s_month_title,
    .widgets = s_month_w,
    .count = (int)(sizeof(s_month_w) / sizeof(s_month_w[0])),
    .menu = &s_menubar,
};

static int32_t month_cell_day(int i)
{
    return dt_days_from_civil(s_month_y, s_month_m, 1) -
           dt_week_col(dt_weekday(s_month_y, s_month_m, 1)) + i;
}

static void month_draw_grid(ui_widget_t *w)
{
    ui_color_t ink = ui_role(UI_ROLE_TEXT), frame = ui_role(UI_ROLE_FRAME);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    for (int c = 0; c < 7; c++) {
        const char *s = ui_wday_letter(dt_col_wday(c));
        ui_draw_text_centered(&ui_font_bold, ui_rect(M_X + c * M_CW, M_Y, M_CW, M_HEAD), s, ink);
    }
    int gy = M_Y + M_HEAD;
    for (int r = 0; r <= 6; r++) {
        ui_fb_hline(M_X, gy + r * M_CH, 7 * M_CW + 1, frame);
    }
    for (int c = 0; c <= 7; c++) {
        ui_fb_vline(M_X + c * M_CW, gy, 6 * M_CH, frame);
    }
    int32_t t = today();
    int16_t idx[8];
    for (int i = 0; i < 42; i++) {
        int32_t day = month_cell_day(i);
        int y, m, d;
        dt_civil_from_days(day, &y, &m, &d);
        int x0 = M_X + (i % 7) * M_CW, y0 = gy + (i / 7) * M_CH;
        if (m != s_month_m) {
            continue; /* other months stay blank */
        }
        char s[12];
        snprintf(s, sizeof(s), "%d", d);
        if (day == t) {
            ui_fb_fill_rect(x0 + 1, y0 + 1, ui_text_width(&ui_font_std, s) + 5, 14,
                            ui_role(UI_ROLE_SELECT_BG));
            ui_text_draw(&ui_font_std, x0 + 3, y0 + 3, s, ui_role(UI_ROLE_SELECT_TEXT));
        } else {
            ui_text_draw(&ui_font_std, x0 + 3, y0 + 3, s, ink);
        }
        if (day == s_day) {
            ui_fb_rect(x0 + 1, y0 + 1, M_CW - 1, M_CH - 1, frame);
        }
        int n = dbk_db_day(day, idx, NULL, 8), k = 0;
        int b = bday_on(s_bdays, s_nbdays, day, 0);
        while (b >= 0 && !priv_listed(s_bdays[b].priv)) {
            b = bday_on(s_bdays, s_nbdays, day, b + 1);
        }
        if (b >= 0) { /* one mark, however many birthdays */
            draw_cake(x0 + M_CW - 11, y0 + 3, ui_role(UI_ROLE_ACCENT));
        }
        uint32_t refs[4];
        int ns = dbk_sub_day(day, refs, 4);
        for (int j = 0; j < ns && k < 4; j++) { /* subscribed dates: the same marks, after */
            int mx = x0 + 4 + k++ * 7, my = y0 + M_CH - 7;
            if (dbk_sub_get(refs[j])->start == DBK_UNTIMED) {
                ui_fb_rect(mx, my, 5, 4, ui_role(UI_ROLE_TEXT));
            } else {
                ui_fb_fill_rect(mx, my, 5, 4, ui_role(UI_ROLE_TEXT));
            }
        }
        for (int j = 0; j < n && k < 4; j++) {
            const dbk_event_t *e = dbk_db_get(idx[j]);
            if (!priv_listed(e->flags & DBK_F_PRIVATE)) {
                continue;
            }
            int mx = x0 + 4 + k++ * 7, my = y0 + M_CH - 7;
            if (e->start == DBK_UNTIMED) {
                ui_fb_rect(mx, my, 5, 4, ui_role(UI_ROLE_ACCENT));
            } else {
                ui_fb_fill_rect(mx, my, 5, 4, ui_role(UI_ROLE_ACCENT));
            }
        }
    }
}

static bool month_handle(ui_widget_t *w, const evt_t *e)
{
    if (e->type != EVT_PEN_UP || !ui_rect_contains(&w->r, e->pen.x, e->pen.y)) {
        return true;
    }
    int y = e->pen.y - (M_Y + M_HEAD);
    if (y < 0) {
        return true;
    }
    int i = (y / M_CH) * 7 + (e->pen.x - M_X) / M_CW;
    if (i < 0 || i >= 42) {
        return true;
    }
    int32_t day = month_cell_day(i);
    int yy, mm, dd;
    dt_civil_from_days(day, &yy, &mm, &dd);
    if (mm == s_month_m) {
        ui_form_keys_at(&s_day_form, ID_TABLE); /* where a phone's keys go on */
        show_day(day);
    }
    return true;
}

/* The keys' places: the days, the 1st being 0. */
static bool month_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    (void)w;
    int c = i + (int)(dt_days_from_civil(s_month_y, s_month_m, 1) - month_cell_day(0));
    *r = ui_rect(M_X + (c % 7) * M_CW, M_Y + M_HEAD + (c / 7) * M_CH, M_CW + 1, M_CH + 1);
    return i < dt_days_in_month(s_month_y, s_month_m);
}

static void show_month(int y, int m)
{
    if (y < 1970) {
        y = 1970;
        m = 1;
    }
    s_month_y = y;
    s_month_m = m;
    int sy, sm, sd;
    dt_civil_from_days(s_day, &sy, &sm, &sd);
    s_mgrid.at = (int16_t)(sy == y && sm == m ? sd - 1 : 0);
    s_form = &s_month_form;
    dt_format_month_year(y, m, s_month_title, sizeof(s_month_title));
    ui_form_set_on(&s_month_form, ID_MONV, true);
    ui_form_draw(&s_month_form);
}

static void step_month(int dir)
{
    int y = s_month_y, m = s_month_m + dir;
    if (m < 1) {
        m = 12;
        y--;
    } else if (m > 12) {
        m = 1;
        y++;
    }
    show_month(y, m);
}

/* ---- Event form ------------------------------------------------------------------------ */

enum {
    ID_DESC_L = 1,
    ID_DESC,
    ID_DATE_L,
    ID_DATE,
    ID_TIME_L,
    ID_TIME,
    ID_ALARM_L,
    ID_ALARM,
    ID_SOUND,
    ID_REPEAT_L,
    ID_REPEAT,
    ID_WITH_L,
    ID_WITH,
    ID_NOTE,
    ID_OK,
    ID_CANCEL,
    ID_DEL,
    ID_PRIV,
};

static ui_field_t s_desc_field = {NULL, DBK_TEXT_MAX, 0, 0, 0, true, true, 0};
static ui_field_t s_note_field = {
    .cap = DBK_NOTE_MAX + 1, .multiline = true, .editable = true, .hint = "Note"};

static const char *const s_alarm_items[] = {
    "None",          "At start time", "5 minutes before", "15 minutes before", "30 minutes before",
    "1 hour before", "1 day before"};
static const int16_t s_alarm_mins[] = {DBK_NO_ALARM, 0, 5, 15, 30, 60, 1440};
static ui_list_t s_alarm_list = {s_alarm_items, 7, 0, 0, NULL};
static const char *const s_repeat_items[] = {"None", "Daily", "Weekly", "Monthly", "Yearly"};
static ui_list_t s_repeat_list = {s_repeat_items, 5, 0, 0, NULL};

static char s_date_text[20], s_time_text[32], s_alarm_text[32], s_repeat_text[24];
static char s_who[PEOPLE_TEXT], s_who_text[40]; /* who it is with (people.h) */
static char s_ev_sound[ALERTSND_SPEC]; /* its alarm's sound ("" = Date Book's) */
static int32_t s_edit_day;

static ui_widget_t s_ev_w[] = {
    {ID_DESC_L, UI_LABEL, 0, {4, 20, 100, 16}, "Description:", &ui_font_bold, 0, NULL},
    {ID_DESC, UI_FIELD, 0, {4, 36, 232, 32}, NULL, NULL, 0, &s_desc_field, UI_A_WIDE},
    {ID_DATE_L, UI_LABEL, UI_F_RIGHT, {4, 74, 56, 16}, "Date:", &ui_font_bold, 0, NULL},
    {ID_DATE, UI_BUTTON, 0, {64, 73, 110, 18}, s_date_text, NULL, 0, NULL},
    {ID_TIME_L, UI_LABEL, UI_F_RIGHT, {4, 96, 56, 16}, "Time:", &ui_font_bold, 0, NULL},
    {ID_TIME, UI_BUTTON, 0, {64, 95, 150, 18}, s_time_text, NULL, 0, NULL},
    {ID_ALARM_L, UI_LABEL, UI_F_RIGHT, {4, 119, 56, 16}, "Alarm:", &ui_font_bold, 0, NULL},
    {ID_ALARM, UI_POPUP, 0, {64, 119, 114, 16}, s_alarm_text, NULL, 0, &s_alarm_list, UI_A_WIDE},
    {ID_SOUND, UI_BUTTON, 0, {182, 118, 54, 18}, "Sound...", NULL, 0, NULL, UI_A_RIGHT},
    {ID_REPEAT_L, UI_LABEL, UI_F_RIGHT, {4, 139, 56, 16}, "Repeat:", &ui_font_bold, 0, NULL},
    {ID_REPEAT, UI_POPUP, 0, {64, 139, 170, 16}, s_repeat_text, NULL, 0, &s_repeat_list, UI_A_WIDE},
    {ID_WITH_L, UI_LABEL, UI_F_RIGHT, {4, 160, 56, 16}, "With:", &ui_font_bold, 0, NULL},
    {ID_WITH, UI_BUTTON, 0, {64, 159, 150, 18}, s_who_text, NULL, 0, NULL},
    {ID_NOTE, UI_FIELD, 0, {4, 182, 232, 32}, NULL, NULL, 0, &s_note_field, UI_A_WIDE},
    {ID_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DEL, UI_BUTTON, 0, {108, 220, 56, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PRIV, UI_CHECK, 0, {168, 220, 68, 18}, "Private", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_ev_rec[] = {{CMD_DELETE, "Delete Event...", 'D'},
                                          {CMD_BEAM, "Beam Event", 'B'},
                                          {CMD_TPL_SAVE, "Save as Template...", 0}};
static const ui_menu_t s_ev_menus[] = {{"Record", s_ev_rec, 3}, {"Options", s_opt_items + 1, 1}};
static const ui_menubar_t s_ev_menubar = {s_ev_menus, 2};

static ui_form_t s_ev_form = {
    .title = "Event Details",
    .widgets = s_ev_w,
    .count = (int)(sizeof(s_ev_w) / sizeof(s_ev_w[0])),
    .menu = &s_ev_menubar,
};

static void ev_texts(void)
{
    people_label(s_who, s_who_text, sizeof(s_who_text));
    int y, m, d;
    dt_civil_from_days(s_edit_day, &y, &m, &d);
    dt_format_date_wday(y, m, d, s_date_text, sizeof(s_date_text));
    if (s_work.start == DBK_UNTIMED) {
        snprintf(s_time_text, sizeof(s_time_text), "%s", tr("No Time"));
    } else {
        char a[12], b[12];
        dt_format_time(s_work.start / 60, s_work.start % 60, a, sizeof(a));
        int e = s_work.end % 1440;
        dt_format_time(e / 60, e % 60, b, sizeof(b));
        snprintf(s_time_text, sizeof(s_time_text), "%s - %s", a, b);
    }
    s_alarm_list.sel = -1;
    for (int i = 0; i < 7; i++) {
        if (s_alarm_mins[i] == s_work.alarm) {
            s_alarm_list.sel = (int16_t)i;
        }
    }
    if (s_alarm_list.sel >= 0) {
        snprintf(s_alarm_text, sizeof(s_alarm_text), "%s", tr(s_alarm_items[s_alarm_list.sel]));
    } else if (s_work.alarm % 1440 == 0) {
        snprintf(s_alarm_text, sizeof(s_alarm_text), tr("%d days before"), s_work.alarm / 1440);
    } else if (s_work.alarm % 60 == 0) {
        snprintf(s_alarm_text, sizeof(s_alarm_text), tr("%d hours before"), s_work.alarm / 60);
    } else {
        snprintf(s_alarm_text, sizeof(s_alarm_text), tr("%d minutes before"), s_work.alarm);
    }
    dbk_rule_text(&s_work, s_repeat_text, sizeof(s_repeat_text));
    ui_form_get(&s_ev_form, ID_ALARM)->text = s_alarm_text; /* a choice points it at its item */
    ui_form_get(&s_ev_form, ID_REPEAT)->text = s_repeat_text;
    ui_form_get(&s_ev_form, ID_SOUND)->flags = s_work.alarm == DBK_NO_ALARM ? UI_F_DISABLED : 0;
    s_repeat_list.sel =
        (int16_t)((s_work.flags & DBK_F_CUSTOM) || s_work.interval > 1 ? -1 : s_work.freq);
}

static void set_field(ui_field_t *fd, char *buf, const char *text)
{
    snprintf(buf, fd->cap, "%s", text);
    fd->buf = buf;
    fd->len = (uint16_t)strlen(buf);
    fd->cursor = fd->len;
    fd->top = 0;
}

static void show_event(int index, int32_t occ, int start, int end)
{
    s_cur = index;
    s_occ = occ;
    if (index >= 0) {
        s_work = *dbk_db_get(index);
        if (s_work.flags & DBK_F_PRIVATE) {
            screenpic_secret();
        }
        dbk_to_local(&s_work); /* the form shows device time */
        set_field(&s_desc_field, s_desc, dbk_db_text(index, DBK_T_SUMMARY));
        set_field(&s_note_field, s_note, dbk_db_text(index, DBK_T_NOTE));
        snprintf(s_who, sizeof(s_who), "%s", dbk_db_text(index, DBK_T_PEOPLE));
        snprintf(s_ev_sound, sizeof(s_ev_sound), "%s", dbk_db_text(index, DBK_T_SOUND));
    } else {
        memset(&s_work, 0, sizeof(s_work));
        s_work.day = occ;
        s_work.start = (int16_t)start;
        s_work.end = (int16_t)(start < 0 ? 0 : end);
        s_work.alarm = DBK_NO_ALARM;
        s_work.span = 1;
        s_work.interval = 1;
        s_work.until = DBK_FOREVER;
        set_field(&s_desc_field, s_desc, "");
        set_field(&s_note_field, s_note, "");
        s_who[0] = '\0';
        s_ev_sound[0] = '\0';
    }
    s_edit_day = occ;
    ev_texts();
    ui_form_get(&s_ev_form, ID_DEL)->flags = index >= 0 ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_ev_form, ID_PRIV)->flags = (s_work.flags & DBK_F_PRIVATE) ? UI_F_ON : 0;
    s_form = &s_ev_form;
    s_ev_form.focus = ID_DESC;
    ui_form_draw(&s_ev_form);
}

/* Moves a repeating pattern along with a new start date. */
static void move_rule(dbk_event_t *e, int32_t delta)
{
    if (e->freq == DBK_NONE || delta == 0 || (e->flags & DBK_F_CUSTOM)) {
        return;
    }
    int shift = (int)(((delta % 7) + 7) % 7);
    if (e->freq == DBK_WEEKLY && e->wdays) {
        unsigned m = e->wdays;
        e->wdays = (uint8_t)(((m << shift) | (m >> (7 - shift))) & 0x7f);
    } else if (e->freq == DBK_MONTHLY && e->mweek) {
        int y, mo, d;
        dt_civil_from_days(e->day + delta, &y, &mo, &d);
        e->wdays = (uint8_t)(1u << dt_weekday(y, mo, d));
        if (e->mweek > 0) {
            e->mweek = (int8_t)((d - 1) / 7 + 1);
        }
    }
    e->flags |= DBK_F_NEWRULE;
}

/* Weekdays of a new rule move with the date when the event's zone is a day apart. */
static void rotate_days(dbk_event_t *e, int32_t k)
{
    int shift = (int)(((k % 7) + 7) % 7);
    if (shift && (e->freq == DBK_WEEKLY || (e->freq == DBK_MONTHLY && e->mweek)) && e->wdays) {
        unsigned m = e->wdays;
        e->wdays = (uint8_t)(((m << shift) | (m >> (7 - shift))) & 0x7f);
    }
}

static void ev_ok(void)
{
    bool blank = strspn(s_desc, " \n") == strlen(s_desc);
    if (blank && s_cur < 0) {
        show_day(s_day); /* nothing written: no event */
        return;
    }
    for (char *p = s_desc; *p; p++) {
        if (*p == '\n') {
            *p = ' ';
        }
    }
    if (ui_form_get(&s_ev_form, ID_PRIV)->flags & UI_F_ON) {
        s_work.flags |= DBK_F_PRIVATE;
    } else {
        s_work.flags &= (uint8_t)~DBK_F_PRIVATE;
    }
    int32_t delta = s_edit_day - s_occ;
    move_rule(&s_work, delta);
    s_work.day += delta;
    int32_t view = s_edit_day;
    if (s_cur >= 0) {
        dbk_event_t *e = dbk_db_get(s_cur);
        int32_t local_day = s_work.day;
        dbk_from_local(&s_work); /* back to the event's own zone */
        if (s_work.flags & DBK_F_NEWRULE) {
            rotate_days(&s_work, s_work.day - local_day); /* days picked in local time */
        }
        if (!memcmp(e, &s_work, sizeof(s_work)) &&
            !strcmp(s_desc, dbk_db_text(s_cur, DBK_T_SUMMARY)) &&
            !strcmp(s_note, dbk_db_text(s_cur, DBK_T_NOTE)) &&
            !strcmp(s_who, dbk_db_text(s_cur, DBK_T_PEOPLE)) &&
            !strcmp(s_ev_sound, dbk_db_text(s_cur, DBK_T_SOUND))) {
            show_day(view); /* unchanged: the file keeps the event as it was */
            return;
        }
        uint32_t text = e->text;
        uint8_t keep = e->flags & DBK_F_LOCKED;
        *e = s_work;
        e->text = text;
        e->flags = (uint8_t)(e->flags | keep | DBK_F_DIRTY);
        if (!dbk_db_set_text(s_cur, s_desc, s_note) || !dbk_db_set_people(s_cur, s_who) ||
            !dbk_db_set_sound(s_cur, s_ev_sound)) {
            ui_alert(UI_ALERT_ERROR, "Date Book", "Not enough memory to save this change.", "OK");
        }
    } else if (dbk_db_add(&s_work, s_desc, s_note) < 0) {
        ui_alert(UI_ALERT_ERROR, "Date Book", "The date book is full.", "OK");
        show_day(s_day);
        return;
    } else {
        if (s_who[0]) {
            dbk_db_set_people(dbk_db_count() - 1, s_who);
        }
        if (s_ev_sound[0]) {
            dbk_db_set_sound(dbk_db_count() - 1, s_ev_sound);
        }
    }
    save();
    show_day(view);
}

static size_t s_db_mark; /* the app heap before the events */

/* Who it is with. The events fill the memory, and so does the address book: they give it
 * up meanwhile, and are read again (every change is in the file already). */
static void ev_people(void)
{
    dbk_db_close();
    os_app_heap_release(s_db_mark);
    people_edit(s_who, sizeof(s_who), PEOPLE_MAX);
    if (!dbk_db_init() || (dbk_db_load(), s_cur >= dbk_db_count())) {
        s_cur = -1; /* (cannot happen: it was open a moment ago) */
    }
    const dbk_event_t *e = s_cur >= 0 ? dbk_db_get(s_cur) : NULL;
    if (e) { /* where its parts are in memory now */
        s_work.list = e->list;
        s_work.text = e->text;
        s_work.ex_i = e->ex_i;
        s_work.rule = s_work.rule ? e->rule : NULL;
    }
    ev_texts();
    ui_form_draw(&s_ev_form);
}

static void ev_delete(void)
{
    if (s_cur < 0) {
        show_day(s_day);
        return;
    }
    const dbk_event_t *e = dbk_db_get(s_cur);
    if (e->freq != DBK_NONE) {
        int b = ui_alert(UI_ALERT_CONFIRM, "Delete Event",
                         "This event repeats. Delete only this date, or every date?",
                         "This Date|All|Cancel");
        if (b == 0) {
            dbk_db_exclude(s_cur, s_occ);
        } else if (b == 1) {
            if (!trash_event(s_cur) && !trash_gone_for_good()) {
                return;
            }
            dbk_db_remove(s_cur);
        } else {
            return;
        }
    } else {
        if (ui_alert(UI_ALERT_CONFIRM, "Delete Event", "Delete this event?", "OK|Cancel") != 0) {
            return;
        }
        if (!trash_event(s_cur) && !trash_gone_for_good()) {
            return;
        }
        dbk_db_remove(s_cur);
    }
    save();
    show_day(s_day);
}

static void open_event(int index)
{
    const dbk_event_t *e = dbk_db_get(index);
    if (!e) {
        return;
    }
    if (!dbk_db_writable()) {
        ui_alert(UI_ALERT_INFO, "Date Book", "The date book is read-only.", "OK");
        return;
    }
    if (e->shut) { /* os/seal.h: sealed with a key this device can't open */
        ui_alert(UI_ALERT_INFO, "Date Book", "This private event is encrypted, and the key to open it is not here.", "OK");
        return;
    }
    if (e->flags & DBK_F_LOCKED) {
        int b = ui_alert(UI_ALERT_INFO, "Date Book",
                         "This event's text is too long to edit here. It is kept as it is.",
                         "OK|Delete");
        if (b == 1) {
            s_cur = index;
            s_occ = s_day;
            ev_delete();
        }
        return;
    }
    show_event(index, s_day, 0, 0);
}

static void new_event(bool ask_time)
{
    if (!dbk_db_writable()) {
        return;
    }
    int start = -1, end = -1;
    if (ask_time) {
        int32_t t = today();
        if (s_day == t) {
            /* Suggest the next hour. */
            dt_t now;
            dt_from_secs(tz_now(), &now);
            start = now.hour < 23 ? (now.hour + 1) * 60 : -1;
            end = start + 60;
        }
        if (!ui_pick_time("Set Time", &start, &end)) {
            return;
        }
    }
    show_event(-1, s_day, start, end);
}

/* ---- Templates (os/templates.h) ----
 * {"text": "Stand-up", "start": 540, "minutes": 15, "alarm": 5, "note": "...",
 *  "private": true, "with": [{"id": "<vCard UID>", "name": "Ada Okafor"}]}: an event without
 * its date. No "start": no time; no "alarm": none. */

static void save_template(void)
{
    if (strspn(s_desc, " \n") == strlen(s_desc)) {
        ui_alert(UI_ALERT_INFO, "Save as Template", "Write the event first.", "OK");
        return;
    }
    char *text = tpl_text();
    if (!text) {
        return;
    }
    fs_writer_t w;
    fs_writer_open_mem(&w, text, TPL_BYTES - 1);
    fs_writer_puts(&w, "{\"text\": ");
    json_write_str(&w, s_desc);
    if (s_work.start != DBK_UNTIMED) {
        fs_writer_printf(&w, ", \"start\": %d, \"minutes\": %d", s_work.start,
                         s_work.end - s_work.start);
    }
    if (s_work.alarm != DBK_NO_ALARM) {
        fs_writer_printf(&w, ", \"alarm\": %d", s_work.alarm);
    }
    if (s_note[0]) {
        fs_writer_puts(&w, ", \"note\": ");
        json_write_str(&w, s_note);
    }
    bool priv = (ui_form_get(&s_ev_form, ID_PRIV)->flags & UI_F_ON) != 0;
    if (priv) {
        fs_writer_puts(&w, ", \"private\": true");
    }
    char uid[RECID_MAX], name[PERSON_NAME];
    for (int i = 0; people_get(s_who, i, uid, name); i++) {
        fs_writer_puts(&w, i ? ", {\"id\": " : ", \"with\": [{\"id\": ");
        json_write_str(&w, uid);
        fs_writer_puts(&w, ", \"name\": ");
        json_write_str(&w, name);
        fs_writer_puts(&w, "}");
    }
    fs_writer_puts(&w, s_who[0] ? "]}\n" : "}\n");
    int n = fs_writer_mem_end(&w);
    if (n < 0) {
        ui_alert(UI_ALERT_INFO, "Save as Template", "This is too long for a template.", "OK");
        return;
    }
    text[n] = '\0';
    tpl_save(TPL_EVENTS, ".json", s_desc, priv, text);
}

static void read_people(json_t *j)
{
    char key[8], uid[RECID_MAX], name[PERSON_NAME];
    json_arr_begin(j);
    while (!j->err && json_arr_next(j)) {
        uid[0] = name[0] = '\0';
        json_obj_begin(j);
        while (json_obj_key(j, key, sizeof(key))) {
            if (!strcmp(key, "id")) {
                json_get_str(j, uid, sizeof(uid));
            } else if (!strcmp(key, "name")) {
                json_get_str(j, name, sizeof(name));
            } else {
                json_skip(j);
            }
        }
        people_add(s_who, sizeof(s_who), uid, name);
    }
}

/* New from Template...: the event form filled in, on the day shown. */
static void new_from_template(void)
{
    char *text = tpl_text();
    if (!dbk_db_writable() ||
        !tpl_choose(TPL_EVENTS, ".json",
                    "There is no template yet. Open an event and choose Save as Template... in "
                    "its Record menu.",
                    text)) {
        return;
    }
    if (s_form == &s_month_form) {
        show_day(s_day);
    }
    show_event(-1, s_day, DBK_UNTIMED, DBK_UNTIMED);
    json_t j;
    char key[12];
    int32_t start = -1, mins = 60, alarm = DBK_NO_ALARM;
    bool priv = false;
    /* (Read into the note's room first: {date} and the others may make a text longer.) */
    json_init(&j, text, strlen(text));
    json_obj_begin(&j);
    while (!j.err && json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "text")) {
            char t[DBK_TEXT_MAX];
            json_get_str(&j, t, sizeof(t));
            shortcuts_fill(t, s_day, s_desc, DBK_TEXT_MAX);
        } else if (!strcmp(key, "note")) {
            /* unescaped, a text is never longer than it is in the file: it goes there */
            char *t = text + (j.p - text);
            json_get_str(&j, s_note, DBK_NOTE_MAX + 1);
            size_t n = strlen(s_note);
            memcpy(t, s_note, n + 1);
            shortcuts_fill(t, s_day, s_note, DBK_NOTE_MAX + 1);
        } else if (!strcmp(key, "start")) {
            json_get_int(&j, &start);
        } else if (!strcmp(key, "minutes")) {
            json_get_int(&j, &mins);
        } else if (!strcmp(key, "alarm")) {
            json_get_int(&j, &alarm);
        } else if (!strcmp(key, "private")) {
            json_get_bool(&j, &priv);
        } else if (!strcmp(key, "with")) {
            read_people(&j);
        } else {
            json_skip(&j);
        }
    }
    if (j.err) {
        ui_alert(UI_ALERT_WARNING, "Templates", "Part of that template could not be read.", "OK");
    }
    if (start >= 0 && start < 1440) {
        s_work.start = (int16_t)start;
        s_work.end = (int16_t)(start + (mins < 0 ? 0 : mins > 1440 ? 1440 : mins));
    }
    s_work.alarm = (int16_t)(alarm >= 0 && alarm <= 30000 ? alarm : DBK_NO_ALARM);
    ui_form_get(&s_ev_form, ID_PRIV)->flags = priv ? UI_F_ON : 0;
    s_desc_field.len = s_desc_field.cursor = (uint16_t)strlen(s_desc);
    s_note_field.len = s_note_field.cursor = (uint16_t)strlen(s_note);
    ev_texts();
    ui_form_draw(&s_ev_form);
}

/* ---- App ------------------------------------------------------------------------------- */

static void goto_date(void)
{
    int y, m, d;
    dt_civil_from_days(s_day, &y, &m, &d);
    if (ui_pick_date("Go to Date", &y, &m, &d)) {
        int32_t day = dt_days_from_civil(y, m, d);
        if (s_form == &s_month_form) {
            s_day = day;
            show_month(y, m);
        } else {
            show_day(day);
        }
    }
}

static char s_open_uid[96]; /* an event just beamed here: show its day at start */
static int s_find_open = -1; /* an event picked in Find: show its day at start */

/* The day to show an event on: its next date from today if it repeats, else its date. */
static int32_t show_day_of(int i)
{
    dbk_event_t e = *dbk_db_get(i);
    dbk_to_local(&e);
    if (e.freq != DBK_NONE && e.day < today()) {
        int32_t next = dbk_next_start(&e, today());
        if (next != DBK_NO_DAY) {
            return next;
        }
    }
    return e.day;
}

static void datebook_search(const char *text, find_hit_fn hit, void *ctx)
{
    /* (before the database, which takes all the memory there is) */
    char *buf = os_app_alloc_raw(FIND_SCAN_BUF);
    if (!dbk_db_init() || dbk_db_load() < 0) {
        return;
    }
    /* In file order: notes are read from the file in one pass. */
    find_scan_t look;
    find_scan_open(&look, DBK_FILE, text, buf, FIND_SCAN_BUF);
    for (int i = 0; i < dbk_db_count(); i++) {
        if (!priv_findable(dbk_db_get(i)->flags & DBK_F_PRIVATE) ||
            !find_scan(&look, dbk_db_get(i)->raw_off, dbk_db_get(i)->raw_len)) {
            continue;
        }
        if (find_match(dbk_db_text(i, DBK_T_SUMMARY), text) ||
            find_match(dbk_db_text(i, DBK_T_NOTE), text)) {
            int y, m, d;
            char date[16], label[64];
            dt_civil_from_days(show_day_of(i), &y, &m, &d);
            dt_format_date_short(y, m, d, date, sizeof(date));
            snprintf(label, sizeof(label), "%s  %.40s", date, dbk_db_text(i, DBK_T_SUMMARY));
            if (!hit(ctx, label, i)) {
                break;
            }
        }
    }
    find_scan_close(&look);
    dbk_db_close();
}

static void datebook_find_open(int ref)
{
    s_find_open = ref;
}

void datebook_find_setup(void)
{
    static const find_source_t src = {"Date Book", &datebook_app, datebook_search,
                                      datebook_find_open};
    find_register(&src);
}

static int fill_event(char *out, int cap, void *ctx)
{
    return dbk_db_export(*(const int *)ctx, out, cap);
}

static void beam_event(void)
{
    if (s_form != &s_ev_form) {
        return;
    }
    if (s_cur < 0) {
        ui_alert(UI_ALERT_INFO, "Beam Event", "Tap OK to save the event first.", "OK");
        return;
    }
    int i = s_cur;
    const char *title = dbk_db_text(i, DBK_T_SUMMARY);
    beam_send_fill(BEAM_EVENT, title[0] ? title : "Event", fill_event, &i);
}

/* An event beamed here (beam.h): added to datebook.ics, its day shown at start. */
static bool datebook_receive(const char *body, int len)
{
    if (dbk_db_import(body, len, s_open_uid, sizeof(s_open_uid)) < 0) {
        s_open_uid[0] = '\0';
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The event could not be saved.", "OK");
        return false;
    }
    dbk_arm_alarm(); /* it may have a reminder */
    return true;
}

void datebook_beam_setup(void)
{
    beam_register(BEAM_EVENT, &datebook_app, datebook_receive);
    qr_act_register("datebook", &datebook_app, datebook_receive); /* docs/qr.md */
}

static void datebook_start(void)
{
    s_desc = os_app_alloc(DBK_TEXT_MAX);
    s_note = os_app_alloc(DBK_NOTE_MAX + 1);
    s_nbdays = bday_load(&s_bdays); /* before the events take the rest of the memory */
    if (s_desc && s_note) {
        dbk_subs_refresh_due(); /* subscriptions due for a download, or to read again */
    }
    s_sub_mark = os_app_heap_mark();
    dbk_sub_load(); /* their dates, before the events too */
    s_db_mark = os_app_heap_mark();
    if (!s_desc || !s_note || !dbk_db_init()) {
        ui_alert(UI_ALERT_ERROR, "Date Book", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    s_desc_field.buf = s_desc;
    s_note_field.buf = s_note;
    dbk_db_load();
    s_cur = -1;
    int32_t first = today();
    int got = s_open_uid[0] ? dbk_db_find_uid(s_open_uid) : -1;
    if (got >= 0) {
        dbk_event_t e = *dbk_db_get(got);
        dbk_to_local(&e);
        first = e.day;
    }
    s_open_uid[0] = '\0';
    if (s_find_open >= 0 && s_find_open < dbk_db_count()) {
        first = show_day_of(s_find_open);
    }
    s_find_open = -1;
    show_day(first);
    if (!dbk_db_writable()) {
        ui_alert(UI_ALERT_WARNING, "Date Book",
                 "datebook.ics could not be read in full. The date book is read-only until "
                 "the file is fixed.",
                 "OK");
    }
}

/* Options > Subscriptions...: the page needs the memory the events hold (it reads calendars
 * with the same store); everything is loaded again after. */
static void subscriptions(void)
{
    dbk_db_close();
    os_app_heap_release(s_sub_mark);
    dbk_subs_page();
    dbk_sub_load();
    s_db_mark = os_app_heap_mark();
    if (!dbk_db_init()) {
        os_switch_app(os_home());
        return;
    }
    dbk_db_load();
    if (s_form == &s_month_form) {
        ui_form_draw(&s_month_form);
    } else {
        show_day(s_day);
    }
}

static void datebook_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_NEW:
            if (s_form != &s_ev_form) {
                if (s_form == &s_month_form) {
                    show_day(s_day);
                }
                new_event(true);
            }
            break;
        case CMD_TPL_NEW:
            if (s_form != &s_ev_form) {
                new_from_template();
            }
            break;
        case CMD_TPL_SAVE:
            save_template();
            break;
        case CMD_DELETE:
            ev_delete();
            break;
        case CMD_BEAM:
            beam_event();
            break;
        case CMD_GOTO:
            if (s_form != &s_ev_form) {
                goto_date();
            }
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Date Book", "Events are kept in data/datebook.ics.", "OK");
            break;
        case CMD_SUBS:
            if (s_form != &s_ev_form) {
                subscriptions();
            }
            break;
        case CMD_SOUND: {
            char spec[ALERTSND_SPEC];
            snprintf(spec, sizeof(spec), "%s", dbk_alarm_sound()[0] ? dbk_alarm_sound() : "system");
            if (alertsnd_pick("Alarm Sound", "", ALERTSND_ALARM, ALERTSND_PICK_SYSTEM, spec,
                              sizeof(spec))) {
                dbk_set_alarm_sound(strcmp(spec, "system") ? spec : "");
            }
            ui_form_draw(s_form);
            break;
        }
        }
        return;
    }
    if (s_form == &s_ev_form) {
        if (e->type == EVT_CTL_SELECT) {
            switch (e->ctl.id) {
            case ID_OK:
                ev_ok();
                break;
            case ID_CANCEL:
                show_day(s_day);
                break;
            case ID_DEL:
                ev_delete();
                break;
            case ID_WITH:
                ev_people();
                break;
            case ID_SOUND:
                /* Default: Date Book's sound (Options ▸ Alarm Sound...) */
                alertsnd_pick("Alarm Sound", "", ALERTSND_ALARM, ALERTSND_PICK_DEFAULT, s_ev_sound,
                              sizeof(s_ev_sound));
                ui_form_draw(&s_ev_form);
                break;
            case ID_DATE: {
                int y, m, d;
                dt_civil_from_days(s_edit_day, &y, &m, &d);
                if (ui_pick_date("Set Date", &y, &m, &d)) {
                    s_edit_day = dt_days_from_civil(y, m, d);
                    ev_texts();
                    ui_form_draw_widget(&s_ev_form, ID_DATE);
                }
                break;
            }
            case ID_TIME: {
                int start = s_work.start, end = s_work.end;
                if (ui_pick_time("Set Time", &start, &end)) {
                    s_work.start = (int16_t)start;
                    s_work.end = (int16_t)(start < 0 ? 0 : end);
                    s_work.span = 1;
                    ev_texts();
                    ui_form_draw_widget(&s_ev_form, ID_TIME);
                }
                break;
            }
            }
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_ALARM) {
            s_work.alarm = s_alarm_mins[e->ctl.value];
            ev_texts();
            ui_form_draw_widget(&s_ev_form, ID_ALARM);
            ui_form_draw_widget(&s_ev_form, ID_SOUND);
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_REPEAT) {
            int f = e->ctl.value;
            if (f != s_work.freq || (s_work.flags & DBK_F_CUSTOM) || s_work.interval > 1) {
                s_work.freq = (uint8_t)f;
                s_work.interval = 1;
                s_work.until = DBK_FOREVER;
                s_work.mweek = 0;
                s_work.wdays = 0;
                if (f == DBK_WEEKLY) {
                    /* On the opened date's weekday; ev_ok() moves it with a new date. */
                    int y, m, d;
                    dt_civil_from_days(s_occ, &y, &m, &d);
                    s_work.wdays = (uint8_t)(1u << dt_weekday(y, m, d));
                }
                s_work.flags = (uint8_t)((s_work.flags & ~DBK_F_CUSTOM) | DBK_F_NEWRULE);
            }
            ev_texts();
            ui_form_draw_widget(&s_ev_form, ID_REPEAT);
        }
        return;
    }

    /* Day and month views. */
    const bool phone = hal_keypad() == HAL_KEYPAD_PHONE;
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_DAYV:
            show_day(s_day);
            break;
        case ID_MONV: {
            int y, m, d;
            dt_civil_from_days(s_day, &y, &m, &d);
            show_month(y, m);
            break;
        }
        case ID_NEW:
            new_event(true);
            break;
        case ID_GOTO:
            goto_date();
            break;
        case ID_TODAY: {
            int y, m, d;
            s_day = today();
            dt_civil_from_days(s_day, &y, &m, &d);
            show_month(y, m);
            break;
        }
        }
    } else if (e->type == EVT_CTL_REPEAT && (e->ctl.id == ID_PREV || e->ctl.id == ID_NEXT)) {
        step_month(e->ctl.id == ID_PREV ? -1 : 1);
    } else if (e->type == EVT_TBL_SELECT && s_form == &s_day_form) {
        if (e->ctl.value < s_nrows) {
            const row_t *r = &s_rows[e->ctl.value];
            const bday_t *b = IS_BDAY(r->ev) ? &s_bdays[ROW_BDAY - r->ev] : NULL;
            if (IS_SUB(r->ev)) {
                dbk_subs_show(s_subrefs[ROW_SUB - r->ev]);
                s_table.sel = -1;
                ui_form_draw(&s_day_form);
            } else if (b && priv_masked(b->priv) && !priv_unlock()) {
                s_table.sel = -1;
                ui_form_draw(&s_day_form);
            } else if (b) {
                address_open(b->rec);
            } else if (r->ev >= 0 && priv_masked(dbk_db_get(r->ev)->flags & DBK_F_PRIVATE) &&
                !priv_unlock()) {
                s_table.sel = -1;
                ui_form_draw(&s_day_form);
            } else if (r->ev >= 0) {
                open_event(r->ev);
            } else if (dbk_db_writable()) {
                show_event(-1, s_day, r->min, r->min + 60);
            }
        }
    } else if (phone && e->type == EVT_KEY_DOWN &&
               (e->key.code == KEY_LEFT || e->key.code == KEY_RIGHT)) {
        /* Nothing further that way on the screen: the day before or after. */
        int dir = e->key.code == KEY_LEFT ? -1 : 1;
        if (s_form == &s_day_form) {
            show_day(s_day + dir);
        } else if (s_month_form.kfocus == ID_GRID) {
            int at = s_mgrid.at + dir;
            if (at < 0) {
                step_month(-1);
                s_mgrid.at = (int16_t)(dt_days_in_month(s_month_y, s_month_m) - 1);
            } else if (at >= dt_days_in_month(s_month_y, s_month_m)) {
                step_month(1);
                s_mgrid.at = 0;
            } else {
                s_mgrid.at = (int16_t)at;
            }
            ui_form_draw_widget(&s_month_form, ID_GRID);
        }
    } else if (!phone && e->type == EVT_KEY_DOWN &&
               (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
        int dir = e->key.code == KEY_UP ? -1 : 1;
        if (s_form == &s_month_form) {
            step_month(dir);
        } else {
            show_day(s_day + dir);
        }
    } else if (e->type == EVT_CHAR && e->key.code > ' ' && s_form == &s_day_form &&
               dbk_db_writable()) {
        show_event(-1, s_day, -1, -1); /* writing starts an untimed event */
        ui_field_insert(&s_ev_form, ID_DESC, e->key.code);
    }
}

static void datebook_stop(void)
{
    /* An open event form is kept, like OK. */
    if (s_form == &s_ev_form && dbk_db_writable()) {
        ev_ok();
    }
    dbk_db_close();
}

void datebook_init(void)
{
    alarm_set_rearm(ALARM_DATEBOOK, dbk_arm_alarm);
    dbk_arm_alarm();
}

const os_app_t datebook_app = {
    .name = "datebook",
    .title = "Date Book",
    .start = datebook_start,
    .handle = datebook_handle,
    .stop = datebook_stop,
    .draw_icon = icon_datebook,
    .flags = OS_APP_NEEDS_CARD | OS_APP_LETTERS,
    .categories = PDA_CAT_ORGANIZER,
};
