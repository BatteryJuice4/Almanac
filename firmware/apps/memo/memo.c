/*
 * memo — Memo Pad. A list of memos (first line of each), and an editor.
 *
 * List: tap a memo to edit it, New for a blank one, up/down buttons page the list.
 * Editor: the memo saves itself on Done, on switching apps, on New, and 3 s after the
 * last change (so a dead battery loses seconds of typing at most); there is no Save
 * button. Clearing a memo's text deletes it. A memo too big for the editor (copied in
 * from a PC) opens read-only so it is never cut short. Record > Beam Memo sends the memo
 * to another Almanac; a memo beamed here is saved as a new memo and opened.
 */
#include "apps/memo/memo.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/memo/memo_db.h"
#include "hal.h"
#include "os/open.h"
#include "os/fs.h"
#include "os/beam.h"
#include "os/qr_act.h"
#include "apps/voice/voice_app.h"
#include "apps/voice/voice_link.h"
#include "apps/trash/trash.h"
#include "os/find.h"
#include "os/priv.h"
#include "os/screenpic.h"
#include "os/shortcuts.h"
#include "os/templates.h"
#include "os/tr.h"
#include "ui/form.h"
#include "pda.h"

#define TAG         "memo"
#define AUTOSAVE_MS 3000

enum { CMD_NEW = 1, CMD_DELETE, CMD_BEAM, CMD_VOICE, CMD_PLAY, CMD_ABOUT, CMD_TPL_NEW, CMD_TPL_SAVE, CMD_SEND };

/* ---- List view ------------------------------------------------------------------------- */

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_NEW };

#define ROW_H     16
#define LIST_Y    20
#define LIST_ROWS 12

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);

static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;

