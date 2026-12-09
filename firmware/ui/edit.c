/*
 * edit.c — text editing shared by every field: the selection, the clipboard, one step
 * of undo, the standard Edit menu, and command letters (a command stroke then a letter,
 * or Ctrl+letter on a keyboard) that run menu items.
 *
 * The clipboard and the undo copy live in PSRAM (hal_clip_area) and survive app
 * switches, so text can be copied from one app and pasted in another.
 */
#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "ui/form.h"
#include "ui/kbd.h"
#include "ui/stroke.h"

static const ui_menu_item_t k_edit_items[] = {
    {UI_CMD_UNDO, "Undo", 'U'},
    {UI_CMD_CUT, "Cut", 'X'},
    {UI_CMD_COPY, "Copy", 'C'},
    {UI_CMD_PASTE, "Paste", 'P'},
    {UI_CMD_SELECT_ALL, "Select All", 'S'},
    {0, NULL, 0},
    {UI_CMD_KEYBOARD, "Keyboard", 'K'},
    {UI_CMD_SYMBOLS, "Symbols...", 'Y'},
    {UI_CMD_HELP, "Writing Help", 'G'},
};
#define EDIT_ITEMS ((int)(sizeof(k_edit_items) / sizeof(k_edit_items[0])))
const ui_menu_t ui_edit_menu = {"Edit", k_edit_items, EDIT_ITEMS};

/* ---- The clipboard and the undo copy ---------------------------------------------- */

#define UNDO_MAX (16 * 1024 - 1)

static struct {
    char *clip, *undo; /* NULL until first used (or without PSRAM) */
    bool ready;
    const ui_field_t *undo_fd; /* the field the undo copy belongs to */
    uint16_t undo_cursor;
    bool typing; /* the copy is from before a run of typing still going on */
} s;

static bool areas(void)
{
    if (!s.ready) {
        s.ready = true;
        size_t size = 0;
        char *a = hal_clip_area(&size);
        if (size >= (size_t)(UI_CLIP_MAX + 1 + UNDO_MAX + 1)) {
            s.clip = a;
            s.undo = a + UI_CLIP_MAX + 1;
            s.clip[0] = s.undo[0] = '\0';
        }
    }
    return s.clip != NULL;
}

void ui_clip_set(const char *t, int len)
{
    if (!areas()) {
        return;
    }
    len = len < 0 ? 0 : len > UI_CLIP_MAX ? UI_CLIP_MAX : len;
    memmove(s.clip, t, (size_t)len);
    s.clip[len] = '\0';
}

const char *ui_clip_text(void)
{
    return areas() ? s.clip : "";
}

void ui_undo_note(const ui_field_t *fd, bool typing)
{
    if (!areas() || (typing && s.typing && s.undo_fd == fd)) {
        return; /* the run's first character already noted it */
    }
    size_t n = strlen(fd->buf);
    n = n > UNDO_MAX ? UNDO_MAX : n;
    memcpy(s.undo, fd->buf, n);
    s.undo[n] = '\0';
    s.undo_fd = fd;
    s.undo_cursor = fd->cursor;
    s.typing = typing;
}

void ui_undo_break(void)
{
    s.typing = false;
}

bool ui_undo(ui_field_t *fd)
{
    if (!areas() || s.undo_fd != fd) {
        return false;
    }
    /* Swap the text with the copy, so a second Undo puts it back. */
    size_t a = strlen(fd->buf), b = strlen(s.undo), n = (a > b ? a : b) + 1;
    for (size_t i = 0; i < n; i++) {
        char t = i < (size_t)fd->cap ? fd->buf[i] : '\0';
        if (i < (size_t)fd->cap) {
            fd->buf[i] = i <= b ? s.undo[i] : '\0';
        }
        if (i <= UNDO_MAX) {
            s.undo[i] = i <= a ? t : '\0';
        }
    }
    fd->buf[fd->cap - 1] = '\0';
    s.undo[UNDO_MAX] = '\0';
    uint16_t c = fd->cursor;
    fd->len = (uint16_t)strlen(fd->buf);
    fd->cursor = s.undo_cursor > fd->len ? fd->len : s.undo_cursor;
    fd->sel_start = fd->sel_end = 0;
    s.undo_cursor = c;
    s.typing = false;
    return true;
}

