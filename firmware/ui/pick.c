#include "ui/pick.h"

#include <stdio.h>

#include "hal.h"
#include "os/dt.h"
#include "os/os.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/form.h"

/* Runs `f` as a modal form: events go to `handle` until it returns false. */
/* `saved`: the caller saved the app area before setting the form up (changing a push
 * button draws it at once). */
static void (*s_moved)(void); /* a phone's arrows moved in a list: what is chosen follows */

/* `at`: the control a phone's keys begin on. */
static void run_modal(ui_form_t *f, bool (*handle)(const evt_t *e), bool saved, uint16_t at)
{
    f->focus = 0;
    if (hal_keypad() == HAL_KEYPAD_PHONE) {
        f->kfocus = at;
        f->kauto = false;
    }
    ui_form_draw(f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(f);
            continue;
        }
        if (ui_form_handle(f, &e)) {
            if (s_moved && e.type == EVT_KEY_DOWN && hal_keypad() == HAL_KEYPAD_PHONE) {
                s_moved();
            }
            continue;
        }
        if (!handle(&e)) {
            break;
        }
    }
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
}

/* ---- Date ------------------------------------------------------------------------------ */

enum {
    ID_D_PREV = 1,
    ID_D_YEAR,
    ID_D_NEXT,
    ID_D_MON0, /* ..ID_D_MON0 + 11 */
    ID_D_GRID = ID_D_MON0 + 12,
    ID_D_CANCEL,
    ID_D_TODAY,
};

#define GRID_X0 8 /* in the 240 x 240 design; the picker stays centred in a bigger area */
#define GRID_Y  86
#define GRID_X  (s_date_w[ID_GRID_INDEX].r.x)
#define CELL_W  32
#define CELL_H  18
#define HEAD_H  14

static int s_y, s_m, s_d;
static bool s_chosen;
static int s_press = -1; /* day under the pen */
static char s_year_text[8];

static void grid_draw(ui_widget_t *w);
static bool grid_handle(ui_widget_t *w, const evt_t *e);
static bool grid_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_grid = {grid_draw, grid_handle, grid_spot, 0};

#define MON(i)                                                                                     \
    {(uint16_t)(ID_D_MON0 + (i)),                                                                  \
     UI_PUSH,                                                                                      \
     0,                                                                                            \
     {(int16_t)(6 + ((i) % 6) * 38), (int16_t)(44 + ((i) / 6) * 17), 39, 18},                      \
     NULL,                                                                                         \
     NULL,                                                                                         \
     1,                                                                                            \
     NULL,                                                                                         \
     UI_A_HCENTER}