static ui_widget_t s_list_w[] = {
    {ID_TABLE, UI_TABLE, UI_F_HOLD, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
};

static const ui_menu_item_t s_list_items[] = {{CMD_NEW, "New Memo", 'N'},
                                              {CMD_TPL_NEW, "New from Template...", 'T'}};
static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About Memo Pad", 0}};
static const ui_menu_t s_list_menus[] = {{"Record", s_list_items, 2}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 2};

static void list_draw(ui_form_t *f);

static ui_form_t s_list_form = {
    .title = "Memo Pad",
    .widgets = s_list_w,
    .count = 3,
    .menu = &s_list_menubar,
    .draw = list_draw,
};

/* ---- Edit view ------------------------------------------------------------------------- */

enum { ID_FIELD = 1, ID_FIELD_SCROLL, ID_DONE, ID_DEL, ID_RO, ID_PRIV };

static char *s_text; /* MEMO_TEXT_MAX bytes on the app heap */
static ui_field_t s_field = {NULL, MEMO_TEXT_MAX, 0, 0, 0, true, true, ID_FIELD_SCROLL};
static ui_scroll_t s_field_scroll;
static char s_edit_title[32];

static ui_widget_t s_edit_w[] = {
    {ID_FIELD, UI_FIELD, 0, {2, 20, 226, 192}, NULL, NULL, 0, &s_field, UI_A_WIDE | UI_A_TALL},
    {ID_FIELD_SCROLL, UI_SCROLL, 0, {230, 20, 10, 192}, NULL, NULL, 0, &s_field_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 44, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DEL, UI_BUTTON, 0, {54, 220, 54, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_RO,
     UI_LABEL,
     UI_F_RIGHT | UI_F_HIDDEN,
     {112, 224, 124, 11},
     "Too long: read-only",
     &ui_font_small,
     0,
     NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_PRIV, UI_CHECK, 0, {164, 220, 72, 18}, "Private", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_edit_items[] = {
    {CMD_NEW, "New Memo", 'N'},
    {CMD_DELETE, "Delete Memo...", 'D'},
    {CMD_BEAM, "Beam Memo", 'B'},
    {CMD_SEND, "Send To...", 0},
    {0, NULL, 0},
    {CMD_VOICE, "Record Voice Note", 'V'},
    {CMD_PLAY, "Play Voice Note", 'L'},
    {0, NULL, 0},
    {CMD_TPL_NEW, "New from Template...", 'T'},
    {CMD_TPL_SAVE, "Save as Template...", 0},
};
static const ui_menu_t s_edit_menus[] = {{"Record", s_edit_items, 10}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_edit_menubar = {s_edit_menus, 2};

static ui_form_t s_edit_form = {
    .title = s_edit_title,
    .widgets = s_edit_w,
    .count = 6,
    .menu = &s_edit_menubar,
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static int s_cur = -1; /* memo being edited, -1 = new and not yet saved */
static bool s_dirty;   /* edited since it was loaded */
static bool s_readonly;
static char s_open_name[MEMO_NAME_MAX]; /* a memo just received: open it at start */
static int s_find_open = -1;            /* a memo picked in Find: open it at start */
static int16_t *s_map; /* MEMO_MAX rows on the app heap: list row -> memo (Hide leaves private ones out) */
static int s_map_n;

static bool is_private(int i)
{
    return memo_db_private(i);
}

/* ---- List ------------------------------------------------------------------------------ */

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = ui_font_body();
    char num[16];
    snprintf(num, sizeof(num), "%d.", row + 1);
    int ty = ui_text_center_y(f, r.y, r.h);
    /* 26 with the standard font, as wide again as the large digits need */
    int col_w = 26 + ui_text_width(f, "99.") - ui_text_width(&ui_font_std, "99.");
    int gap = ui_text_large() ? 3 : 0; /* the large font's "1." needs a little more air */
    int nx = r.x + col_w - ui_text_width(f, num); /* numbers right-aligned */
    ui_text_draw(f, nx, ty, num, fg);
    if (row >= s_map_n) {
        return;
    }
    int i = s_map[row];
    if (priv_masked(memo_db_private(i))) {
        priv_draw_mask(ui_rect(r.x + col_w + 4, r.y, r.w - col_w - 6, r.h));
        return;
    }
    const char *t = memo_db_title(i);
    ui_text_draw_trunc(f, r.x + col_w + 4 + gap, ty, t[0] ? t : "(untitled)",
                       r.w - col_w - 6 - gap, fg);
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (s_map_n == 0) {
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER), "No memos yet.",
                              ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 120, 240, 11), UI_A_WIDE | UI_A_VCENTER), "Tap New to write one.",
                              ui_role(UI_ROLE_TEXT));
    }
}


/* Rows that show (fewer with Large text, more on a taller screen). */
static int list_rows(void)
{
    int n = ui_table_visible_rows(ui_form_get(&s_list_form, ID_TABLE));
    return n > 0 ? n : 1;
}

static void show_list(int select)
{
    s_form = &s_list_form;
    s_table.row_h = (uint8_t)ui_font_body()->line_height; /* taller with Large text */
    s_map_n = priv_list_map(s_map, memo_db_count(), is_private);
    select = priv_map_row(s_map, s_map_n, select);
    s_table.rows = (int16_t)s_map_n;
    s_table.sel = -1;
    int max_top = s_table.rows - list_rows();
    if (select >= 0 && (select < s_table.top || select >= s_table.top + list_rows())) {
        s_table.top = (int16_t)(select - list_rows() / 2);
    }
    if (s_table.top > max_top) {
        s_table.top = (int16_t)max_top;
    }
    if (s_table.top < 0) {
        s_table.top = 0;
    }
    s_list_form.focus = 0;
    ui_form_draw(&s_list_form);
    ui_form_sync_scrollbars(&s_list_form);
}

static void list_page(int dir)
{
    int max_top = s_table.rows - list_rows();
    int top = s_table.top + dir * (list_rows() - 1);
    top = top > max_top ? max_top : top;
    top = top < 0 ? 0 : top;
    if (top != s_table.top) {
        s_table.top = (int16_t)top;
        ui_form_draw_widget(&s_list_form, ID_TABLE);
        ui_form_sync_scrollbars(&s_list_form);
    }
}

/* ---- Edit ------------------------------------------------------------------------------ */

static void set_edit_title(void)
{
    int n = memo_db_count();
    if (s_cur < 0) {
        snprintf(s_edit_title, sizeof(s_edit_title), "%s", tr("New Memo"));
    } else {
        snprintf(s_edit_title, sizeof(s_edit_title), tr("Memo %d of %d"), s_cur + 1, n);
    }
}

static void show_edit(int index)
{
    s_cur = index;
    s_dirty = false;
    s_readonly = false;
    s_text[0] = '\0';
    if (index >= 0) {
        int rc = memo_db_read(index, s_text, MEMO_TEXT_MAX);
        if (rc == HAL_FS_ENOSPC) {
            s_readonly = true;
            LOG_W(TAG, "memo %s is larger than %d bytes; read-only", memo_db_name(index),
                  MEMO_TEXT_MAX - 1);
        } else if (rc < 0) {
            ui_alert(UI_ALERT_ERROR, "Memo Pad",
                     rc == MEMO_E_SHUT ? "This private memo is encrypted, and the key to open it is not here."
                                       : "This memo could not be read.",
                     "OK");
            show_list(index);
            return;
        }
    }
    if (memo_db_private(index)) {
        screenpic_secret();
    }
    s_form = &s_edit_form;
    s_field.editable = !s_readonly;
    s_field.len = (uint16_t)strlen(s_text);
    s_field.cursor = s_readonly ? 0 : s_field.len;
    s_field.top = 0;
    s_edit_w[4].flags = s_readonly ? UI_F_RIGHT : (UI_F_RIGHT | UI_F_HIDDEN);
    s_edit_w[5].flags = s_readonly ? UI_F_HIDDEN : (memo_db_private(index) ? UI_F_ON : 0);
    set_edit_title();
    s_edit_form.focus = s_readonly ? 0 : ID_FIELD;
    ui_form_draw(&s_edit_form);
    ui_form_sync_scrollbars(&s_edit_form);
    if (!s_readonly && s_field.len) {
        /* Start at the end, like resuming a note; ui_field_set_text scrolls there. */
        ui_field_set_text(&s_edit_form, ID_FIELD, s_text);
    }
}

/* Saves the memo being edited. Returns its index afterwards (-1 if it is gone). */
static int save_current(void)
{
    if (s_form != &s_edit_form || s_readonly || !s_dirty) {
        return s_cur;
    }
    if (s_cur >= 0 && !s_text[strspn(s_text, " \t\r\n")]) {
        trash_memo(s_cur); /* emptied: saving deletes it */
    }
    int rc = memo_db_save_ex(s_cur, s_text, (s_edit_w[5].flags & UI_F_ON) != 0);
    if (rc < -1) {
        ui_alert(UI_ALERT_ERROR, "Memo Pad", "The memo could not be saved. Storage may be full.",
                 "OK");
        return s_cur;
    }
    s_dirty = false;
    s_cur = rc;
    return rc;
}

static void delete_current(void)
{
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Memo", "Delete the current memo?", "OK|Cancel") != 0) {
        return;
    }
    int at = s_cur;
    if (s_cur >= 0 && !trash_memo(s_cur) && !trash_gone_for_good()) {
        return;
    }
    if (s_cur >= 0 && memo_db_delete(s_cur) < 0) {
        ui_alert(UI_ALERT_ERROR, "Memo Pad", "The memo could not be deleted.", "OK");
        return;
    }
    s_dirty = false;
    s_cur = -1;
    show_list(at < memo_db_count() ? at : memo_db_count() - 1);
}

