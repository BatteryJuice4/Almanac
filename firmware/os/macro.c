/* macro.c — recording and playing macros (see macro.h). */
#include "os/macro.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "hal/hal.h"
#include "os/macro_fmt.h"
#include "ui/form.h"
#include "ui/utf8.h"
#include "ui/silk.h"

#define TAG        "macro"
#define MACRO_MARK 0x4D43 /* evt_t.pad of the events playback posts */
#define SETTLE_MAX 200    /* tokens put back while other events wait, before going on */
#define PEN_KEEP   128    /* points a stroke keeps while recording */
#define TAP_SLOP   6      /* pixels a tap may wander */
#define TYPE_CHUNK 16     /* characters posted at once */

enum { IDLE, REC, PLAY };
static int s_mode;
static char *s_buf; /* hal_macro_area(): the steps recorded, or the file played */
static int s_cap, s_len;
static int s_modal[3]; /* menus, popup lists, alerts open (UI_REC_*) */

/* ---- Recording ---- */

static const os_app_t *s_back;
static bool s_skip_start; /* the launcher opened by macro_record_start() */
static int s_nsteps;
static uint64_t s_last_t;
static int s_group_off;   /* where the last step (with its wait and check) began */
static bool s_group_home; /* ... recorded in the launcher */
static macro_kind_t s_last_kind;
static int s_last_ctl; /* the last control tapped (a popup's) */
static char s_in_app[MACRO_WORD_MAX + 1], s_in_title[MACRO_TEXT_MAX + 1];
static bool s_full;
/* Typing, kept until something else happens. */
static char s_type[MACRO_TEXT_MAX + 1];
static int s_type_n;
static char s_type_app[MACRO_WORD_MAX + 1], s_type_title[MACRO_TEXT_MAX + 1];
/* The pen, from down to up. */
static bool s_pen_on;
static int s_pen_n;
static int16_t s_pen_x[PEN_KEEP], s_pen_y[PEN_KEEP];
static int s_pen_id, s_pen_kind, s_pen_row, s_pen_col;
static char s_pen_note[MACRO_WORD_MAX + 1]; /* the control's label or the row's text */
static bool s_pen_raw;
static char s_pen_app[MACRO_WORD_MAX + 1], s_pen_title[MACRO_TEXT_MAX + 1];

/* ---- Playing ---- */

static bool s_token, s_real, s_paused;
static uint64_t s_wait_until;
static int s_pos, s_line, s_done, s_settle;
static char s_sub[MACRO_TEXT_MAX + 1]; /* a type step being posted */
static int s_sub_i, s_sub_n;

static void copy(char *out, int cap, const char *s)
{
    snprintf(out, (size_t)cap, "%s", s ? s : "");
}

static const char *cur_app_name(void)
{
    const os_app_t *a = os_current_app();
    return a ? a->name : "";
}

static const char *form_title(const ui_form_t *f)
{
    return f && f->title ? f->title : "";
}

/* A password field showing on this form? */
static bool secret_showing(ui_form_t *f)
{
    for (int i = 0; f && i < f->count; i++) {
        const ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_FIELD && w->data && ((const ui_field_t *)w->data)->secret &&
            !(w->flags & UI_F_HIDDEN)) {
            return true;
        }
    }
    return false;
}

static bool may_record(void)
{
    const os_app_t *a = os_current_app();
    return a && !(a->flags & OS_APP_LOCKED) && strcmp(a->name, "security") != 0 &&
           !secret_showing(ui_form_active());
}

static void rec_stop_tapped(void);

static void put_line(const macro_step_t *st)
{
    char line[MACRO_LINE_MAX];
    int n = macro_format(st, line, sizeof(line));
    if (n < 0 || s_len + n + 1 >= s_cap) {
        s_full = true;
        return;
    }
    memcpy(s_buf + s_len, line, (size_t)n);
    s_len += n;
    s_buf[s_len++] = '\n';
    s_buf[s_len] = '\0';
}

static void flush_type(void);