#define ID_GRID_INDEX 15 /* PREV, YEAR, NEXT, 12 months */
static ui_widget_t s_date_w[] = {
    {ID_D_PREV, UI_REPEAT, 0, {70, 21, 22, 18}, "<", &ui_font_bold, 0, NULL, UI_A_HCENTER},
    {ID_D_YEAR,
     UI_LABEL,
     UI_F_CENTER,
     {94, 22, 52, 16},
     s_year_text,
     &ui_font_bold,
     0,
     NULL,
     UI_A_HCENTER},
    {ID_D_NEXT, UI_REPEAT, 0, {148, 21, 22, 18}, ">", &ui_font_bold, 0, NULL, UI_A_HCENTER},
    MON(0),
    MON(1),
    MON(2),
    MON(3),
    MON(4),
    MON(5),
    MON(6),
    MON(7),
    MON(8),
    MON(9),
    MON(10),
    MON(11),
    {ID_D_GRID,
     UI_GADGET,
     0,
     {GRID_X0, GRID_Y, 7 * CELL_W, HEAD_H + 6 * CELL_H},
     NULL,
     NULL,
     0,
     &s_grid,
     UI_A_HCENTER},
    {ID_D_CANCEL, UI_BUTTON, 0, {4, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_D_TODAY, UI_BUTTON, 0, {66, 220, 50, 18}, "Today", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_date_form = {
    .widgets = s_date_w,
    .count = (int)(sizeof(s_date_w) / sizeof(s_date_w[0])),
};

static int first_col(void)
{
    return dt_week_col(dt_weekday(s_y, s_m, 1));
}

static ui_rect_t day_rect(int day)
{
    int i = first_col() + day - 1;
    return ui_rect(GRID_X + (i % 7) * CELL_W, GRID_Y + HEAD_H + (i / 7) * CELL_H, CELL_W, CELL_H);
}

static void draw_day(int day, bool pressed)
{
    ui_rect_t r = day_rect(day);
    bool sel = day == s_d || pressed;
    ui_fb_fill_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2,
                    ui_role(sel ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    int ty, tm, td;
    dt_civil_from_days(dt_day_of(tz_now()), &ty, &tm, &td);
    if (ty == s_y && tm == s_m && td == day) {
        ui_fb_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, ui_role(UI_ROLE_FRAME));
    }
    char s[12];
    snprintf(s, sizeof(s), "%d", day);
    ui_draw_text_centered(&ui_font_std, r, s, ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
}

static bool grid_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    (void)w;
    *r = day_rect(i + 1);
    return i < dt_days_in_month(s_y, s_m);
}

static void grid_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    for (int c = 0; c < 7; c++) {
        const char *s = ui_wday_letter(dt_col_wday(c));
        ui_draw_text_centered(&ui_font_bold,
                              ui_rect(GRID_X + c * CELL_W, GRID_Y, CELL_W, HEAD_H - 2), s,
                              ui_role(UI_ROLE_TEXT));
    }
    ui_fb_hline(GRID_X, GRID_Y + HEAD_H - 2, 7 * CELL_W, ui_role(UI_ROLE_FRAME));
    for (int d = 1; d <= dt_days_in_month(s_y, s_m); d++) {
        draw_day(d, false);
    }
}

static int day_at(int x, int y)
{
    for (int d = 1; d <= dt_days_in_month(s_y, s_m); d++) {
        ui_rect_t r = day_rect(d);
        if (ui_rect_contains(&r, x, y)) {
            return d;
        }
    }
    return -1;
}

static bool grid_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    int d = day_at(e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_DOWN || e->type == EVT_PEN_MOVE) {
        if (d != s_press) {
            int old = s_press;
            s_press = d;
            if (old > 0) {
                draw_day(old, false);
            }
            if (d > 0) {
                draw_day(d, true);
            }
        }
    } else if (e->type == EVT_PEN_UP) {
        if (d > 0 && d == s_press) {
            s_d = d;
            evt_post_ctl(EVT_CTL_SELECT, ID_D_GRID, d);
        }
        s_press = -1;
    }
    return true;
}

static void date_refresh(void)
{
    int dim = dt_days_in_month(s_y, s_m);
    if (s_d > dim) {
        s_d = dim;
    }
    snprintf(s_year_text, sizeof(s_year_text), "%d", s_y);
    for (int i = 0; i < 12; i++) {
        ui_form_set_on(&s_date_form, (uint16_t)(ID_D_MON0 + i), i + 1 == s_m);
    }
}

static void date_redraw(void)
{
    date_refresh();
    ui_form_draw_widget(&s_date_form, ID_D_YEAR);
    for (int i = 0; i < 12; i++) {
        ui_form_draw_widget(&s_date_form, (uint16_t)(ID_D_MON0 + i));
    }
    ui_form_draw_widget(&s_date_form, ID_D_GRID);
}

static void step_month(int dir)
{
    s_m += dir;
    if (s_m < 1) {
        s_m = 12;
        s_y--;
    } else if (s_m > 12) {
        s_m = 1;
        s_y++;
    }
    s_y = s_y < 1970 ? 1970 : s_y > 2099 ? 2099 : s_y;
    date_redraw();
}

/* A phone's Left on the 1st and Right on the last day, and the ends of the rows: the next day
 * that way, in the next month if need be. Returns the month to step to. */
static int next_day(ui_gadget_t *g, int days, int key)
{
    g->at = (int16_t)(g->at + (key == KEY_LEFT ? -1 : 1));
    return g->at < 0 ? -1 : g->at >= days ? 1 : 0;
}

static bool sideways(const evt_t *e, const ui_form_t *f, uint16_t grid)
{
    return e->type == EVT_KEY_DOWN && (e->key.code == KEY_LEFT || e->key.code == KEY_RIGHT) &&
           hal_keypad() == HAL_KEYPAD_PHONE && f->kfocus == grid;
}

static bool date_handle(const evt_t *e)
{
    if (sideways(e, &s_date_form, ID_D_GRID)) {
        int to = next_day(&s_grid, dt_days_in_month(s_y, s_m), e->key.code);
        if (to) {
            step_month(to);
            s_grid.at = (int16_t)(to < 0 ? dt_days_in_month(s_y, s_m) - 1 : 0);
        }
        ui_form_draw_widget(&s_date_form, ID_D_GRID);
        return true;
    }
    if (e->type == EVT_CTL_REPEAT || (e->type == EVT_CTL_SELECT && e->ctl.id <= ID_D_NEXT)) {
        if (e->type == EVT_CTL_REPEAT && (e->ctl.id == ID_D_PREV || e->ctl.id == ID_D_NEXT)) {
            int y = s_y + (e->ctl.id == ID_D_PREV ? -1 : 1);
            if (y >= 1970 && y <= 2099) {
                s_y = y;
                date_redraw();
            }
        }
        return true;
    }
    if (e->type == EVT_CTL_SELECT) {
        if (e->ctl.id >= ID_D_MON0 && e->ctl.id < ID_D_MON0 + 12) {
            s_m = e->ctl.id - ID_D_MON0 + 1;
            date_redraw();
        } else if (e->ctl.id == ID_D_GRID) {
            s_chosen = true;
            return false;
        } else if (e->ctl.id == ID_D_TODAY) {
            dt_civil_from_days(dt_day_of(tz_now()), &s_y, &s_m, &s_d);
            s_chosen = true;
            return false;
        } else if (e->ctl.id == ID_D_CANCEL) {
            return false;
        }
    } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
        step_month(e->key.code == KEY_UP ? -1 : 1);
    }
    return true;
}

