/*
 * form.c — widget drawing and pen tracking. Modal UI (popup lists, menus, alerts) lives
 * in modal.c.
 */
#include "ui/form.h"
#include "ui/keyspots.h"
#include "ui/form_more.h"
#include "ui/rich.h"
#include "ui/fieldmarks.h"
#include "ui/wordkeys.h"
#include "ui/fieldrich.h"
#include "ui/textcmp.h"
#include "ui/kana.h"
#include "ui/silk.h"
#include "ui/stroke.h"
#include "ui/utf8.h"
#include "os/keypad.h"
#include "os/tr.h"
#include "os/sounds.h"
#include "os/jpeg.h" /* gray_scale, jpeg_dither, for pictures */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/os.h"
#include "os/dt.h"
#include "os/shortcuts.h"
#include "os/kanji.h"
#include "os/words.h"

#define BUTTON_RADIUS   3
#define CHECK_BOX       12
#define BIG_CHECK_BOX   15 /* with Larger buttons (ui/theme.h) */
#define CHECK_GAP       5
#define POPUP_ARROW_W   7
#define SCROLL_ARROW_H  9
#define REPEAT_FIRST    400 /* ms before a held control starts repeating */
#define REPEAT_NEXT     100
#define SLIDER_THUMB_W  9
#define STEPPER_ARROW_W 11
#define TAB_PAD         12
#define SWITCH_W        22
#define SEGMENT_W       6 /* segmented progress: block and gap */
#define SEGMENT_GAP     2

/* Scroll bar parts (track_part). */
enum { PART_NONE, PART_UP, PART_DOWN, PART_PAGE_UP, PART_PAGE_DOWN, PART_THUMB };
/* List arrow parts. */
#define LIST_ARROW_UP   UI_LIST_ARROW_UP
#define LIST_ARROW_DOWN UI_LIST_ARROW_DOWN
#define PDA_LIST_CUT    96 /* a two-column row's left part, cut to fit */

static const ui_font_t *wfont(const ui_widget_t *w)
{
    if (w->font) {
        return w->font;
    }
    /* What people read grows with Large text: multi-line fields and plain text lists. */
    bool reading = (w->kind == UI_FIELD && w->data && ((const ui_field_t *)w->data)->multiline) ||
                   (w->kind == UI_LIST && !(w->style & (UI_S_LIST_GRID | UI_S_LIST_OUTLINE)));
    return reading ? ui_font_body() : &ui_font_std;
}

static inline bool visible(const ui_widget_t *w)
{
    return !(w->flags & UI_F_HIDDEN);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ---- Field layout ---------------------------------------------------------------------- */

#define FIELD_MAX_LINES 512

static uint16_t s_ls[FIELD_MAX_LINES + 1]; /* line start offsets, then len */
static int s_nls;
static const char *s_lbase;

static void layout_line(void *ctx, const char *start, int len)
{
    (void)ctx;
    (void)len;
    if (s_nls < FIELD_MAX_LINES) {
        s_ls[s_nls++] = (uint16_t)(start - s_lbase);
    }
}

/* Where a field's text goes: inside its frame when boxed. */
#define SEARCH_L 18 /* a search field's magnifier */
#define SEARCH_R 16 /* and its clear button */

static ui_rect_t field_area(const ui_widget_t *w)
{
    if (w->style == UI_S_FIELD_SEARCH) {
        return ui_rect(w->r.x + SEARCH_L, w->r.y + 2, w->r.w - SEARCH_L - SEARCH_R, w->r.h - 4);
    }
    if (w->style == UI_S_FIELD_COMBO) {
        return ui_rect(w->r.x + 3, w->r.y + 2, w->r.w - 6 - UI_MORE_COMBO_W, w->r.h - 4);
    }
    if (w->style == UI_S_FIELD_VIEW) { /* its scroll bar inside the frame, at the right */
        int l = ui_left_handed() ? UI_PANE_BAR_W + 1 : 0; /* or the left */
        return ui_rect(w->r.x + 3 + l, w->r.y + 2, w->r.w - 5 - UI_PANE_BAR_W, w->r.h - 4);
    }
    if (w->style != UI_S_FIELD_BOXED && w->style != UI_S_FIELD_SUGGEST) {
        return w->r;
    }
    return ui_rect(w->r.x + 3, w->r.y + 2, w->r.w - 6, w->r.h - 4);
}

/* UI_S_FIELD_SUGGEST: the first choice that starts with what is typed (case and accents
 * ignored: "zur" suggests "Zürich") and is longer, or NULL. *covered (may be NULL) gets the
 * bytes of the choice the typing stands for. */
static const char *field_suggestion_n(const ui_widget_t *w, int *covered)
{
    const ui_field_t *fd = w->data;
    if (w->style != UI_S_FIELD_SUGGEST || !fd->choices || fd->len == 0 || fd->cursor != fd->len) {
        return NULL;
    }
    for (int i = 0; i < fd->nchoices; i++) {
        const char *c = fd->choices[i];
        int k;
        if (ui_str_starts(c, fd->buf, &k) && c[k]) {
            if (covered) {
                *covered = k;
            }
            return c;
        }
    }
    return NULL;
}

static const char *field_suggestion(const ui_widget_t *w)
{
    return field_suggestion_n(w, NULL);
}

const char *ui_field_suggestion(const ui_widget_t *w)
{
    return field_suggestion_n(w, NULL);
}

static void field_set_suggestion(ui_widget_t *w, const char *c)
{
    ui_field_t *fd = w->data;
    size_t n = strlen(c);
    n = n < (size_t)fd->cap - 1u ? n : (size_t)utf8_clip(c, (int)fd->cap - 1);
    memcpy(fd->buf, c, n);
    fd->buf[n] = '\0';
    fd->len = fd->cursor = (uint16_t)n;
}

/* ---- Word suggestions and spelling correction (os/words.c, docs/words.md) ---- */

static void draw_widget(ui_form_t *f, ui_widget_t *w, bool pressed);
static void sync_field_scroll(ui_form_t *f, ui_widget_t *w);

static bool kana_on(const ui_field_t *fd);
static const char *kana_suggestion(const ui_field_t *fd, int *start);
static void kana_suggestion_taken(const ui_field_t *fd);
static bool field_marked(const ui_field_t *fd, bool focused, int *a, int *b);

/* Whether the field gets them at all. */
static bool words_field(const ui_widget_t *w)
{
    const ui_field_t *fd = w->data;
    return w->kind == UI_FIELD && fd->editable && !fd->secret && !fd->numeric && !fd->no_words &&
           w->style != UI_S_FIELD_SUGGEST && w->style != UI_S_FIELD_SEARCH &&
           w->style != UI_S_FIELD_VIEW && w->style != UI_S_FIELD_COMBO;
}

static bool word_cp(uint32_t cp)
{
    return utf8_is_letter(cp) || cp == '\'' || cp == 0x2019;
}

/* Characters that make the text around them not a word: codes, addresses, links. */
static bool word_breaker(uint32_t cp)
{
    return (cp >= '0' && cp <= '9') || cp == '@' || cp == '/' || cp == ':' || cp == '_' ||
           cp == '\\' || cp == '#' || cp == '&' || cp == '=';
}

/* The word ending at byte p: its start into *start and its length in bytes, or 0 if
 * there is none or it is not a word these features touch (it holds or follows a digit,
 * '@', '/' ...; it is written in capitals). *letters gets how many letters it has. */
static int word_before(const ui_field_t *fd, int p, int *start, int *letters)
{
    int s = p;
    while (s > 0) {
        int q = utf8_prev(fd->buf, s), l;
        uint32_t cp = utf8_decode(fd->buf + q, s - q, &l);
        if (word_cp(cp)) {
            s = q;
            continue;
        }
        if (word_breaker(cp) || cp == '.') {
            return 0; /* "a.b", "x@y", "3rd" */
        }
        break;
    }
    while (s < p && (fd->buf[s] == '\'' || (unsigned char)fd->buf[s] == 0xE2)) {
        s = utf8_next(fd->buf, s, p); /* quotes before the word */
    }
    int n = 0, up = 0;
    for (int i = s; i < p;) {
        int l;
        uint32_t cp = utf8_decode(fd->buf + i, p - i, &l);
        i += l > 0 ? l : 1;
        if (utf8_is_letter(cp)) {
            n++;
            up += utf8_lower(cp) != cp;
        }
    }
    if (n == 0 || (n >= 2 && up == n)) {
        return 0;
    }
    if (p < fd->len) { /* what follows must not make it part of something else */
        int l;
        uint32_t cp = utf8_decode(fd->buf + p, fd->len - p, &l);
        if (word_cp(cp) || word_breaker(cp)) {
            return 0;
        }
    }
    *start = s;
    *letters = n;
    return p - s;
}

static struct {
    const ui_field_t *fd;
    char word[WORDS_MAX];
    char sug[WORDS_MAX]; /* "" for none */
} s_wsug;

/* The word suggestion for the focused field w: the whole word (in the typed case), the
 * typed part's start into *start and the bytes of the suggestion it stands for into
 * *covered; NULL if none. Only with the cursor at the end of its line (the rest is drawn
 * after it) and no selection. */
static const char *word_suggestion(const ui_widget_t *w, int *start, int *covered)
{
    const ui_field_t *fd = w->data;
    if (!words_field(w) || !(words_settings() & WORDS_SUGGEST) || fd->sel_start != fd->sel_end ||
        fd->cursor > fd->len || (fd->cursor < fd->len && fd->buf[fd->cursor] != '\n')) {
        return NULL;
    }
    if (kana_on(fd)) { /* Japanese: a word of the kanji dictionary, all of it shown */
        *covered = 0;
        return kana_suggestion(fd, start);
    }
    int s, letters, n = word_before(fd, fd->cursor, &s, &letters);
    if (n <= 0 || letters < 2 || n >= WORDS_MAX) {
        return NULL;
    }
    if (s_wsug.fd != fd || strncmp(s_wsug.word, fd->buf + s, (size_t)n) != 0 ||
        s_wsug.word[n] != '\0') {
        s_wsug.fd = fd;
        memcpy(s_wsug.word, fd->buf + s, (size_t)n);
        s_wsug.word[n] = '\0';
        if (!words_complete(s_wsug.word, n, s_wsug.sug, sizeof(s_wsug.sug))) {
            s_wsug.sug[0] = '\0';
        }
    }
    int k;
    if (!s_wsug.sug[0] || !ui_str_starts(s_wsug.sug, s_wsug.word, &k) || !s_wsug.sug[k]) {
        return NULL;
    }
    *start = s;
    *covered = k;
    return s_wsug.sug;
}

/* Replaces bytes [a, b) of fd's text with s (n bytes); false if it would not fit. */
static bool field_replace(ui_field_t *fd, int a, int b, const char *s, int n)
{
    if (fd->len - (b - a) + n >= fd->cap) {
        return false;
    }
    memmove(fd->buf + a + n, fd->buf + b, (size_t)(fd->len - b + 1));
    memcpy(fd->buf + a, s, (size_t)n);
    fd->len = (uint16_t)(fd->len - (b - a) + n);
    if (fd->cursor >= b) {
        fd->cursor = (uint16_t)(fd->cursor + n - (b - a));
    } else if (fd->cursor > a) {
        fd->cursor = (uint16_t)(a + n);
    }
    fd->sel_start = fd->sel_end = 0;
    return true;
}

/* Takes the word suggestion of w (→ or a tap on it). */
static bool take_word_suggestion(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    int s, cov;
    const char *sug = word_suggestion(w, &s, &cov);
    if (!sug) {
        return false;
    }
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, s, fd->cursor, sug, (int)strlen(sug));
    ui_undo_done(fd);
    ui_undo_break();
    if (ok && kana_on(fd)) {
        kana_suggestion_taken(fd);
    }
    if (ok) {
        draw_widget(f, w, false);
        sync_field_scroll(f, w);
        evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
    }
    return ok;
}

/* The last correction, while Backspace right after it can still take it back. */
static struct {
    const ui_field_t *fd;
    uint16_t start, end; /* the corrected word and the character that ended it */
    char typed[WORDS_MAX], fixed[SHORTCUT_TEXT_MAX];
    bool shortcut;       /* it was a text shortcut (os/shortcuts.h) */
    uint16_t kept;       /* one put back: not expanded where it stands (its end; 0: none) */
} s_fix;

static bool word_ender(unsigned ch)
{
    return ch == ' ' || ch == '\n' || ch == '.' || ch == ',' || ch == ';' || ch == '!' ||
           ch == '?' || ch == ')' || ch == '"' || ch == 0x201D || ch == 0xA0;
}

/* The same for a text shortcut: the code before the cursor becomes its text. */
static bool shortcut_ended(ui_widget_t *w, unsigned ch)
{
    ui_field_t *fd = w->data;
    int p = fd->cursor, s = p;
    if (!word_ender(ch) || !fd->editable || fd->secret || fd->numeric || fd->no_words ||
        fd->sel_start != fd->sel_end || (s_fix.kept && s_fix.fd == fd && s_fix.kept == p)) {
        return false;
    }
    while (s > 0) { /* letters and digits, from the start, a space or a bracket */
        int q = utf8_prev(fd->buf, s), l;
        uint32_t cp = utf8_decode(fd->buf + q, s - q, &l);
        if (!utf8_is_letter(cp) && !(cp >= '0' && cp <= '9')) {
            if (cp != ' ' && cp != '\n' && cp != '(' && cp != '"') {
                return false;
            }
            break;
        }
        s = q;
    }
    char text[SHORTCUT_TEXT_MAX];
    int n = p - s;
    if (n < 2 || n >= SHORTCUT_CODE_MAX) {
        return false;
    }
    words_ready();
    int m = shortcuts_expand(fd->buf + s, n, text, sizeof(text));
    if (m <= 0) {
        return false;
    }
    for (int i = 0; i < m && !fd->multiline; i++) {
        text[i] = text[i] == '\n' ? ' ' : text[i];
    }
    memcpy(s_fix.typed, fd->buf + s, (size_t)n);
    s_fix.typed[n] = '\0';
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, s, p, text, m);
    ui_undo_done(fd);
    ui_undo_break();
    if (!ok) {
        return false;
    }
    s_fix.fd = fd;
    s_fix.start = (uint16_t)s;
    memcpy(s_fix.fixed, text, (size_t)m + 1);
    s_fix.shortcut = true;
    s_fix.kept = 0;
    return true;
}

/* ch is about to be typed into w at the cursor: if it ends a word, the word is corrected
 * or learnt. Returns true if the word was changed. */
static bool word_ended(ui_widget_t *w, unsigned ch)
{
    ui_field_t *fd = w->data;
    unsigned set = words_settings();
    if (shortcut_ended(w, ch)) {
        return true;
    }
    if (!word_ender(ch) || !words_field(w) || fd->sel_start != fd->sel_end ||
        !(set & (WORDS_SUGGEST | WORDS_CORRECT))) {
        return false;
    }
    int s, letters, n = word_before(fd, fd->cursor, &s, &letters);
    if (n <= 0 || n >= WORDS_MAX || letters < 2) {
        return false;
    }
    char typed[WORDS_MAX], fixed[WORDS_MAX];
    memcpy(typed, fd->buf + s, (size_t)n);
    typed[n] = '\0';
    if (words_known(typed, n)) {
        return false;
    }
    int m = set & WORDS_CORRECT ? words_correct(typed, n, fixed, sizeof(fixed)) : 0;
    if (m <= 0) {
        words_learn(typed, n, false); /* the second time, one of the user's words */
        return false;
    }
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, s, fd->cursor, fixed, m);
    ui_undo_done(fd);
    ui_undo_break();
    if (!ok) {
        return false;
    }
    s_fix.fd = fd;
    s_fix.start = (uint16_t)s;
    memcpy(s_fix.typed, typed, (size_t)n + 1);
    memcpy(s_fix.fixed, fixed, (size_t)m + 1);
    s_fix.shortcut = false;
    s_fix.kept = 0;
    return true;
}

/* Backspace right after a correction: the typed word back (without what ended it), and
 * never corrected again. */
static bool unfix_word(ui_field_t *fd)
{
    int fl = (int)strlen(s_fix.fixed);
    if (s_fix.fd != fd || fd->cursor != s_fix.end || fd->sel_start != fd->sel_end ||
        s_fix.start + fl > fd->len || memcmp(fd->buf + s_fix.start, s_fix.fixed, (size_t)fl)) {
        return false;
    }
    s_fix.fd = NULL;
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, s_fix.start, s_fix.end, s_fix.typed, (int)strlen(s_fix.typed));
    ui_undo_done(fd);
    ui_undo_break();
    if (ok && s_fix.shortcut) {
        s_fix.fd = fd; /* ending it again leaves it as it is */
        s_fix.kept = fd->cursor;
        s_fix.fixed[0] = '\0';
        s_fix.end = 0;
    } else if (ok) {
        words_learn(s_fix.typed, -1, true);
    }
    return ok;
}

int ui_field_word_before(char *out, int cap)
{
    ui_form_t *f = ui_form_active();
    ui_widget_t *w = f && f->focus ? ui_form_get(f, f->focus) : NULL;
    if (!w || w->kind != UI_FIELD || !words_field(w)) {
        return 0;
    }
    ui_field_t *fd = w->data;
    fd->len = (uint16_t)strlen(fd->buf);
    int s, letters, n = fd->cursor <= fd->len ? word_before(fd, fd->cursor, &s, &letters) : 0;
    if (n <= 0 || n >= cap) {
        return 0;
    }
    memcpy(out, fd->buf + s, (size_t)n);
    out[n] = '\0';
    return n;
}

/* A search field's frame, magnifier and (with text) clear button. */
static void draw_search_frame(const ui_widget_t *w, bool has_text)
{
    ui_color_t fc = ui_role(UI_ROLE_FRAME);
    ui_draw_round_rect(w->r, 4, fc);
    int cx = w->r.x + 8, cy = w->r.y + w->r.h / 2 - 1;
    ui_draw_circle(cx, cy, 4, fc);
    ui_draw_circle(cx, cy, 3, fc);
    for (int d = 0; d < 4; d++) { /* the handle */
        ui_fb_fill_rect(cx + 3 + d, cy + 3 + d, 2, 2, fc);
    }
    if (has_text) {
        int bx = w->r.x + w->r.w - SEARCH_R / 2 - 1, by = w->r.y + w->r.h / 2;
        ui_fill_circle(bx, by, 6, ui_role(UI_ROLE_FRAME));
        ui_color_t bg = ui_role(UI_ROLE_FORM_BG);
        for (int d = -2; d <= 2; d++) {
            ui_fb_set_pixel(bx + d, by + d, bg);
            ui_fb_set_pixel(bx + d, by - d, bg);
            ui_fb_set_pixel(bx + d + 1, by + d, bg);
            ui_fb_set_pixel(bx + d + 1, by - d, bg);
        }
    }
}

/* Breaks the field into lines (into s_ls). Returns the line count (>= 1). */
static int field_layout(const ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    fd->len = (uint16_t)strlen(fd->buf);
    s_nls = 0;
    s_lbase = fd->buf;
    if (fd->multiline) {
        ui_text_wrap(wfont(w), fd->buf, field_area(w).w - 2, layout_line, NULL);
        if (fd->len > 0 && fd->buf[fd->len - 1] == '\n' && s_nls < FIELD_MAX_LINES) {
            s_ls[s_nls++] = fd->len;
        }
    }
    if (s_nls == 0) {
        s_ls[s_nls++] = 0;
    }
    s_ls[s_nls] = fd->len;
    return s_nls;
}

int ui_field_line_count(const ui_widget_t *w)
{
    return field_layout(w);
}

static int field_visible_lines(const ui_widget_t *w)
{
    const ui_field_t *fd = w->data;
    int n = fd->multiline ? field_area(w).h / wfont(w)->line_height : 1;
    return n > 0 ? n : 1;
}

/* Bytes of line i that are drawn (excludes the line break). Layout must be current. */
static int line_len(const ui_field_t *fd, int i)
{
    int start = s_ls[i], end = s_ls[i + 1];
    while (end > start && (fd->buf[end - 1] == '\n')) {
        end--;
    }
    return end - start;
}

static int cursor_line(const ui_field_t *fd, int n)
{
    int line = 0;
    for (int i = 0; i < n; i++) {
        if (s_ls[i] <= fd->cursor) {
            line = i;
        }
    }
    return line;
}

