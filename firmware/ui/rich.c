/*
 * rich.c — styled text views (rich.h). One walk over the markup places every displayed
 * character; drawing, link hits and finding text are visitors of that walk.
 */
#include "ui/rich.h"

#include <ctype.h>
#include <string.h>

#include "ui/color.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/font_ja.h"
#include "ui/theme.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"

#define MARGIN   2  /* inside the rect (3 with a frame) */
#define GAP      6  /* a blank line */
#define BULLET_W 12 /* a bullet's indent */
#define QUOTE_W  10 /* a quote's indent */
#define INDENT_W 12 /* each level of ": " indent, and the hang of its wrapped lines */
#define WORD_MAX 48 /* longer words are broken where they meet the edge */
#define NO_WRAP  30000
#define LINE_MAX 128 /* characters of a centred line held back until its width is known */

typedef enum { RW_CHAR, RW_BULLET, RW_BAR, RW_RULE, RW_LINE_END } rw_kind_t;

typedef struct {
    rw_kind_t kind;
    int x, y, w, h; /* RW_CHAR: its box (h = the line's height); others: their shape */
    const ui_font_t *font;
    uint32_t c;    /* RW_CHAR: the code point */
    uint16_t raw;  /* the character's offset in the text */
    uint16_t link; /* 1.. inside a link's text */
    uint8_t len;   /* its length in bytes */
    uint8_t sty;   /* RS_* from {x|...} spans */
} rw_item_t;

/* Spans (revision 35): {r|...} the emphasis colour (red on colour screens), {s|...} small
 * raised text, {1|...} {2|...} {3|...} marks. */
#define RS_RED     0x01u
#define RS_SMALL   0x02u
#define RS_MARK(s) (((s) >> 2) & 3u)
#define RS_ITALIC  0x10u /* {i|...} slanted (revision 43) */
#define RS_SPANS   4 /* nested at most */

typedef bool (*rw_fn)(void *ctx, const rw_item_t *it); /* false: stop walking */

static int adv(const ui_font_t *f, uint32_t c)
{
    const ui_glyph_t *g = ui_font_glyph(f, c);
    return g ? g->advance : 0;
}

/* ---- Inside a line: bold, links, escapes ------------------------------------------------ */

typedef struct {
    const char *t;
    int pos, end;
    bool bold;
    uint16_t link;          /* the link whose text we are in, 0 = none */
    int link_end, link_cls; /* its "]" and its ")" */
    uint16_t *link_no;      /* links so far in the document */
    uint8_t sty, nsty;      /* the spans' style now, how many are open */
    uint8_t saved[RS_SPANS];
} inl_t;

/* The next displayed character of the line; false at its end. */
static bool inl_next(inl_t *s, uint32_t *c, uint16_t *raw, int *len)
{
    for (;;) {
        if (s->pos >= s->end) {
            return false;
        }
        if (s->link && s->pos == s->link_end) {
            s->pos = s->link_cls + 1;
            s->link = 0;
            continue;
        }
        char ch = s->t[s->pos];
        if (ch == '\\' && s->pos + 1 < s->end) {
            *c = utf8_decode(s->t + s->pos + 1, s->end - s->pos - 1, len);
            *raw = (uint16_t)(s->pos + 1);
            s->pos += 1 + *len;
            return true;
        }
        if (ch == '{' && s->pos + 2 < s->end && s->t[s->pos + 2] == '|' &&
            isalnum((unsigned char)s->t[s->pos + 1]) && s->nsty < RS_SPANS) {
            char x = s->t[s->pos + 1];
            s->saved[s->nsty++] = s->sty;
            if (x == 'r') {
                s->sty |= RS_RED;
            } else if (x == 's') {
                s->sty |= RS_SMALL;
            } else if (x == 'i') {
                s->sty |= RS_ITALIC;
            } else if (x >= '1' && x <= '3') {
                s->sty = (uint8_t)((s->sty & ~(3u << 2)) | (unsigned)(x - '0') << 2);
            } /* {c|: centres its block (rich_walk); other letters: nothing (later revisions) */
            s->pos += 3;
            continue;
        }
        if (ch == '}' && s->nsty > 0) {
            s->sty = s->saved[--s->nsty];
            s->pos++;
            continue;
        }
        if (ch == '*' && s->pos + 1 < s->end && s->t[s->pos + 1] == '*') {
            s->bold = !s->bold;
            s->pos += 2;
            continue;
        }
        if (ch == '[' && !s->link) {
            int q = -1, r = -1;
            for (int i = s->pos + 1; i + 1 < s->end; i++) {
                if (s->t[i] == ']' && s->t[i + 1] == '(') {
                    q = i;
                    break;
                }
            }
            for (int i = q + 2; q >= 0 && i < s->end; i++) {
                if (s->t[i] == ')') {
                    r = i;
                    break;
                }
            }
            if (r > q + 1) {
                s->link = ++*s->link_no;
                s->link_end = q;
                s->link_cls = r;
                s->pos++;
                continue;
            }
        }
        *c = utf8_decode(s->t + s->pos, s->end - s->pos, len);
        *raw = (uint16_t)s->pos;
        s->pos += *len;
        return true;
    }
}

