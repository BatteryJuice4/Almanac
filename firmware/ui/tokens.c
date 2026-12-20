/*
 * tokens.c — token fields (tokens.h).
 */
#include "ui/tokens.h"

#include <stdio.h>
#include <string.h>

#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/textcmp.h"
#include "ui/theme.h"
#include "ui/utf8.h"

#define PAD_X 3
#define PAD_Y 3
#define GAP 3       /* between chips */
#define ROOM_MIN 48 /* the least room to type after the last chip on its line */
#define X_W 11      /* the chosen chip's x */
#define EDIT_FIELD 1

typedef struct {
    int16_t x, line, w;
} place_t;

static void draw(ui_widget_t *w);
static bool handle(ui_widget_t *w, const evt_t *e);
static bool spot(ui_widget_t *w, int i, ui_rect_t *r);

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int line_h(void)
{
    return ui_font_std.line_height + 4;
}

void ui_tokens_init(ui_tokens_t *t, char (*text)[UI_TOK_LEN])
{
    *t = (ui_tokens_t){.gadget = {draw, handle, spot, 0}, .text = text, .chosen = -1, .down = -2};
}

static bool same(const char *a, const char *b)
{
    int k;
    return ui_str_starts(a, b, &k) && a[k] == '\0' && ui_str_starts(b, a, &k) && b[k] == '\0';
}

int ui_tokens_add(ui_tokens_t *t, const char *s)
{
    while (*s == ' ') {
        s++;
    }
    int n = (int)strlen(s);
    while (n > 0 && s[n - 1] == ' ') {
        n--;
    }
    if (n == 0 || t->n >= UI_TOK_MAX) {
        return -1;
    }
    char buf[UI_TOK_LEN];
    n = n < UI_TOK_LEN - 1 ? n : utf8_clip(s, UI_TOK_LEN - 1);
    memcpy(buf, s, (size_t)n);
    buf[n] = '\0';
    for (int i = 0; i < t->n; i++) {
        if (same(t->text[i], buf)) {
            return -1;
        }
    }
    memcpy(t->text[t->n], buf, (size_t)n + 1);
    return t->n++;
}

void ui_tokens_remove(ui_tokens_t *t, int i)
{
    if (i < 0 || i >= t->n) {
        return;
    }
    memmove(t->text[i], t->text[i + 1], (size_t)(t->n - i - 1) * UI_TOK_LEN);
    t->n--;
    t->chosen = (int16_t)(t->chosen == i ? -1 : t->chosen > i ? t->chosen - 1 : t->chosen);
}

/* ---- Layout ---- */

static int inner_w(const ui_widget_t *w)
{
    return w->r.w - 2 * PAD_X;
}

static int visible_lines(const ui_widget_t *w)
{
    int n = (w->r.h - 2 * PAD_Y + 2) / line_h();
    return n > 0 ? n : 1;
}

static int chip_w(const ui_tokens_t *t, const ui_widget_t *w, int i)
{
    int cw = ui_text_width(&ui_font_std, t->text[i]) + 8 + (i == t->chosen ? X_W : 0);
    return cw < inner_w(w) ? cw : inner_w(w);
}

/* Where each chip goes and the room to type; returns the lines used. */
static int layout(const ui_tokens_t *t, const ui_widget_t *w, place_t *p, place_t *room)
{
    int iw = inner_w(w), x = 0, line = 0;
    for (int i = 0; i < t->n; i++) {
        int cw = chip_w(t, w, i);
        if (x > 0 && x + cw > iw) {
            line++;
            x = 0;
        }
        p[i] = (place_t){(int16_t)x, (int16_t)line, (int16_t)cw};
        x += cw + GAP;
    }
    if (iw - x >= ROOM_MIN || x == 0) {
        *room = (place_t){(int16_t)x, (int16_t)line, (int16_t)(iw - x)};
    } else {
        *room = (place_t){0, (int16_t)(line + 1), (int16_t)iw};
    }
    return room->line + 1;
}