/* Keeps the cursor on screen and `top` in range. Layout must be current. */
static void field_scroll_to_cursor(ui_widget_t *w, int n)
{
    ui_field_t *fd = w->data;
    int vis = field_visible_lines(w);
    int cl = cursor_line(fd, n);
    if (cl < fd->top) {
        fd->top = (uint16_t)cl;
    } else if (cl >= fd->top + vis) {
        fd->top = (uint16_t)(cl - vis + 1);
    }
    int max_top = n > vis ? n - vis : 0;
    if (fd->top > max_top) {
        fd->top = (uint16_t)max_top;
    }
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void draw_widget(ui_form_t *f, ui_widget_t *w, bool pressed);

static void set_active(ui_form_t *f);

void ui_widget_draw(ui_form_t *f, ui_widget_t *w, bool pressed)
{
    if (f && hal_keypad() == HAL_KEYPAD_PHONE) {
        set_active(f); /* a dialog draws its form this way: the keys are for it now */
    }
    draw_widget(f, w, pressed);
}

static void gray_out(ui_rect_t r)
{
    ui_fb_fill_dither(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
}

typedef struct {
    const ui_widget_t *w;
    const ui_font_t *fn;
    ui_rect_t r;
    int y;
    ui_color_t c;
    const char *end; /* the text's end: a last line that leaves some out ends in "..." */
    const char *text; /* its start (ui_note_cut) */
} label_wrap_t;

/* x of a line `tw` pixels wide in r, by the label's alignment. */
static int label_x(const ui_widget_t *w, ui_rect_t r, int tw)
{
    if (w->flags & UI_F_RIGHT) {
        return r.x + r.w - tw;
    }
    if (w->flags & UI_F_CENTER) {
        return r.x + (r.w - tw) / 2;
    }
    return r.x;
}

static void label_line(void *ctx, const char *start, int len)
{
    label_wrap_t *a = ctx;
    int bottom = a->r.y + a->r.h;
    if (a->y + a->fn->height <= bottom) {
        bool last = a->y + a->fn->line_height + a->fn->height > bottom;
        const char *rest = start + len;
        while (rest < a->end && (*rest == ' ' || *rest == '\n')) {
            rest++;
        }
        if (last && rest < a->end) { /* more than fits: cut this line with "..." */
            ui_note_cut(a->text, (int)(a->end - a->text), a->r.x, a->r.y, a->r.w);
            int dots = ui_text_width(a->fn, "...");
            int n = len;
            while (n > 0 &&
                   (start[n - 1] == ' ' || ui_text_width_n(a->fn, start, n) + 1 + dots > a->r.w)) {
                n--;
            }
            int tw = ui_text_width_n(a->fn, start, n) + (n ? 1 : 0) + dots;
            int x = ui_text_draw_n(a->fn, label_x(a->w, a->r, tw), a->y, start, n, a->c);
            ui_text_draw(a->fn, x + (n ? 1 : 0), a->y, "...", a->c);
        } else {
            int tw = ui_text_width_n(a->fn, start, len);
            ui_text_draw_n(a->fn, label_x(a->w, a->r, tw), a->y, start, len, a->c);
        }
    }
    a->y += a->fn->line_height;
}

static void draw_label(ui_widget_t *w)
{
    bool reversed = w->style & UI_S_LABEL_REVERSED, heading = w->style & UI_S_LABEL_HEADING;
    const ui_font_t *fn = heading && !w->font ? &ui_font_bold : wfont(w);
    if (w->style & UI_S_LABEL_SHAPE) { /* badge, rule, group box, digits */
        ui_more_label(w, fn);
        return;
    }
    ui_color_t bg = ui_role(reversed ? UI_ROLE_TITLE_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(reversed ? UI_ROLE_TITLE_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_rect_t r = w->r;
    if (reversed) { /* text clear of the bar's ends */
        r = ui_rect(r.x + 3, r.y, r.w - 6, r.h);
    }
    if (heading) {
        ui_fb_hline(w->r.x, w->r.y + w->r.h - 1, w->r.w,
                    ui_role(reversed ? UI_ROLE_TITLE_TEXT : UI_ROLE_FRAME));
        r.h--;
    }
    const char *t = tr_fixed(w->text ? w->text : "");
    if (w->style & UI_S_LABEL_WRAP) {
        label_wrap_t a = {w, fn, r, r.y + 1, fg, t + strlen(t), t};
        int lines = ui_text_wrap(fn, t, r.w, NULL, NULL);
        if (lines * fn->line_height > r.h + 2 && ui_font_fit(fn, t, 0) != fn) {
            fn = a.fn = &ui_font_small;
            lines = ui_text_wrap(fn, t, r.w, NULL, NULL);
        }
        int text_h = lines * fn->line_height;
        if (text_h < r.h) { /* a short text sits in the middle, as one line does */
            a.y = r.y + (r.h - text_h) / 2;
        }
        ui_text_wrap(fn, t, r.w, label_line, &a);
        return;
    }
    fn = ui_font_fit(fn, t, r.w);
    int tw = ui_text_width(fn, t);
    int ty = ui_text_center_y(fn, r.y, r.h);
    if ((w->style & UI_S_LABEL_MIDDLE) && tw > r.w) { /* "The start...the end" */
        int dots = ui_text_width(fn, "..."), half = (r.w - dots - 2) / 2;
        int len = (int)strlen(t), tail = len;
        while (tail > 0 && ui_text_width(fn, t + tail - 1) <= half) {
            tail--;
        }
        int head = ui_text_fit(fn, t, r.w - dots - 2 - ui_text_width(fn, t + tail));
        head = head > tail ? tail : head;
        int x = ui_text_draw_n(fn, r.x, ty, t, head, fg);
        x = ui_text_draw(fn, x + 1, ty, "...", fg);
        ui_text_draw(fn, x + 1, ty, t + tail, fg);
        return;
    }
    ui_text_draw_trunc(fn, label_x(w, r, tw < r.w ? tw : r.w), ty, t, r.w, fg);
}

/* A repeat button drawn as a bare arrow (UI_S_REPEAT_*). */
static void draw_arrow_button(ui_widget_t *w, bool pressed)
{
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    bool vert = w->style == UI_S_REPEAT_UP || w->style == UI_S_REPEAT_DOWN;
    int across = vert ? w->r.w - 2 : w->r.h - 2, along = vert ? w->r.h - 2 : w->r.w - 2;
    int aw = across < 2 * along - 1 ? across : 2 * along - 1; /* the base, odd */
    aw = aw > 15 ? 15 : aw;
    aw -= (aw & 1) ? 0 : 1;
    aw = aw < 3 ? 3 : aw;
    int depth = (aw + 1) / 2;
    int x = w->r.x + (w->r.w - (vert ? aw : depth)) / 2;
    int y = w->r.y + (w->r.h - (vert ? depth : aw)) / 2;
    switch (w->style) {
    case UI_S_REPEAT_UP:
        ui_draw_arrow_up(x, y, aw, fg);
        break;
    case UI_S_REPEAT_DOWN:
        ui_draw_arrow_down(x, y, aw, fg);
        break;
    case UI_S_REPEAT_LEFT:
        ui_draw_arrow_left(x, y, aw, fg);
        break;
    default:
        ui_draw_arrow_right(x, y, aw, fg);
        break;
    }
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

/* An icon button's picture and text (UI_S_BUTTON_ICON): the icon alone, centred; the text
 * under it if there is room, otherwise beside it. */
static void draw_icon_content(ui_widget_t *w, ui_rect_t in, ui_color_t fg)
{
    const ui_bitmap_t *b = w->data;
    const ui_font_t *fn = wfont(w);
    const char *t = tr_fixed(w->text ? w->text : "");
    int bw = b && b->bits ? (b->w < in.w ? b->w : in.w) : 0;
    int bh = b && b->bits ? (b->h < in.h ? b->h : in.h) : 0;
    if (!*t) {
        if (bw) {
            ui_fb_bitmap(in.x + (in.w - bw) / 2, in.y + (in.h - bh) / 2, b->bits, bw, bh, b->stride,
                         fg);
        }
        return;
    }
    if (bh + fn->height + 3 <= in.h - 2) { /* above the text */
        int top = in.y + (in.h - bh - fn->height - 2) / 2;
        if (bw) {
            ui_fb_bitmap(in.x + (in.w - bw) / 2, top, b->bits, bw, bh, b->stride, fg);
        }
        int tw = ui_text_width(fn, t);
        ui_text_draw_trunc(fn, in.x + (tw < in.w ? (in.w - tw) / 2 : 0), top + bh + 2, t, in.w, fg);
        return;
    }
    int tw = ui_text_width(fn, t), gap = bw ? 4 : 0;
    int x = in.x + (in.w - bw - gap - tw) / 2;
    x = x < in.x ? in.x : x;
    if (bw) {
        ui_fb_bitmap(x, in.y + (in.h - bh) / 2, b->bits, bw, bh, b->stride, fg);
    }
    ui_text_draw_trunc(fn, x + bw + gap, ui_text_center_y(fn, in.y, in.h), t,
                       in.x + in.w - x - bw - gap, fg);
}

static void draw_button(ui_widget_t *w, bool pressed)
{
    if (w->kind == UI_BUTTON && w->style == UI_S_BUTTON_HOLD) {
        ui_more_hold(w, 0); /* held: pen_down and the ticks fill it */
        return;
    }
    if (w->kind == UI_REPEAT && w->style >= UI_S_REPEAT_UP && w->style <= UI_S_REPEAT_RIGHT) {
        draw_arrow_button(w, pressed);
        return;
    }
    int style = w->kind == UI_BUTTON ? w->style : 0;
    int radius = style == UI_S_BUTTON_SQUARE ? 0 : style == UI_S_BUTTON_SMALL ? 2 : BUTTON_RADIUS;
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(w->r, radius, bg);
    if (!(w->flags & UI_F_NOFRAME)) {
        ui_draw_round_rect(w->r, radius, ui_role(UI_ROLE_FRAME));
        if (style == UI_S_BUTTON_DEFAULT) { /* a second ring inside: the thick frame */
            ui_rect_t r2 = {(int16_t)(w->r.x + 1), (int16_t)(w->r.y + 1), (int16_t)(w->r.w - 2),
                            (int16_t)(w->r.h - 2)};
            ui_draw_round_rect(r2, radius > 0 ? radius - 1 : 0, ui_role(UI_ROLE_FRAME));
        }
    }
    ui_rect_t in = {w->r.x + 2, w->r.y, w->r.w - 4, w->r.h};
    if (style == UI_S_BUTTON_ICON) {
        draw_icon_content(w, in, fg);
    } else {
        const ui_font_t *fn = style == UI_S_BUTTON_SMALL && !w->font ? &ui_font_small : wfont(w);
        ui_draw_text_centered(fn, in, w->text ? w->text : "", fg);
    }
    if (w->flags & UI_F_DISABLED) {
        gray_out(in);
    }
}

/* A segment's neighbours: whether another segment of its group is to its left / right on
 * the same row (its outer ends are rounded). */
static void segment_ends(ui_form_t *f, const ui_widget_t *w, bool *left, bool *right)
{
    *left = *right = false;
    for (int i = 0; f && i < f->count; i++) {
        const ui_widget_t *o = &f->widgets[i];
        if (o == w || o->kind != UI_PUSH || o->style != UI_S_PUSH_SEGMENT || o->group != w->group ||
            o->r.y != w->r.y || !visible(o)) {
            continue;
        }
        *left = *left || o->r.x < w->r.x;
        *right = *right || o->r.x > w->r.x;
    }
}

static void draw_push(ui_form_t *f, ui_widget_t *w, bool pressed)
{
    bool lit = (w->flags & UI_F_ON) || pressed;
    ui_color_t bg = ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    if (w->style == UI_S_PUSH_SEGMENT) {
        bool left, right;
        segment_ends(f, w, &left, &right);
        ui_color_t out = ui_role(UI_ROLE_FORM_BG), fr = ui_role(UI_ROLE_FRAME);
        int x0 = w->r.x, x1 = w->r.x + w->r.w - 1, y0 = w->r.y, y1 = w->r.y + w->r.h - 1;
        for (int side = 0; side < 2; side++) {
            if (side == 0 ? left : right) {
                continue; /* joined to the next segment: square */
            }
            int x = side == 0 ? x0 : x1, in = side == 0 ? 1 : -1;
            ui_fb_set_pixel(x, y0, out);
            ui_fb_set_pixel(x, y0 + 1, out);
            ui_fb_set_pixel(x + in, y0, out);
            ui_fb_set_pixel(x, y1, out);
            ui_fb_set_pixel(x, y1 - 1, out);
            ui_fb_set_pixel(x + in, y1, out);
            ui_fb_set_pixel(x + in, y0 + 1, fr);
            ui_fb_set_pixel(x + in, y1 - 1, fr);
        }
    }
    ui_rect_t in = {w->r.x + 1, w->r.y, w->r.w - 2, w->r.h};
    ui_draw_text_centered(wfont(w), in, w->text ? w->text : "", fg);
    if (w->flags & UI_F_DISABLED) {
        gray_out(in);
    }
}

static void draw_check(ui_widget_t *w, bool pressed)
{
    const ui_font_t *fn = wfont(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int cb = ui_big_taps() && !w->style ? BIG_CHECK_BOX : CHECK_BOX; /* Larger buttons */
    int bx = w->r.x, by = w->r.y + (w->r.h - cb) / 2, box_w = cb;
    bool on = w->flags & UI_F_ON;
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    if (w->style == UI_S_CHECK_RADIO) {
        int cx = bx + CHECK_BOX / 2, cy = by + CHECK_BOX / 2;
        if (pressed) {
            ui_fill_circle(cx, cy, CHECK_BOX / 2, ui_role(UI_ROLE_SELECT_BG));
        }
        ui_draw_circle(cx, cy, CHECK_BOX / 2, fr);
        if (on) {
            ui_fill_circle(cx, cy, 3, ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
        }
    } else if (w->style == UI_S_CHECK_SWITCH) {
        box_w = SWITCH_W;
        ui_rect_t t = ui_rect(bx, by, SWITCH_W, CHECK_BOX);
        bool dark = on != pressed; /* pressing shows the state it will take */
        ui_fill_round_rect(t, 4, ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
        ui_draw_round_rect(t, 4, fr);
        int kx = on ? bx + SWITCH_W - CHECK_BOX + 2 : bx + 2;
        ui_rect_t k = ui_rect(kx, by + 2, CHECK_BOX - 4, CHECK_BOX - 4);
        ui_fill_round_rect(k, 3, ui_role(UI_ROLE_FORM_BG));
        ui_draw_round_rect(k, 3, fr);
    } else {
        if (pressed) {
            ui_fb_fill_rect(bx, by, cb, cb, ui_role(UI_ROLE_SELECT_BG));
        }
        ui_draw_round_rect(ui_rect(bx, by, cb, cb), 1, fr);
        if (on) {
            ui_draw_check(bx + (cb - 8) / 2, by + (cb - 8) / 2,
                          ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
        }
    }
    if (w->text) {
        int tx = bx + box_w + CHECK_GAP;
        ui_text_draw_trunc(fn, tx, ui_text_center_y(fn, w->r.y, w->r.h), w->text,
                           w->r.x + w->r.w - tx, ui_role(UI_ROLE_TEXT));
    }
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

static void draw_popup(ui_widget_t *w, bool pressed)
{
    const ui_font_t *fn = wfont(w);
    if (w->style == UI_S_POPUP_BUTTON) { /* a rounded button, the arrow at its right end */
        ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
        ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        if (pressed) {
            ui_fill_round_rect(w->r, 3, ui_role(UI_ROLE_SELECT_BG));
        } else {
            ui_draw_round_rect(w->r, 3, ui_role(UI_ROLE_FRAME));
        }
        int ax = w->r.x + w->r.w - POPUP_ARROW_W - 4;
        ui_draw_arrow_down(ax, w->r.y + (w->r.h - (POPUP_ARROW_W + 1) / 2) / 2, POPUP_ARROW_W, fg);
        ui_text_draw_trunc(fn, w->r.x + 5, ui_text_center_y(fn, w->r.y, w->r.h),
                           w->text ? w->text : "", ax - w->r.x - 8, fg);
        return;
    }
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    int ay = w->r.y + (w->r.h - (POPUP_ARROW_W + 1) / 2) / 2;
    ui_draw_arrow_down(w->r.x + 1, ay, POPUP_ARROW_W, pressed ? fg : ui_role(UI_ROLE_FRAME));
    int tx = w->r.x + POPUP_ARROW_W + 5;
    ui_text_draw_trunc(fn, tx, ui_text_center_y(fn, w->r.y, w->r.h), w->text ? w->text : "",
                       w->r.x + w->r.w - tx, fg);
}

static void draw_scroll(ui_widget_t *w);

/* A text view's scroll bar (UI_S_FIELD_VIEW), set from its lines, in *sb. */
static ui_widget_t view_bar(ui_widget_t *w, ui_scroll_t *sb)
{
    ui_field_t *fd = w->data;
    int n = field_layout(w), vis = field_visible_lines(w);
    *sb = (ui_scroll_t){.value = (int16_t)fd->top,
                        .min = 0,
                        .max = (int16_t)(n > vis ? n - vis : 0),
                        .page = (int16_t)(vis > 1 ? vis - 1 : 1)};
    return (ui_widget_t){
        .kind = UI_SCROLL,
        .r = ui_rect(ui_left_handed() ? w->r.x + 1 : w->r.x + w->r.w - 1 - UI_PANE_BAR_W,
                     w->r.y + 1, UI_PANE_BAR_W, w->r.h - 2),
        .data = sb};
}

/* Marks (ui/fieldmarks.h) on row `line` of a field: its box drawn over "- [ ]", links
 * underlined. */
static void draw_marks(const ui_widget_t *w, int line, int ax, int y, int lh)
{
    const ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int ls = s_ls[line], ll = line_len(fd, line), ba, bb;
    const char *row = fd->buf + ls;
    int box = (ls == 0 || fd->buf[ls - 1] == '\n') ? ui_mark_box(fd->buf, fd->len, ls, &ba, &bb)
                                                    : UI_BOX_NONE;
    if (box && bb <= ls + ll) {
        int x0 = ax + (ba > ls ? 1 + ui_text_width_n(fn, row, ba - ls) : 0);
        int x1 = ax + 1 + ui_text_width_n(fn, row, bb - ls);
        int s = CHECK_BOX < lh - 2 ? CHECK_BOX : lh - 2;
        int by = y + (lh - s) / 2;
        ui_fb_fill_rect(x0, y, x1 - x0, lh - 1, ui_role(UI_ROLE_FORM_BG));
        ui_draw_round_rect(ui_rect(x0 + 1, by, s, s), 1, ui_role(UI_ROLE_FRAME));
        if (box == UI_BOX_TICKED) {
            ui_draw_check(x0 + 1 + (s - 8) / 2, by + (s - 8) / 2, ui_role(UI_ROLE_TEXT));
        }
    }
    int la, lb, from = ls;
    while (ui_mark_link_next(fd->buf, from, ls + ll, &la, &lb)) {
        int a0 = la + 2 > ls ? la + 2 : ls, a1 = lb - 2 < ls + ll ? lb - 2 : ls + ll;
        if (a1 > a0) {
            int x0 = ax + 1 + ui_text_width_n(fn, row, a0 - ls);
            int x1 = ax + 1 + ui_text_width_n(fn, row, a1 - ls);
            ui_fb_hline(x0, y + fn->ascent + 2, x1 - x0, ui_role(UI_ROLE_ACCENT));
        }
        from = lb;
    }
}

static void draw_field(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int lh = fn->line_height;
    int n = field_layout(w);
    if (fd->cursor > fd->len) {
        fd->cursor = fd->len;
    }
    bool view = w->style == UI_S_FIELD_VIEW;
    if (view) { /* read-only: the bar moves it, not a cursor */
        int vis = field_visible_lines(w), max_top = n > vis ? n - vis : 0;
        fd->top = (uint16_t)(fd->top > max_top ? max_top : fd->top);
    } else {
        field_scroll_to_cursor(w, n);
    }

    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, w->r);
    ui_fb_set_clip(&clip);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    bool boxed = w->style != 0;
    if (w->style == UI_S_FIELD_COMBO) {
        ui_more_combo_frame(w);
    } else if (w->style == UI_S_FIELD_SEARCH) {
        draw_search_frame(w, fd->len > 0);
    } else if (boxed) {
        ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    }
    ui_rect_t a = field_area(w);
    clip = ui_rect_intersect(clip, a);
    ui_fb_set_clip(&clip);

    int vis = field_visible_lines(w);
    int cl = cursor_line(fd, n);
    bool focused = f && f->focus == w->id && fd->editable;
    bool secret = fd->secret && !fd->multiline;
    if (fd->len == 0 && fd->hint && *fd->hint) {
        /* The hint: smaller than what is typed, gone at the first letter. (Grey by
         * dithering leaves small letters unreadable on a black-and-white panel.) */
        const ui_font_t *hf = &ui_font_small;
        ui_text_draw_trunc(hf, a.x + 2, a.y + (lh - hf->line_height + 1) / 2, fd->hint, a.w - 3,
                           ui_role(UI_ROLE_FIELD_TEXT));
    }
    static const char stars[] = "********************************";
    for (int i = 0; i < vis; i++) {
        int line = fd->top + i;
        int y = a.y + i * lh;
        if (!boxed && (fd->editable || fd->multiline)) {
            ui_draw_dotted_hline(a.x, y + lh - 1, a.w, ui_role(UI_ROLE_FIELD_LINE));
        }
        if (line >= n) {
            continue;
        }
        int k = fd->cursor - s_ls[line], cx;
        if (secret) { /* one '*' per character, never the text */
            int x = a.x + 1;
            const char *ls = fd->buf + s_ls[line];
            for (int left = utf8_count(ls, line_len(fd, line)); left > 0;
                 left -= (int)sizeof(stars) - 1) {
                int c = left < (int)sizeof(stars) - 1 ? left : (int)sizeof(stars) - 1;
                x = ui_text_draw_n(fn, x, y + 1, stars, c, ui_role(UI_ROLE_FIELD_TEXT));
            }
            if (focused && k > 0 && keypad_tapping()) { /* the letter being chosen shows */
                int sw = ui_text_width_n(fn, stars, 1), at = utf8_prev(fd->buf, fd->cursor);
                int sx = a.x + 1 + (utf8_count(ls, k) - 1) * sw;
                ui_fb_fill_rect(sx, y, a.x + a.w - sx, lh - 1, ui_role(UI_ROLE_FORM_BG));
                ui_text_draw_n(fn, sx, y + 1, fd->buf + at, fd->cursor - at,
                               ui_role(UI_ROLE_FIELD_TEXT));
            }
            k = k > 0 ? utf8_count(ls, k) : 0; /* characters before the cursor */
            cx = a.x + (k > 0 ? 1 + k * ui_text_width_n(fn, stars, 1) : 0);
        } else {
            const char *ls = fd->buf + s_ls[line];
            int ll = line_len(fd, line);
            ui_text_draw_n(fn, a.x + 1, y + 1, ls, ll, ui_role(UI_ROLE_FIELD_TEXT));
            if (fd->rich) { /* 2026-12-18: Markdown drawn as it reads, over the plain text */
                ui_rich_draw_line(fn, fd->buf, fd->len, s_ls[line], ll, a.x, y, lh,
                                  ui_role(UI_ROLE_FIELD_TEXT));
            }
            /* In the spacing column after the previous glyph. */
            cx = a.x + (k > 0 ? 1 + ui_text_width_n(fn, ls, k) : 0);
            int sa, sb;
            if (field_marked(fd, focused, &sa, &sb)) { /* the chosen part of this line, dark */
                int l0 = sa - s_ls[line], l1 = sb - s_ls[line];
                l0 = l0 < 0 ? 0 : l0;
                bool past_end = l1 > ll; /* it goes on to the next line */
                l1 = l1 > ll ? ll : l1;
                if (l0 < l1 || (past_end && l0 <= ll)) {
                    int x0 = a.x + (l0 ? 1 + ui_text_width_n(fn, ls, l0) : 0);
                    int x1 = past_end ? a.x + a.w : a.x + 2 + ui_text_width_n(fn, ls, l1);
                    ui_fb_fill_rect(x0, y, x1 - x0, lh, ui_role(UI_ROLE_SELECT_BG));
                    ui_text_draw_n(fn, a.x + 1 + (l0 ? ui_text_width_n(fn, ls, l0) : 0), y + 1,
                                   ls + l0, l1 - l0, ui_role(UI_ROLE_SELECT_TEXT));
                }
            }
        }
        if (fd->marks && !secret) {
            draw_marks(w, line, a.x, y, lh);
        }
        int typed = focused && !secret && line == cl ? ui_wordkeys_len(fd) : 0;
        if (typed) { /* a word still being typed on number keys */
            int from = fd->cursor - typed - s_ls[line];
            int x0 = a.x + (from > 0 ? 1 + ui_text_width_n(fn, fd->buf + s_ls[line], from) : 0);
            ui_fb_hline(x0, y + lh - 2, cx - x0, ui_role(UI_ROLE_FIELD_TEXT));
        }
        int cov = 0;
        const char *sug = focused && !secret && line == cl ? field_suggestion_n(w, &cov) : NULL;
        if (sug) { /* the rest of the choice, highlighted: Return or a tap takes it */
            const char *rest = sug + cov;
            int sw = ui_text_width(fn, rest);
            ui_fb_fill_rect(cx + 1, y, sw + 1, lh, ui_role(UI_ROLE_SELECT_BG));
            ui_text_draw(fn, cx + 1, y + 1, rest, ui_role(UI_ROLE_SELECT_TEXT));
        }
        int ws;
        const char *word = focused && !secret && line == cl ? word_suggestion(w, &ws, &cov) : NULL;
        if (word) { /* the rest of the likeliest word, highlighted: → or a tap takes it */
            const char *rest = word + cov;
            int sw = ui_text_width(fn, rest);
            ui_fb_fill_rect(cx + 1, y, sw + 1, lh, ui_role(UI_ROLE_SELECT_BG));
            ui_text_draw(fn, cx + 1, y + 1, rest, ui_role(UI_ROLE_SELECT_TEXT));
        }
        int s0, s1;
        if (focused && line == cl && !ui_field_selection(fd, &s0, &s1)) {
            ui_fb_vline(cx, y + 1, fn->height - 1, ui_role(UI_ROLE_CURSOR));
        }
    }
    ui_fb_set_clip(&old);
    if (view) {
        ui_scroll_t sb;
        ui_widget_t bar = view_bar(w, &sb);
        draw_scroll(&bar);
    }
}

static void scroll_geometry(const ui_widget_t *w, int *ty, int *th, int *thumb_y, int *thumb_h)
{
    const ui_scroll_t *s = w->data;
    *ty = w->r.y + SCROLL_ARROW_H;
    *th = w->r.h - 2 * SCROLL_ARROW_H;
    int range = s->max - s->min;
    if (range <= 0 || *th <= 0) {
        *thumb_y = *ty;
        *thumb_h = 0;
        return;
    }
    int page = s->page > 0 ? s->page : 1;
    int h = *th * page / (range + page);
    if (h < 6) {
        h = 6;
    }
    if (h > *th) {
        h = *th;
    }
    *thumb_h = h;
    *thumb_y = *ty + (*th - h) * (s->value - s->min) / range;
}

static void draw_scroll(ui_widget_t *w)
{
    const ui_scroll_t *s = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (s->max <= s->min) {
        return; /* nothing to scroll: hidden, like the classic devices */
    }
    int ax = w->r.x + (w->r.w - 7) / 2;
    if (w->style == UI_S_SCROLL_ARROWS) { /* the two arrows, one over the other */
        int half = w->r.h / 2;
        for (int i = 0; i < 2; i++) {
            bool can = i ? s->value < s->max : s->value > s->min;
            int y = w->r.y + i * half + (half - 4) / 2 + (i ? -1 : 1);
            ui_color_t c = ui_role(can ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK);
            if (i) {
                ui_draw_arrow_down(ax, y, 7, c);
            } else {
                ui_draw_arrow_up(ax, y, 7, c);
            }
            if (!can) {
                ui_fb_fill_dither(ax, y, 7, 4, ui_role(UI_ROLE_FORM_BG));
            }
        }
        return;
    }
    ui_color_t up = ui_role(s->value > s->min ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK);
    ui_color_t dn = ui_role(s->value < s->max ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK);
    ui_draw_arrow_up(ax, w->r.y + 2, 7, up);
    ui_draw_arrow_down(ax, w->r.y + w->r.h - SCROLL_ARROW_H + 3, 7, dn);
    if (s->value <= s->min) {
        ui_fb_fill_dither(ax, w->r.y + 2, 7, 4, ui_role(UI_ROLE_FORM_BG));
    }
    if (s->value >= s->max) {
        ui_fb_fill_dither(ax, w->r.y + w->r.h - SCROLL_ARROW_H + 3, 7, 4, ui_role(UI_ROLE_FORM_BG));
    }
    int ty, th, tby, tbh;
    scroll_geometry(w, &ty, &th, &tby, &tbh);
    int cx = w->r.x + (w->r.w - 4) / 2;
    ui_fb_fill_dither(cx, ty, 4, th, ui_role(UI_ROLE_SCROLL_TRACK));
    ui_fb_fill_rect(cx - 1, tby, 6, tbh, ui_role(UI_ROLE_SCROLL_THUMB));
}

#define LIST_CHECK 10 /* check list: the box */

/* A list's row height: room for a 16-pixel icon with UI_S_LIST_ICONS. */
static int list_lh(const ui_widget_t *w)
{
    int lh = wfont(w)->line_height;
    return (w->style & UI_S_LIST_ICONS) && lh < 18 ? 18 : lh;
}

/* One row's text, by the list's style: a check box first, a right-hand column. */
static void list_row_text(const ui_widget_t *w, const ui_list_t *l, int idx, ui_rect_t row,
                          int text_w, bool sel)
{
    const ui_font_t *fn = wfont(w);
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_MENU_TEXT);
    int x = row.x + 3, ty = ui_text_center_y(fn, row.y, row.h);
    const char *s = l->items[idx];
    if (w->style & UI_S_LIST_ICONS) { /* "icon\tText": the icon, then the rest */
        const char *tab = strchr(s, '\t');
        int icon = tab ? ui_sysicon_find(s, (int)(tab - s)) : -1;
        if (icon >= 0) {
            ui_draw_sysicon(icon, x, row.y + (row.h - 16) / 2, 1, fg);
        }
        if (tab) {
            s = tab + 1;
        }
        x += 20;
        text_w -= 20;
    }
    if (w->style & UI_S_LIST_CHECKS) {
        int by = row.y + (row.h - LIST_CHECK) / 2;
        ui_fb_rect(x, by, LIST_CHECK, LIST_CHECK, fg);
        if (l->checks && (l->checks[idx >> 3] & (1u << (idx & 7)))) {
            ui_draw_check(x + 1, by + 1, fg);
        }
        x += LIST_CHECK + 4;
        text_w -= LIST_CHECK + 4;
    }
    if (w->style & UI_S_LIST_DETAILS) {
        /* "label\tvalue": the labels bold, right-aligned in a column as wide as the widest
         * (of the first 64), the values after them. */
        const char *t = strchr(s, '\t');
        int cw = 0;
        for (int k = 0; k < l->count && k < 64; k++) {
            const char *tk = strchr(l->items[k], '\t');
            int lw = tk ? ui_text_width_n(&ui_font_bold, l->items[k], (int)(tk - l->items[k])) : 0;
            cw = lw > cw ? lw : cw;
        }
        cw = cw > text_w / 2 ? text_w / 2 : cw;
        if (t) {
            int n = (int)(t - s), lw = ui_text_width_n(&ui_font_bold, s, n);
            lw = lw > cw ? cw : lw;
            char cut[PDA_LIST_CUT];
            n = n < (int)sizeof(cut) - 1 ? n : (int)sizeof(cut) - 1;
            memcpy(cut, s, (size_t)n);
            cut[n] = '\0';
            ui_text_draw_trunc(&ui_font_bold, x + cw - lw,
                               ui_text_center_y(&ui_font_bold, row.y, row.h), cut, cw, fg);
            s = t + 1;
        }
        ui_text_draw_trunc(fn, x + cw + 6, ty, s, text_w - cw - 6, fg);
        return;
    }
    const char *tab = (w->style & UI_S_LIST_COLUMNS) ? strchr(s, '\t') : NULL;
    if (!tab) {
        ui_text_draw_trunc(fn, x, ty, s, text_w, fg);
        return;
    }
    const char *right = tab + 1;
    int rw = ui_text_width(fn, right);
    rw = rw > text_w / 2 ? text_w / 2 : rw;
    ui_text_draw_trunc(fn, x + text_w - rw, ty, right, rw, fg);
    int lw = text_w - rw - 6, n = (int)(tab - s);
    if (ui_text_width_n(fn, s, n) <= lw) {
        ui_text_draw_n(fn, x, ty, s, n, fg);
    } else {
        char cut[PDA_LIST_CUT];
        n = n < (int)sizeof(cut) - 1 ? n : (int)sizeof(cut) - 1;
        memcpy(cut, s, (size_t)n);
        cut[n] = '\0';
        ui_text_draw_trunc(fn, x, ty, cut, lw, fg);
    }
}

int ui_list_visible_rows(const ui_widget_t *w)
{
    int n = (w->r.h - 2) / list_lh(w);
    return n > 0 ? n : 1;
}

/* Dragging a UI_S_LIST_REORDER row by its grip (one pen: one drag at a time). */
#define LIST_DRAGGING (-5)          /* f->track_part while a row is carried */
#define GRIP_W        12            /* the grip's column at a row's right */
static const ui_widget_t *s_drag_w; /* the list, or NULL */
static int s_drag_from, s_drag_gap, s_drag_py;

/* The grip column's left edge, left of the scroll arrows when they show. */
static int list_grip_x(const ui_widget_t *w)
{
    const ui_list_t *l = w->data;
    int vis = ui_list_visible_rows(w);
    bool arrows = l->top > 0 || l->top + vis < l->count;
    return w->r.x + w->r.w - 1 - GRIP_W - (arrows ? 10 : 0); /* LIST_BAR_W */
}

/* A list with more rows than it shows has a scroll bar in its right column: an arrow at each
 * end and a thumb between them (2026-12-29). Its track and thumb, or false without one. */
#define LIST_BAR_W 10
#define LIST_THUMB (-3000) /* f->track_part while the thumb is dragged: LIST_THUMB - grab */
/* Where a list is, in rows: the first shown, how many show, how many there are, and the
 * items in a row (a grid's columns). */
static void list_metrics(const ui_widget_t *w, int *top, int *vis, int *total, int *unit)
{
    const ui_list_t *l = w->data;
    if (ui_more_list(w)) {
        ui_more_list_metrics(w, top, vis, total, unit);
        return;
    }
    *top = l->top;
    *vis = ui_list_visible_rows(w);
    *total = l->count;
    *unit = 1;
}

static bool list_bar(const ui_widget_t *w, int *ty, int *th, int *tby, int *tbh)
{
    int top, vis, total, unit;
    list_metrics(w, &top, &vis, &total, &unit);
    if (total <= vis) {
        return false;
    }
    *ty = w->r.y + 1 + SCROLL_ARROW_H;
    *th = w->r.h - 2 - 2 * SCROLL_ARROW_H;
    int range = total - vis;
    int h = *th * vis / total;
    h = h < 6 ? 6 : h > *th ? *th : h;
    *tbh = h;
    *tby = *ty + (*th - h) * clampi(top, 0, range) / range;
    return true;
}

int ui_list_bar_hit(const ui_widget_t *w, int x, int y)
{
    int ty, th, tby, tbh;
    if (x < w->r.x + w->r.w - 1 - LIST_BAR_W || !list_bar(w, &ty, &th, &tby, &tbh)) {
        return 0;
    }
    return y < ty ? LIST_ARROW_UP : y >= ty + th ? LIST_ARROW_DOWN : UI_LIST_BAR;
}

void ui_list_bar_draw(const ui_widget_t *w)
{
    int ty, th, tby, tbh, top, vis, total, unit;
    if (!list_bar(w, &ty, &th, &tby, &tbh)) {
        return;
    }
    list_metrics(w, &top, &vis, &total, &unit);
    int x0 = w->r.x + w->r.w - 1 - LIST_BAR_W;
    ui_fb_fill_rect(x0, w->r.y + 1, LIST_BAR_W, w->r.h - 2, ui_role(UI_ROLE_MENU_BG));
    int ax = x0 + (LIST_BAR_W - 7) / 2;
    bool up = top > 0, dn = top + vis < total;
    int uy = w->r.y + 3, dy = w->r.y + w->r.h - 1 - SCROLL_ARROW_H + 3;
    ui_draw_arrow_up(ax, uy, 7, ui_role(up ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK));
    ui_draw_arrow_down(ax, dy, 7, ui_role(dn ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK));
    if (!up) {
        ui_fb_fill_dither(ax, uy, 7, 4, ui_role(UI_ROLE_MENU_BG));
    }
    if (!dn) {
        ui_fb_fill_dither(ax, dy, 7, 4, ui_role(UI_ROLE_MENU_BG));
    }
    int cx = x0 + (LIST_BAR_W - 4) / 2;
    ui_fb_fill_dither(cx, ty, 4, th, ui_role(UI_ROLE_SCROLL_TRACK));
    ui_fb_fill_rect(cx - 1, tby, 6, tbh, ui_role(UI_ROLE_SCROLL_THUMB));
}

int ui_list_bar_press(ui_widget_t *w, int y)
{
    int ty, th, tby, tbh;
    if (!list_bar(w, &ty, &th, &tby, &tbh)) {
        return -1;
    }
    if (y >= tby && y < tby + tbh) {
        return y - tby;
    }
    ui_list_scroll(w, y < tby ? -1 : 1);
    return -1;
}

bool ui_list_bar_drag(ui_widget_t *w, int y, int grab)
{
    ui_list_t *l = w->data;
    int ty, th, tby, tbh, top, vis, total, unit;
    if (!list_bar(w, &ty, &th, &tby, &tbh)) {
        return false;
    }
    list_metrics(w, &top, &vis, &total, &unit);
    int span = th - tbh, range = total - vis;
    int pos = clampi(y - grab - ty, 0, span);
    int to = (span > 0 ? (pos * range + span / 2) / span : 0) * unit;
    if (to == l->top) {
        return false;
    }
    l->top = (int16_t)to;
    return true;
}

void ui_list_draw_rows(ui_widget_t *w, int hilite)
{
    if (ui_more_list(w)) { /* grid, outline */
        ui_more_list_draw(w, hilite);
        return;
    }
    ui_list_t *l = w->data;
    int lh = list_lh(w);
    int vis = ui_list_visible_rows(w);
    bool more_up = l->top > 0, more_down = l->top + vis < l->count;
    ui_fb_fill_rect(w->r.x + 1, w->r.y + 1, w->r.w - 2, w->r.h - 2, ui_role(UI_ROLE_MENU_BG));
    for (int i = 0; i < vis; i++) {
        int idx = l->top + i;
        if (idx >= l->count) {
            break;
        }
        ui_rect_t row = {w->r.x + 1, w->r.y + 1 + i * lh,
                         (int16_t)(w->r.w - 2 - ((more_up || more_down) ? LIST_BAR_W : 0)), lh};
        bool sel = idx == hilite;
        if ((w->style & UI_S_LIST_MULTI) && l->checks) { /* the marked rows, apart by a line */
            sel = ((l->checks[idx >> 3] >> (idx & 7)) & 1) != (idx == hilite); /* pressed: flips */
            if (sel) {
                ui_fb_fill_rect(row.x, row.y, row.w, row.h - 1, ui_role(UI_ROLE_SELECT_BG));
            }
        } else if (sel) {
            ui_fb_fill_rect(row.x, row.y, row.w, row.h, ui_role(UI_ROLE_SELECT_BG));
        }
        int text_w = row.w - 6;
        bool grip = (w->style & UI_S_LIST_REORDER) != 0;
        if (grip) {
            text_w -= GRIP_W;
            row.w = (int16_t)(row.w - GRIP_W);
        }
        if (l->draw_item) {
            l->draw_item(idx, row, sel);
        } else {
            list_row_text(w, l, idx, row, text_w, sel);
        }
        if (grip) { /* three short lines: "hold here and drag" */
            int gx = list_grip_x(w) + 3, gy = row.y + lh / 2 - 3;
            ui_color_t c = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME);
            if (sel) {
                ui_fb_fill_rect(row.x + row.w, row.y, GRIP_W, row.h, ui_role(UI_ROLE_SELECT_BG));
            }
            for (int k = 0; k < 3; k++) {
                ui_fb_hline(gx, gy + k * 3, 7, c);
            }
        }
    }
    if (s_drag_w == w) { /* where the carried row will go: a thick line between rows */
        int gy = w->r.y + 1 + (s_drag_gap - l->top) * lh - 1;
        gy = gy < w->r.y + 1 ? w->r.y + 1 : gy > w->r.y + w->r.h - 3 ? w->r.y + w->r.h - 3 : gy;
        ui_fb_fill_rect(w->r.x + 2, gy, w->r.w - 4, 2, ui_role(UI_ROLE_TEXT));
    }
    ui_list_bar_draw(w);
}

static void draw_list(ui_widget_t *w)
{
    ui_list_t *l = w->data;
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    ui_list_draw_rows(w, l->sel);
}

/* The header row's height (0 without titles). */
static int table_head_h(const ui_table_t *t)
{
    return t->heads ? ui_font_bold.line_height + 3 : 0;
}

int ui_table_visible_rows(const ui_widget_t *w)
{
    const ui_table_t *t = w->data;
    int n = t->row_h ? (w->r.h - table_head_h(t)) / t->row_h : 0;
    return n > 0 ? n : 1;
}

/* A column whose width is 0 takes what the others leave (so a wider table widens it);
 * without one, the last column does. No widths at all (NULL): equal columns, the last
 * taking the odd pixels. */
static int table_col_w(const ui_table_t *t, int col, int total)
{
    if (!t->col_w) {
        int each = total / t->cols;
        return col < t->cols - 1 ? each : total - each * (t->cols - 1);
    }
    int flex = t->cols - 1, fixed = 0;
    for (int c = 0; c < t->cols; c++) {
        if (t->col_w[c] == 0 && flex == t->cols - 1 && c < t->cols - 1) {
            flex = c;
        }
    }
    if (col != flex) {
        return t->col_w[col];
    }
    for (int c = 0; c < t->cols; c++) {
        fixed += c == flex ? 0 : t->col_w[c];
    }
    return total - fixed;
}

static int table_col_x(const ui_widget_t *w, int col, int *width)
{
    const ui_table_t *t = w->data;
    int x = w->r.x;
    for (int c = 0; c < col; c++) {
        x += table_col_w(t, c, w->r.w);
    }
    *width = table_col_w(t, col, w->r.w);
    return x;
}

/* The header: each title in bold, the sorted column's with an arrow, a rule under it. */
static void draw_table_head(ui_widget_t *w)
{
    ui_table_t *t = w->data;
    int hh = table_head_h(t);
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    for (int c = 0; c < t->cols; c++) {
        int cw;
        int x = table_col_x(w, c, &cw);
        const char *s = t->heads[c] ? t->heads[c] : "";
        bool sorted = c == t->sort_col;
        int room = cw - 4 - (sorted ? 9 : 0);
        ui_text_draw_trunc(&ui_font_bold, x + (c > 0 ? 3 : 2), w->r.y + 1, s, room, fg);
        if (sorted) {
            int tw = ui_text_width(&ui_font_bold, s);
            int ax = x + (c > 0 ? 3 : 2) + (tw < room ? tw : room) + 3, ay = w->r.y + (hh - 4) / 2;
            if (t->sort_desc) {
                ui_draw_arrow_down(ax, ay, 7, fg);
            } else {
                ui_draw_arrow_up(ax, ay - 1, 7, fg);
            }
        }
        if (c > 0) {
            ui_draw_dotted_vline(x, w->r.y + 1, hh - 3, ui_role(UI_ROLE_FRAME));
        }
    }
    ui_fb_hline(w->r.x, w->r.y + hh - 2, w->r.w, ui_role(UI_ROLE_FRAME));
}

ui_rect_t ui_table_cell_rect(const ui_widget_t *w, int row, int col)
{
    const ui_table_t *t = w->data;
    int i = row - t->top;
    if (row < 0 || row >= t->rows || col < 0 || col >= t->cols || i < 0 ||
        i >= ui_table_visible_rows(w)) {
        return ui_rect(0, 0, 0, 0);
    }
    int cw;
    int x = table_col_x(w, col, &cw);
    return ui_rect(x, w->r.y + table_head_h(t) + i * t->row_h, cw, t->row_h);
}

bool ui_table_show_row(ui_widget_t *w, int row)
{
    ui_table_t *t = w->data;
    int vis = ui_table_visible_rows(w), top = t->top;
    if (row < top) {
        top = row;
    } else if (row >= top + vis) {
        top = row - vis + 1;
    }
    top = top < 0 ? 0 : top;
    if (top == t->top) {
        return false;
    }
    t->top = (int16_t)top;
    return true;
}

static void draw_table(ui_widget_t *w)
{
    ui_table_t *t = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int vis = ui_table_visible_rows(w), hh = table_head_h(t);
    if (hh) {
        draw_table_head(w);
    }
    ui_rect_t old = ui_fb_get_clip();
    for (int i = 0; i < vis; i++) {
        int row = t->top + i;
        if (row >= t->rows) {
            break;
        }
        int y = w->r.y + hh + i * t->row_h;
        bool sel = row == t->sel;
        ui_fb_set_clip(&old); /* the previous row left a cell's clip */
        if (sel) {
            ui_fb_fill_rect(w->r.x, y, w->r.w, t->row_h, ui_role(UI_ROLE_SELECT_BG));
        }
        for (int c = 0; c < t->cols; c++) {
            int cw;
            int x = table_col_x(w, c, &cw);
            ui_rect_t cell = {x, y, cw, t->row_h};
            ui_rect_t clip = ui_rect_intersect(old, cell);
            ui_fb_set_clip(&clip);
            if (t->draw_cell) {
                t->draw_cell(t->ctx, row, c, cell, sel);
            }
        }
    }
    ui_fb_set_clip(&old);
}

/* ---- Selector, slider, progress bar, stepper, tabs, bitmap (2026-11-26) ---------------- */

static int range_clamp(const ui_range_t *g, int v)
{
    int step = g->step > 0 ? g->step : 1;
    v = clampi(v, g->min, g->max);
    int snapped = g->min + (v - g->min + step / 2) / step * step;
    return snapped > g->max ? g->max : snapped;
}

static void draw_selector(ui_widget_t *w, bool pressed)
{
    const ui_font_t *fn = wfont(w);
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    ui_draw_dotted_hline(w->r.x, w->r.y, w->r.w, fr);
    ui_draw_dotted_hline(w->r.x, w->r.y + w->r.h - 1, w->r.w, fr);
    ui_draw_dotted_vline(w->r.x, w->r.y, w->r.h, fr);
    ui_draw_dotted_vline(w->r.x + w->r.w - 1, w->r.y, w->r.h, fr);
    ui_rect_t in = {(int16_t)(w->r.x + 3), w->r.y, (int16_t)(w->r.w - 6), w->r.h};
    ui_draw_text_centered(fn, in, w->text ? w->text : "", fg);
    if (w->flags & UI_F_DISABLED) {
        gray_out(in);
    }
}

/* A number as text (no printf in the UI). */
static void int_text(int v, char *out)
{
    char tmp[8];
    int n = 0, k = 0;
    unsigned u = v < 0 ? (unsigned)-v : (unsigned)v;
    do {
        tmp[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u && n < 6);
    if (v < 0) {
        out[k++] = '-';
    }
    while (n) {
        out[k++] = tmp[--n];
    }
    out[k] = '\0';
}

/* The part of a slider the thumb moves in: all of it, less the room for its value
 * (UI_S_SLIDER_VALUE: on the right, or at the bottom when vertical). */
static ui_rect_t slider_track(const ui_widget_t *w)
{
    ui_rect_t t = w->r;
    if (w->style & UI_S_SLIDER_VALUE) {
        const ui_range_t *g = w->data;
        const ui_font_t *fn = wfont(w);
        if (w->style & UI_S_SLIDER_VERTICAL) {
            t.h = (int16_t)(t.h - fn->line_height - 1);
        } else {
            char a[8], b[8];
            int_text(g->min, a);
            int_text(g->max, b);
            int wa = ui_text_width(fn, a), wb = ui_text_width(fn, b);
            t.w = (int16_t)(t.w - (wa > wb ? wa : wb) - 5);
        }
    }
    return t;
}

/* Slider track: where the thumb's near edge starts and the length it moves along (x, or
 * y from the bottom when vertical). */
static void slider_span(const ui_widget_t *w, int *x0, int *span)
{
    ui_rect_t t = slider_track(w);
    bool vert = w->style & UI_S_SLIDER_VERTICAL;
    *x0 = vert ? t.y + t.h - SLIDER_THUMB_W : t.x;
    *span = (vert ? t.h : t.w) - SLIDER_THUMB_W;
    if (*span < 1) {
        *span = 1;
    }
}

static void draw_slider(ui_widget_t *w, bool pressed)
{
    if (w->style & UI_S_SLIDER_STARS) {
        ui_more_stars(w);
        return;
    }
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    bool vert = w->style & UI_S_SLIDER_VERTICAL;
    ui_rect_t t = slider_track(w);
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    int x0, span;
    slider_span(w, &x0, &span);
    int range = g->max - g->min;
    int pos = range > 0 ? span * (g->value - g->min) / range : 0;
    int half = SLIDER_THUMB_W / 2;
    if (w->style & UI_S_SLIDER_TICKS) {
        int steps = g->step > 0 ? range / g->step : range;
        int marks = steps >= 1 && steps <= 20 ? steps : 10;
        for (int i = 0; i <= marks && range > 0; i++) {
            int p = half + span * i / marks;
            if (vert) {
                ui_fb_hline(t.x + t.w - 2, x0 + SLIDER_THUMB_W - 1 - p, 2, fr);
            } else {
                ui_fb_vline(t.x + p, t.y + t.h - 2, 2, fr);
            }
        }
    }
    if (vert) {
        int cx = t.x + t.w / 2, top = t.y + half, len = span; /* the track, top to bottom */
        int ty = x0 - pos;                                    /* the thumb's top */
        ui_fb_rect(cx - 2, top, 5, len, fr);
        if (pos > 0) {
            ui_fb_fill_rect(cx - 2, ty + half, 5, top + len - ty - half, fr);
        }
        ui_rect_t th = {t.x, (int16_t)ty, t.w, SLIDER_THUMB_W};
        ui_fill_round_rect(th, 2, ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
        ui_draw_round_rect(th, 2, fr);
        ui_fb_hline(t.x + 3, ty + half, t.w - 6,
                    ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME));
    } else {
        int tx = x0 + pos, cy = t.y + t.h / 2;
        ui_fb_rect(x0 + half, cy - 2, span, 5, fr);
        if (tx > x0) {
            ui_fb_fill_rect(x0 + half, cy - 2, tx - x0, 5, fr);
        }
        ui_rect_t th = {(int16_t)tx, t.y, SLIDER_THUMB_W, t.h};
        ui_fill_round_rect(th, 2, ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
        ui_draw_round_rect(th, 2, fr);
        ui_fb_vline(tx + half, t.y + 3, t.h - 6,
                    ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME));
    }
    if (w->style & UI_S_SLIDER_VALUE) {
        const ui_font_t *fn = wfont(w);
        char num[8];
        int_text(g->value, num);
        int nw = ui_text_width(fn, num);
        if (vert) {
            ui_text_draw(fn, w->r.x + (w->r.w - nw) / 2, w->r.y + w->r.h - fn->line_height + 1, num,
                         ui_role(UI_ROLE_TEXT));
        } else {
            ui_text_draw(fn, w->r.x + w->r.w - nw, ui_text_center_y(fn, w->r.y, w->r.h), num,
                         ui_role(UI_ROLE_TEXT));
        }
    }
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

/*
 * The chomping bar (UI_S_PROGRESS_CHOMP), after pacman's "ILoveCandy" bar (the Arch Linux
 * package manager): "[-----C o  o  o ]". Each cell holds one character: what has been eaten
 * is '-', the mouth is 'C' and 'c' in turn as it moves on a cell, and ahead of it a dot 'o'
 * every third cell. Full: all '-'. Drawn with the widget's font, one glyph centred per cell.
 */
static void draw_chomp(ui_widget_t *w, int range, int done)
{
    const ui_font_t *fn = wfont(w);
    ui_color_t text = ui_role(UI_ROLE_TEXT), mouth = ui_role(UI_ROLE_ACCENT);
    int cw = ui_text_width(fn, "C") + 1;
    int lb = ui_text_width(fn, "["), rb = ui_text_width(fn, "]");
    int cells = (w->r.w - lb - rb - 2) / cw;
    if (cells < 1) {
        return;
    }
    int ty = ui_text_center_y(fn, w->r.y, w->r.h);
    int x0 = w->r.x + (w->r.w - lb - rb - 2 - cells * cw) / 2; /* the spare pixels shared */
    ui_text_draw(fn, x0, ty, "[", text);
    int cx0 = x0 + lb + 1;
    ui_text_draw(fn, cx0 + cells * cw + 1, ty, "]", text);
    int head = range > 0 ? (int)((long)cells * done / range) : 0;
    for (int p = 0; p < cells; p++) {
        const char *ch;
        ui_color_t c = text;
        if (p < head) {
            ch = "-";
        } else if (p == head) {
            ch = (head & 1) ? "c" : "C"; /* the mouth opens and shuts as it moves */
            c = mouth;
        } else if ((cells - p) % 3 == 0) {
            ch = "o";
        } else {
            continue;
        }
        int gw = ui_text_width(fn, ch);
        ui_text_draw(fn, cx0 + p * cw + (cw - gw) / 2, ty, ch, c);
    }
}

static void draw_progress(ui_widget_t *w)
{
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (w->style >= UI_S_PROGRESS_GAUGE) { /* gauge, page dots */
        ui_more_progress(w);
        return;
    }
    int range = g->max - g->min, done = g->value - g->min;
    if (w->style == UI_S_PROGRESS_CHOMP) {
        draw_chomp(w, range, done);
        return;
    }
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    int inner = w->r.w - 4;
    if (w->r.h <= 4) {
        return;
    }
    if (w->style == UI_S_PROGRESS_SEGMENT) {
        int pitch = SEGMENT_W + SEGMENT_GAP;
        int segs = (inner + SEGMENT_GAP) / pitch;
        int lit = range > 0 ? (int)(((long)segs * done + range - 1) / range) : 0; /* any: 1 */
        int x = w->r.x + 2 + (inner - (segs * pitch - SEGMENT_GAP)) / 2;
        for (int i = 0; i < segs; i++, x += pitch) {
            if (i < lit) {
                ui_fb_fill_rect(x, w->r.y + 2, SEGMENT_W, w->r.h - 4, ui_role(UI_ROLE_SELECT_BG));
            } else {
                ui_fb_fill_dither(x, w->r.y + 2, SEGMENT_W, w->r.h - 4,
                                  ui_role(UI_ROLE_SCROLL_TRACK));
            }
        }
        return;
    }
    int fill = range > 0 ? inner * done / range : 0;
    if (fill > 0) {
        ui_fb_fill_rect(w->r.x + 2, w->r.y + 2, fill, w->r.h - 4, ui_role(UI_ROLE_SELECT_BG));
    }
}

/* Which part of a stepper is at x, y: PART_UP, PART_DOWN or PART_NONE (its number). */
static int stepper_part(const ui_widget_t *w, int x, int y)
{
    int bw = w->r.h < 20 ? w->r.h : 20; /* the end buttons of inline and pages */
    switch (w->style) {
    case UI_S_STEPPER_INLINE:
    case UI_S_STEPPER_PAGES:
        return x < w->r.x + bw ? PART_DOWN : x >= w->r.x + w->r.w - bw ? PART_UP : PART_NONE;
    case UI_S_STEPPER_WHEEL: /* the number above (the one before) or below (after) */
        return y < w->r.y + w->r.h / 3             ? PART_DOWN
               : y >= w->r.y + w->r.h - w->r.h / 3 ? PART_UP
                                                   : PART_NONE;
    default:
        if (x < w->r.x + w->r.w - STEPPER_ARROW_W) {
            return PART_NONE;
        }
        return y < w->r.y + w->r.h / 2 ? PART_UP : PART_DOWN;
    }
}

static void int_text(int v, char *out);

/* Revision 13's steppers: [-] 5 [+], < 2 of 5 >, and the wheel. */
static void draw_stepper_style(ui_widget_t *w, int part)
{
    const ui_range_t *g = w->data;
    const ui_font_t *fn = wfont(w);
    ui_color_t fr = ui_role(UI_ROLE_FRAME), fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int step = g->step > 0 ? g->step : 1;
    char num[24], a[8], b[8];
    if (w->style == UI_S_STEPPER_WHEEL) {
        int third = w->r.h / 3;
        const ui_font_t *big = w->font ? w->font : &ui_font_bold;
        int_text(g->value, num);
        ui_rect_t mid = ui_rect(w->r.x, w->r.y + third, w->r.w, w->r.h - 2 * third);
        ui_fb_hline(w->r.x + 2, mid.y, w->r.w - 4, fr);
        ui_fb_hline(w->r.x + 2, mid.y + mid.h - 1, w->r.w - 4, fr);
        ui_draw_text_centered(big, mid, num, fg);
        for (int i = 0; i < 2; i++) { /* the one before above, the one after below */
            int v = g->value + (i ? step : -step);
            if (v < g->min || v > g->max) {
                continue;
            }
            int_text(v, num);
            ui_rect_t r = ui_rect(w->r.x, i ? mid.y + mid.h : w->r.y, w->r.w, third);
            bool lit = part == (i ? PART_UP : PART_DOWN);
            if (lit) {
                ui_fb_fill_rect(r.x + 2, r.y + 1, r.w - 4, r.h - 2, ui_role(UI_ROLE_SELECT_BG));
            }
            ui_draw_text_centered(&ui_font_small, r, num,
                                  ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
            if (!lit) { /* faint: the chosen one stands out */
                ui_fb_fill_dither(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
            }
        }
        ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, fr);
    } else {
        int bw = w->r.h < 20 ? w->r.h : 20;
        bool pages = w->style == UI_S_STEPPER_PAGES;
        if (pages) {
            int_text(g->value, a);
            int_text(g->max, b);
            snprintf(num, sizeof(num), "%s of %s", a, b);
        } else {
            int_text(g->value, num);
        }
        ui_rect_t mid = ui_rect(w->r.x + bw, w->r.y, w->r.w - 2 * bw, w->r.h);
        if (!pages) {
            ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, fr);
        }
        ui_draw_text_centered(fn, mid, num, fg);
        for (int i = 0; i < 2; i++) {
            bool up = i == 1, lit = part == (up ? PART_UP : PART_DOWN);
            bool can = up ? g->value < g->max : g->value > g->min;
            ui_rect_t r = ui_rect(up ? w->r.x + w->r.w - bw : w->r.x, w->r.y, bw, w->r.h);
            ui_color_t c = ui_role(lit   ? UI_ROLE_SELECT_TEXT
                                   : can ? UI_ROLE_TEXT
                                         : UI_ROLE_SCROLL_TRACK);
            if (lit) {
                if (pages) {
                    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_SELECT_BG));
                } else {
                    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_SELECT_BG));
                }
            }
            int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
            if (pages) { /* < and > */
                if (up) {
                    ui_draw_arrow_right(cx - 2, cy - 4, 9, c);
                } else {
                    ui_draw_arrow_left(cx - 2, cy - 4, 9, c);
                }
            } else { /* - and + */
                ui_fb_fill_rect(cx - 4, cy - 1, 9, 2, c);
                if (up) {
                    ui_fb_fill_rect(cx - 1, cy - 4, 2, 9, c);
                }
            }
            if (!can && !lit) {
                ui_fb_fill_dither(r.x + 1, r.y + 1, r.w - 2, r.h - 2, ui_role(UI_ROLE_FORM_BG));
            }
            if (!pages) {
                ui_fb_vline(up ? r.x : r.x + r.w - 1, w->r.y, w->r.h, fr);
                ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, fr);
            }
        }
    }
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

static void draw_stepper(ui_widget_t *w, int part)
{
    const ui_range_t *g = w->data;
    const ui_font_t *fn = wfont(w);
    if (w->style) {
        draw_stepper_style(w, part);
        return;
    }
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int aw = STEPPER_ARROW_W, tw = w->r.w - aw - 2;
    char num[8];
    int_text(g->value, num);
    ui_draw_dotted_hline(w->r.x, w->r.y + w->r.h - 1, tw, ui_role(UI_ROLE_FIELD_LINE));
    int x = w->r.x + tw - 2 - ui_text_width(fn, num);
    ui_text_draw(fn, x, ui_text_center_y(fn, w->r.y, w->r.h), num, ui_role(UI_ROLE_FIELD_TEXT));
    int ax = w->r.x + w->r.w - aw, half = w->r.h / 2;
    for (int i = 0; i < 2; i++) {
        bool down = i == 1, lit = part == (down ? PART_DOWN : PART_UP);
        bool can = down ? g->value > g->min : g->value < g->max;
        int y = w->r.y + (down ? half : 0), h = down ? w->r.h - half : half;
        ui_fb_fill_rect(ax, y, aw, h, ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
        ui_color_t c = ui_role(lit   ? UI_ROLE_SELECT_TEXT
                               : can ? UI_ROLE_FRAME
                                     : UI_ROLE_SCROLL_TRACK);
        int ay = y + (h - 4) / 2;
        if (down) {
            ui_draw_arrow_down(ax + 2, ay, 7, c);
        } else {
            ui_draw_arrow_up(ax + 2, ay, 7, c);
        }
        if (!can && !lit) {
            ui_fb_fill_dither(ax + 2, ay, 7, 4, ui_role(UI_ROLE_FORM_BG));
        }
    }
    ui_fb_rect(ax, w->r.y, aw, w->r.h, ui_role(UI_ROLE_FRAME));
    ui_fb_hline(ax, w->r.y + half, aw, ui_role(UI_ROLE_FRAME));
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

/* Tab i's left edge and width: equal shares of the widget's width. */
static void tab_span(const ui_widget_t *w, int i, int *x, int *width)
{
    const ui_list_t *l = w->data;
    int n = l && l->count > 0 ? l->count : 1;
    *x = w->r.x + w->r.w * i / n;
    *width = w->r.x + w->r.w * (i + 1) / n - *x;
}

/* ---- Path bar (UI_S_TABS_PATH) ----------------------------------------------------- */

#define PATH_SEP   11 /* the arrow between segments */
#define PATH_CELLS 24

typedef struct {
    int n;                 /* cells shown */
    int16_t x[PATH_CELLS]; /* each cell's left edge and width */
    int16_t w[PATH_CELLS];
    int16_t idx[PATH_CELLS]; /* its segment; a "..." cell stands for the one before the rest */
    bool dots[PATH_CELLS];
} path_geo_t;

static const ui_font_t *path_font(const ui_widget_t *w, int i, int count)
{
    return i == count - 1 ? &ui_font_bold : wfont(w); /* where you are, in bold */
}

/* Segments from the last back while they fit; the rest fold into "...". */
static void path_layout(const ui_widget_t *w, path_geo_t *g)
{
    const ui_list_t *l = w->data;
    g->n = 0;
    int count = l ? l->count : 0, room = w->r.w - 4, first = count, used = 0;
    int dots_w = ui_text_width(wfont(w), "...") + 4;
    while (first > 0) {
        int cw = ui_text_width(path_font(w, first - 1, count), l->items[first - 1]) + 4;
        int need = used + cw + (first < count ? PATH_SEP : 0);
        bool last_left = first - 1 == 0;
        if (need + (last_left ? 0 : dots_w + PATH_SEP) > room && first < count) {
            break;
        }
        used = need;
        first--;
        if (count - first >= PATH_CELLS - 1) {
            break;
        }
    }
    int x = w->r.x + 2;
    if (first > 0) {
        g->x[0] = (int16_t)x;
        g->w[0] = (int16_t)dots_w;
        g->idx[0] = (int16_t)(first - 1);
        g->dots[0] = true;
        g->n = 1;
        x += dots_w + PATH_SEP;
    }
    for (int i = first; i < count && g->n < PATH_CELLS; i++) {
        int cw = ui_text_width(path_font(w, i, count), l->items[i]) + 4;
        int maxw = w->r.x + w->r.w - 2 - x;
        g->x[g->n] = (int16_t)x;
        g->w[g->n] = (int16_t)(cw < maxw ? cw : maxw); /* a lone long one is cut */
        g->idx[g->n] = (int16_t)i;
        g->dots[g->n] = false;
        g->n++;
        x += cw + PATH_SEP;
    }
}

static void draw_tabs_path(ui_widget_t *w, int pressed)
{
    const ui_list_t *l = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    path_geo_t g;
    path_layout(w, &g);
    for (int k = 0; k < g.n; k++) {
        bool lit = g.idx[k] == pressed && pressed >= 0;
        ui_rect_t c = ui_rect(g.x[k], w->r.y + 1, g.w[k], w->r.h - 2);
        if (lit) {
            ui_fill_round_rect(c, 2, ui_role(UI_ROLE_SELECT_BG));
        }
        ui_color_t fg = ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        const ui_font_t *fn = g.dots[k] ? wfont(w) : path_font(w, g.idx[k], l->count);
        const char *s = g.dots[k] ? "..." : l->items[g.idx[k]];
        ui_text_draw_trunc(fn, c.x + 2, ui_text_center_y(fn, c.y, c.h), s, c.w - 4, fg);
        if (k + 1 < g.n) {
            ui_draw_arrow_right(c.x + c.w + 3, w->r.y + (w->r.h - 7) / 2, 7,
                                ui_role(UI_ROLE_FRAME));
        }
    }
    ui_fb_hline(w->r.x, w->r.y + w->r.h - 1, w->r.w, ui_role(UI_ROLE_FRAME));
}

static int path_at(const ui_widget_t *w, int x)
{
    path_geo_t g;
    path_layout(w, &g);
    for (int k = 0; k < g.n; k++) {
        if (x >= g.x[k] - 2 && x < g.x[k] + g.w[k] + 2) {
            return g.idx[k];
        }
    }
    return -1;
}

static int tab_at(const ui_widget_t *w, int x)
{
    if (w->style == UI_S_TABS_TOOLBAR || w->style == UI_S_TABS_SWATCH) {
        return ui_more_tab_at(w, x);
    }
    if (w->style == UI_S_TABS_PATH) {
        return path_at(w, x);
    }
    const ui_list_t *l = w->data;
    for (int i = 0; l && i < l->count; i++) {
        int tx, tw;
        tab_span(w, i, &tx, &tw);
        if (x >= tx && x < tx + tw) {
            return i;
        }
    }
    return -1;
}

/* A segmented bar of tabs: joined boxes, the chosen one dark. */
static void draw_tabs_segment(ui_widget_t *w, int pressed_tab)
{
    const ui_list_t *l = w->data;
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(w->r, 3, fr);
    for (int i = 0; l && i < l->count; i++) {
        int tx, tw;
        tab_span(w, i, &tx, &tw);
        bool sel = i == l->sel, lit = i == pressed_tab;
        ui_rect_t in = ui_rect(tx + (i ? 0 : 1), w->r.y + 1, tw - (i ? 1 : 2), w->r.h - 2);
        if (i == l->count - 1) {
            in.w = (int16_t)(w->r.x + w->r.w - 1 - in.x);
        }
        if (!sel) { /* the chosen one keeps the dark frame colour as its fill */
            ui_fb_fill_rect(in.x, in.y, in.w, in.h,
                            ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
        }
        if (i == 0 || i == l->count - 1) { /* the outer corners stay round */
            int cx = i == 0 ? in.x : in.x + in.w - 1;
            ui_fb_set_pixel(cx, in.y, fr);
            ui_fb_set_pixel(cx, in.y + in.h - 1, fr);
        }
        ui_color_t fg = ui_role(sel   ? UI_ROLE_TITLE_TEXT
                                : lit ? UI_ROLE_SELECT_TEXT
                                      : UI_ROLE_TEXT);
        ui_draw_text_centered(sel ? &ui_font_bold : wfont(w), in, l->items[i], fg);
    }
}

static void draw_tabs(ui_widget_t *w, int pressed_tab)
{
    if (w->style == UI_S_TABS_TOOLBAR || w->style == UI_S_TABS_SWATCH) {
        ui_more_tabs(w, pressed_tab);
        return;
    }
    if (w->style == UI_S_TABS_SEGMENT) {
        draw_tabs_segment(w, pressed_tab);
        return;
    }
    if (w->style == UI_S_TABS_PATH) {
        draw_tabs_path(w, pressed_tab);
        return;
    }
    bool bottom = w->style == UI_S_TABS_BOTTOM; /* the classic tabs upside down */
    const ui_list_t *l = w->data;
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (bottom) {
        int base = w->r.y;
        ui_fb_hline(w->r.x, base, w->r.w, fr);
        for (int i = 0; l && i < l->count; i++) {
            int tx, tw;
            tab_span(w, i, &tx, &tw);
            bool sel = i == l->sel, lit = i == pressed_tab;
            int end = w->r.y + w->r.h - 1 - (sel ? 0 : 2); /* the tab's lower edge */
            if (lit) {
                ui_fb_fill_rect(tx + 1, base + 1, tw - 2, end - base - 1,
                                ui_role(UI_ROLE_SELECT_BG));
            }
            ui_fb_hline(tx + 2, end, tw - 4, fr);
            ui_fb_set_pixel(tx + 1, end - 1, fr);
            ui_fb_set_pixel(tx + tw - 2, end - 1, fr);
            ui_fb_vline(tx, base + 1, end - base - 2, fr);
            ui_fb_vline(tx + tw - 1, base + 1, end - base - 2, fr);
            if (sel) {
                ui_fb_hline(tx + 1, base, tw - 2, ui_role(UI_ROLE_FORM_BG));
            }
            const ui_font_t *fn = sel ? &ui_font_bold : wfont(w);
            ui_rect_t in = ui_rect(tx + 2, base + 1, tw - 4, end - base - 1);
            ui_draw_text_centered(fn, in, l->items[i],
                                  ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
        }
        return;
    }
    int base = w->r.y + w->r.h - 1;
    ui_fb_hline(w->r.x, base, w->r.w, fr);
    for (int i = 0; l && i < l->count; i++) {
        int tx, tw;
        tab_span(w, i, &tx, &tw);
        bool sel = i == l->sel, lit = i == pressed_tab;
        int top = w->r.y + (sel ? 0 : 2);
        if (lit) {
            ui_fb_fill_rect(tx + 1, top + 1, tw - 2, base - top - 1, ui_role(UI_ROLE_SELECT_BG));
        }
        ui_fb_hline(tx + 2, top, tw - 4, fr);
        ui_fb_set_pixel(tx + 1, top + 1, fr);
        ui_fb_set_pixel(tx + tw - 2, top + 1, fr);
        ui_fb_vline(tx, top + 2, base - top - 1, fr);
        ui_fb_vline(tx + tw - 1, top + 2, base - top - 1, fr);
        if (sel) {
            ui_fb_hline(tx + 1, base, tw - 2, ui_role(UI_ROLE_FORM_BG)); /* open to the page */
        }
        const ui_font_t *fn = sel ? &ui_font_bold : wfont(w);
        ui_rect_t in = {(int16_t)(tx + 2), (int16_t)top, (int16_t)(tw - 4), (int16_t)(base - top)};
        ui_draw_text_centered(fn, in, l->items[i],
                              ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
    }
}

static void draw_bitmap(ui_widget_t *w)
{
    const ui_bitmap_t *b = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (b && b->bits) {
        int bw = b->w < w->r.w ? b->w : w->r.w, bh = b->h < w->r.h ? b->h : w->r.h;
        ui_fb_bitmap(w->r.x + (w->r.w - bw) / 2, w->r.y + (w->r.h - bh) / 2, b->bits, bw, bh,
                     b->stride, ui_role(UI_ROLE_TEXT));
    }
}

int ui_range_set(ui_form_t *f, uint16_t id, int value)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || !w->data ||
        (w->kind != UI_SLIDER && w->kind != UI_PROGRESS && w->kind != UI_STEPPER)) {
        return value;
    }
    ui_range_t *g = w->data;
    g->value = (int16_t)range_clamp(g, value);
    draw_widget(f, w, false);
    return g->value;
}

/* Slider at pen x (y when vertical): moves the thumb's centre under the pen; posts a
 * change. */
static void slider_pen(ui_form_t *f, ui_widget_t *w, int x)
{
    ui_range_t *g = w->data;
    if (w->style & UI_S_SLIDER_STARS) {
        int v = ui_more_stars_value(w, x);
        if (v != g->value) {
            g->value = (int16_t)v;
            evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
        }
        ui_more_stars(w);
        return;
    }
    int x0, span;
    slider_span(w, &x0, &span);
    int pos = clampi((w->style & UI_S_SLIDER_VERTICAL) ? x0 + SLIDER_THUMB_W / 2 - x
                                                       : x - x0 - SLIDER_THUMB_W / 2,
                     0, span);
    int v = range_clamp(g, g->min + ((g->max - g->min) * pos + span / 2) / span);
    if (v != g->value) {
        g->value = (int16_t)v;
        evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
    }
    draw_widget(f, w, true);
}

static void stepper_step(ui_widget_t *w, int part)
{
    ui_range_t *g = w->data;
    int step = g->step > 0 ? g->step : 1;
    int v = range_clamp(g, g->value + (part == PART_UP ? step : -step));
    if (v != g->value) {
        g->value = (int16_t)v;
        evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
    }
    draw_stepper(w, part);
}

static void draw_pane(ui_form_t *f, ui_widget_t *p);
static ui_widget_t *pane_of(ui_form_t *f, const ui_widget_t *w);
static bool spot_now(ui_widget_t *w, ui_rect_t *r);
static void draw_rich(const ui_form_t *f, ui_widget_t *w);
static void draw_qr(ui_widget_t *w);
static void draw_image(ui_widget_t *w);
static void draw_split(const ui_widget_t *w, bool pressed);

static void draw_widget_raw(ui_form_t *f, ui_widget_t *w, bool pressed)
{
    switch (w->kind) {
    case UI_LABEL:
        draw_label(w);
        break;
    case UI_BUTTON:
    case UI_REPEAT:
        draw_button(w, pressed);
        break;
    case UI_PUSH:
        draw_push(f, w, pressed);
        break;
    case UI_CHECK:
        draw_check(w, pressed);
        break;
    case UI_POPUP:
        draw_popup(w, pressed);
        break;
    case UI_FIELD:
        draw_field(f, w);
        if (f->field_after) {
            f->field_after(f, w);
        }
        break;
    case UI_SCROLL:
        draw_scroll(w);
        break;
    case UI_LIST:
        draw_list(w);
        break;
    case UI_TABLE:
        draw_table(w);
        break;
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        if (g && g->draw) {
            g->draw(w);
        }
        break;
    }
    case UI_SELECTOR:
        draw_selector(w, pressed);
        break;
    case UI_SLIDER:
        draw_slider(w, pressed);
        break;
    case UI_PROGRESS:
        draw_progress(w);
        break;
    case UI_STEPPER:
        draw_stepper(w, PART_NONE);
        break;
    case UI_TABS:
        draw_tabs(w, -1);
        break;
    case UI_BITMAP:
        draw_bitmap(w);
        break;
    case UI_CHART:
    case UI_ICON:
    case UI_MONTH:
    case UI_KEYPAD:
        ui_more_draw(w, UI_MORE_NONE);
        break;
    case UI_SKETCH:
        ui_more_sketch_draw(w);
        break;
    case UI_PANE:
        draw_pane(f, w);
        break;
    case UI_RICH:
        draw_rich(f, w);
        break;
    case UI_QR:
        draw_qr(w);
        break;
    case UI_IMAGE:
        draw_image(w);
        break;
    case UI_SPLIT:
        draw_split(w, false);
        break;
    default:
        break;
    }
}

/* The clip for drawing w: its pane's view (and the clip already set). False: nothing of it
 * shows. Sets *old to the clip to put back. */
static bool pane_clip(ui_form_t *f, const ui_widget_t *w, ui_rect_t *old)
{
    *old = ui_fb_get_clip();
    ui_widget_t *p = pane_of(f, w);
    if (!p) {
        return true;
    }
    if (!visible(p)) {
        return false;
    }
    ui_rect_t c = ui_rect_intersect(ui_pane_view(p), *old);
    if (c.w <= 0 || c.h <= 0 || ui_rect_intersect(c, w->r).w <= 0 ||
        ui_rect_intersect(c, w->r).h <= 0) {
        return false;
    }
    ui_fb_set_clip(&c);
    return true;
}

static void draw_ring(ui_form_t *f, const ui_widget_t *w);

static void draw_widget(ui_form_t *f, ui_widget_t *w, bool pressed)
{
    if (!visible(w)) {
        return;
    }
    ui_rect_t old;
    if (pane_clip(f, w, &old)) {
        draw_widget_raw(f, w, pressed);
        if (f && f->kring && f->kfocus == w->id) {
            draw_ring(f, w);
        }
        ui_fb_set_clip(&old);
    }
}

ui_rect_t ui_anchor_rect(ui_rect_t r, unsigned anchor)
{
    return ui_anchor_move(r, anchor, ui_app_width() - UI_DESIGN_W, ui_app_height() - UI_DESIGN_H);
}

ui_rect_t ui_anchor_move(ui_rect_t r, unsigned anchor, int dx, int dy)
{
    if (anchor & UI_A_RIGHT) {
        r.x = (int16_t)(r.x + dx);
    } else if (anchor & UI_A_HCENTER) {
        r.x = (int16_t)(r.x + dx / 2);
    }
    if (anchor & UI_A_BOTTOM) {
        r.y = (int16_t)(r.y + dy);
    } else if (anchor & UI_A_VCENTER) {
        r.y = (int16_t)(r.y + dy / 2);
    }
    if (anchor & UI_A_WIDE) {
        r.w = (int16_t)(r.w + dx);
    }
    if (anchor & UI_A_TALL) {
        r.h = (int16_t)(r.h + dy);
    }
    return r;
}

void ui_form_set_widgets(ui_form_t *f, ui_widget_t *widgets)
{
    f->widgets = widgets;
    f->laid_w = f->laid_h = 0;
}

/* Left-handed (ui/theme.h): a scroll bar at one edge of the screen and what it scrolls, which
 * reaches the other edge, change sides (each mirrored: x' = W - x - w, its own undoing). A bar
 * beside anything else stays where it is. */
static void mirror_bars(ui_form_t *f)
{
    int W = ui_app_width();
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *b = &f->widgets[i];
        if (b->kind != UI_SCROLL || pane_of(f, b)) {
            continue;
        }
        bool at_right = b->r.x + b->r.w >= W - 2, at_left = b->r.x <= 2;
        if (!at_right && !at_left) {
            continue;
        }
        int n = 0;
        bool ok = true;
        int16_t who[8];
        for (int j = 0; j < f->count && ok; j++) {
            ui_widget_t *o = &f->widgets[j];
            if (o == b || pane_of(f, o) || (o->flags & UI_F_HIDDEN) || o->r.y >= b->r.y + b->r.h ||
                b->r.y >= o->r.y + o->r.h) {
                continue; /* not beside it */
            }
            int gap = at_right ? b->r.x - (o->r.x + o->r.w) : o->r.x - (b->r.x + b->r.w);
            int far = at_right ? o->r.x : W - (o->r.x + o->r.w);
            if (gap >= 0 && gap <= 6 && far <= 6 && n < 8) {
                who[n++] = (int16_t)j; /* what it scrolls: across the rest of the width */
            } else {
                ok = false; /* something else beside it: it stays */
            }
        }
        if (!ok || n == 0) {
            continue;
        }
        b->r.x = (int16_t)(W - b->r.x - b->r.w);
        for (int k = 0; k < n; k++) {
            ui_widget_t *o = &f->widgets[who[k]];
            o->r.x = (int16_t)(W - o->r.x - o->r.w);
        }
    }
}

void ui_form_layout(ui_form_t *f)
{
    int w = ui_app_width(), h = ui_app_height();
    if (f->laid_w == w && f->laid_h == h && f->laid_left == ui_left_handed()) {
        return;
    }
    if (f->laid_left) { /* back as designed first, then laid out again */
        mirror_bars(f);
        f->laid_left = false;
    }
    /* Widgets are where the last layout put them (the design, the first time). */
    int dx = w - (f->laid_w ? f->laid_w : UI_DESIGN_W);
    int dy = h - (f->laid_h ? f->laid_h : UI_DESIGN_H);
    for (int i = 0; i < f->count && (dx || dy); i++) {
        ui_widget_t *wd = &f->widgets[i];
        if (pane_of(f, wd)) {
            continue; /* moved with its pane, below */
        }
        ui_rect_t was = wd->r;
        wd->r = ui_anchor_move(wd->r, wd->anchor, dx, dy);
        if (wd->kind != UI_PANE) {
            continue;
        }
        /* Its widgets move with it; their horizontal anchors follow its width. */
        for (int j = 0; j < f->count; j++) {
            ui_widget_t *c = &f->widgets[j];
            if (c->pane == wd->id && c != wd) {
                c->r = ui_anchor_move(c->r, c->anchor & (UI_A_RIGHT | UI_A_HCENTER | UI_A_WIDE),
                                      wd->r.w - was.w, 0);
                c->r.x = (int16_t)(c->r.x + wd->r.x - was.x);
                c->r.y = (int16_t)(c->r.y + wd->r.y - was.y);
            }
        }
    }
    f->laid_w = (int16_t)w;
    f->laid_h = (int16_t)h;
    if (ui_left_handed()) {
        mirror_bars(f);
        f->laid_left = true;
    }
}

/* The forms showing, the top one last: an app's form, a dialog's over it... A dialog's form
 * on the stack is taken off by ui_form_closed(), so nothing points at it once it is gone. */
#define ACTIVE_MAX 8
static ui_form_t *s_active[ACTIVE_MAX];
static int s_nactive;

static void set_active(ui_form_t *f)
{
    for (int i = 0; i < s_nactive; i++) {
        if (s_active[i] == f) {
            s_nactive = i + 1; /* back to it: the forms above it have gone */
            return;
        }
    }
    if (s_nactive == ACTIVE_MAX) {
        memmove(s_active, s_active + 1, sizeof(s_active[0]) * (ACTIVE_MAX - 1));
        s_nactive--;
    }
    s_active[s_nactive++] = f;
}

ui_form_t *ui_form_active(void)
{
    return s_nactive ? s_active[s_nactive - 1] : NULL;
}

void ui_form_closed(ui_form_t *f)
{
    for (int i = 0; i < s_nactive; i++) {
        if (s_active[i] == f) {
            s_nactive = i;
            return;
        }
    }
}

void ui_form_forget_all(void)
{
    s_nactive = 0;
}

static bool phone(void)
{
    return hal_keypad() == HAL_KEYPAD_PHONE;
}

static void keys_begin(ui_form_t *f);
static uint8_t s_kgen; /* counts app starts */

void ui_form_draw(ui_form_t *f)
{
    set_active(f);
    ui_form_layout(f);
    ui_fb_set_clip(NULL);
    ui_fb_fill_rect(0, 0, ui_fb_width(), ui_app_height(), ui_role(UI_ROLE_FORM_BG));
    if (f->title) {
        ui_draw_title(f->title);
    }
    f->track = -1;
    if (phone()) {
        f->kring = false; /* keys_begin says where, below */
    }
    for (int i = 0; i < f->count; i++) {
        if (!pane_of(f, &f->widgets[i])) { /* a pane draws its own */
            draw_widget(f, &f->widgets[i], false);
        }
    }
    ui_form_sync_scrollbars(f);
    if (phone()) {
        keys_begin(f);
    }
    if (f->kring && f->kfocus) { /* over its neighbours, which may come after it */
        ui_widget_t *k = ui_form_get(f, f->kfocus);
        if (k && visible(k)) {
            ui_rect_t old;
            if (pane_clip(f, k, &old)) {
                draw_ring(f, k);
                ui_fb_set_clip(&old);
            }
        }
    }
    if (f->draw) {
        f->draw(f);
    }
}

/* ---- Keyboard focus (2026-12-09) ------------------------------------------------------- */

/* Places inside a control that the arrows go through one by one (a phone's keys): a gadget's
 * spots, a toolbar's buttons, a path's folders. s_tab_at: which, for the last two. */
static int s_tab_at;

static bool spot_rect(const ui_widget_t *w, int i, ui_rect_t *r)
{
    if (w->kind == UI_RICH) { /* the links in sight */
        int n;
        return ui_rich_seen_link((ui_widget_t *)w, i, r, &n);
    }
    if (w->kind == UI_GADGET) {
        ui_gadget_t *g = w->data;
        return i >= 0 && g && g->spot && g->spot((ui_widget_t *)w, i, r);
    }
    if (i < 0 || w->kind != UI_TABS ||
        (w->style != UI_S_TABS_TOOLBAR && w->style != UI_S_TABS_PATH)) {
        return false;
    }
    int x0 = -1, x1 = -1;
    for (int x = w->r.x; x < w->r.x + w->r.w; x++) {
        if (tab_at(w, x) == i) {
            x0 = x0 < 0 ? x : x0;
            x1 = x;
        }
    }
    *r = ui_rect(x0, w->r.y, x1 - x0 + 1, w->r.h);
    return x0 >= 0;
}

static int spot_at(const ui_widget_t *w)
{
    if (w->kind == UI_RICH) {
        ui_rich_t *rt = w->data;
        ui_rect_t r;
        int n;
        for (int i = 0; rt && rt->at && ui_rich_seen_link((ui_widget_t *)w, i, &r, &n); i++) {
            if (n == rt->at) {
                return i;
            }
        }
        return -1;
    }
    return w->kind == UI_GADGET ? ((ui_gadget_t *)w->data)->at : s_tab_at;
}

static void spot_set(ui_widget_t *w, int i)
{
    if (w->kind == UI_RICH) {
        ui_rect_t r;
        int n;
        ((ui_rich_t *)w->data)->at = ui_rich_seen_link(w, i, &r, &n) ? (uint16_t)n : 0;
    } else if (w->kind == UI_GADGET) {
        ((ui_gadget_t *)w->data)->at = (int16_t)i;
    } else {
        s_tab_at = i;
    }
}

/* The spot the keys are on (the first if that one has gone); false: w has none. */
static bool spot_now(ui_widget_t *w, ui_rect_t *r)
{
    if (!phone()) {
        return false;
    }
    if (spot_rect(w, spot_at(w), r)) {
        return true;
    }
    if (!spot_rect(w, 0, r)) {
        return false;
    }
    spot_set(w, 0);
    return true;
}

bool ui_form_focusable(const ui_widget_t *w)
{
    if (!w->id || !visible(w) || (w->flags & UI_F_DISABLED)) {
        return false;
    }
    switch (w->kind) {
    case UI_BUTTON:
    case UI_REPEAT:
    case UI_PUSH:
    case UI_CHECK:
    case UI_POPUP:
    case UI_SELECTOR:
    case UI_SLIDER:
    case UI_STEPPER:
    case UI_MONTH:
        return true;
    case UI_LIST: /* a phone's keys pass an empty one by */
        return !phone() || ((ui_list_t *)w->data)->count > 0;
    case UI_TABLE:
        return !phone() || ((ui_table_t *)w->data)->rows > 0;
    case UI_GADGET: {
        ui_rect_t r;
        return phone() && spot_rect(w, 0, &r);
    }
    case UI_RICH: { /* to read on in, and for its links */
        ui_rect_t r;
        return phone() && w->data &&
               (spot_rect(w, 0, &r) || ui_rich_max_top((ui_widget_t *)w) > 0);
    }
    case UI_TABS: /* not a toolbar's or path's: nothing in them stays chosen */
        return phone() || (w->style != UI_S_TABS_TOOLBAR && w->style != UI_S_TABS_PATH);
    case UI_FIELD:
        return ((ui_field_t *)w->data)->editable;
    default:
        return false;
    }
}

/* The ring: a dotted rectangle 2 pixels outside the control. */
static ui_rect_t ring_rect(const ui_widget_t *w)
{
    return ui_rect(w->r.x - 2, w->r.y - 2, w->r.w + 4, w->r.h + 4);
}

static void draw_ring(ui_form_t *f, const ui_widget_t *w)
{
    (void)f;
    if (w->kind == UI_RICH) {
        return; /* its link is marked: draw_rich() */
    }
    ui_rect_t r = ring_rect(w);
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    if (spot_now((ui_widget_t *)w, &r)) { /* a frame around the spot */
        ui_fb_rect(r.x, r.y, r.w, r.h, c);
        ui_fb_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, c);
        if (ui_fb_get_pixel(r.x + 3, r.y + r.h / 2) == c) { /* around a dark bar: a gap */
            ui_fb_rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, ui_role(UI_ROLE_FORM_BG));
        }
        return;
    }
    for (int x = r.x; x < r.x + r.w; x += 2) {
        ui_fb_set_pixel(x, r.y, c);
        ui_fb_set_pixel(x, r.y + r.h - 1, c);
    }
    for (int y = r.y; y < r.y + r.h; y += 2) {
        ui_fb_set_pixel(r.x, y, c);
        ui_fb_set_pixel(r.x + r.w - 1, y, c);
    }
}

/* Takes the ring away: its edges cleared, the controls under them drawn again. */
static void erase_ring(ui_form_t *f)
{
    ui_widget_t *k = f->kfocus ? ui_form_get(f, f->kfocus) : NULL;
    bool was = f->kring;
    f->kring = false;
    if (!was || !k || !visible(k)) {
        return;
    }
    ui_rect_t r = ring_rect(k);
    ui_rect_t old;
    if (spot_now(k, &old) || k->kind == UI_RICH) {
        draw_widget(f, k, false);
        return;
    }
    if (!pane_clip(f, k, &old)) {
        return;
    }
    if (!pane_of(f, k)) {
        ui_rect_t all = ui_rect(0, 0, ui_fb_width(), ui_app_height());
        ui_fb_set_clip(&all); /* an app given 240 rows: its ring may reach past them */
    }
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG);
    ui_fb_fill_rect(r.x, r.y, r.w, 2, bg);
    ui_fb_fill_rect(r.x, r.y + r.h - 2, r.w, 2, bg);
    ui_fb_fill_rect(r.x, r.y, 2, r.h, bg);
    ui_fb_fill_rect(r.x + r.w - 2, r.y, 2, r.h, bg);
    ui_fb_set_clip(&old);
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        ui_rect_t a = w->r;
        bool meets = a.x < r.x + r.w && r.x < a.x + a.w && a.y < r.y + r.h && r.y < a.y + a.h;
        if (meets && visible(w) && w->kind != UI_SPLIT) {
            ui_widget_t *p = pane_of(f, w);
            draw_widget(f, p ? p : w, false);
        }
    }
}

void ui_form_keys_at(ui_form_t *f, uint16_t id)
{
    f->kfocus = id;
    f->kauto = false;
    f->kgen = s_kgen;
}

void ui_keys_fresh(void)
{
    s_kgen = (uint8_t)((s_kgen + 1) % UI_KEYS_STAY);
}

void ui_form_key_focus(ui_form_t *f, uint16_t id)
{
    erase_ring(f);
    ui_widget_t *w = id ? ui_form_get(f, id) : NULL;
    f->kfocus = w ? id : 0;
    f->kauto = false;
    f->kgen = s_kgen;
    if (!w) {
        return;
    }
    if (ui_spots_on(f)) {
        ui_spots_off();
    }
    if (w->kind == UI_FIELD) {
        if (f->focus != id) {
            ui_form_set_focus(f, id);
        }
    } else if (f->focus) {
        ui_form_set_focus(f, 0); /* typing goes nowhere while a button has the focus */
    }
    ui_pane_reveal(f, w);
    f->kring = true;
    draw_widget(f, w, false);
}

/* Tab (dir 1) or Shift+Tab (-1): the next control that takes the focus, round. */
static void focus_step(ui_form_t *f, int dir)
{
    uint16_t cur = f->kring ? f->kfocus : (f->focus ? f->focus : f->kfocus);
    int at = -1;
    for (int i = 0; i < f->count; i++) {
        if (cur && f->widgets[i].id == cur) {
            at = i;
        }
    }
    for (int k = 1; k <= f->count; k++) {
        int i = at < 0 ? (dir > 0 ? k - 1 : f->count - k)
                       : ((at + dir * k) % f->count + f->count) % f->count;
        if (ui_form_focusable(&f->widgets[i])) {
            ui_form_key_focus(f, f->widgets[i].id);
            return;
        }
    }
}

static bool pen_down(ui_form_t *f, int x, int y);
static void pen_up(ui_form_t *f, int x, int y);
static void stepper_step(ui_widget_t *w, int part);
static void sync_table_scroll(ui_form_t *f, ui_widget_t *w);
static int way_to(ui_rect_t a, ui_rect_t b, int key);

/* Enter or Space on the focused control: what a tap on it does. */
static bool focus_press(ui_form_t *f, ui_widget_t *w)
{
    ui_rect_t s;
    ui_gadget_t *g = w->kind == UI_GADGET ? w->data : NULL;
    if (phone() && g && g->key) {
        bool done = g->key(w, KEY_OK);
        if (ui_form_active() == f) {
            draw_widget(f, w, false);
        }
        return done;
    }
    if (spot_now(w, &s)) {
        int x = s.x + s.w / 2, y = s.y + s.h / 2;
        if (pen_down(f, x, y)) {
            pen_up(f, x, y);
        }
        f->track = -1;
        if (ui_form_active() == f) { /* the tap may have gone to another screen */
            draw_widget(f, w, false);
        }
        return true;
    }
    switch (w->kind) {
    case UI_BUTTON:
    case UI_REPEAT:
    case UI_PUSH:
    case UI_CHECK:
    case UI_POPUP:
    case UI_SELECTOR: {
        int x = w->r.x + w->r.w / 2, y = w->r.y + w->r.h / 2;
        if (pen_down(f, x, y)) {
            pen_up(f, x, y);
        }
        f->track = -1;
        draw_widget(f, w, false);
        return true;
    }
    case UI_LIST: {
        ui_list_t *l = w->data;
        if (l->sel < 0 || l->sel >= l->count) {
            return true;
        }
        if ((w->style & (UI_S_LIST_CHECKS | UI_S_LIST_MULTI)) && l->checks) {
            l->checks[l->sel >> 3] ^= (uint8_t)(1u << (l->sel & 7));
            draw_widget(f, w, false);
        }
        evt_post_ctl(EVT_LST_SELECT, w->id, l->sel);
        return true;
    }
    case UI_TABLE: {
        ui_table_t *t = w->data;
        if (t->sel >= 0 && t->sel < t->rows) {
            ui_post_table(w->id, t->sel, t->key_col);
        }
        return true;
    }
    case UI_MONTH: {
        ui_month_t *m = w->data;
        if (m) {
            evt_post_ctl(EVT_CTL_SELECT, w->id, m->day);
        }
        return true;
    }
    default:
        return false;
    }
}

/* An arrow key on the focused control; false if it has no use for it. */
static bool focus_arrow(ui_form_t *f, ui_widget_t *w, int key)
{
    ui_rect_t from, to;
    ui_gadget_t *gd = w->kind == UI_GADGET ? w->data : NULL;
    if (phone() && gd && gd->key) {
        bool moved = gd->key(w, key);
        if (moved) {
            draw_widget(f, w, false);
        }
        return moved;
    }
    if (w->kind == UI_RICH) { /* its links in the order they are read */
        int i = spot_now(w, &from) ? spot_at(w) : -1, next = i + (key == KEY_DOWN ? 1 : -1);
        if (i < 0 || (key != KEY_UP && key != KEY_DOWN) || !spot_rect(w, next, &to)) {
            return false;
        }
        spot_set(w, next);
        draw_widget(f, w, false);
        return true;
    }
    if (spot_now(w, &from)) {
        int best = -1, near = 0;
        for (int i = 0; spot_rect(w, i, &to); i++) {
            int d = i == spot_at(w) ? -1 : way_to(from, to, key);
            if (d >= 0 && (best < 0 || d < near)) {
                best = i;
                near = d;
            }
        }
        if (best >= 0) {
            spot_set(w, best);
            draw_widget(f, w, false);
        }
        return best >= 0;
    }
    bool up = key == KEY_UP, down = key == KEY_DOWN;
    bool left = key == KEY_LEFT, right = key == KEY_RIGHT;
    switch (w->kind) {
    case UI_LIST: {
        ui_list_t *l = w->data;
        if ((!up && !down) || l->count <= 0 ||
            (phone() && l->sel == (up ? 0 : l->count - 1))) { /* on to the next control */
            return false;
        }
        int s = l->sel < 0 ? 0 : clampi(l->sel + (down ? 1 : -1), 0, l->count - 1);
        while (l->skip && s >= 0 && s < l->count && l->skip(s)) {
            s += down || l->sel < 0 ? 1 : -1;
        }
        if (s < 0 || s >= l->count) { /* only headings that way: they come into sight */
            int top = s < 0 ? 0 : l->top;
            if (top != l->top) {
                l->top = (int16_t)top;
                draw_widget(f, w, false);
            }
            return false;
        }
        if (w->style & UI_S_LIST_DETAILS) {
            return false; /* nothing in it stays chosen */
        }
        ui_list_set_sel(f, w->id, s);
        return true;
    }
    case UI_TABLE: {
        ui_table_t *t = w->data;
        if ((!up && !down) || t->rows <= 0 || (phone() && t->sel == (up ? 0 : t->rows - 1))) {
            return false;
        }
        t->sel = (int16_t)(t->sel < 0 ? 0 : clampi(t->sel + (down ? 1 : -1), 0, t->rows - 1));
        int vis = t->row_h ? (w->r.h - table_head_h(t)) / t->row_h : 1;
        vis = vis < 1 ? 1 : vis;
        if (t->sel < t->top) {
            t->top = t->sel;
        } else if (t->sel >= t->top + vis) {
            t->top = (int16_t)(t->sel - vis + 1);
        }
        draw_widget(f, w, false);
        sync_table_scroll(f, w);
        return true;
    }
    case UI_TABS: {
        ui_list_t *l = w->data;
        int n = w->style == UI_S_TABS_SWATCH ? 8 : l->count;
        if ((!left && !right) || n <= 0) {
            return false;
        }
        int t = clampi(l->sel + (right ? 1 : -1), 0, n - 1);
        if (t != l->sel) {
            l->sel = (int16_t)t;
            evt_post_ctl(EVT_LST_SELECT, w->id, t);
            draw_widget(f, w, false);
        }
        return true;
    }
    case UI_SLIDER: {
        ui_range_t *g = w->data;
        bool vert = (w->style & UI_S_SLIDER_VERTICAL) != 0;
        bool more = vert ? up : right, less = vert ? down : left;
        if (!more && !less) {
            return false;
        }
        int step = (w->style & UI_S_SLIDER_STARS) || g->step <= 0 ? 1 : g->step;
        int v = range_clamp(g, g->value + (more ? step : -step));
        if (v != g->value) {
            g->value = (int16_t)v;
            evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
        }
        draw_widget(f, w, false);
        return true;
    }
    case UI_STEPPER:
        if (phone() && (up || down)) {
            return false;
        }
        stepper_step(w, up || right ? PART_UP : PART_DOWN);
        draw_widget(f, w, false);
        return true;
    case UI_MONTH: {
        ui_month_t *m = w->data;
        if (!m) {
            return false;
        }
        int d = m->day + (left ? -1 : right ? 1 : (w->style & UI_S_MONTH_WEEK) ? 0 : up ? -7 : 7);
        int n = dt_days_in_month(m->year, m->month);
        if (phone() && (up || down) && (d < 1 || d > n || d == m->day)) {
            return false;
        }
        if (w->style & UI_S_MONTH_WEEK) { /* within the week shown */
            int wd = dt_weekday(m->year, m->month, m->day);
            int lo = m->day - wd, hi = m->day + 6 - wd;
            lo = lo < 1 ? 1 : lo;
            hi = hi > n ? n : hi;
            d = clampi(d, lo, hi);
        }
        m->day = (int8_t)clampi(d, 1, n);
        draw_widget(f, w, false);
        return true;
    }
    default:
        return false;
    }
}

/* ---- Widget access --------------------------------------------------------------------- */

ui_widget_t *ui_form_get(ui_form_t *f, uint16_t id)
{
    for (int i = 0; i < f->count; i++) {
        if (f->widgets[i].id == id) {
            return &f->widgets[i];
        }
    }
    return NULL;
}

void ui_form_draw_widget(ui_form_t *f, uint16_t id)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (w) {
        draw_widget(f, w, false);
    }
}

void ui_form_show(ui_form_t *f, uint16_t id, bool show)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w) {
        return;
    }
    if (show) {
        w->flags &= (uint8_t)~UI_F_HIDDEN;
        draw_widget(f, w, false);
    } else {
        w->flags |= UI_F_HIDDEN;
        ui_form_erase(f, w);
    }
}