static void new_memo(void)
{
    save_current();
    show_edit(-1);
}

/* New from Template...: its text as a new memo, not saved until it is changed or closed. */
static void new_from_template(void)
{
    save_current();
    if (s_form == &s_edit_form) {
        show_list(s_cur);
    }
    size_t mark = os_app_heap_mark();
    char *t = os_app_alloc_raw(TPL_BYTES);
    if (t && tpl_choose(TPL_MEMOS, ".md",
                        "There is no template yet. Open a memo and choose Save as Template... in "
                        "its Record menu.",
                        t)) {
        show_edit(-1);
        shortcuts_fill(t, INT32_MIN, s_text, MEMO_TEXT_MAX);
        ui_field_set_text(&s_edit_form, ID_FIELD, s_text);
        s_dirty = true;
    }
    os_app_heap_release(mark);
}

static void save_template(void)
{
    char title[MEMO_TITLE_MAX];
    if (!s_text[strspn(s_text, " \t\r\n")]) {
        ui_alert(UI_ALERT_INFO, "Save as Template", "Write the memo first.", "OK");
        return;
    }
    memo_title_of(s_text, title, sizeof(title));
    tpl_save(TPL_MEMOS, ".md", title, (s_edit_w[5].flags & UI_F_ON) != 0, s_text);
}

/* ---- App ------------------------------------------------------------------------------- */

/* ---- Find ---- */

static void memo_search(const char *text, find_hit_fn hit, void *ctx)
{
    char *buf = os_app_alloc(MEMO_TEXT_MAX);
    if (!buf || !memo_db_init() || memo_db_load() < 0) {
        return;
    }
    for (int i = 0; i < memo_db_count(); i++) {
        if (priv_findable(memo_db_private(i)) && memo_db_read(i, buf, MEMO_TEXT_MAX) >= 0 &&
            find_match(buf, text) && !hit(ctx, memo_db_title(i), i)) {
            return;
        }
    }
}

