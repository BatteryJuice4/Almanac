#include "ui/kbd.h"

#include <stddef.h>
#include <stdlib.h>

#include "hal.h"
#include "os/os.h"
#include "ui/accent.h"
#include "ui/draw.h"
#include "ui/font.h"
#include "ui/form.h"
#include "ui/silk.h"
#include "ui/utf8.h"

/* Special keys (not characters): in the private use area, above every character. */
enum { K_SHIFT = 0xF800, K_ALPHA, K_NUM, K_ACC, K_HIDE };

typedef struct {
    const char *label;
    uint16_t code;  /* character, or K_* */
    uint8_t width;  /* in half key units; every row adds up to ROW_UNITS */
} kbd_key_t;

#define ROWS      4
#define ROW_UNITS 20

/* Key size from the room the silkscreen gives (ui_silk_kbd_rect()): 23 x 29 pixels in the
 * 2.7" panel's writing area, 23 x 19 across the 4.4" panel's whole silkscreen. */
typedef struct {
    int x, y, unit_w, key_h; /* unit_w: pixels per key (two half units) */
} kbd_geom_t;

static kbd_geom_t geom(void)
{
    ui_rect_t r = ui_silk_kbd_rect();
    return (kbd_geom_t){r.x + 1, r.y + 1, (r.w - 2) / (ROW_UNITS / 2), (r.h - 2) / ROWS};
}

#define K(l, c) {l, c, 2}