void ui_form_set_on(ui_form_t *f, uint16_t id, bool on)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w) {
        return;
    }
    bool radio = w->kind == UI_CHECK && w->style == UI_S_CHECK_RADIO;
    if (on && (w->kind == UI_PUSH || radio) && w->group) {
        for (int i = 0; i < f->count; i++) {
            ui_widget_t *o = &f->widgets[i];
            if (o != w && o->kind == w->kind && o->group == w->group && (o->flags & UI_F_ON)) {
                o->flags &= (uint8_t)~UI_F_ON;
                draw_widget(f, o, false);
            }
        }
    }
    if (on) {
        w->flags |= UI_F_ON;
    } else {
        w->flags &= (uint8_t)~UI_F_ON;
    }
    draw_widget(f, w, false);
}

bool ui_form_is_on(ui_form_t *f, uint16_t id)
{
    ui_widget_t *w = ui_form_get(f, id);
    return w && (w->flags & UI_F_ON);
}

void ui_form_set_text(ui_form_t *f, uint16_t id, const char *text)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (w) {
        w->text = text;
        draw_widget(f, w, false);
    }
}

void ui_form_set_focus(ui_form_t *f, uint16_t id)
{
    uint16_t old = f->focus;
    f->focus = id;
    if (id && phone()) { /* the keys go on from there */
        if (ui_spots_on(f)) {
            ui_spots_off();
        }
        f->kfocus = id;
        f->kring = true;
    }
    if (old && old != id) {
        ui_form_draw_widget(f, old);
    }
    if (id) {
        ui_widget_t *w = ui_form_get(f, id);
        if (w) {
            ui_pane_reveal(f, w);
        }
        ui_form_draw_widget(f, id);
    }
}