void memo_open(const char *name)
{
    snprintf(s_open_name, sizeof(s_open_name), "%s", name);
}

static bool memo_open_file(const char *path)
{
    char name[HAL_FS_NAME_MAX];
    size_t n;
    if (!fs_in_dir(path, MEMO_DIR, name, sizeof(name)) || (n = strlen(name)) < 4 ||
        strcmp(name + n - 3, ".md") != 0 || n >= sizeof(s_open_name)) {
        return false;
    }
    memo_open(name);
    return true;
}

/* Voice notes (docs/audio.md "Memos"): Voice Memo records one and links it at the end of
 * this memo, then comes back; or plays the memo's first linked recording. */
static void record_voice(void)
{
    if (s_readonly) {
        ui_alert(UI_ALERT_INFO, "Record Voice Note", "This memo is too big to change.", "OK");
        return;
    }
    if (!s_text[0] && s_cur < 0) {
        snprintf(s_text, MEMO_TEXT_MAX, "Voice note\n");
        s_dirty = true;
    }
    save_current();
    if (s_cur < 0) {
        return;
    }
    voice_record_for_memo(memo_db_name(s_cur));
    os_switch_app(&voice_app);
}

static void play_voice(void)
{
    char file[HAL_FS_NAME_MAX];
    if (!voice_link_find(s_text, file, sizeof(file))) {
        ui_alert(UI_ALERT_INFO, "Play Voice Note",
                 "This memo has no voice note. Record Voice Note adds one.", "OK");
        return;
    }
    save_current();
    voice_play_file(file);
    os_switch_app(&voice_app);
}

static void memo_find_open(int ref)
{
    s_find_open = ref;
}

void memo_find_setup(void)
{
    static const find_source_t src = {"Memos", &memo_app, memo_search, memo_find_open};
    find_register(&src);
}

static void memo_start(void)
{
    s_text = os_app_alloc(MEMO_TEXT_MAX);
    s_map = os_app_alloc(MEMO_MAX * sizeof(s_map[0]));
    s_field.buf = s_text;
    if (!s_text || !s_map || !memo_db_init()) {
        ui_alert(UI_ALERT_ERROR, "Memo Pad", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    memo_db_load();
    s_table.top = 0;
    int pick = s_find_open;
    s_find_open = -1;
    if (pick >= 0 && pick < memo_db_count()) {
        show_edit(pick);
        return;
    }
    if (s_open_name[0]) {
        for (int i = 0; i < memo_db_count(); i++) {
            if (!strcmp(memo_db_name(i), s_open_name)) {
                s_open_name[0] = '\0';
                show_edit(i);
                return;
            }
        }
        s_open_name[0] = '\0';
    }
    open_kind_t kind;
    const char *sent = open_take(&memo_app, &kind); /* text sent here (Send To) */
    if (sent && kind == OPEN_TEXT) {
        show_edit(-1);
        snprintf(s_text, MEMO_TEXT_MAX, "%s", sent);
        ui_field_set_text(&s_edit_form, ID_FIELD, s_text);
        s_dirty = true; /* saved when left, as a template's text */
        return;
    }
    show_list(-1);
}

static void beam_current(void)
{
    if (s_readonly) {
        ui_alert(UI_ALERT_INFO, "Beam Memo", "This memo is too big to beam.", "OK");
        return;
    }
    save_current();
    int len = (int)strlen(s_text);
    if (len == 0) {
        ui_alert(UI_ALERT_INFO, "Beam Memo", "This memo is empty.", "OK");
        return;
    }
    char title[MEMO_TITLE_MAX];
    memo_title_of(s_text, title, sizeof(title));
    beam_send(BEAM_MEMO, title, s_text, len);
}

/* A memo beamed here (beam.h): saved as a new memo, opened when Memo Pad starts. */
static bool memo_receive(const char *body, int len)
{
    char *text = os_app_alloc((size_t)len + 1);
    if (!text || !memo_db_init()) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "Not enough memory to keep the memo.", "OK");
        return false;
    }
    memcpy(text, body, (size_t)len);
    text[len] = '\0';
    memo_db_load();
    int i = memo_db_save(-1, text);
    if (i < 0) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The memo could not be saved. The card may be full.",
                 "OK");
        return false;
    }
    snprintf(s_open_name, sizeof(s_open_name), "%s", memo_db_name(i));
    return true;
}