bool ui_pick_date(const char *title, int *y, int *m, int *d)
{
    s_y = *y < 1970 ? 1970 : *y > 2099 ? 2099 : *y;
    s_m = *m < 1 || *m > 12 ? 1 : *m;
    s_d = *d < 1 ? 1 : *d;
    s_chosen = false;
    s_press = -1;
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    s_date_form.title = title;
    for (int i = 0; i < 12; i++) {
        s_date_w[3 + i].text = dt_month_short[i];
    }
    date_refresh();
    s_grid.at = (int16_t)(s_d - 1);
    run_modal(&s_date_form, date_handle, saved, ID_D_GRID);
    if (s_chosen) {
        *y = s_y;
        *m = s_m;
        *d = s_d;
    }
    return s_chosen;
}

/* ---- Date ranges (revision 62) ------------------------------------------------------- */

enum {
    ID_R_PREV = 1,
    ID_R_MONTH,
    ID_R_NEXT,
    ID_R_FIRST_L,
    ID_R_LAST_L,
    ID_R_FIRST,
    ID_R_LAST,
    ID_R_GRID,
    ID_R_OK,
    ID_R_CANCEL,
    ID_R_DAYS,
};

#define R_GRID_Y 82
#define R_GRID_INDEX 7

static int32_t s_r[2];  /* the first and last day */
static int s_r_which;   /* the end the next tap sets: 0 first, 1 last */
static int s_r_max;     /* the longest range, 0: any */
static int s_ry, s_rm;  /* the month shown */
static bool s_r_done;
static int s_r_press = -1;
static char s_r_month[24], s_r_text[2][16], s_r_days[24];

static void range_grid_draw(ui_widget_t *w);
static bool range_grid_handle(ui_widget_t *w, const evt_t *e);
static bool range_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_range_grid = {range_grid_draw, range_grid_handle, range_spot, 0};