/* ---- The selection ------------------------------------------------------------------ */

bool ui_field_selection(const ui_field_t *fd, int *a, int *b)
{
    size_t len = strlen(fd->buf);
    if (fd->sel_start >= fd->sel_end || fd->sel_end > len ||
        (fd->cursor != fd->sel_start && fd->cursor != fd->sel_end)) {
        return false; /* none, or no longer true (the app changed the text) */
    }
    *a = fd->sel_start;
    *b = fd->sel_end;
    return true;
}

bool ui_field_delete_selection(ui_field_t *fd)
{
    int a, b;
    if (!ui_field_selection(fd, &a, &b)) {
        return false;
    }
    ui_undo_note(fd, false);
    size_t len = strlen(fd->buf);
    memmove(fd->buf + a, fd->buf + b, len - (size_t)b + 1);
    fd->len = (uint16_t)(len - (size_t)(b - a));
    fd->cursor = (uint16_t)a;
    fd->sel_start = fd->sel_end = 0;
    return true;
}

/* ---- Edit commands ------------------------------------------------------------------ */

static ui_widget_t *focused_field(ui_form_t *f)
{
    ui_widget_t *w = f && f->focus ? ui_form_get(f, f->focus) : NULL;
    return w && w->kind == UI_FIELD && w->data ? w : NULL;
}

static void changed(ui_form_t *f, ui_widget_t *w)
{
    ui_form_draw_widget(f, w->id);
    evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
}

bool ui_edit_command(ui_form_t *f, uint16_t cmd)
{
    if (cmd < UI_CMD_UNDO || cmd > UI_CMD_SYMBOLS) {
        return false;
    }
    if (cmd == UI_CMD_KEYBOARD) {
        ui_kbd_set_mode(ui_kbd_mode() == UI_KBD_OFF ? UI_KBD_ALPHA : UI_KBD_OFF);
        return true;
    }
    if (cmd == UI_CMD_HELP) {
        ui_stroke_help();
        return true;
    }
    ui_widget_t *w = focused_field(f);
    if (!w) {
        return true; /* nothing to act on */
    }
    if (cmd == UI_CMD_SYMBOLS) {
        int c = ((ui_field_t *)w->data)->editable ? ui_pick_symbol() : 0;
        if (c) {
            ui_field_insert(f, w->id, (unsigned)c);
        }
        return true;
    }
    ui_field_t *fd = w->data;
    fd->len = (uint16_t)strlen(fd->buf);
    int a, b;
    bool sel = ui_field_selection(fd, &a, &b);
    switch (cmd) {
    case UI_CMD_UNDO:
        if (fd->editable && ui_undo(fd)) {
            changed(f, w);
        }
        break;
    case UI_CMD_COPY:
    case UI_CMD_CUT:
        if (sel && !fd->secret) { /* a password is never copied */
            ui_clip_set(fd->buf + a, b - a);
            if (cmd == UI_CMD_CUT && fd->editable && ui_field_delete_selection(fd)) {
                changed(f, w);
            }
        }
        break;
    case UI_CMD_PASTE: {
        const char *t = ui_clip_text();
        if (!fd->editable || !*t) {
            break;
        }
        ui_undo_note(fd, false);
        if (sel) {
            ui_field_delete_selection(fd);
        }
        /* What fits, without characters the field would not take. */
        size_t at = fd->cursor, room = fd->cap - 1u - fd->len, n = 0;
        char *tmp = fd->buf; /* insert in place, one character at a time */
        for (; *t && n < room; t++) {
            char c = *t;
            if (c == '\r' || (c == '\n' && !fd->multiline)) {
                c = ' ';
            }
            if ((unsigned char)c < ' ' && c != '\n' && c != '\t') {
                continue;
            }
            c = c == '\t' ? ' ' : c;
            if (fd->numeric && !((c >= '0' && c <= '9') || c == '-' || c == '.')) {
                continue;
            }
            memmove(tmp + at + 1, tmp + at, fd->len - at + 1u);
            tmp[at++] = c;
            fd->len++;
            n++;
        }
        fd->cursor = (uint16_t)at;
        changed(f, w);
        break;
    }
    case UI_CMD_SELECT_ALL:
        if (fd->len && !fd->secret) {
            fd->sel_start = 0;
            fd->sel_end = fd->cursor = fd->len;
            ui_undo_break();
            ui_form_draw_widget(f, w->id);
        }
        break;
    default:
        break;
    }
    return true;
}