/* ---- The walk ------------------------------------------------------------------------------ */

typedef struct {
    rw_fn fn;
    void *ctx;
    bool stop;
    int width, x, y, lh, indent, first_x, line_x; /* line_x: where this line starts */
    /* the word being gathered */
    uint32_t wc[WORD_MAX];
    uint16_t wraw[WORD_MAX], wlink[WORD_MAX];
    uint8_t wlen[WORD_MAX], wsty[WORD_MAX];
    const ui_font_t *wfont[WORD_MAX];
    int wn, ww;
    /* a centred block's line, emitted when it ends (revision 43) */
    bool center;
    struct {
        int16_t x, w;
        const ui_font_t *font;
        uint32_t c;
        uint16_t raw, link;
        uint8_t len, sty;
    } lb[LINE_MAX];
    int ln;
} walk_t;

static void emit(walk_t *k, const rw_item_t *it)
{
    if (!k->stop && k->fn && !k->fn(k->ctx, it)) {
        k->stop = true;
    }
}

/* Emits the centred line held back, moved right by half the room left on it. */
static void center_flush(walk_t *k)
{
    if (!k->ln) {
        return;
    }
    int n = k->ln, right = k->line_x;
    while (n > 0 && k->lb[n - 1].c == ' ') { /* a space at the end takes no room */
        n--;
    }
    if (n > 0) {
        right = k->lb[n - 1].x + k->lb[n - 1].w;
    }
    int off = (k->width - right) / 2 > 0 ? (k->width - right) / 2 : 0;
    for (int i = 0; i < k->ln; i++) {
        rw_item_t it = {RW_CHAR,       k->lb[i].x + off, k->y,           k->lb[i].w,
                        k->lh,         k->lb[i].font,    k->lb[i].c,     k->lb[i].raw,
                        k->lb[i].link, k->lb[i].len,     k->lb[i].sty};
        emit(k, &it);
    }
    k->ln = 0;
}

static void new_line(walk_t *k)
{
    center_flush(k);
    k->y += k->lh;
    k->x = k->indent;
    k->line_x = k->x;
}

static void put_char(walk_t *k, const ui_font_t *f, uint32_t c, uint16_t raw, uint16_t link,
                     int len, uint8_t sty)
{
    int a = adv(f, c);
    if (k->center) {
        if (k->ln == LINE_MAX) {
            center_flush(k); /* a very long line: what is held is centred on its own */
        }
        k->lb[k->ln].x = (int16_t)k->x;
        k->lb[k->ln].w = (int16_t)a;
        k->lb[k->ln].font = f;
        k->lb[k->ln].c = c;
        k->lb[k->ln].raw = raw;
        k->lb[k->ln].link = link;
        k->lb[k->ln].len = (uint8_t)len;
        k->lb[k->ln].sty = sty;
        k->ln++;
    } else {
        rw_item_t it = {RW_CHAR, k->x, k->y, a, k->lh, f, c, raw, link, (uint8_t)len, sty};
        emit(k, &it);
    }
    k->x += a;
}

static void flush_word(walk_t *k)
{
    if (!k->wn) {
        return;
    }
    if (k->x + k->ww > k->width && k->x > k->line_x) {
        new_line(k);
    }
    for (int i = 0; i < k->wn; i++) {
        int a = adv(k->wfont[i], k->wc[i]);
        if (k->x + a > k->width && k->x > k->line_x) { /* a word wider than the line */
            new_line(k);
        }
        put_char(k, k->wfont[i], k->wc[i], k->wraw[i], k->wlink[i], k->wlen[i], k->wsty[i]);
    }
    k->wn = 0;
    k->ww = 0;
}

static bool starts(const char *t, int n, const char *p)
{
    int m = (int)strlen(p);
    return n >= m && memcmp(t, p, (size_t)m) == 0;
}