static ui_widget_t s_range_w[] = {
    {ID_R_PREV, UI_REPEAT, 0, {40, 21, 22, 18}, "<", &ui_font_bold, 0, NULL, UI_A_HCENTER},
    {ID_R_MONTH,
     UI_LABEL,
     UI_F_CENTER,
     {64, 22, 112, 16},
     s_r_month,
     &ui_font_bold,
     0,
     NULL,
     UI_A_HCENTER},
    {ID_R_NEXT, UI_REPEAT, 0, {178, 21, 22, 18}, ">", &ui_font_bold, 0, NULL, UI_A_HCENTER},
    {ID_R_FIRST_L, UI_LABEL, UI_F_CENTER, {12, 42, 104, 11}, "First day", &ui_font_small, 0, NULL,
     UI_A_HCENTER},
    {ID_R_LAST_L, UI_LABEL, UI_F_CENTER, {124, 42, 104, 11}, "Last day", &ui_font_small, 0, NULL,
     UI_A_HCENTER},
    {ID_R_FIRST, UI_PUSH, UI_F_ON, {12, 55, 104, 20}, s_r_text[0], &ui_font_bold, 1, NULL,
     UI_A_HCENTER},
    {ID_R_LAST, UI_PUSH, 0, {124, 55, 104, 20}, s_r_text[1], &ui_font_bold, 1, NULL,
     UI_A_HCENTER},
    {ID_R_GRID,
     UI_GADGET,
     0,
     {GRID_X0, R_GRID_Y, 7 * CELL_W, HEAD_H + 6 * CELL_H},
     NULL,
     NULL,
     0,
     &s_range_grid,
     UI_A_HCENTER},
    {ID_R_OK, UI_BUTTON, 0, {4, 220, 40, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_R_CANCEL, UI_BUTTON, 0, {50, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_R_DAYS, UI_LABEL, UI_F_RIGHT, {112, 222, 124, 14}, s_r_days, NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_range_form = {
    .widgets = s_range_w,
    .count = (int)(sizeof(s_range_w) / sizeof(s_range_w[0])),
};

#define R_GRID_X (s_range_w[R_GRID_INDEX].r.x)
#define R_GRID_TOP (s_range_w[R_GRID_INDEX].r.y)

static ui_rect_t range_day_rect(int day)
{
    int i = dt_week_col(dt_weekday(s_ry, s_rm, 1)) + day - 1;
    return ui_rect(R_GRID_X + (i % 7) * CELL_W, R_GRID_TOP + HEAD_H + (i / 7) * CELL_H, CELL_W,
                   CELL_H);
}

static void range_draw_day(int day, bool pressed)
{
    ui_rect_t r = range_day_rect(day);
    int32_t n = dt_days_from_civil(s_ry, s_rm, day);
    bool end = n == s_r[0] || n == s_r[1];
    bool inside = n > s_r[0] && n < s_r[1];
    bool dark = end || pressed;
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), fr = ui_role(UI_ROLE_FRAME);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    if (inside || (end && s_r[0] != s_r[1])) { /* the band: a line over and under the days */
        int x0 = n == s_r[0] ? r.x + r.w / 2 : r.x, x1 = n == s_r[1] ? r.x + r.w / 2 : r.x + r.w;
        ui_fb_hline(x0, r.y + 1, x1 - x0, fr);
        ui_fb_hline(x0, r.y + r.h - 2, x1 - x0, fr);
    }
    if (dark) {
        ui_fill_round_rect(ui_rect(r.x + 2, r.y + 1, r.w - 4, r.h - 2), 3,
                           ui_role(UI_ROLE_SELECT_BG));
    }
    int ty, tm, td;
    dt_civil_from_days(dt_day_of(tz_now()), &ty, &tm, &td);
    if (!dark && ty == s_ry && tm == s_rm && td == day) {
        ui_fb_rect(r.x + 2, r.y + 1, r.w - 4, r.h - 2, fr);
    }
    char t[12];
    snprintf(t, sizeof(t), "%d", day);
    ui_draw_text_centered(&ui_font_std, r, t, ui_role(dark ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
}

static bool range_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    (void)w;
    *r = range_day_rect(i + 1);
    return i < dt_days_in_month(s_ry, s_rm);
}

static void range_grid_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    for (int c = 0; c < 7; c++) {
        ui_draw_text_centered(&ui_font_bold,
                              ui_rect(w->r.x + c * CELL_W, w->r.y, CELL_W, HEAD_H - 2),
                              ui_wday_letter(dt_col_wday(c)), ui_role(UI_ROLE_TEXT));
    }
    ui_fb_hline(w->r.x, w->r.y + HEAD_H - 2, 7 * CELL_W, ui_role(UI_ROLE_FRAME));
    for (int d = 1; d <= dt_days_in_month(s_ry, s_rm); d++) {
        range_draw_day(d, false);
    }
}

static int range_day_at(int x, int y)
{
    for (int d = 1; d <= dt_days_in_month(s_ry, s_rm); d++) {
        ui_rect_t r = range_day_rect(d);
        if (ui_rect_contains(&r, x, y)) {
            return d;
        }
    }
    return -1;
}

static bool range_grid_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    int d = range_day_at(e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_DOWN || e->type == EVT_PEN_MOVE) {
        if (d != s_r_press) {
            int old = s_r_press;
            s_r_press = d;
            if (old > 0) {
                range_draw_day(old, false);
            }
            if (d > 0) {
                range_draw_day(d, true);
            }
        }
    } else if (e->type == EVT_PEN_UP) {
        if (d > 0 && d == s_r_press) {
            evt_post_ctl(EVT_CTL_SELECT, ID_R_GRID, d);
        }
        s_r_press = -1;
    }
    return true;
}

static void range_refresh(void)
{
    dt_format_month_year(s_ry, s_rm, s_r_month, sizeof(s_r_month));
    for (int k = 0; k < 2; k++) {
        int y, m, d;
        dt_civil_from_days(s_r[k], &y, &m, &d);
        dt_format_date_short(y, m, d, s_r_text[k], sizeof(s_r_text[k]));
    }
    int n = (int)(s_r[1] - s_r[0] + 1);
    if (n == 1) {
        snprintf(s_r_days, sizeof(s_r_days), "%s", tr("1 day"));
    } else {
        snprintf(s_r_days, sizeof(s_r_days), tr("%d days"), n);
    }
}

static void range_redraw(void)
{
    range_refresh();
    static const uint16_t ids[] = {ID_R_MONTH, ID_R_FIRST, ID_R_LAST, ID_R_GRID, ID_R_DAYS};
    for (int k = 0; k < 5; k++) {
        ui_form_draw_widget(&s_range_form, ids[k]);
    }
}

static void range_which(int which)
{
    s_r_which = which;
    ui_form_set_on(&s_range_form, ID_R_FIRST, which == 0);
    ui_form_set_on(&s_range_form, ID_R_LAST, which == 1);
}

static void range_show(int32_t day)
{
    dt_civil_from_days(day, &s_ry, &s_rm, &(int){0});
}

static void range_step(int dir)
{
    s_rm += dir;
    if (s_rm < 1) {
        s_rm = 12;
        s_ry--;
    } else if (s_rm > 12) {
        s_rm = 1;
        s_ry++;
    }
    if (s_ry < 1970 || s_ry > 2099) {
        s_ry = s_ry < 1970 ? 1970 : 2099;
        s_rm = s_ry == 1970 ? 1 : 12;
    }
    range_redraw();
}

/* Day n tapped: sets the end the buttons say, the other kept in order and in reach. */
static void range_tap(int32_t n)
{
    int max = s_r_max > 0 ? s_r_max : 0x7fffffff;
    if (s_r_which == 0) {
        s_r[0] = n;
        if (s_r[1] < n || s_r[1] - n + 1 > max) {
            s_r[1] = n;
        }
        range_which(1); /* on to the last day */
    } else if (n < s_r[0]) {
        s_r[0] = n; /* before the first: it moves there */
        if (s_r[1] - n + 1 > max) {
            s_r[1] = n + max - 1;
        }
    } else {
        s_r[1] = n - s_r[0] + 1 > max ? s_r[0] + max - 1 : n;
    }
    range_redraw();
}

static bool range_handle(const evt_t *e)
{
    if (sideways(e, &s_range_form, ID_R_GRID)) {
        int to = next_day(&s_range_grid, dt_days_in_month(s_ry, s_rm), e->key.code);
        if (to) {
            range_step(to);
            s_range_grid.at = (int16_t)(to < 0 ? dt_days_in_month(s_ry, s_rm) - 1 : 0);
        }
        ui_form_draw_widget(&s_range_form, ID_R_GRID);
        return true;
    }
    if (e->type == EVT_CTL_REPEAT && (e->ctl.id == ID_R_PREV || e->ctl.id == ID_R_NEXT)) {
        range_step(e->ctl.id == ID_R_PREV ? -1 : 1);
        return true;
    }
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_R_FIRST:
        case ID_R_LAST: {
            int which = e->ctl.id == ID_R_LAST;
            range_which(which);
            range_show(s_r[which]); /* its month */
            range_redraw();
            return true;
        }
        case ID_R_GRID:
            range_tap(dt_days_from_civil(s_ry, s_rm, e->ctl.value));
            return true;
        case ID_R_OK:
            s_r_done = true;
            return false;
        case ID_R_CANCEL:
            return false;
        default:
            return true;
        }
    }
    if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
        range_step(e->key.code == KEY_UP ? -1 : 1);
    }
    return true;
}