/* ---- Scroll bars and links ------------------------------------------------------------- */

void ui_scroll_set(ui_form_t *f, uint16_t id, int value, int min, int max, int page)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_SCROLL) {
        return;
    }
    ui_scroll_t *s = w->data;
    if (max < min) {
        max = min;
    }
    s->min = (int16_t)min;
    s->max = (int16_t)max;
    s->value = (int16_t)clampi(value, min, max);
    s->page = (int16_t)(page > 0 ? page : 1);
    draw_widget(f, w, false);
}

/* After a field or table scrolls, update the scroll bar linked to it. */
static void sync_field_scroll(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    if (!fd->scroll_id) {
        return;
    }
    int n = field_layout(w), vis = field_visible_lines(w);
    ui_scroll_set(f, fd->scroll_id, fd->top, 0, n - vis, vis > 1 ? vis - 1 : 1);
}

static void sync_table_scroll(ui_form_t *f, ui_widget_t *w)
{
    ui_table_t *t = w->data;
    if (!t->scroll_id) {
        return;
    }
    int vis = ui_table_visible_rows(w);
    ui_scroll_set(f, t->scroll_id, t->top, 0, t->rows - vis, vis > 1 ? vis - 1 : 1);
}

/* A scroll bar moved: scroll whatever field or table is linked to it. */
static void scroll_linked(ui_form_t *f, ui_widget_t *sb)
{
    const ui_scroll_t *s = sb->data;
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_FIELD && ((ui_field_t *)w->data)->scroll_id == sb->id) {
            ui_field_t *fd = w->data;
            fd->top = (uint16_t)s->value;
            /* Keep the cursor inside the visible lines so drawing does not scroll back. */
            int n = field_layout(w), vis = field_visible_lines(w);
            int cl = cursor_line(fd, n);
            if (cl < fd->top) {
                fd->cursor = s_ls[fd->top];
            } else if (cl >= fd->top + vis) {
                int last = fd->top + vis - 1;
                fd->cursor = (uint16_t)(s_ls[last] + line_len(fd, last));
            }
            draw_widget(f, w, false);
        } else if (w->kind == UI_TABLE && ((ui_table_t *)w->data)->scroll_id == sb->id) {
            ((ui_table_t *)w->data)->top = s->value;
            draw_widget(f, w, false);
        }
    }
}

static void scroll_step(ui_form_t *f, ui_widget_t *w, int delta)
{
    ui_scroll_t *s = w->data;
    int v = clampi(s->value + delta, s->min, s->max);
    if (v == s->value) {
        return;
    }
    s->value = (int16_t)v;
    draw_widget(f, w, false);
    scroll_linked(f, w);
    evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
}

/* ---- Fields ---------------------------------------------------------------------------- */

void ui_field_show_span(ui_form_t *f, uint16_t id, int a, int b)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_FIELD) {
        return;
    }
    ui_field_t *fd = w->data;
    a = a < 0 ? 0 : a > fd->len ? fd->len : a;
    b = b < a ? a : b > fd->len ? fd->len : b;
    if (fd->sel_start == a && fd->sel_end == b && (a == b || fd->cursor == b)) {
        return;
    }
    if (a < b) {
        fd->cursor = (uint16_t)b; /* drawing keeps it, so the span, in view */
    }
    fd->sel_start = (uint16_t)a;
    fd->sel_end = (uint16_t)b;
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
}