/* What a line is, by how it starts. */
enum {
    LK_PLAIN,
    LK_BLANK,
    LK_RULE,
    LK_H1,
    LK_H2,
    LK_BULLET,
    LK_QUOTE,
    LK_NUMBER,
    LK_IND1,
    LK_IND2,
    LK_IND3
};

/* The line's kind; *skip: the bytes of its mark ("# ", "- ", "12. "...). */
static int classify(const char *ln, int n, int *skip)
{
    *skip = 0;
    int lead = 0;
    while (lead < n && ln[lead] == ' ') {
        lead++;
    }
    if (lead == n) {
        return LK_BLANK;
    }
    if (n >= 3) {
        bool rule = true;
        for (int i = 0; i < n && rule; i++) {
            rule = ln[i] == '-';
        }
        if (rule) {
            return LK_RULE;
        }
    }
    if (starts(ln, n, "# ")) {
        *skip = 2;
        return LK_H1;
    }
    if (starts(ln, n, "## ") || starts(ln, n, "### ")) {
        *skip = ln[2] == ' ' ? 3 : 4;
        return LK_H2;
    }
    if (starts(ln, n, "- ") || starts(ln, n, "* ")) {
        *skip = 2;
        return LK_BULLET;
    }
    if (starts(ln, n, "> ")) {
        *skip = 2;
        return LK_QUOTE;
    }
    if (starts(ln, n, ": ") || starts(ln, n, ":: ") || starts(ln, n, "::: ")) {
        int lv = ln[1] == ' ' ? 1 : ln[2] == ' ' ? 2 : 3;
        *skip = lv + 1;
        return LK_IND1 + lv - 1;
    }
    int d = 0;
    while (d < n && d < 4 && isdigit((unsigned char)ln[d])) {
        d++;
    }
    if (d > 0 && d + 1 < n && ln[d] == '.' && ln[d + 1] == ' ') {
        *skip = d + 2;
        return LK_NUMBER;
    }
    return LK_PLAIN;
}

/* Whether a line of kind nk (nlead leading spaces) carries on a block of kind bk. */
static bool continues(int bk, int nk, int nlead)
{
    switch (bk) {
    case LK_PLAIN:
        return nk == LK_PLAIN;
    case LK_BULLET:
    case LK_NUMBER:
    case LK_IND1:
    case LK_IND2:
    case LK_IND3:
        return nk == LK_PLAIN && nlead > 0; /* indented under the item */
    case LK_QUOTE:
        return nk == LK_QUOTE || (nk == LK_PLAIN && nlead > 0);
    default:
        return false;
    }
}

static int line_end(const char *t, int len, int pos)
{
    while (pos < len && t[pos] != '\n') {
        pos++;
    }
    return pos;
}

/* Whether the line [pos, e) ends with a lone "\\": a line break inside the block. */
static bool hard_break(const char *t, int pos, int e)
{
    int n = 0;
    while (e - 1 - n >= pos && t[e - 1 - n] == '\\') {
        n++;
    }
    return n % 2 == 1;
}

/* Walks the whole text at `width` pixels; returns the content's height. Lines next to each
 * other join into one paragraph, as in Markdown. */
