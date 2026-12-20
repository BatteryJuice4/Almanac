/*
 * edit.c — text editing shared by every field: the selection, the clipboard, undo and
 * redo (several steps), the standard Edit menu, and command letters (a command stroke then a letter,
 * or Ctrl+letter on a keyboard) that run menu items.
 *
 * The clipboard and the undo copy live in PSRAM (hal_clip_area) and survive app
 * switches, so text can be copied from one app and pasted in another.
 */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/os.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/theme.h"
#include "os/evt.h"
#include "ui/silk.h"
#include "ui/utf8.h"
#include "ui/form.h"
#include "ui/fieldrich.h"
#include "ui/kbd.h"
#include "ui/stroke.h"

static const ui_menu_item_t k_edit_items[] = {
    {UI_CMD_UNDO, "Undo", 'U'},
    {UI_CMD_REDO, "Redo", 'Z'},
    {UI_CMD_CUT, "Cut", 'X'},
    {UI_CMD_COPY, "Copy", 'C'},
    {UI_CMD_PASTE, "Paste", 'P'},
    {UI_CMD_CLIP_HISTORY, "Clipboard History...", 'V'},
    {UI_CMD_SELECT_ALL, "Select All", 'S'},
    {0, NULL, 0},
    {UI_CMD_KEYBOARD, "Keyboard", 'K'},
    {UI_CMD_SYMBOLS, "Symbols...", 'Y'},
    {UI_CMD_HELP, "Writing Help", 'G'},
};
#define EDIT_ITEMS ((int)(sizeof(k_edit_items) / sizeof(k_edit_items[0])))

/* 2026-12-18: a rich field's own menu, after Edit while it has the cursor (ui/fieldrich.h). */
static const ui_menu_item_t k_format_items[] = {
    {UI_CMD_BOLD, "Bold", 'B'},
    {UI_CMD_ITALIC, "Italic", 'I'},
    {UI_CMD_STRIKE, "Strikethrough", 0},
    {UI_CMD_CODE, "Code", 0},
    {0, NULL, 0},
    {UI_CMD_HEADING, "Heading", 0},
    {UI_CMD_LIST, "List", 0},
    {UI_CMD_QUOTE, "Quote", 0},
};
#define FORMAT_ITEMS ((int)(sizeof(k_format_items) / sizeof(k_format_items[0])))
const ui_menu_t ui_edit_menu = {"Edit", k_edit_items, EDIT_ITEMS};

/* ---- The clipboard and the undo copy ---------------------------------------------- */

#define UNDO_MAX (16 * 1024 - 1)

/* A step in the history: a header, then the text taken out, then the text put in. */
typedef struct {
    const void *fd; /* the field (only compared, never read through) */
    uint16_t pos, del, ins;
    uint16_t cur_before, cur_after;
    uint8_t redo; /* undone: waiting to be redone */
    uint8_t pad[3];
} step_t;

static struct {
    char *clip, *base; /* NULL until first used (or without PSRAM) */
    bool ready;
    uint8_t *hist; /* the steps, packed, oldest first */
    size_t hist_len, hist_cap;
    const ui_field_t *open_fd; /* the field the step being made belongs to, or NULL */
    uint16_t base_cursor;      /* the cursor when the base copy was taken */
    bool open_written;         /* the open step is already the history's last */
    bool typing;               /* the open step is a run of typing still going on */
    char *copies;              /* the last copies, newest first, each ending in a NUL */
    int copies_n;
    size_t copies_len;
} s;

static bool areas(void)
{
    if (!s.ready) {
        s.ready = true;
        size_t size = 0;
        char *a = hal_clip_area(&size);
        if (size >= HAL_CLIP_AREA_BYTES) {
            s.clip = a;
            s.base = a + UI_CLIP_MAX + 1;
            s.clip[0] = s.base[0] = '\0';
            s.hist = (uint8_t *)a + HAL_CLIP_UNDO_AT;
            s.hist_cap = HAL_CLIP_COPIES_AT - HAL_CLIP_UNDO_AT;
            s.hist_len = 0;
            s.copies = a + HAL_CLIP_COPIES_AT;
            s.copies_n = 0;
            s.copies_len = 0;
        }
    }
    return s.clip != NULL;
}

