/*
 * fieldrich.c — rich text in a field (fieldrich.h).
 */
#include "ui/fieldrich.h"

#include <string.h>

#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/theme.h"
#include "ui/utf8.h"

/* ---- Reading ------------------------------------------------------------------------- */

typedef struct {
    ui_rich_span_t *out;
    int n, max;
} spans_t;

static void add(spans_t *s, int a, int b, unsigned fmt)
{
    if (b > a && s->n < s->max) {
        s->out[s->n++] = (ui_rich_span_t){(uint16_t)a, (uint16_t)b, (uint8_t)fmt};
    }
}

static bool word_char(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (unsigned char)c >= 0x80;
}

/* Where the closing `d` (dl bytes) of a span opened just before `from` is, in [from, to), or -1:
 * not right after the opening, not after a space, not inside code. */
static int closing(const char *t, int from, int to, const char *d, int dl)
{
    if (from >= to || t[from] == ' ') {
        return -1;
    }
    for (int i = from + 1; i + dl <= to; i++) {
        if (t[i] == '`' && d[0] != '`') { /* code inside: skip it */
            int k = i + 1;
            while (k < to && t[k] != '`') {
                k++;
            }
            if (k < to) {
                i = k;
                continue;
            }
        }
        if (!memcmp(t + i, d, (size_t)dl) && t[i - 1] != ' ') {
            if (dl == 1 && d[0] != '`' && i + 1 < to && t[i + 1] == d[0]) {
                i++; /* "**" is not the end of "*" */
                continue;
            }
            if (d[0] == '_' && i + dl < to && word_char(t[i + dl])) {
                continue; /* snake_case_words stay plain */
            }
            return i;
        }
    }
    return -1;
}

static void inline_spans(spans_t *s, const char *t, int a, int b, unsigned outer)
{
    int plain = a;
    for (int i = a; i < b;) {
        static const struct {
            const char *d;
            int dl;
            unsigned fmt;
        } k[] = {{"**", 2, UI_FMT_BOLD},   {"__", 2, UI_FMT_BOLD}, {"~~", 2, UI_FMT_STRIKE},
                 {"`", 1, UI_FMT_CODE},    {"*", 1, UI_FMT_ITALIC}, {"_", 1, UI_FMT_ITALIC}};
        int found = -1, end = -1;
        for (int j = 0; j < 6 && found < 0; j++) {
            if (i + k[j].dl > b || memcmp(t + i, k[j].d, (size_t)k[j].dl)) {
                continue;
            }
            if (k[j].d[0] == '_' && i > a && word_char(t[i - 1])) {
                continue;
            }
            int e = closing(t, i + k[j].dl, b, k[j].d, k[j].dl);
            if (e > i + k[j].dl) {
                found = j;
                end = e;
            }
        }
        if (found < 0) {
            i++;
            continue;
        }
        int dl = k[found].dl;
        add(s, plain, i, outer);
        add(s, i, i + dl, outer | UI_FMT_MARK);
        if (k[found].fmt == UI_FMT_CODE) {
            add(s, i + dl, end, outer | UI_FMT_CODE);
        } else {
            inline_spans(s, t, i + dl, end, outer | k[found].fmt);
        }
        add(s, end, end + dl, outer | UI_FMT_MARK);
        i = plain = end + dl;
    }
    add(s, plain, b, outer);
}

/* The line kind at the start of [ps, pe): its format and the marks' end (0 if none). */
static unsigned line_kind(const char *t, int ps, int pe, int *mark_a, int *mark_b)
{
    int i = ps;
    while (i < pe && i - ps < 8 && t[i] == ' ') {
        i++;
    }
    *mark_a = i;
    int h = 0;
    while (i + h < pe && t[i + h] == '#' && h < 6) {
        h++;
    }
    if (h && i + h < pe && t[i + h] == ' ' && i == ps) {
        *mark_b = i + h + 1;
        return UI_FMT_HEADING;
    }
    if (i + 1 < pe && t[i] == '>' && t[i + 1] == ' ') {
        *mark_b = i + 2;
        return UI_FMT_QUOTE;
    }
    if (i + 1 < pe && (t[i] == '-' || t[i] == '*' || t[i] == '+') && t[i + 1] == ' ' &&
        !(i + 4 < pe && t[i + 2] == '[' && t[i + 4] == ']')) { /* a check box is Memo's */
        *mark_b = i + 2;
        return UI_FMT_LIST;
    }
    return 0;
}

