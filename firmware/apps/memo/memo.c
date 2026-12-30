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
#include "ui/toast.h"
#include "ui/form.h"
#include "os/readtext.h"
#include "ui/fieldmarks.h"
#include "ui/textcmp.h"
#include "pda.h"

#define TAG         "memo"
#define AUTOSAVE_MS 3000

enum { CMD_NEW = 1, CMD_DELETE, CMD_BEAM, CMD_VOICE, CMD_PLAY, CMD_ABOUT, CMD_TPL_NEW, CMD_TPL_SAVE, CMD_SEND,
       CMD_BOX, CMD_LINK, CMD_LINKED, CMD_SPEAK };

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

enum { ID_FIELD = 1, ID_FIELD_SCROLL, ID_DONE, ID_DEL, ID_RO, ID_PRIV, ID_BOX };

/* The Check Box button's picture: a ticked box. */
static const uint8_t k_box_bits[] = {0xFF, 0xF0, 0x80, 0x10, 0x80, 0x50, 0x80, 0xD0, 0x81, 0x90, 0xA3,
                                     0x10, 0xB6, 0x10, 0x9C, 0x10, 0x88, 0x10, 0x80, 0x10, 0x80, 0x10,
                                     0xFF, 0xF0};
static const ui_bitmap_t k_box_icon = {k_box_bits, 12, 12, 2};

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
     "Too long. Read-only.",
     &ui_font_small,
     0,
     NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_PRIV, UI_CHECK, 0, {164, 220, 72, 18}, "Private", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_BOX, UI_BUTTON, 0, {114, 220, 22, 18}, NULL, NULL, 0, (void *)&k_box_icon, UI_A_BOTTOM,
     UI_S_BUTTON_ICON},
};