_Static_assert(UI_CLIP_MAX + 1 + UNDO_MAX + 1 <= HAL_CLIP_NOTIFY_AT,
               "the clipboard and the undo copy fit before the notification list");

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

/* ---- The clipboard history: the last UI_CLIP_COPIES copies -------------------------- */

#define COPIES_CAP (HAL_CLIP_AREA_BYTES - HAL_CLIP_COPIES_AT)

const char *ui_clip_copy_at(int i)
{
    if (!areas() || i < 0 || i >= s.copies_n) {
        return NULL;
    }
    const char *p = s.copies;
    while (i-- > 0) {
        p += strlen(p) + 1;
    }
    return p;
}

int ui_clip_copies(void)
{
    return areas() ? s.copies_n : 0;
}

/* Takes copy i out of the history. */
static void copy_remove(int i)
{
    char *p = (char *)ui_clip_copy_at(i);
    size_t n = strlen(p) + 1;
    memmove(p, p + n, s.copies_len - (size_t)(p - s.copies) - n);
    s.copies_len -= n;
    s.copies_n--;
}

void ui_clip_copy(const char *t, int len)
{
    ui_clip_set(t, len);
    if (!areas()) {
        return;
    }
    len = (int)strlen(s.clip); /* as kept: cut at UI_CLIP_MAX */
    if (len == 0 || (size_t)len + 1 > COPIES_CAP) {
        return;
    }
    for (int i = 0; i < s.copies_n; i++) { /* the same text again: it moves to the top */
        if (!strcmp(ui_clip_copy_at(i), s.clip)) {
            copy_remove(i);
            break;
        }
    }
    while (s.copies_n > 0 && (s.copies_n >= UI_CLIP_COPIES || s.copies_len + (size_t)len + 1 > COPIES_CAP)) {
        copy_remove(s.copies_n - 1); /* the oldest goes */
    }
    memmove(s.copies + len + 1, s.copies, s.copies_len);
    memcpy(s.copies, s.clip, (size_t)len + 1);
    s.copies_len += (size_t)len + 1;
    s.copies_n++;
}

void ui_clip_copies_clear(void)
{
    if (areas()) {
        memset(s.copies, 0, s.copies_len); /* nothing left in the memory either */
        s.copies_n = 0;
        s.copies_len = 0;
    }
}

/* Edit > Clipboard History...: one copy chosen, which becomes the clipboard. False if none. */
static bool choose_copy(void)
{
    int n = ui_clip_copies();
    if (!n) {
        ui_alert(UI_ALERT_INFO, "Clipboard History", "Nothing has been copied since the Almanac was turned on.", "OK");
        return false;
    }
    static char shown[UI_CLIP_COPIES][48];
    const char *items[UI_CLIP_COPIES];
    for (int i = 0; i < n; i++) {
        const char *p = ui_clip_copy_at(i);
        int k = 0, o = 0;
        while (p[k] && o < (int)sizeof(shown[i]) - 4) { /* one line: line breaks as spaces */
            int m = utf8_next(p, k, -1) - k;
            if (o + m > (int)sizeof(shown[i]) - 4) {
                break;
            }
            for (int j = 0; j < m; j++) {
                char c = p[k + j];
                shown[i][o++] = c == '\n' || c == '\t' || c == '\r' ? ' ' : c;
            }
            k += m;
        }
        if (p[k]) {
            memcpy(shown[i] + o, "...", 3);
            o += 3;
        }
        shown[i][o] = '\0';
        items[i] = shown[i];
    }
    int k = ui_choose("Clipboard History", items, n, 0);
    if (k < 0 || k >= n) {
        return false;
    }
    const char *p = ui_clip_copy_at(k);
    ui_clip_copy(p, (int)strlen(p)); /* the clipboard, and the top of the list */
    return true;
}

/* ---- The undo history ---------------------------------------------------------------- */

static size_t step_size(const step_t *st)
{
    return (sizeof(step_t) + st->del + st->ins + 7u) & ~(size_t)7u;
}

static step_t *step_at(size_t off)
{
    return (step_t *)(void *)(s.hist + off);
}