static int rich_walk(const ui_rich_t *rt, int width, rw_fn fn, void *ctx)
{
    static walk_t k; /* the UI runs on one task: kept off the stack */
    memset(&k, 0, sizeof(k));
    k.fn = fn;
    k.ctx = ctx;
    k.width = width < 8 ? 8 : width;
    uint16_t link_no = 0;
    const char *t = rt->text ? rt->text : "";
    int len = rt->text ? rt->len : 0;
    bool first = true, cont = false, brk = false;
    int bk = LK_PLAIN, top = 0;
    const ui_font_t *bf = &ui_font_std;
    rw_item_t end_it = {RW_LINE_END};
    for (int pos = 0; pos < len && !k.stop;) {
        int e = line_end(t, len, pos);
        const char *ln = t + pos;
        int n = e - pos, skip;
        int kind = classify(ln, n, &skip);
        if (cont) { /* carrying on the block: drop the quote mark or the indent */
            int lead = 0;
            while (lead < n && ln[lead] == ' ') {
                lead++;
            }
            skip = kind == LK_QUOTE ? 2 : lead;
            if (brk) { /* "\\" at the end of the last line: a new line, as the block's first */
                center_flush(&k);
                k.y += k.lh;
                k.x = k.line_x = k.first_x;
            } else if (k.x > k.line_x && k.x + adv(bf, ' ') <= k.width) {
                put_char(&k, bf, ' ', (uint16_t)(pos - 1), 0, 1,
                         0); /* the line break, as a space */
            }
        } else if (kind == LK_BLANK) {
            k.center = false;
            k.y += GAP;
            emit(&k, &end_it);
            pos = e + 1;
            first = false;
            continue;
        } else if (kind == LK_RULE) {
            k.center = false;
            rw_item_t it = {RW_RULE, 0, k.y + 4, k.width, 1};
            emit(&k, &it);
            k.y += 9;
            emit(&k, &end_it);
            pos = e + 1;
            first = false;
            continue;
        } else {
            bk = kind;
            bf = kind == LK_H1 ? &ui_font_large : kind == LK_H2 ? &ui_font_bold : &ui_font_std;
            int pre = first ? 0 : kind == LK_H1 ? 4 : kind == LK_H2 ? 3 : 0;
            k.indent = kind == LK_BULLET ? BULLET_W : kind == LK_QUOTE ? QUOTE_W : 0;
            k.y += pre;
            k.lh = bf->line_height;
            k.x = k.indent;
            if (kind >= LK_IND1) { /* ": " poetry and indented lines: wrapped lines hang */
                k.x = (kind - LK_IND1 + 1) * INDENT_W;
                k.indent = k.x + INDENT_W;
            }
            k.first_x = k.line_x = k.x;
            k.center = starts(ln + skip, n - skip, "{c|"); /* a centred block (revision 43) */
            top = k.y;
            if (kind == LK_NUMBER) { /* the number, then the rest hangs under its text */
                for (int i = 0; i < skip; i++) {
                    put_char(&k, bf, (unsigned char)ln[i], (uint16_t)(pos + i), 0, 1, 0);
                }
                k.indent = k.x;
            }
        }
        brk = hard_break(t, pos + skip, e);
        inl_t s = {t, pos + skip, brk ? e - 1 : e, false, 0, 0, 0, &link_no, 0, 0, {0}};
        uint32_t c;
        uint16_t raw;
        int clen;
        while (!k.stop && inl_next(&s, &c, &raw, &clen)) {
            const ui_font_t *f = s.bold && bf == &ui_font_std ? &ui_font_bold : bf;
            if ((s.sty & RS_SMALL) && bf == &ui_font_std) {
                f = &ui_font_small;
            }
            if (c == ' ') {
                flush_word(&k);
                if (k.x > k.line_x && k.x + adv(f, ' ') <= k.width) {
                    put_char(&k, f, ' ', raw, s.link, 1, s.sty);
                }
                continue;
            }
            if (k.wn == WORD_MAX || (k.wn && ui_break_between(k.wc[k.wn - 1], c))) {
                flush_word(&k);
            }
            k.wc[k.wn] = c;
            k.wraw[k.wn] = raw;
            k.wlink[k.wn] = s.link;
            k.wlen[k.wn] = (uint8_t)clen;
            k.wsty[k.wn] = s.sty;
            k.wfont[k.wn] = f;
            k.wn++;
            k.ww += adv(f, c);
        }
        flush_word(&k);
        pos = e + 1;
        if (pos < len) { /* does the next line carry on this block? */
            int ne = line_end(t, len, pos), nskip, nlead = 0;
            int nk = classify(t + pos, ne - pos, &nskip);
            while (pos + nlead < ne && t[pos + nlead] == ' ') {
                nlead++;
            }
            cont = continues(bk, nk, nlead);
            if (cont) {
                continue;
            }
        }
        cont = false;
        center_flush(&k);
        k.y += k.lh;
        if (bk == LK_BULLET) {
            rw_item_t it = {RW_BULLET, 4, top + k.lh / 2 - 1, 3, 3};
            emit(&k, &it);
        }
        if (bk == LK_QUOTE) {
            rw_item_t it = {RW_BAR, 3, top, 2, k.y - top};
            emit(&k, &it);
        }
        if (bk == LK_H2) {
            rw_item_t it = {RW_RULE, 0, k.y, k.width, 1};
            emit(&k, &it);
            k.y += 3;
        }
        emit(&k, &end_it);
        first = false;
    }
    return k.y;
}

/* ---- Size ---------------------------------------------------------------------------------- */

static void seen_stale(void);

void ui_rich_changed(ui_rich_t *rt)
{
    seen_stale();
    rt->at = 0;
    rt->height = -1;
    rt->bar = -1;
}

static int measure(ui_rich_t *rt, int width)
{
    if (rt->height < 0 || rt->laid_w != width) {
        rt->height = (int16_t)rich_walk(rt, width, NULL, NULL);
        rt->laid_w = (int16_t)width;
    }
    return rt->height;
}