/* Not const: Read Aloud says Stop Reading while it reads. */
static ui_menu_item_t s_edit_items[] = {
    {CMD_NEW, "New Memo", 'N'},
    {CMD_DELETE, "Delete Memo...", 'D'},
    {CMD_BEAM, "Beam Memo", 'B'},
    {CMD_SEND, "Send To...", 0},
    {0, NULL, 0},
    {CMD_VOICE, "Record Voice Note", 'R'}, /* V: Edit's Clipboard History */
    {CMD_PLAY, "Play Voice Note", 'L'},
    {CMD_SPEAK, "Read Aloud", 0},
    {0, NULL, 0},
    {CMD_TPL_NEW, "New from Template...", 'T'},
    {CMD_TPL_SAVE, "Save as Template...", 0},
    {0, NULL, 0},
    {CMD_BOX, "Check Box", 'O'},
    {CMD_LINK, "Insert Link...", 0},
    {CMD_LINKED, "Linked From...", 0},
};
static const ui_menu_t s_edit_menus[] = {{"Record", s_edit_items, 15}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_edit_menubar = {s_edit_menus, 2};

static ui_form_t s_edit_form = {
    .title = s_edit_title,
    .widgets = s_edit_w,
    .count = 7,
    .menu = &s_edit_menubar,
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static int s_cur = -1; /* memo being edited, -1 = new and not yet saved */
static bool s_dirty;   /* edited since it was loaded */
static bool s_readonly;
/* Memos left by following a [[link]] (file names, newest last): Back goes to them. */
#define BACK_MAX 8
static char s_back[BACK_MAX][MEMO_NAME_MAX];
static int s_back_n;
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

#define SPEAK_ITEM 7 /* Read Aloud in s_edit_items */

/* Read Aloud stopped (by the user, the end, or leaving the memo): the word's mark goes. */
static void speak_stop(void)
{
    s_edit_items[SPEAK_ITEM].label = "Read Aloud";
    if (readtext_on()) {
        readtext_stop();
    }
    if (s_field.sel_start != s_field.sel_end) {
        s_field.sel_start = s_field.sel_end = s_field.cursor;
        if (s_form == &s_edit_form) {
            ui_form_draw_widget(&s_edit_form, ID_FIELD);
        }
    }
}

/* Read Aloud: from the selection if there is one, else from the first line shown. */
static void speak_start(void)
{
    int a, b, from = ui_field_selection(&s_field, &a, &b) ? a : ui_field_top_at(&s_edit_form, ID_FIELD);
    if (!s_text[strspn(s_text, " \t\r\n")]) {
        ui_alert(UI_ALERT_INFO, "Read Aloud", "This memo is empty.", "OK");
        return;
    }
    bool ok = readtext_start(s_text, s_field.len, from);
    ui_form_draw(&s_edit_form); /* the "Loading voice..." box gone */
    ui_form_sync_scrollbars(&s_edit_form);
    if (ok && readtext_on()) {
        s_edit_items[SPEAK_ITEM].label = "Stop Reading";
    }
}

static void speak_event(const evt_t *e)
{
    int at = 0, len = 0, r = readtext_event(e, &at, &len);
    if (r == READTEXT_WORD && s_form == &s_edit_form) {
        ui_field_show_span(&s_edit_form, ID_FIELD, at, at + len);
    } else if (r == READTEXT_END) {
        speak_stop();
    }
}

static void show_list(int select)
{
    speak_stop();
    s_form = &s_list_form;
    s_back_n = 0;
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
    speak_stop();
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
                     rc == MEMO_E_SHUT ? "This private memo is encrypted, and its key isn't on this device."
                                       : "Couldn't read this memo.",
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
    s_edit_w[6].flags = s_readonly ? UI_F_HIDDEN : 0;
    s_edit_w[2].text = s_back_n ? "Back" : "Done";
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
        ui_alert(UI_ALERT_ERROR, "Memo Pad", "Couldn't save the memo. The SD card may be full.",
                 "OK");
        return s_cur;
    }
    s_dirty = false;
    s_cur = rc;
    return rc;
}

static uint16_t s_undo_toast;           /* "Memo deleted  Undo" showing (ui/toast.h) */
static char s_undo_name[MEMO_NAME_MAX]; /* the memo it puts back */

static void delete_current(void)
{
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Memo", "Delete the current memo?", "OK|Cancel") != 0) {
        return;
    }
    int at = s_cur;
    trash_undo_begin();
    bool kept = s_cur >= 0 && trash_memo(s_cur);
    if (s_cur >= 0 && !kept && !trash_gone_for_good()) {
        return;
    }
    if (s_cur >= 0) {
        snprintf(s_undo_name, sizeof(s_undo_name), "%s", memo_db_name(s_cur));
    }
    if (s_cur >= 0 && memo_db_delete(s_cur) < 0) {
        ui_alert(UI_ALERT_ERROR, "Memo Pad", "Couldn't delete the memo.", "OK");
        return;
    }
    s_dirty = false;
    s_cur = -1;
    show_list(at < memo_db_count() ? at : memo_db_count() - 1);
    s_undo_toast = kept ? ui_toast("Memo deleted", "Undo", 0) : 0;
}

/* Undo on "Memo deleted": its file comes back from the trash. */
static void undo_delete(void)
{
    if (!trash_undo()) {
        ui_toast("Couldn't restore it.", NULL, 0);
        return;
    }
    memo_db_load();
    int at = 0;
    for (int i = 0; i < memo_db_count(); i++) {
        at = !strcmp(memo_db_name(i), s_undo_name) ? i : at;
    }
    if (s_form == &s_list_form) {
        show_list(at);
    }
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
                        "No templates yet. Open a memo and choose Save as Template... from the Record menu.",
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
        ui_alert(UI_ALERT_INFO, "Save as Template", "Write something first.", "OK");
        return;
    }
    memo_title_of(s_text, title, sizeof(title));
    tpl_save(TPL_MEMOS, ".md", title, (s_edit_w[5].flags & UI_F_ON) != 0, s_text);
}

/* ---- App ------------------------------------------------------------------------------- */

/* ---- Find ---- */

/* ---- Check boxes and [[links]] (ui/fieldmarks.h) ---------------------------------------- */