static ui_rect_t rect_of(const ui_tokens_t *t, const ui_widget_t *w, place_t p)
{
    return ui_rect(w->r.x + PAD_X + p.x, w->r.y + PAD_Y + (p.line - t->top) * line_h(), p.w,
                   line_h() - 2);
}

static bool line_shown(const ui_tokens_t *t, const ui_widget_t *w, int line)
{
    return line >= t->top && line < t->top + visible_lines(w);
}

void ui_tokens_show(ui_tokens_t *t, const ui_widget_t *w)
{
    place_t p[UI_TOK_MAX], room;
    int lines = layout(t, w, p, &room);
    int want = t->chosen >= 0 ? p[t->chosen].line : room.line;
    int vis = visible_lines(w);
    if (want < t->top) {
        t->top = (int16_t)want;
    } else if (want >= t->top + vis) {
        t->top = (int16_t)(want - vis + 1);
    }
    t->top = (int16_t)clampi(t->top, 0, lines > vis ? lines - vis : 0);
}

/* ---- Drawing ---- */

static void draw_x(int x, int y, ui_color_t c)
{
    for (int k = 0; k < 5; k++) {
        ui_fb_set_pixel(x + k, y + k, c);
        ui_fb_set_pixel(x + 4 - k, y + k, c);
    }
}

static void draw(ui_widget_t *w)
{
    ui_tokens_t *t = (ui_tokens_t *)w->data;
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, w->r);
    if (clip.w <= 0 || clip.h <= 0) {
        return;
    }
    ui_fb_set_clip(&clip);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    ui_rect_t in = ui_rect(w->r.x + 1, w->r.y + 1, w->r.w - 2, w->r.h - 2);
    ui_rect_t inner = ui_rect_intersect(clip, in);
    ui_fb_set_clip(&inner);
    place_t p[UI_TOK_MAX], room;
    int lines = layout(t, w, p, &room);
    const ui_font_t *fn = &ui_font_std;
    for (int i = 0; i < t->n; i++) {
        if (!line_shown(t, w, p[i].line)) {
            continue;
        }
        ui_rect_t r = rect_of(t, w, p[i]);
        bool sel = i == t->chosen;
        ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        if (sel) {
            ui_fill_round_rect(r, 4, ui_role(UI_ROLE_SELECT_BG));
            draw_x(r.x + r.w - X_W + 1, r.y + (r.h - 5) / 2, fg);
        } else {
            ui_draw_round_rect(r, 4, ui_role(UI_ROLE_FRAME));
        }
        ui_text_draw_trunc(fn, r.x + 4, ui_text_center_y(fn, r.y, r.h), t->text[i],
                           r.w - 8 - (sel ? X_W : 0), fg);
    }
    if (t->n == 0 && t->hint && line_shown(t, w, room.line)) {
        ui_rect_t r = rect_of(t, w, room);
        ui_text_draw_trunc(&ui_font_small, r.x + 2, ui_text_center_y(&ui_font_small, r.y, r.h),
                           t->hint, r.w - 4, ui_role(UI_ROLE_TEXT));
    }
    int vis = visible_lines(w);
    if (lines > vis) { /* more lines than show: where these are */
        int h = w->r.h - 4, th = h * vis / lines, ty = h * t->top / lines;
        ui_fb_fill_dither(w->r.x + w->r.w - 3, w->r.y + 2, 1, h, ui_role(UI_ROLE_FRAME));
        ui_fb_fill_rect(w->r.x + w->r.w - 3, w->r.y + 2 + ty, 1, th > 4 ? th : 4,
                        ui_role(UI_ROLE_TEXT));
    }
    ui_fb_set_clip(&old);
}

/* ---- The pen ---- */

