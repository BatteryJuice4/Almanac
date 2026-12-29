/*
 * calls.c — Calls: the calls made, taken and missed, newest first, and dialling. The number keys
 * write a number at the bottom from anywhere; the Call key (or OK) dials it, or calls the one
 * chosen in the list. 0 held is +, 1 held calls the voicemail.
 */
#include "apps/calls/calls.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/address.h"
#include "apps/icons.h"
#include "apps/messages/messages.h"
#include "hal.h"
#include "os/alertsnd.h"
#include "os/call.h"
#include "os/cell.h"
#include "os/dt.h"
#include "os/keypad.h"
#include "os/open.h"
#include "os/part.h"
#include "os/tr.h"
#include "os/tz.h"
#include "pda.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/phonebar.h"
#include "ui/theme.h"

#define ROWS  100
#define ROW_H 30
#define TOP   18
#define DIAL_H 34

enum { ID_TABLE = 1, ID_SCROLL, ID_NUM };
enum { CMD_CALL = 1, CMD_TEXT, CMD_VOICEMAIL, CMD_ADDRESS, CMD_VMNUM, CMD_DELETE, CMD_CLEAR };

static call_rec_t *s_rec;
static int s_n;
static uint32_t s_version;
static char s_num[SMS_NUM_MAX];
static bool s_dialled; /* by the Call key */

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void num_draw(ui_widget_t *w);

static ui_table_t s_table = {.cols = 1, .sel = -1, .row_h = ROW_H, .draw_cell = cell, .scroll_id = ID_SCROLL};
static ui_scroll_t s_scroll;
static ui_gadget_t s_num_g = {num_draw, NULL};
static ui_widget_t s_w[] = {
    {ID_TABLE, UI_TABLE, UI_F_HOLD, {0, TOP, 229, 240 - TOP - DIAL_H - 2}, NULL, NULL, 0, &s_table, UI_A_FILL},
    {ID_SCROLL, UI_SCROLL, 0, {230, TOP, 10, 240 - TOP - DIAL_H - 2}, NULL, NULL, 0, &s_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_NUM, UI_GADGET, 0, {0, 240 - DIAL_H, 240, DIAL_H}, NULL, NULL, 0, &s_num_g, UI_A_BOTTOM | UI_A_WIDE},
};

static const ui_menu_item_t s_call_items[] = {
    {CMD_CALL, "Call", 0},
    {CMD_TEXT, "Send Text", 0},
    {CMD_ADDRESS, "Add to Address", 0},
    {CMD_DELETE, "Delete", 0},
    {CMD_CLEAR, "Delete All...", 0},
};
static const ui_menu_item_t s_vm_items[] = {
    {CMD_VOICEMAIL, "Call Voicemail", 0},
    {CMD_VMNUM, "Voicemail Number...", 0},
};
static const ui_menu_t s_menus[] = {{"Call", s_call_items, 5}, {"Voicemail", s_vm_items, 2}};
static const ui_menubar_t s_menubar = {s_menus, 2};
static ui_form_t s_form = {.title = "Calls", .widgets = s_w, .count = 3, .menu = &s_menubar};

/* The voicemail has the first row when some waits. */
static int vm_rows(void)
{
    return call_vm_waiting() > 0 ? 1 : 0;
}

static const call_rec_t *chosen(void)
{
    int i = s_table.sel - vm_rows();
    return i >= 0 && i < s_n ? &s_rec[i] : NULL;
}

/* ---- Drawing ---- */