/* Writes a step, with a wait before it and the app and screen it needs. */
static void emit(const macro_step_t *st, const char *app, const char *title)
{
    if (st->kind != MACRO_TYPE) {
        flush_type();
    }
    uint64_t now = hal_time_ms();
    s_group_off = s_len;
    s_group_home = os_current_app() == os_home();
    if (s_nsteps > 0 && now - s_last_t >= 500) {
        macro_step_t w = {.kind = MACRO_WAIT, .col = -1};
        w.id = now - s_last_t > MACRO_WAIT_MAX ? MACRO_WAIT_MAX : (int)(now - s_last_t);
        w.id = w.id / 100 * 100;
        put_line(&w);
    }
    s_last_t = now;
    if (app && (strcmp(app, s_in_app) != 0 || strcmp(title, s_in_title) != 0)) {
        macro_step_t in = {.kind = MACRO_IN, .col = -1};
        copy(in.word, sizeof(in.word), app);
        copy(in.text, sizeof(in.text), title);
        put_line(&in);
        copy(s_in_app, sizeof(s_in_app), app);
        copy(s_in_title, sizeof(s_in_title), title);
    }
    put_line(st);
    s_last_kind = st->kind;
    s_nsteps++;
    if (s_full) {
        LOG_W(TAG, "recording full");
    }
}

static void flush_type(void)
{
    if (!s_type_n) {
        return;
    }
    macro_step_t st = {.kind = MACRO_TYPE, .col = -1};
    memcpy(st.text, s_type, (size_t)s_type_n);
    st.text[s_type_n] = '\0';
    s_type_n = 0;
    emit(&st, s_type_app, s_type_title);
}

static void rec_char(unsigned ch)
{
    if (ch == 0 || ch > 0xFFFF || (ch >= 0xD800 && ch <= 0xDFFF)) {
        return;
    }
    char u[4];
    int k = utf8_encode(ch, u); /* the text is kept as UTF-8 */
    if (s_type_n + k > MACRO_TEXT_MAX) {
        flush_type();
    }
    if (!s_type_n) {
        copy(s_type_app, sizeof(s_type_app), cur_app_name());
        copy(s_type_title, sizeof(s_type_title), form_title(ui_form_active()));
    }
    memcpy(s_type + s_type_n, u, (size_t)k);
    s_type_n += k;
    if (s_type_n >= MACRO_TEXT_MAX) {
        flush_type();
    }
}

/* Kinds whose tap means the same wherever it lands. */
static bool tap_kind(int kind)
{
    return kind == UI_BUTTON || kind == UI_REPEAT || kind == UI_PUSH || kind == UI_CHECK ||
           kind == UI_POPUP || kind == UI_FIELD || kind == UI_SELECTOR;
}

static void pen_start(int x, int y)
{
    s_pen_on = true;
    s_pen_n = 0;
    s_pen_x[s_pen_n] = (int16_t)x;
    s_pen_y[s_pen_n++] = (int16_t)y;
    s_pen_raw = s_modal[UI_REC_ALERT] > 0; /* an alert's buttons are not a form's */
    s_pen_id = 0;
    s_pen_row = s_pen_col = -1;
    s_pen_note[0] = '\0';
    ui_form_t *f = ui_form_active();
    copy(s_pen_app, sizeof(s_pen_app), cur_app_name());
    copy(s_pen_title, sizeof(s_pen_title), form_title(f));
    int idx = f ? ui_form_widget_at(f, x, y) : -1;
    if (idx < 0) {
        s_pen_raw = true;
        return;
    }
    const ui_widget_t *w = &f->widgets[idx];
    s_pen_id = w->id;
    s_pen_kind = w->kind;
    if (w->kind == UI_LIST || w->kind == UI_TABLE) {
        s_pen_row = ui_form_row_at(f, idx, x, y, &s_pen_col);
        if (w->kind == UI_LIST) {
            s_pen_col = -1;
            const ui_list_t *l = w->data;
            if (s_pen_row >= 0 && l->items && s_pen_row < l->count && l->items[s_pen_row]) {
                copy(s_pen_note, sizeof(s_pen_note), l->items[s_pen_row]);
            }
        }
        s_pen_raw = s_pen_raw || s_pen_row < 0;
    } else if (!tap_kind(w->kind)) {
        s_pen_raw = true;
    } else if (w->text && w->kind != UI_FIELD) {
        copy(s_pen_note, sizeof(s_pen_note), w->text);
    }
    if (!s_pen_id) {
        s_pen_raw = true;
    }
}