/* ---- Menus and command letters ------------------------------------------------------ */

static bool has_editable_field(const ui_form_t *f)
{
    for (int i = 0; i < f->count; i++) {
        const ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_FIELD && w->data && ((const ui_field_t *)w->data)->editable &&
            !(w->flags & UI_F_HIDDEN)) {
            return true;
        }
    }
    return false;
}

const ui_menubar_t *ui_form_menus(ui_form_t *f)
{
    static ui_menu_t menus[8];
    static ui_menubar_t bar;
    const ui_menubar_t *mb = f->menu;
    if (!has_editable_field(f)) {
        return mb;
    }
    int n = 0;
    for (int i = 0; mb && i < mb->count && n < 7; i++) {
        if (!strcmp(mb->menus[i].title, "Edit")) {
            return mb; /* the app has its own */
        }
        menus[n++] = mb->menus[i];
    }
    /* The Edit menu, without the letters the app's own menus use (theirs win). */
    static ui_menu_item_t items[EDIT_ITEMS];
    memcpy(items, k_edit_items, sizeof(items));
    for (int k = 0; k < EDIT_ITEMS; k++) {
        for (int i = 0; i < n && items[k].shortcut; i++) {
            for (int j = 0; j < menus[i].count; j++) {
                char sc = menus[i].items[j].shortcut;
                if (menus[i].items[j].label && (sc | 0x20) == (items[k].shortcut | 0x20)) {
                    items[k].shortcut = 0;
                    break;
                }
            }
        }
    }
    /* After the first menu (Record, Message...), as the classic apps had it. */
    int at = n ? 1 : 0;
    memmove(&menus[at + 1], &menus[at], sizeof(menus[0]) * (size_t)(n - at));
    menus[at] = (ui_menu_t){"Edit", items, EDIT_ITEMS};
    bar.menus = menus;
    bar.count = (uint8_t)(n + 1);
    return &bar;
}

static void run(ui_form_t *f, uint16_t cmd)
{
    if (!cmd || ui_edit_command(f, cmd)) {
        return;
    }
    evt_post_ctl(EVT_MENU, cmd, 0);
}

void ui_form_menu(ui_form_t *f)
{
    const ui_menubar_t *mb = ui_form_menus(f);
    if (mb) {
        run(f, ui_menu_run(mb, &f->last_menu));
    }
}

bool ui_form_command(ui_form_t *f, unsigned letter)
{
    const ui_menubar_t *mb = ui_form_menus(f);
    if (letter >= 'a' && letter <= 'z') {
        letter -= 'a' - 'A';
    }
    for (int i = 0; mb && i < mb->count; i++) {
        const ui_menu_t *m = &mb->menus[i];
        for (int k = 0; k < m->count; k++) {
            char sc = m->items[k].shortcut;
            sc = (char)(sc >= 'a' && sc <= 'z' ? sc - 'a' + 'A' : sc);
            if (m->items[k].label && sc && (unsigned)sc == letter) {
                run(f, m->items[k].id);
                return true;
            }
        }
    }
    /* No menu has it: the editing letters still work on a focused field. */
    for (int k = 0; k < ui_edit_menu.count; k++) {
        if ((unsigned)ui_edit_menu.items[k].shortcut == letter && focused_field(f)) {
            ui_edit_command(f, ui_edit_menu.items[k].id);
            return true;
        }
    }
    return false;
}