bool ui_pick_date_range(const char *title, int32_t *first, int32_t *last, int max_days)
{
    int32_t lo = dt_days_from_civil(1970, 1, 1), hi = dt_days_from_civil(2099, 12, 31);
    s_r[0] = *first < lo ? lo : *first > hi ? hi : *first;
    s_r[1] = *last < s_r[0] ? s_r[0] : *last > hi ? hi : *last;
    s_r_max = max_days > 0 ? max_days : 0;
    if (s_r_max && s_r[1] - s_r[0] + 1 > s_r_max) {
        s_r[1] = s_r[0] + s_r_max - 1;
    }
    s_r_done = false;
    s_r_press = -1;
    range_show(s_r[0]);
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    s_range_form.title = title;
    s_r_which = 0;
    s_range_w[5].flags |= UI_F_ON; /* the first day's button chosen */
    s_range_w[6].flags &= (uint8_t)~UI_F_ON;
    range_refresh();
    s_range_grid.at = (int16_t)(s_r[0] - dt_days_from_civil(s_ry, s_rm, 1));
    run_modal(&s_range_form, range_handle, saved, ID_R_GRID);
    if (s_r_done) {
        *first = s_r[0];
        *last = s_r[1];
    }
    return s_r_done;
}

/* ---- Time ------------------------------------------------------------------------------ */