static void pen_add(int x, int y)
{
    if (s_pen_n < PEN_KEEP) {
        s_pen_x[s_pen_n] = (int16_t)x;
        s_pen_y[s_pen_n++] = (int16_t)y;
    } else {
        s_pen_x[PEN_KEEP - 1] = (int16_t)x; /* the end still where the pen left */
        s_pen_y[PEN_KEEP - 1] = (int16_t)y;
    }
}

static void pen_finish(void)
{
    if (!s_pen_on) {
        return;
    }
    s_pen_on = false;
    bool moved = false;
    for (int i = 1; i < s_pen_n; i++) {
        int dx = s_pen_x[i] - s_pen_x[0], dy = s_pen_y[i] - s_pen_y[0];
        if (dx > TAP_SLOP || dx < -TAP_SLOP || dy > TAP_SLOP || dy < -TAP_SLOP) {
            moved = true;
        }
    }
    macro_step_t st = {.col = -1};
    if (!s_pen_raw && !moved) {
        st.kind = s_pen_row >= 0 ? MACRO_ROW : MACRO_CONTROL;
        st.id = s_pen_id;
        st.row = s_pen_row;
        st.col = s_pen_col;
        copy(st.note, sizeof(st.note), s_pen_note);
        if (st.kind == MACRO_CONTROL) {
            s_last_ctl = s_pen_id;
        }
    } else {
        st.kind = MACRO_PEN;
        int n = s_pen_n, keep = n < MACRO_PEN_MAX ? n : MACRO_PEN_MAX;
        for (int i = 0; i < keep; i++) { /* evenly along it, the first and last kept */
            int k = keep > 1 ? i * (n - 1) / (keep - 1) : 0;
            st.px[i] = s_pen_x[k];
            st.py[i] = s_pen_y[k];
        }
        st.npts = keep;
    }
    emit(&st, s_pen_app, s_pen_title);
}

static void rec_modal(int kind, bool open)
{
    if (kind < 0 || kind > 2) {
        return;
    }
    s_modal[kind] += open ? 1 : -1;
    if (s_modal[kind] < 0) {
        s_modal[kind] = 0;
    }
    if (open && s_mode == REC && s_pen_on) {
        if (kind == UI_REC_MENU) {
            s_pen_on = false; /* the menu's choice is the step */
        } else {
            pen_finish(); /* the tap that opened it */
        }
    }
}

static void rec_menu(ui_form_t *f, const char *menu, const char *item)
{
    if (s_mode != REC || !may_record()) {
        return;
    }
    macro_step_t st = {.kind = MACRO_MENU, .col = -1};
    copy(st.word, sizeof(st.word), menu);
    copy(st.text, sizeof(st.text), item);
    emit(&st, cur_app_name(), form_title(f));
}

static void rec_popup(int result)
{
    if (s_mode != REC || result < 0 || !may_record()) {
        return;
    }
    macro_step_t st = {.kind = MACRO_ROW, .id = s_last_ctl, .row = result, .col = -1};
    emit(&st, NULL, NULL);
}

static const ui_rec_hooks_t s_hooks = {rec_menu, rec_modal, rec_popup};

void macro_init(void)
{
    size_t n;
    s_buf = hal_macro_area(&n);
    s_cap = (int)n;
    s_mode = IDLE;
    ui_set_rec_hooks(&s_hooks);
}

bool macro_recording(void)
{
    return s_mode == REC;
}

bool macro_playing(void)
{
    return s_mode == PLAY;
}

