/*
 * gallery — developer app that shows every font and widget, one page at a time.
 * The screenshot tests in tests/ui/ drive it; left/right change pages.
 */
#include "apps/gallery/gallery.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "ui/form.h"
#include "ui/silk.h"

/* ---- Fonts page (custom drawing, no widgets) ------------------------------------------- */

typedef struct {
    const ui_font_t *font;
    int x, y;
} wrap_ctx_t;

static void wrap_line(void *ctx, const char *start, int len)
{
    wrap_ctx_t *w = ctx;
    ui_text_draw_n(w->font, w->x, w->y, start, len, ui_role(UI_ROLE_TEXT));
    w->y += w->font->line_height;
}

static int specimen(const ui_font_t *f, int y, const char *text)
{
    ui_text_draw(&ui_font_small, 4, y, f->name, ui_role(UI_ROLE_FRAME));
    ui_fb_hline(4 + ui_text_width(&ui_font_small, f->name) + 4, y + 5, 200,
                ui_role(UI_ROLE_FRAME));
    y += ui_font_small.line_height;
    wrap_ctx_t w = {f, 4, y};
    ui_text_wrap(f, text, ui_fb_width() - 8, wrap_line, &w);
    return w.y + 2;
}

static void draw_fonts(struct ui_form *f)
{
    (void)f;
    static const char ascii[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz "
                                "0123456789 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    ui_fb_fill_rect(0, 0, ui_fb_width(), ui_fb_height(), ui_role(UI_ROLE_FORM_BG));
    int y = 2;
    y = specimen(&ui_font_std, y, ascii);
    y = specimen(&ui_font_std, y, "The quick brown fox jumps over the lazy dog. Meet at 10:30?");
    y = specimen(&ui_font_bold, y, ascii);
    y = specimen(&ui_font_small, y, ascii);
    y = specimen(&ui_font_large, y, "Large 0123456789 AaBbGgJjQqRr 12:45 pm");
    ui_text_draw_trunc(&ui_font_std, 4, y, "Truncated text that is far too long to fit", 150,
                       ui_role(UI_ROLE_ACCENT));
}

static ui_form_t s_fonts_form = {.title = NULL, .draw = draw_fonts};

/* ---- Controls page --------------------------------------------------------------------- */

enum {
    ID_OK = 1,
    ID_CANCEL,
    ID_DISABLED,
    ID_DAY,
    ID_WEEK,
    ID_MONTH,
    ID_CHK_DONE,
    ID_CHK_ALARM,
    ID_CHK_OFF,
    ID_CAT_LABEL,
    ID_CAT,
    ID_COUNT,
    ID_MINUS,
    ID_PLUS,
    ID_CENTER,
    ID_RIGHT,
    ID_DONE,
};

enum { CMD_NEW = 100, CMD_DELETE, CMD_BEAM, CMD_UNDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_ABOUT };

static const ui_menu_item_t s_record_items[] = {
    {CMD_NEW, "New Item", 'N'},
    {CMD_DELETE, "Delete Item...", 'D'},
    {0, NULL, 0},
    {CMD_BEAM, "Beam Item", 'B'},
};
static const ui_menu_item_t s_edit_items[] = {
    {CMD_UNDO, "Undo", 'U'}, {CMD_CUT, "Cut", 'X'}, {CMD_COPY, "Copy", 'C'},
    {CMD_PASTE, "Paste", 'P'},
};
static const ui_menu_item_t s_options_items[] = {
    {CMD_ABOUT, "About Gallery", 0},
};
static const ui_menu_t s_menus[] = {
    {"Record", s_record_items, 4},
    {"Edit", s_edit_items, 4},
    {"Options", s_options_items, 1},
};
static const ui_menubar_t s_menubar = {s_menus, 3};

static const char *const s_categories[] = {"All", "Business", "Personal", "Quick List",
                                           "Unfiled", "Edit Categories..."};
static ui_list_t s_cat_list = {s_categories, 6, 1, 0, NULL};
static char s_count_text[16] = "Count: 0";
static int s_count;

static ui_widget_t s_controls_w[] = {
    {ID_OK, UI_BUTTON, 0, {8, 24, 46, 18}, "OK", NULL, 0, NULL},
    {ID_CANCEL, UI_BUTTON, 0, {60, 24, 60, 18}, "Cancel", NULL, 0, NULL},
    {ID_DISABLED, UI_BUTTON, UI_F_DISABLED, {126, 24, 70, 18}, "Disabled", NULL, 0, NULL},
    {ID_DAY, UI_PUSH, UI_F_ON, {8, 50, 50, 18}, "Day", NULL, 1, NULL},
    {ID_WEEK, UI_PUSH, 0, {57, 50, 50, 18}, "Week", NULL, 1, NULL},
    {ID_MONTH, UI_PUSH, 0, {106, 50, 50, 18}, "Month", NULL, 1, NULL},
    {ID_CHK_DONE, UI_CHECK, UI_F_ON, {8, 76, 160, 16}, "Show completed", NULL, 0, NULL},
    {ID_CHK_ALARM, UI_CHECK, 0, {8, 96, 100, 16}, "Alarm", NULL, 0, NULL},
    {ID_CHK_OFF, UI_CHECK, UI_F_DISABLED, {120, 96, 110, 16}, "Disabled", NULL, 0, NULL, UI_A_RIGHT},
    {ID_CAT_LABEL, UI_LABEL, UI_F_RIGHT, {8, 120, 74, 16}, "Category:", &ui_font_bold, 0, NULL},
    {ID_CAT, UI_POPUP, 0, {88, 120, 120, 16}, "Business", NULL, 0, &s_cat_list},
    {ID_COUNT, UI_LABEL, 0, {8, 144, 84, 18}, s_count_text, NULL, 0, NULL},
    {ID_MINUS, UI_REPEAT, 0, {96, 144, 24, 18}, "-", NULL, 0, NULL},
    {ID_PLUS, UI_REPEAT, 0, {124, 144, 24, 18}, "+", NULL, 0, NULL},
    {ID_CENTER, UI_LABEL, UI_F_CENTER, {0, 170, 240, 16}, "Centered label", NULL, 0, NULL, UI_A_WIDE},
    {ID_RIGHT, UI_LABEL, UI_F_RIGHT, {0, 190, 236, 16}, "Right-aligned small", &ui_font_small,
     0, NULL, UI_A_BOTTOM | UI_A_WIDE},
    {ID_DONE, UI_BUTTON, 0, {8, 216, 50, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_controls_form = {
    .title = "Controls",
    .widgets = s_controls_w,
    .count = (int)(sizeof(s_controls_w) / sizeof(s_controls_w[0])),
    .menu = &s_menubar,
};

/* ---- Fields page ----------------------------------------------------------------------- */

enum { ID_NAME_LABEL = 1, ID_NAME, ID_NOTE_LABEL, ID_NOTE, ID_NOTE_SCROLL };

static char s_name_buf[32];
static char s_note_buf[600];
static ui_field_t s_name = {s_name_buf, sizeof(s_name_buf), 0, 0, 0, false, true, 0};
static ui_field_t s_note = {s_note_buf, sizeof(s_note_buf), 0, 0, 0, true, true, ID_NOTE_SCROLL};
static ui_scroll_t s_note_scroll;

static ui_widget_t s_fields_w[] = {
    {ID_NAME_LABEL, UI_LABEL, UI_F_RIGHT, {4, 24, 46, 16}, "Name:", &ui_font_bold, 0, NULL},
    {ID_NAME, UI_FIELD, 0, {54, 24, 180, 16}, NULL, NULL, 0, &s_name, UI_A_WIDE},
    {ID_NOTE_LABEL, UI_LABEL, 0, {4, 46, 60, 16}, "Note:", &ui_font_bold, 0, NULL},
    {ID_NOTE, UI_FIELD, 0, {4, 64, 220, 160}, NULL, NULL, 0, &s_note, UI_A_WIDE | UI_A_TALL},
    {ID_NOTE_SCROLL, UI_SCROLL, 0, {228, 64, 10, 160}, NULL, NULL, 0, &s_note_scroll, UI_A_RIGHT | UI_A_TALL},
};

static ui_form_t s_fields_form = {
    .title = "Fields",
    .widgets = s_fields_w,
    .count = (int)(sizeof(s_fields_w) / sizeof(s_fields_w[0])),
    .focus = ID_NOTE,
};

static const char s_note_text[] =
    "Shopping list\n"
    "- milk, eggs, bread\n"
    "- batteries for the clock\n"
    "\n"
    "Ideas: a pocket organizer that runs for weeks on one charge, with a screen you can "
    "read in sunlight and a stylus that never needs pairing. Every app opens instantly "
    "and saves as you type, so there is never a Save button. Long notes wrap at word "
    "boundaries and scroll with the bar on the right.";

/* ---- Lists page ------------------------------------------------------------------------ */

enum { ID_LIST = 1, ID_LIST_LABEL, ID_TABLE, ID_TABLE_SCROLL };

static const char *const s_fruits[] = {"Apple",  "Banana", "Cherry", "Date",  "Elderberry",
                                       "Fig",    "Grape",  "Honeydew", "Kiwi", "Lemon",
                                       "Mango",  "Nectarine"};
static ui_list_t s_fruit_list = {s_fruits, 12, 2, 0, NULL};
static char s_list_text[32] = "Chose: Cherry";

typedef struct {
    bool done;
    char prio;
    const char *text;
} todo_t;

static todo_t s_todos[] = {
    {true, '1', "Order display samples"}, {false, '1', "Check RTC footprint"},
    {false, '2', "Write keypad driver"},  {false, '2', "Measure sleep current"},
    {true, '3', "Draw launcher icons"},   {false, '3', "Pick enclosure screws"},
    {false, '4', "Buy BL-5C batteries"},  {false, '5', "Plan the mesh client"},
};
static const uint8_t s_todo_cols[] = {20, 16, 0};

static void todo_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const todo_t *t = &s_todos[row];
    if (col == 0) {
        int by = r.y + (r.h - 12) / 2;
        ui_draw_round_rect(ui_rect(r.x + 4, by, 12, 12), 1, ui_role(UI_ROLE_FRAME));
        if (t->done) {
            ui_draw_check(r.x + 6, by + 2, fg);
        }
    } else if (col == 1) {
        char p[2] = {t->prio, 0};
        ui_text_draw(&ui_font_std, r.x + 4, ui_text_center_y(&ui_font_std, r.y, r.h), p, fg);
    } else {
        ui_text_draw_trunc(&ui_font_std, r.x + 2, ui_text_center_y(&ui_font_std, r.y, r.h),
                           t->text, r.w - 4, fg);
    }
}

static ui_scroll_t s_table_scroll;
static ui_table_t s_todo_table = {8, 3, 0, -1, 16, s_todo_cols, todo_cell, NULL, ID_TABLE_SCROLL};

static ui_widget_t s_lists_w[] = {
    {ID_LIST, UI_LIST, 0, {8, 24, 110, 8 * 16 + 2}, NULL, NULL, 0, &s_fruit_list, UI_A_TALL},
    {ID_LIST_LABEL, UI_LABEL, 0, {126, 24, 110, 16}, s_list_text, NULL, 0, NULL, UI_A_RIGHT},
    {ID_TABLE, UI_TABLE, 0, {4, 160, 220, 5 * 16}, NULL, NULL, 0, &s_todo_table, UI_A_WIDE},
    {ID_TABLE_SCROLL, UI_SCROLL, 0, {228, 160, 10, 5 * 16}, NULL, NULL, 0, &s_table_scroll, UI_A_RIGHT},
};

static void draw_lists_extra(struct ui_form *f)
{
    (void)f;
    ui_fb_hline(4, 156, 232, ui_role(UI_ROLE_FRAME));
}

static ui_form_t s_lists_form = {
    .title = "Lists",
    .widgets = s_lists_w,
    .count = (int)(sizeof(s_lists_w) / sizeof(s_lists_w[0])),
    .draw = draw_lists_extra,
};

/* ---- Alerts page ----------------------------------------------------------------------- */

enum { ID_INFO = 1, ID_CONFIRM, ID_WARNING, ID_ERROR, ID_RESULT };

static char s_result_text[32] = "No alert yet";

static ui_widget_t s_alerts_w[] = {
    {ID_INFO, UI_BUTTON, 0, {8, 30, 100, 18}, "Info", NULL, 0, NULL},
    {ID_CONFIRM, UI_BUTTON, 0, {120, 30, 100, 18}, "Confirm", NULL, 0, NULL},
    {ID_WARNING, UI_BUTTON, 0, {8, 56, 100, 18}, "Warning", NULL, 0, NULL},
    {ID_ERROR, UI_BUTTON, 0, {120, 56, 100, 18}, "Error", NULL, 0, NULL},
    {ID_RESULT, UI_LABEL, 0, {8, 84, 220, 16}, s_result_text, NULL, 0, NULL, UI_A_WIDE},
};

static ui_form_t s_alerts_form = {
    .title = "Alerts",
    .widgets = s_alerts_w,
    .count = (int)(sizeof(s_alerts_w) / sizeof(s_alerts_w[0])),
};

/* ---- Pages ----------------------------------------------------------------------------- */

static ui_form_t *const s_pages[] = {
    &s_fonts_form, &s_controls_form, &s_fields_form, &s_lists_form, &s_alerts_form,
};
#define PAGE_COUNT ((int)(sizeof(s_pages) / sizeof(s_pages[0])))

static int s_page;

static void draw_page(void)
{
    ui_fb_set_clip(NULL);
    ui_form_draw(s_pages[s_page]);
    if (s_pages[s_page] != &s_fonts_form) {
        ui_silk_draw(); /* the fonts page borrows the silkscreen area */
    }
}

static void gallery_start(void)
{
    s_page = 0;
    strcpy(s_name_buf, "Ada Lovelace");
    strcpy(s_note_buf, s_note_text);
    s_note.cursor = (uint16_t)strlen(s_note_buf);
    s_name.cursor = (uint16_t)strlen(s_name_buf);
    draw_page();
}

static void handle_controls(const evt_t *e)
{
    if (e->type == EVT_CTL_REPEAT) {
        s_count += e->ctl.id == ID_PLUS ? 1 : -1;
        snprintf(s_count_text, sizeof(s_count_text), "Count: %d", s_count);
        ui_form_draw_widget(&s_controls_form, ID_COUNT);
    }
}

static void handle_lists(const evt_t *e)
{
    if (e->type == EVT_LST_SELECT) {
        snprintf(s_list_text, sizeof(s_list_text), "Chose: %s", s_fruits[e->ctl.value]);
        ui_form_draw_widget(&s_lists_form, ID_LIST_LABEL);
    } else if (e->type == EVT_TBL_SELECT && e->ctl.col == 0) {
        s_todos[e->ctl.value].done = !s_todos[e->ctl.value].done;
        ui_form_draw_widget(&s_lists_form, ID_TABLE);
    }
}

static void handle_alerts(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    int r = -1;
    switch (e->ctl.id) {
    case ID_INFO:
        r = ui_alert(UI_ALERT_INFO, "Synced", "Your memos were copied to the computer.", "OK");
        break;
    case ID_CONFIRM:
        r = ui_alert(UI_ALERT_CONFIRM, "Delete Memo",
                     "Delete the selected memo? This cannot be undone.", "OK|Cancel");
        break;
    case ID_WARNING:
        r = ui_alert(UI_ALERT_WARNING, "Low Battery",
                     "The battery is low. Plug in the charger soon.", "OK");
        break;
    case ID_ERROR:
        r = ui_alert(UI_ALERT_ERROR, "Card Error", "The memory card could not be read.",
                     "Retry|Cancel");
        break;
    default:
        return;
    }
    snprintf(s_result_text, sizeof(s_result_text), "Alert %u returned %d", e->ctl.id, r);
    ui_form_draw_widget(&s_alerts_form, ID_RESULT);
}

static void gallery_handle(const evt_t *e)
{
    if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_RIGHT || e->key.code == KEY_LEFT)) {
        int d = e->key.code == KEY_RIGHT ? 1 : PAGE_COUNT - 1;
        s_page = (s_page + d) % PAGE_COUNT;
        draw_page();
        return;
    }
    ui_form_t *f = s_pages[s_page];
    if (e->type == EVT_REDRAW) {
        draw_page();
        return;
    }
    if (ui_form_handle(f, e)) {
        return;
    }
    if (f == &s_controls_form) {
        handle_controls(e);
    } else if (f == &s_lists_form) {
        handle_lists(e);
    } else if (f == &s_alerts_form) {
        handle_alerts(e);
    }
}

const os_app_t gallery_app = {
    .name = "gallery",
    .title = "Gallery",
    .start = gallery_start,
    .handle = gallery_handle,
    .flags = OS_APP_HIDDEN,
    .draw_icon = icon_gallery,
};