/* Check Box: the line with the cursor (or every line chosen) gets a box, or loses it. */
static void toggle_boxes(void)
{
    if (s_form != &s_edit_form || s_readonly) {
        return;
    }
    int a = s_field.cursor, b = a, ba, bb;
    if (s_field.sel_end > s_field.sel_start) {
        a = s_field.sel_start;
        b = s_field.sel_end;
    }
    int len = (int)strlen(s_text), ls = ui_mark_line_start(s_text, a);
    int le = b;
    while (le < len && s_text[le] != '\n') {
        le++;
    }
    bool off = ui_mark_box(s_text, len, ls, &ba, &bb) != UI_BOX_NONE; /* as the first line goes */
    size_t mark = os_app_heap_mark();
    int cap = (le - ls) * 2 + 64;
    char *out = os_app_alloc_raw((size_t)cap);
    if (!out) {
        return;
    }
    int n = 0, cur = s_field.cursor, moved = 0;
    for (int p = ls; p <= le && n < cap - 8;) {
        int e = p;
        while (e < le && s_text[e] != '\n') {
            e++;
        }
        int box = ui_mark_box(s_text, len, p, &ba, &bb);
        if (off && box) { /* "- [ ] " goes, the indent stays */
            int skip = bb - ba + (bb < e && s_text[bb] == ' ');
            memcpy(out + n, s_text + p, (size_t)(ba - p));
            n += ba - p;
            if (p <= cur) {
                moved -= skip;
            }
            p = ba + skip;
        } else if (!off && !box && (e > p || ls == le)) {
            int ind = 0;
            while (p + ind < e && s_text[p + ind] == ' ') {
                ind++;
            }
            memcpy(out + n, s_text + p, (size_t)ind);
            memcpy(out + n + ind, "- [ ] ", 6);
            n += ind + 6;
            if (p <= cur) {
                moved += 6;
            }
            p += ind;
        }
        if (e - p > cap - 8 - n) {
            break;
        }
        memcpy(out + n, s_text + p, (size_t)(e - p));
        n += e - p;
        if (e < le) {
            out[n++] = '\n';
        }
        p = e + 1;
    }
    out[n] = '\0';
    s_field.sel_start = (uint16_t)ls;
    s_field.sel_end = (uint16_t)le;
    s_field.cursor = (uint16_t)le;
    if (ui_field_put(&s_edit_form, ID_FIELD, out)) {
        int c = cur + moved;
        s_field.cursor = (uint16_t)(c < ls ? ls : c);
        s_field.sel_start = s_field.sel_end = 0;
        ui_widget_draw(&s_edit_form, &s_edit_w[0], false);
    }
    os_app_heap_release(mark);
}

/* The memo whose title is name (case and accents aside), or -1. */
static int memo_titled(const char *name)
{
    for (int i = 0; i < memo_db_count(); i++) {
        int k;
        const char *t = memo_db_title(i);
        if (*t && !memo_db_shut(i) && ui_str_starts(t, name, &k) && !t[k]) {
            return i;
        }
    }
    return -1;
}

static int memo_named(const char *file)
{
    for (int i = 0; i < memo_db_count(); i++) {
        if (!strcmp(memo_db_name(i), file)) {
            return i;
        }
    }
    return -1;
}

/* A link's name: before a '|' (shown text) or '#' (a heading), spaces trimmed. */
static void link_name(const char *t, int a, int b, char *out, int cap)
{
    for (int k = a; k < b; k++) {
        if (t[k] == '|' || t[k] == '#') {
            b = k;
        }
    }
    while (a < b && t[a] == ' ') {
        a++;
    }
    while (b > a && t[b - 1] == ' ') {
        b--;
    }
    int n = b - a < cap - 1 ? b - a : cap - 1;
    memcpy(out, t + a, (size_t)n);
    out[n] = '\0';
}

/* A tap on a [[link]]: the memo it names, made after asking if there is none. */
static void follow_link(int at)
{
    int a, b;
    char name[MEMO_TITLE_MAX];
    if (!ui_mark_link_at(s_text, (int)strlen(s_text), at, &a, &b)) {
        return;
    }
    link_name(s_text, a, b, name, sizeof(name));
    if (!name[0]) {
        return;
    }
    int i = memo_titled(name);
    if (i >= 0 && i == s_cur) {
        return;
    }
    if (i < 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), tr("No memo named \u201c%s\u201d. Create it?"), name);
        if (ui_alert(UI_ALERT_CONFIRM, "Memo Pad", msg, "Create|Cancel") != 0) {
            return;
        }
    } else if (priv_masked(memo_db_private(i)) && !priv_unlock()) {
        ui_form_draw(&s_edit_form);
        return;
    }
    int from = save_current();
    if (from >= 0) {
        if (s_back_n == BACK_MAX) {
            memmove(s_back[0], s_back[1], sizeof(s_back[0]) * (BACK_MAX - 1));
            s_back_n--;
        }
        snprintf(s_back[s_back_n++], MEMO_NAME_MAX, "%s", memo_db_name(from));
    }
    if (i < 0) { /* a new memo with the name as its title, saved at once */
        char *t = s_text;
        snprintf(t, MEMO_TEXT_MAX, "%s\n", name);
        int made = memo_db_save(-1, t);
        if (made < 0) {
            s_back_n -= from >= 0;
            ui_alert(UI_ALERT_ERROR, "Memo Pad", "Couldn't save the memo. The SD card may be full.",
                     "OK");
            show_edit(from);
            return;
        }
        show_edit(made);
        return;
    }
    show_edit(memo_titled(name)); /* saving may have moved it */
}