/* Takes the step at `off` out of the history. */
static void remove_at(size_t off)
{
    size_t n = step_size(step_at(off));
    memmove(s.hist + off, s.hist + off + n, s.hist_len - off - n);
    s.hist_len -= n;
}

/* Drops fd's steps: all, or only those waiting to be redone. */
static void drop(const void *fd, bool only_redo)
{
    size_t off = 0;
    while (off < s.hist_len) {
        step_t *st = step_at(off);
        if (st->fd == fd && (!only_redo || st->redo)) {
            remove_at(off);
        } else {
            off += step_size(st);
        }
    }
}

/* The newest step of fd that is (redo) or is not (undo) waiting to be redone; its offset,
 * or -1. */
static long newest(const void *fd, bool redo)
{
    long found = -1;
    for (size_t off = 0; off < s.hist_len; off += step_size(step_at(off))) {
        const step_t *st = step_at(off);
        if (st->fd == fd && (st->redo != 0) == redo) {
            found = (long)off;
        }
    }
    return found;
}

/* Appends a step, dropping the oldest ones to make room. False if it can never fit. */
static bool append(const step_t *h, const char *del, const char *ins)
{
    size_t need = step_size(h);
    if (need > s.hist_cap) {
        return false;
    }
    while (s.hist_len + need > s.hist_cap) {
        remove_at(0);
    }
    step_t *st = step_at(s.hist_len);
    *st = *h;
    memcpy(s.hist + s.hist_len + sizeof(step_t), del, h->del);
    memcpy(s.hist + s.hist_len + sizeof(step_t) + h->del, ins, h->ins);
    s.hist_len += need;
    return true;
}

/* The open step's last place: the history's end when it was written. */
static size_t s_open_off;

void ui_undo_note(const ui_field_t *fd, bool typing)
{
    if (!areas()) {
        return;
    }
    if (typing && s.typing && s.open_fd == fd) {
        return; /* the run goes on: ui_undo_done() updates its step */
    }
    s.open_fd = NULL;
    s.open_written = false;
    size_t n = strlen(fd->buf);
    if (n > UNDO_MAX) {
        drop(fd, false); /* too long to copy: no undo for it */
        return;
    }
    drop(fd, true); /* a new change: what was undone can't come back */
    memcpy(s.base, fd->buf, n + 1);
    s.base_cursor = fd->cursor;
    s.open_fd = fd;
    s.typing = typing;
}

void ui_undo_done(const ui_field_t *fd)
{
    if (!areas() || s.open_fd != fd) {
        return;
    }
    if (s.open_written) { /* a run's step: made again from the copy */
        if (s_open_off < s.hist_len && step_at(s_open_off)->fd == fd &&
            s_open_off + step_size(step_at(s_open_off)) == s.hist_len) {
            remove_at(s_open_off);
        }
        s.open_written = false;
    }
    /* The change: what the two texts don't share at their start and end. */
    const char *a = s.base, *b = fd->buf;
    size_t la = strlen(a), lb = strlen(b), p = 0;
    while (p < la && p < lb && a[p] == b[p]) {
        p++;
    }
    size_t e = 0;
    p = (size_t)utf8_clip(a, (int)p); /* the change starts and ends between characters */
    while (e < la - p && e < lb - p && a[la - 1 - e] == b[lb - 1 - e]) {
        e++;
    }
    while (e > 0 && utf8_is_cont(a[la - e])) {
        e--;
    }
    if (la == lb && p == la) {
        return; /* nothing changed (yet) */
    }
    step_t h = {.fd = fd,
                .pos = (uint16_t)p,
                .del = (uint16_t)(la - p - e),
                .ins = (uint16_t)(lb - p - e),
                .cur_before = s.base_cursor,
                .cur_after = fd->cursor};
    if (append(&h, a + p, b + p)) {
        /* append() may have dropped old steps: the new one is the last */
        s_open_off = s.hist_len - step_size(&h);
        s.open_written = true;
    } else {
        drop(fd, false);
        s.open_fd = NULL;
    }
}

void ui_undo_break(void)
{
    s.typing = false;
    s.open_fd = NULL;
    s.open_written = false;
}