/* An arrow out or in, or a cross for one missed. */
static void kind_mark(int x, int y, int kind, ui_color_t c)
{
    if (kind == CALL_K_MISSED || kind == CALL_K_DECLINED) {
        ui_fb_line(x, y, x + 8, y + 8, c);
        ui_fb_line(x + 1, y, x + 9, y + 8, c);
        ui_fb_line(x + 8, y, x, y + 8, c);
        ui_fb_line(x + 9, y, x + 1, y + 8, c);
        return;
    }
    ui_fb_line(x, y + 8, x + 8, y, c);
    ui_fb_line(x + 1, y + 8, x + 9, y, c);
    if (kind == CALL_K_OUT) {
        ui_fb_fill_rect(x + 3, y, 7, 2, c);
        ui_fb_fill_rect(x + 8, y, 2, 7, c);
    } else {
        ui_fb_fill_rect(x, y + 7, 7, 2, c);
        ui_fb_fill_rect(x, y + 2, 2, 7, c);
    }
}

static void when_text(int64_t t, char *out, int cap)
{
    dt_t d, now;
    dt_from_secs(tz_local(t), &d);
    dt_from_secs(tz_now(), &now);
    if (d.year == now.year && d.month == now.month && d.day == now.day) {
        dt_format_time(d.hour, d.min, out, cap);
    } else {
        dt_format_date_short(d.year, d.month, d.day, out, cap);
    }
}

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    ui_color_t ink = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    char t[48];
    if (row < vm_rows()) {
        ui_draw_circle(r.x + 7, r.y + 12, 4, ink); /* a tape */
        ui_draw_circle(r.x + 17, r.y + 12, 4, ink);
        ui_fb_hline(r.x + 7, r.y + 16, 11, ink);
        ui_text_draw(&ui_font_bold, r.x + 28, r.y + 2, tr("Voicemail"), ink);
        int n = call_vm_waiting();
        snprintf(t, sizeof(t), tr(n == 1 ? "%d new message" : "%d new messages"), n);
        ui_text_draw(&ui_font_small, r.x + 28, r.y + 17, t, ink);
        return;
    }
    row -= vm_rows();
    if (row >= s_n) {
        return;
    }
    const call_rec_t *c = &s_rec[row];
    bool missed = c->kind == CALL_K_MISSED;
    when_text(c->time, t, sizeof(t));
    int ww = ui_text_width(&ui_font_small, t);
    ui_text_draw(&ui_font_small, r.x + r.w - ww - 4, r.y + 4, t, ink);
    kind_mark(r.x + 7, r.y + 9, c->kind, ink);
    const char *who = c->name[0] ? c->name : c->num[0] ? c->num : tr("Unknown number");
    ui_text_draw_trunc(missed ? &ui_font_bold : &ui_font_std, r.x + 28, r.y + 2, who, r.w - 38 - ww, ink);
    static const char *const k[] = {"Outgoing", "Incoming", "Missed", "Declined"};
    const char *what = tr(c->kind == CALL_K_OUT && !c->secs ? "No answer" : k[c->kind & 3]);
    if (c->secs) {
        snprintf(t, sizeof(t), "%.30s, %d:%02d", what, (int)(c->secs / 60), (int)(c->secs % 60));
    } else {
        snprintf(t, sizeof(t), "%.40s", what);
    }
    ui_text_draw(&ui_font_small, r.x + 28, r.y + 17, t, ink);
}

static void num_draw(ui_widget_t *w)
{
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_hline(r.x, r.y, r.w, ui_role(UI_ROLE_FRAME));
    if (s_num[0]) {
        const ui_font_t *f = ui_font_fit(&ui_font_large, s_num, r.w - 16);
        int tw = ui_text_width(f, s_num), x = r.x + (r.w - tw) / 2;
        ui_text_draw(f, x, ui_text_center_y(f, r.y, r.h), s_num, fg);
        ui_fb_fill_rect(x + tw + 1, r.y + 8, 2, r.h - 16, ui_role(UI_ROLE_CURSOR));
        return;
    }
    const char *s = cell_state() != CELL_READY ? cell_state_text()
                    : cell_volte() == 0          ? "No VoLTE here: calls may not work."
                                                 : "Type a number, or choose a call.";
    ui_draw_text_centered(&ui_font_std, r, tr(s), fg);
}