int ui_rich_spans(const char *t, int ps, int pe, ui_rich_span_t *out, int max)
{
    spans_t s = {out, 0, max};
    int ma, mb;
    unsigned kind = line_kind(t, ps, pe, &ma, &mb);
    if (kind) {
        add(&s, ma, mb, kind | UI_FMT_MARK);
        inline_spans(&s, t, mb, pe, kind == UI_FMT_HEADING ? UI_FMT_HEADING : 0);
    } else {
        inline_spans(&s, t, ps, pe, 0);
    }
    return s.n;
}

static int para_start(const char *t, int at)
{
    while (at > 0 && t[at - 1] != '\n') {
        at--;
    }
    return at;
}

static int para_end(const char *t, int len, int at)
{
    while (at < len && t[at] != '\n') {
        at++;
    }
    return at;
}

#define SPANS 48

unsigned ui_rich_formats_at(const char *t, int len, int at)
{
    int ps = para_start(t, at), pe = para_end(t, len, at);
    ui_rich_span_t sp[SPANS];
    int n = ui_rich_spans(t, ps, pe, sp, SPANS);
    int ma, mb;
    unsigned f = line_kind(t, ps, pe, &ma, &mb);
    /* What the letter before the cursor has (typing goes on with it); just after a mark, or at
     * the line's start, the letter after it. */
    for (int pass = 0; pass < 2; pass++) {
        int p = pass == 0 ? at - 1 : at;
        if (p < ps || p >= pe) {
            continue;
        }
        for (int k = 0; k < n; k++) {
            if (sp[k].a <= p && p < sp[k].b) {
                if (!(sp[k].fmt & UI_FMT_MARK)) {
                    return (f | sp[k].fmt) & 0x7F;
                }
                break; /* a mark: look at the other side */
            }
        }
    }
    return f & 0x7F;
}

/* ---- Drawing ------------------------------------------------------------------------- */

static void draw_text(const ui_font_t *fn, int x, int y, const char *s, int n, unsigned fmt,
                      ui_color_t fg)
{
    if (fmt & UI_FMT_ITALIC) {
        for (int i = 0; i < n;) {
            int k;
            uint32_t cp = utf8_decode(s + i, n - i, &k);
            const ui_glyph_t *g = ui_font_glyph(fn, cp);
            ui_glyph_draw_slant(fn, g, x, y, fg);
            if (fmt & (UI_FMT_BOLD | UI_FMT_HEADING)) {
                ui_glyph_draw_slant(fn, g, x + 1, y, fg);
            }
            x += ui_text_width_n(fn, s + i, k);
            i += k;
        }
        return;
    }
    ui_text_draw_n(fn, x, y, s, n, fg);
    if (fmt & (UI_FMT_BOLD | UI_FMT_HEADING)) {
        ui_text_draw_n(fn, x + 1, y, s, n, fg); /* heavier, no wider */
    }
}