/* Back: the memo the link was followed from. */
static void go_back(void)
{
    int at = save_current();
    while (s_back_n > 0) {
        int i = memo_named(s_back[--s_back_n]);
        if (i >= 0) {
            show_edit(i);
            return;
        }
    }
    show_list(at);
}

/* For Insert Link... and Linked From...: rows to memos. */
static int16_t *s_pick;
static int s_pick_n;

static int link_fill(void *ctx, const char *text, const char **items, int max, bool *more)
{
    (void)ctx;
    int n = 0;
    *more = false;
    for (int i = 0; i < memo_db_count(); i++) {
        const char *t = memo_db_title(i);
        if (i == s_cur || !*t || memo_db_shut(i) || !priv_findable(memo_db_private(i)) ||
            !ui_find_words(t, text)) {
            continue;
        }
        if (n == max) {
            *more = true;
            break;
        }
        s_pick[n] = (int16_t)i;
        items[n++] = t;
    }
    s_pick_n = n;
    return n;
}

/* Insert Link...: [[a memo's title]] at the cursor. */
static void insert_link(void)
{
    if (s_form != &s_edit_form || s_readonly) {
        return;
    }
    enum { ROWS = 200 };
    size_t mark = os_app_heap_mark();
    const char **items = os_app_alloc(ROWS * sizeof(*items));
    s_pick = os_app_alloc(ROWS * sizeof(*s_pick));
    char typed[MEMO_TITLE_MAX] = "";
    if (!items || !s_pick) {
        os_app_heap_release(mark);
        return;
    }
    int row = ui_choose_find("Insert Link", "Memo title", items, ROWS, link_fill, NULL, NULL,
                             typed, sizeof(typed));
    char link[MEMO_TITLE_MAX + 8] = "";
    if (row >= 0 && row < s_pick_n) {
        int c = s_field.sel_end > s_field.sel_start ? s_field.sel_start : s_field.cursor;
        bool gap = c > 0 && s_text[c - 1] != ' ' && s_text[c - 1] != '\n'; /* not stuck on a word */
        snprintf(link, sizeof(link), "%s[[%s]]", gap ? " " : "", memo_db_title(s_pick[row]));
    }
    os_app_heap_release(mark);
    ui_form_draw(&s_edit_form);
    ui_form_sync_scrollbars(&s_edit_form);
    if (link[0]) {
        ui_field_put(&s_edit_form, ID_FIELD, link);
    }
}

/* Whether text links to the memo titled title. */
static bool links_to(const char *text, const char *title)
{
    int a, b, from = 0, len = (int)strlen(text);
    char name[MEMO_TITLE_MAX];
    while (ui_mark_link_next(text, from, len, &a, &b)) {
        link_name(text, a + 2, b - 2, name, sizeof(name));
        int k;
        if (name[0] && ui_str_starts(title, name, &k) && !title[k]) {
            return true;
        }
        from = b;
    }
    return false;
}