int ui_field_top_at(const ui_form_t *f, uint16_t id)
{
    ui_widget_t *w = ui_form_get((ui_form_t *)f, id);
    if (!w || w->kind != UI_FIELD) {
        return 0;
    }
    const ui_field_t *fd = w->data;
    int n = field_layout(w);
    return fd->top < n ? s_ls[fd->top] : 0;
}

void ui_field_set_text(ui_form_t *f, uint16_t id, const char *text)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_FIELD) {
        return;
    }
    ui_field_t *fd = w->data;
    size_t n = strlen(text);
    if (n >= fd->cap) {
        n = (size_t)utf8_clip(text, (int)fd->cap - 1); /* never half a character */
    }
    memcpy(fd->buf, text, n);
    fd->buf[n] = '\0';
    fd->len = (uint16_t)n;
    fd->cursor = (uint16_t)n;
    fd->top = 0;
    fd->sel_start = fd->sel_end = 0;
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
}

/* ---- Kana (ui/kana.h) ----
 * The letters of an unfinished syllable are in the text already, just before the cursor. */
static struct {
    const ui_field_t *fd;
    uint16_t end;  /* where they end: the cursor */
    uint16_t from; /* where the kana typed since the last choice of kanji begin */
    uint8_t n;
} s_kana;

/* The suggestion while typing kana (kana_suggestion below). */
static struct {
    const ui_field_t *fd;
    char typed[KANJI_BYTES + 1]; /* the kana it was looked up for */
    int from;                    /* bytes of them it replaces, from their end */
    char text[KANJI_TEXT], reading[KANJI_BYTES + 1];
    bool pen; /* kana typing ended by the pen going down: it stays for that tap */
} s_ksug;

static bool kana_on(const ui_field_t *fd)
{
    ui_alphabet_t a = ui_stroke_alphabet();
    return (a == UI_ALPHA_HIRAGANA || a == UI_ALPHA_KATAKANA) && fd->editable && !fd->secret &&
           !fd->numeric && !fd->no_words;
}

static int kana_waiting(const ui_field_t *fd)
{
    return s_kana.fd == fd && s_kana.end == fd->cursor && s_kana.n <= fd->cursor ? s_kana.n : 0;
}

/* Types ch (0: only ends the syllable) into fd; false if there is no room. */
static bool kana_type(ui_field_t *fd, unsigned ch)
{
    s_ksug.pen = false;
    int np = kana_waiting(fd), start = fd->cursor - np, rest;
    uint32_t before = start > 0 ? utf8_decode(fd->buf + utf8_prev(fd->buf, start), -1, NULL) : 0;
    char out[KANA_OUT];
    int n = ui_kana_type(fd->buf + start, np, before, ch,
                         ui_stroke_alphabet() == UI_ALPHA_KATAKANA, out, &rest);
    if (!field_replace(fd, start, fd->cursor, out, n)) {
        return false;
    }
    if (s_kana.fd != fd || s_kana.end != start + np) {
        s_kana.from = (uint16_t)start;
    }
    s_kana.fd = fd;
    s_kana.end = fd->cursor;
    s_kana.n = (uint8_t)rest;
    return true;
}

/* The field is left, or used as it is: a last "n" is ん. */
static void kana_finish(ui_form_t *f)
{
    ui_widget_t *w = f->focus ? ui_form_get(f, f->focus) : NULL;
    if (!w || w->kind != UI_FIELD || w->data != s_kana.fd) {
        s_kana.fd = NULL;
        return;
    }
    ui_field_t *fd = w->data;
    s_ksug.pen = s_ksug.fd == fd && s_ksug.text[0] && s_kana.end == fd->cursor;
    if (kana_waiting(fd) == 1 && fd->buf[fd->cursor - 1] == 'n' && kana_on(fd)) {
        ui_undo_note(fd, true);
        bool ok = kana_type(fd, 0);
        ui_undo_done(fd);
        if (ok) {
            draw_widget(f, w, false);
            evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
        }
    }
    s_kana.fd = NULL;
}

/* ---- Kanji (os/kanji.h, docs/kanji.md) ----
 * Space turns the kana typed last into phrases, in the text itself; the chosen one shows dark.
 * Space again or down: its next way to be written; a tap: all of them; left and right: the
 * other phrases; Backspace: the kana again; anything else keeps it. */
static struct {
    const ui_field_t *fd;
    uint16_t start, end, len; /* the phrases' place in the text, and the text's length */
    int8_t n, cur;
} s_conv;

static bool conv_on(const ui_field_t *fd)
{
    return fd && s_conv.fd == fd && fd->cursor == s_conv.end && fd->sel_start == fd->sel_end &&
           strlen(fd->buf) == s_conv.len;
}

/* Phrase i's bytes in the text. */
static void conv_place(int i, int *a, int *b)
{
    const kanji_work_t *k = kanji_work();
    *a = s_conv.start;
    for (int j = 0; j < i; j++) {
        *a += (int)strlen(k->seg[j].text);
    }
    *b = *a + (int)strlen(k->seg[i].text);
}

/* What shows dark: the selection, or the phrase being chosen. */
static bool field_marked(const ui_field_t *fd, bool focused, int *a, int *b)
{
    if (focused && conv_on(fd)) {
        conv_place(s_conv.cur, a, b);
        return true;
    }
    return ui_field_selection(fd, a, b);
}

static void conv_changed(ui_form_t *f, ui_widget_t *w)
{
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
    evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
}

/* Keeps the phrases as they are, and remembers the ones the user chose. */
static void conv_keep(ui_form_t *f)
{
    const ui_field_t *fd = s_conv.fd;
    if (!fd) {
        return;
    }
    bool on = conv_on(fd);
    s_conv.fd = NULL;
    if (!on) {
        return;
    }
    if (s_kana.fd == fd) {
        s_kana.from = s_kana.end = s_conv.end;
        s_kana.n = 0;
    }
    kanji_work_t *k = kanji_work();
    for (int i = 0; i < s_conv.n; i++) {
        if (k->changed[i]) {
            kanji_learn(k->kana + k->seg[i].start, k->seg[i].len, k->seg[i].text);
        }
    }
    ui_widget_t *w = f->focus ? ui_form_get(f, f->focus) : NULL;
    if (w && w->kind == UI_FIELD && w->data == fd) {
        draw_widget(f, w, false);
    }
}

/* Space: false if there are no kana before the cursor, or no dictionary. */
static bool conv_start(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    kanji_work_t *k = kanji_work();
    if (!k || ui_stroke_alphabet() != UI_ALPHA_HIRAGANA || s_kana.fd != fd ||
        s_kana.end != fd->cursor) {
        return false;
    }
    int a = fd->cursor;
    for (int n = 0; a > s_kana.from && n < KANJI_READ; n++) {
        int q = utf8_prev(fd->buf, a);
        uint32_t cp = utf8_decode(fd->buf + q, a - q, NULL);
        if (!((cp >= 0x3041 && cp <= 0x3096) || (cp >= 0x30A1 && cp <= 0x30F6) || cp == 0x30FC)) {
            break;
        }
        a = q;
    }
    int len = fd->cursor - a;
    if (len <= 0) {
        return false;
    }
    int n = kanji_convert(fd->buf + a, len, k->seg, KANJI_SEGS);
    if (n <= 0) {
        return false;
    }
    memcpy(k->kana, fd->buf + a, (size_t)len);
    k->kana[len] = '\0';
    memset(k->changed, 0, sizeof(k->changed));
    ui_undo_note(fd, false);
    int at = a;
    bool ok = true;
    for (int i = 0, from = a; i < n && ok; i++) { /* a phrase at a time: the kana become it */
        int kl = k->seg[i].len, tl = (int)strlen(k->seg[i].text);
        ok = field_replace(fd, from, from + kl, k->seg[i].text, tl);
        from += tl;
        at = from;
    }
    ui_undo_done(fd);
    ui_undo_break();
    if (ok) {
        s_conv.fd = fd;
        s_conv.start = (uint16_t)a;
        s_conv.end = fd->cursor = (uint16_t)at;
        s_conv.len = fd->len;
        s_conv.n = (int8_t)n;
        s_conv.cur = 0;
    }
    conv_changed(f, w);
    return true;
}

static void conv_set(ui_form_t *f, ui_widget_t *w, const char *text)
{
    ui_field_t *fd = w->data;
    kanji_work_t *k = kanji_work();
    int a, b;
    conv_place(s_conv.cur, &a, &b);
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, a, b, text, (int)strlen(text));
    ui_undo_done(fd);
    ui_undo_break();
    if (!ok) {
        return;
    }
    snprintf(k->seg[s_conv.cur].text, KANJI_TEXT, "%s", text);
    k->changed[s_conv.cur] = true;
    s_conv.end = fd->cursor;
    s_conv.len = fd->len;
    conv_changed(f, w);
}

/* The current phrase's ways to be written; *at: the one it has. */
static int conv_options(int *at)
{
    kanji_work_t *k = kanji_work();
    const kanji_seg_t *g = &k->seg[s_conv.cur];
    int n = kanji_options(k->kana + g->start, g->len, k->option, KANJI_OPTIONS);
    *at = -1;
    for (int i = 0; i < n; i++) {
        *at = strcmp(k->option[i], g->text) ? *at : i;
    }
    return n;
}

static void conv_next(ui_form_t *f, ui_widget_t *w, int by)
{
    int at, n = conv_options(&at);
    if (n > 0) {
        at = at < 0 ? 0 : (at + by + n) % n;
        conv_set(f, w, kanji_work()->option[at]);
    }
}

/* The current phrase a kana shorter (by -1) or longer (+1): it keeps its likeliest writing for its
 * new reading, and the kana after it are converted again. False if it can't change so. */
static bool conv_resize(ui_form_t *f, ui_widget_t *w, int by)
{
    ui_field_t *fd = w->data;
    kanji_work_t *k = kanji_work();
    int cur = s_conv.cur, total = (int)strlen(k->kana);
    kanji_seg_t *g = &k->seg[cur];
    int end = g->start + g->len;
    end = by < 0 ? utf8_prev(k->kana, end) : end < total ? utf8_next(k->kana, end, total) : end;
    if (end <= g->start || end == g->start + g->len) {
        return false;
    }
    if (kanji_options(k->kana + g->start, end - g->start, k->option, KANJI_OPTIONS) <= 0) {
        return false;
    }
    int a, b;
    conv_place(cur, &a, &b);
    g->len = (uint8_t)(end - g->start);
    size_t tl0 = strnlen(k->option[0], KANJI_TEXT - 1); /* not snprintf: the same struct */
    memcpy(g->text, k->option[0], tl0);
    g->text[tl0] = '\0';
    int n = cur + 1;
    if (end < total) { /* the rest, converted again */
        int m = kanji_convert(k->kana + end, total - end, &k->seg[n], KANJI_SEGS - n);
        if (m <= 0) { /* as kana, then */
            m = 1;
            k->seg[n].start = 0;
            k->seg[n].len = (uint8_t)(total - end);
            int rl = total - end < KANJI_TEXT - 1 ? total - end : KANJI_TEXT - 1;
            memcpy(k->seg[n].text, k->kana + end, (size_t)rl);
            k->seg[n].text[rl] = '\0';
        }
        for (int i = n; i < n + m; i++) {
            k->seg[i].start = (uint8_t)(k->seg[i].start + end);
        }
        n += m;
    }
    for (int i = cur; i < n; i++) {
        k->changed[i] = i == cur; /* the user chose this one's reading: learn it */
    }
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, a, s_conv.end, "", 0);
    for (int i = cur, at = a; i < n && ok; i++) {
        int tl = (int)strlen(k->seg[i].text);
        ok = field_replace(fd, at, at, k->seg[i].text, tl);
        at += tl;
    }
    ui_undo_done(fd);
    ui_undo_break();
    s_conv.n = (int8_t)n;
    s_conv.end = fd->cursor;
    s_conv.len = fd->len;
    if (!ok) {
        s_conv.fd = NULL;
    }
    conv_changed(f, w);
    return true;
}

/* ---- Suggestions while typing kana: the likeliest word the last kana begin (os/kanji.h) ---- */


/* The suggestion for the kana before the cursor, its start into *start; NULL if none. The
 * longest run of the last kana that begins a word wins: all of them (two at least), else three or
 * more of the last. */
static const char *kana_suggestion(const ui_field_t *fd, int *start)
{
    if (s_ksug.pen && s_kana.fd != fd && s_ksug.fd == fd && s_ksug.text[0]) {
        int t = (int)strlen(s_ksug.typed);
        if (t <= fd->cursor && !memcmp(fd->buf + fd->cursor - t, s_ksug.typed, (size_t)t)) {
            *start = fd->cursor - s_ksug.from; /* the tap that may take it */
            return s_ksug.text;
        }
    }
    s_ksug.pen = false;
    if (s_kana.fd != fd || s_kana.end != fd->cursor || kana_waiting(fd) || conv_on(fd) ||
        !kanji_work()) {
        return NULL;
    }
    int a = fd->cursor, nk = 0;
    while (a > s_kana.from && nk < 8) { /* the last kana, eight at most */
        int q = utf8_prev(fd->buf, a);
        uint32_t cp = utf8_decode(fd->buf + q, a - q, NULL);
        if (!((cp >= 0x3041 && cp <= 0x3096) || (cp >= 0x30A1 && cp <= 0x30F6) || cp == 0x30FC)) {
            break;
        }
        a = q;
        nk++;
    }
    int len = fd->cursor - a;
    if (nk < 2) {
        return NULL;
    }
    if (s_ksug.fd != fd || (int)strlen(s_ksug.typed) != len || memcmp(s_ksug.typed, fd->buf + a, (size_t)len)) {
        s_ksug.fd = fd;
        memcpy(s_ksug.typed, fd->buf + a, (size_t)len);
        s_ksug.typed[len] = '\0';
        s_ksug.text[0] = '\0';
        for (int b = a, tries = 0; nk >= (tries ? 3 : 2) && tries < 4; nk--, tries++) {
            /* all of them, then their last ones (three at least) */
            bool word;
            if (kanji_predict(fd->buf + b, fd->cursor - b, s_ksug.text, KANJI_TEXT, s_ksug.reading,
                              sizeof(s_ksug.reading), &word) > 0) {
                s_ksug.from = fd->cursor - b;
                break;
            }
            if (word) {
                break; /* a word already: its end alone is not looked at */
            }
            b = utf8_next(fd->buf, b, fd->cursor);
        }
    }
    if (!s_ksug.text[0]) {
        return NULL;
    }
    *start = fd->cursor - s_ksug.from;
    return s_ksug.text;
}

/* It was taken: the kana before it are kept as they are, and the word is learnt. */
static void kana_suggestion_taken(const ui_field_t *fd)
{
    kanji_learn(s_ksug.reading, (int)strlen(s_ksug.reading), s_ksug.text);
    s_ksug.fd = NULL;
    s_ksug.pen = false;
    if (s_kana.fd == fd) {
        s_kana.from = s_kana.end = fd->cursor;
        s_kana.n = 0;
    }
}

/* Backspace: the kana again. */
static void conv_undo(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    const char *kana = kanji_work()->kana;
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, s_conv.start, s_conv.end, kana, (int)strlen(kana));
    ui_undo_done(fd);
    ui_undo_break();
    s_conv.fd = NULL;
    if (ok) {
        s_kana.fd = fd;
        s_kana.from = s_conv.start;
        s_kana.end = fd->cursor;
        s_kana.n = 0;
    }
    conv_changed(f, w);
}

/* The arrow keys while phrases are chosen. */
static bool conv_key(ui_form_t *f, unsigned key)
{
    ui_widget_t *w = f->focus ? ui_form_get(f, f->focus) : NULL;
    if (!w || w->kind != UI_FIELD || !conv_on(w->data)) {
        return false;
    }
    if (key == KEY_DOWN || key == KEY_UP) {
        conv_next(f, w, key == KEY_DOWN ? 1 : -1);
    } else if (key == KEY_LEFT || key == KEY_RIGHT) {
        int c = s_conv.cur + (key == KEY_RIGHT ? 1 : -1);
        s_conv.cur = (int8_t)clampi(c, 0, s_conv.n - 1);
        draw_widget(f, w, false);
    } else {
        return false;
    }
    return true;
}

bool ui_field_put(ui_form_t *f, uint16_t id, const char *text)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_FIELD || !((ui_field_t *)w->data)->editable) {
        return false;
    }
    ui_field_t *fd = w->data;
    fd->len = (uint16_t)strlen(fd->buf);
    int a = fd->cursor > fd->len ? fd->len : fd->cursor, b = a, sa, sb;
    if (ui_field_selection(fd, &sa, &sb)) {
        a = sa;
        b = sb;
    }
    ui_undo_break();
    ui_undo_note(fd, false);
    fd->cursor = (uint16_t)b;
    bool ok = field_replace(fd, a, b, text, (int)strlen(text));
    ui_undo_done(fd);
    ui_undo_break();
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
    if (ok) {
        evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
    }
    return ok;
}

/* Return on a box line: the next line starts with a box too; on a box with nothing after
 * it, the box goes (the list ends). False: an ordinary Return. */
static bool field_mark_return(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    char next[24];
    bool clear;
    int ca, cb;
    int k = ui_mark_continue(fd->buf, fd->len, fd->cursor, next + 1, (int)sizeof(next) - 1,
                             &clear, &ca, &cb);
    if (!k && !clear) {
        return false;
    }
    ui_undo_break();
    ui_undo_note(fd, false);
    bool ok;
    if (clear) {
        ok = field_replace(fd, ca, cb, "", 0);
        fd->cursor = (uint16_t)ca;
    } else {
        next[0] = '\n';
        ok = field_replace(fd, fd->cursor, fd->cursor, next, k + 1); /* the cursor after it */
    }
    ui_undo_done(fd);
    ui_undo_break();
    if (ok) {
        draw_widget(f, w, false);
        sync_field_scroll(f, w);
        evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
    }
    return true;
}

bool ui_field_insert(ui_form_t *f, uint16_t id, unsigned ch)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_FIELD) {
        return false;
    }
    ui_field_t *fd = w->data;
    if (!fd->editable) {
        return false;
    }
    fd->len = (uint16_t)strlen(fd->buf);
    if (fd->cursor > fd->len) {
        fd->cursor = fd->len;
    }
    if (conv_on(fd)) {
        if (ch == ' ' && kana_on(fd)) {
            conv_next(f, w, 1);
            return true;
        }
        if (ch == '\b') {
            conv_undo(f, w);
            return true;
        }
        conv_keep(f);
        if (ch == '\n') {
            return true;
        }
    }
    if (ch == UI_KANA_MARK) { /* the kana page's key: another form of the kana typed last */
        int q = utf8_prev(fd->buf, fd->cursor);
        uint32_t cp = fd->cursor > 0 ? utf8_decode(fd->buf + q, fd->cursor - q, NULL) : 0;
        uint32_t to = ui_kana_mark(cp);
        char t[5];
        if (cp == to || fd->sel_start != fd->sel_end) {
            return false;
        }
        ui_undo_note(fd, true);
        field_replace(fd, q, fd->cursor, t, utf8_encode(to, t)); /* as long as the old one */
        ui_undo_done(fd);
        conv_changed(f, w);
        return true;
    }
    int sa, sb;
    bool sel = ui_field_selection(fd, &sa, &sb);
    if (ch == '\b' && sel) { /* backspace takes the selection */
        ui_field_delete_selection(fd);
    } else if (ch == '\b' && unfix_word(fd)) {
        /* the typed word put back */
    } else if (ch == '\b') {
        if (fd->cursor == 0) {
            return false;
        }
        ui_undo_note(fd, true);
        int prev = utf8_prev(fd->buf, fd->cursor), k = fd->cursor - prev; /* a whole character */
        if (s_kana.fd == fd && s_kana.end == fd->cursor) {
            s_kana.n = kana_waiting(fd) ? s_kana.n - 1 : 0;
            s_kana.end = (uint16_t)prev;
            s_kana.from = s_kana.from > prev ? (uint16_t)prev : s_kana.from;
        }
        memmove(fd->buf + prev, fd->buf + fd->cursor, fd->len - fd->cursor + 1u);
        fd->cursor = (uint16_t)prev;
        fd->len = (uint16_t)(fd->len - k);
    } else {
        const char *sug = ch == '\n' && f->focus == w->id ? field_suggestion(w) : NULL;
        if (sug) { /* Return takes the suggestion */
            ui_undo_note(fd, false);
            field_set_suggestion(w, sug);
            ui_undo_done(fd);
            draw_widget(f, w, false);
            evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
            return true;
        }
        if (ch == '\n') {
            kana_finish(f);
        }
        if (ch == '\n' && fd->marks && fd->multiline && !sel && field_mark_return(f, w)) {
            return true;
        }
        if ((ch == '\n' && !fd->multiline) || ch == 0x7F || (ch >= 0x80 && ch < 0xA0) ||
            (ch >= 0xD800 && ch <= 0xDFFF) || ch > 0x10FFFF || (ch < ' ' && ch != '\n')) {
            return false;
        }
        if (fd->numeric) {
            ch = ch == ',' ? '.' : ch; /* either decimal mark types a point */
            bool ok = (ch >= '0' && ch <= '9') ||
                      (ch == '-' && fd->cursor == 0 && !memchr(fd->buf, '-', fd->len)) ||
                      (ch == '.' && !memchr(fd->buf, '.', fd->len));
            if (!ok) {
                return false;
            }
        }
        if (ch != '\n' && ch < 0x80 && kana_on(fd)) {
            if (ch == ' ' && !sel) {
                if (kana_waiting(fd) == 1 && fd->buf[fd->cursor - 1] == 'n') {
                    ui_undo_note(fd, true);
                    kana_type(fd, 0);
                    ui_undo_done(fd);
                }
                if (conv_start(f, w)) {
                    return true;
                }
            }
            ui_undo_note(fd, true);
            if (sel) {
                ui_field_delete_selection(fd);
            }
            bool ok = kana_type(fd, ch);
            ui_undo_done(fd);
            draw_widget(f, w, false);
            sync_field_scroll(f, w);
            if (ok) {
                evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
            }
            return ok;
        }
        bool fixed = !sel && word_ended(w, ch);
        ui_undo_note(fd, true); /* typing replaces the selection: one step with the run */
        if (sel) {
            ui_field_delete_selection(fd);
        }
        char u[4];
        int k = utf8_encode(ch, u); /* stored as UTF-8: 1-4 bytes */
        if (fd->len + (unsigned)k >= fd->cap) {
            draw_widget(f, w, false);
            return sel; /* full */
        }
        memmove(fd->buf + fd->cursor + k, fd->buf + fd->cursor, fd->len - fd->cursor + 1u);
        memcpy(fd->buf + fd->cursor, u, (size_t)k);
        if (ch >= 0x3041 && ch <= 0x30FC) { /* a kana from the kana page: Space makes it kanji */
            if (s_kana.fd != fd || s_kana.end != fd->cursor) {
                s_kana.fd = fd;
                s_kana.from = fd->cursor;
            }
            s_kana.end = (uint16_t)(fd->cursor + k);
            s_kana.n = 0;
        }
        fd->cursor = (uint16_t)(fd->cursor + k);
        fd->len = (uint16_t)(fd->len + k);
        if (fixed) {
            s_fix.end = fd->cursor; /* Backspace now takes the correction back */
        } else if (s_fix.fd == fd) {
            s_fix.fd = NULL;
        }
    }
    ui_undo_done(fd);
    if (ch == '\n') {
        ui_undo_break(); /* each line its own step */
    }
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
    evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
    return true;
}

/* Puts the cursor at the character nearest to the pen. */
/* The text offset nearest the pen at px, py. */
static int field_pos_at(const ui_widget_t *w, int px, int py)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int n = field_layout(w);
    ui_rect_t a = field_area(w);
    int line = fd->top + (py < a.y ? -1 : (py - a.y) / fn->line_height);
    line = clampi(line, 0, n - 1);
    const char *s = fd->buf + s_ls[line];
    int len = line_len(fd, line);
    int best = len;
    for (int k = 0; k < len; k = utf8_next(s, k, len)) { /* character by character */
        int left = ui_text_width_n(fn, s, k);
        int right = ui_text_width_n(fn, s, utf8_next(s, k, len));
        if (px - (a.x + 1) < (left + right) / 2) {
            best = k;
            break;
        }
    }
    return s_ls[line] + best;
}

static int16_t s_sel_anchor; /* where the pen went down in a field: one end of the selection */

/* A field's selection when the pen came down on it: a tap clears it as always, but held still
 * the pen brings it back and its menu copies it (2026-12-17, user). */
static const ui_field_t *s_kept_fd;
static uint16_t s_kept_a, s_kept_b, s_kept_cur;
static int16_t s_kept_anchor;

/* Holding the pen on a row (UI_F_HOLD lists and tables). */
static uint64_t s_hold_at; /* when the hold is due; 0 = none */
static int16_t s_hold_x, s_hold_y;

void ui_form_set_hold_point(int x, int y)
{
    s_hold_x = (int16_t)x;
    s_hold_y = (int16_t)y;
}

void ui_form_hold_point(int *x, int *y)
{
    *x = s_hold_x;
    *y = s_hold_y;
}

static void hold_start(const ui_widget_t *w, int x, int y)
{
    s_hold_at = 0;
    if (w->flags & UI_F_HOLD) {
        s_hold_at = hal_time_ms() + UI_HOLD_MS;
        s_hold_x = (int16_t)x;
        s_hold_y = (int16_t)y;
        os_set_timeout(UI_HOLD_MS);
    }
}

/* The pen moved: a hold needs it still (a few pixels of wobble allowed). */
static void hold_moved(int x, int y)
{
    if (s_hold_at && (abs(x - s_hold_x) > 5 || abs(y - s_hold_y) > 5)) {
        s_hold_at = 0;
    }
}

/* A tick while a row is held: post EVT_ROW_HOLD once it is due. */
static void hold_tick(ui_form_t *f, ui_widget_t *w)
{
    if (!s_hold_at || !f->track_inside) {
        return;
    }
    uint64_t now = hal_time_ms();
    if (now < s_hold_at) {
        os_set_timeout((uint32_t)(s_hold_at - now));
        return;
    }
    s_hold_at = 0;
    evt_t e = {.type = EVT_ROW_HOLD};
    e.ctl.id = w->id;
    if (w->kind == UI_GADGET) {
        e.ctl.value = 0; /* where: ui_form_hold_point() */
    } else if (w->kind == UI_LIST) {
        e.ctl.value = f->track_part;
    } else {
        e.ctl.value = (int16_t)(f->track_part / 64);
        e.ctl.col = (int16_t)(f->track_part % 64);
    }
    if (e.ctl.value < 0) {
        return;
    }
    f->track = -1; /* lifting the pen now selects nothing */
    evt_post(&e);
}

/* The pen drags in a field: the selection runs from where it went down to here. */
static void field_drag(ui_form_t *f, ui_widget_t *w, int px, int py)
{
    ui_field_t *fd = w->data;
    if (fd->secret || f->focus != w->id) {
        return;
    }
    int at = field_pos_at(w, px, py), an = s_sel_anchor;
    int a = at < an ? at : an, b = at < an ? an : at;
    if (fd->cursor == at && fd->sel_start == a && fd->sel_end == b) {
        return;
    }
    fd->sel_start = (uint16_t)a;
    fd->sel_end = (uint16_t)b;
    fd->cursor = (uint16_t)at;
    draw_widget(f, w, false);
}

/* A tap on one of the phrases being chosen: all its ways to be written. -1 if on none. */
static int conv_tap(ui_form_t *f, ui_widget_t *w, int px, int py)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int n = field_layout(w);
    ui_rect_t r = field_area(w);
    int line = fd->top + (py < r.y ? -1 : (py - r.y) / fn->line_height);
    if (line < 0 || line >= n) {
        return -1;
    }
    for (int i = 0; i < s_conv.n; i++) {
        int a, b;
        conv_place(i, &a, &b);
        a = a < s_ls[line] ? s_ls[line] : a;
        b = b > s_ls[line] + line_len(fd, line) ? s_ls[line] + line_len(fd, line) : b;
        if (a >= b) {
            continue;
        }
        const char *s = fd->buf + s_ls[line];
        int x0 = r.x + 1 + ui_text_width_n(fn, s, a - s_ls[line]);
        int x1 = r.x + 1 + ui_text_width_n(fn, s, b - s_ls[line]);
        if (px < x0 || px > x1) {
            continue;
        }
        s_conv.cur = (int8_t)i;
        draw_widget(f, w, false);
        const char *items[KANJI_OPTIONS + 2];
        int at, k = conv_options(&at), wide = 40;
        int shorter = -1, longer = -1;
        const kanji_seg_t *g = &kanji_work()->seg[i];
        if (k > 0 && utf8_next(kanji_work()->kana + g->start, 0, g->len) < g->len) {
            shorter = k++;
        }
        if (k > 0 && g->start + g->len < (int)strlen(kanji_work()->kana)) {
            longer = k++;
        }
        for (int j = 0; j < k; j++) {
            items[j] = j == shorter ? tr("← Shorter") : j == longer ? tr("Longer →")
                                                                        : kanji_work()->option[j];
            int tw = ui_text_width(&ui_font_std, items[j]) + 12;
            wide = tw > wide ? tw : wide;
        }
        if (k > 0) {
            wide = wide > ui_app_width() - 4 ? ui_app_width() - 4 : wide;
            x0 = x0 + wide > ui_app_width() - 3 ? ui_app_width() - 3 - wide : x0;
            ui_list_t l = {.items = items, .count = (int16_t)k, .sel = (int16_t)at};
            int y = r.y + (line - fd->top + 1) * fn->line_height + 1;
            int c = ui_popup_list(&l, ui_rect(x0 < 1 ? 1 : x0, y, wide, 0), 10);
            if (c >= 0 && (c == shorter || c == longer)) {
                conv_resize(f, w, c == shorter ? -1 : 1);
            } else if (c >= 0) {
                conv_set(f, w, items[c]);
            }
        }
        return i;
    }
    return -1;
}

/* A tap on a field's box ticks it (or not), on a [[link]] posts EVT_FLD_LINK. True if it
 * was one: the pen is done with (no dragging or hold menu). */
static bool field_mark_tap(ui_form_t *f, ui_widget_t *w, int n, int px, int py)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    ui_rect_t a = field_area(w);
    int lh = fn->line_height, line = fd->top + (py - a.y) / lh;
    if (py < a.y || line >= n) {
        return false;
    }
    int ls = s_ls[line], ba, bb;
    const char *row = fd->buf + ls;
    int box = (ls == 0 || fd->buf[ls - 1] == '\n') ? ui_mark_box(fd->buf, fd->len, ls, &ba, &bb)
                                                    : UI_BOX_NONE;
    if (box && fd->editable) {
        int x0 = a.x + (ba > ls ? 1 + ui_text_width_n(fn, row, ba - ls) : 0);
        int x1 = a.x + 1 + ui_text_width_n(fn, row, bb - ls);
        if (px >= x0 - 2 && px <= x1 + 2) {
            ui_undo_break();
            ui_undo_note(fd, false);
            int cur = fd->cursor;
            field_replace(fd, bb - 2, bb - 1, box == UI_BOX_OPEN ? "x" : " ", 1);
            fd->cursor = (uint16_t)cur; /* the same length: the cursor stays */
            ui_undo_done(fd);
            ui_undo_break();
            f->track = -1;
            if (f->focus != w->id) {
                ui_form_set_focus(f, w->id);
            }
            draw_widget(f, w, false);
            evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
            return true;
        }
    }
    int at = field_pos_at(w, px, py), la, lb;
    if (at < fd->len && ui_mark_link_at(fd->buf, fd->len, at, &la, &lb)) {
        f->track = -1;
        evt_post_ctl(EVT_FLD_LINK, w->id, la);
        return true;
    }
    return false;
}