bool macro_record_start(const os_app_t *back)
{
    if (s_mode != IDLE || s_cap < 1024) {
        return false;
    }
    s_mode = REC;
    s_len = 0;
    s_buf[0] = '\0';
    s_nsteps = 0;
    s_full = false;
    s_type_n = 0;
    s_pen_on = false;
    s_in_app[0] = s_in_title[0] = '\0';
    s_last_kind = MACRO_NONE;
    s_last_t = hal_time_ms();
    s_back = back;
    s_skip_start = os_current_app() != os_home();
    ui_silk_set_rec(rec_stop_tapped);
    ui_silk_draw();
    os_switch_app(os_home());
    LOG_I(TAG, "recording");
    return true;
}

void macro_path(const char *name, bool fresh, char *out, int cap)
{
    char safe[MACRO_NAME_MAX + 1];
    int n = 0;
    for (const char *p = name; *p && n < MACRO_NAME_MAX; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == ' ' || c == '-' || c == '_';
        safe[n++] = ok ? c : '_';
    }
    while (n > 0 && safe[n - 1] == ' ') {
        n--;
    }
    safe[n] = '\0';
    if (!n || safe[0] == ' ') {
        copy(safe, sizeof(safe), "Macro");
    }
    snprintf(out, (size_t)cap, "%s/%s.txt", MACRO_DIR, safe);
    hal_fs_entry_t st;
    for (int i = 2; fresh && hal_fs_stat(out, &st) == 0 && i < 100; i++) {
        snprintf(out, (size_t)cap, "%s/%s %d.txt", MACRO_DIR, safe, i);
    }
}

bool macro_write(const char *path, const char *name, const char *steps, int len)
{
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir(MACRO_DIR);
    int fd = hal_fs_open(path, HAL_FS_WRITE);
    if (fd < 0) {
        return false;
    }
    char head[MACRO_TEXT_MAX + 40];
    int n = snprintf(head, sizeof(head), "almanac-macro %d\nname %s\n", MACRO_VERSION, name);
    bool ok = hal_fs_write(fd, head, n) == n && hal_fs_write(fd, steps, len) == len;
    return hal_fs_close(fd) >= 0 && ok;
}

/* The Stop mark tapped: ask for a name and save. */
static void rec_stop_tapped(void)
{
    if (s_mode != REC) {
        return;
    }
    flush_type();
    s_pen_on = false;
    s_mode = IDLE;
    ui_silk_set_rec(NULL);
    ui_silk_draw();
    LOG_I(TAG, "recorded %d steps", s_nsteps);
    if (!s_nsteps) {
        ui_alert(UI_ALERT_INFO, "Macro", "Nothing was recorded.", "OK");
        return;
    }
    if (s_full) {
        ui_alert(UI_ALERT_WARNING, "Macro",
                 "The macro got too long; the steps after it filled up were not kept.", "OK");
    }
    char name[MACRO_NAME_MAX + 1] = "";
    for (;;) {
        if (ui_prompt("Save Macro", "Name:", name, sizeof(name)) && name[0]) {
            break;
        }
        if (ui_alert(UI_ALERT_CONFIRM, "Discard Macro", "Throw away what was recorded?",
                     "Discard|Back") == 0) {
            return;
        }
    }
    char path[96];
    macro_path(name, true, path, sizeof(path));
    if (!macro_write(path, name, s_buf, s_len)) {
        ui_alert(UI_ALERT_ERROR, "Macro", "The macro could not be saved on the memory card.", "OK");
        return;
    }
    if (s_back) {
        os_switch_app(s_back);
    }
}

/* ---- Playback ---- */

static void post_token(void)
{
    if (!s_token) {
        evt_t e = {.type = EVT_MACRO, .pad = MACRO_MARK, .time_ms = (uint32_t)hal_time_ms()};
        s_token = evt_post(&e);
    }
}

static void inject_pen(evt_type_t type, int x, int y)
{
    evt_t e = {.type = (uint16_t)type, .pad = MACRO_MARK, .time_ms = (uint32_t)hal_time_ms()};
    e.pen.x = (int16_t)x;
    e.pen.y = (int16_t)y;
    evt_post(&e);
}