/* Linked From...: the memos that link to this one; one chosen opens. */
static void linked_from(void)
{
    if (s_form != &s_edit_form) {
        return;
    }
    save_current();
    char title[MEMO_TITLE_MAX];
    memo_title_of(s_text, title, sizeof(title));
    enum { ROWS = 64 };
    size_t mark = os_app_heap_mark();
    const char **items = os_app_alloc(ROWS * sizeof(*items));
    s_pick = os_app_alloc(ROWS * sizeof(*s_pick));
    char *buf = os_app_alloc_raw(MEMO_TEXT_MAX);
    if (!items || !s_pick || !buf || !title[0]) {
        os_app_heap_release(mark);
        if (!title[0]) {
            ui_alert(UI_ALERT_INFO, "Linked From", "This memo has no title to link to.", "OK");
        }
        return;
    }
    int n = 0;
    for (int i = 0; i < memo_db_count() && n < ROWS; i++) {
        if (i != s_cur && !memo_db_shut(i) && priv_findable(memo_db_private(i)) &&
            memo_db_read(i, buf, MEMO_TEXT_MAX) >= 0 && links_to(buf, title)) {
            s_pick[n] = (int16_t)i;
            items[n++] = memo_db_title(i);
        }
    }
    int row = -1;
    if (n == 0) {
        ui_alert(UI_ALERT_INFO, "Linked From", "No memos link here yet.", "OK");
    } else {
        row = ui_choose("Linked From", items, n, -1);
    }
    int go = row >= 0 ? s_pick[row] : -1;
    os_app_heap_release(mark);
    if (go < 0) {
        ui_form_draw(&s_edit_form);
        ui_form_sync_scrollbars(&s_edit_form);
        return;
    }
    if (s_cur >= 0 && s_back_n < BACK_MAX) {
        snprintf(s_back[s_back_n++], MEMO_NAME_MAX, "%s", memo_db_name(s_cur));
    }
    show_edit(go);
}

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
        ui_alert(UI_ALERT_INFO, "Record Voice Note", "This memo is too large to edit.", "OK");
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
                 "This memo has no voice note. Use Record Voice Note to add one.", "OK");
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
    s_field.marks = true;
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
        ui_alert(UI_ALERT_INFO, "Beam Memo", "This memo is too large to send.", "OK");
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
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "Not enough memory to save the memo.", "OK");
        return false;
    }
    memcpy(text, body, (size_t)len);
    text[len] = '\0';
    memo_db_load();
    int i = memo_db_save(-1, text);
    if (i < 0) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "Couldn't save the memo. The SD card may be full.",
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
    if (readtext_on()) {
        readtext_stop();
    }
    if (!s_text) {
        return;
    }
    save_current();
}

static void about(void)
{
    ui_alert(UI_ALERT_INFO, "Memo Pad",
             "Each memo is a Markdown file in data/memos. Memos save automatically.", "OK");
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
                 rc == MEMO_E_SHUT ? "This private memo is encrypted, and its key isn't on this device."
                                   : "Couldn't read this memo.",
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
    if (e->type == EVT_TOAST) {
        if (e->ctl.id == s_undo_toast) {
            s_undo_toast = 0;
            if (e->ctl.value) {
                undo_delete();
            }
        }
        return;
    }
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        ui_form_sync_scrollbars(s_form);
        return;
    }
    if (e->type == EVT_SPEECH) {
        speak_event(e);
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
        case CMD_SPEAK:
            if (readtext_on()) {
                speak_stop();
            } else {
                speak_start();
            }
            break;
        case CMD_ABOUT:
            about();
            break;
        case CMD_BOX:
            toggle_boxes();
            break;
        case CMD_LINK:
            insert_link();
            break;
        case CMD_LINKED:
            linked_from();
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
            if (readtext_on()) {
                speak_stop(); /* the words being read moved */
            }
            s_dirty = true;
            os_set_timeout(AUTOSAVE_MS);
        } else if (e->type == EVT_NIL && s_dirty) {
            int before = s_cur;
            save_current();
            if (s_cur != before) {
                set_edit_title(); /* "New Memo" becomes "Memo n of m" */
                ui_draw_title(s_edit_title);
            }
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE && s_back_n) {
            go_back();
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
            int at = save_current();
            show_list(at);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_BOX) {
            toggle_boxes();
        } else if (e->type == EVT_FLD_LINK && e->ctl.id == ID_FIELD) {
            follow_link(e->ctl.value);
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
    .flags = OS_APP_NEEDS_CARD | OS_APP_RECEIVES | OS_APP_LETTERS,
    .categories = PDA_CAT_ORGANIZER,
    .open_file = memo_open_file,
};
