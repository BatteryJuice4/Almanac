/*
 * address — Address Book: a name-ordered list with Look Up, a view of one card, and an
 * edit screen (a table of labelled fields, edited in place) with a separate note page.
 *
 * Writing on the list goes into Look Up, which jumps to the first matching name. Every
 * change is saved at once to data/contacts.vcf (addr_db.c). Record > Beam Address sends
 * the card to another Almanac; a card beamed here is added and opened.
 */
#include "apps/address/address.h"
#include "apps/address/people.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "os/alertsnd.h"
#include "apps/address/bday.h"
#include "apps/icons.h"
#include "apps/trash/trash.h"
#include "os/call.h"
#include "os/sms_pdu.h"
#include "os/tr.h"
#include "os/beam.h"
#include "os/qr_act.h"
#include "os/find.h"
#include "os/os.h"
#include "os/priv.h"
#include "os/screenpic.h"
#include "os/tz.h"
#include "os/dt.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "pda.h"

#define TAG "address"

#define ROW_H     16
#define LIST_Y    19
#define LIST_ROWS 12
#define VAL_MAX   128
#define NOTE_MAX  1500
#define VIEW_MAX  64 /* lines on the view screen */

enum { CMD_NEW = 1, CMD_DELETE, CMD_BEAM, CMD_ABOUT };

static ui_form_t *s_form;
static int s_rec = -1; /* card on the view/edit screens, -1 = new */

static char *s_vals[ADDR_EDIT_FIELDS]; /* edit buffers, app heap */

static void save(void)
{
    if (addr_db_save() < 0) {
        ui_alert(UI_ALERT_ERROR, "Address", "Changes could not be saved. Storage may be full.",
                 "OK");
    }
}

static const ui_menu_item_t s_rec_items[] = {{CMD_NEW, "New Address", 'N'},
                                             {CMD_DELETE, "Delete Address...", 'D'},
                                             {CMD_BEAM, "Beam Address", 'B'}};
static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About Address", 0}};
static const ui_menu_t s_list_menus[] = {{"Record", s_rec_items, 1}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 2};
static const ui_menu_t s_rec_menus[] = {{"Record", s_rec_items, 3}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_rec_menubar = {s_rec_menus, 2};

/* ---- List ------------------------------------------------------------------------------ */

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_LOOKUP_L, ID_LOOKUP, ID_NEW, ID_RO };

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);