static void field_tap(ui_form_t *f, ui_widget_t *w, int px, int py)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    if (f->focus == w->id && conv_on(fd)) {
        if (conv_tap(f, w, px, py) >= 0) {
            return;
        }
        conv_keep(f);
    }
    if (w->style == UI_S_FIELD_COMBO && px >= w->r.x + w->r.w - UI_MORE_COMBO_W) {
        /* its arrow: the app side (pda_api.c) opens the choices */
        evt_post_ctl(EVT_POPUP_SELECT, w->id, -1);
        return;
    }
    if (w->style == UI_S_FIELD_SEARCH && fd->editable && fd->len > 0 &&
        px >= w->r.x + w->r.w - SEARCH_R) { /* the clear button */
        fd->buf[0] = '\0';
        fd->len = fd->cursor = fd->top = 0;
        if (f->focus != w->id) {
            ui_form_set_focus(f, w->id);
        }
        draw_widget(f, w, false);
        evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
        return;
    }
    int n = field_layout(w);
    ui_rect_t a = field_area(w);
    const char *sug = f->focus == w->id ? field_suggestion(w) : NULL;
    if (sug && px > a.x + 1 + ui_text_width(fn, fd->buf)) { /* on the suggestion: take it */
        field_set_suggestion(w, sug);
        draw_widget(f, w, false);
        evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
        return;
    }
    int ws, wcov;
    const char *word = f->focus == w->id ? word_suggestion(w, &ws, &wcov) : NULL;
    if (word) { /* on the rest of the suggested word: take it */
        int cl = cursor_line(fd, n);
        int cy = a.y + (cl - fd->top) * fn->line_height;
        int k = fd->cursor - s_ls[cl];
        int cx = a.x + (k > 0 ? 1 + ui_text_width_n(fn, fd->buf + s_ls[cl], k) : 0);
        if (py >= cy && py < cy + fn->line_height && px > cx &&
            px <= cx + 2 + ui_text_width(fn, word + wcov) && take_word_suggestion(f, w)) {
            return;
        }
    }
    if (fd->secret) { /* the stars give no place to aim at: the end */
        fd->cursor = fd->len;
        if (f->focus != w->id) {
            ui_form_set_focus(f, w->id);
        } else {
            draw_widget(f, w, false);
        }
        return;
    }
    if (fd->marks && field_mark_tap(f, w, n, px, py)) {
        return;
    }
    int at = field_pos_at(w, px, py);
    /* A second tap on the same place soon after: the word there. */
    static uint64_t last_ms;
    static const ui_field_t *last_fd;
    static int last_at = -1;
    uint64_t now = hal_time_ms();
    bool twice = last_fd == fd && at == last_at && now - last_ms < 400;
    last_ms = now;
    last_fd = fd;
    last_at = at;
    ui_undo_break();
    fd->cursor = (uint16_t)at;
    fd->sel_start = fd->sel_end = (uint16_t)at;
    if (twice) {
        int b = at, e = at;
        while (b > 0 && fd->buf[b - 1] != ' ' && fd->buf[b - 1] != '\n') {
            b--;
        }
        while (e < fd->len && fd->buf[e] != ' ' && fd->buf[e] != '\n') {
            e++;
        }
        fd->sel_start = (uint16_t)b;
        fd->sel_end = fd->cursor = (uint16_t)e;
        last_at = -1; /* a third tap starts again */
    }
    s_sel_anchor = (int16_t)fd->sel_start;
    if (f->focus != w->id) {
        ui_form_set_focus(f, w->id);
    } else {
        draw_widget(f, w, false);
    }
}

/* ---- Pen tracking ---------------------------------------------------------------------- */

/* Larger buttons (ui/theme.h): how far outside its frame a small control still takes a tap. */
#define TAP_SLOP 5

static bool slop_kind(const ui_widget_t *w)
{
    return w->kind == UI_BUTTON || w->kind == UI_REPEAT || w->kind == UI_PUSH ||
           w->kind == UI_CHECK || w->kind == UI_POPUP || w->kind == UI_SCROLL ||
           w->kind == UI_SELECTOR || w->kind == UI_STEPPER;
}

/* How far (x, y) is outside w's frame (0 inside). */
static int off_rect(const ui_widget_t *w, int x, int y)
{
    int dx = x < w->r.x ? w->r.x - x : x >= w->r.x + w->r.w ? x - (w->r.x + w->r.w - 1) : 0;
    int dy = y < w->r.y ? w->r.y - y : y >= w->r.y + w->r.h ? y - (w->r.y + w->r.h - 1) : 0;
    return dx > dy ? dx : dy;
}

/* The pen is on w: in its frame, or near enough with Larger buttons. */
static bool pen_on(const ui_widget_t *w, int x, int y)
{
    return ui_rect_contains(&w->r, x, y) ||
           (ui_big_taps() && slop_kind(w) && off_rect(w, x, y) <= TAP_SLOP);
}

static int hit_widget_exact(ui_form_t *f, int x, int y);

static int hit_widget(ui_form_t *f, int x, int y)
{
    int i = hit_widget_exact(f, x, y);
    if (i >= 0 || !ui_big_taps()) {
        return i;
    }
    int best = -1, best_d = TAP_SLOP + 1; /* on nothing: the nearest small control */
    for (int k = 0; k < f->count; k++) {
        ui_widget_t *w = &f->widgets[k];
        if (!visible(w) || !slop_kind(w) || pane_of(f, w)) {
            continue;
        }
        int d = off_rect(w, x, y);
        if (d < best_d) {
            best = k;
            best_d = d;
        }
    }
    return best;
}

static int hit_widget_exact(ui_form_t *f, int x, int y)
{
    /* Panes last: the widgets in one may come before it in the list. */
    for (int k = 0; k < 2 * f->count; k++) {
        int i = f->count - 1 - k % f->count;
        ui_widget_t *w = &f->widgets[i];
        if ((w->kind == UI_PANE || w->kind == UI_SPLIT) != (k >= f->count)) {
            continue;
        }
        bool inert = w->kind == UI_LABEL || w->kind == UI_PROGRESS || w->kind == UI_BITMAP ||
                     w->kind == UI_CHART || w->kind == UI_ICON || w->kind == UI_QR;
        if (visible(w) && !inert && ui_rect_contains(&w->r, x, y)) {
            ui_widget_t *p = pane_of(f, w);
            if (p) {
                ui_rect_t v = ui_pane_view(p);
                if (!visible(p) || !ui_rect_contains(&v, x, y)) {
                    continue; /* scrolled out of sight */
                }
            }
            return i;
        }
    }
    return -1;
}

static int scroll_part(const ui_widget_t *w, int y)
{
    if (w->style == UI_S_SCROLL_ARROWS) {
        return y < w->r.y + w->r.h / 2 ? PART_UP : PART_DOWN;
    }
    int ty, th, tby, tbh;
    scroll_geometry(w, &ty, &th, &tby, &tbh);
    if (y < ty) {
        return PART_UP;
    }
    if (y >= ty + th) {
        return PART_DOWN;
    }
    if (y < tby) {
        return PART_PAGE_UP;
    }
    if (y >= tby + tbh) {
        return PART_PAGE_DOWN;
    }
    return PART_THUMB;
}

static void scroll_do_part(ui_form_t *f, ui_widget_t *w, int part)
{
    const ui_scroll_t *s = w->data;
    int page = s->page > 0 ? s->page : 1;
    switch (part) {
    case PART_UP:
        scroll_step(f, w, -1);
        break;
    case PART_DOWN:
        scroll_step(f, w, 1);
        break;
    case PART_PAGE_UP:
        scroll_step(f, w, -page);
        break;
    case PART_PAGE_DOWN:
        scroll_step(f, w, page);
        break;
    default:
        break;
    }
}

static void scroll_drag(ui_form_t *f, ui_widget_t *w, int y)
{
    ui_scroll_t *s = w->data;
    int ty, th, tby, tbh;
    scroll_geometry(w, &ty, &th, &tby, &tbh);
    int span = th - tbh;
    if (span <= 0) {
        return;
    }
    /* track_part holds the pen's offset into the thumb, plus PART_THUMB * 1000. */
    int grab = f->track_part - PART_THUMB * 1000;
    int pos = clampi(y - grab - ty, 0, span);
    int v = s->min + (pos * (s->max - s->min) + span / 2) / span;
    scroll_step(f, w, v - s->value);
}

/* ---- Text views (UI_S_FIELD_VIEW): their own scroll bar ------------------------------- */

static void view_to(ui_form_t *f, ui_widget_t *w, int top)
{
    ui_scroll_t sb;
    view_bar(w, &sb);
    top = clampi(top, 0, sb.max);
    ui_field_t *fd = w->data;
    if (top != fd->top) {
        fd->top = (uint16_t)top;
        draw_widget(f, w, false);
    }
}

static void view_part(ui_form_t *f, ui_widget_t *w, int part)
{
    ui_scroll_t sb;
    view_bar(w, &sb);
    int step = part == PART_UP          ? -1
               : part == PART_DOWN      ? 1
               : part == PART_PAGE_UP   ? -sb.page
               : part == PART_PAGE_DOWN ? sb.page
                                        : 0;
    view_to(f, w, sb.value + step);
}

static bool view_pen_down(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_scroll_t sb;
    ui_widget_t bar = view_bar(w, &sb);
    if (x < bar.r.x || sb.max <= 0) {
        return false;
    }
    int part = scroll_part(&bar, y);
    if (part == PART_THUMB) {
        int ty, th, tby, tbh;
        scroll_geometry(&bar, &ty, &th, &tby, &tbh);
        f->track_part = (int16_t)(PART_THUMB * 1000 + (y - tby));
    } else {
        f->track_part = (int16_t)part;
        view_part(f, w, part);
        os_set_timeout(REPEAT_FIRST);
    }
    return true;
}

static void view_drag(ui_form_t *f, ui_widget_t *w, int y)
{
    ui_scroll_t sb;
    ui_widget_t bar = view_bar(w, &sb);
    int ty, th, tby, tbh;
    scroll_geometry(&bar, &ty, &th, &tby, &tbh);
    int span = th - tbh;
    if (span > 0) {
        int pos = clampi(y - (f->track_part - PART_THUMB * 1000) - ty, 0, span);
        view_to(f, w, (pos * sb.max + span / 2) / span);
    }
}

/* ---- Panes ----------------------------------------------------------------------------- */

#define PANE_LINE 16                      /* an arrow's step */
#define PANE_DRAG (PART_THUMB * 1000 - 1) /* track_part: the pen drags the content */
static int16_t s_pane_y;                  /* the pen's last y while dragging content */

static ui_widget_t *pane_of(ui_form_t *f, const ui_widget_t *w)
{
    if (!f || !w->pane || w->kind == UI_PANE) {
        return NULL;
    }
    ui_widget_t *p = ui_form_get(f, w->pane);
    return p && p->kind == UI_PANE && p->data ? p : NULL;
}

static int pane_inset(const ui_widget_t *p)
{
    return p->style == UI_S_PANE_FRAME ? 1 : 0;
}

ui_rect_t ui_pane_view(const ui_widget_t *p)
{
    int in = pane_inset(p);
    int w = p->r.w - 2 * in - UI_PANE_BAR_W;
    return ui_rect(p->r.x + in, p->r.y + in, w < 0 ? 0 : w, p->r.h - 2 * in);
}

/* A scroll bar over the pane's strip, to draw and hit-test with the scroll bar's code. */
static ui_widget_t pane_bar(ui_widget_t *p)
{
    int in = pane_inset(p);
    return (ui_widget_t){.kind = UI_SCROLL,
                         .r = ui_rect(p->r.x + p->r.w - in - UI_PANE_BAR_W, p->r.y + in,
                                      UI_PANE_BAR_W, p->r.h - 2 * in),
                         .data = &((ui_pane_t *)p->data)->sb};
}

static void pane_move(ui_form_t *f, ui_widget_t *p, int v)
{
    ui_pane_t *pn = p->data;
    int d = v - pn->sb.value;
    if (!d) {
        return;
    }
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->pane == p->id && w != p) {
            w->r.y = (int16_t)(w->r.y - d);
        }
    }
    pn->sb.value = (int16_t)v;
}

/* Measure the content (its visible widgets) and keep the scroll inside it. */
static void pane_measure(ui_form_t *f, ui_widget_t *p)
{
    ui_pane_t *pn = p->data;
    ui_rect_t v = ui_pane_view(p);
    int bottom = 0;
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->pane == p->id && w != p && visible(w)) {
            int b = w->r.y + w->r.h - v.y + pn->sb.value;
            bottom = b > bottom ? b : bottom;
        }
    }
    int mx = bottom > 0 ? bottom + 2 - v.h : 0; /* a little room under the last */
    pn->sb.min = 0;
    pn->sb.max = (int16_t)clampi(mx, 0, 32767);
    pn->sb.page = (int16_t)(v.h > 2 * PANE_LINE ? v.h - PANE_LINE : (v.h > 0 ? v.h : 1));
    if (pn->sb.value > pn->sb.max) {
        pane_move(f, p, pn->sb.max);
    }
}

static void draw_pane(ui_form_t *f, ui_widget_t *p)
{
    pane_measure(f, p);
    ui_fb_fill_rect(p->r.x, p->r.y, p->r.w, p->r.h, ui_role(UI_ROLE_FORM_BG));
    if (p->style == UI_S_PANE_FRAME) {
        ui_fb_rect(p->r.x, p->r.y, p->r.w, p->r.h, ui_role(UI_ROLE_FRAME));
    }
    ui_widget_t bar = pane_bar(p);
    draw_scroll(&bar);
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->pane == p->id && w != p) {
            draw_widget(f, w, false);
        }
    }
}

int ui_pane_scroll(ui_form_t *f, uint16_t id, int value)
{
    ui_widget_t *p = ui_form_get(f, id);
    if (!p || p->kind != UI_PANE || !p->data) {
        return 0;
    }
    pane_measure(f, p);
    ui_pane_t *pn = p->data;
    int v = clampi(value, 0, pn->sb.max);
    if (v != pn->sb.value) {
        pane_move(f, p, v);
        draw_widget(f, p, false);
    }
    return v;
}

void ui_pane_reveal(ui_form_t *f, ui_widget_t *w)
{
    ui_widget_t *p = pane_of(f, w);
    if (!p) {
        return;
    }
    ui_rect_t v = ui_pane_view(p);
    int value = ((ui_pane_t *)p->data)->sb.value;
    if (w->r.y < v.y) {
        value -= v.y - w->r.y;
    } else if (w->r.y + w->r.h > v.y + v.h) {
        int under = w->r.y + w->r.h - (v.y + v.h), top = w->r.y - v.y;
        value += under < top ? under : top; /* its top stays in sight if it is too tall */
    }
    ui_pane_scroll(f, p->id, value);
}

void ui_form_erase(ui_form_t *f, ui_widget_t *w)
{
    ui_rect_t old;
    if (pane_clip(f, w, &old)) {
        ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
        ui_fb_set_clip(&old);
    }
}

/* The pen on a pane (not on a widget in it): its scroll bar, or dragging its content. */
static void pane_pen_down(ui_form_t *f, ui_widget_t *p, int x, int y)
{
    ui_pane_t *pn = p->data;
    ui_widget_t bar = pane_bar(p);
    if (!ui_rect_contains(&bar.r, x, y)) {
        f->track_part = PANE_DRAG;
        s_pane_y = (int16_t)y;
        return;
    }
    pane_measure(f, p);
    int part = scroll_part(&bar, y);
    if (pn->sb.max <= 0) {
        f->track = -1; /* nothing to scroll */
    } else if (part == PART_THUMB) {
        int ty, th, tby, tbh;
        scroll_geometry(&bar, &ty, &th, &tby, &tbh);
        f->track_part = (int16_t)(PART_THUMB * 1000 + (y - tby));
    } else {
        f->track_part = (int16_t)part;
        int step = part == PART_UP        ? -PANE_LINE
                   : part == PART_DOWN    ? PANE_LINE
                   : part == PART_PAGE_UP ? -pn->sb.page
                                          : pn->sb.page;
        ui_pane_scroll(f, p->id, pn->sb.value + step);
        os_set_timeout(REPEAT_FIRST);
    }
}

static void pane_pen_move(ui_form_t *f, ui_widget_t *p, int y)
{
    ui_pane_t *pn = p->data;
    if (f->track_part == PANE_DRAG) {
        ui_pane_scroll(f, p->id, pn->sb.value + s_pane_y - y);
        s_pane_y = (int16_t)y;
    } else if (f->track_part >= PART_THUMB * 1000) {
        ui_widget_t bar = pane_bar(p);
        int ty, th, tby, tbh;
        scroll_geometry(&bar, &ty, &th, &tby, &tbh);
        int span = th - tbh;
        if (span > 0) {
            int pos = clampi(y - (f->track_part - PART_THUMB * 1000) - ty, 0, span);
            ui_pane_scroll(f, p->id, (pos * pn->sb.max + span / 2) / span);
        }
    }
}

/* A held arrow or track: keep scrolling. */
static void pane_repeat(ui_form_t *f, ui_widget_t *p)
{
    ui_pane_t *pn = p->data;
    int part = f->track_part;
    if (part <= PART_NONE || part >= PART_THUMB) {
        return;
    }
    int step = part == PART_UP        ? -PANE_LINE
               : part == PART_DOWN    ? PANE_LINE
               : part == PART_PAGE_UP ? -pn->sb.page
                                      : pn->sb.page;
    ui_pane_scroll(f, p->id, pn->sb.value + step);
    os_set_timeout(REPEAT_NEXT);
}

/* ---- Styled text views (UI_RICH) -------------------------------------------------------- */

#define RICH_LINK (PANE_DRAG - 1) /* track_part: a link is held (s_rich_link) */
#define RICH_STEP 16              /* an arrow's step */
static uint16_t s_rich_link;

static ui_widget_t rich_bar(ui_widget_t *w, ui_scroll_t *sb)
{
    ui_rich_t *rt = w->data;
    ui_rect_t a = ui_rich_area(w);
    *sb = (ui_scroll_t){.value = rt->top,
                        .min = 0,
                        .max = (int16_t)ui_rich_max_top(w),
                        .page = (int16_t)(a.h > 2 * RICH_STEP ? a.h - RICH_STEP : RICH_STEP)};
    int in = w->style == UI_S_RICH_FRAME ? 1 : 0;
    return (ui_widget_t){.kind = UI_SCROLL,
                         .r = ui_rect(ui_left_handed() ? w->r.x + in
                                                       : w->r.x + w->r.w - in - UI_PANE_BAR_W,
                                      w->r.y + in, UI_PANE_BAR_W, w->r.h - 2 * in),
                         .data = sb};
}

static void draw_rich(const ui_form_t *f, ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (w->style == UI_S_RICH_FRAME) {
        ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    }
    ui_rich_t *rt = w->data;
    if (!rt) {
        return;
    }
    ui_rect_t at;
    rt->keyed = f && f->kring && f->kfocus == w->id && spot_now(w, &at);
    ui_rich_paint(w);
    if (rt->bar > 0) {
        ui_scroll_t sb;
        ui_widget_t bar = rich_bar(w, &sb);
        draw_scroll(&bar);
    }
}

/* ---- Two sides (UI_SPLIT, revision 27) ---------------------------------------------------- */

static int split_bar_h(void)
{
    return ui_font_bold.line_height + 4;
}

bool ui_split_both(const ui_widget_t *w)
{
    return w->style == UI_S_SPLIT_BOTH || (w->style != UI_S_SPLIT_ONE && w->r.w >= 320);
}

/* The list side's width when side by side: two fifths, at least 120, the details too. */
static int split_list_w(const ui_widget_t *w)
{
    int lw = w->r.w * 2 / 5;
    lw = lw < 120 ? 120 : lw;
    return lw > w->r.w - 121 ? w->r.w - 121 : lw;
}

ui_rect_t ui_split_side(const ui_widget_t *w, int side)
{
    ui_rect_t r = w->r;
    if (ui_split_both(w)) {
        int lw = split_list_w(w);
        return side == 0 ? ui_rect(r.x, r.y, lw, r.h)
                         : ui_rect(r.x + lw + 1, r.y, r.w - lw - 1, r.h);
    }
    if (side == 1) {
        int bh = split_bar_h();
        return ui_rect(r.x, r.y + bh, r.w, r.h - bh);
    }
    return r;
}

/* The Back bar's button. */
static ui_rect_t split_back_rect(const ui_widget_t *w)
{
    const char *t = tr_fixed(w->text && *w->text ? w->text : "Back");
    return ui_rect(w->r.x, w->r.y, ui_text_width(&ui_font_bold, t) + 18, split_bar_h() - 2);
}

/* The divider when side by side; the Back bar over the details when one at a time. */
static void draw_split(const ui_widget_t *w, bool pressed)
{
    const ui_split_t *sp = w->data;
    if (ui_split_both(w)) {
        ui_fb_vline(w->r.x + split_list_w(w), w->r.y, w->r.h, ui_role(UI_ROLE_FRAME));
        return;
    }
    if (!sp || sp->shown != 1) {
        return;
    }
    int bh = split_bar_h();
    const char *t = tr_fixed(w->text && *w->text ? w->text : "Back");
    ui_rect_t b = split_back_rect(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, bh, ui_role(UI_ROLE_FORM_BG));
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (pressed) {
        ui_fb_fill_rect(b.x, b.y, b.w, b.h, ui_role(UI_ROLE_SELECT_BG));
    }
    int cy = b.y + b.h / 2;
    for (int k = 0; k < 5; k++) { /* a left-pointing arrow */
        ui_fb_vline(b.x + 3 + k, cy - k, 2 * k + 1, fg);
    }
    ui_text_draw(&ui_font_bold, b.x + 12, ui_text_center_y(&ui_font_bold, b.y, b.h), t, fg);
    ui_fb_hline(w->r.x, w->r.y + bh - 2, w->r.w, ui_role(UI_ROLE_FRAME));
}

/* The Back bar's button under the pen? */
static bool split_back_at(const ui_widget_t *w, int x, int y)
{
    const ui_split_t *sp = w->data;
    if (ui_split_both(w) || !sp || sp->shown != 1) {
        return false;
    }
    ui_rect_t b = split_back_rect(w);
    return ui_rect_contains(&b, x, y);
}

/* ---- QR codes (UI_QR) -------------------------------------------------------------------- */

/* Black on white whatever the theme (readers want contrast), with the standard's quiet
 * zone of 4 modules, each module a whole number of pixels. */
static void draw_qr(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    const ui_qr_t *q = w->data;
    if (!q || q->size == 0) {
        return;
    }
    int side = w->r.w < w->r.h ? w->r.w : w->r.h;
    int px = q->size > 0 ? side / (q->size + 8) : 0;
    if (px < 1) { /* too long, or too small to show */
        ui_draw_text_centered(&ui_font_small, w->r, q->size > 0 ? "Too small" : "Too long",
                              ui_role(UI_ROLE_TEXT));
        return;
    }
    int full = (q->size + 8) * px;
    int x0 = w->r.x + (w->r.w - full) / 2, y0 = w->r.y + (w->r.h - full) / 2;
    ui_fb_fill_rect(x0, y0, full, full, UI_WHITE);
    int stride = (q->size + 7) / 8;
    for (int y = 0; y < q->size; y++) {
        for (int x = 0; x < q->size; x++) {
            if ((q->bits[y * stride + x / 8] >> (7 - x % 8)) & 1) {
                ui_fb_fill_rect(x0 + (x + 4) * px, y0 + (y + 4) * px, px, px, UI_BLACK);
            }
        }
    }
}

/* ---- Pictures (UI_IMAGE) ----------------------------------------------------------------- */

#define IMG_BTN 15 /* a zoom button's side */

static ui_rect_t image_view(const ui_widget_t *w)
{
    int in = (w->style & UI_S_IMAGE_FRAME) ? 1 : 0;
    return ui_rect(w->r.x + in, w->r.y + in, w->r.w - 2 * in, w->r.h - 2 * in);
}

/* On-screen pixels per 1000 of the picture's own. */
static long image_scale(const ui_image_t *im, ui_rect_t v)
{
    if (im->zoom) {
        return im->zoom * 10L;
    }
    long sx = v.w * 1000L / im->iw, sy = v.h * 1000L / im->ih;
    long s = sx < sy ? sx : sy;
    return s > 1000 ? 1000 : s < 1 ? 1 : s;
}

/* The picture's size on screen at the zoom, and the pan kept inside it. */
static void image_fix(ui_image_t *im, ui_rect_t v, int *dw, int *dh)
{
    long s = image_scale(im, v);
    *dw = (int)(im->iw * s / 1000);
    *dh = (int)(im->ih * s / 1000);
    *dw = *dw < 1 ? 1 : *dw;
    *dh = *dh < 1 ? 1 : *dh;
    im->px = (int16_t)clampi(im->px, 0, *dw > v.w ? *dw - v.w : 0);
    im->py = (int16_t)clampi(im->py, 0, *dh > v.h ? *dh - v.h : 0);
}

static ui_rect_t image_button(const ui_widget_t *w, int which) /* 1 out, 2 in */
{
    ui_rect_t v = image_view(w);
    return ui_rect(v.x + v.w - (which == 2 ? 1 : 2) * (IMG_BTN + 2), v.y + v.h - IMG_BTN - 2,
                   IMG_BTN, IMG_BTN);
}

static void draw_image(ui_widget_t *w)
{
    ui_image_t *im = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (w->style & UI_S_IMAGE_FRAME) {
        ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    }
    ui_rect_t v = image_view(w);
    if (!im || !im->gray || !im->work) {
        if (im && im->message) {
            ui_draw_text_centered(&ui_font_small, v, im->message, ui_role(UI_ROLE_TEXT));
        }
        return;
    }
    int dw, dh;
    image_fix(im, v, &dw, &dh);
    int sw = dw < v.w ? dw : v.w, sh = dh < v.h ? dh : v.h; /* the part shown */
    sw = sw < im->work_w ? sw : im->work_w;
    sh = sh < im->work_h ? sh : im->work_h;
    int ox = v.x + (v.w - sw) / 2, oy = v.y + (v.h - sh) / 2;
    if (dw > v.w) {
        ox = v.x;
    }
    if (dh > v.h) {
        oy = v.y;
    }
    uint8_t *g = im->work;
    gray_scale(im->gray, im->gw, im->gh, dw, dh, im->px, im->py, sw, sh, g);
    uint8_t *bits = im->work + (size_t)im->work_w * im->work_h;
    jpeg_dither(g, sw, sh, bits);
    ui_fb_fill_rect(ox, oy, sw, sh, UI_WHITE);
    ui_fb_bitmap(ox, oy, bits, sw, sh, (sw + 7) / 8, UI_BLACK);
    if (!(w->style & UI_S_IMAGE_PLAIN)) {
        for (int b = 1; b <= 2; b++) {
            ui_rect_t r = image_button(w, b);
            bool lit = im->press == b;
            ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
            ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
            ui_fb_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FRAME));
            ui_color_t c = ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
            ui_fb_hline(r.x + 3, r.y + r.h / 2, r.w - 6, c); /* minus */
            if (b == 2) {
                ui_fb_vline(r.x + r.w / 2, r.y + 3, r.h - 6, c); /* plus */
            }
        }
    }
}

int ui_image_zoom(ui_form_t *f, uint16_t id, int zoom)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_IMAGE || !w->data) {
        return 0;
    }
    ui_image_t *im = w->data;
    ui_rect_t v = image_view(w);
    zoom = clampi(zoom, 0, UI_IMAGE_ZOOM_MAX);
    if (im->iw > 0 && im->ih > 0) {
        long before = image_scale(im, v);
        int dw, dh;
        image_fix(im, v, &dw, &dh);
        /* the picture point in the view's middle stays there */
        long cx = (im->px + (dw < v.w ? dw : v.w) / 2) * 1000L / before;
        long cy = (im->py + (dh < v.h ? dh : v.h) / 2) * 1000L / before;
        im->zoom = (uint16_t)zoom;
        long after = image_scale(im, v);
        image_fix(im, v, &dw, &dh);
        im->px = (int16_t)clampi((int)(cx * after / 1000 - v.w / 2), -32000, 32000);
        im->py = (int16_t)clampi((int)(cy * after / 1000 - v.h / 2), -32000, 32000);
        image_fix(im, v, &dw, &dh);
    } else {
        im->zoom = (uint16_t)zoom;
    }
    if (f) {
        draw_widget(f, w, false);
    }
    return im->zoom;
}

/* The zoom a button gives: the next of 25 % ... 800 % above (in) or below (out) the
 * scale shown, or fitted when that is nearer. */
static int image_step(const ui_image_t *im, ui_rect_t v, bool in)
{
    static const int LEVELS[] = {25, 50, 100, 200, 400, 800};
    long now = image_scale(im, v);
    ui_image_t fitted = *im;
    fitted.zoom = 0;
    long fit = image_scale(&fitted, v);
    if (in) {
        for (int i = 0; i < 6; i++) {
            if (LEVELS[i] * 10L > now && LEVELS[i] * 10L > fit) {
                return LEVELS[i];
            }
        }
        return im->zoom ? im->zoom : (int)(fit / 10);
    }
    for (int i = 5; i >= 0; i--) {
        if (LEVELS[i] * 10L < now && LEVELS[i] * 10L > fit) {
            return LEVELS[i];
        }
    }
    return 0; /* fitted */
}

#define IMAGE_BTN (PANE_DRAG - 2) /* track_part: a zoom button is held */
static int16_t s_drag_x;
static uint8_t s_img_btn; /* the zoom button held */

static void image_pen_down(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_image_t *im = w->data;
    if (!im || !im->gray || (w->style & UI_S_IMAGE_PLAIN)) {
        f->track = -1;
        return;
    }
    for (int b = 1; b <= 2; b++) {
        ui_rect_t r = image_button(w, b);
        if (ui_rect_contains(&r, x, y)) {
            im->press = s_img_btn = (uint8_t)b;
            f->track_part = IMAGE_BTN;
            draw_widget(f, w, false);
            return;
        }
    }
    f->track_part = PANE_DRAG; /* the pen drags the picture */
    s_drag_x = (int16_t)x;
    s_pane_y = (int16_t)y;
}

static void image_pen_move(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_image_t *im = w->data;
    if (f->track_part == PANE_DRAG) {
        int ox = im->px, oy = im->py, dw, dh;
        im->px = (int16_t)(im->px + s_drag_x - x);
        im->py = (int16_t)(im->py + s_pane_y - y);
        image_fix(im, image_view(w), &dw, &dh);
        s_drag_x = (int16_t)x;
        s_pane_y = (int16_t)y;
        if (im->px != ox || im->py != oy) {
            draw_widget(f, w, false);
        }
    } else if (f->track_part == IMAGE_BTN) { /* lit only while the pen is on it */
        ui_rect_t r = image_button(w, s_img_btn);
        uint8_t want = ui_rect_contains(&r, x, y) ? s_img_btn : 0;
        if (want != im->press) {
            im->press = want;
            draw_widget(f, w, false);
        }
    }
}