/* ---- What shows ---- */

static void soft(void)
{
    if (s_num[0]) {
        ui_phonebar_set_names("Menu", "Call", "Clear");
    } else {
        ui_phonebar_set_names("Menu", s_table.rows ? "Select" : "", "Back");
    }
}

static void load(void)
{
    s_version = call_log_version();
    s_n = s_rec ? call_log_read(s_rec, ROWS) : 0;
    s_table.rows = (int16_t)(s_n + vm_rows());
    if (s_table.sel >= s_table.rows) {
        s_table.sel = (int16_t)(s_table.rows - 1);
    }
    if (s_table.sel < 0 && s_table.rows) {
        s_table.sel = 0;
    }
}

static void redraw(void)
{
    ui_form_draw(&s_form);
    soft();
}

bool calls_dial(const char *number)
{
    const char *no = call_dial(number);
    if (no) {
        ui_alert(UI_ALERT_INFO, "Calls", no, "OK");
        return false;
    }
    call_show();
    return true;
}

static void dial(void)
{
    if (s_num[0]) {
        if (calls_dial(s_num)) {
            s_num[0] = '\0';
        }
        redraw();
    } else if (chosen() && chosen()->num[0]) {
        calls_dial(chosen()->num);
    }
}

static void set_vm_number(void)
{
    char n[SMS_NUM_MAX];
    call_vm_number(n, sizeof(n));
    if (ui_prompt_tel("Voicemail Number", "Number:", n, sizeof(n))) {
        call_set_vm_number(n);
    }
}

static void call_voicemail_box(void)
{
    char n[SMS_NUM_MAX];
    call_vm_number(n, sizeof(n));
    if (!n[0]) { /* the SIM doesn't say */
        set_vm_number();
        call_vm_number(n, sizeof(n));
    }
    if (n[0]) {
        calls_dial(n);
    }
}

/* The Call key (os/call.h): the number written, or the one chosen. */
static bool here(char *num, int cap)
{
    if (s_num[0]) {
        snprintf(num, (size_t)cap, "%s", s_num);
        s_dialled = true; /* goes once it is dialled; stays if it can't be */
    } else if (s_table.sel >= 0 && s_table.sel < vm_rows()) {
        call_vm_number(num, cap);
    } else if (chosen()) {
        snprintf(num, (size_t)cap, "%s", chosen()->num);
    }
    return true;
}

static void command(int id)
{
    const call_rec_t *c = chosen();
    const char *num = s_num[0] ? s_num : c ? c->num : "";
    switch (id) {
    case CMD_CALL:
        dial();
        break;
    case CMD_TEXT:
        if (num[0]) {
            messages_open_to(num);
        }
        break;
    case CMD_ADDRESS:
        if (num[0]) {
            address_new_with(num);
        }
        break;
    case CMD_VOICEMAIL:
        call_voicemail_box();
        break;
    case CMD_VMNUM:
        set_vm_number();
        break;
    case CMD_DELETE:
        if (c) {
            call_log_remove(c);
            load();
            redraw();
        }
        break;
    case CMD_CLEAR:
        if (s_n && ui_alert(UI_ALERT_CONFIRM, "Calls", "Delete the whole list of calls?", "Delete|Cancel") == 0) {
            call_log_remove(NULL);
            load();
            redraw();
        }
        break;
    default:
        break;
    }
}

/* Under the row, as a popup. */
static int menu_at(int row, const char *const *items, int n)
{
    int y = TOP + (row - s_table.top) * ROW_H + 20, w = 60;
    for (int i = 0; i < n; i++) {
        int tw = ui_text_width(&ui_font_std, tr(items[i])) + 12;
        w = tw > w ? tw : w;
    }
    ui_list_t l = {.items = items, .count = (int16_t)n, .sel = 0};
    return ui_popup_list(&l, ui_rect(28, y, w, 0), n);
}