enum {
    ID_T_START_L = 1,
    ID_T_END_L,
    ID_T_START,
    ID_T_END,
    ID_T_HOURS,
    ID_T_MINS,
    ID_T_OK,
    ID_T_CANCEL,
    ID_T_NONE,
};

static char s_hour_text[24][6]; /* "4 pm" or "16", as the user likes */
static const char *s_hour_items[24];
static const char *const s_min_items[12] = {"00", "05", "10", "15", "20", "25",
                                            "30", "35", "40", "45", "50", "55"};
static ui_list_t s_hours = {s_hour_items, 24, -1, 0, NULL};
static ui_list_t s_mins = {s_min_items, 12, -1, 0, NULL};
static char s_start_text[12], s_end_text[12];
static int s_t[2]; /* start, end */
static int s_which;
static bool s_t_done, s_t_none;

static ui_widget_t s_time_w[] = {
    {ID_T_START_L,
     UI_LABEL,
     0,
     {14, 21, 90, 11},
     "Start Time",
     &ui_font_small,
     0,
     NULL,
     UI_A_HCENTER},
    {ID_T_END_L, UI_LABEL, 0, {130, 21, 90, 11}, "End Time", &ui_font_small, 0, NULL, UI_A_HCENTER},
    {ID_T_START,
     UI_PUSH,
     UI_F_ON,
     {12, 34, 100, 22},
     s_start_text,
     &ui_font_bold,
     1,
     NULL,
     UI_A_HCENTER},
    {ID_T_END, UI_PUSH, 0, {128, 34, 100, 22}, s_end_text, &ui_font_bold, 1, NULL, UI_A_HCENTER},
    {ID_T_HOURS, UI_LIST, 0, {40, 64, 70, 146}, NULL, NULL, 0, &s_hours, UI_A_HCENTER | UI_A_TALL},
    {ID_T_MINS, UI_LIST, 0, {130, 64, 60, 146}, NULL, NULL, 0, &s_mins, UI_A_HCENTER | UI_A_TALL},
    {ID_T_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_NONE, UI_BUTTON, 0, {108, 220, 62, 18}, "No Time", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_time_form = {
    .widgets = s_time_w,
    .count = (int)(sizeof(s_time_w) / sizeof(s_time_w[0])),
};

static void time_texts(void)
{
    dt_format_time(s_t[0] / 60, s_t[0] % 60, s_start_text, sizeof(s_start_text));
    int e = s_t[1] % 1440;
    dt_format_time(e / 60, e % 60, s_end_text, sizeof(s_end_text));
}

static void time_lists(bool draw)
{
    int t = s_t[s_which] % 1440;
    int h = t / 60, mm = t % 60;
    if (draw) {
        ui_list_set_sel(&s_time_form, ID_T_HOURS, h);
        ui_list_set_sel(&s_time_form, ID_T_MINS, mm % 5 == 0 ? mm / 5 : -1);
    } else {
        s_hours.sel = (int16_t)h;
        s_mins.sel = (int16_t)(mm % 5 == 0 ? mm / 5 : -1);
        s_hours.top = (int16_t)(h > 4 ? (h - 4 > 15 ? 15 : h - 4) : 0);
        s_mins.top = (int16_t)(mm / 5 > 3 ? 3 : 0);
    }
}

static void set_part(int hour, int minute)
{
    int t = s_t[s_which] % 1440;
    int h = hour >= 0 ? hour : t / 60;
    int mm = minute >= 0 ? minute : t % 60;
    int v = h * 60 + mm;
    if (s_which == 0) {
        int len = s_t[1] - s_t[0];
        s_t[0] = v;
        s_t[1] = v + len;
        if (s_t[1] > 1439 + 1440) {
            s_t[1] = 1439 + 1440;
        }
    } else {
        /* An end before the start is the next day. */
        s_t[1] = v < s_t[0] ? v + 1440 : v;
    }
    time_texts();
    ui_form_draw_widget(&s_time_form, ID_T_START);
    ui_form_draw_widget(&s_time_form, ID_T_END);
}

static void time_moved(void)
{
    int t = s_t[s_which] % 1440;
    if (s_hours.sel >= 0 && s_hours.sel != t / 60) {
        set_part(s_hours.sel, -1);
    } else if (s_mins.sel >= 0 && s_mins.sel != t % 60 / 5) {
        set_part(-1, s_mins.sel * 5);
    }
}

static bool time_handle(const evt_t *e)
{
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_T_START:
        case ID_T_END:
            s_which = e->ctl.id == ID_T_END;
            time_lists(true);
            break;
        case ID_T_OK:
            s_t_done = true;
            return false;
        case ID_T_NONE:
            s_t_done = s_t_none = true;
            return false;
        case ID_T_CANCEL:
            return false;
        }
    } else if (e->type == EVT_LST_SELECT) {
        if (e->ctl.id == ID_T_HOURS) {
            set_part(e->ctl.value, -1);
        } else if (e->ctl.id == ID_T_MINS) {
            set_part(-1, e->ctl.value * 5);
        }
    }
    return true;
}

