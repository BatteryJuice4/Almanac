/*
 * clock_views.c — the Clock's Timers, timer editor, Stopwatch and Focus views
 * (clock_views.h). The timers themselves are in clock_timer.c; these views only show them
 * and change them, and redraw themselves while something on them is running: each second
 * (a tenth of a second for a running stopwatch), never while nothing moves.
 */
#include "apps/clock/clock_views.h"

#include <stdio.h>
#include <string.h>

#include "apps/clock/clock_timer.h"
#include "hal.h"
#include "os/alertsnd.h"
#include "os/os.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/pick.h"
#include "ui/theme.h"

static int s_view;       /* the view on screen */
static ui_form_t *s_cur; /* its form */

void clock_bar_setup(ui_form_t *f, int v)
{
    int x = 238;
    for (int i = CLOCK_VIEWS - 1; i >= 0; i--) {
        for (int k = 0; k < f->count; k++) {
            ui_widget_t *w = &f->widgets[k];
            if (w->id == CLOCK_BAR_ID + i) {
                int bw = ui_text_width(&ui_font_std, w->text) + 8;
                x -= bw;
                w->r.x = (int16_t)x;
                w->r.w = (int16_t)(bw + 1); /* joined: each overlaps the next by one */
                w->flags = (uint8_t)((w->flags & ~UI_F_ON) | (i == v ? UI_F_ON : 0));
            }
        }
    }
}

static int64_t now(void)
{
    return hal_rtc_get();
}

/* ---- Timers ---------------------------------------------------------------------------- */

enum {
    ID_T_LIST = 1,
    ID_T_EMPTY,
    ID_T_NEW,
    ID_T_EDIT,
    ID_T_GO,
    ID_T_RESET,
};

static char s_go_text[16] = "Start";
static void timer_row(int index, ui_rect_t r, bool selected);
static ui_list_t s_tlist = {.items = NULL, .sel = -1, .draw_item = timer_row}; /* rows drawn */

static ui_widget_t s_tw[] = {
    {ID_T_LIST, UI_LIST, 0, {0, 20, 240, 192}, NULL, NULL, 0, &s_tlist, UI_A_FILL},
    {ID_T_EMPTY, UI_LABEL, UI_F_CENTER, {20, 90, 200, 16}, "No timers yet: tap New.", NULL, 0,
     NULL, UI_A_HCENTER | UI_A_VCENTER},
    {ID_T_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_EDIT, UI_BUTTON, 0, {50, 220, 40, 18}, "Edit", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_GO, UI_BUTTON, 0, {96, 220, 48, 18}, s_go_text, NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_RESET, UI_BUTTON, 0, {150, 220, 48, 18}, "Reset", NULL, 0, NULL, UI_A_BOTTOM},
    CLOCK_BAR_WIDGETS,
};

static ui_form_t s_tform = {.title = "Clock", .widgets = s_tw, .count = sizeof(s_tw) / sizeof(s_tw[0]),
                            .menu = &clock_menubar};

static void timer_row(int index, ui_rect_t r, bool selected)
{
    const ctimer_t *t = &ctimer()->t[index];
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int32_t left = ctimer_left(t, now());
    char tm[16];
    ctimer_format(left, tm, sizeof(tm));
    int tw = ui_text_width(&ui_font_bold, tm);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    /* the state: a triangle while running, two bars while paused part-way, nothing reset */
    int mx = r.x + 4, my = r.y + (r.h - 9) / 2;
    if (t->end) {
        ui_draw_arrow_right(mx, my, 9, fg);
    } else if (t->left != t->secs) {
        ui_fb_fill_rect(mx, my, 2, 9, fg);
        ui_fb_fill_rect(mx + 4, my, 2, 9, fg);
    }
    ui_text_draw_trunc(&ui_font_std, r.x + 16, ty, t->name, r.w - tw - 30, fg);
    ui_text_draw(&ui_font_bold, r.x + r.w - tw - 4, ui_text_center_y(&ui_font_bold, r.y, r.h), tm,
                 fg);
}