void memo_beam_setup(void)
{
    beam_register(BEAM_MEMO, &memo_app, memo_receive);
    qr_act_register("memo", &memo_app, memo_receive); /* scanned codes (docs/qr.md) */
}

static void memo_stop(void)
{
    if (!s_text) {
        return;
    }
    save_current();
}

static void about(void)
{
    ui_alert(UI_ALERT_INFO, "Memo Pad",
             "Each memo is a Markdown file in data/memos. Memos save themselves.", "OK");
}

/* Holding a memo's row in the list: Beam or Delete it without opening it. */
static void row_menu(int row)
{
    static const char *const items[] = {"Beam Memo", "Delete Memo..."};
    int i = s_map[row];
    if (priv_masked(memo_db_private(i)) && !priv_unlock()) {
        ui_form_draw(&s_list_form);
        return;
    }
    int c = ui_table_row_menu(&s_list_form, ID_TABLE, row, items, 2);
    if (c < 0) {
        return;
    }
    s_cur = i;
    s_dirty = false;
    if (c == 1) {
        delete_current();
        return;
    }
    int rc = memo_db_read(i, s_text, MEMO_TEXT_MAX);
    s_readonly = rc == HAL_FS_ENOSPC;
    if (rc < 0 && !s_readonly) {
        ui_alert(UI_ALERT_ERROR, "Memo Pad",
                 rc == MEMO_E_SHUT ? "This private memo is encrypted, and the key to open it is not here."
                                   : "This memo could not be read.",
                 "OK");
    } else {
        beam_current();
    }
    s_cur = -1;
    s_readonly = false;
}

void memo_quick_saved(void)
{
    if (os_current_app() == &memo_app && s_form == &s_list_form) {
        show_list(0); /* the list has the new memo (memo_db_add) */
    }
}

static void memo_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        ui_form_sync_scrollbars(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_NEW:
            new_memo();
            break;
        case CMD_TPL_NEW:
            new_from_template();
            break;
        case CMD_TPL_SAVE:
            save_template();
            break;
        case CMD_DELETE:
            delete_current();
            break;
        case CMD_BEAM:
            beam_current();
            break;
        case CMD_SEND: /* to Mail, To Do or a card app that takes text (os/open.h) */
            if (s_text[strspn(s_text, " \t\r\n")]) {
                save_current();
                if (open_share(s_text) == PDA_E_INVAL) {
                    ui_alert(UI_ALERT_INFO, "Send To", "This memo is too long to send.", "OK");
                }
            } else {
                ui_alert(UI_ALERT_INFO, "Send To", "This memo is empty.", "OK");
            }
            break;
        case CMD_VOICE:
            record_voice();
            break;
        case CMD_PLAY:
            play_voice();
            break;
        case CMD_ABOUT:
            about();
            break;
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT && e->ctl.value < s_map_n) {
            int i = s_map[e->ctl.value];
            if (priv_masked(memo_db_private(i)) && !priv_unlock()) {
                ui_form_draw(&s_list_form); /* the row stays masked */
                return;
            }
            show_edit(i);
        } else if (e->type == EVT_ROW_HOLD && e->ctl.value < s_map_n) {
            row_menu(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            new_memo();
        } else if (e->type == EVT_CHAR && e->key.code >= ' ') {
            /* Writing on the list starts a new memo with that character. */
            new_memo();
            ui_field_insert(&s_edit_form, ID_FIELD, e->key.code);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            list_page(e->key.code == KEY_UP ? -1 : 1);
        }
    } else {
        if (e->type == EVT_FLD_CHANGED) {
            s_dirty = true;
            os_set_timeout(AUTOSAVE_MS);
        } else if (e->type == EVT_NIL && s_dirty) {
            int before = s_cur;
            save_current();
            if (s_cur != before) {
                set_edit_title(); /* "New Memo" becomes "Memo n of m" */
                ui_draw_title(s_edit_title);
            }
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
            int at = save_current();
            show_list(at);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DEL) {
            delete_current();
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_PRIV) {
            s_dirty = true; /* the mark is saved with the text */
            os_set_timeout(AUTOSAVE_MS);
        }
    }
}

const os_app_t memo_app = {
    .name = "memo",
    .title = "Memo Pad",
    .start = memo_start,
    .handle = memo_handle,
    .stop = memo_stop,
    .draw_icon = icon_memo,
    .flags = OS_APP_NEEDS_CARD | OS_APP_RECEIVES,
    .categories = PDA_CAT_ORGANIZER,
    .open_file = memo_open_file,
};