ui_rect_t ui_rich_area(ui_widget_t *w)
{
    ui_rich_t *rt = w->data;
    int m = w->style == UI_S_RICH_FRAME ? MARGIN + 1 : MARGIN;
    ui_rect_t a = ui_rect(w->r.x + m, w->r.y + m, w->r.w - 2 * m, w->r.h - 2 * m);
    if (!rt) {
        return a;
    }
    if (rt->bar < 0 || rt->bar_w != a.w) {
        rt->bar = measure(rt, a.w) > a.h ? 1 : 0;
        rt->bar_w = a.w;
    }
    if (rt->bar) {
        a.w = (int16_t)(a.w - UI_PANE_BAR_W - 1);
        if (ui_left_handed()) { /* the bar at the left (ui/theme.h) */
            a.x = (int16_t)(a.x + UI_PANE_BAR_W + 1);
        }
    }
    return a;
}

int ui_rich_height(ui_widget_t *w)
{
    ui_rect_t a = ui_rich_area(w);
    return w->data ? measure(w->data, a.w) : 0;
}

int ui_rich_max_top(ui_widget_t *w)
{
    ui_rect_t a = ui_rich_area(w);
    int m = ui_rich_height(w) - a.h;
    return m > 0 ? m : 0;
}

/* ---- Drawing ------------------------------------------------------------------------------- */

typedef struct {
    const ui_rich_t *rt;
    ui_rect_t a;
    int box_x, box_y, box_h; /* a mono box mark (2) waiting for its right edge; box_h 0: none */
} paint_t;

/* Closes a mono box mark at x. */
static void box_end(paint_t *p, int x)
{
    if (p->box_h) {
        ui_fb_vline(x, p->box_y, p->box_h, ui_role(UI_ROLE_TEXT));
        p->box_h = 0;
    }
}

static bool paint_item(void *ctx, const rw_item_t *it)
{
    paint_t *p = ctx;
    int x = p->a.x + it->x, y = p->a.y + it->y - p->rt->top;
    if (y > p->a.y + p->a.h) {
        return false; /* below the view: the rest is too */
    }
    if (y + it->h < p->a.y) {
        return true;
    }
    unsigned mark = it->kind == RW_CHAR ? RS_MARK(it->sty) : 0;
    bool color = ui_theme_is_color();
    if (p->box_h && (mark != 2 || color || y != p->box_y)) {
        box_end(p, p->box_x);
    }
    switch (it->kind) {
    case RW_CHAR: {
        bool hl = it->raw >= p->rt->hl_start && it->raw < p->rt->hl_end;
        bool pressed = it->link && (it->link == p->rt->press ||
                                    (p->rt->keyed && it->link == p->rt->at));
        ui_color_t fg = it->link ? ui_role(UI_ROLE_ACCENT) : ui_role(UI_ROLE_TEXT);
        if ((it->sty & RS_RED) && !it->link && color) {
            fg = UI_RED;
        }
        if (mark && color && !(hl || pressed)) {
            static const ui_color_t bg[4] = {0, UI_YELLOW, UI_GREEN, UI_CYAN};
            ui_fb_fill_rect(x, y, it->w, it->h, bg[mark]);
            fg = it->link ? fg : UI_BLACK;
        }
        if (hl || pressed) {
            ui_fb_fill_rect(x, y, it->w, it->h, ui_role(UI_ROLE_SELECT_BG));
            fg = ui_role(UI_ROLE_SELECT_TEXT);
        }
        int ty = y + (it->h - it->font->line_height) / 2;
        if (it->sty & RS_SMALL) {
            ty = y; /* raised */
        }
        if (it->c != ' ' && (it->sty & RS_ITALIC)) {
            ui_glyph_draw_slant(it->font, ui_font_glyph(it->font, it->c), x, ty, fg);
        } else if (it->c != ' ') {
            ui_glyph_draw(it->font, ui_font_glyph(it->font, it->c), x, ty, fg);
        }
        if (it->link) {
            ui_fb_hline(x, ty + it->font->ascent + 1, it->w, fg);
        }
        if (mark && !color) { /* mono: underline, box, dotted underline */
            ui_color_t ink = ui_role(UI_ROLE_TEXT);
            int uy = y + it->h - 1;
            if (mark == 1) {
                ui_fb_hline(x, uy, it->w, ink);
            } else if (mark == 3) {
                for (int i = 0; i < it->w; i++) {
                    if (((x + i) & 1) == 0) {
                        ui_fb_set_pixel(x + i, uy, ink);
                    }
                }
            } else {
                if (!p->box_h) {
                    ui_fb_vline(x, y, it->h, ink);
                }
                ui_fb_hline(x, y, it->w, ink);
                ui_fb_hline(x, uy, it->w, ink);
                p->box_x = x + it->w - 1;
                p->box_y = y;
                p->box_h = it->h;
            }
        }
        break;
    }
    case RW_BULLET:
        ui_fb_fill_rect(x, y, it->w, it->h, ui_role(UI_ROLE_TEXT));
        break;
    case RW_BAR:
        ui_fb_fill_rect(x, y, it->w, it->h, ui_role(UI_ROLE_FRAME));
        break;
    case RW_RULE:
        ui_fb_hline(x, y, it->w, ui_role(UI_ROLE_FRAME));
        break;
    default:
        break;
    }
    return true;
}