void ui_undo_clear(void)
{
    ui_undo_break();
    s.hist_len = 0;
}

bool ui_undo_can(const ui_field_t *fd, bool redo)
{
    return areas() && newest(fd, redo) >= 0;
}

static void reverse(uint8_t *p, size_t n)
{
    for (size_t i = 0, j = n; i + 1 < j; i++, j--) {
        uint8_t t = p[i];
        p[i] = p[j - 1];
        p[j - 1] = t;
    }
}

/* Undoes (redo false) or redoes fd's newest step, after checking the text still holds
 * what the step left there. */
static bool apply(ui_field_t *fd, bool redo)
{
    if (!areas()) {
        return false;
    }
    ui_undo_break();
    long off = newest(fd, redo);
    if (off < 0) {
        return false;
    }
    step_t h = *step_at((size_t)off);
    const char *del = (const char *)s.hist + off + sizeof(step_t), *ins = del + h.del;
    const char *have = redo ? del : ins, *want = redo ? ins : del;
    size_t hn = redo ? h.del : h.ins, wn = redo ? h.ins : h.del;
    size_t len = strlen(fd->buf);
    if (h.pos + hn > len || memcmp(fd->buf + h.pos, have, hn) != 0 ||
        len - hn + wn + 1 > (size_t)fd->cap) {
        drop(fd, false); /* the text changed some other way: these steps no longer fit */
        return false;
    }
    memmove(fd->buf + h.pos + wn, fd->buf + h.pos + hn, len - h.pos - hn + 1);
    memcpy(fd->buf + h.pos, want, wn);
    fd->len = (uint16_t)strlen(fd->buf);
    uint16_t c = redo ? h.cur_after : h.cur_before;
    fd->cursor = c > fd->len ? fd->len : c;
    fd->sel_start = fd->sel_end = 0;
    /* It moves to the end, turned round: the next Redo (or Undo) finds it first. */
    size_t n = step_size(&h);
    uint8_t tmp[sizeof(step_t)];
    memcpy(tmp, &h, sizeof(step_t));
    ((step_t *)(void *)tmp)->redo = (uint8_t)!redo;
    if ((size_t)off + n != s.hist_len) { /* [off, end) turned left by n: three reversals */
        reverse(s.hist + off, n);
        reverse(s.hist + off + n, s.hist_len - (size_t)off - n);
        reverse(s.hist + off, s.hist_len - (size_t)off);
    }
    memcpy(s.hist + s.hist_len - n, tmp, sizeof(step_t));
    return true;
}

bool ui_undo(ui_field_t *fd)
{
    return apply(fd, false);
}