static void timers_sync(bool draw)
{
    ctimer_state_t *s = ctimer();
    s_tlist.count = (int16_t)s->n;
    if (s_tlist.sel >= s->n) {
        s_tlist.sel = (int16_t)(s->n - 1);
    }
    if (s_tlist.sel < 0 && s->n) {
        s_tlist.sel = 0;
    }
    int sel = s_tlist.sel;
    bool running = sel >= 0 && s->t[sel].end;
    snprintf(s_go_text, sizeof(s_go_text), "%s", running ? tr("Pause") : tr("Start"));
    for (int k = 0; k < s_tform.count; k++) {
        ui_widget_t *w = &s_tw[k];
        if (w->id == ID_T_EDIT || w->id == ID_T_GO || w->id == ID_T_RESET) {
            w->flags = (uint8_t)((w->flags & ~UI_F_DISABLED) | (sel < 0 ? UI_F_DISABLED : 0));
        } else if (w->id == ID_T_NEW) {
            w->flags = (uint8_t)((w->flags & ~UI_F_DISABLED) |
                                 (s->n >= s->cap ? UI_F_DISABLED : 0));
        } else if (w->id == ID_T_EMPTY) {
            w->flags = (uint8_t)((w->flags & ~UI_F_HIDDEN) | (s->n ? UI_F_HIDDEN : 0) | UI_F_CENTER);
        }
    }
    if (draw) {
        ui_form_draw(&s_tform);
    }
}

/* Redraws a running view at the next whole second (or tenth). */
static void schedule(void)
{
    ctimer_state_t *s = ctimer();
    bool moving = false;
    int32_t ms = 1000;
    if (s_view == CLOCK_VIEW_TIMERS) {
        for (int i = 0; i < s->n; i++) {
            moving |= s->t[i].end != 0;
        }
    } else if (s_view == CLOCK_VIEW_FOCUS) {
        moving = s->phase != FOCUS_OFF;
    } else if (s_view == CLOCK_VIEW_WATCH && s->sw_on) {
        moving = true;
        ms = 100 - (int32_t)(ctimer_sw_ms() % 100);
    }
    os_set_timeout(moving ? ms : -1);
}

/* ---- Timer editor ---------------------------------------------------------------------- */

enum {
    ID_E_NAME_L = 1,
    ID_E_NAME,
    ID_E_LEN_L,
    ID_E_LEN,
    ID_E_SOUND_L,
    ID_E_SOUND,
    ID_E_OK,
    ID_E_CANCEL,
    ID_E_DELETE
};

static char s_ename[CTIMER_NAME_MAX];
static char s_elen_text[24];
static char s_esound[ALERTSND_SPEC], s_esound_text[ALERTSND_TITLE];
static int32_t s_esecs;
static int s_edit = -1; /* the timer edited, -1 for a new one */
static ui_field_t s_efield = {.buf = s_ename, .cap = sizeof(s_ename), .editable = true};