void ui_rich_paint(ui_widget_t *w)
{
    ui_rich_t *rt = w->data;
    if (!rt) {
        return;
    }
    ui_rect_t a = ui_rich_area(w);
    int mx = ui_rich_max_top(w);
    rt->top = (int16_t)(rt->top < 0 ? 0 : rt->top > mx ? mx : rt->top);
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t c = ui_rect_intersect(old, a);
    if (c.w > 0 && c.h > 0) {
        ui_fb_set_clip(&c);
        paint_t p = {rt, a, 0, 0, 0};
        rich_walk(rt, a.w, paint_item, &p);
        box_end(&p, p.box_x);
        ui_fb_set_clip(&old);
    }
}

/* ---- Links --------------------------------------------------------------------------------- */

typedef struct {
    const ui_rich_t *rt;
    ui_rect_t a;
    int x, y;
    int link;
} hit_t;

static bool hit_item(void *ctx, const rw_item_t *it)
{
    hit_t *h = ctx;
    int x = h->a.x + it->x, y = h->a.y + it->y - h->rt->top;
    if (y > h->y) {
        return false;
    }
    if (it->kind == RW_CHAR && it->link && h->y >= y && h->y < y + it->h && h->x >= x - 1 &&
        h->x < x + it->w + 1) {
        h->link = it->link;
        return false;
    }
    return true;
}

int ui_rich_link_at(ui_widget_t *w, int x, int y)
{
    ui_rich_t *rt = w->data;
    ui_rect_t a = ui_rich_area(w);
    if (!rt || !ui_rect_contains(&a, x, y)) {
        return 0;
    }
    hit_t h = {rt, a, x, y, 0};
    rich_walk(rt, a.w, hit_item, &h);
    return h.link;
}

/* The links in sight, found in one walk and kept until the text or its place changes. */
#define SEEN_MAX 32
static struct {
    const ui_rich_t *rt;
    const char *text;
    int len, top, n;
    ui_rect_t a, r[SEEN_MAX];
    uint16_t link[SEEN_MAX];
} s_seen;

static void seen_stale(void)
{
    s_seen.rt = NULL;
}

static bool seen_item(void *ctx, const rw_item_t *it)
{
    (void)ctx;
    int x = s_seen.a.x + it->x, y = s_seen.a.y + it->y - s_seen.top;
    if (y + it->h > s_seen.a.y + s_seen.a.h) {
        return false;
    }
    if (it->kind != RW_CHAR || !it->link || y < s_seen.a.y) {
        return true;
    }
    int k = s_seen.n - 1;
    if (k >= 0 && s_seen.link[k] == it->link) {
        if (s_seen.r[k].y == y) {
            s_seen.r[k].w = (int16_t)(x + it->w - s_seen.r[k].x);
        }
        return true;
    }
    if (s_seen.n == SEEN_MAX) {
        return false;
    }
    s_seen.r[s_seen.n] = ui_rect(x, y, it->w, it->h);
    s_seen.link[s_seen.n++] = it->link;
    return true;
}

bool ui_rich_seen_link(ui_widget_t *w, int i, ui_rect_t *r, int *n)
{
    ui_rich_t *rt = w->data;
    if (!rt || !rt->text || i < 0) {
        return false;
    }
    ui_rect_t a = ui_rich_area(w);
    if (s_seen.rt != rt || s_seen.text != rt->text || s_seen.len != rt->len ||
        s_seen.top != rt->top || memcmp(&s_seen.a, &a, sizeof(a)) != 0) {
        s_seen.rt = rt;
        s_seen.text = rt->text;
        s_seen.len = rt->len;
        s_seen.top = rt->top;
        s_seen.a = a;
        s_seen.n = 0;
        rich_walk(rt, a.w, seen_item, NULL);
    }
    if (i >= s_seen.n) {
        return false;
    }
    *r = s_seen.r[i];
    *n = s_seen.link[i];
    return true;
}