/* The keys' places: the tokens in sight, the room for a new one, the chosen token's x. */
static bool spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    const ui_tokens_t *t = (const ui_tokens_t *)w->data;
    place_t p[UI_TOK_MAX], room;
    layout(t, w, p, &room);
    for (int k = 0; k <= t->n; k++) {
        place_t at = k < t->n ? p[k] : room;
        if (!line_shown(t, w, at.line)) {
            continue;
        }
        *r = rect_of(t, w, at);
        if (k < t->n && k == t->chosen) {
            if (i == 0) {
                r->w = (int16_t)(r->w - X_W - 2);
            } else if (i == 1) {
                r->x = (int16_t)(r->x + r->w - X_W - 2);
                r->w = X_W + 2;
            }
            i--;
        }
        if (i-- <= 0) {
            return true;
        }
    }
    return false;
}

static int part_at(const ui_tokens_t *t, const ui_widget_t *w, int x, int y)
{
    if (!ui_rect_contains(&w->r, x, y)) {
        return -2;
    }
    place_t p[UI_TOK_MAX], room;
    layout(t, w, p, &room);
    for (int i = 0; i < t->n; i++) {
        if (!line_shown(t, w, p[i].line)) {
            continue;
        }
        ui_rect_t r = rect_of(t, w, p[i]);
        if (ui_rect_contains(&r, x, y)) {
            return i == t->chosen && x >= r.x + r.w - X_W - 2 ? UI_TOK_X_BASE + i : i;
        }
    }
    return UI_TOK_ROOM;
}

static bool handle(ui_widget_t *w, const evt_t *e)
{
    ui_tokens_t *t = (ui_tokens_t *)w->data;
    int part = part_at(t, w, e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_DOWN) {
        t->down = (int16_t)part;
    } else if (e->type == EVT_PEN_UP) {
        int down = t->down;
        t->down = -2;
        if (part == down && part != -2) {
            evt_t s = {.type = EVT_CTL_SELECT};
            s.ctl.id = w->id;
            s.ctl.value = (int16_t)part;
            evt_post(&s);
        }
    }
    return true;
}

/* ---- Choosing, removing, typing ---- */

static void put(ui_tok_news_t *news, int *nn, int what, int index)
{
    if (*nn < UI_TOK_MAX + 2) {
        news[(*nn)++] = (ui_tok_news_t){(uint8_t)what, (int8_t)index};
    }
}

static void redraw(ui_form_t *f, ui_widget_t *w, ui_tokens_t *t)
{
    ui_tokens_show(t, w);
    ui_form_draw_widget(f, w->id);
}

/* Backspace with nothing typed: chooses the last token, or takes out the chosen one. */
static void back(ui_tokens_t *t, ui_tok_news_t *news, int *nn)
{
    if (t->chosen >= 0) {
        int i = t->chosen;
        ui_tokens_remove(t, i);
        put(news, nn, UI_TOK_REMOVED, i);
    } else if (t->n > 0) {
        t->chosen = (int16_t)(t->n - 1);
        put(news, nn, UI_TOK_CHOSEN, t->chosen);
    }
}

static bool ends_token(uint16_t c)
{
    return c == '\n' || c == '\t' || c == ',' || c == ';';
}