static void inject_key(evt_type_t type, unsigned code)
{
    evt_t e = {.type = (uint16_t)type, .pad = MACRO_MARK, .time_ms = (uint32_t)hal_time_ms()};
    e.key.code = (uint16_t)code;
    evt_post(&e);
}

static void play_end(void)
{
    s_mode = IDLE;
    s_paused = false;
    s_wait_until = 0;
    s_sub_n = 0;
}

void macro_stop(void)
{
    if (s_mode == PLAY) {
        play_end();
    } else if (s_mode == REC) {
        s_mode = IDLE;
        ui_silk_set_rec(NULL);
        ui_silk_draw();
    }
}

static void fail(const char *why)
{
    play_end();
    char msg[2 * MACRO_TEXT_MAX + 120];
    snprintf(msg, sizeof(msg), "Line %d: %s", s_line, why);
    LOG_W(TAG, "%s", msg);
    ui_alert(UI_ALERT_WARNING, "Macro Stopped", msg, "OK");
}

/* The next line of the file, or false at its end. */
static bool next_line(char *out, int cap)
{
    if (s_pos >= s_len) {
        return false;
    }
    int n = 0;
    while (s_pos < s_len && s_buf[s_pos] != '\n') {
        char c = s_buf[s_pos++];
        if (c != '\r' && n + 1 < cap) {
            out[n++] = c;
        }
    }
    s_pos++; /* the '\n' */
    out[n] = '\0';
    s_line++;
    return true;
}

static void tap(int x, int y)
{
    inject_pen(EVT_PEN_DOWN, x, y);
    inject_pen(EVT_PEN_UP, x, y);
}

/* Runs one step. False if playback stopped or will go on by itself (a switch, a wait). */
static bool exec(const macro_step_t *st)
{
    ui_form_t *f = ui_form_active();
    char why[2 * MACRO_TEXT_MAX + 96];
    int x, y;
    switch (st->kind) {
    case MACRO_APP: {
        const os_app_t *a = apps_find(st->word);
        if (!a) {
            snprintf(why, sizeof(why), "there is no app named \"%s\".", st->word);
            fail(why);
            return false;
        }
        if (a != os_current_app()) {
            os_switch_app(a); /* macro_app_started() goes on */
            return false;
        }
        return true;
    }
    case MACRO_IN:
        if (strcmp(cur_app_name(), st->word) != 0) {
            snprintf(why, sizeof(why), "it expected %s, but %s is open.", st->word, cur_app_name());
            fail(why);
            return false;
        }
        if (!macro_title_matches(st->text, form_title(f))) {
            snprintf(why, sizeof(why), "it expected the screen \"%s\", but \"%s\" is showing.",
                     st->text, form_title(f));
            fail(why);
            return false;
        }
        return true;
    case MACRO_CONTROL: {
        ui_widget_t *w = f ? ui_form_get(f, (uint16_t)st->id) : NULL;
        if (w && w->kind == UI_FIELD && w->data && ((ui_field_t *)w->data)->editable &&
            !(w->flags & UI_F_HIDDEN)) {
            ui_field_t *fd = w->data; /* the cursor at its end, ready for typing */
            fd->cursor = fd->sel_start = fd->sel_end = fd->len;
            ui_form_set_focus(f, w->id);
            return true;
        }
        if (!f || !ui_form_tap_point(f, (uint16_t)st->id, -1, -1, &x, &y)) {
            snprintf(why, sizeof(why), "control %d is not on this screen.", st->id);
            fail(why);
            return false;
        }
        tap(x, y);
        return true;
    }
    case MACRO_ROW:
        if (!ui_popup_point(st->row, &x, &y) &&
            (!f || !ui_form_tap_point(f, (uint16_t)st->id, st->row, st->col, &x, &y))) {
            snprintf(why, sizeof(why), "row %d of list %d is not on this screen.", st->row + 1,
                     st->id);
            fail(why);
            return false;
        }
        tap(x, y);
        return true;
    case MACRO_TYPE:
        copy(s_sub, sizeof(s_sub), st->text);
        s_sub_n = (int)strlen(s_sub);
        s_sub_i = 0;
        return true;
    case MACRO_MENU: {
        uint16_t cmd;
        if (!f || !ui_form_menu_find(f, st->word, st->text, &cmd)) {
            snprintf(why, sizeof(why), "this screen has no menu item %s > %s.", st->word, st->text);
            fail(why);
            return false;
        }
        ui_form_menu_do(f, cmd);
        return true;
    }
    case MACRO_KEY: {
        evt_key_t k = evt_key_from_name(st->word);
        if (k == KEY_NONE) {
            snprintf(why, sizeof(why), "there is no button \"%s\".", st->word);
            fail(why);
            return false;
        }
        inject_key(EVT_KEY_DOWN, k);
        inject_key(EVT_KEY_UP, k);
        return true;
    }
    case MACRO_PEN:
        inject_pen(EVT_PEN_DOWN, st->px[0], st->py[0]);
        for (int i = 1; i < st->npts; i++) {
            inject_pen(EVT_PEN_MOVE, st->px[i], st->py[i]);
        }
        inject_pen(EVT_PEN_UP, st->px[st->npts - 1], st->py[st->npts - 1]);
        return true;
    case MACRO_WAIT:
        if (s_real && !s_modal[0] && !s_modal[1] && !s_modal[2] && st->id > 0) {
            int ms = st->id > MACRO_WAIT_MAX ? MACRO_WAIT_MAX : st->id;
            s_wait_until = hal_time_ms() + (uint64_t)ms; /* macro_tick() goes on */
            return false;
        }
        return true;
    default:
        return true;
    }
}