int ui_rich_link_target(const ui_rich_t *rt, int n, char *out, int cap)
{
    if (!rt || !rt->text || n < 1 || cap < 1) {
        return -1;
    }
    uint16_t link_no = 0;
    for (int pos = 0; pos < rt->len;) {
        int e = pos;
        while (e < rt->len && rt->text[e] != '\n') {
            e++;
        }
        inl_t s = {rt->text, pos, e, false, 0, 0, 0, &link_no, 0, 0, {0}};
        uint32_t c;
        uint16_t raw;
        int clen;
        while (inl_next(&s, &c, &raw, &clen)) {
            if (s.link == n) {
                int a = s.link_end + 2, m = s.link_cls - a;
                m = m < cap - 1 ? m : utf8_clip(rt->text + a, cap - 1);
                memcpy(out, rt->text + a, (size_t)m);
                out[m] = '\0';
                return m;
            }
        }
        pos = e + 1;
    }
    return -1;
}

/* ---- Finding ------------------------------------------------------------------------------- */

#define FIND_MAX 63

typedef struct {
    uint32_t needle[FIND_MAX + 1]; /* code points, ASCII lowered */
    int n;
    int fail[FIND_MAX + 1];
    int state;
    uint16_t ring[FIND_MAX + 1]; /* the raw offsets of the last characters */
    int ri;
    int cur; /* the highlight now, -1: none */
    int count, first_s, first_e, last_s, last_e;
    int next_s, next_e, next_i; /* the first after cur */
    int prev_s, prev_e, prev_i; /* the last before cur */
    int at_s, at_i;             /* cur itself, if it is still a match */
    int want, want_s, want_e;   /* ui_rich_find_nth's match (0: none wanted) */
} find_t;

static bool find_item(void *ctx, const rw_item_t *it)
{
    find_t *f = ctx;
    if (it->kind == RW_LINE_END) {
        f->state = 0;
        return true;
    }
    if (it->kind != RW_CHAR) {
        return true;
    }
    uint32_t folded[2]; /* "ß" counts as "ss", "É" as "e" (ui/textcmp.h) */
    int nf = ui_char_fold(it->c, folded);
    for (int fi = 0; fi < nf; fi++) {
        uint32_t c = folded[fi];
        f->ring[f->ri] = it->raw;
        f->ri = (f->ri + 1) % (FIND_MAX + 1);
        while (f->state > 0 && f->needle[f->state] != c) {
            f->state = f->fail[f->state];
        }
        if (f->needle[f->state] == c) {
            f->state++;
        }
        if (f->state == f->n) {
            int s = f->ring[(f->ri - f->n + 2 * (FIND_MAX + 1)) % (FIND_MAX + 1)];
            int e = it->raw + it->len;
            f->count++;
            if (f->count == 1) {
                f->first_s = s;
                f->first_e = e;
            }
            if (f->count == f->want) {
                f->want_s = s;
                f->want_e = e;
            }
            f->last_s = s;
            f->last_e = e;
            if (s > f->cur && f->next_i == 0) {
                f->next_s = s;
                f->next_e = e;
                f->next_i = f->count;
            }
            if (s < f->cur) {
                f->prev_s = s;
                f->prev_e = e;
                f->prev_i = f->count;
            }
            if (s == f->cur) {
                f->at_i = f->count;
                f->at_s = e;
            }
            f->state = f->fail[f->state];
        }
    }
    return true;
}

typedef struct {
    int raw, y, h;
    bool found;
} ypos_t;

static bool ypos_item(void *ctx, const rw_item_t *it)
{
    ypos_t *p = ctx;
    if (it->kind == RW_CHAR && it->raw >= p->raw) {
        p->y = it->y;
        p->h = it->h;
        p->found = true;
        return false;
    }
    return true;
}

static int rich_find(ui_widget_t *w, const char *needle, int dir, int nth, int *count);

int ui_rich_find(ui_widget_t *w, const char *needle, int dir, int *count)
{
    return rich_find(w, needle, dir, 0, count);
}

int ui_rich_find_nth(ui_widget_t *w, const char *needle, int nth)
{
    return nth > 0 ? rich_find(w, needle, 0, nth, NULL) : 0;
}