static const kbd_key_t s_alpha[ROWS][12] = {
    {K("q", 'q'), K("w", 'w'), K("e", 'e'), K("r", 'r'), K("t", 't'), K("y", 'y'), K("u", 'u'),
     K("i", 'i'), K("o", 'o'), K("p", 'p')},
    {K("a", 'a'), K("s", 's'), K("d", 'd'), K("f", 'f'), K("g", 'g'), K("h", 'h'), K("j", 'j'),
     K("k", 'k'), K("l", 'l'), K("'", '\'')},
    {{"Shift", K_SHIFT, 3}, K("z", 'z'), K("x", 'x'), K("c", 'c'), K("v", 'v'), K("b", 'b'),
     K("n", 'n'), K("m", 'm'), {"Back", '\b', 3}},
    {{"123", K_NUM, 3}, K(",", ','), {"\xc3\xa0\xc3\xa9", K_ACC, 2}, {"", ' ', 5}, K(".", '.'),
     {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

static const kbd_key_t s_num[ROWS][12] = {
    {K("1", '1'), K("2", '2'), K("3", '3'), K("4", '4'), K("5", '5'), K("6", '6'), K("7", '7'),
     K("8", '8'), K("9", '9'), K("0", '0')},
    {K("-", '-'), K("/", '/'), K(":", ':'), K(";", ';'), K("(", '('), K(")", ')'), K("$", '$'),
     K("&", '&'), K("@", '@'), K("\"", '"')},
    {{"abc", K_ALPHA, 3}, K("+", '+'), K("=", '='), K("*", '*'), K("%", '%'), K("?", '?'),
     K("!", '!'), K("#", '#'), {"Back", '\b', 3}},
    {{"_", '_', 3}, K(",", ','), {"\xc3\xa0\xc3\xa9", K_ACC, 2}, {"", ' ', 5}, K(".", '.'),
     {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

/* Accented letters and symbols (our own layout). Holding a letter on the letters page shows
 * the rest of its accented forms. */
static const kbd_key_t s_acc[ROWS][12] = {
    {K("\xc3\xa0", 0xE0), K("\xc3\xa1", 0xE1), K("\xc3\xa2", 0xE2), K("\xc3\xa4", 0xE4),
     K("\xc3\xa3", 0xE3), K("\xc3\xa5", 0xE5), K("\xc3\xa6", 0xE6), K("\xc3\xa7", 0xE7),
     K("\xc3\xa8", 0xE8), K("\xc3\xa9", 0xE9)},
    {K("\xc3\xaa", 0xEA), K("\xc3\xab", 0xEB), K("\xc3\xad", 0xED), K("\xc3\xae", 0xEE),
     K("\xc3\xaf", 0xEF), K("\xc3\xb1", 0xF1), K("\xc3\xb3", 0xF3), K("\xc3\xb4", 0xF4),
     K("\xc3\xb6", 0xF6), K("\xc3\xb8", 0xF8)},
    {{"Shift", K_SHIFT, 3}, K("\xc3\xba", 0xFA), K("\xc3\xbb", 0xFB), K("\xc3\xbc", 0xFC),
     K("\xc3\x9f", 0xDF), K("\xc5\x93", 0x153), K("\xc2\xbf", 0xBF), K("\xc2\xa1", 0xA1),
     {"Back", '\b', 3}},
    {{"abc", K_ALPHA, 3}, K("\xc2\xab", 0xAB), K("\xc2\xbb", 0xBB), {"", ' ', 5},
     K("\xe2\x82\xac", 0x20AC), {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

/* What holding a key that is not a letter offers. */
static const struct {
    uint16_t key;
    uint16_t more[6];
} k_hold_sym[] = {
    {'\'', {0x2019, 0x2018, 0x201A, 0x2039, 0x203A}},
    {'"', {0x201C, 0x201D, 0x201E, 0xAB, 0xBB}},
    {'.', {0x2026, 0x2022, 0xB7}},
    {',', {0x201E, 0x201A, 0xAB, 0xBB}},
    {'-', {0x2013, 0x2014, 0xB1}},
    {'?', {0xBF}},
    {'!', {0xA1}},
    {'$', {0x20AC, 0xA3, 0xA5, 0xA2}},
    {'/', {0xF7}},
    {'*', {0xD7, 0x2022, 0x2020, 0x2021}},
    {'%', {0x2030}},
    {'0', {0xB0}},
    {'1', {0xB9, 0xBD, 0xBC}},
    {'2', {0xB2}},
    {'3', {0xB3, 0xBE}},
    {'+', {0xB1}},
    {'&', {0xA7, 0xB6}},
    {'@', {0xA9, 0xAE, 0x2122}},
};


#define HOLD_MAX 10 /* choices a hold shows: one row of keys */

static ui_kbd_mode_t s_mode = UI_KBD_OFF;
static uint64_t s_hold_at;           /* when the held key shows its choices; 0 = none */
static uint16_t s_alt[HOLD_MAX];     /* the choices shown, as typed (case applied) */
static int s_nalt;                   /* 0: no choices showing */
static int s_alt_sel = -1;           /* the choice under the pen */
static int s_alt_row;                /* the row of keys they cover */
static bool s_shift;
static int s_down_row = -1, s_down_col = -1; /* key the pen went down on */
static bool s_pressed;                      /* pen still on that key */

static const kbd_key_t (*layout(void))[12]
{
    return s_mode == UI_KBD_NUM ? s_num : s_mode == UI_KBD_ACC ? s_acc : s_alpha;
}

ui_kbd_mode_t ui_kbd_mode(void)
{
    return s_mode;
}

static ui_rect_t key_rect(int row, int col)
{
    const kbd_key_t *k = layout()[row];
    int units = 0;
    for (int i = 0; i < col; i++) {
        units += k[i].width;
    }
    kbd_geom_t g = geom();
    int x0 = g.x + units * g.unit_w / 2;
    int x1 = g.x + (units + k[col].width) * g.unit_w / 2;
    return ui_rect(x0, g.y + row * g.key_h, x1 - x0, g.key_h);
}

static int row_len(int row)
{
    const kbd_key_t *k = layout()[row];
    int n = 0, units = 0;
    while (n < 12 && units < ROW_UNITS && k[n].width) {
        units += k[n++].width;
    }
    return n;
}

static void draw_key(int row, int col, bool pressed)
{
    const kbd_key_t *k = &layout()[row][col];
    ui_rect_t r = key_rect(row, col);
    ui_rect_t in = ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
    bool on = pressed || (k->code == K_SHIFT && s_shift);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    ui_fill_round_rect(in, 2, on ? ink : bg);
    ui_draw_round_rect(in, 2, ink);
    const char *label = k->label;
    char up[5];
    if (s_shift && k->code < K_SHIFT && utf8_is_letter(k->code)) {
        int n = utf8_encode(utf8_upper(k->code), up); /* ß has no capital: stays */
        up[n] = '\0';
        label = up;
    }
    ui_color_t fg = on ? bg : ink;
    if (k->code == '\n') {
        /* Return: a hooked arrow pointing left. */
        int cx = in.x + in.w / 2, cy = in.y + in.h / 2;
        ui_fb_vline(cx + 6, cy - 5, 6, fg);
        ui_fb_hline(cx - 5, cy, 12, fg);
        ui_fb_line(cx - 5, cy, cx - 2, cy - 3, fg);
        ui_fb_line(cx - 5, cy, cx - 2, cy + 3, fg);
        return;
    }
    const ui_font_t *f =
        (k->code < K_SHIFT && label[0] && utf8_count(label, -1) == 1) ? &ui_font_std
                                                                      : &ui_font_small;
    ui_draw_text_centered(f, in, label, fg);
}

void ui_kbd_draw(void)
{
    if (s_mode == UI_KBD_OFF) {
        return;
    }
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_rect_t kb = ui_silk_kbd_rect();
    ui_fb_fill_rect(kb.x, kb.y, kb.w, kb.h, ui_role(UI_ROLE_SILK_BG));
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < row_len(r); c++) {
            draw_key(r, c, false);
        }
    }
    ui_fb_set_clip(&old);
}

void ui_kbd_set_mode(ui_kbd_mode_t mode)
{
    s_mode = mode;
    s_shift = false;
    s_down_row = s_down_col = -1;
    s_hold_at = 0;
    s_nalt = 0;
    ui_silk_draw();
}

static bool key_at(int x, int y, int *row, int *col)
{
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < row_len(r); c++) {
            ui_rect_t kr = key_rect(r, c);
            if (ui_rect_contains(&kr, x, y)) {
                *row = r;
                *col = c;
                return true;
            }
        }
    }
    return false;
}

static void redraw_key(int row, int col, bool pressed)
{
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    draw_key(row, col, pressed);
    ui_fb_set_clip(&old);
}

static void activate(const kbd_key_t *k)
{
    switch (k->code) {
    case K_SHIFT:
        s_shift = !s_shift;
        ui_kbd_draw(); /* letters change case */
        return;
    case K_ALPHA:
        ui_kbd_set_mode(UI_KBD_ALPHA);
        return;
    case K_NUM:
        ui_kbd_set_mode(UI_KBD_NUM);
        return;
    case K_ACC:
        ui_kbd_set_mode(UI_KBD_ACC);
        return;
    case K_HIDE:
        ui_kbd_set_mode(UI_KBD_OFF);
        return;
    default:
        break;
    }
    unsigned ch = k->code;
    if (s_shift) {
        ch = utf8_upper(ch);
    }
    evt_post_char(ch);
    if (s_shift) {
        s_shift = false; /* one letter only */
        ui_kbd_draw();
    }
}

/* ---- Holding a key: its other forms --------------------------------------------------- */

/* The choices for key code k (as on the letters and numbers pages); returns how many. */
static int hold_choices(unsigned k, uint16_t out[HOLD_MAX])
{
    int n = 0;
    if (s_shift) {
        k = utf8_upper(k);
    }
    for (unsigned i = 0; i < sizeof(k_hold_sym) / sizeof(k_hold_sym[0]); i++) {
        if (k_hold_sym[i].key == utf8_lower(k)) {
            for (int j = 0; j < 6 && k_hold_sym[i].more[j] && n < HOLD_MAX; j++) { /* symbols */
                out[n++] = k_hold_sym[i].more[j];
            }
            return n;
        }
    }
    return ui_accent_forms(k, out, HOLD_MAX); /* the letter's: è é ê ë ... */
}

/* Choice i's box: a key's size, in a row over the next row of keys (the one above, or
 * below for the top row), centred on the held key and kept on the keyboard. */
static ui_rect_t alt_rect(int i)
{
    kbd_geom_t g = geom();
    ui_rect_t key = key_rect(s_down_row, s_down_col);
    int w = g.unit_w, total = s_nalt * w;
    ui_rect_t kb = ui_silk_kbd_rect();
    int x0 = key.x + key.w / 2 - total / 2;
    x0 = x0 + total > kb.x + kb.w - 1 ? kb.x + kb.w - 1 - total : x0;
    x0 = x0 < kb.x + 1 ? kb.x + 1 : x0;
    return ui_rect(x0 + i * w, g.y + s_alt_row * g.key_h, w, g.key_h);
}

static void draw_alts(void)
{
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    ui_rect_t a = alt_rect(0), b = alt_rect(s_nalt - 1);
    ui_rect_t all = ui_rect(a.x - 1, a.y - 1, b.x + b.w - a.x + 2, a.h + 2);
    ui_fb_fill_rect(all.x, all.y, all.w, all.h, bg);
    ui_fb_rect(all.x, all.y, all.w, all.h, ink);
    for (int i = 0; i < s_nalt; i++) {
        ui_rect_t r = alt_rect(i);
        ui_rect_t in = ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
        bool on = i == s_alt_sel;
        ui_fill_round_rect(in, 2, on ? ink : bg);
        ui_draw_round_rect(in, 2, ink);
        char t[5];
        t[utf8_encode(s_alt[i], t)] = '\0';
        ui_draw_text_centered(&ui_font_std, in, t, on ? bg : ink);
    }
    ui_fb_set_clip(&old);
}

static void close_alts(void)
{
    s_nalt = 0;
    s_alt_sel = -1;
    ui_kbd_draw();
}

void ui_kbd_tick(void)
{
    if (!s_hold_at || s_nalt || s_down_row < 0 || !s_pressed) {
        return;
    }
    uint64_t now = hal_time_ms();
    if (now < s_hold_at) {
        os_set_timeout((int32_t)(s_hold_at - now));
        return;
    }
    s_hold_at = 0;
    uint16_t c[HOLD_MAX];
    int n = hold_choices(layout()[s_down_row][s_down_col].code, c);
    if (n == 0) {
        return;
    }
    for (int i = 0; i < n; i++) {
        s_alt[i] = c[i]; /* in the letter's case already */
    }
    s_nalt = n;
    s_alt_sel = -1;
    s_alt_row = s_down_row > 0 ? s_down_row - 1 : 1;
    draw_alts();
}

bool ui_kbd_holding(void)
{
    return s_hold_at != 0 || s_nalt > 0;
}

static int alt_at(int x, int y)
{
    for (int i = 0; i < s_nalt; i++) {
        ui_rect_t r = alt_rect(i);
        if (ui_rect_contains(&r, x, y)) {
            return i;
        }
    }
    return -1;
}

/* The pen while the choices show: moving picks one, lifting types it (or nothing, off
 * them). */
static void alts_pen(const evt_t *e)
{
    int i = alt_at(e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_MOVE) {
        if (i != s_alt_sel) {
            s_alt_sel = i;
            draw_alts();
        }
        return;
    }
    if (e->type == EVT_PEN_UP) {
        unsigned ch = i >= 0 ? s_alt[i] : 0;
        s_down_row = s_down_col = -1;
        s_pressed = false;
        close_alts();
        if (ch) {
            evt_post_char(ch);
            if (s_shift) {
                s_shift = false;
                ui_kbd_draw();
            }
        }
    }
}

void ui_kbd_pen(const evt_t *e)
{
    int row, col;
    if (s_nalt) {
        alts_pen(e);
        return;
    }
    bool hit = key_at(e->pen.x, e->pen.y, &row, &col);
    switch (e->type) {
    case EVT_PEN_DOWN:
        if (s_nalt) {
            close_alts(); /* left showing: a new tap starts again */
        }
        s_down_row = hit ? row : -1;
        s_down_col = hit ? col : -1;
        s_pressed = hit;
        s_hold_at = 0;
        if (hit) {
            redraw_key(row, col, true);
            if (s_mode != UI_KBD_ACC) {
                s_hold_at = hal_time_ms() + UI_HOLD_MS;
                os_set_timeout(UI_HOLD_MS);
            }
        }
        break;
    case EVT_PEN_MOVE:
        if (s_down_row >= 0) {
            bool on = hit && row == s_down_row && col == s_down_col;
            if (on != s_pressed) {
                s_pressed = on;
                s_hold_at = on ? s_hold_at : 0; /* slid off: no choices */
                redraw_key(s_down_row, s_down_col, on);
            }
        }
        break;
    case EVT_PEN_UP:
        s_hold_at = 0;
        if (s_down_row >= 0) {
            int r = s_down_row, c = s_down_col;
            s_down_row = s_down_col = -1;
            s_pressed = false;
            redraw_key(r, c, false);
            if (hit && row == r && col == c) {
                activate(&layout()[r][c]);
            }
        }
        break;
    default:
        break;
    }
}