static void play_step(void)
{
    if (s_paused || s_wait_until) {
        return;
    }
    if (evt_pending() > 0 && s_settle < SETTLE_MAX) {
        s_settle++; /* let the last step finish first */
        post_token();
        return;
    }
    s_settle = 0;
    if (secret_showing(ui_form_active())) {
        s_paused = true; /* the user answers; macro_tick() goes on */
        return;
    }
    if (s_sub_i < s_sub_n) { /* typing, a few characters at a time */
        for (int k = 0; k < TYPE_CHUNK && s_sub_i < s_sub_n; k++) {
            int len;
            uint32_t cp = utf8_decode(s_sub + s_sub_i, s_sub_n - s_sub_i, &len);
            s_sub_i += len ? len : 1;
            inject_key(EVT_CHAR, cp); /* a character, however many bytes */
        }
        post_token();
        return;
    }
    char line[MACRO_LINE_MAX];
    macro_step_t st;
    do {
        if (!next_line(line, sizeof(line))) {
            LOG_I(TAG, "played %d steps", s_done);
            play_end();
            return;
        }
        macro_parse(line, &st); /* checked when loaded */
    } while (st.kind == MACRO_NONE || st.kind == MACRO_HEADER || st.kind == MACRO_NAME);
    if (++s_done > MACRO_STEP_LIMIT) {
        fail("the macro took too many steps.");
        return;
    }
    if (exec(&st)) {
        post_token();
    }
}

bool macro_play(const char *path, bool real_speed)
{
    if (s_mode != IDLE || s_cap < 1024) {
        return false;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        ui_alert(UI_ALERT_ERROR, "Macro", "The macro could not be read.", "OK");
        return false;
    }
    int n = hal_fs_read(fd, s_buf, s_cap - 1);
    char extra;
    bool more = n == s_cap - 1 && hal_fs_read(fd, &extra, 1) == 1;
    hal_fs_close(fd);
    if (n < 0 || more) {
        ui_alert(UI_ALERT_ERROR, "Macro",
                 n < 0 ? "The macro could not be read." : "The macro is too long to play.", "OK");
        return false;
    }
    s_buf[n] = '\0';
    s_len = n;
    /* Every line checked first: a bad one stops nothing halfway. */
    s_pos = s_line = 0;
    char line[MACRO_LINE_MAX];
    macro_step_t st;
    bool header = false;
    while (next_line(line, sizeof(line))) {
        bool ok = macro_parse(line, &st);
        if (ok && st.kind == MACRO_NONE) {
            continue;
        }
        if (!header) {
            ok = ok && st.kind == MACRO_HEADER && st.id >= 1 && st.id <= MACRO_VERSION;
            header = true;
        }
        if (!ok) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Line %d is not a step this version knows.", s_line);
            ui_alert(UI_ALERT_ERROR, "Macro", msg, "OK");
            return false;
        }
    }
    s_pos = s_line = s_done = s_settle = 0;
    s_sub_i = s_sub_n = 0;
    s_paused = false;
    s_wait_until = 0;
    s_real = real_speed;
    s_mode = PLAY;
    LOG_I(TAG, "playing %s", path);
    post_token();
    return true;
}