static void image_pen_up(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_image_t *im = w->data;
    if (f->track_part != IMAGE_BTN) {
        return;
    }
    int b = s_img_btn;
    im->press = 0;
    ui_rect_t r = image_button(w, b);
    if (ui_rect_contains(&r, x, y)) {
        int z = ui_image_zoom(f, w->id, image_step(im, image_view(w), b == 2));
        evt_post_ctl(EVT_CTL_SELECT, w->id, z);
    } else {
        draw_widget(f, w, false);
    }
}

static void rich_to(ui_form_t *f, ui_widget_t *w, int top)
{
    ui_rich_t *rt = w->data;
    top = clampi(top, 0, ui_rich_max_top(w));
    if (top != rt->top) {
        rt->top = (int16_t)top;
        draw_widget(f, w, false);
    }
}

int ui_rich_scroll(ui_form_t *f, uint16_t id, int top)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_RICH || !w->data) {
        return 0;
    }
    if (visible(w)) {
        rich_to(f, w, top);
    } else {
        ((ui_rich_t *)w->data)->top = (int16_t)clampi(top, 0, ui_rich_max_top(w));
    }
    return ((ui_rich_t *)w->data)->top;
}

static void rich_step(ui_form_t *f, ui_widget_t *w, int part)
{
    ui_scroll_t sb;
    rich_bar(w, &sb);
    int step = part == PART_UP          ? -RICH_STEP
               : part == PART_DOWN      ? RICH_STEP
               : part == PART_PAGE_UP   ? -sb.page
               : part == PART_PAGE_DOWN ? sb.page
                                        : 0;
    rich_to(f, w, sb.value + step);
}

/* The text held: to copy. */
static void rich_hold_menu(ui_widget_t *w)
{
    ui_rich_t *rt = w->data;
    size_t mark = os_app_heap_mark();
    int cap = rt->len + 1 + rt->len / 4 + 16; /* bullets and bytes of code points */
    char *t = os_app_alloc_raw((size_t)cap);
    if (t) {
        ui_rich_plain(rt, t, cap);
        ui_text_hold_menu(t);
    }
    os_app_heap_release(mark);
}

static void rich_pen_down(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_rich_t *rt = w->data;
    if (!rt) {
        f->track = -1;
        return;
    }
    ui_scroll_t sb;
    ui_widget_t bar = rich_bar(w, &sb);
    if (rt->bar > 0 && ui_rect_contains(&bar.r, x, y)) {
        int part = scroll_part(&bar, y);
        if (part == PART_THUMB) {
            int ty, th, tby, tbh;
            scroll_geometry(&bar, &ty, &th, &tby, &tbh);
            f->track_part = (int16_t)(PART_THUMB * 1000 + (y - tby));
        } else {
            f->track_part = (int16_t)part;
            rich_step(f, w, part);
            os_set_timeout(REPEAT_FIRST);
        }
        return;
    }
    int link = ui_rich_link_at(w, x, y);
    if (link) {
        s_rich_link = (uint16_t)link;
        rt->press = (uint16_t)link;
        f->track_part = RICH_LINK;
        draw_widget(f, w, false);
        return;
    }
    f->track_part = PANE_DRAG; /* the pen drags the text */
    s_hold_at = hal_time_ms() + UI_HOLD_MS; /* or, held still, offers it to copy */
    s_hold_x = (int16_t)x;
    s_hold_y = (int16_t)y;
    os_set_timeout(UI_HOLD_MS);
    s_pane_y = (int16_t)y;
}

static void rich_pen_move(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_rich_t *rt = w->data;
    if (f->track_part == RICH_LINK) {
        uint16_t want = ui_rich_link_at(w, x, y) == s_rich_link ? s_rich_link : 0;
        if (want != rt->press) {
            rt->press = want;
            draw_widget(f, w, false);
        }
    } else if (f->track_part == PANE_DRAG) {
        hold_moved(x, y);
        rich_to(f, w, rt->top + s_pane_y - y);
        s_pane_y = (int16_t)y;
    } else if (f->track_part >= PART_THUMB * 1000) {
        ui_scroll_t sb;
        ui_widget_t bar = rich_bar(w, &sb);
        int ty, th, tby, tbh;
        scroll_geometry(&bar, &ty, &th, &tby, &tbh);
        int span = th - tbh;
        if (span > 0) {
            int pos = clampi(y - (f->track_part - PART_THUMB * 1000) - ty, 0, span);
            rich_to(f, w, (pos * sb.max + span / 2) / span);
        }
    }
}

static void rich_pen_up(ui_form_t *f, ui_widget_t *w, int x, int y)
{
    ui_rich_t *rt = w->data;
    if (f->track_part == RICH_LINK) {
        bool on = rt->press && ui_rich_link_at(w, x, y) == s_rich_link;
        rt->press = 0;
        draw_widget(f, w, false);
        if (on) {
            evt_post_ctl(EVT_CTL_SELECT, w->id, s_rich_link);
        }
    }
}

/* ---- Finding text in a view or a field ------------------------------------------------- */

/* A field: the match becomes its selection. Same choices as ui_rich_find. */
static int field_find(ui_form_t *f, ui_widget_t *w, const char *needle, int dir, int *count)
{
    ui_field_t *fd = w->data;
    int len = (int)strlen(fd->buf);
    int cur = fd->sel_end > fd->sel_start ? fd->sel_start : -1;
    int total = 0, first = -1, last = -1, next = -1, prev = -1, at = -1;
    int next_i = 0, prev_i = 0, at_i = 0;
    int first_n = 0, last_n = 0, next_n = 0, prev_n = 0, at_n = 0; /* matches' bytes */
    for (int i = 0; *needle && i < len; i = utf8_next(fd->buf, i, len)) {
        int m; /* case and accents ignored: its length may differ from the needle's */
        if (!ui_str_starts(fd->buf + i, needle, &m)) {
            continue;
        }
        total++;
        if (first < 0) {
            first = i, first_n = m;
        }
        last = i, last_n = m;
        if (i > cur && next < 0) {
            next = i, next_i = total, next_n = m;
        }
        if (i < cur) {
            prev = i, prev_i = total, prev_n = m;
        }
        if (i == cur) {
            at = i, at_i = total, at_n = m;
        }
    }
    if (count) {
        *count = total;
    }
    if (total == 0) {
        fd->sel_start = fd->sel_end = 0;
        draw_widget(f, w, false);
        return 0;
    }
    int s, idx, n;
    if (dir > 0) {
        s = next >= 0 ? next : first, idx = next >= 0 ? next_i : 1;
        n = next >= 0 ? next_n : first_n;
    } else if (dir < 0) {
        s = prev >= 0 ? prev : last, idx = prev >= 0 ? prev_i : total;
        n = prev >= 0 ? prev_n : last_n;
    } else if (at >= 0) {
        s = at, idx = at_i, n = at_n;
    } else {
        s = next >= 0 ? next : first, idx = next >= 0 ? next_i : 1;
        n = next >= 0 ? next_n : first_n;
    }
    fd->sel_start = (uint16_t)s;
    fd->sel_end = (uint16_t)(s + n);
    fd->cursor = (uint16_t)s; /* bring its start into view, then the cursor at its end */
    field_scroll_to_cursor(w, field_layout(w));
    fd->cursor = fd->sel_end;
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
    return idx;
}

int ui_form_find(ui_form_t *f, uint16_t id, const char *needle, int dir, int *count)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (count) {
        *count = 0;
    }
    if (!w || !w->data || !needle) {
        return -1;
    }
    if (w->kind == UI_RICH) {
        int r = ui_rich_find(w, needle, dir, count);
        draw_widget(f, w, false);
        return r;
    }
    if (w->kind == UI_FIELD) {
        return field_find(f, w, needle, dir, count);
    }
    return -1;
}

int ui_form_find_nth(ui_form_t *f, uint16_t id, const char *needle, int nth)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || !w->data || !needle || w->kind != UI_RICH) {
        return -1;
    }
    int r = ui_rich_find_nth(w, needle, nth);
    draw_widget(f, w, false);
    return r;
}

int ui_list_row_at(const ui_widget_t *w, int x, int y)
{
    if (ui_more_list(w)) {
        return ui_more_list_row_at(w, x, y);
    }
    const ui_list_t *l = w->data;
    int lh = list_lh(w);
    int vis = ui_list_visible_rows(w);
    int i = (y - w->r.y - 1) / lh;
    if (y < w->r.y + 1 || i >= vis) {
        return -1;
    }
    int bar = ui_list_bar_hit(w, x, y);
    if (bar) {
        return bar;
    }
    int idx = l->top + i;
    return idx < l->count ? idx : -1;
}

void ui_list_set_sel(ui_form_t *f, uint16_t id, int sel)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_LIST) {
        return;
    }
    ui_list_t *l = w->data;
    int vis = ui_list_visible_rows(w);
    l->sel = (int16_t)clampi(sel, -1, l->count - 1);
    if (l->sel >= 0 && l->sel < l->top) {
        l->top = l->sel;
    } else if (l->sel >= l->top + vis) {
        l->top = (int16_t)(l->sel - vis + 1);
    }
    draw_widget(f, w, false);
}

void ui_list_scroll(ui_widget_t *w, int dir)
{
    if (ui_more_list(w)) {
        ui_more_list_scroll(w, dir);
        return;
    }
    ui_list_t *l = w->data;
    int vis = ui_list_visible_rows(w);
    int step = vis > 1 ? vis - 1 : 1;
    l->top = (int16_t)clampi(l->top + dir * step, 0, l->count > vis ? l->count - vis : 0);
    draw_list(w);
}

static void table_cell_at(const ui_widget_t *w, int x, int y, int *row, int *col)
{
    const ui_table_t *t = w->data;
    *row = -1;
    *col = -1;
    if (!t->row_h) {
        return;
    }
    int hh = table_head_h(t);
    int r = y < w->r.y + hh ? UI_TABLE_HEAD : t->top + (y - w->r.y - hh) / t->row_h;
    if (r >= t->rows) {
        return;
    }
    for (int c = 0; c < t->cols; c++) {
        int cw;
        int cx = table_col_x(w, c, &cw);
        if (x >= cx && x < cx + cw) {
            *row = r;
            *col = c;
            return;
        }
    }
}

#define TABLE_HEAD_PART (-100) /* track_part: a column title is held (less its column) */

void ui_post_table(uint16_t id, int row, int col)
{
    evt_t e = {.type = EVT_TBL_SELECT};
    e.ctl.id = id;
    e.ctl.value = (int16_t)row;
    e.ctl.col = (int16_t)col;
    evt_post(&e);
}

/* Opens the popup list of a trigger and applies the choice. */
static void popup_open(ui_form_t *f, ui_widget_t *w)
{
    ui_list_t *l = w->data;
    if (!l || l->count == 0) {
        return;
    }
    int width = 0;
    for (int i = 0; i < l->count; i++) {
        int tw = ui_text_width(wfont(w), l->items[i]);
        width = tw > width ? tw : width;
    }
    width += 18;
    int x = w->r.x;
    if (x + width > ui_fb_width() - 2) {
        x = ui_fb_width() - 2 - width;
    }
    ui_rect_t clip = ui_fb_get_clip(); /* the list may cover a pane's edge */
    ui_fb_set_clip(NULL);
    int choice = ui_popup_list(l, ui_rect(x < 0 ? 0 : x, w->r.y, width, 0), 12);
    ui_fb_set_clip(&clip);
    if (choice >= 0) {
        l->sel = (int16_t)choice;
        w->text = l->items[choice];
        evt_post_ctl(EVT_POPUP_SELECT, w->id, choice);
    }
    draw_widget(f, w, false);
}

static bool pen_down(ui_form_t *f, int x, int y)
{
    /* Tapping the title tab opens the menu bar. */
    if (f->title && y < UI_TITLE_H && x < ui_text_width(&ui_font_bold, f->title) + 12 &&
        ui_form_menus(f)) {
        ui_form_menu(f);
        return true;
    }

    s_hold_at = 0;
    s_drag_w = NULL;
    int i = hit_widget(f, x, y);
    if (i < 0) {
        return false;
    }
    ui_widget_t *w = &f->widgets[i];
    if (w->flags & UI_F_DISABLED) {
        return true;
    }
    f->track = (int16_t)i;
    f->track_inside = true;
    f->track_part = PART_NONE;
    if (w->kind == UI_BUTTON || w->kind == UI_REPEAT || w->kind == UI_PUSH ||
        w->kind == UI_CHECK || w->kind == UI_POPUP || w->kind == UI_SELECTOR) {
        snd_key();
    }

    switch (w->kind) {
    case UI_BUTTON:
        if (w->style == UI_S_BUTTON_HOLD) { /* the ticks fill it (repeat_tick) */
            f->track_part = 0;
            ui_more_hold(w, 0);
            os_set_timeout(100);
            break;
        }
        draw_widget(f, w, true);
        break;
    case UI_SKETCH:
        ui_more_sketch_pen(w, x, y, true);
        break;
    case UI_PANE:
        pane_pen_down(f, w, x, y);
        break;
    case UI_RICH:
        rich_pen_down(f, w, x, y);
        break;
    case UI_IMAGE:
        image_pen_down(f, w, x, y);
        break;
    case UI_PUSH:
    case UI_CHECK:
    case UI_POPUP:
    case UI_SELECTOR:
        draw_widget(f, w, true);
        break;
    case UI_REPEAT:
        draw_widget(f, w, true);
        evt_post_ctl(EVT_CTL_REPEAT, w->id, 1);
        os_set_timeout(REPEAT_FIRST);
        break;
    case UI_SLIDER:
        if (w->data) {
            slider_pen(f, w, (w->style & UI_S_SLIDER_VERTICAL) ? y : x);
        }
        break;
    case UI_STEPPER:
        if (w->data && stepper_part(w, x, y) != PART_NONE) {
            f->track_part = (int16_t)stepper_part(w, x, y);
            stepper_step(w, f->track_part);
            os_set_timeout(REPEAT_FIRST);
        } else {
            f->track = -1; /* the number itself is inert */
        }
        break;
    case UI_TABS:
        f->track_part = (int16_t)tab_at(w, x);
        draw_tabs(w, f->track_part);
        break;
    case UI_FIELD:
        if (w->style == UI_S_FIELD_VIEW && view_pen_down(f, w, x, y)) {
            break;
        }
    {
        ui_field_t *fd = w->data;
        s_kept_fd = NULL;
        if (f->focus == w->id && !fd->secret && fd->sel_end > fd->sel_start) {
            s_kept_fd = fd; /* the selection before the tap clears it */
            s_kept_a = fd->sel_start;
            s_kept_b = fd->sel_end;
            s_kept_cur = fd->cursor;
            s_kept_anchor = s_sel_anchor;
        }
    }
        field_tap(f, w, x, y);
        if (f->track == i && f->track_part == PART_NONE && !((ui_field_t *)w->data)->secret) {
            s_hold_at = hal_time_ms() + UI_HOLD_MS; /* held still: the field's menu */
            s_hold_x = (int16_t)x;
            s_hold_y = (int16_t)y;
            os_set_timeout(UI_HOLD_MS);
        }
        break;
    case UI_MONTH:
    case UI_KEYPAD:
        f->track_part = (int16_t)ui_more_part(w, x, y);
        ui_more_draw(w, f->track_part);
        break;
    case UI_SPLIT:
        f->track_part = split_back_at(w, x, y) ? PART_UP : PART_NONE;
        if (f->track_part == PART_UP) {
            draw_split(w, true);
        }
        break;
    case UI_SCROLL: {
        int part = scroll_part(w, y);
        if (part == PART_THUMB) {
            int ty, th, tby, tbh;
            scroll_geometry(w, &ty, &th, &tby, &tbh);
            f->track_part = (int16_t)(PART_THUMB * 1000 + (y - tby));
        } else {
            f->track_part = (int16_t)part;
            scroll_do_part(f, w, part);
            os_set_timeout(REPEAT_FIRST);
        }
        break;
    }
    case UI_LIST: {
        int row = ui_list_row_at(w, x, y);
        f->track_part = (int16_t)row;
        if (row >= 0 && (w->style & UI_S_LIST_REORDER) && !ui_more_list(w) && x >= list_grip_x(w) &&
            x < list_grip_x(w) + GRIP_W) { /* the grip: carry it */
            s_drag_w = w;
            s_drag_from = s_drag_gap = row;
            s_drag_py = (int16_t)y;
            f->track_part = LIST_DRAGGING;
            ui_list_draw_rows(w, row);
            break;
        }
        if (row == LIST_ARROW_UP || row == LIST_ARROW_DOWN) {
            ui_list_scroll(w, row == LIST_ARROW_UP ? -1 : 1);
            f->track = -1;
        } else if (row == UI_LIST_BAR) { /* the thumb is dragged; the track pages */
            int grab = ui_list_bar_press(w, y);
            if (grab >= 0) {
                f->track_part = (int16_t)(LIST_THUMB - grab);
            } else {
                f->track = -1;
            }
        } else {
            ui_list_draw_rows(w, row);
            if (row >= 0) {
                hold_start(w, x, y);
            }
        }
        break;
    }
    case UI_TABLE: {
        int row, col;
        table_cell_at(w, x, y, &row, &col);
        if (row == UI_TABLE_HEAD && col >= 0) {
            f->track_part = (int16_t)(TABLE_HEAD_PART - col); /* a column title */
            break;
        }
        f->track_part = (int16_t)(row < 0 ? -1 : row * 64 + col);
        if (row >= 0) {
            hold_start(w, x, y);
        }
        break;
    }
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        evt_t e = {.type = EVT_PEN_DOWN};
        e.pen.x = (int16_t)x;
        e.pen.y = (int16_t)y;
        if (g && g->handle) {
            g->handle(w, &e);
        }
        hold_start(w, x, y); /* a UI_F_HOLD gadget: holding the pen posts EVT_ROW_HOLD */
        break;
    }
    default:
        break;
    }
    return true;
}

static void list_drag_to(ui_widget_t *w);

static void pen_move(ui_form_t *f, int x, int y)
{
    ui_widget_t *w = &f->widgets[f->track];
    hold_moved(x, y);
    bool inside = pen_on(w, x, y);
    switch (w->kind) {
    case UI_BUTTON:
        if (w->style == UI_S_BUTTON_HOLD) {
            if (!inside && f->track_part <= UI_MORE_HOLD_TICKS) { /* off it: start again */
                f->track_part = 0;
                ui_more_hold(w, 0);
            }
            break;
        }
        /* fall through */
    case UI_REPEAT:
    case UI_PUSH:
    case UI_CHECK:
    case UI_POPUP:
    case UI_SELECTOR:
        if (inside != f->track_inside) {
            draw_widget(f, w, inside);
        }
        break;
    case UI_SKETCH:
        ui_more_sketch_pen(w, x, y, false);
        break;
    case UI_SLIDER:
        slider_pen(f, w, (w->style & UI_S_SLIDER_VERTICAL) ? y : x);
        break;
    case UI_STEPPER:
        if (inside != f->track_inside) {
            draw_stepper(w, inside ? f->track_part : PART_NONE);
        }
        break;
    case UI_TABS: {
        int t = inside ? tab_at(w, x) : -1;
        if (t != f->track_part) {
            f->track_part = (int16_t)t;
            draw_tabs(w, t);
        }
        break;
    }
    case UI_SCROLL:
        if (f->track_part >= PART_THUMB * 1000) {
            scroll_drag(f, w, y);
        }
        break;
    case UI_PANE:
        pane_pen_move(f, w, y);
        break;
    case UI_RICH:
        rich_pen_move(f, w, x, y);
        break;
    case UI_IMAGE:
        image_pen_move(f, w, x, y);
        break;
    case UI_FIELD:
        if (w->style == UI_S_FIELD_VIEW && f->track_part >= PART_THUMB * 1000) {
            view_drag(f, w, y);
        } else if (f->track_part == PART_NONE) {
            hold_moved(x, y);
            if (!s_hold_at) { /* within a few pixels it is still a hold, not a selection */
                field_drag(f, w, x, y);
            }
        }
        break;
    case UI_MONTH:
    case UI_KEYPAD: {
        int part = inside ? ui_more_part(w, x, y) : UI_MORE_NONE;
        if (part != f->track_part) {
            f->track_part = (int16_t)part;
            ui_more_draw(w, part);
        }
        break;
    }
    case UI_SPLIT:
        if (f->track_part == PART_UP) {
            draw_split(w, split_back_at(w, x, y));
        }
        break;
    case UI_LIST: {
        if (f->track_part == LIST_DRAGGING) {
            s_drag_py = y;
            list_drag_to(w);
            if (y < w->r.y + 4 || y > w->r.y + w->r.h - 4) {
                os_set_timeout(REPEAT_FIRST); /* at an edge: scroll while it stays there */
            }
            break;
        }
        if (f->track_part <= LIST_THUMB && f->track_part > LIST_THUMB - 1000) {
            if (ui_list_bar_drag(w, y, LIST_THUMB - f->track_part)) {
                ui_list_draw_rows(w, ((ui_list_t *)w->data)->sel);
            }
            break;
        }
        int row = inside ? ui_list_row_at(w, x, y) : -1;
        if (row < -1 && !UI_MORE_IS_FOLD(row)) {
            row = -1;
        }
        if (row != f->track_part) {
            f->track_part = (int16_t)row;
            ui_list_draw_rows(w, row);
        }
        break;
    }
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        evt_t e = {.type = EVT_PEN_MOVE};
        e.pen.x = (int16_t)x;
        e.pen.y = (int16_t)y;
        hold_moved(x, y);
        if (g && g->handle) {
            g->handle(w, &e);
        }
        break;
    }
    default:
        break;
    }
    f->track_inside = inside;
}

static void pen_up(ui_form_t *f, int x, int y)
{
    ui_widget_t *w = &f->widgets[f->track];
    bool inside = pen_on(w, x, y);
    f->track = -1;
    switch (w->kind) {
    case UI_BUTTON:
        draw_widget(f, w, false);
        if (inside && w->style != UI_S_BUTTON_HOLD) { /* a hold button fired while held */
            evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
        }
        break;
    case UI_SKETCH:
        evt_post_ctl(EVT_CTL_SELECT, w->id, 1); /* a stroke */
        break;
    case UI_RICH:
        rich_pen_up(f, w, x, y);
        break;
    case UI_IMAGE:
        image_pen_up(f, w, x, y);
        break;
    case UI_REPEAT:
        draw_widget(f, w, false);
        break;
    case UI_SELECTOR:
        draw_widget(f, w, false);
        if (inside) {
            evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
        }
        break;
    case UI_SLIDER:
        draw_widget(f, w, false);
        break;
    case UI_STEPPER:
        draw_stepper(w, PART_NONE);
        break;
    case UI_TABS: {
        ui_list_t *l = w->data;
        int t = inside ? tab_at(w, x) : -1;
        /* toolbar and path bar: nothing stays chosen */
        if (w->style == UI_S_TABS_TOOLBAR || w->style == UI_S_TABS_PATH) {
            if (t >= 0 && t == f->track_part) {
                evt_post_ctl(EVT_CTL_SELECT, w->id, t);
            }
        } else if (t >= 0 && t == f->track_part && l && t != l->sel) {
            l->sel = (int16_t)t;
            evt_post_ctl(EVT_LST_SELECT, w->id, t);
        }
        draw_tabs(w, -1);
        break;
    }
    case UI_PUSH:
        if (inside) {
            ui_form_set_on(f, w->id, true);
            evt_post_ctl(EVT_CTL_SELECT, w->id, 1);
        } else {
            draw_widget(f, w, false);
        }
        break;
    case UI_CHECK:
        if (inside && w->style == UI_S_CHECK_RADIO && w->group) {
            ui_form_set_on(f, w->id, true); /* a radio set: tapping one never turns it off */
            evt_post_ctl(EVT_CTL_SELECT, w->id, 1);
            break;
        }
        if (inside) {
            w->flags ^= UI_F_ON;
            evt_post_ctl(EVT_CTL_SELECT, w->id, (w->flags & UI_F_ON) ? 1 : 0);
        }
        draw_widget(f, w, false);
        break;
    case UI_POPUP:
        draw_widget(f, w, false);
        if (inside) {
            popup_open(f, w);
        }
        break;
    case UI_MONTH:
    case UI_KEYPAD: {
        int part = inside ? ui_more_part(w, x, y) : UI_MORE_NONE;
        if (part != UI_MORE_NONE && part == f->track_part) {
            ui_more_tap(w, part);
        }
        ui_more_draw(w, UI_MORE_NONE);
        break;
    }
    case UI_SPLIT:
        if (f->track_part == PART_UP) {
            bool back = split_back_at(w, x, y);
            draw_split(w, false);
            if (back) { /* pda_api shows the list again */
                evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
            }
        }
        break;
    case UI_LIST: {
        ui_list_t *l = w->data;
        if (f->track_part == LIST_DRAGGING) {
            int to = s_drag_gap > s_drag_from ? s_drag_gap - 1 : s_drag_gap;
            s_drag_w = NULL;
            if (to != s_drag_from) {
                evt_t e = {.type = EVT_ROW_MOVED};
                e.ctl.id = w->id;
                e.ctl.value = (int16_t)s_drag_from;
                e.ctl.col = (int16_t)to;
                evt_post(&e);
            }
            ui_list_draw_rows(w, l->sel);
            break;
        }
        int row = inside ? ui_list_row_at(w, x, y) : -1;
        if (UI_MORE_IS_FOLD(row) && row == f->track_part) { /* an outline's arrow */
            ui_more_fold(w, UI_MORE_FOLD_ITEM(row));
        } else if (row >= 0 && row == f->track_part) {
            if ((w->style & (UI_S_LIST_CHECKS | UI_S_LIST_MULTI)) && l->checks) {
                l->checks[row >> 3] ^= (uint8_t)(1u << (row & 7)); /* a check list: no highlight */
            } else if (!(w->style & UI_S_LIST_DETAILS)) {          /* nor details */
                l->sel = (int16_t)row;
            }
            evt_post_ctl(EVT_LST_SELECT, w->id, row);
        }
        ui_list_draw_rows(w, l->sel);
        break;
    }
    case UI_TABLE: {
        int row, col;
        table_cell_at(w, x, y, &row, &col);
        if (inside && row == UI_TABLE_HEAD && col >= 0 && TABLE_HEAD_PART - col == f->track_part) {
            ui_table_t *t = w->data; /* the same column again sorts the other way */
            t->sort_desc = t->sort_col == col ? !t->sort_desc : false;
            t->sort_col = (int8_t)col;
            draw_widget(f, w, false);
            evt_t e = {.type = EVT_TBL_SORT};
            e.ctl.id = w->id;
            e.ctl.value = (int16_t)col;
            e.ctl.col = t->sort_desc ? 1 : 0;
            evt_post(&e);
        } else if (inside && row >= 0 && row * 64 + col == f->track_part) {
            ui_post_table(w->id, row, col);
        }
        break;
    }
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        evt_t e = {.type = EVT_PEN_UP};
        e.pen.x = (int16_t)x;
        e.pen.y = (int16_t)y;
        if (g && g->handle) {
            g->handle(w, &e);
        }
        break;
    }
    default:
        break;
    }
}

/* The carried row's new place, from the pen's height: the gap between rows nearest it. */
static void list_drag_to(ui_widget_t *w)
{
    ui_list_t *l = w->data;
    int lh = list_lh(w), vis = ui_list_visible_rows(w);
    int g = (s_drag_py - w->r.y - 1 + lh / 2) / lh;
    g = g < 0 ? 0 : g > vis ? vis : g;
    g += l->top;
    g = g > l->count ? l->count : g;
    if (g != s_drag_gap) {
        s_drag_gap = g;
        ui_list_draw_rows(w, s_drag_from);
    }
}

/* A tick while a row is carried to the list's top or bottom edge: scroll one row. */
static void list_drag_scroll(ui_widget_t *w)
{
    ui_list_t *l = w->data;
    int vis = ui_list_visible_rows(w);
    int d = s_drag_py < w->r.y + 4 ? -1 : s_drag_py > w->r.y + w->r.h - 4 ? 1 : 0;
    if (!d || (d < 0 && l->top == 0) || (d > 0 && l->top + vis >= l->count)) {
        return;
    }
    l->top = (int16_t)(l->top + d);
    s_drag_gap = -1; /* drawn again below */
    list_drag_to(w);
    os_set_timeout(REPEAT_NEXT);
}

/* Held repeat button or scroll arrow: fire again. */
static void repeat_tick(ui_form_t *f)
{
    ui_widget_t *w = &f->widgets[f->track];
    if (w->kind == UI_LIST && f->track_part == LIST_DRAGGING) {
        list_drag_scroll(w); /* the pen is past the list's edge: that is the point */
        return;
    }
    if (!f->track_inside) {
        os_set_timeout(REPEAT_NEXT);
        return;
    }
    if (w->kind == UI_BUTTON && w->style == UI_S_BUTTON_HOLD) {
        if (f->track_part < UI_MORE_HOLD_TICKS) {
            f->track_part++;
            ui_more_hold(w, f->track_part);
            if (f->track_part == UI_MORE_HOLD_TICKS) {
                evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
                f->track_part = UI_MORE_HOLD_TICKS + 1; /* fired: once */
            } else {
                os_set_timeout(100);
            }
        }
    } else if (w->kind == UI_REPEAT) {
        evt_post_ctl(EVT_CTL_REPEAT, w->id, 1);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_STEPPER && f->track_part > PART_NONE) {
        stepper_step(w, f->track_part);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_SCROLL && f->track_part > PART_NONE && f->track_part < PART_THUMB) {
        scroll_do_part(f, w, f->track_part);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_PANE) {
        pane_repeat(f, w);
    } else if (w->kind == UI_RICH && f->track_part > PART_NONE && f->track_part < PART_THUMB) {
        rich_step(f, w, f->track_part);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_FIELD && f->track_part > PART_NONE && f->track_part < PART_THUMB) {
        view_part(f, w, f->track_part);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_LIST || w->kind == UI_TABLE || w->kind == UI_GADGET) {
        hold_tick(f, w);
    } else if (w->kind == UI_RICH && f->track_part == PANE_DRAG && s_hold_at) {
        uint64_t now = hal_time_ms();
        if (now < s_hold_at) {
            os_set_timeout((uint32_t)(s_hold_at - now));
        } else {
            s_hold_at = 0;
            f->track = -1;
            rich_hold_menu(w);
        }
    } else if (w->kind == UI_FIELD && f->track_part == PART_NONE && s_hold_at) {
        uint64_t now = hal_time_ms();
        if (now < s_hold_at) {
            os_set_timeout((uint32_t)(s_hold_at - now));
        } else if (f->track_inside) {
            s_hold_at = 0;
            f->track = -1; /* the pen's lifting belongs to the menu */
            ui_field_t *fd = w->data;
            int at = s_kept_fd == fd ? field_pos_at(w, s_hold_x, s_hold_y) : -1;
            if (s_kept_fd == fd && s_kept_b <= fd->len && fd->sel_end == fd->sel_start &&
                at >= s_kept_a && at <= s_kept_b) {
                fd->sel_start = s_kept_a; /* held on the selection: it stays, to be copied */
                fd->sel_end = s_kept_b;
                fd->cursor = s_kept_cur;
                s_sel_anchor = s_kept_anchor;
                draw_widget(f, w, false);
            }
            s_kept_fd = NULL;
            ui_field_hold_menu(f, w->id);
        }
    }
}

static bool phone_key(ui_form_t *f, int key);
static ui_widget_t *ok_button(ui_form_t *f);
static ui_widget_t *default_button(ui_form_t *f);

