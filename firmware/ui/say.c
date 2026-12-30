/*
 * say.c — the toolkit's side of the screen reader (ui/say.h): what a control says.
 */
#include "ui/say.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/tr.h"
#include "ui/fb.h"

void (*ui_say_hook)(const char *text, bool add);

void ui_say(const char *text)
{
    if (ui_say_hook && text && *text) {
        ui_say_hook(tr(text), false);
    }
}

void ui_say_more(const char *text)
{
    if (ui_say_hook && text && *text) {
        ui_say_hook(tr(text), true);
    }
}

/* A list's chosen row, or NULL. */
static const char *list_row(const ui_list_t *l)
{
    if (!l || !l->items || l->sel < 0 || l->sel >= l->count) {
        return NULL;
    }
    return l->items[l->sel];
}

/* What a control is and holds, into buf. */
static void describe(const ui_widget_t *w, char *buf, size_t n)
{
    const char *t = w->text && *w->text ? tr(w->text) : "";
    buf[0] = '\0';
    switch (w->kind) {
    case UI_BUTTON:
    case UI_REPEAT:
        snprintf(buf, n, "%s, %s", t, tr("button"));
        break;
    case UI_PUSH:
        snprintf(buf, n, "%s, %s", t, (w->flags & UI_F_ON) ? tr("selected") : tr("not selected"));
        break;
    case UI_CHECK:
        snprintf(buf, n, "%s, %s", t, (w->flags & UI_F_ON) ? tr("checked") : tr("not checked"));
        break;
    case UI_POPUP: {
        const char *row = list_row((const ui_list_t *)w->data);
        snprintf(buf, n, "%s, %s", row ? tr(row) : t, tr("drop-down list"));
        break;
    }
    case UI_TABS: {
        const char *row = list_row((const ui_list_t *)w->data);
        snprintf(buf, n, "%s, %s", row ? tr(row) : t, tr("tab"));
        break;
    }
    case UI_LIST: {
        const char *row = list_row((const ui_list_t *)w->data);
        if (row) {
            snprintf(buf, n, "%s", row);
        } else if (!w->data || !((const ui_list_t *)w->data)->draw_item) {
            snprintf(buf, n, "%s", tr("list"));
        }
        break;
    }
    case UI_TABLE: {
        const ui_table_t *tb = w->data;
        if (tb && tb->sel >= 0) {
            snprintf(buf, n, tr("Row %d of %d"), tb->sel + 1, tb->rows);
        }
        break;
    }
    case UI_FIELD: {
        const ui_field_t *fd = (const ui_field_t *)w->data;
        const char *text = !fd                                ? ""
                           : fd->buf && fd->len && !fd->secret ? fd->buf
                           : fd->hint                          ? tr(fd->hint)
                                                               : "";
        snprintf(buf, n, "%.150s%s%s", text, *text ? ", " : "", tr("text box"));
        break;
    }
    case UI_SLIDER:
    case UI_STEPPER: {
        const ui_range_t *r = (const ui_range_t *)w->data;
        if (r) {
            snprintf(buf, n, "%s%s%d", t, *t ? ", " : "", r->value);
        }
        break;
    }
    case UI_MONTH: {
        const ui_month_t *m = (const ui_month_t *)w->data;
        if (m && m->day > 0) {
            snprintf(buf, n, "%d", m->day);
        }
        break;
    }
    default:
        snprintf(buf, n, "%s", t);
        break;
    }
}

void ui_say_widget(ui_form_t *f, const ui_widget_t *w)
{
    (void)f;
    if (ui_say_hook && w) {
        char buf[200];
        describe(w, buf, sizeof(buf));
        ui_say(buf);
    }
}

void ui_say_form(ui_form_t *f)
{
    if (ui_say_hook && f && f->title && *f->title) {
        ui_say(tr(f->title));
    }
}

void ui_say_event(const evt_t *e)
{
    if (!ui_say_hook) {
        return;
    }
    switch (e->type) {
    case EVT_CTL_SELECT:
    case EVT_LST_SELECT:
    case EVT_POPUP_SELECT:
    case EVT_SCL_CHANGED:
    case EVT_TBL_SELECT: {
        ui_form_t *f = ui_form_active();
        ui_widget_t *w = f ? ui_form_get(f, e->ctl.id) : NULL;
        if (w && w->kind != UI_SCROLL && w->kind != UI_GADGET && w->kind != UI_KEYPAD &&
            w->kind != UI_SKETCH && w->kind != UI_RICH && w->kind != UI_IMAGE) {
            ui_say_widget(f, w);
        }
        break;
    }
    default:
        break;
    }
}

/* What the keys were on when last looked at. */
static ui_form_t *s_form;
static uint16_t s_kfocus;
static int s_row = -2;

static int row_of(const ui_widget_t *w)
{
    if (!w || !w->data) {
        return -1;
    }
    switch (w->kind) {
    case UI_LIST:
    case UI_POPUP:
    case UI_TABS:
        return ((const ui_list_t *)w->data)->sel;
    case UI_TABLE:
        return ((const ui_table_t *)w->data)->sel;
    case UI_SLIDER:
    case UI_STEPPER:
        return ((const ui_range_t *)w->data)->value;
    case UI_MONTH:
        return ((const ui_month_t *)w->data)->day;
    default:
        return -1;
    }
}