bool ui_redo(ui_field_t *fd)
{
    return apply(fd, true);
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
    if (!(s.typing && s.open_fd == fd)) { /* typed over: part of the typing's step */
        ui_undo_note(fd, false);
    }
    size_t len = strlen(fd->buf);
    memmove(fd->buf + a, fd->buf + b, len - (size_t)b + 1);
    fd->len = (uint16_t)(len - (size_t)(b - a));
    fd->cursor = (uint16_t)a;
    fd->sel_start = fd->sel_end = 0;
    ui_undo_done(fd);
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
    if (cmd >= UI_CMD_BOLD && cmd <= UI_CMD_QUOTE) { /* 2026-12-18: a rich field's Format */
        static const uint8_t fmts[] = {UI_FMT_BOLD,    UI_FMT_ITALIC, UI_FMT_STRIKE, UI_FMT_CODE,
                                       UI_FMT_HEADING, UI_FMT_LIST,   UI_FMT_QUOTE};
        ui_widget_t *w = focused_field(f);
        if (w && ((ui_field_t *)w->data)->rich &&
            ui_rich_format(w->data, fmts[cmd - UI_CMD_BOLD])) {
            ui_undo_break();
            changed(f, w);
        }
        return true;
    }
    if ((cmd < UI_CMD_UNDO || cmd > UI_CMD_REDO) && cmd != UI_CMD_CLIP_HISTORY) {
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
    case UI_CMD_REDO:
        if (fd->editable && (cmd == UI_CMD_UNDO ? ui_undo(fd) : ui_redo(fd))) {
            changed(f, w);
        }
        break;
    case UI_CMD_COPY:
    case UI_CMD_CUT:
        if (sel && !fd->secret) { /* a password is never copied */
            ui_clip_copy(fd->buf + a, b - a); /* and into the history */
            if (cmd == UI_CMD_CUT && fd->editable && ui_field_delete_selection(fd)) {
                changed(f, w);
            }
        }
        break;
    case UI_CMD_CLIP_HISTORY:
    case UI_CMD_PASTE: {
        if (cmd == UI_CMD_CLIP_HISTORY && (!fd->editable || !choose_copy())) {
            break;
        }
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
        while (*t) { /* a character at a time, as typed: one that doesn't fit ends it */
            int k;
            uint32_t cp = utf8_decode(t, -1, &k);
            char u[4];
            t += k;
            if (cp == '\r' || cp == '\t' || (cp == '\n' && !fd->multiline)) {
                cp = ' ';
            }
            if ((cp < ' ' && cp != '\n') || cp == 0x7F || (cp >= 0x80 && cp < 0xA0)) {
                continue;
            }
            if (fd->numeric && !((cp >= '0' && cp <= '9') || cp == '-' || cp == '.')) {
                continue;
            }
            int m = utf8_encode(cp, u); /* bad bytes become U+FFFD */
            if (n + (size_t)m > room) {
                break;
            }
            memmove(tmp + at + m, tmp + at, fd->len - at + 1u);
            memcpy(tmp + at, u, (size_t)m);
            at += (size_t)m;
            fd->len = (uint16_t)(fd->len + m);
            n += (size_t)m;
        }
        fd->cursor = (uint16_t)at;
        ui_undo_done(fd);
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

/* ---- The menu of a field held still -------------------------------------------------- */

/* The word at the cursor, without the punctuation around it (a code, an address). */
static void select_word(ui_field_t *fd)
{
    int b = fd->cursor, e = fd->cursor;
    while (b > 0 && fd->buf[b - 1] != ' ' && fd->buf[b - 1] != '\n') {
        b--;
    }
    while (e < fd->len && fd->buf[e] != ' ' && fd->buf[e] != '\n') {
        e++;
    }
    while (e > b && strchr(".,;:!?)]}\"'", fd->buf[e - 1])) {
        e--;
    }
    while (b < e && strchr("([{\"'", fd->buf[b])) {
        b++;
    }
    fd->sel_start = (uint16_t)b;
    fd->sel_end = fd->cursor = (uint16_t)e;
}

enum { HOLD_WORD = 1 };

void ui_field_hold_menu(ui_form_t *f, uint16_t id)
{
    ui_widget_t *w = ui_form_get(f, id);
    ui_field_t *fd = w && w->kind == UI_FIELD ? w->data : NULL;
    if (!fd || fd->secret) {
        return; /* a password: nothing to select or copy */
    }
    if (f->focus != id) {
        ui_form_set_focus(f, id);
    }
    for (int round = 0; round < 3; round++) { /* selecting shows the menu again, to copy */
        fd->len = (uint16_t)strlen(fd->buf);
        int a, b;
        bool sel = ui_field_selection(fd, &a, &b);
        const char *items[6];
        uint16_t cmds[6];
        int n = 0;
        if (fd->len && !sel) {
            items[n] = tr("Select Word");
            cmds[n++] = HOLD_WORD;
        }
        if (fd->len && !(sel && a == 0 && b == fd->len)) {
            items[n] = tr("Select All");
            cmds[n++] = UI_CMD_SELECT_ALL;
        }
        if (sel && fd->editable) {
            items[n] = tr("Cut");
            cmds[n++] = UI_CMD_CUT;
        }
        if (sel) {
            items[n] = tr("Copy");
            cmds[n++] = UI_CMD_COPY;
        }
        if (fd->editable && *ui_clip_text()) {
            items[n] = tr("Paste");
            cmds[n++] = UI_CMD_PASTE;
        }
        if (fd->editable && ui_clip_copies()) {
            items[n] = tr("Clipboard History...");
            cmds[n++] = UI_CMD_CLIP_HISTORY;
        }
        if (!n) {
            return;
        }
        int k = ui_row_menu(items, n);
        if (k < 0 || k >= n) {
            return;
        }
        if (cmds[k] == HOLD_WORD) {
            ui_undo_break();
            select_word(fd);
            ui_form_draw_widget(f, id);
            continue;
        }
        ui_edit_command(f, cmds[k]);
        if (cmds[k] != UI_CMD_SELECT_ALL) {
            return;
        }
    }
}

/* ---- Codes and the Select Text window ------------------------------------------------ */

bool ui_find_code(const char *t, char *out, int cap)
{
    for (int i = 0; t && t[i]; i++) {
        char p = i > 0 ? t[i - 1] : ' ';
        bool after_digit = i > 1 && t[i - 2] >= '0' && t[i - 2] <= '9';
        if (t[i] < '0' || t[i] > '9' || (p >= '0' && p <= '9') || p == '+' || p == '/' || p == ':' ||
            ((p | 0x20) >= 'a' && (p | 0x20) <= 'z') || ((p == '.' || p == ',') && after_digit)) {
            continue; /* a run of digits starts here, not inside a word or a number */
        }
        char d[12];
        int n = 0, j = i;
        while (n < 9) { /* digits, perhaps in two groups: "482 913", "482-913" */
            if (t[j] >= '0' && t[j] <= '9') {
                d[n++] = t[j++];
            } else if ((t[j] == ' ' || t[j] == '-') && n >= 3 && t[j + 1] >= '0' && t[j + 1] <= '9' && j > i &&
                       t[j - 1] != ' ' && t[j - 1] != '-') {
                j++;
            } else {
                break;
            }
        }
        bool more = (t[j] >= '0' && t[j] <= '9') || t[j] == ':' || t[j] == '/' ||
                    ((t[j] | 0x20) >= 'a' && (t[j] | 0x20) <= 'z') ||
                    ((t[j] == '.' || t[j] == ',') && t[j + 1] >= '0' && t[j + 1] <= '9');
        if (n >= 4 && n <= 8 && !more && n + 1 <= cap) { /* not a time, a date, an amount */
            memcpy(out, d, (size_t)n);
            out[n] = '\0';
            return true;
        }
        i = j > i ? j - 1 : i;
    }
    return false;
}

void ui_text_select(const char *title, const char *text)
{
    size_t n = strlen(text);
    size_t mark = os_app_heap_mark();
    char *buf = os_app_alloc_raw(n + 1);
    if (!buf) {
        return;
    }
    memcpy(buf, text, n + 1);
    int h = ui_app_height() - 20;
    ui_rect_t r = {2, 18, (int16_t)(ui_app_width() - 4), (int16_t)h};
    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_field_t fd = {.buf = buf, .cap = (uint16_t)(n + 1 > 0xFFFF ? 0xFFFF : n + 1), .multiline = true};
    fd.len = (uint16_t)strlen(buf);
    int by = r.y + r.h - 6 - 18;
    enum { TS_FIELD = 1, TS_DONE };
    ui_widget_t w[] = {
        {TS_FIELD, UI_FIELD, 0, {(int16_t)(r.x + 6), (int16_t)(r.y + 21), (int16_t)(r.w - 12), (int16_t)(by - r.y - 25)},
         NULL, NULL, 0, &fd},
        {TS_DONE, UI_BUTTON, 0, {(int16_t)(r.x + 6), (int16_t)by, 46, 18}, "Done", NULL, 0, NULL},
    };
    ui_form_t f = {.widgets = w, .count = 2, .track = -1};
    evt_t e = {.type = EVT_REDRAW};
    do {
        if (e.type == EVT_REDRAW) { /* at the start, and after a menu that couldn't save the screen */
            ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
            ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
            ui_fb_fill_rect(r.x + 2, r.y + 17, r.w - 4, r.h - 19, ui_role(UI_ROLE_FORM_BG));
            ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, 17), tr(title ? title : "Select Text"),
                                  ui_role(UI_ROLE_TITLE_TEXT));
            ui_widget_draw(&f, &w[0], false);
            ui_widget_draw(&f, &w[1], false);
            ui_text_draw_trunc(&ui_font_small, r.x + 58, by + 5, tr("Hold the text to copy."), r.w - 64,
                               ui_role(UI_ROLE_TEXT));
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if ((e.type == EVT_CTL_SELECT && e.ctl.id == TS_DONE) || (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    } while (ui_modal_get(&e, 100)); /* ticks for the hold */
    ui_form_closed(&f);
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    os_app_heap_release(mark);
}

void ui_text_hold_menu(const char *text)
{
    ui_text_hold_menu_more(text, NULL, 0);
}

int ui_text_hold_menu_more(const char *text, const char *const *more, int n_more)
{
    if (!text || !*text) {
        return -1;
    }
    char code[12], code_item[40];
    bool has_code = ui_find_code(text, code, sizeof(code));
    const char *items[3 + 4];
    n_more = n_more < 0 ? 0 : n_more > 4 ? 4 : n_more;
    int n = 0, k_code = -1;
    items[n++] = tr("Copy Text");
    if (has_code) {
        snprintf(code_item, sizeof(code_item), tr("Copy Code %s"), code);
        k_code = n;
        items[n++] = code_item;
    }
    int k_sel = n;
    items[n++] = tr("Select Text...");
    int k_more = n;
    for (int i = 0; i < n_more; i++) {
        items[n++] = more[i];
    }
    int k = ui_row_menu(items, n);
    if (k == 0) {
        ui_clip_copy(text, (int)strlen(text));
    } else if (k == k_code) {
        ui_clip_copy(code, (int)strlen(code));
    } else if (k == k_sel) {
        ui_text_select("Select Text", text);
    } else if (k >= k_more && k < n) {
        return k - k_more;
    }
    return -1;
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

static const ui_help_hooks_t *s_help;

void ui_set_help_hooks(const ui_help_hooks_t *h)
{
    s_help = h;
}

static const ui_menubar_t *with_edit(ui_form_t *f);

/* The form's menus as they are shown: the app's, Edit (with_edit), and Help at the end. */
const ui_menubar_t *ui_form_menus(ui_form_t *f)
{
    static ui_menu_t menus[9];
    static ui_menu_item_t items[24];
    static ui_menubar_t bar;
    const ui_menubar_t *mb = with_edit(f);
    if (!s_help || ui_modal_open() || !s_help->have()) {
        return mb;
    }
    int n = mb ? mb->count : 0, k = 0;
    if (n > 0) {
        memcpy(menus, mb->menus, (size_t)n * sizeof(menus[0]));
    }
    if (n > 0 && menus[n - 1].count < 23 && strcmp(menus[n - 1].title, "Edit") != 0) {
        k = menus[n - 1].count;
        memcpy(items, menus[n - 1].items, (size_t)k * sizeof(items[0]));
        n--;
    } else {
        menus[n].title = "Options";
    }
    items[k++] = (ui_menu_item_t){UI_CMD_APP_HELP, "Help", 0};
    menus[n].items = items;
    menus[n].count = (uint8_t)k;
    bar.menus = menus;
    bar.count = (uint8_t)(n + 1);
    return &bar;
}

static const ui_menubar_t *with_edit(ui_form_t *f)
{
    static ui_menu_t menus[9];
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
    int count = EDIT_ITEMS;
    if (hal_keypad() == HAL_KEYPAD_PHONE) { /* no pen: no keyboard to tap, no strokes to show */
        count = 0;
        for (int k = 0; k < EDIT_ITEMS; k++) {
            if (items[k].id != UI_CMD_KEYBOARD && items[k].id != UI_CMD_HELP) {
                items[count++] = items[k];
            }
        }
    }
    menus[at] = (ui_menu_t){"Edit", items, (uint8_t)count};
    n++;
    ui_widget_t *fw = focused_field(f);
    if (fw && ((ui_field_t *)fw->data)->rich && ((ui_field_t *)fw->data)->editable) {
        static ui_menu_item_t fitems[FORMAT_ITEMS]; /* the app's letters win here too */
        memcpy(fitems, k_format_items, sizeof(fitems));
        for (int k = 0; k < FORMAT_ITEMS; k++) {
            for (int i = 0; i < n && fitems[k].shortcut; i++) {
                for (int j = 0; j < menus[i].count; j++) {
                    char sc = menus[i].items[j].shortcut;
                    if (menus[i].items[j].label && menus[i].items[j].id != fitems[k].id &&
                        (sc | 0x20) == (fitems[k].shortcut | 0x20)) {
                        fitems[k].shortcut = 0;
                        break;
                    }
                }
            }
        }
        memmove(&menus[at + 2], &menus[at + 1], sizeof(menus[0]) * (size_t)(n - at - 1));
        menus[at + 1] = (ui_menu_t){"Format", fitems, FORMAT_ITEMS};
        n++;
    }
    bar.menus = menus;
    bar.count = (uint8_t)n;
    return &bar;
}

static const ui_rec_hooks_t *s_rec; /* the macro recorder's hooks (os/macro.c) */

void ui_set_rec_hooks(const ui_rec_hooks_t *h)
{
    s_rec = h;
}

const ui_rec_hooks_t *ui_rec_hooks(void)
{
    return s_rec;
}

/* The menu title and label of command `cmd` in f's menus. */
static bool menu_labels(ui_form_t *f, uint16_t cmd, const char **menu, const char **item)
{
    const ui_menubar_t *mb = ui_form_menus(f);
    for (int i = 0; mb && i < mb->count; i++) {
        const ui_menu_t *m = &mb->menus[i];
        for (int k = 0; k < m->count; k++) {
            if (m->items[k].id == cmd && m->items[k].label) {
                *menu = m->title;
                *item = m->items[k].label;
                return true;
            }
        }
    }
    for (int k = 0; k < ui_edit_menu.count; k++) { /* letters work without the menu too */
        if (ui_edit_menu.items[k].id == cmd && ui_edit_menu.items[k].label) {
            *menu = ui_edit_menu.title;
            *item = ui_edit_menu.items[k].label;
            return true;
        }
    }
    return false;
}

static void run(ui_form_t *f, uint16_t cmd)
{
    const char *m, *it;
    if (cmd && s_rec && s_rec->menu && menu_labels(f, cmd, &m, &it)) {
        s_rec->menu(f, m, it);
    }
    if (cmd == UI_CMD_APP_HELP && s_help) {
        s_help->show();
        return;
    }
    if (!cmd || ui_edit_command(f, cmd)) {
        return;
    }
    evt_post_ctl(EVT_MENU, cmd, 0);
}

void ui_form_menu(ui_form_t *f)
{
    const ui_menubar_t *mb = ui_form_menus(f);
    if (mb) {
        if (s_rec && s_rec->modal) {
            s_rec->modal(UI_REC_MENU, true);
        }
        uint16_t cmd = ui_menu_run(mb, &f->last_menu);
        if (s_rec && s_rec->modal) {
            s_rec->modal(UI_REC_MENU, false);
        }
        run(f, cmd);
    }
}

bool ui_form_menu_find(ui_form_t *f, const char *menu, const char *item, uint16_t *cmd)
{
    const ui_menubar_t *mb = ui_form_menus(f);
    for (int i = 0; mb && i < mb->count; i++) {
        const ui_menu_t *m = &mb->menus[i];
        if (!m->title || strcmp(m->title, menu) != 0) {
            continue;
        }
        for (int k = 0; k < m->count; k++) {
            if (m->items[k].label && !strcmp(m->items[k].label, item)) {
                *cmd = m->items[k].id;
                return true;
            }
        }
    }
    if (!strcmp(menu, ui_edit_menu.title) && focused_field(f)) {
        for (int k = 0; k < ui_edit_menu.count; k++) {
            if (ui_edit_menu.items[k].label && !strcmp(ui_edit_menu.items[k].label, item)) {
                *cmd = ui_edit_menu.items[k].id;
                return true;
            }
        }
    }
    return false;
}

void ui_form_menu_do(ui_form_t *f, uint16_t cmd)
{
    run(f, cmd);
}

bool ui_form_command(ui_form_t *f, unsigned letter)
{
    if (letter == ' ') { /* Ctrl+Space: kana or Latin letters */
        if (ui_silk_kana()) {
            ui_silk_next_alphabet(true);
        }
        return true;
    }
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
