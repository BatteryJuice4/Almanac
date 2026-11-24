#include "ui/kbd.h"

#include <stddef.h>

#include "ui/draw.h"
#include "ui/silk.h"

/* Special keys (not characters). */
enum { K_SHIFT = 0x100, K_ALPHA, K_NUM, K_HIDE };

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
    {{"123", K_NUM, 3}, K(",", ','), {"", ' ', 7}, K(".", '.'), {"", '\n', 3},
     {"Hide", K_HIDE, 3}},
};

static const kbd_key_t s_num[ROWS][12] = {
    {K("1", '1'), K("2", '2'), K("3", '3'), K("4", '4'), K("5", '5'), K("6", '6'), K("7", '7'),
     K("8", '8'), K("9", '9'), K("0", '0')},
    {K("-", '-'), K("/", '/'), K(":", ':'), K(";", ';'), K("(", '('), K(")", ')'), K("$", '$'),
     K("&", '&'), K("@", '@'), K("\"", '"')},
    {{"abc", K_ALPHA, 3}, K("+", '+'), K("=", '='), K("*", '*'), K("%", '%'), K("?", '?'),
     K("!", '!'), K("#", '#'), {"Back", '\b', 3}},
    {{"_", '_', 3}, K(",", ','), {"", ' ', 7}, K(".", '.'), {"", '\n', 3},
     {"Hide", K_HIDE, 3}},
};

static ui_kbd_mode_t s_mode = UI_KBD_OFF;
static bool s_shift;
static int s_down_row = -1, s_down_col = -1; /* key the pen went down on */
static bool s_pressed;                      /* pen still on that key */

static const kbd_key_t (*layout(void))[12]
{
    return s_mode == UI_KBD_NUM ? s_num : s_alpha;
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
    char up[2];
    if (s_shift && k->code >= 'a' && k->code <= 'z') {
        up[0] = (char)(k->code - 'a' + 'A');
        up[1] = '\0';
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
    const ui_font_t *f = (k->code < 0x80 && label[0] && !label[1]) ? &ui_font_std : &ui_font_small;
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
    case K_HIDE:
        ui_kbd_set_mode(UI_KBD_OFF);
        return;
    default:
        break;
    }
    unsigned ch = k->code;
    if (s_shift && ch >= 'a' && ch <= 'z') {
        ch = ch - 'a' + 'A';
    }
    evt_post_char(ch);
    if (s_shift) {
        s_shift = false; /* one letter only */
        ui_kbd_draw();
    }
}

void ui_kbd_pen(const evt_t *e)
{
    int row, col;
    bool hit = key_at(e->pen.x, e->pen.y, &row, &col);
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_down_row = hit ? row : -1;
        s_down_col = hit ? col : -1;
        s_pressed = hit;
        if (hit) {
            redraw_key(row, col, true);
        }
        break;
    case EVT_PEN_MOVE:
        if (s_down_row >= 0) {
            bool on = hit && row == s_down_row && col == s_down_col;
            if (on != s_pressed) {
                s_pressed = on;
                redraw_key(s_down_row, s_down_col, on);
            }
        }
        break;
    case EVT_PEN_UP:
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