void ui_say_check(void)
{
    if (!ui_say_hook) {
        return;
    }
    ui_form_t *f = ui_form_active();
    if (!f) {
        s_form = NULL;
        return;
    }
    ui_widget_t *w = f->kring && f->kfocus ? ui_form_get(f, f->kfocus) : NULL;
    int row = row_of(w);
    uint16_t k = w ? f->kfocus : 0;
    if (f != s_form) { /* another screen: its title, and where the keys are */
        s_form = f;
        ui_say_form(f);
        if (w) {
            char buf[200];
            describe(w, buf, sizeof(buf));
            ui_say_more(buf);
        }
    } else if (w && (k != s_kfocus || row != s_row)) {
        ui_say_widget(f, w);
    }
    s_kfocus = k;
    s_row = row;
}

void ui_say_forget(void)
{
    s_form = NULL;
}

void ui_say_settle(void)
{
    ui_form_t *f = ui_form_active();
    ui_widget_t *w = f && f->kring && f->kfocus ? ui_form_get(f, f->kfocus) : NULL;
    s_form = f;
    s_kfocus = w ? f->kfocus : 0;
    s_row = row_of(w);
}

/* ---- Touch to hear ------------------------------------------------------------------------ */

#define TWICE_MS 800 /* a second tap this soon after the first ... */
#define TWICE_PX 24  /* ... and this near acts */
#define AT_MAX 4

bool ui_say_touch;
bool (*ui_say_app_at)(int x, int y);
static bool (*s_at[AT_MAX])(int x, int y); /* the dialogs open, the newest last */
static int s_nat;
static bool s_holding;  /* a first tap held back: its moves and lift too */
static bool s_passing;  /* a second tap going through as it is */
static uint64_t s_last_up;
static int s_last_x, s_last_y;

void ui_say_push_at(bool (*fn)(int x, int y))
{
    if (s_nat < AT_MAX) {
        s_at[s_nat++] = fn;
    }
}

void ui_say_pop_at(void)
{
    if (s_nat > 0) {
        s_nat--;
    }
}

/* What is at x, y, said: a dialog's part, else the form's control (a list's row), else the
 * card app's own drawing (it is asked). */
static void describe_at(int x, int y)
{
    if (s_nat > 0) {
        s_at[s_nat - 1](x, y);
        return;
    }
    ui_form_t *f = ui_form_active();
    int i = f ? ui_form_widget_at(f, x, y) : -1;
    ui_widget_t *w = i >= 0 ? &f->widgets[i] : NULL;
    if (w && w->kind == UI_LIST && w->data) {
        const ui_list_t *l = w->data;
        int col, row = ui_form_row_at(f, i, x, y, &col);
        if (row >= 0 && row < l->count && l->items) {
            ui_say(l->items[row]);
            return;
        }
    }
    if (w && w->kind == UI_TABLE && w->data) {
        int col, row = ui_form_row_at(f, i, x, y, &col);
        if (row >= 0) {
            char buf[48];
            snprintf(buf, sizeof(buf), tr("Row %d of %d"), row + 1, ((const ui_table_t *)w->data)->rows);
            if (!(ui_say_app_at && ui_say_app_at(x, y))) {
                ui_say(buf);
            }
            return;
        }
    }
    if (w && w->kind != UI_GADGET && w->kind != UI_SKETCH && w->kind != UI_IMAGE) {
        char buf[200];
        describe(w, buf, sizeof(buf));
        ui_say(buf);
        return;
    }
    if (ui_say_app_at) {
        ui_say_app_at(x, y); /* the app answers with pda_say */
    }
}

bool ui_say_pen(const evt_t *e)
{
    if (!ui_say_hook || !ui_say_touch) {
        s_holding = s_passing = false;
        return false;
    }
    if (e->type != EVT_PEN_DOWN && e->type != EVT_PEN_MOVE && e->type != EVT_PEN_UP) {
        return false;
    }
    if (e->type == EVT_PEN_DOWN) {
        uint64_t now = hal_time_ms();
        int dx = e->pen.x - s_last_x, dy = e->pen.y - s_last_y;
        if (e->pen.y >= ui_app_height() && s_nat == 0) {
            return false; /* the writing area and its buttons work as ever */
        }
        if (s_last_up && now - s_last_up <= TWICE_MS && dx * dx + dy * dy <= TWICE_PX * TWICE_PX) {
            s_passing = true; /* the second tap: it acts */
            s_last_up = 0;
            return false;
        }
        s_holding = true;
        s_last_x = e->pen.x;
        s_last_y = e->pen.y;
        describe_at(e->pen.x, e->pen.y);
        return true;
    }
    if (s_passing) {
        if (e->type == EVT_PEN_UP) {
            s_passing = false;
        }
        return false;
    }
    if (s_holding) {
        if (e->type == EVT_PEN_UP) {
            s_holding = false;
            s_last_up = hal_time_ms();
        }
        return true;
    }
    return false;
}