static const uint8_t s_cols[] = {0, 93}; /* the name takes the rest (136 in 240) */
static ui_table_t s_table = {0, 2, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;
static char s_lookup[24];
static ui_field_t s_lookup_field = {
    .buf = s_lookup, .cap = sizeof(s_lookup), .editable = true, .no_words = true};

static ui_widget_t s_list_w[] = {
    {ID_TABLE, UI_TABLE, UI_F_HOLD, {0, LIST_Y, 229, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_LOOKUP_L, UI_LABEL, 0, {4, 221, 62, 16}, "Look Up:", &ui_font_bold, 0, NULL, UI_A_BOTTOM},
    {ID_LOOKUP, UI_FIELD, 0, {68, 221, 100, 16}, NULL, NULL, 0, &s_lookup_field, UI_A_BOTTOM},
    {ID_NEW, UI_BUTTON, 0, {192, 220, 44, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_RO,
     UI_LABEL,
     UI_F_RIGHT | UI_F_HIDDEN,
     {120, 205, 116, 11},
     "Read-only",
     &ui_font_small,
     0,
     NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static ui_form_t s_list_form = {
    .title = "Address",
    .widgets = s_list_w,
    .count = (int)(sizeof(s_list_w) / sizeof(s_list_w[0])),
    .menu = &s_list_menubar,
    .draw = list_draw,
};

/* List rows skip private cards in Hide mode (os/priv.h); rows map to name-order positions. */
static bool pos_listed(int pos)
{
    return priv_listed(addr_db_private(addr_db_sorted(pos)));
}

static int listed_count(void)
{
    int n = 0;
    for (int pos = 0; pos < addr_db_count(); pos++) {
        n += pos_listed(pos);
    }
    return n;
}

static int row_pos(int row)
{
    for (int pos = 0; pos < addr_db_count(); pos++) {
        if (pos_listed(pos) && row-- == 0) {
            return pos;
        }
    }
    return -1;
}

/* Row of a position, or of the next listed one after it; -1 for none. */
static int pos_row(int pos)
{
    if (pos < 0) {
        return -1;
    }
    int row = 0;
    for (int p = 0; p < addr_db_count(); p++) {
        if (pos_listed(p)) {
            if (p >= pos) {
                return row;
            }
            row++;
        }
    }
    return row > 0 ? row - 1 : -1;
}

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    int rec = addr_db_sorted(row_pos(row));
    if (rec < 0) {
        return;
    }
    if (priv_masked(addr_db_private(rec))) {
        if (col == 0) {
            priv_draw_mask(ui_rect(r.x, r.y, r.w, r.h));
        }
        return;
    }
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = ui_font_body(); /* the name; the number keeps the standard font */
    int ty = ui_text_center_y(f, r.y, r.h);
    if (col == 0) {
        char name[96];
        addr_db_name(rec, name, sizeof(name));
        ui_text_draw_trunc(f, r.x + 2, ty, name, r.w - 6, fg);
        return;
    }
    char kind;
    const char *ph = addr_db_list_phone(rec, &kind);
    if (!*ph) {
        return;
    }
    char k[2] = {kind, 0};
    int kw = ui_text_width(&ui_font_small, "W") + 2;
    ui_text_draw(&ui_font_small, r.x + r.w - kw, ui_text_center_y(&ui_font_small, r.y, r.h), k, fg);
    f = &ui_font_std;
    ty = ui_text_center_y(f, r.y, r.h);
    int pw = ui_text_width(f, ph);
    int room = r.w - kw - 4;
    ui_text_draw_trunc(f, r.x + (pw < room ? room - pw : 0), ty, ph, room, fg);
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (listed_count() == 0) {
        bool rw = addr_db_writable();
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              rw ? "No addresses yet." : "No cards could be read.",
                              ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 120, 240, 11), UI_A_WIDE | UI_A_VCENTER),
                              rw ? "Tap New to add one." : "Fix data/contacts.vcf on a computer.",
                              ui_role(UI_ROLE_TEXT));
    }
}


/* Rows that show (fewer with Large text, more on a taller screen). */
static int list_rows(void)
{
    int n = ui_table_visible_rows(ui_form_get(&s_list_form, ID_TABLE));
    return n > 0 ? n : 1;
}

static void list_scroll_to(int pos)
{
    int max_top = s_table.rows - list_rows();
    if (pos >= 0 && (pos < s_table.top || pos >= s_table.top + list_rows())) {
        s_table.top = (int16_t)(pos - list_rows() / 2);
    }
    if (s_table.top > max_top) {
        s_table.top = (int16_t)max_top;
    }
    if (s_table.top < 0) {
        s_table.top = 0;
    }
}

static bool phone(void)
{
    return hal_keypad() == HAL_KEYPAD_PHONE;
}

static void show_list(int rec)
{
    s_form = &s_list_form;
    s_table.row_h = (uint8_t)ui_font_body()->line_height; /* taller with Large text */
    s_table.rows = (int16_t)listed_count();
    int pos = rec >= 0 && priv_listed(addr_db_private(rec)) ? pos_row(addr_db_pos(rec)) : -1;
    s_table.sel = (int16_t)pos;
    list_scroll_to(pos);
    s_list_w[5].flags = addr_db_writable() ? (UI_F_RIGHT | UI_F_HIDDEN) : UI_F_RIGHT;
    s_list_w[4].flags = addr_db_writable() ? 0 : UI_F_DISABLED;
    s_lookup[0] = '\0';
    s_lookup_field.len = s_lookup_field.cursor = 0;
    /* The pen writes into Look Up; a phone's keys begin on the list, and its letters go there. */
    s_list_form.focus = phone() ? 0 : ID_LOOKUP;
    ui_form_keys_at(&s_list_form, phone() && s_table.rows > 0 ? ID_TABLE : ID_LOOKUP);
    ui_form_draw(&s_list_form);
}

static void list_lookup(void)
{
    if (!s_lookup[0] || addr_db_count() == 0) {
        s_table.sel = -1;
    } else {
        int pos = pos_row(addr_db_lookup(s_lookup));
        s_table.sel = (int16_t)pos;
        list_scroll_to(pos);
    }
    ui_form_draw_widget(&s_list_form, ID_TABLE);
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

/* ---- View ------------------------------------------------------------------------------ */

enum { ID_VIEW = 1, ID_VIEW_SCROLL, ID_DONE, ID_EDIT, ID_VNEW };

typedef struct {
    const char *label; /* "Work:" or NULL */
    const char *s;
    int16_t len;
    const ui_font_t *f;
} vline_t;

static vline_t s_lines[VIEW_MAX];
static int s_nlines, s_vtop;
static char s_vname[160], s_vcity[160], s_vbday[72];

static void view_draw(ui_widget_t *w);
static ui_gadget_t s_view = {view_draw, NULL};
static ui_scroll_t s_view_scroll;

static ui_widget_t s_view_w[] = {
    {ID_VIEW, UI_GADGET, 0, {0, LIST_Y, 229, 196}, NULL, NULL, 0, &s_view, UI_A_WIDE | UI_A_TALL},
    {ID_VIEW_SCROLL, UI_SCROLL, UI_F_HIDDEN, {230, LIST_Y, 10, 196}, NULL, NULL, 0, &s_view_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 44, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_EDIT, UI_BUTTON, 0, {54, 220, 40, 18}, "Edit", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_VNEW, UI_BUTTON, 0, {100, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_view_form = {
    .title = "Address View",
    .widgets = s_view_w,
    .count = (int)(sizeof(s_view_w) / sizeof(s_view_w[0])),
    .menu = &s_rec_menubar,
};

#define VIEW_ROWS (196 / 16)

static void add_line(const char *label, const char *s, int len, const ui_font_t *f)
{
    if (s_nlines < VIEW_MAX) {
        s_lines[s_nlines++] = (vline_t){label, s, (int16_t)(len < 0 ? (int)strlen(s) : len), f};
    }
}

static void add_gap(void)
{
    if (s_nlines > 0 && s_lines[s_nlines - 1].len > 0) {
        add_line(NULL, "", 0, &ui_font_std);
    }
}

static void wrap_line(void *ctx, const char *start, int len)
{
    (void)ctx;
    add_line(NULL, start, len, &ui_font_std);
}

static void build_view(int rec)
{
    s_nlines = 0;
    const char *first = addr_db_field(rec, ADDR_FIRST), *last = addr_db_field(rec, ADDR_LAST);
    snprintf(s_vname, sizeof(s_vname), "%s%s%s", first, *first && *last ? " " : "", last);
    if (s_vname[0]) {
        add_line(NULL, s_vname, -1, &ui_font_bold);
    }
    if (*addr_db_field(rec, ADDR_COMPANY)) {
        add_line(NULL, addr_db_field(rec, ADDR_COMPANY), -1,
                 s_vname[0] ? &ui_font_std : &ui_font_bold);
    }
    if (*addr_db_field(rec, ADDR_TITLE)) {
        add_line(NULL, addr_db_field(rec, ADDR_TITLE), -1, &ui_font_std);
    }
    add_gap();
    static const struct {
        int f;
        const char *label;
    } phones[] = {{ADDR_WORK, "Work:"},
                  {ADDR_HOME, "Home:"},
                  {ADDR_MOBILE, "Mobile:"},
                  {ADDR_EMAIL, "E-mail:"},
                  {ADDR_OTHER, "Other:"}};
    for (size_t i = 0; i < sizeof(phones) / sizeof(phones[0]); i++) {
        if (*addr_db_field(rec, phones[i].f)) {
            add_line(phones[i].label, addr_db_field(rec, phones[i].f), -1, &ui_font_std);
        }
    }
    add_gap();
    if (*addr_db_field(rec, ADDR_STREET)) {
        ui_text_wrap(&ui_font_std, addr_db_field(rec, ADDR_STREET), 220, wrap_line, NULL);
    }
    const char *city = addr_db_field(rec, ADDR_CITY), *st = addr_db_field(rec, ADDR_STATE),
               *zip = addr_db_field(rec, ADDR_ZIP);
    snprintf(s_vcity, sizeof(s_vcity), "%s%s%s%s%s", city, *city && *st ? ", " : "", st,
             (*city || *st) && *zip ? " " : "", zip);
    if (s_vcity[0]) {
        add_line(NULL, s_vcity, -1, &ui_font_std);
    }
    if (*addr_db_field(rec, ADDR_COUNTRY)) {
        add_line(NULL, addr_db_field(rec, ADDR_COUNTRY), -1, &ui_font_std);
    }
    add_gap();
    const char *bday = addr_db_field(rec, ADDR_BDAY);
    if (*bday) {
        int y, m, d, ty, tm, td;
        bday_show(bday, s_vbday, sizeof(s_vbday));
        if (bday_parse(bday, &y, &m, &d) && y) { /* and the age */
            dt_civil_from_days(dt_day_of(tz_now()), &ty, &tm, &td);
            int age = ty - y - (tm < m || (tm == m && td < d));
            if (age > 0) {
                size_t n = strlen(s_vbday);
                snprintf(s_vbday + n, sizeof(s_vbday) - n, " (%d)", age);
            }
        }
        add_line("Born:", s_vbday, -1, &ui_font_std);
        add_gap();
    }
    if (*addr_db_field(rec, ADDR_NOTE)) {
        ui_text_wrap(&ui_font_std, addr_db_field(rec, ADDR_NOTE), 220, wrap_line, NULL);
    }
    while (s_nlines > 0 && s_lines[s_nlines - 1].len == 0) {
        s_nlines--;
    }
}

static void view_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_color_t ink = ui_role(UI_ROLE_TEXT);
    int y = w->r.y + 2;
    for (int i = s_vtop; i < s_nlines && y + 16 <= w->r.y + w->r.h; i++, y += 16) {
        const vline_t *l = &s_lines[i];
        int x = w->r.x + 4;
        if (l->label) {
            ui_text_draw(&ui_font_bold, x, y + 3, l->label, ink);
            x += 60;
        }
        ui_text_draw_n(l->f, x, y + 3, l->s, l->len, ink);
    }
}

static void view_sync(void)
{
    int max = s_nlines - VIEW_ROWS;
    bool scroll = max > 0;
    s_view_w[1].flags = scroll ? 0 : UI_F_HIDDEN;
    if (scroll) {
        ui_scroll_set(&s_view_form, ID_VIEW_SCROLL, s_vtop, 0, max, VIEW_ROWS - 1);
    }
}

static void show_view(int rec)
{
    s_rec = rec;
    if (addr_db_private(rec)) {
        screenpic_secret();
    }
    s_form = &s_view_form;
    s_vtop = 0;
    build_view(rec);
    view_sync();
    bool rw = addr_db_writable();
    s_view_w[3].flags = rw ? 0 : UI_F_DISABLED;
    s_view_w[4].flags = rw ? 0 : UI_F_DISABLED;
    ui_form_draw(&s_view_form);
}

static void view_scroll(int top)
{
    int max = s_nlines - VIEW_ROWS;
    top = top > max ? max : top;
    top = top < 0 ? 0 : top;
    if (top != s_vtop) {
        s_vtop = top;
        view_sync();
        ui_form_draw_widget(&s_view_form, ID_VIEW);
        ui_form_draw_widget(&s_view_form, ID_VIEW_SCROLL);
    }
}

/* ---- Edit ------------------------------------------------------------------------------ */

enum { ID_ETABLE = 1, ID_ETABLE_SCROLL, ID_EFIELD, ID_EDONE, ID_ENOTE, ID_EDEL, ID_EPRIV };

/* Last name .. Birthday, then the ringtone and text tone (chosen from a list, not typed); the
 * note has its own page. */
#define EDIT_ROWS (ADDR_NOTE + 2)

static const char *const s_labels[EDIT_ROWS] = {
    "Last name:", "First name:", "Company:", "Title:",    "Work:",    "Home:",
    "Mobile:",    "E-mail:",     "Other:",   "Address:",  "City:",    "State:",
    "Zip Code:",  "Country:",    "Birthday:", "Ringtone:", "Text tone:"};

/* The card's field on an edit row (the note is skipped). */
static int row_field(int row)
{
    return row < ADDR_NOTE ? row : row + 1;
}

static bool tone_row(int row)
{
    return row_field(row) == ADDR_RINGTONE || row_field(row) == ADDR_TEXTTONE;
}

static void edit_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static const uint8_t s_ecols[] = {76, 0};
static ui_table_t s_etable = {EDIT_ROWS,       2, 0, -1, ROW_H, s_ecols, edit_cell, NULL,
                              ID_ETABLE_SCROLL};
static ui_scroll_t s_etable_scroll;
static ui_field_t s_efield = {NULL, VAL_MAX, 0, 0, 0, false, true, 0};
static int s_erow;

static ui_widget_t s_edit_w[] = {
    {ID_ETABLE, UI_TABLE, 0, {0, LIST_Y, 229, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_etable, UI_A_WIDE | UI_A_TALL},
    {ID_ETABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_etable_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_EFIELD, UI_FIELD, 0, {78, LIST_Y, 149, ROW_H}, NULL, NULL, 0, &s_efield, UI_A_WIDE},
    {ID_EDONE, UI_BUTTON, 0, {4, 220, 44, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_ENOTE, UI_BUTTON, 0, {54, 220, 42, 18}, "Note", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_EDEL, UI_BUTTON, 0, {102, 220, 56, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_EPRIV, UI_CHECK, 0, {164, 220, 72, 18}, "Private", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static ui_form_t s_edit_form = {
    .title = "Address Edit",
    .widgets = s_edit_w,
    .count = (int)(sizeof(s_edit_w) / sizeof(s_edit_w[0])),
    .menu = &s_rec_menubar,
};

static void edit_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)sel;
    ui_color_t ink = ui_role(UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    int ty = ui_text_center_y(f, r.y, r.h);
    if (col == 0) {
        ui_text_draw(f, r.x + r.w - 4 - ui_text_width(f, s_labels[row]), ty, s_labels[row], ink);
        return;
    }
    if (tone_row(row)) {
        char t[ALERTSND_TITLE];
        alertsnd_title("", s_vals[row_field(row)],
                       row_field(row) == ADDR_RINGTONE ? ALERTSND_RING : ALERTSND_MESSAGE, t, sizeof(t));
        ui_color_t arrow = ui_role(UI_ROLE_ACCENT); /* a popup's arrow: chosen, not typed */
        if (row == s_erow) {
            ui_fb_fill_rect(r.x, r.y, r.w, r.h, ink);
            ink = arrow = ui_role(UI_ROLE_FORM_BG);
        }
        ui_draw_arrow_down(r.x + 2, r.y + (r.h - 4) / 2, 7, arrow);
        ui_text_draw_trunc(f, r.x + 12, ty, t, r.w - 14, ink);
        return;
    }
    if (row != s_erow) {
        ui_text_draw_trunc(f, r.x + 2, ty, s_vals[row], r.w - 4, ink);
        ui_draw_dotted_hline(r.x + 2, r.y + r.h - 1, r.w - 4, ui_role(UI_ROLE_FIELD_LINE));
    }
}

/* A tone row: its sound chosen from the list. */
static void edit_tone(int row)
{
    int f = row_field(row);
    bool ring = f == ADDR_RINGTONE;
    char spec[ALERTSND_SPEC];
    snprintf(spec, sizeof(spec), "%s", s_vals[f]);
    if (alertsnd_pick(ring ? "Ringtone" : "Text tone", "", ring ? ALERTSND_RING : ALERTSND_MESSAGE,
                      ALERTSND_PICK_DEFAULT, spec, sizeof(spec))) { /* Default: the system's */
        snprintf(s_vals[f], VAL_MAX, "%s", spec);
    }
    ui_form_draw(&s_edit_form);
}

/* Puts the field on row `row`, scrolling the table if needed. */
static void edit_goto(int row, bool draw)
{
    if (row < 0 || row >= EDIT_ROWS) {
        return;
    }
    s_erow = row;
    if (row < s_etable.top) {
        s_etable.top = (int16_t)row;
    } else if (row >= s_etable.top + LIST_ROWS) {
        s_etable.top = (int16_t)(row - LIST_ROWS + 1);
    }
    if (tone_row(row)) { /* no typing here: marked, and OK or a tap opens the list */
        s_edit_w[2].flags |= UI_F_HIDDEN;
        s_edit_form.focus = 0;
        if (draw) {
            ui_form_draw_widget(&s_edit_form, ID_ETABLE);
            ui_form_sync_scrollbars(&s_edit_form);
        }
        return;
    }
    s_edit_w[2].flags &= (uint8_t)~UI_F_HIDDEN;
    s_efield.buf = s_vals[row];
    /* names, numbers and addresses: no word suggestions or corrections */
    s_efield.no_words = !(row == 2 || row == 3 || row == 9 || row == 10 || row == 13);
    s_efield.tel = row == ADDR_WORK || row == ADDR_HOME || row == ADDR_MOBILE || row == ADDR_BDAY;
    s_efield.len = (uint16_t)strlen(s_vals[row]);
    s_efield.cursor = s_efield.len;
    s_efield.top = 0;
    s_edit_w[2].r.y = (int16_t)(LIST_Y + (row - s_etable.top) * ROW_H);
    s_edit_form.focus = ID_EFIELD;
    if (draw) {
        ui_form_draw_widget(&s_edit_form, ID_ETABLE);
        ui_form_draw_widget(&s_edit_form, ID_EFIELD);
        ui_form_sync_scrollbars(&s_edit_form);
    }
}

static void show_edit(int rec, int row)
{
    s_rec = rec;
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        snprintf(s_vals[i], i == ADDR_NOTE ? NOTE_MAX : VAL_MAX, "%s",
                 rec >= 0 ? addr_db_field(rec, i) : "");
    }
    bday_show(rec >= 0 ? addr_db_field(rec, ADDR_BDAY) : "", s_vals[ADDR_BDAY], VAL_MAX);
    s_etable.top = 0;
    s_etable.sel = -1;
    s_edit_w[5].flags = rec >= 0 ? 0 : UI_F_HIDDEN;
    s_edit_w[6].flags = addr_db_private(rec) ? UI_F_ON : 0;
    s_form = &s_edit_form;
    edit_goto(row, false);
    ui_form_draw(&s_edit_form);
}

/* The birthday as typed, for the card. False (and the card's old one) if it is no date. */
static bool edit_bday(char *out, int cap)
{
    const char *old = s_rec >= 0 ? addr_db_field(s_rec, ADDR_BDAY) : "", *typed = s_vals[ADDR_BDAY];
    char shown[72];
    bday_show(old, shown, sizeof(shown));
    snprintf(out, (size_t)cap, "%s", old);
    if (!strcmp(shown, typed)) {
        return true; /* not touched */
    }
    int y, m, d, ty;
    dt_civil_from_days(dt_day_of(tz_now()), &ty, &m, &d);
    if (typed[strspn(typed, " ")] == '\0') {
        out[0] = '\0';
    } else if (bday_typed(typed, ty, &y, &m, &d)) {
        bday_format(y, m, d, out, cap);
    } else {
        return false;
    }
    return true;
}

/* Saves the edit screen. Returns the card's index, or -1 if it is gone or was blank. */
static int edit_commit(void)
{
    bool blank = true;
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        blank &= s_vals[i][strspn(s_vals[i], " \n")] == '\0';
    }
    const char *v[ADDR_EDIT_FIELDS];
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        v[i] = s_vals[i];
    }
    char bday[72];
    edit_bday(bday, sizeof(bday));
    v[ADDR_BDAY] = bday;
    int rec = s_rec;
    if (blank) {
        /* An emptied card is removed; a blank new one is never added. */
        if (rec >= 0) {
            trash_contact(rec);
            addr_db_remove(rec);
            save();
        }
        return -1;
    }
    if (rec >= 0) {
        if (!addr_db_set(rec, v)) {
            ui_alert(UI_ALERT_ERROR, "Address", "Not enough memory to save this change.", "OK");
            return rec;
        }
    } else {
        rec = addr_db_add(v);
        if (rec < 0) {
            ui_alert(UI_ALERT_ERROR, "Address", "The address book is full.", "OK");
            return -1;
        }
    }
    addr_db_set_private(rec, (s_edit_w[6].flags & UI_F_ON) != 0);
    if (addr_db_get(rec)->flags & ADDR_F_DIRTY) {
        save();
    }
    return rec;
}

/* ---- Note ------------------------------------------------------------------------------ */

enum { ID_NOTE = 1, ID_NOTE_SCROLL, ID_NDONE };

static ui_field_t s_nfield = {NULL, NOTE_MAX, 0, 0, 0, true, true, ID_NOTE_SCROLL};
static ui_scroll_t s_nscroll;
static ui_widget_t s_note_w[] = {
    {ID_NOTE, UI_FIELD, 0, {4, 20, 224, 192}, NULL, NULL, 0, &s_nfield, UI_A_WIDE | UI_A_TALL},
    {ID_NOTE_SCROLL, UI_SCROLL, 0, {230, 20, 10, 192}, NULL, NULL, 0, &s_nscroll, UI_A_RIGHT | UI_A_TALL},
    {ID_NDONE, UI_BUTTON, 0, {4, 220, 44, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_note_form = {
    .title = "Note",
    .widgets = s_note_w,
    .count = (int)(sizeof(s_note_w) / sizeof(s_note_w[0])),
};

static void show_note(void)
{
    s_nfield.buf = s_vals[ADDR_NOTE];
    s_nfield.len = (uint16_t)strlen(s_vals[ADDR_NOTE]);
    s_nfield.cursor = s_nfield.len;
    s_nfield.top = 0;
    s_note_form.focus = ID_NOTE;
    s_form = &s_note_form;
    ui_form_draw(&s_note_form);
}

static void back_to_edit(void)
{
    s_form = &s_edit_form;
    edit_goto(s_erow, false);
    ui_form_draw(&s_edit_form);
}

/* ---- Actions --------------------------------------------------------------------------- */

static void new_card(void)
{
    if (addr_db_writable()) {
        show_edit(-1, ADDR_LAST);
    }
}

static void edit_card(int rec)
{
    if (!addr_db_writable()) {
        return;
    }
    if (addr_db_get(rec)->flags & ADDR_F_SHUT) { /* os/seal.h */
        ui_alert(UI_ALERT_INFO, "Address", "This private card is encrypted, and the key to open it is not here.", "OK");
        return;
    }
    if (addr_db_get(rec)->flags & ADDR_F_LOCKED) {
        ui_alert(UI_ALERT_INFO, "Address",
                 "This card has a field the device cannot edit (too long, or in an older "
                 "encoding). It is kept as it is.",
                 "OK");
        return;
    }
    show_edit(rec, ADDR_LAST);
}

static void delete_card(void)
{
    if (s_rec < 0 || !addr_db_writable()) {
        show_list(-1);
        return;
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Address", "Delete this address?", "OK|Cancel") != 0) {
        return;
    }
    if (!trash_contact(s_rec) && !trash_gone_for_good()) {
        return;
    }
    addr_db_remove(s_rec);
    save();
    show_list(-1);
}

/* ---- App ------------------------------------------------------------------------------- */

static bool s_open_last; /* a card was just beamed here: open it at start */
static char s_new_phone[40]; /* Calls: a new card with this number */
static int s_find_open = -1; /* a card picked in Find: open it at start */

static int fill_card(char *out, int cap, void *ctx)
{
    return addr_db_export(*(const int *)ctx, out, cap);
}

static void beam_card(void)
{
    if (s_form == &s_edit_form || s_form == &s_note_form) {
        int rec = addr_db_writable() ? edit_commit() : s_rec;
        if (rec < 0) {
            show_list(-1);
            return;
        }
        show_view(rec);
    }
    if (s_rec < 0) {
        return;
    }
    char name[48];
    addr_db_name(s_rec, name, sizeof(name));
    int rec = s_rec;
    beam_send_fill(BEAM_CONTACT, name, fill_card, &rec);
}

/* Holding a card's row in the list: Beam or Delete it without opening it. */
static void row_menu(int row)
{
    static const char *const items[] = {"Beam Address", "Delete Address..."};
    int rec = addr_db_sorted(row_pos(row));
    if (rec < 0 || (priv_masked(addr_db_private(rec)) && !priv_unlock())) {
        ui_form_draw(&s_list_form);
        return;
    }
    int c = ui_table_row_menu(&s_list_form, ID_TABLE, row, items, addr_db_writable() ? 2 : 1);
    if (c >= 0) {
        s_rec = rec;
        if (c == 0) {
            beam_card();
        } else {
            delete_card();
        }
    }
}

/* A card beamed here (beam.h): appended to contacts.vcf, opened when Address starts. */
static bool address_receive(const char *body, int len)
{
    if (addr_db_import(body, len) < 0) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The contact could not be saved.", "OK");
        return false;
    }
    s_open_last = true;
    return true;
}

void address_beam_setup(void)
{
    beam_register(BEAM_CONTACT, &address_app, address_receive);
    qr_act_register("address", &address_app, address_receive); /* docs/qr.md */
}

/* ---- Find ---- */

static void address_search(const char *text, find_hit_fn hit, void *ctx)
{
    /* (before the database, which takes all the memory there is) */
    uint8_t *found = os_app_alloc((ADDR_CARDS_MAX + 7) / 8);
    char *buf = os_app_alloc_raw(FIND_SCAN_BUF);
    if (!found || !addr_db_init() || addr_db_load() < 0) {
        return;
    }
    /* Cards are read in file order (one pass through the file), then the hits are
     * listed in name order. */
    int n = addr_db_count();
    find_scan_t look;
    find_scan_open(&look, ADDR_FILE, text, buf, FIND_SCAN_BUF);
    for (int rec = 0; rec < n && rec < ADDR_CARDS_MAX; rec++) {
        if (!find_scan(&look, addr_db_get(rec)->raw_off, addr_db_get(rec)->raw_len)) {
            continue;
        }
        for (int f = 0; f < ADDR_EDIT_FIELDS && priv_findable(addr_db_private(rec)); f++) {
            if (find_match(addr_db_field(rec, f), text)) {
                found[rec / 8] |= (uint8_t)(1u << (rec % 8));
                break;
            }
        }
    }
    find_scan_close(&look);
    addr_db_close();
    for (int pos = 0; pos < n; pos++) {
        int rec = addr_db_sorted(pos);
        if (rec < ADDR_CARDS_MAX && found[rec / 8] & (1u << (rec % 8))) {
            char name[48];
            addr_db_name(rec, name, sizeof(name));
            if (!hit(ctx, name, rec)) {
                return;
            }
        }
    }
}

static void address_find_open(int ref)
{
    s_find_open = ref;
}

void address_open(int rec)
{
    s_find_open = rec;
    os_switch_app(&address_app);
}

static char s_open_uid[RECID_MAX], s_open_name[PERSON_NAME];

void address_open_person(const char *uid, const char *name)
{
    snprintf(s_open_uid, sizeof(s_open_uid), "%s", uid);
    snprintf(s_open_name, sizeof(s_open_name), "%s", name);
    os_switch_app(&address_app);
}

void address_find_setup(void)
{
    static const find_source_t src = {"Addresses", &address_app, address_search, address_find_open};
    find_register(&src);
}

void address_new_with(const char *phone)
{
    snprintf(s_new_phone, sizeof(s_new_phone), "%s", phone);
    os_switch_app(&address_app);
}

/* The Call key (os/call.h): this contact's phone, chosen when there are several. */
static bool call_here(char *num, int cap)
{
    int rec = s_form == &s_view_form ? s_rec
              : s_form == &s_list_form && s_table.sel >= 0 ? addr_db_sorted(row_pos(s_table.sel)) : -1;
    if (rec < 0 || priv_masked(addr_db_private(rec))) {
        return false;
    }
    static const struct {
        int f;
        const char *label;
    } k[] = {{ADDR_MOBILE, "Mobile:"}, {ADDR_WORK, "Work:"}, {ADDR_HOME, "Home:"}, {ADDR_OTHER, "Other:"}};
    char value[4][SMS_NUM_MAX], label[4][72];
    const char *items[4];
    int n = 0;
    for (int i = 0; i < 4; i++) {
        const char *v = addr_db_field(rec, k[i].f);
        if (*v && !strchr(v, '@') && strpbrk(v, "0123456789")) {
            sms_number_clean(v, value[n], sizeof(value[n]));
            snprintf(label[n], sizeof(label[n]), "%s %.40s", tr(k[i].label), v);
            items[n] = label[n];
            n++;
        }
    }
    if (!n) {
        return false;
    }
    int c = 0;
    if (n > 1) {
        char name[48];
        addr_db_full_name(rec, name, sizeof(name));
        c = ui_choose(name, items, n, 0);
    }
    if (c >= 0) {
        snprintf(num, (size_t)cap, "%s", value[c]);
    }
    return true;
}

static void address_start(void)
{
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        s_vals[i] = os_app_alloc(i == ADDR_NOTE ? NOTE_MAX : VAL_MAX);
    }
    if (!s_vals[ADDR_NOTE] || !addr_db_init()) {
        ui_alert(UI_ALERT_ERROR, "Address", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    addr_db_load();
    s_table.top = 0;
    int pick = s_find_open;
    s_find_open = -1;
    if (s_open_name[0]) {
        pick = people_find(s_open_uid, s_open_name);
        s_open_name[0] = '\0';
    }
    if (pick >= 0 && pick < addr_db_count()) {
        show_view(pick);
    } else if (s_open_last && addr_db_count() > 0) {
        show_view(addr_db_count() - 1); /* appended: the last card in the file */
    } else {
        show_list(-1);
    }
    s_open_last = false;
    call_set_here(call_here);
    if (s_new_phone[0] && addr_db_writable()) {
        new_card();
        snprintf(s_vals[ADDR_MOBILE], VAL_MAX, "%s", s_new_phone);
        ui_form_draw(&s_edit_form);
    }
    s_new_phone[0] = '\0';
    if (!addr_db_writable()) {
        ui_alert(UI_ALERT_WARNING, "Address",
                 "contacts.vcf could not be read in full. The address book is read-only until "
                 "the file is fixed.",
                 "OK");
    }
}

static void address_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        if (s_form == &s_edit_form) {
            edit_goto(s_erow, false);
        }
        ui_form_draw(s_form);
        return;
    }
    if (s_form == &s_list_form && phone() && e->type == EVT_CHAR) {
        if (e->key.code == '\n' && s_list_form.focus == ID_LOOKUP && s_lookup[0]) {
            if (s_table.sel >= 0) {
                ui_post_table(ID_TABLE, s_table.sel, 0); /* the one found */
            }
            return;
        }
        if (e->key.code > ' ' && s_list_form.focus != ID_LOOKUP) {
            ui_form_key_focus(&s_list_form, ID_LOOKUP); /* letters look up, from anywhere */
        }
    }
    if (s_form == &s_edit_form && s_edit_form.focus == ID_EFIELD && e->type == EVT_CHAR &&
        e->key.code == '\n') {
        edit_goto(s_erow + 1 < EDIT_ROWS ? s_erow + 1 : 0, true); /* next field */
        return;
    }
    if (s_form == &s_edit_form && phone() && e->type == EVT_KEY_DOWN) {
        /* A phone's arrows go from row to row, the field with them. */
        int to = s_erow + (e->key.code == KEY_UP ? -1 : e->key.code == KEY_DOWN ? 1 : EDIT_ROWS);
        if (s_edit_form.focus == ID_EFIELD && to >= 0 && to < EDIT_ROWS) {
            edit_goto(to, true);
            return;
        }
        bool used = ui_form_handle(s_form, e);
        if (s_form == &s_edit_form && s_edit_form.kfocus == ID_ETABLE) { /* up from the buttons */
            s_etable.sel = -1;
            ui_form_key_focus(&s_edit_form, ID_EFIELD);
            edit_goto(s_erow, true);
        }
        if (used) {
            return;
        }
    } else if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_NEW:
            if (s_form == &s_edit_form || s_form == &s_note_form) {
                edit_commit();
            }
            new_card();
            break;
        case CMD_DELETE:
            delete_card();
            break;
        case CMD_BEAM:
            beam_card();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Address", "Cards are kept in data/contacts.vcf.", "OK");
            break;
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT) {
            int rec = addr_db_sorted(row_pos(e->ctl.value));
            if (rec >= 0 && priv_masked(addr_db_private(rec)) && !priv_unlock()) {
                s_table.sel = -1;
                ui_form_draw(&s_list_form);
            } else if (rec >= 0) {
                show_view(rec);
            }
        } else if (e->type == EVT_ROW_HOLD) {
            row_menu(e->ctl.value);
        } else if (e->type == EVT_FLD_CHANGED && e->ctl.id == ID_LOOKUP) {
            list_lookup();
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            new_card();
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            list_page(e->key.code == KEY_UP ? -1 : 1);
        }
    } else if (s_form == &s_view_form) {
        if (e->type == EVT_CTL_SELECT) {
            switch (e->ctl.id) {
            case ID_DONE:
                show_list(s_rec);
                break;
            case ID_EDIT:
                edit_card(s_rec);
                break;
            case ID_VNEW:
                new_card();
                break;
            }
        } else if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_VIEW_SCROLL) {
            view_scroll(e->ctl.value);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            view_scroll(s_vtop + (e->key.code == KEY_UP ? -1 : 1) * (VIEW_ROWS - 1));
        }
    } else if (s_form == &s_edit_form) {
        if (e->type == EVT_TBL_SELECT) {
            edit_goto(e->ctl.value, true);
            if (tone_row(e->ctl.value)) {
                edit_tone(e->ctl.value);
            }
        } else if (e->type == EVT_KEY_DOWN && e->key.code == KEY_OK && tone_row(s_erow)) {
            edit_tone(s_erow);
        } else if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_ETABLE_SCROLL) {
            s_etable.top = (int16_t)e->ctl.value;
            int row = s_erow < s_etable.top                ? s_etable.top
                      : s_erow >= s_etable.top + LIST_ROWS ? s_etable.top + LIST_ROWS - 1
                                                           : s_erow;
            edit_goto(row, true);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            edit_goto(s_erow + (e->key.code == KEY_UP ? -1 : 1), true);
        } else if (e->type == EVT_CTL_SELECT) {
            switch (e->ctl.id) {
            case ID_EDONE: {
                char bday[72];
                if (!edit_bday(bday, sizeof(bday))) {
                    ui_alert(UI_ALERT_INFO, "Birthday",
                             "Write it as 5/21/1990, or 5/21 without the year.", "OK");
                    edit_goto(ADDR_BDAY, true);
                    break;
                }
                int rec = edit_commit();
                if (rec >= 0) {
                    show_view(rec);
                } else {
                    show_list(-1);
                }
                break;
            }
            case ID_ENOTE:
                show_note();
                break;
            case ID_EDEL:
                delete_card();
                break;
            }
        }
    } else if (s_form == &s_note_form) {
        if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NDONE) {
            back_to_edit();
        }
    }
}

static void address_stop(void)
{
    /* An open edit screen is kept, like Done. */
    if ((s_form == &s_edit_form || s_form == &s_note_form) && addr_db_writable()) {
        edit_commit();
    }
    addr_db_close();
}

const os_app_t address_app = {
    .name = "address",
    .title = "Address",
    .start = address_start,
    .handle = address_handle,
    .stop = address_stop,
    .draw_icon = icon_address,
    .flags = OS_APP_NEEDS_CARD | OS_APP_LETTERS,
    .categories = PDA_CAT_ORGANIZER,
};