/* Types new tokens in a one-line field in the room after the last one. */
static int edit(ui_form_t *f, ui_widget_t *w, ui_tokens_t *t, uint32_t first, ui_tok_news_t *news)
{
    int nn = 0;
    char buf[UI_TOK_LEN] = "";
    if (first) {
        buf[utf8_encode(first, buf)] = '\0';
    }
    ui_field_t field = {.buf = buf, .cap = sizeof(buf), .editable = true,
                        .choices = t->choices, .nchoices = t->nchoices};
    field.len = field.cursor = (uint16_t)strlen(buf);
    ui_widget_t fw[] = {{.id = EDIT_FIELD, .kind = UI_FIELD, .data = &field,
                         .style = UI_S_FIELD_SUGGEST}};
    ui_form_t ef = {.widgets = fw, .count = 1, .track = -1};
    bool done = false;
    int tap_after = -1;
    t->chosen = -1;
    while (!done) {
        redraw(f, w, t);
        place_t p[UI_TOK_MAX], room;
        layout(t, w, p, &room);
        fw[0].r = rect_of(t, w, room);
        if (fw[0].r.y + fw[0].r.h > w->r.y + w->r.h - 1) {
            fw[0].r.h = (int16_t)(w->r.y + w->r.h - 1 - fw[0].r.y);
        }
        ui_widget_draw(&ef, &fw[0], false);
        ui_form_set_focus(&ef, EDIT_FIELD);
        evt_t e;
        bool again = false;
        while (!again) {
            if (!ui_modal_get(&e, -1)) {
                done = true;
                break;
            }
            if (e.type == EVT_CHAR && ends_token(e.key.code)) {
                const char *s = e.key.code == '\n' ? ui_field_suggestion(&fw[0]) : NULL;
                int i = ui_tokens_add(t, s ? s : buf);
                if (i >= 0) {
                    put(news, &nn, UI_TOK_ADDED, i);
                }
                buf[0] = '\0';
                field.len = field.cursor = field.sel_start = field.sel_end = 0;
                again = true;
            } else if (e.type == EVT_CHAR && e.key.code == '\b' && field.len == 0) {
                back(t, news, &nn); /* chosen (dark until typing goes on), or taken out */
                again = true;
            } else if (e.type == EVT_PEN_DOWN && !ui_rect_contains(&fw[0].r, e.pen.x, e.pen.y)) {
                done = true;
                int part = part_at(t, w, e.pen.x, e.pen.y);
                if (part == -2) { /* the tap goes on to whatever it was on, after the news */
                    t->owed[0] = e;
                    ui_modal_wait_up(&e, &t->owed[1]);
                    t->owing = true;
                } else if (part >= 0 && part < t->n) {
                    tap_after = part; /* a token: chosen once what was typed is kept */
                }
                break;
            } else {
                ui_form_handle(&ef, &e);
                if (e.type == EVT_CHAR && t->chosen >= 0) { /* typing goes on: let it go */
                    t->chosen = -1;
                    again = true;
                }
            }
        }
    }
    int i = ui_tokens_add(t, buf); /* what was typed is kept */
    if (i >= 0) {
        put(news, &nn, UI_TOK_ADDED, i);
    }
    ui_form_closed(&ef);
    ui_modal_over();
    t->chosen = (int16_t)(tap_after < t->n ? tap_after : -1);
    if (t->chosen >= 0) {
        put(news, &nn, UI_TOK_CHOSEN, t->chosen);
    }
    t->down = -2; /* the pen up of that tap does nothing more */
    redraw(f, w, t);
    return nn;
}

void ui_tokens_post_owed(ui_tokens_t *t)
{
    if (t->owing) {
        t->owing = false;
        evt_post(&t->owed[0]);
        evt_post(&t->owed[1]);
    }
}

int ui_tokens_tap(ui_form_t *f, ui_widget_t *w, ui_tokens_t *t, int part, ui_tok_news_t *news)
{
    int nn = 0;
    if (part >= UI_TOK_X_BASE && part - UI_TOK_X_BASE < t->n) {
        ui_tokens_remove(t, part - UI_TOK_X_BASE);
        put(news, &nn, UI_TOK_REMOVED, part - UI_TOK_X_BASE);
        redraw(f, w, t);
        return nn;
    }
    if (part >= 0 && part < t->n) {
        t->chosen = (int16_t)part;
        redraw(f, w, t);
        put(news, &nn, UI_TOK_CHOSEN, part);
        return nn;
    }
    if (part == UI_TOK_ROOM) {
        return edit(f, w, t, 0, news);
    }
    return 0;
}

int ui_tokens_char(ui_form_t *f, ui_widget_t *w, ui_tokens_t *t, uint32_t ch,
                   ui_tok_news_t *news)
{
    int nn = 0;
    if (ch == '\b') {
        back(t, news, &nn);
        redraw(f, w, t);
        return nn;
    }
    if (ends_token((uint16_t)ch) || ch < ' ') {
        return 0;
    }
    return edit(f, w, t, ch, news);
}