/* ---- The OS's calls ---- */

bool macro_handle(const evt_t *e)
{
    if (e->type != EVT_MACRO) {
        return false;
    }
    s_token = false;
    if (s_mode == PLAY) {
        play_step();
    }
    return true;
}

void macro_app_started(const os_app_t *app)
{
    if (s_mode == PLAY) {
        post_token();
        return;
    }
    if (s_mode != REC) {
        return;
    }
    if (s_skip_start) {
        s_skip_start = false;
        return;
    }
    flush_type();
    s_pen_on = false;
    if (!strcmp(app->name, "security") || (app->flags & OS_APP_LOCKED)) {
        return;
    }
    /* The button or the launcher's icon that opened it: "app" says it better. */
    if (s_nsteps > 0 && (s_last_kind == MACRO_KEY || (s_group_home && s_last_kind != MACRO_APP))) {
        s_len = s_group_off;
        s_buf[s_len] = '\0';
        s_nsteps--;
    }
    macro_step_t st = {.kind = MACRO_APP, .col = -1};
    copy(st.word, sizeof(st.word), app->name);
    copy(st.note, sizeof(st.note), app->title);
    emit(&st, NULL, NULL);
    s_in_app[0] = s_in_title[0] = '\0'; /* the next step says where it is */
}

void macro_tick(void)
{
    if (s_mode != PLAY) {
        return;
    }
    if (s_paused && !secret_showing(ui_form_active())) {
        s_paused = false;
        post_token();
    }
    if (s_wait_until && hal_time_ms() >= s_wait_until) {
        s_wait_until = 0;
        post_token();
    }
}

int32_t macro_wait_ms(void)
{
    if (s_mode != PLAY || !s_wait_until) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s_wait_until ? 0 : (int32_t)(s_wait_until - now);
}

bool macro_observe(const evt_t *e)
{
    bool injected = e->pad == MACRO_MARK;
    if (s_mode == PLAY) {
        if (!injected && !s_paused &&
            (e->type == EVT_PEN_DOWN || e->type == EVT_KEY_DOWN || e->type == EVT_CHAR)) {
            play_end();
            ui_alert(UI_ALERT_INFO, "Macro Stopped",
                     "The macro stopped because the screen was tapped or a button pressed.", "OK");
            return true;
        }
        return false;
    }
    if (s_mode != REC || injected) {
        return false;
    }
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_pen_on = false;
        if (e->pen.y < ui_app_height() && !s_modal[UI_REC_MENU] && !s_modal[UI_REC_POPUP] &&
            may_record()) {
            pen_start(e->pen.x, e->pen.y);
        }
        break;
    case EVT_PEN_MOVE:
        if (s_pen_on) {
            pen_add(e->pen.x, e->pen.y);
        }
        break;
    case EVT_PEN_UP:
        if (s_pen_on) {
            pen_add(e->pen.x, e->pen.y);
            pen_finish();
        }
        break;
    case EVT_KEY_DOWN:
        if (e->key.code != KEY_MENU && e->key.code != KEY_POWER && e->key.code < KEY_COUNT &&
            may_record()) {
            macro_step_t st = {.kind = MACRO_KEY, .col = -1};
            copy(st.word, sizeof(st.word), evt_key_name((evt_key_t)e->key.code));
            emit(&st, NULL, NULL);
        }
        break;
    case EVT_CHAR:
        if (may_record()) {
            rec_char(e->key.code);
        }
        break;
    default:
        break;
    }
    return false;
}