void ui_rich_draw_line(const ui_font_t *fn, const char *t, int len, int ls, int ll, int ax, int y,
                       int lh, ui_color_t fg)
{
    int ps = para_start(t, ls), pe = para_end(t, len, ls);
    ui_rich_span_t sp[SPANS];
    int n = ui_rich_spans(t, ps, pe, sp, SPANS);
    const char *row = t + ls;
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG);
    for (int k = 0; k < n; k++) {
        int a = sp[k].a > ls ? sp[k].a : ls, b = sp[k].b < ls + ll ? sp[k].b : ls + ll;
        unsigned fmt = sp[k].fmt;
        if (a >= b || !fmt) {
            continue;
        }
        int x0 = ax + 1 + (a > ls ? ui_text_width_n(fn, row, a - ls) : 0);
        int x1 = ax + 1 + ui_text_width_n(fn, row, b - ls);
        if (fmt & UI_FMT_MARK) {
            unsigned kind = fmt & (UI_FMT_LIST | UI_FMT_QUOTE);
            if (kind) { /* the mark drawn as a bullet or a bar instead of letters */
                ui_fb_fill_rect(x0, y, x1 - x0, lh - 1, bg);
                if (kind == UI_FMT_LIST) {
                    int d = fn->height > 12 ? 4 : 3;
                    ui_fb_fill_rect(x0 + 1, y + 1 + (fn->ascent - d) / 2 + 1, d, d, fg);
                } else {
                    ui_fb_fill_rect(x0 + 1, y, 2, lh - 1, fg);
                }
            } else { /* the marks greyed: half their pixels gone */
                ui_fb_fill_dither(x0, y, x1 - x0, lh - 1, bg);
            }
            continue;
        }
        if (fmt & (UI_FMT_BOLD | UI_FMT_HEADING | UI_FMT_ITALIC)) {
            ui_fb_fill_rect(x0, y, x1 - x0, lh - 1, bg);
            draw_text(fn, x0, y + 1, t + a, b - a, fmt, fg);
        }
        if (fmt & UI_FMT_STRIKE) {
            ui_fb_hline(x0, y + 1 + fn->ascent - fn->ascent / 3, x1 - x0, fg);
        }
        if (fmt & UI_FMT_CODE) {
            bool first = a == sp[k].a, last = b == sp[k].b;
            ui_fb_hline(x0, y, x1 - x0, ui_role(UI_ROLE_FRAME));
            ui_fb_hline(x0, y + lh - 2, x1 - x0, ui_role(UI_ROLE_FRAME));
            if (first) {
                ui_fb_vline(x0, y, lh - 1, ui_role(UI_ROLE_FRAME));
            }
            if (last) {
                ui_fb_vline(x1 - 1, y, lh - 1, ui_role(UI_ROLE_FRAME));
            }
        }
    }
}

/* ---- Formatting ---------------------------------------------------------------------- */

static bool put(ui_field_t *fd, int at, const char *s, int n)
{
    if (fd->len + n + 1 > fd->cap) {
        return false;
    }
    memmove(fd->buf + at + n, fd->buf + at, (size_t)(fd->len - at + 1));
    memcpy(fd->buf + at, s, (size_t)n);
    fd->len = (uint16_t)(fd->len + n);
    return true;
}

static void cut(ui_field_t *fd, int at, int n)
{
    memmove(fd->buf + at, fd->buf + at + n, (size_t)(fd->len - at - n + 1));
    fd->len = (uint16_t)(fd->len - n);
}