/* One time, or a start and end. */
static bool pick_time(const char *title, int *start, int *end, bool one, bool allow_none)
{
    if (*start < 0) {
        s_t[0] = 9 * 60;
        s_t[1] = 10 * 60;
    } else {
        s_t[0] = *start;
        s_t[1] = *end < *start ? *start : *end;
    }
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    s_which = 0;
    s_t_done = s_t_none = false;
    s_time_w[2].flags = UI_F_ON;
    s_time_w[3].flags = one ? UI_F_HIDDEN : 0;
    s_time_w[1].flags = one ? UI_F_HIDDEN : 0;
    s_time_w[0].text = one ? "Time" : "Start Time";
    s_time_w[0].r.x = one ? 72 : 14; /* one time: centred */
    s_time_w[2].r.x = one ? 70 : 12;
    s_time_w[8].flags = allow_none ? 0 : UI_F_HIDDEN;
    s_time_form.title = title;
    for (int h = 0; h < 24; h++) {
        if (dt_h24()) {
            snprintf(s_hour_text[h], sizeof(s_hour_text[h]), "%02d", h);
        } else {
            dt_format_hour(h, s_hour_text[h], sizeof(s_hour_text[h]));
        }
        s_hour_items[h] = s_hour_text[h];
    }
    time_texts();
    time_lists(false);
    s_moved = time_moved;
    run_modal(&s_time_form, time_handle, saved, ID_T_HOURS);
    s_moved = NULL;
    if (s_t_done) {
        *start = s_t_none ? -1 : s_t[0];
        *end = s_t_none ? -1 : s_t[1];
    }
    return s_t_done;
}

bool ui_pick_time(const char *title, int *start, int *end)
{
    return pick_time(title, start, end, false, true);
}

bool ui_pick_time_one(const char *title, int *t, bool allow_none)
{
    int end = *t < 0 ? -1 : *t;
    return pick_time(title, t, &end, true, allow_none);
}

/* ---- Duration (pda.h revision 26) ------------------------------------------------------ */

enum {
    ID_U_TOTAL = 1,
    ID_U_H_L,
    ID_U_M_L,
    ID_U_S_L,
    ID_U_H,
    ID_U_M,
    ID_U_S,
    ID_U_QUICK0, /* ..ID_U_QUICK0 + 7 */
    ID_U_OK = ID_U_QUICK0 + 8,
    ID_U_CANCEL,
};

#define DUR_MAX (99 * 3600 + 59 * 60 + 59)

static const char *const s_quick_text[8] = {"1 min",  "5 min",  "10 min", "15 min",
                                            "30 min", "45 min", "1 h",    "2 h"};
static const int16_t s_quick_min[8] = {1, 5, 10, 15, 30, 45, 60, 120};
static ui_range_t s_dur_h = {0, 0, 99, 1}, s_dur_m = {0, 0, 59, 1}, s_dur_s = {0, 0, 59, 1};
static char s_total_text[24];
static bool s_dur_seconds, s_dur_done;

#define QUICK(i)                                                                                  \
    {ID_U_QUICK0 + (i),                                                                           \
     UI_BUTTON,                                                                                   \
     0,                                                                                           \
     {(int16_t)(6 + ((i) % 4) * 58), (int16_t)(152 + ((i) / 4) * 24), 54, 18},                    \
     s_quick_text[i],                                                                             \
     NULL,                                                                                        \
     0,                                                                                           \
     NULL,                                                                                        \
     UI_A_HCENTER}

