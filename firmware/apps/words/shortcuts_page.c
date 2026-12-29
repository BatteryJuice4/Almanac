/*
 * shortcuts_page — Settings > Words > Shortcuts...: the text shortcuts (os/shortcuts.h): a
 * list of codes and their texts, and a page to write one, with buttons for today's date, the
 * time and the day of the week.
 */
#include <stdio.h>
#include <string.h>

#include "apps/words/words.h"
#include "os/shortcuts.h"
#include "os/words.h"
#include "ui/form.h"

/* ---- The list --------------------------------------------------------------------------- */

enum { ID_LIST = 1, ID_SCROLL, ID_EMPTY, ID_HELP, ID_DONE, ID_NEW };

static const char **s_items;
static void list_item(int i, ui_rect_t r, bool sel);
static ui_list_t s_list = {.sel = -1, .draw_item = list_item};

static ui_widget_t s_list_w[] = {
    {ID_LIST, UI_LIST, 0, {4, 46, 232, 164}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_EMPTY, UI_LABEL, UI_F_HIDDEN, {14, 110, 212, 14}, "No shortcuts yet.", NULL, 0, NULL},
    {ID_HELP,
     UI_LABEL,
     0,
     {6, 19, 228, 24},
     "Type a shortcut and a space to replace it with its text. Backspace undoes it.",
     &ui_font_small,
     0,
     NULL,
     UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_NEW, UI_BUTTON, 0, {54, 216, 40, 16}, "New", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_list_form = {
    .title = "Shortcuts",
    .widgets = s_list_w,
    .count = (int)(sizeof(s_list_w) / sizeof(s_list_w[0])),
};

/* ---- One shortcut ----------------------------------------------------------------------- */

enum { ID_CODE = 1, ID_CODE_L, ID_TEXT, ID_TEXT_L, ID_ADD_L, ID_DATE, ID_TIME, ID_DAY, ID_OK, ID_CANCEL, ID_DELETE };

static char s_code[SHORTCUT_CODE_MAX], s_text[SHORTCUT_TEXT_MAX], s_was[SHORTCUT_CODE_MAX];
static ui_field_t s_fcode = {.buf = s_code, .cap = sizeof(s_code), .editable = true, .no_words = true};
static ui_field_t s_ftext = {
    .buf = s_text, .cap = sizeof(s_text), .multiline = true, .editable = true, .no_words = true};

static ui_widget_t s_edit_w[] = {
    {ID_CODE, UI_FIELD, 0, {72, 22, 110, 16}, NULL, NULL, 0, &s_fcode, 0, UI_S_FIELD_BOXED},
    {ID_CODE_L, UI_LABEL, 0, {6, 24, 66, 14}, "Shortcut:", &ui_font_bold, 0, NULL},
    {ID_TEXT_L, UI_LABEL, 0, {6, 44, 200, 14}, "Expands to:", &ui_font_bold, 0, NULL},
    {ID_TEXT, UI_FIELD, 0, {6, 60, 228, 104}, NULL, NULL, 0, &s_ftext, UI_A_WIDE | UI_A_TALL, UI_S_FIELD_BOXED},
    {ID_ADD_L, UI_LABEL, 0, {6, 174, 84, 14}, "Put in today's:", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DATE, UI_BUTTON, 0, {92, 172, 40, 16}, "Date", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_TIME, UI_BUTTON, 0, {138, 172, 40, 16}, "Time", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DAY, UI_BUTTON, 0, {184, 172, 40, 16}, "Day", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_OK, UI_BUTTON, 0, {6, 216, 40, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {54, 216, 50, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DELETE, UI_BUTTON, 0, {112, 216, 50, 16}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_edit_form = {
    .title = "Shortcut",
    .widgets = s_edit_w,
    .count = (int)(sizeof(s_edit_w) / sizeof(s_edit_w[0])),
};

static ui_form_t *s_form;

static void list_item(int i, ui_rect_t r, bool sel)
{
    ui_color_t c = ui_role(sel ? UI_ROLE_TITLE_TEXT : UI_ROLE_TEXT);
    ui_text_draw(&ui_font_bold, r.x + 3, r.y + 1, shortcuts_code(i), c);
    char line[64];
    const char *t = shortcuts_text(i);
    int n = 0;
    for (; t[n] && n < (int)sizeof(line) - 1; n++) {
        line[n] = t[n] == '\n' ? ' ' : t[n];
    }
    line[n] = '\0';
    ui_text_draw_trunc(&ui_font_std, r.x + 62, r.y + 1, line, r.w - 66, c);
}

static void show_list(void)
{
    int n = shortcuts_count();
    for (int i = 0; s_items && i < n; i++) {
        s_items[i] = shortcuts_code(i);
    }
    s_list.items = s_items;
    s_list.count = (int16_t)(s_items ? n : 0);
    s_list.sel = -1;
    s_list_w[1].flags = n ? UI_F_HIDDEN : 0;
    s_form = &s_list_form;
    s_form->track = -1;
    ui_form_draw(s_form);
}

static void show_edit(int i)
{
    snprintf(s_was, sizeof(s_was), "%s", i >= 0 ? shortcuts_code(i) : "");
    s_form = &s_edit_form;
    s_form->track = -1;
    ui_field_set_text(s_form, ID_CODE, s_was);
    ui_field_set_text(s_form, ID_TEXT, i >= 0 ? shortcuts_text(i) : "");
    s_edit_w[sizeof(s_edit_w) / sizeof(s_edit_w[0]) - 1].flags = i >= 0 ? 0 : UI_F_HIDDEN;
    s_form->focus = i >= 0 ? ID_TEXT : ID_CODE;
    ui_form_draw(s_form);
}

static void shortcuts_start(void)
{
    words_ready();
    s_items = os_app_alloc(SHORTCUTS_MAX * sizeof(*s_items));
    show_list();
}

static void insert(const char *s)
{
    while (*s) {
        ui_field_insert(s_form, ID_TEXT, (unsigned char)*s++);
    }
    ui_form_set_focus(s_form, ID_TEXT);
}

static void ok(void)
{
    const char *why = shortcuts_check(s_code);
    if (why || !s_text[0]) {
        ui_alert(UI_ALERT_WARNING, "Shortcut", why ? why : "Enter the text it expands to.", "OK");
        return;
    }
    if (s_was[0] && strcmp(s_was, s_code) != 0) {
        shortcuts_remove(s_was);
    }
    if (!shortcuts_set(s_code, s_text)) {
        ui_alert(UI_ALERT_WARNING, "Shortcut",
                 "Couldn't save it. Check that an SD card is inserted and has space.", "OK");
    }
    show_list();
}

static void shortcuts_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_LST_SELECT && e->ctl.value >= 0) {
            show_edit(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            if (shortcuts_count() >= SHORTCUTS_MAX) {
                ui_alert(UI_ALERT_INFO, "Shortcuts", "Shortcut limit reached (100 max).", "OK");
                return;
            }
            show_edit(-1);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
            os_switch_app(&words_app);
        }
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_DATE:
        insert("{date}");
        break;
    case ID_TIME:
        insert("{time}");
        break;
    case ID_DAY:
        insert("{day}");
        break;
    case ID_OK:
        ok();
        break;
    case ID_DELETE:
        shortcuts_remove(s_was);
        show_list();
        break;
    case ID_CANCEL:
        show_list();
        break;
    }
}

const os_app_t shortcuts_app = {
    .name = "shortcuts",
    .title = "Shortcuts",
    .start = shortcuts_start,
    .handle = shortcuts_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