static void row_menu(int row)
{
    static const char *const k[] = {"Call", "Send Text", "Delete", "Add to Address"};
    static const int cmd[] = {CMD_CALL, CMD_TEXT, CMD_DELETE, CMD_ADDRESS};
    s_table.sel = (int16_t)row;
    if (row < vm_rows()) {
        call_voicemail_box();
        return;
    }
    const call_rec_t *c = chosen();
    if (!c) {
        return;
    }
    if (!c->num[0]) { /* withheld */
        if (menu_at(row, &k[2], 1) == 0) {
            command(CMD_DELETE);
        }
        return;
    }
    int i = menu_at(row, k, c->name[0] ? 3 : 4);
    if (i >= 0) {
        command(cmd[i]);
    }
}

/* ---- App ---- */

static void calls_start(void)
{
    s_rec = os_app_alloc(ROWS * sizeof(call_rec_t));
    s_table.top = 0;
    s_table.sel = -1;
    s_num[0] = '\0';
    s_dialled = false;
    open_kind_t kind;
    const char *link = open_take(&calls_app, &kind); /* a tel: link: shown, not dialled */
    if (link && kind == OPEN_URL) {
        char n[40];
        open_url_target(link, n, sizeof(n));
        sms_number_clean(n, s_num, sizeof(s_num));
    }
    keypad_want_dial(true);
    call_set_here(here);
    cell_watch(true);
    load();
    redraw();
}

static void calls_stop(void)
{
    cell_watch(false);
}

static void calls_handle(const evt_t *e)
{
    if (s_dialled && (call_busy() || call_log_version() != s_version)) {
        s_dialled = false;
        s_num[0] = '\0';
        redraw();
    }
    if (call_log_version() != s_version) { /* one more, or voicemail */
        load();
        redraw();
    }
    if (e->type == EVT_REDRAW || part_news(e)) {
        redraw();
        return;
    }
    size_t n = strlen(s_num);
    if (e->type == EVT_CHAR && e->key.code < 128) {
        char c = (char)e->key.code;
        if (c == '\n' && n) {
            dial();
            return;
        }
        if (c && strchr("0123456789*#", c)) {
            s_dialled = false;
            if (n < sizeof(s_num) - 1) {
                s_num[n] = c;
                s_num[n + 1] = '\0';
            }
            ui_form_draw_widget(&s_form, ID_NUM);
            soft();
            return;
        }
    }
    if (e->type == EVT_KEY_DOWN) {
        if (e->key.code == KEY_BACK) {
            if (!n) {
                os_switch_app(os_home());
                return;
            }
            s_num[n - 1] = '\0';
            ui_form_draw_widget(&s_form, ID_NUM);
            soft();
            return;
        }
        if (e->key.code == KEY_WORDS_HELD && n && s_num[n - 1] == '0') {
            if (n == 1) { /* + only comes first */
                s_num[0] = '+';
                ui_form_draw_widget(&s_form, ID_NUM);
            }
            return;
        }
        if (e->key.code == KEY_WORDS_HELD + 1 && n == 1) {
            s_num[0] = '\0';
            call_voicemail_box();
            redraw();
            return;
        }
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        command(e->ctl.id);
        redraw();
    } else if (e->type == EVT_TBL_SELECT || e->type == EVT_ROW_HOLD) {
        row_menu(e->ctl.value);
        soft();
    }
}

const os_app_t calls_app = {
    .name = "calls",
    .title = "Calls",
    .start = calls_start,
    .handle = calls_handle,
    .stop = calls_stop,
    .draw_icon = icon_calls,
    .flags = OS_APP_NEEDS_CALLS,
    .categories = PDA_CAT_COMMUNICATION,
    .opens = "tel:",
};

void calls_setup(void)
{
    call_set_screen(call_screen_run);
    call_set_names(address_who);
    cell_set_names(address_who); /* the new-text alert too */
    alertsnd_set_contacts(address_tones); /* each contact's ringtone and text tone */
}