static int rich_find(ui_widget_t *w, const char *needle, int dir, int nth, int *count)
{
    static find_t f;
    ui_rich_t *rt = w->data;
    if (count) {
        *count = 0;
    }
    if (!rt) {
        return 0;
    }
    int bytes = needle ? (int)strlen(needle) : 0;
    memset(&f, 0, sizeof(f));
    int n = 0;
    for (int at = 0, len; at < bytes; at += len ? len : 1) {
        uint32_t folded[2];
        int nf = ui_char_fold(utf8_decode(needle + at, bytes - at, &len), folded);
        for (int k = 0; k < nf; k++) {
            if (n >= FIND_MAX) {
                n = FIND_MAX + 1;
                break;
            }
            f.needle[n++] = folded[k];
        }
    }
    if (n == 0 || n > FIND_MAX) {
        rt->hl_start = rt->hl_end = 0;
        return 0;
    }
    f.n = n;
    f.fail[0] = f.fail[1] = 0; /* the KMP failure table */
    for (int i = 1, j = 0; i < n; i++) {
        while (j > 0 && f.needle[i] != f.needle[j]) {
            j = f.fail[j];
        }
        if (f.needle[i] == f.needle[j]) {
            j++;
        }
        f.fail[i + 1] = j;
    }
    f.cur = rt->hl_end > rt->hl_start ? rt->hl_start : -1;
    f.want = nth;
    rich_walk(rt, NO_WRAP, find_item, &f); /* unwrapped: no space lost at a wrap */
    if (count) {
        *count = f.count;
    }
    if (f.count == 0) {
        rt->hl_start = rt->hl_end = 0;
        return 0;
    }
    int s, e, idx;
    if (nth > 0 && nth > f.count) {
        rt->hl_start = rt->hl_end = 0;
        return 0;
    }
    if (nth > 0) {
        s = f.want_s, e = f.want_e, idx = nth;
    } else if (dir > 0 && f.next_i) {
        s = f.next_s, e = f.next_e, idx = f.next_i;
    } else if (dir > 0) { /* past the last: round to the first */
        s = f.first_s, e = f.first_e, idx = 1;
    } else if (dir < 0 && f.prev_i) {
        s = f.prev_s, e = f.prev_e, idx = f.prev_i;
    } else if (dir < 0) {
        s = f.last_s, e = f.last_e, idx = f.count;
    } else if (f.at_i) { /* typing on: the match shown still matches */
        s = f.cur, e = f.at_s, idx = f.at_i;
    } else if (f.next_i) {
        s = f.next_s, e = f.next_e, idx = f.next_i;
    } else {
        s = f.first_s, e = f.first_e, idx = 1;
    }
    rt->hl_start = (uint16_t)s;
    rt->hl_end = (uint16_t)e;
    /* into view: in the top two thirds */
    ui_rect_t a = ui_rich_area(w);
    ypos_t yp = {s, 0, 0, false};
    rich_walk(rt, a.w, ypos_item, &yp);
    if (yp.found && (yp.y < rt->top || yp.y + yp.h > rt->top + a.h * 2 / 3)) {
        int top = yp.y - a.h / 3, mx = ui_rich_max_top(w);
        rt->top = (int16_t)(top < 0 ? 0 : top > mx ? mx : top);
    }
    return idx;
}

/* ---- The text without its markup (2026-12-17: holding a view to copy) ---------------- */

typedef struct {
    char *out;
    int cap, n;
    int ls; /* where the line started */
    bool line_has;
} plain_t;

static void plain_put(plain_t *p, const char *s, int n)
{
    if (p->n + n < p->cap) {
        memcpy(p->out + p->n, s, (size_t)n);
        p->n += n;
    }
}

static bool plain_item(void *ctx, const rw_item_t *it)
{
    plain_t *p = ctx;
    if (it->kind == RW_CHAR) {
        char u[4];
        plain_put(p, u, utf8_encode(it->c, u));
        p->line_has = true;
    } else if (it->kind == RW_BULLET && p->n + 2 < p->cap) { /* it comes after the line's letters */
        memmove(p->out + p->ls + 2, p->out + p->ls, (size_t)(p->n - p->ls));
        memcpy(p->out + p->ls, "- ", 2);
        p->n += 2;
    } else if (it->kind == RW_LINE_END) {
        plain_put(p, "\n", 1);
        p->ls = p->n;
        p->line_has = false;
    }
    return true;
}

int ui_rich_plain(const ui_rich_t *rt, char *out, int cap)
{
    if (!out || cap <= 0) {
        return 0;
    }
    plain_t p = {out, cap, 0, 0, false};
    if (rt) {
        rich_walk(rt, 30000, plain_item, &p); /* wide: lines break only where the text does */
    }
    while (p.n > 0 && p.out[p.n - 1] == '\n') {
        p.n--;
    }
    out[p.n] = '\0';
    return p.n;
}