static ui_widget_t s_dur_w[] = {
    {ID_U_TOTAL, UI_LABEL, UI_F_CENTER, {4, 20, 232, 20}, s_total_text, &ui_font_large, 0, NULL,
     UI_A_HCENTER},
    {ID_U_H_L, UI_LABEL, UI_F_CENTER, {24, 48, 56, 11}, "Hours", &ui_font_small, 0, NULL,
     UI_A_HCENTER},
    {ID_U_M_L, UI_LABEL, UI_F_CENTER, {92, 48, 56, 11}, "Minutes", &ui_font_small, 0, NULL,
     UI_A_HCENTER},
    {ID_U_S_L, UI_LABEL, UI_F_CENTER, {160, 48, 56, 11}, "Seconds", &ui_font_small, 0, NULL,
     UI_A_HCENTER},
    {ID_U_H, UI_STEPPER, 0, {24, 62, 56, 80}, NULL, &ui_font_bold, 0, &s_dur_h, UI_A_HCENTER,
     UI_S_STEPPER_WHEEL},
    {ID_U_M, UI_STEPPER, 0, {92, 62, 56, 80}, NULL, &ui_font_bold, 0, &s_dur_m, UI_A_HCENTER,
     UI_S_STEPPER_WHEEL},
    {ID_U_S, UI_STEPPER, 0, {160, 62, 56, 80}, NULL, &ui_font_bold, 0, &s_dur_s, UI_A_HCENTER,
     UI_S_STEPPER_WHEEL},
    QUICK(0), QUICK(1), QUICK(2), QUICK(3), QUICK(4), QUICK(5), QUICK(6), QUICK(7),
    {ID_U_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_U_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
#undef QUICK

static ui_form_t s_dur_form = {
    .widgets = s_dur_w,
    .count = (int)(sizeof(s_dur_w) / sizeof(s_dur_w[0])),
};

void ui_duration_text(int32_t secs, bool with_seconds, char *out, int cap)
{
    secs = secs < 0 ? 0 : secs;
    int part[3] = {(int)(secs / 3600), (int)(secs / 60 % 60), with_seconds ? (int)(secs % 60) : 0};
    static const char *const unit[3] = {"h", "min", "s"};
    int n = 0;
    out[0] = '\0';
    for (int i = 0; i < 3; i++) { /* the parts that are not 0 */
        if (part[i] && n < cap) {
            n += snprintf(out + n, (size_t)(cap - n), "%s%d %s", n ? " " : "", part[i], unit[i]);
        }
    }
    if (n == 0) {
        snprintf(out, (size_t)cap, with_seconds ? "0 s" : "0 min");
    }
}

static int32_t dur_value(void)
{
    return (int32_t)s_dur_h.value * 3600 + s_dur_m.value * 60 + (s_dur_seconds ? s_dur_s.value : 0);
}

static void dur_total(bool draw)
{
    ui_duration_text(dur_value(), s_dur_seconds, s_total_text, sizeof(s_total_text));
    if (draw) {
        ui_form_draw_widget(&s_dur_form, ID_U_TOTAL);
    }
}

static void dur_set(int32_t secs, bool draw)
{
    secs = secs < 0 ? 0 : secs > DUR_MAX ? DUR_MAX : secs;
    s_dur_h.value = (int16_t)(secs / 3600);
    s_dur_m.value = (int16_t)(secs / 60 % 60);
    s_dur_s.value = (int16_t)(secs % 60);
    dur_total(draw);
    if (draw) {
        ui_form_draw_widget(&s_dur_form, ID_U_H);
        ui_form_draw_widget(&s_dur_form, ID_U_M);
        ui_form_draw_widget(&s_dur_form, ID_U_S);
    }
}

static bool dur_handle(const evt_t *e)
{
    if (e->type == EVT_SCL_CHANGED) {
        dur_total(true);
    } else if (e->type == EVT_CTL_SELECT) {
        if (e->ctl.id >= ID_U_QUICK0 && e->ctl.id < ID_U_QUICK0 + 8) {
            dur_set((int32_t)s_quick_min[e->ctl.id - ID_U_QUICK0] * 60, true);
        } else if (e->ctl.id == ID_U_OK) {
            s_dur_done = true;
            return false;
        } else if (e->ctl.id == ID_U_CANCEL) {
            return false;
        }
    }
    return true;
}

bool ui_pick_duration(const char *title, int32_t *secs, bool with_seconds)
{
    s_dur_seconds = with_seconds;
    s_dur_done = false;
    /* Without seconds: the hours and minutes, centred. */
    s_dur_w[ID_U_S_L - 1].flags = (uint8_t)(UI_F_CENTER | (with_seconds ? 0 : UI_F_HIDDEN));
    s_dur_w[ID_U_S - 1].flags = with_seconds ? 0 : UI_F_HIDDEN;
    int hx = with_seconds ? 24 : 50, mx = with_seconds ? 92 : 134;
    s_dur_w[ID_U_H_L - 1].r.x = s_dur_w[ID_U_H - 1].r.x = (int16_t)hx;
    s_dur_w[ID_U_M_L - 1].r.x = s_dur_w[ID_U_M - 1].r.x = (int16_t)mx;
    s_dur_form.title = title;
    dur_set(*secs, false);
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    run_modal(&s_dur_form, dur_handle, saved, ID_U_M);
    if (s_dur_done) {
        *secs = dur_value();
    }
    return s_dur_done;
}