static ui_widget_t s_ew[] = {
    {ID_E_NAME_L, UI_LABEL, UI_F_RIGHT, {4, 30, 56, 14}, "Name:", &ui_font_bold, 0, NULL},
    {ID_E_NAME, UI_FIELD, 0, {64, 30, 170, 14}, NULL, NULL, 0, &s_efield, UI_A_WIDE},
    {ID_E_LEN_L, UI_LABEL, UI_F_RIGHT, {4, 54, 56, 14}, "Length:", &ui_font_bold, 0, NULL},
    {ID_E_LEN, UI_SELECTOR, 0, {64, 53, 110, 16}, s_elen_text, NULL, 0, NULL},
    {ID_E_SOUND_L, UI_LABEL, UI_F_RIGHT, {4, 78, 56, 14}, "Sound:", &ui_font_bold, 0, NULL},
    {ID_E_SOUND, UI_SELECTOR, 0, {64, 77, 150, 16}, s_esound_text, NULL, 0, NULL},
    {ID_E_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM, UI_S_BUTTON_DEFAULT},
    {ID_E_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_DELETE, UI_BUTTON, 0, {108, 220, 56, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_eform = {.title = "Timer", .widgets = s_ew, .count = sizeof(s_ew) / sizeof(s_ew[0])};

/* "Timers' sound" for "", else the sound's name. */
static void sound_text(void)
{
    if (s_esound[0]) {
        alertsnd_title("", s_esound, ALERTSND_ALARM, s_esound_text, sizeof(s_esound_text));
    } else {
        snprintf(s_esound_text, sizeof(s_esound_text), "%s", tr("Timers' sound"));
    }
}

static void editor_show(int i)
{
    s_edit = i;
    ctimer_state_t *s = ctimer();
    if (i >= 0) {
        snprintf(s_ename, sizeof(s_ename), "%s", s->t[i].name);
        s_esecs = s->t[i].secs;
        snprintf(s_esound, sizeof(s_esound), "%s", s->t[i].sound);
        s_eform.title = "Edit Timer";
    } else {
        snprintf(s_ename, sizeof(s_ename), tr("Timer %d"), s->n + 1);
        s_esecs = 5 * 60;
        s_esound[0] = '\0';
        s_eform.title = "New Timer";
    }
    ui_duration_text(s_esecs, true, s_elen_text, sizeof(s_elen_text));
    sound_text();
    ui_form_get(&s_eform, ID_E_DELETE)->flags = i >= 0 ? 0 : UI_F_HIDDEN;
    s_cur = &s_eform;
    os_set_timeout(-1);
    ui_field_set_text(&s_eform, ID_E_NAME, s_ename);
    ui_form_draw(&s_eform);
}

static void editor_done(bool ok)
{
    ctimer_state_t *s = ctimer();
    if (ok) {
        const char *name = s_ename[0] ? s_ename : "Timer";
        if (s_edit < 0) {
            int i = ctimer_add(name, s_esecs);
            if (i >= 0) {
                s_tlist.sel = (int16_t)i;
                snprintf(s->t[i].sound, sizeof(s->t[i].sound), "%s", s_esound);
            }
        } else {
            ctimer_t *t = &s->t[s_edit];
            snprintf(t->name, sizeof(t->name), "%s", name);
            snprintf(t->sound, sizeof(t->sound), "%s", s_esound);
            if (t->secs != s_esecs) { /* a new length starts it again */
                t->secs = s_esecs;
                ctimer_reset(s_edit);
            }
        }
        ctimer_save();
        ctimer_arm();
    }
    clock_show_view(CLOCK_VIEW_TIMERS);
}

static void editor_handle(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_E_LEN: {
        int32_t secs = s_esecs;
        if (ui_pick_duration("Timer Length", &secs, true) && secs > 0) {
            s_esecs = secs;
            ui_duration_text(s_esecs, true, s_elen_text, sizeof(s_elen_text));
        }
        ui_form_draw(&s_eform);
        break;
    }
    case ID_E_SOUND: {
        /* "Default" here is the timers' sound */
        char spec[ALERTSND_SPEC];
        snprintf(spec, sizeof(spec), "%s", s_esound);
        if (alertsnd_pick("Timer Sound", "", ALERTSND_ALARM, ALERTSND_PICK_DEFAULT, spec, sizeof(spec))) {
            snprintf(s_esound, sizeof(s_esound), "%s", spec);
            sound_text();
        }
        ui_form_draw(&s_eform);
        break;
    }
    case ID_E_OK: editor_done(true); break;
    case ID_E_CANCEL: editor_done(false); break;
    case ID_E_DELETE:
        if (ui_alert(UI_ALERT_CONFIRM, "Delete Timer", "Delete this timer?", "Delete|Cancel") == 0) {
            ctimer_delete(s_edit);
            ctimer_save();
            ctimer_arm();
            clock_show_view(CLOCK_VIEW_TIMERS);
        } else {
            ui_form_draw(&s_eform);
        }
        break;
    }
}

static void timers_handle(const evt_t *e)
{
    ctimer_state_t *s = ctimer();
    int sel = s_tlist.sel;
    if (e->type == EVT_LST_SELECT) {
        timers_sync(true);
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_T_NEW: editor_show(-1); return;
    case ID_T_EDIT:
        if (sel >= 0) {
            editor_show(sel);
        }
        return;
    case ID_T_GO:
        if (sel < 0) {
            return;
        }
        if (s->t[sel].end) {
            ctimer_pause(sel, now());
        } else {
            ctimer_start(sel, now());
        }
        break;
    case ID_T_RESET: ctimer_reset(sel); break;
    default: return;
    }
    ctimer_save();
    ctimer_arm();
    timers_sync(true);
    schedule();
}

/* ---- Stopwatch ------------------------------------------------------------------------- */

enum { ID_W_FACE = 1, ID_W_LAPS, ID_W_GO, ID_W_LAP };

static void watch_face(ui_widget_t *w);
static ui_gadget_t s_wface = {watch_face, NULL};
static void lap_row(int index, ui_rect_t r, bool selected);
static const char *s_lap_items[CTIMER_LAPS];
static ui_list_t s_laps = {.items = s_lap_items, .sel = -1, .draw_item = lap_row};
static char s_wgo[16] = "Start", s_wlap[16] = "Lap";

static ui_widget_t s_ww[] = {
    {ID_W_FACE, UI_GADGET, 0, {0, 20, 240, 50}, NULL, NULL, 0, &s_wface, UI_A_WIDE},
    {ID_W_LAPS, UI_LIST, UI_F_DISABLED, {20, 76, 200, 138}, NULL, NULL, 0, &s_laps, UI_A_FILL},
    {ID_W_GO, UI_BUTTON, 0, {4, 220, 48, 18}, s_wgo, NULL, 0, NULL, UI_A_BOTTOM, UI_S_BUTTON_DEFAULT},
    {ID_W_LAP, UI_BUTTON, 0, {58, 220, 48, 18}, s_wlap, NULL, 0, NULL, UI_A_BOTTOM},
    CLOCK_BAR_WIDGETS,
};

static ui_form_t s_wform = {.title = "Clock", .widgets = s_ww, .count = sizeof(s_ww) / sizeof(s_ww[0]),
                            .menu = &clock_menubar};

static void watch_face(ui_widget_t *w)
{
    char t[24];
    ctimer_format_ms(ctimer_sw_ms(), t, sizeof(t));
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_large, ui_rect(w->r.x, w->r.y + 8, w->r.w, 26), t,
                          ui_role(UI_ROLE_TEXT));
    ui_fb_hline(w->r.x + 8, w->r.y + w->r.h - 2, w->r.w - 16, ui_role(UI_ROLE_FRAME));
}

/* Newest lap first: "Lap 3   0:12.4   1:05.2" (the lap, then the total). */
static void lap_row(int index, ui_rect_t r, bool selected)
{
    (void)selected;
    ctimer_state_t *s = ctimer();
    int k = s->sw_nlaps - 1 - index;
    int32_t total = s->sw_laps[k], lap = total - (k ? s->sw_laps[k - 1] : 0);
    char a[20], b[16], c[16];
    snprintf(a, sizeof(a), tr("Lap %d"), k + 1);
    ctimer_format_ms(lap, b, sizeof(b));
    ctimer_format_ms(total, c, sizeof(c));
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    ui_text_draw(&ui_font_std, r.x + 2, ty, a, fg);
    ui_text_draw(&ui_font_bold, r.x + r.w * 2 / 3 - ui_text_width(&ui_font_bold, b), ty, b, fg);
    ui_text_draw(&ui_font_std, r.x + r.w - 2 - ui_text_width(&ui_font_std, c), ty, c, fg);
}

static void watch_sync(bool draw)
{
    ctimer_state_t *s = ctimer();
    for (int i = 0; i < s->sw_nlaps; i++) {
        s_lap_items[i] = "";
    }
    s_laps.count = (int16_t)s->sw_nlaps;
    s_laps.top = 0;
    snprintf(s_wgo, sizeof(s_wgo), "%s", s->sw_on ? tr("Stop") : tr("Start"));
    snprintf(s_wlap, sizeof(s_wlap), "%s", s->sw_on ? tr("Lap") : tr("Reset"));
    s_ww[3].flags = (!s->sw_on && ctimer_sw_ms() == 0) ? UI_F_DISABLED : 0;
    s_ww[1].flags = (uint8_t)(UI_F_DISABLED | (s->sw_nlaps ? 0 : UI_F_HIDDEN));
    if (draw) {
        ui_form_draw(&s_wform);
    }
}

static void watch_handle(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    ctimer_state_t *s = ctimer();
    if (e->ctl.id == ID_W_GO) {
        if (s->sw_on) {
            ctimer_sw_stop();
        } else {
            ctimer_sw_start();
        }
    } else if (e->ctl.id == ID_W_LAP) {
        if (s->sw_on) {
            ctimer_sw_lap();
        } else {
            ctimer_sw_reset();
        }
    } else {
        return;
    }
    ctimer_save();
    watch_sync(true);
    schedule();
}

/* ---- Focus ----------------------------------------------------------------------------- */

enum { ID_F_FACE = 1, ID_F_WORK_L, ID_F_WORK, ID_F_WORK_U, ID_F_BREAK_L, ID_F_BREAK, ID_F_BREAK_U, ID_F_GO };

static void focus_face(ui_widget_t *w);
static ui_gadget_t s_fface = {focus_face, NULL};
static ui_range_t s_fwork = {25, 5, 120, 5}, s_fbreak = {5, 1, 30, 1};
static char s_fgo[16] = "Start";

static ui_widget_t s_fw[] = {
    {ID_F_FACE, UI_GADGET, 0, {0, 20, 240, 92}, NULL, NULL, 0, &s_fface, UI_A_WIDE},
    {ID_F_WORK_L, UI_LABEL, UI_F_RIGHT, {4, 124, 82, 16}, "Work:", &ui_font_bold, 0, NULL,
     UI_A_HCENTER},
    {ID_F_WORK, UI_STEPPER, 0, {90, 122, 60, 18}, NULL, NULL, 0, &s_fwork, UI_A_HCENTER},
    {ID_F_WORK_U, UI_LABEL, 0, {156, 124, 70, 16}, "minutes", NULL, 0, NULL, UI_A_HCENTER},
    {ID_F_BREAK_L, UI_LABEL, UI_F_RIGHT, {4, 150, 82, 16}, "Break:", &ui_font_bold, 0, NULL,
     UI_A_HCENTER},
    {ID_F_BREAK, UI_STEPPER, 0, {90, 148, 60, 18}, NULL, NULL, 0, &s_fbreak, UI_A_HCENTER},
    {ID_F_BREAK_U, UI_LABEL, 0, {156, 150, 70, 16}, "minutes", NULL, 0, NULL, UI_A_HCENTER},
    {ID_F_GO, UI_BUTTON, 0, {4, 220, 48, 18}, s_fgo, NULL, 0, NULL, UI_A_BOTTOM, UI_S_BUTTON_DEFAULT},
    CLOCK_BAR_WIDGETS,
};

static ui_form_t s_fform = {.title = "Clock", .widgets = s_fw, .count = sizeof(s_fw) / sizeof(s_fw[0]),
                            .menu = &clock_menubar};

static void focus_face(ui_widget_t *w)
{
    ctimer_state_t *s = ctimer();
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    const char *what = s->phase == FOCUS_WORK ? "Work" : s->phase == FOCUS_BREAK ? "Break" : "Ready to focus";
    ui_draw_text_centered(&ui_font_bold, ui_rect(w->r.x, w->r.y + 4, w->r.w, 16), what, fg);
    char t[16];
    ctimer_format(ctimer_focus_left(now()), t, sizeof(t));
    ui_draw_text_centered(&ui_font_large, ui_rect(w->r.x, w->r.y + 24, w->r.w, 26), t, fg);
    char r[56];
    if (s->phase == FOCUS_OFF) {
        snprintf(r, sizeof(r), tr("%d min of work, then a %d min break"), s->work_min, s->break_min);
    } else {
        snprintf(r, sizeof(r), tr("Rounds done: %d"), s->rounds);
    }
    ui_draw_text_centered(&ui_font_std, ui_rect(w->r.x, w->r.y + 58, w->r.w, 16), r, fg);
    ui_fb_hline(w->r.x + 8, w->r.y + w->r.h - 2, w->r.w - 16, ui_role(UI_ROLE_FRAME));
}

static void focus_sync(bool draw)
{
    ctimer_state_t *s = ctimer();
    s_fwork.value = s->work_min;
    s_fbreak.value = s->break_min;
    snprintf(s_fgo, sizeof(s_fgo), "%s", s->phase != FOCUS_OFF ? tr("Stop") : tr("Start"));
    if (draw) {
        ui_form_draw(&s_fform);
    }
}

static void focus_handle(const evt_t *e)
{
    ctimer_state_t *s = ctimer();
    if (e->type == EVT_SCL_CHANGED) {
        if (e->ctl.id == ID_F_WORK) {
            s->work_min = (int16_t)e->ctl.value;
        } else if (e->ctl.id == ID_F_BREAK) {
            s->break_min = (int16_t)e->ctl.value;
        }
        ctimer_save(); /* the running phase keeps its end; the next one takes the new length */
        ui_form_draw_widget(&s_fform, ID_F_FACE);
        return;
    }
    if (e->type != EVT_CTL_SELECT || e->ctl.id != ID_F_GO) {
        return;
    }
    if (s->phase != FOCUS_OFF) {
        ctimer_focus_stop();
    } else {
        ctimer_focus_start(now());
    }
    ctimer_save();
    ctimer_arm();
    focus_sync(true);
    schedule();
}

/* ---- Switching ------------------------------------------------------------------------- */

ui_form_t *cview_show(int v)
{
    s_view = v;
    switch (v) {
    case CLOCK_VIEW_TIMERS:
        s_cur = &s_tform;
        timers_sync(false);
        break;
    case CLOCK_VIEW_WATCH:
        s_cur = &s_wform;
        watch_sync(false);
        break;
    default:
        s_view = CLOCK_VIEW_FOCUS;
        s_cur = &s_fform;
        focus_sync(false);
        break;
    }
    clock_bar_setup(s_cur, s_view);
    ui_form_draw(s_cur);
    schedule();
    return s_cur;
}

void cview_handle(const evt_t *e)
{
    if (s_cur == &s_eform) {
        editor_handle(e);
        return;
    }
    if (e->type == EVT_NIL) { /* the second (or tenth) passed */
        if (s_view == CLOCK_VIEW_TIMERS) {
            ui_form_draw_widget(&s_tform, ID_T_LIST);
        } else if (s_view == CLOCK_VIEW_WATCH) {
            ui_form_draw_widget(&s_wform, ID_W_FACE);
        } else {
            ui_form_draw_widget(&s_fform, ID_F_FACE);
        }
        schedule();
        return;
    }
    if (e->type == EVT_REDRAW) { /* a timer rang over it: show what changed */
        cview_show(s_view);
        return;
    }
    switch (s_view) {
    case CLOCK_VIEW_TIMERS: timers_handle(e); break;
    case CLOCK_VIEW_WATCH: watch_handle(e); break;
    default: focus_handle(e); break;
    }
}

/* The form on screen for clock.c: the editor or the view. */
ui_form_t *cview_form(void)
{
    return s_cur;
}