bool ui_form_handle(ui_form_t *f, const evt_t *e)
{
    if (e->type != EVT_NIL && e->type != EVT_REDRAW) {
        set_active(f);
    }
    ui_form_layout(f);
    switch (e->type) {
    case EVT_PEN_DOWN: {
        f->track = -1;
        if (e->pen.y >= ui_app_height()) {
            return false;
        }
        kana_finish(f);
        ui_widget_t *fw = s_conv.fd && f->focus ? ui_form_get(f, f->focus) : NULL;
        if (fw && (e->pen.x < fw->r.x || e->pen.x >= fw->r.x + fw->r.w || e->pen.y < fw->r.y ||
                   e->pen.y >= fw->r.y + fw->r.h)) {
            conv_keep(f);
        }
        if (f->kring) {
            erase_ring(f); /* the pen again: no ring until the next key */
        }
        /* Drawing while the pen works a widget in a pane stays inside the pane. */
        int i = hit_widget(f, e->pen.x, e->pen.y);
        ui_rect_t old = ui_fb_get_clip();
        bool shown = i < 0 || pane_clip(f, &f->widgets[i], &old);
        bool r = shown ? pen_down(f, e->pen.x, e->pen.y) : true;
        ui_fb_set_clip(&old);
        return r;
    }
    case EVT_PEN_MOVE:
    case EVT_PEN_UP:
    case EVT_NIL: {
        if (f->track < 0) {
            return false;
        }
        ui_rect_t old = ui_fb_get_clip();
        if (!pane_clip(f, &f->widgets[f->track], &old)) {
            f->track = -1; /* scrolled out of sight while held */
            return true;
        }
        if (e->type == EVT_PEN_MOVE) {
            pen_move(f, e->pen.x, e->pen.y);
        } else if (e->type == EVT_PEN_UP) {
            pen_up(f, e->pen.x, e->pen.y);
        } else {
            repeat_tick(f);
        }
        ui_fb_set_clip(&old);
        return true;
    }
    case EVT_CHAR:
        ui_wordkeys_end(f);
        if (e->key.code == EVT_CH_TAB || e->key.code == EVT_CH_BACKTAB) {
            focus_step(f, e->key.code == EVT_CH_TAB ? 1 : -1);
            return true;
        }
        int px, py;
        if (e->key.code == '\n' && phone() && ui_form_active() == f && ui_spots_tap(&px, &py)) {
            evt_post_pen(EVT_PEN_DOWN, px, py); /* a keyboard's Return on an app's place */
            evt_post_pen(EVT_PEN_UP, px, py);
            return true;
        }
        if ((e->key.code == '\n' || e->key.code == ' ') && f->kring && f->kfocus) {
            ui_widget_t *k = ui_form_get(f, f->kfocus);
            if (k && visible(k) && k->kind != UI_FIELD && focus_press(f, k)) {
                return true;
            }
        }
        ui_widget_t *ok = e->key.code == '\n' && phone() && f->focus ? ok_button(f) : NULL;
        ok = !ok && e->key.code == '\n' && phone() && f->focus ? default_button(f) : ok;
        if (ok) {
            ui_widget_t *fw = ui_form_get(f, f->focus); /* OK in a one-line field: the form's */
            if (fw && fw->kind == UI_FIELD && !((ui_field_t *)fw->data)->multiline) {
                evt_post_ctl(EVT_CTL_SELECT, ok->id, 0);
                return true;
            }
        }
        if (e->key.code == '\n') {
            /* Return presses the default button, unless a field takes several lines. */
            ui_widget_t *fw = f->focus ? ui_form_get(f, f->focus) : NULL;
            bool lines = fw && fw->kind == UI_FIELD &&
                         (((ui_field_t *)fw->data)->multiline || field_suggestion(fw));
            for (int i = 0; i < f->count && !lines; i++) {
                ui_widget_t *b = &f->widgets[i];
                if (b->kind == UI_BUTTON && b->style == UI_S_BUTTON_DEFAULT && visible(b) &&
                    !(b->flags & UI_F_DISABLED)) {
                    evt_post_ctl(EVT_CTL_SELECT, b->id, 0);
                    return true;
                }
            }
        }
        if (f->focus) {
            ui_widget_t *fw = ui_form_get(f, f->focus);
            if (fw) {
                ui_pane_reveal(f, fw); /* typing into it brings it into sight */
            }
            /* Return that a one-line field has no use for is the app's. */
            return ui_field_insert(f, f->focus, e->key.code) || e->key.code != '\n';
        }
        return false;
    case EVT_KEY_DOWN:
        if (conv_key(f, e->key.code)) {
            return true;
        }
        if (phone() && ui_form_takes_words() && ui_form_active() == f &&
            ui_wordkeys_key(f, ui_form_get(f, f->focus), e->key.code)) {
            return true;
        }
        if (phone() && phone_key(f, e->key.code)) {
            return true;
        }
        if (f->kring && f->kfocus && !phone() && e->key.code >= KEY_UP && e->key.code <= KEY_RIGHT) {
            ui_widget_t *k = ui_form_get(f, f->kfocus);
            if (k && visible(k) && focus_arrow(f, k, e->key.code)) {
                return true;
            }
        }
        if (e->key.code == KEY_UP || e->key.code == KEY_DOWN) {
            /* Up and Down scroll the first pane with more to show, a page at a time. */
            for (int i = 0; i < f->count; i++) {
                ui_widget_t *p = &f->widgets[i];
                if (p->kind == UI_PANE && p->data && visible(p)) {
                    ui_pane_t *pn = p->data;
                    pane_measure(f, p);
                    if (pn->sb.max > 0) {
                        int d = e->key.code == KEY_UP ? -pn->sb.page : pn->sb.page;
                        ui_pane_scroll(f, p->id, pn->sb.value + d);
                        return true;
                    }
                }
            }
            /* then the first styled text view with more to show */
            for (int i = 0; i < f->count; i++) {
                ui_widget_t *p = &f->widgets[i];
                if (p->kind == UI_RICH && p->data && visible(p) && ui_rich_max_top(p) > 0) {
                    ui_scroll_t sb;
                    rich_bar(p, &sb);
                    rich_to(f, p, sb.value + (e->key.code == KEY_UP ? -sb.page : sb.page));
                    return true;
                }
            }
        }
        if (e->key.code == KEY_MENU && ui_form_menus(f)) {
            ui_form_menu(f);
            return true;
        }
        if ((e->key.code == KEY_LEFT || e->key.code == KEY_RIGHT) && f->focus) {
            /* Left/Right (a keyboard's arrows) move the cursor in the focused field. */
            ui_widget_t *w = ui_form_get(f, f->focus);
            if (w && w->kind == UI_FIELD) {
                ui_field_t *fd = w->data;
                fd->len = (uint16_t)strlen(fd->buf);
                int sa, sb;
                if (ui_field_selection(fd, &sa, &sb)) { /* to the selection's end */
                    fd->cursor = (uint16_t)(e->key.code == KEY_LEFT ? sa : sb);
                } else if (e->key.code == KEY_RIGHT && take_word_suggestion(f, w)) {
                    return true; /* → takes the suggested word */
                } else if (e->key.code == KEY_LEFT && fd->cursor > 0) {
                    fd->cursor = (uint16_t)utf8_prev(fd->buf, fd->cursor); /* a character */
                } else if (e->key.code == KEY_RIGHT && fd->cursor < fd->len) {
                    fd->cursor = (uint16_t)utf8_next(fd->buf, fd->cursor, fd->len);
                }
                fd->sel_start = fd->sel_end = 0;
                ui_undo_break();
                draw_widget(f, w, false);
                sync_field_scroll(f, w);
                return true;
            }
        }
        return false;
    case EVT_COMMAND:
        return ui_form_command(f, e->key.code);
    case EVT_REDRAW:
        ui_form_draw(f);
        return false; /* apps may add their own drawing */
    default:
        return false;
    }
}

void ui_form_sync_scrollbars(ui_form_t *f)
{
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_FIELD) {
            sync_field_scroll(f, w);
        } else if (w->kind == UI_TABLE) {
            sync_table_scroll(f, w);
        }
    }
}

/* ---- For Macros (2026-12-09) ------------------------------------------------------------ */

int ui_form_widget_at(ui_form_t *f, int x, int y)
{
    ui_form_layout(f);
    return hit_widget(f, x, y);
}

int ui_form_row_at(ui_form_t *f, int index, int x, int y, int *col)
{
    *col = -1;
    if (index < 0 || index >= f->count) {
        return -1;
    }
    ui_widget_t *w = &f->widgets[index];
    if (w->kind == UI_LIST && w->data) {
        int r = ui_list_row_at(w, x, y);
        return r >= 0 ? r : -1;
    }
    if (w->kind == UI_TABLE && w->data) {
        int row, c;
        table_cell_at(w, x, y, &row, &c);
        if (row < 0) {
            return -1;
        }
        *col = c;
        return row;
    }
    return -1;
}

bool ui_form_tap_point(ui_form_t *f, uint16_t id, int row, int col, int *x, int *y)
{
    ui_form_layout(f);
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || !visible(w)) {
        return false;
    }
    ui_pane_reveal(f, w);
    ui_rect_t r = w->r;
    *x = r.x + r.w / 2;
    *y = r.y + r.h / 2;
    if (row >= 0 && w->kind == UI_LIST && w->data) {
        ui_list_t *l = w->data;
        if (row >= l->count) {
            return false;
        }
        int vis = ui_list_visible_rows(w);
        if (row < l->top || row >= l->top + vis) { /* into sight */
            l->top = (int16_t)clampi(row - vis / 2, 0, l->count > vis ? l->count - vis : 0);
            draw_widget(f, w, false);
        }
        /* Look for it down the list (rows may differ in height in its styles). */
        int x0 = r.x + (r.w - 12) / 3, first = -1, last = -1;
        for (int yy = r.y + 1; yy < r.y + r.h - 1; yy++) {
            if (ui_list_row_at(w, x0, yy) == row) {
                first = first < 0 ? yy : first;
                last = yy;
            }
        }
        if (first < 0) {
            return false;
        }
        *x = x0;
        *y = (first + last) / 2;
    } else if (row >= 0 && w->kind == UI_TABLE && w->data) {
        ui_table_t *t = w->data;
        if (row >= t->rows || !t->row_h) {
            return false;
        }
        int vis = (w->r.h - table_head_h(t)) / t->row_h;
        vis = vis < 1 ? 1 : vis;
        if (row < t->top || row >= t->top + vis) {
            t->top = (int16_t)clampi(row - vis / 2, 0, t->rows > vis ? t->rows - vis : 0);
            draw_widget(f, w, false);
            sync_table_scroll(f, w);
        }
        int cw;
        int c = col >= 0 && col < t->cols ? col : 0;
        *x = table_col_x(w, c, &cw) + cw / 2;
        *y = r.y + table_head_h(t) + (row - t->top) * t->row_h + t->row_h / 2;
    }
    return *x >= 0 && *y >= 0 && *x < ui_app_width() && *y < ui_app_height();
}

/* ---- Keys instead of a pen (form.h) ----------------------------------------------------- */

static const ui_soft_t *s_soft;

void ui_soft_set(const ui_soft_t *names)
{
    s_soft = names;
}

const ui_soft_t *ui_soft(void)
{
    return s_soft;
}

/* The field the keys type into, or NULL. */
static ui_field_t *typing_field(ui_widget_t **pw)
{
    ui_form_t *f = ui_form_active();
    ui_widget_t *w = f && f->focus && !s_soft ? ui_form_get(f, f->focus) : NULL;
    if (!w || w->kind != UI_FIELD || !visible(w) || !((ui_field_t *)w->data)->editable) {
        return NULL;
    }
    *pw = w;
    return w->data;
}

ui_text_focus_t ui_form_text_focus(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    return !fd             ? UI_TEXT_NONE
           : fd->numeric   ? UI_TEXT_NUMBER
           : fd->tel || fd->secret ? UI_TEXT_TEL
           : fd->multiline ? UI_TEXT_SENTENCES
                           : UI_TEXT_WORDS;
}

void ui_form_text_redraw(void)
{
    ui_widget_t *w;
    if (typing_field(&w)) {
        draw_widget(ui_form_active(), w, false);
    }
}

bool ui_form_takes_words(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    return fd && !fd->tel && words_field(w) && !kana_on(fd);
}

bool ui_field_type_over(ui_form_t *f, ui_widget_t *w, int n, const char *s)
{
    ui_field_t *fd = w->data;
    fd->len = (uint16_t)strlen(fd->buf);
    int a, b, m = (int)strlen(s);
    if (n == 0 && ui_field_selection(fd, &a, &b)) { /* over what is chosen */
        fd->cursor = (uint16_t)b;
        n = b - a;
    }
    ui_undo_note(fd, false);
    bool ok = field_replace(fd, fd->cursor - n, fd->cursor, s, m);
    ui_undo_done(fd);
    if (ok) {
        draw_widget(f, w, false);
        sync_field_scroll(f, w);
        evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
    }
    return ok;
}

void ui_field_place(ui_widget_t *w, int at, int *x, int *y)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int n = field_layout(w), cl = cursor_line(fd, n);
    ui_rect_t r = field_area(w);
    at = at < s_ls[cl] ? s_ls[cl] : at;
    *x = r.x + ui_text_width_n(fn, fd->buf + s_ls[cl], at - s_ls[cl]);
    *y = r.y + (cl - fd->top + 1) * fn->line_height + 1;
}

bool ui_form_at_sentence(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    if (!fd) {
        return false;
    }
    int i = fd->cursor;
    if (i == 0 || fd->buf[i - 1] == '\n') {
        return true;
    }
    bool space = false;
    while (i > 0 && fd->buf[i - 1] == ' ') {
        space = true;
        i--;
    }
    return i == 0 || (space && strchr(".!?\n", fd->buf[i - 1]));
}

/* A phone's keys typing kana (os/keypad.c). */
bool ui_form_can_convert(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    if (!fd || !kana_on(fd) || conv_on(fd) || !kanji_work() ||
        ui_stroke_alphabet() != UI_ALPHA_HIRAGANA || s_kana.fd != fd || s_kana.end != fd->cursor ||
        s_kana.from >= fd->cursor || fd->sel_start != fd->sel_end) {
        return false;
    }
    int q = utf8_prev(fd->buf, fd->cursor);
    uint32_t cp = utf8_decode(fd->buf + q, fd->cursor - q, NULL);
    return (cp >= 0x3041 && cp <= 0x3096) || (cp >= 0x30A1 && cp <= 0x30F6) || cp == 0x30FC;
}

bool ui_form_converting(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    return fd && conv_on(fd);
}

bool ui_form_can_mark(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    if (!fd || fd->cursor == 0 || fd->sel_start != fd->sel_end || conv_on(fd)) {
        return false;
    }
    int q = utf8_prev(fd->buf, fd->cursor);
    uint32_t cp = utf8_decode(fd->buf + q, fd->cursor - q, NULL);
    return ui_kana_mark(cp) != cp;
}

bool ui_form_can_rub_out(void)
{
    ui_widget_t *w;
    ui_field_t *fd = typing_field(&w);
    int a, b;
    return fd && (fd->cursor > 0 || ui_field_selection(fd, &a, &b));
}

static ui_widget_t *button_named(ui_form_t *f, const char *text)
{
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_BUTTON && w->text && !strcmp(w->text, text) && visible(w) &&
            !(w->flags & UI_F_DISABLED)) {
            return w;
        }
    }
    return NULL;
}

ui_widget_t *ui_form_back_button(ui_form_t *f)
{
    static const char *const k[] = {"Cancel", "Back", "Done", "Close", "Up", "List", "Games"};
    ui_widget_t *w = NULL;
    for (unsigned n = 0; f && !w && n < sizeof(k) / sizeof(k[0]); n++) {
        w = button_named(f, k[n]);
    }
    return w;
}

/* A form to fill in, OK or Cancel: the soft keys are those two, and the menu is the left one
 * held. NULL for other forms. */
static ui_widget_t *ok_button(ui_form_t *f)
{
    return button_named(f, "Cancel") ? button_named(f, "OK") : NULL;
}

static ui_widget_t *default_button(ui_form_t *f)
{
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_BUTTON && w->style == UI_S_BUTTON_DEFAULT && visible(w) &&
            !(w->flags & UI_F_DISABLED)) {
            return w;
        }
    }
    return button_named(f, "Send");
}

/* The control the ring is on, or NULL. */
static ui_widget_t *ringed(ui_form_t *f)
{
    ui_widget_t *w = f->kring && f->kfocus ? ui_form_get(f, f->kfocus) : NULL;
    return w && ui_form_focusable(w) ? w : NULL;
}

void ui_form_soft_names(ui_form_t *f, const char **left, const char **mid, const char **right)
{
    *left = *mid = "";
    *right = "Back";
    if (!f) {
        return;
    }
    ui_widget_t *d = default_button(f), *b = ui_form_back_button(f), *w = ringed(f);
    ui_widget_t *ok = ok_button(f);
    ui_rect_t at;
    *left = ok ? ok->text : ui_form_menus(f) ? "Menu" : d ? d->text : "";
    *right = b ? b->text : "Back";
    if (ui_spots_on(f)) {
        *mid = "Select";
    } else if (!w) {
        *mid = d ? d->text : "";
    } else if (w->kind == UI_FIELD) {
        *mid = ((ui_field_t *)w->data)->multiline ? "" : ok ? ok->text : d ? d->text : "";
    } else if (w->kind == UI_RICH && !spot_rect(w, 0, &at)) {
        *mid = d ? d->text : "";
    } else if (w->kind != UI_SLIDER && w->kind != UI_STEPPER &&
               (w->kind != UI_TABS || w->style == UI_S_TABS_TOOLBAR ||
                w->style == UI_S_TABS_PATH)) {
        *mid = "Select";
    }
}

/* A list the keys have reached shows which row they are on. */
static void first_row(ui_widget_t *w)
{
    if (w->kind == UI_LIST && !(w->style & UI_S_LIST_DETAILS)) {
        ui_list_t *l = w->data;
        if (l->sel < 0 && l->count > 0) {
            int s = l->top;
            while (l->skip && s < l->count && l->skip(s)) {
                s++;
            }
            l->sel = (int16_t)(s < l->count ? s : -1);
        }
    } else if (w->kind == UI_TABLE) {
        ui_table_t *t = w->data;
        if (t->sel >= t->rows) {
            t->sel = (int16_t)(t->rows - 1);
        }
        if (t->sel < 0 && t->rows > 0) {
            t->sel = t->top;
        }
    }
}

/* Where the keys begin on a form: where they were; the field the app chose; what the screen is
 * about (its list); the first control there is. */
static void keys_begin(ui_form_t *f)
{
    if (ui_spots_on(f)) {
        f->kring = false; /* on a place the app draws */
        return;
    }
    f->kauto = f->kauto || (f->kgen != UI_KEYS_STAY && f->kgen != s_kgen);
    ui_widget_t *w = f->kfocus && !f->kauto ? ui_form_get(f, f->kfocus) : NULL;
    if (!w || !ui_form_focusable(w)) {
        f->kauto = true;
        w = f->focus ? ui_form_get(f, f->focus) : NULL;
    }
    for (int pass = 0; pass < 2 && (!w || !ui_form_focusable(w)); pass++) {
        for (int i = 0; i < f->count && (!w || !ui_form_focusable(w)); i++) {
            ui_widget_t *c = &f->widgets[i];
            bool main = c->kind == UI_LIST || c->kind == UI_TABLE || c->kind == UI_MONTH ||
                        c->kind == UI_FIELD || c->kind == UI_RICH ||
                        (c->kind == UI_GADGET && c->data && ((ui_gadget_t *)c->data)->key);
            w = pass || main ? c : NULL;
        }
    }
    f->kgen = f->kgen == UI_KEYS_STAY ? UI_KEYS_STAY : s_kgen;
    f->kring = w && ui_form_focusable(w);
    f->kfocus = f->kring ? w->id : 0;
    if (!f->kring) {
        return;
    }
    if (w->kind == UI_FIELD && f->focus != w->id) {
        f->focus = w->id;
    }
    first_row(w);
    draw_widget(f, w, false);
}

/* How far b is from a going that way; -1: it is not that way. */
static int way_to(ui_rect_t a, ui_rect_t b, int key)
{
    int along, aside;
    if (key == KEY_UP || key == KEY_DOWN) {
        along = key == KEY_DOWN ? b.y + b.h / 2 - (a.y + a.h / 2) : a.y + a.h / 2 - (b.y + b.h / 2);
        bool beside = b.y < a.y + a.h - 4 && a.y < b.y + b.h - 4;
        aside = b.x > a.x + a.w ? b.x - a.x - a.w : a.x > b.x + b.w ? a.x - b.x - b.w : 0;
        if (along <= 0 || beside) {
            return -1;
        }
        along = key == KEY_DOWN ? b.y - (a.y + a.h) : a.y - (b.y + b.h); /* edge to edge */
    } else {
        along = key == KEY_RIGHT ? b.x - (a.x + a.w) : a.x - (b.x + b.w);
        aside = 0;
        if (b.y >= a.y + a.h - 2 || a.y >= b.y + b.h - 2 || along < -4) {
            return -1;
        }
    }
    return (along < 0 ? 0 : along) * 2 + aside + (aside ? 4 : 0);
}

/* Up and Down in a field of several lines; false at its first or last one. */
static bool cursor_lines(ui_form_t *f, ui_widget_t *w, int dir)
{
    ui_field_t *fd = w->data;
    if (!fd->multiline) {
        return false;
    }
    int n = field_layout(w), cl = cursor_line(fd, n), to = cl + dir;
    if (to < 0 || to >= n) {
        return false;
    }
    const ui_font_t *fn = wfont(w);
    int x = ui_text_width_n(fn, fd->buf + s_ls[cl], fd->cursor - s_ls[cl]);
    int at = s_ls[to], end = s_ls[to] + line_len(fd, to);
    while (at < end) {
        int next = utf8_next(fd->buf, at, end);
        if (ui_text_width_n(fn, fd->buf + s_ls[to], next - s_ls[to]) > x) {
            break;
        }
        at = next;
    }
    fd->cursor = (uint16_t)at;
    fd->sel_start = fd->sel_end = 0;
    ui_undo_break();
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
    return true;
}

/* A text to read between here and the next control (best): the arrows turn its pages before
 * they go on. Its scroll bar, unless that belongs to a list the arrows go through row by row. */
static bool read_on(ui_form_t *f, const ui_widget_t *best, bool up)
{
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if ((w->kind != UI_SCROLL && w->kind != UI_RICH) || !w->data || !visible(w) ||
            (best && (up ? best->r.y + best->r.h > w->r.y + 4 : best->r.y < w->r.y + w->r.h - 4))) {
            continue;
        }
        ui_scroll_t sb;
        if (w->kind == UI_RICH) {
            rich_bar(w, &sb);
        } else {
            sb = *(ui_scroll_t *)w->data;
        }
        if (w->flags & UI_F_DISABLED || (up ? sb.value <= sb.min : sb.value >= sb.max)) {
            continue;
        }
        bool rows = false;
        for (int k = 0; k < f->count && !rows; k++) {
            ui_widget_t *o = &f->widgets[k];
            uint16_t bar = o->kind == UI_TABLE   ? ((ui_table_t *)o->data)->scroll_id
                           : o->kind == UI_FIELD ? ((ui_field_t *)o->data)->scroll_id
                                                 : 0;
            rows = bar && bar == w->id && ui_form_focusable(o);
        }
        if (rows) {
            continue;
        }
        int part = up ? PART_PAGE_UP : PART_PAGE_DOWN;
        if (w->kind == UI_RICH) {
            rich_step(f, w, part);
            int last = -1;
            ui_rect_t r;
            for (int k = 0; up && ringed(f) == w && spot_rect(w, k, &r); k++) {
                last = k;
            }
            if (last >= 0) { /* going up: in at the last link */
                spot_set(w, last);
                draw_widget(f, w, false);
            }
        } else {
            scroll_do_part(f, w, part);
        }
        return true;
    }
    return false;
}

static bool go_on(ui_form_t *f, ui_widget_t *w, ui_rect_t from, int key);

static bool arrow(ui_form_t *f, int key)
{
    ui_widget_t *w = ringed(f);
    if (ui_spots_on(f)) {
        switch (ui_spots_step(key)) {
        case UI_SPOT_MOVED: return true;
        case UI_SPOT_APPS: return false;
        default: return go_on(f, NULL, ui_spots_rect(), key);
        }
    }
    if (!w) {
        keys_begin(f);
        if (!f->kring && ui_spots_go(0, 0)) {
            if (f->focus) {
                ui_form_set_focus(f, 0); /* the keys are the app's place's, not a field's */
            }
            return true;
        }
        return f->kring ||
               ((key == KEY_UP || key == KEY_DOWN) && read_on(f, NULL, key == KEY_UP));
    }
    bool updown = key == KEY_UP || key == KEY_DOWN;
    if (w->kind == UI_FIELD) {
        ui_field_t *fd = w->data;
        int a, b;
        bool end = key == KEY_LEFT ? fd->cursor == 0 : fd->cursor >= strlen(fd->buf);
        if (!updown && (!end || ui_field_selection(fd, &a, &b) ||
                        (key == KEY_RIGHT && word_suggestion(w, &a, &b)))) {
            return false; /* the cursor, or the word offered: ui_form_handle */
        }
        if (updown && cursor_lines(f, w, key == KEY_UP ? -1 : 1)) {
            return true;
        }
    } else if (focus_arrow(f, w, key)) {
        return true;
    }
    ui_rect_t from = w->r;
    spot_now(w, &from);
    return go_on(f, w, from, key);
}

/* To the nearest control or app's place (ui/keyspots.h) that way from `from`, w's (NULL: an app's
 * place); false if there is none. */
static bool go_on(ui_form_t *f, ui_widget_t *w, ui_rect_t from, int key)
{
    bool updown = key == KEY_UP || key == KEY_DOWN;
    ui_widget_t *best = NULL;
    int near = 0;
    ui_rect_t to;
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *c = &f->widgets[i];
        int d = c == w || !ui_form_focusable(c) ? -1 : way_to(from, c->r, key);
        if (d >= 0 && (!best || d < near)) {
            best = c;
            near = d;
        }
    }
    if (updown && read_on(f, best, key == KEY_UP)) {
        return true;
    }
    if (ui_spots_enter(f, from, key, best ? near : -1, way_to)) {
        ui_form_key_focus(f, 0);
        if (f->focus) {
            ui_form_set_focus(f, 0);
        }
        return true;
    }
    if (!best) {
        return false;
    }
    for (int i = 0; updown && best->kind == UI_BUTTON && i < f->count; i++) {
        ui_widget_t *c = &f->widgets[i]; /* a field and its button: the field first */
        if (c != w && c->kind == UI_FIELD && ui_form_focusable(c) && c->r.y < best->r.y + best->r.h &&
            best->r.y < c->r.y + c->r.h) {
            best = c;
        }
    }
    if (key == KEY_DOWN && w && w->kind == UI_FIELD && best->kind == UI_BUTTON) {
        ui_widget_t *d = default_button(f); /* from what was written, to what goes on */
        best = d && ui_form_focusable(d) && d->r.y == best->r.y ? d : best;
    }
    if (spot_rect(best, 0, &to)) { /* in at the spot nearest to where the keys were */
        int at = -1;
        for (int i = 0; spot_rect(best, i, &to); i++) {
            int d = way_to(from, to, key);
            if (best->kind == UI_RICH) {
                at = key == KEY_UP ? i : 0; /* from below: its last link in sight */
            } else if (d >= 0 && (at < 0 || d < near)) {
                at = i;
                near = d;
            }
        }
        if (at >= 0) {
            spot_set(best, at);
        }
    }
    first_row(best);
    ui_form_key_focus(f, best->id);
    return true;
}

/* OK held in a field: the box on the cursor's line ticked, the link under it opened; else the
 * menu a held pen gives (select, copy, paste). */
static void field_ok_held(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    int n = field_layout(w), cl = cursor_line(fd, n), a, b;
    ui_rect_t r = field_area(w);
    const ui_font_t *fn = wfont(w);
    int lh = fn->line_height, y = r.y + (cl - fd->top) * lh + lh / 2;
    if (fd->marks && ui_mark_link_at(fd->buf, fd->len, fd->cursor, &a, &b)) {
        evt_post_ctl(EVT_FLD_LINK, w->id, a);
        return;
    }
    int ls = fd->marks ? ui_mark_line_start(fd->buf, fd->cursor) : 0, line = cl;
    while (line > 0 && s_ls[line] > ls) {
        line--; /* a long item: its box is on its first row */
    }
    if (fd->marks && fd->editable && line >= fd->top &&
        ui_mark_box(fd->buf, fd->len, ls, &a, &b)) {
        field_mark_tap(f, w, n, r.x + 3 + ui_text_width_n(fn, fd->buf + ls, a - ls),
                       r.y + (line - fd->top) * lh + lh / 2);
        return;
    }
    s_hold_x = (int16_t)(r.x + ui_text_width_n(fn, fd->buf + s_ls[cl], fd->cursor - s_ls[cl]));
    s_hold_y = (int16_t)y;
    ui_field_hold_menu(f, w->id);
}

bool ui_form_leave_spot(ui_form_t *f)
{
    int cell, at = ui_spots_at(&cell);
    if (!f || !ui_spots_on(f) || !ui_spots_all()) {
        return false;
    }
    ui_spots_off();
    keys_begin(f);
    if (!f->kring) {
        ui_spots_go(at, cell);
    }
    return f->kring;
}

static bool phone_key(ui_form_t *f, int key)
{
    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
    case KEY_LEFT:
    case KEY_RIGHT:
        return arrow(f, key);
    case KEY_SOFT1: {
        ui_widget_t *ok = ok_button(f), *d = ok ? ok : default_button(f);
        if (!ok && ui_form_menus(f)) {
            ui_form_menu(f);
        } else if (d) {
            evt_post_ctl(EVT_CTL_SELECT, d->id, 0);
        }
        return true;
    }
    case KEY_BACK: {
        ui_widget_t *b = ui_form_back_button(f);
        if (ui_form_leave_spot(f)) {
            return true;
        }
        if (b) {
            evt_post_ctl(EVT_CTL_SELECT, b->id, 0);
        }
        return b != NULL;
    }
    case KEY_STAR: {
        int c = f->focus ? ui_pick_symbol() : 0;
        if (c) {
            ui_field_insert(f, f->focus, (unsigned)c);
        }
        return true;
    }
    case KEY_OK: { /* held: the row's menu */
        ui_widget_t *w = ringed(f);
        int x, y, row = !w ? -1 : w->kind == UI_LIST ? ((ui_list_t *)w->data)->sel
                        : w->kind == UI_TABLE        ? ((ui_table_t *)w->data)->sel
                                                     : -1;
        ui_rect_t s;
        if (w && w->kind == UI_GADGET && (w->flags & UI_F_HOLD) && spot_now(w, &s)) {
            s_hold_x = (int16_t)(s.x + s.w / 2);
            s_hold_y = (int16_t)(s.y + s.h / 2);
            evt_post_ctl(EVT_ROW_HOLD, w->id, 0);
            return true;
        }
        if (w && w->kind == UI_FIELD) {
            field_ok_held(f, w);
            return true;
        }
        if (w && w->kind == UI_RICH) {
            s_hold_x = (int16_t)(w->r.x + w->r.w / 2);
            s_hold_y = (int16_t)(w->r.y + w->r.h / 3);
            rich_hold_menu(w);
            return true;
        }
        if (row < 0 || !(w->flags & UI_F_HOLD) || !ui_form_tap_point(f, w->id, row, 0, &x, &y)) {
            return true;
        }
        s_hold_x = (int16_t)x;
        s_hold_y = (int16_t)y;
        evt_t e = {.type = EVT_ROW_HOLD};
        e.ctl.id = w->id;
        e.ctl.value = (int16_t)row;
        evt_post(&e);
        return true;
    }
    default:
        return false;
    }
}