static bool format_inline(ui_field_t *fd, unsigned fmt)
{
    const char *d = fmt == UI_FMT_BOLD ? "**" : fmt == UI_FMT_ITALIC ? "*" :
                    fmt == UI_FMT_STRIKE ? "~~" : "`";
    int dl = (int)strlen(d);
    int a, b;
    bool sel = ui_field_selection(fd, &a, &b);
    if (!sel) {
        a = b = fd->cursor;
    }
    /* The selection holds its own marks ("**word**" chosen whole): take them away. A single
     * "*" must not be half of a "**" there. */
    bool held = sel && b - a > 2 * dl && !memcmp(fd->buf + a, d, (size_t)dl) &&
                !memcmp(fd->buf + b - dl, d, (size_t)dl) &&
                (dl == 2 || (fd->buf[a + 1] != d[0] && fd->buf[b - 2] != d[0]));
    if (held) {
        cut(fd, b - dl, dl);
        cut(fd, a, dl);
        b -= 2 * dl;
    } else if (a >= dl && b + dl <= fd->len && !memcmp(fd->buf + a - dl, d, (size_t)dl) &&
        !memcmp(fd->buf + b, d, (size_t)dl)) {
        cut(fd, b, dl);
        cut(fd, a - dl, dl);
        a -= dl;
        b -= dl;
    } else if (!sel) {
        /* Inside a span of that kind: take its marks away; else an empty pair to type in. */
        int ps = para_start(fd->buf, a), pe = para_end(fd->buf, fd->len, a);
        ui_rich_span_t sp[SPANS];
        int n = ui_rich_spans(fd->buf, ps, pe, sp, SPANS);
        int open = -1, close = -1;
        for (int k = 0; k < n; k++) {
            if ((sp[k].fmt & UI_FMT_MARK) && sp[k].b - sp[k].a == dl &&
                !memcmp(fd->buf + sp[k].a, d, (size_t)dl)) {
                if (sp[k].b <= a) {
                    open = sp[k].a;
                } else if (open >= 0 && close < 0) {
                    close = sp[k].a;
                }
            }
        }
        if (open >= 0 && close >= a && (ui_rich_formats_at(fd->buf, fd->len, a) & fmt)) {
            cut(fd, close, dl);
            cut(fd, open, dl);
            a = b = a - dl;
        } else {
            if (fd->len + 2 * dl + 1 > fd->cap) {
                return false;
            }
            put(fd, a, d, dl);
            put(fd, a + dl, d, dl);
            a = b = a + dl;
        }
    } else {
        if (fd->len + 2 * dl + 1 > fd->cap) {
            return false;
        }
        put(fd, b, d, dl);
        put(fd, a, d, dl);
        a += dl;
        b += dl;
    }
    fd->sel_start = (uint16_t)a;
    fd->sel_end = (uint16_t)b;
    fd->cursor = (uint16_t)b;
    return true;
}

static bool format_lines(ui_field_t *fd, unsigned fmt)
{
    const char *p = fmt == UI_FMT_HEADING ? "# " : fmt == UI_FMT_LIST ? "- " : "> ";
    int a, b;
    if (!ui_field_selection(fd, &a, &b)) {
        a = b = fd->cursor;
    }
    /* Taken away if every line touched has it; else put on those that don't. */
    bool all = true;
    for (int ls = para_start(fd->buf, a);;) {
        int pe = para_end(fd->buf, fd->len, ls), ma, mb;
        if (line_kind(fd->buf, ls, pe, &ma, &mb) != fmt) {
            all = false;
        }
        if (pe >= b || pe >= fd->len) {
            break;
        }
        ls = pe + 1;
    }
    int cur = fd->cursor, sa = a, sb = b;
    bool any = false;
    for (int ls = para_start(fd->buf, a);;) {
        int pe = para_end(fd->buf, fd->len, ls), ma, mb;
        unsigned kind = line_kind(fd->buf, ls, pe, &ma, &mb);
        int delta = 0;
        if (all || (kind && kind != fmt)) { /* off, or another kind first */
            cut(fd, ma, mb - ma);
            delta -= mb - ma;
            any = true;
        }
        if (!all) {
            if (!put(fd, ls, p, 2)) {
                break;
            }
            delta += 2;
            any = true;
        }
        cur += ls <= cur ? delta : 0;
        sa += ls < sa ? delta : 0;
        sb += ls <= sb ? delta : 0;
        pe += delta;
        b += delta;
        if (pe >= b || pe >= fd->len) {
            break;
        }
        ls = pe + 1;
    }
    cur = cur < 0 ? 0 : cur > fd->len ? fd->len : cur;
    fd->cursor = (uint16_t)cur;
    if (fd->sel_start != fd->sel_end) {
        fd->sel_start = (uint16_t)(sa < 0 ? 0 : sa);
        fd->sel_end = (uint16_t)(sb > fd->len ? fd->len : sb);
    }
    return any;
}

bool ui_rich_format(ui_field_t *fd, unsigned fmt)
{
    if (!fd->editable || fd->secret) {
        return false;
    }
    ui_undo_note(fd, false);
    bool done = fmt & (UI_FMT_HEADING | UI_FMT_LIST | UI_FMT_QUOTE) ? format_lines(fd, fmt)
                                                                    : format_inline(fd, fmt);
    ui_undo_done(fd);
    return done;
}
