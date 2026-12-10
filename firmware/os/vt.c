/*
 * vt.c — the terminal emulator (vt.h, docs/terminal.md).
 *
 * Follows xterm's behaviour for what it implements (the "pending wrap" at the last column,
 * the scroll region, origin mode, the alternate screen). Unknown sequences are parsed to
 * their end and ignored.
 */
#include "os/vt.h"

#include <stdio.h>
#include <string.h>

enum { S_GROUND, S_ESC, S_ESC_INTER, S_CSI, S_OSC, S_OSC_ESC, S_STRING, S_STRING_ESC };

#define ROW(vt, g, y) ((g) + (size_t)(y) * (size_t)(vt)->max_cols)

static vt_cell_t blank(const vt_t *vt)
{
    /* erased cells take the current background colour, as on xterm */
    return (vt_cell_t){' ', 0, VT_COLOR(VT_C_DEFAULT, VT_BG(vt->color))};
}

static void dirty_row(vt_t *vt, int y)
{
    if (y >= 0 && y < vt->rows)
        vt->dirty[y] = 1;
}

static void dirty_range(vt_t *vt, int a, int b)
{
    for (int y = a; y <= b; y++)
        dirty_row(vt, y);
}

static void fill(vt_t *vt, int y, int x0, int x1) /* clears [x0, x1) of row y */
{
    vt_cell_t b = blank(vt), *r = ROW(vt, vt->scr, y);
    for (int x = x0; x < x1; x++)
        r[x] = b;
    dirty_row(vt, y);
}

size_t vt_mem_size(int max_cols, int max_rows, int sb_lines)
{
    size_t grid = (size_t)max_cols * (size_t)max_rows * sizeof(vt_cell_t);
    return 2 * grid + (size_t)sb_lines * (size_t)max_cols * sizeof(vt_cell_t) + (size_t)max_cols +
           (size_t)max_rows;
}

static void reset_state(vt_t *vt)
{
    vt->x = vt->y = 0;
    vt->wrap_next = false;
    vt->attr = 0;
    vt->color = VT_COLOR(VT_C_DEFAULT, VT_C_DEFAULT);
    vt->top = 0;
    vt->bot = vt->rows - 1;
    vt->origin = vt->insert = vt->app_keys = vt->g0_lines = false;
    vt->autowrap = vt->cursor_on = true;
    vt->state = S_GROUND;
    vt->utf_left = 0;
    for (int x = 0; x < vt->max_cols; x++)
        vt->tabs[x] = x > 0 && x % 8 == 0;
    memset(&vt->saved, 0, sizeof(vt->saved));
    vt->saved.color = vt->color;
    vt->saved_alt = vt->saved;
}

void vt_reset(vt_t *vt)
{
    vt->scr = vt->main;
    vt->on_alt = false;
    reset_state(vt);
    for (int y = 0; y < vt->max_rows; y++) {
        for (int x = 0; x < vt->max_cols; x++)
            ROW(vt, vt->main, y)[x] = ROW(vt, vt->alt, y)[x] = blank(vt);
    }
    vt->all_dirty = true;
}

void vt_init(vt_t *vt, void *mem, int max_cols, int max_rows, int sb_lines, int cols, int rows)
{
    memset(vt, 0, sizeof(*vt));
    uint8_t *p = mem;
    size_t grid = (size_t)max_cols * (size_t)max_rows;
    vt->max_cols = max_cols;
    vt->max_rows = max_rows;
    vt->main = (vt_cell_t *)p;
    vt->alt = vt->main + grid;
    vt->sb = vt->alt + grid;
    vt->sb_cap = sb_lines;
    p = (uint8_t *)(vt->sb + (size_t)sb_lines * (size_t)max_cols);
    vt->tabs = p;
    vt->dirty = p + max_cols;
    vt->cols = cols < 1 ? 1 : cols > max_cols ? max_cols : cols;
    vt->rows = rows < 1 ? 1 : rows > max_rows ? max_rows : rows;
    vt_reset(vt);
}

void vt_clear_scrollback(vt_t *vt)
{
    vt->sb_count = vt->sb_head = 0;
    vt->all_dirty = true;
}

/* ---- Scrolling ------------------------------------------------------------------------- */

static void push_scrollback(vt_t *vt, const vt_cell_t *line)
{
    if (!vt->sb_cap)
        return;
    vt_cell_t *d = vt->sb + (size_t)vt->sb_head * (size_t)vt->max_cols;
    memcpy(d, line, (size_t)vt->cols * sizeof(vt_cell_t));
    for (int x = vt->cols; x < vt->max_cols; x++)
        d[x] = (vt_cell_t){' ', 0, VT_COLOR(VT_C_DEFAULT, VT_C_DEFAULT)};
    vt->sb_head = (vt->sb_head + 1) % vt->sb_cap;
    vt->sb_total++;
    if (vt->sb_count < vt->sb_cap)
        vt->sb_count++;
}

/* Scrolls rows top..bot up by n (new blank rows at the bottom). */
static void scroll_up(vt_t *vt, int top, int bot, int n)
{
    if (n <= 0)
        return;
    if (n > bot - top + 1)
        n = bot - top + 1;
    /* lines leaving the top of the whole main screen go to the scrollback */
    if (top == 0 && !vt->on_alt) {
        for (int i = 0; i < n; i++)
            push_scrollback(vt, ROW(vt, vt->scr, i));
    }
    memmove(ROW(vt, vt->scr, top), ROW(vt, vt->scr, top + n),
            (size_t)(bot - top + 1 - n) * (size_t)vt->max_cols * sizeof(vt_cell_t));
    for (int y = bot - n + 1; y <= bot; y++)
        fill(vt, y, 0, vt->max_cols);
    dirty_range(vt, top, bot);
}

static void scroll_down(vt_t *vt, int top, int bot, int n)
{
    if (n <= 0)
        return;
    if (n > bot - top + 1)
        n = bot - top + 1;
    memmove(ROW(vt, vt->scr, top + n), ROW(vt, vt->scr, top),
            (size_t)(bot - top + 1 - n) * (size_t)vt->max_cols * sizeof(vt_cell_t));
    for (int y = top; y < top + n; y++)
        fill(vt, y, 0, vt->max_cols);
    dirty_range(vt, top, bot);
}

static void move_to(vt_t *vt, int x, int y)
{
    dirty_row(vt, vt->y);
    int lo = vt->origin ? vt->top : 0, hi = vt->origin ? vt->bot : vt->rows - 1;
    vt->x = x < 0 ? 0 : x >= vt->cols ? vt->cols - 1 : x;
    vt->y = y < lo ? lo : y > hi ? hi : y;
    vt->wrap_next = false;
    dirty_row(vt, vt->y);
}

static void line_feed(vt_t *vt)
{
    dirty_row(vt, vt->y);
    if (vt->y == vt->bot)
        scroll_up(vt, vt->top, vt->bot, 1);
    else if (vt->y < vt->rows - 1)
        vt->y++;
    vt->wrap_next = false;
    dirty_row(vt, vt->y);
}

static void reverse_index(vt_t *vt)
{
    dirty_row(vt, vt->y);
    if (vt->y == vt->top)
        scroll_down(vt, vt->top, vt->bot, 1);
    else if (vt->y > 0)
        vt->y--;
    vt->wrap_next = false;
    dirty_row(vt, vt->y);
}

/* ---- Printing -------------------------------------------------------------------------- */

static void put_cell(vt_t *vt, uint16_t ch)
{
    if (vt->wrap_next) {
        if (vt->autowrap) {
            vt->x = 0;
            line_feed(vt);
        }
        vt->wrap_next = false;
    }
    vt_cell_t *r = ROW(vt, vt->scr, vt->y);
    if (vt->insert && vt->x < vt->cols - 1)
        memmove(r + vt->x + 1, r + vt->x, (size_t)(vt->cols - vt->x - 1) * sizeof(vt_cell_t));
    r[vt->x] = (vt_cell_t){ch, vt->attr, vt->color};
    dirty_row(vt, vt->y);
    if (vt->x == vt->cols - 1)
        vt->wrap_next = true;
    else
        vt->x++;
}

/* DEC special graphics (ESC ( 0) for 0x5F-0x7E */
static uint8_t dec_graphic(uint8_t c)
{
    switch (c) {
    case 'j':
        return VT_CH_LINE | VT_LINE_U | VT_LINE_L;
    case 'k':
        return VT_CH_LINE | VT_LINE_D | VT_LINE_L;
    case 'l':
        return VT_CH_LINE | VT_LINE_D | VT_LINE_R;
    case 'm':
        return VT_CH_LINE | VT_LINE_U | VT_LINE_R;
    case 'n':
        return VT_CH_LINE | 0x0F;
    case 'q':
        return VT_CH_LINE | VT_LINE_L | VT_LINE_R;
    case 't':
        return VT_CH_LINE | VT_LINE_U | VT_LINE_D | VT_LINE_R;
    case 'u':
        return VT_CH_LINE | VT_LINE_U | VT_LINE_D | VT_LINE_L;
    case 'v':
        return VT_CH_LINE | VT_LINE_U | VT_LINE_L | VT_LINE_R;
    case 'w':
        return VT_CH_LINE | VT_LINE_D | VT_LINE_L | VT_LINE_R;
    case 'x':
        return VT_CH_LINE | VT_LINE_U | VT_LINE_D;
    case 'a':
        return VT_CH_SHADE;
    case '`':
        return '+';
    case '~':
        return '.';
    case 'f':
        return '\'';
    case 'g':
        return '#';
    case 'y':
        return '<';
    case 'z':
        return '>';
    case '{':
        return 'p';
    case '|':
        return '!';
    case '}':
        return 'L';
    default:
        return c;
    }
}

/* Box drawing U+2500-U+257F: the arms of the common ones (light, heavy, double, rounded
 * all drawn the same). */
static const struct {
    uint16_t cp;
    uint8_t arms;
} k_box[] = {
    {0x2500, 0xC}, {0x2501, 0xC}, {0x2502, 0x3}, {0x2503, 0x3}, {0x250C, 0xA}, {0x250F, 0xA},
    {0x2510, 0x6}, {0x2513, 0x6}, {0x2514, 0x9}, {0x2517, 0x9}, {0x2518, 0x5}, {0x251B, 0x5},
    {0x251C, 0xB}, {0x2523, 0xB}, {0x2524, 0x7}, {0x252B, 0x7}, {0x252C, 0xE}, {0x2533, 0xE},
    {0x2534, 0xD}, {0x253B, 0xD}, {0x253C, 0xF}, {0x254B, 0xF}, {0x2550, 0xC}, {0x2551, 0x3},
    {0x2552, 0xA}, {0x2553, 0xA}, {0x2554, 0xA}, {0x2555, 0x6}, {0x2556, 0x6}, {0x2557, 0x6},
    {0x2558, 0x9}, {0x2559, 0x9}, {0x255A, 0x9}, {0x255B, 0x5}, {0x255C, 0x5}, {0x255D, 0x5},
    {0x255E, 0xB}, {0x255F, 0xB}, {0x2560, 0xB}, {0x2561, 0x7}, {0x2562, 0x7}, {0x2563, 0x7},
    {0x2564, 0xE}, {0x2565, 0xE}, {0x2566, 0xE}, {0x2567, 0xD}, {0x2568, 0xD}, {0x2569, 0xD},
    {0x256A, 0xF}, {0x256B, 0xF}, {0x256C, 0xF}, {0x256D, 0xA}, {0x256E, 0x6}, {0x256F, 0x5},
    {0x2570, 0x9}, {0x2574, 0x4}, {0x2575, 0x1}, {0x2576, 0x8}, {0x2577, 0x2},
};

static bool is_wide(uint32_t c)
{
    return (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF && c != 0x303F) ||
           (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFF60) ||
           (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x1F300 && c <= 0x1F64F) ||
           (c >= 0x1F900 && c <= 0x1F9FF) || (c >= 0x20000 && c <= 0x3FFFD);
}

static bool is_zero_width(uint32_t c)
{
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x200B && c <= 0x200F) ||
           (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF;
}

/* A character beyond ASCII: its code point (the Terminal draws it, or its letter without
 * accents if the font lacks it); box drawing and blocks become the cell's own lines. */
static void put_unicode(vt_t *vt, uint32_t c)
{
    if (is_zero_width(c))
        return;
    uint16_t ch = '?'; /* beyond the BMP, or a wide character: no font for them yet */
    if (c == 0xA0)
        ch = ' ';
    else if (c >= 0x2500 && c <= 0x257F) {
        ch = '+';
        for (size_t i = 0; i < sizeof(k_box) / sizeof(k_box[0]); i++) {
            if (k_box[i].cp == c) {
                ch = (uint16_t)(VT_CH_LINE | k_box[i].arms);
                break;
            }
        }
    } else if (c == 0x2588)
        ch = VT_CH_FULL;
    else if (c == 0x2580)
        ch = VT_CH_UPPER;
    else if (c == 0x2584)
        ch = VT_CH_LOWER;
    else if (c >= 0x2591 && c <= 0x2593)
        ch = VT_CH_SHADE;
    else if (c >= 0xA0 && c < 0x10000 && !is_wide(c) && !(c >= 0xD800 && c <= 0xDFFF))
        ch = (uint16_t)c;
    put_cell(vt, ch);
    if (is_wide(c))
        put_cell(vt, ' ');
}

/* ---- Control sequences ----------------------------------------------------------------- */

static int param(const vt_t *vt, int i, int def)
{
    return i < vt->nparams && vt->params[i] > 0 ? vt->params[i] : def;
}

static void reply(vt_t *vt, const char *s)
{
    if (vt->reply)
        vt->reply(vt->reply_ctx, s, (int)strlen(s));
}

static void save_cursor(vt_t *vt)
{
    vt_saved_t *s = vt->on_alt ? &vt->saved_alt : &vt->saved;
    *s = (vt_saved_t){vt->x, vt->y, vt->attr, vt->color, vt->g0_lines, vt->origin, vt->wrap_next};
}

static void restore_cursor(vt_t *vt)
{
    const vt_saved_t *s = vt->on_alt ? &vt->saved_alt : &vt->saved;
    vt->attr = s->attr;
    vt->color = s->color;
    vt->g0_lines = s->g0_lines;
    vt->origin = s->origin;
    dirty_row(vt, vt->y);
    vt->x = s->x < vt->cols ? s->x : vt->cols - 1;
    vt->y = s->y < vt->rows ? s->y : vt->rows - 1;
    vt->wrap_next = s->wrap_next;
    dirty_row(vt, vt->y);
}

static void erase_display(vt_t *vt, int how)
{
    if (how == 0) {
        fill(vt, vt->y, vt->x, vt->max_cols);
        for (int y = vt->y + 1; y < vt->rows; y++)
            fill(vt, y, 0, vt->max_cols);
    } else if (how == 1) {
        for (int y = 0; y < vt->y; y++)
            fill(vt, y, 0, vt->max_cols);
        fill(vt, vt->y, 0, vt->x + 1);
    } else if (how == 2) {
        for (int y = 0; y < vt->rows; y++)
            fill(vt, y, 0, vt->max_cols);
    } else if (how == 3) {
        vt_clear_scrollback(vt);
    }
    vt->wrap_next = false;
}

static void use_alt(vt_t *vt, bool on, bool clear)
{
    if (on == vt->on_alt)
        return;
    vt->on_alt = on;
    vt->scr = on ? vt->alt : vt->main;
    if (on && clear) {
        for (int y = 0; y < vt->max_rows; y++)
            fill(vt, y, 0, vt->max_cols);
    }
    vt->all_dirty = true;
}

static void set_mode(vt_t *vt, bool on)
{
    for (int i = 0; i < (vt->nparams ? vt->nparams : 1); i++) {
        int p = vt->params[i];
        if (vt->priv == '?') {
            switch (p) {
            case 1:
                vt->app_keys = on;
                break;
            case 6:
                vt->origin = on;
                move_to(vt, 0, on ? vt->top : 0);
                break;
            case 7:
                vt->autowrap = on;
                break;
            case 25:
                vt->cursor_on = on;
                dirty_row(vt, vt->y);
                break;
            case 47:
            case 1047:
                use_alt(vt, on, on && p == 1047);
                break;
            case 1048:
                if (on)
                    save_cursor(vt);
                else
                    restore_cursor(vt);
                break;
            case 1049:
                if (on) {
                    save_cursor(vt);
                    use_alt(vt, true, true);
                } else {
                    use_alt(vt, false, false);
                    restore_cursor(vt);
                }
                break;
            default:
                break;
            }
        } else if (!vt->priv && p == 4) {
            vt->insert = on;
        }
    }
}

static void sgr(vt_t *vt)
{
    if (!vt->nparams) {
        vt->params[0] = 0;
        vt->nparams = 1;
    }
    for (int i = 0; i < vt->nparams; i++) {
        int p = vt->params[i];
        int fg = VT_FG(vt->color), bg = VT_BG(vt->color);
        if (p == 0) {
            vt->attr = 0;
            fg = bg = VT_C_DEFAULT;
        } else if (p == 1) {
            vt->attr |= VT_A_BOLD;
        } else if (p == 2) {
            vt->attr |= VT_A_DIM;
        } else if (p == 4) {
            vt->attr |= VT_A_UNDER;
        } else if (p == 7) {
            vt->attr |= VT_A_REVERSE;
        } else if (p == 22) { /* neither bold nor faint */
            vt->attr &= (uint8_t)~(VT_A_BOLD | VT_A_DIM);
        } else if (p == 24) {
            vt->attr &= (uint8_t)~VT_A_UNDER;
        } else if (p == 27) {
            vt->attr &= (uint8_t)~VT_A_REVERSE;
        } else if (p >= 30 && p <= 37) {
            fg = p - 30;
        } else if (p == 39) {
            fg = VT_C_DEFAULT;
        } else if (p >= 40 && p <= 47) {
            bg = p - 40;
        } else if (p == 49) {
            bg = VT_C_DEFAULT;
        } else if (p >= 90 && p <= 97) { /* bright: bold in our 8 colours */
            fg = p - 90;
            vt->attr |= VT_A_BOLD;
        } else if (p >= 100 && p <= 107) {
            bg = p - 100;
        } else if ((p == 38 || p == 48) && i + 1 < vt->nparams) {
            /* 256-colour and true colour: the nearest of the 8 */
            int c = -1;
            if (vt->params[i + 1] == 5 && i + 2 < vt->nparams) {
                int n = vt->params[i + 2];
                c = n < 8 ? n : n < 16 ? n - 8 : -1;
                if (n >= 16 && n < 232) {
                    n -= 16;
                    c = (n / 36 >= 3 ? 1 : 0) | ((n / 6 % 6) >= 3 ? 2 : 0) | (n % 6 >= 3 ? 4 : 0);
                } else if (n >= 232) {
                    c = n >= 244 ? 7 : 0;
                }
                i += 2;
            } else if (vt->params[i + 1] == 2 && i + 4 < vt->nparams) {
                c = (vt->params[i + 2] >= 128 ? 1 : 0) | (vt->params[i + 3] >= 128 ? 2 : 0) |
                    (vt->params[i + 4] >= 128 ? 4 : 0);
                i += 4;
            }
            if (c >= 0) {
                if (p == 38)
                    fg = c;
                else
                    bg = c;
            }
        }
        vt->color = VT_COLOR(fg, bg);
    }
}

static void csi(vt_t *vt, uint8_t f)
{
    int n = param(vt, 0, 1);
    vt_cell_t *r = ROW(vt, vt->scr, vt->y);
    if (vt->priv == '>' || vt->priv == '=') { /* secondary DA etc. */
        if (f == 'c' && vt->priv == '>')
            reply(vt, "\033[>0;10;0c");
        return;
    }
    switch (f) {
    case 'A':
        move_to(vt, vt->x, vt->y - n < vt->top && vt->y >= vt->top ? vt->top : vt->y - n);
        break;
    case 'B':
    case 'e':
        move_to(vt, vt->x, vt->y + n > vt->bot && vt->y <= vt->bot ? vt->bot : vt->y + n);
        break;
    case 'C':
    case 'a':
        move_to(vt, vt->x + n, vt->y);
        break;
    case 'D':
        move_to(vt, vt->x - n, vt->y);
        break;
    case 'E':
        move_to(vt, 0, vt->y + n);
        break;
    case 'F':
        move_to(vt, 0, vt->y - n);
        break;
    case 'G':
    case '`':
        move_to(vt, n - 1, vt->y);
        break;
    case 'd':
        move_to(vt, vt->x, (vt->origin ? vt->top : 0) + n - 1);
        break;
    case 'H':
    case 'f':
        move_to(vt, param(vt, 1, 1) - 1, (vt->origin ? vt->top : 0) + n - 1);
        break;
    case 'J':
        erase_display(vt, param(vt, 0, 0));
        break;
    case 'K': {
        int how = param(vt, 0, 0);
        fill(vt, vt->y, how == 0 ? vt->x : 0, how == 1 ? vt->x + 1 : vt->max_cols);
        vt->wrap_next = false;
        break;
    }
    case 'X':
        fill(vt, vt->y, vt->x, vt->x + n < vt->cols ? vt->x + n : vt->cols);
        break;
    case '@':
        if (n > vt->cols - vt->x)
            n = vt->cols - vt->x;
        memmove(r + vt->x + n, r + vt->x, (size_t)(vt->cols - vt->x - n) * sizeof(vt_cell_t));
        fill(vt, vt->y, vt->x, vt->x + n);
        break;
    case 'P':
        if (n > vt->cols - vt->x)
            n = vt->cols - vt->x;
        memmove(r + vt->x, r + vt->x + n, (size_t)(vt->cols - vt->x - n) * sizeof(vt_cell_t));
        fill(vt, vt->y, vt->cols - n, vt->cols);
        break;
    case 'L':
        if (vt->y >= vt->top && vt->y <= vt->bot)
            scroll_down(vt, vt->y, vt->bot, n);
        vt->x = 0;
        vt->wrap_next = false;
        break;
    case 'M':
        if (vt->y >= vt->top && vt->y <= vt->bot) {
            /* not into the scrollback: only whole-screen scrolls go there */
            bool alt = vt->on_alt;
            vt->on_alt = true;
            scroll_up(vt, vt->y, vt->bot, n);
            vt->on_alt = alt;
        }
        vt->x = 0;
        vt->wrap_next = false;
        break;
    case 'S':
        scroll_up(vt, vt->top, vt->bot, n);
        break;
    case 'T':
        scroll_down(vt, vt->top, vt->bot, n);
        break;
    case 'r': {
        int t = param(vt, 0, 1) - 1, b = param(vt, 1, vt->rows) - 1;
        if (b >= vt->rows)
            b = vt->rows - 1;
        if (t < b) {
            vt->top = t;
            vt->bot = b;
            move_to(vt, 0, vt->origin ? t : 0);
        }
        break;
    }
    case 'm':
        sgr(vt);
        break;
    case 'h':
        set_mode(vt, true);
        break;
    case 'l':
        set_mode(vt, false);
        break;
    case 'g':
        if (param(vt, 0, 0) == 3)
            memset(vt->tabs, 0, (size_t)vt->max_cols);
        else if (param(vt, 0, 0) == 0)
            vt->tabs[vt->x] = 0;
        break;
    case 'n':
        if (vt->priv)
            break;
        if (param(vt, 0, 0) == 5) {
            reply(vt, "\033[0n");
        } else if (param(vt, 0, 0) == 6) {
            char s[32];
            snprintf(s, sizeof(s), "\033[%d;%dR", vt->y - (vt->origin ? vt->top : 0) + 1,
                     vt->x + 1);
            reply(vt, s);
        }
        break;
    case 'c':
        if (!vt->priv && param(vt, 0, 0) == 0)
            reply(vt, "\033[?1;2c"); /* VT100 with advanced video */
        break;
    case 's':
        if (!vt->priv)
            save_cursor(vt);
        break;
    case 'u':
        if (!vt->priv)
            restore_cursor(vt);
        break;
    default:
        break;
    }
}

static void esc(vt_t *vt, uint8_t c)
{
    switch (c) {
    case '7':
        save_cursor(vt);
        break;
    case '8':
        restore_cursor(vt);
        break;
    case 'D':
        line_feed(vt);
        break;
    case 'E':
        vt->x = 0;
        line_feed(vt);
        break;
    case 'M':
        reverse_index(vt);
        break;
    case 'H':
        vt->tabs[vt->x] = 1;
        break;
    case 'c':
        vt->scr = vt->main;
        vt->on_alt = false;
        reset_state(vt);
        erase_display(vt, 2);
        vt->all_dirty = true;
        break;
    default:
        break; /* =, >, keypad modes, etc. */
    }
}

static void osc_done(vt_t *vt)
{
    vt->osc[vt->osc_n] = 0;
    if ((vt->osc[0] == '0' || vt->osc[0] == '2') && vt->osc[1] == ';') {
        snprintf(vt->title, sizeof(vt->title), "%s", vt->osc + 2);
        vt->title_changed = true;
    }
}

static void control(vt_t *vt, uint8_t c)
{
    switch (c) {
    case 7:
        vt->bells++;
        break;
    case 8:
        if (vt->x > 0)
            move_to(vt, vt->wrap_next ? vt->x : vt->x - 1, vt->y);
        else
            vt->wrap_next = false;
        break;
    case 9: {
        int x = vt->x + 1;
        while (x < vt->cols - 1 && !vt->tabs[x])
            x++;
        bool w = vt->wrap_next;
        move_to(vt, x, vt->y);
        vt->wrap_next = w && x == vt->cols - 1;
        break;
    }
    case 10:
    case 11:
    case 12:
        line_feed(vt);
        break;
    case 13:
        vt->x = 0;
        vt->wrap_next = false;
        dirty_row(vt, vt->y);
        break;
    case 14:
        break; /* SO/SI: G1 not supported */
    case 15:
        break;
    default:
        break;
    }
}

static void byte(vt_t *vt, uint8_t c)
{
    /* CAN and SUB end any sequence; ESC starts a new one (except inside strings) */
    if (c == 0x18 || c == 0x1A) {
        vt->state = S_GROUND;
        return;
    }
    switch (vt->state) {
    case S_GROUND:
        if (vt->utf_left) {
            if ((c & 0xC0) == 0x80) {
                vt->utf = (vt->utf << 6) | (c & 0x3Fu);
                if (--vt->utf_left == 0)
                    put_unicode(vt, vt->utf);
                return;
            }
            vt->utf_left = 0;
            put_cell(vt, '?');
        }
        if (c == 0x1B) {
            vt->state = S_ESC;
        } else if (c < 0x20) {
            control(vt, c);
        } else if (c < 0x7F) {
            put_cell(vt, vt->g0_lines && c >= 0x5F ? dec_graphic(c) : c);
        } else if (c >= 0xC2 && c <= 0xF4) {
            vt->utf = c & (c >= 0xF0 ? 0x07u : c >= 0xE0 ? 0x0Fu : 0x1Fu);
            vt->utf_left = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        } else if (c != 0x7F) {
            put_cell(vt, '?');
        }
        break;
    case S_ESC:
        vt->inter = 0;
        if (c == '[') {
            vt->state = S_CSI;
            vt->priv = 0;
            vt->nparams = 0;
            memset(vt->params, 0, sizeof(vt->params));
        } else if (c == ']') {
            vt->state = S_OSC;
            vt->osc_n = 0;
        } else if (c == 'P' || c == 'X' || c == '^' || c == '_') {
            vt->state = S_STRING; /* DCS, SOS, PM, APC: skipped */
        } else if (c >= 0x20 && c <= 0x2F) {
            vt->inter = c;
            vt->state = S_ESC_INTER;
        } else if (c < 0x20) {
            control(vt, c);
        } else {
            vt->state = S_GROUND;
            esc(vt, c);
        }
        break;
    case S_ESC_INTER:
        if (c >= 0x20 && c <= 0x2F)
            break;
        if (vt->inter == '(')
            vt->g0_lines = c == '0';
        else if (vt->inter == '#' && c == '8') { /* DECALN: fill with E */
            for (int y = 0; y < vt->rows; y++) {
                for (int x = 0; x < vt->cols; x++)
                    ROW(vt, vt->scr, y)[x] = (vt_cell_t){'E', 0, VT_COLOR(8, 8)};
                dirty_row(vt, y);
            }
        }
        vt->state = S_GROUND;
        break;
    case S_CSI:
        if (c >= '0' && c <= '9') {
            if (!vt->nparams)
                vt->nparams = 1;
            int *p = &vt->params[vt->nparams - 1];
            if (*p < 10000)
                *p = *p * 10 + (c - '0');
        } else if (c == ';' || c == ':') {
            if (!vt->nparams)
                vt->nparams = 1;
            if (vt->nparams < 16)
                vt->params[vt->nparams++] = 0;
        } else if (c >= '<' && c <= '?') {
            vt->priv = c;
        } else if (c >= 0x20 && c <= 0x2F) {
            vt->inter = c;
        } else if (c >= 0x40 && c <= 0x7E) {
            vt->state = S_GROUND;
            if (!vt->inter)
                csi(vt, c);
        } else if (c == 0x1B) {
            vt->state = S_ESC;
        } else if (c < 0x20) {
            control(vt, c);
        }
        break;
    case S_OSC:
        if (c == 7) {
            osc_done(vt);
            vt->state = S_GROUND;
        } else if (c == 0x1B) {
            vt->state = S_OSC_ESC;
        } else if (vt->osc_n < (int)sizeof(vt->osc) - 1) {
            vt->osc[vt->osc_n++] = (char)c;
        }
        break;
    case S_OSC_ESC:
        osc_done(vt);
        vt->state = S_GROUND;
        if (c != '\\')
            byte(vt, c);
        break;
    case S_STRING:
        if (c == 0x1B)
            vt->state = S_STRING_ESC;
        else if (c == 7)
            vt->state = S_GROUND;
        break;
    case S_STRING_ESC:
        vt->state = c == '\\' ? S_GROUND : S_STRING;
        break;
    default:
        vt->state = S_GROUND;
        break;
    }
}

void vt_write(vt_t *vt, const void *data, int n)
{
    const uint8_t *p = data;
    for (int i = 0; i < n; i++)
        byte(vt, p[i]);
}

/* ---- Resizing -------------------------------------------------------------------------- */

void vt_resize(vt_t *vt, int cols, int rows)
{
    cols = cols < 1 ? 1 : cols > vt->max_cols ? vt->max_cols : cols;
    rows = rows < 1 ? 1 : rows > vt->max_rows ? vt->max_rows : rows;
    if (cols == vt->cols && rows == vt->rows)
        return;
    /* clear what the new width uncovers */
    for (int y = 0; y < vt->max_rows; y++) {
        for (int x = vt->cols; x < vt->max_cols; x++)
            ROW(vt, vt->main, y)
            [x] = ROW(vt, vt->alt, y)[x] =
                (vt_cell_t){' ', 0, VT_COLOR(VT_C_DEFAULT, VT_C_DEFAULT)};
    }
    /* shorter: drop rows from the top (into the scrollback) so the cursor stays */
    if (rows < vt->rows && vt->y >= rows) {
        int n = vt->y - rows + 1;
        int keep_cols = vt->cols;
        vt->cols = cols < keep_cols ? cols : keep_cols;
        bool alt = vt->on_alt;
        vt_cell_t *scr = vt->scr;
        int top = vt->top, bot = vt->bot;
        vt->scr = vt->main;
        vt->on_alt = false;
        scroll_up(vt, 0, vt->rows - 1, n);
        vt->scr = vt->alt;
        vt->on_alt = true;
        scroll_up(vt, 0, vt->rows - 1, n);
        vt->scr = scr;
        vt->on_alt = alt;
        vt->top = top;
        vt->bot = bot;
        vt->y -= n;
    }
    for (int y = vt->rows; y < rows; y++) { /* taller: blank rows below */
        for (int x = 0; x < vt->max_cols; x++)
            ROW(vt, vt->main, y)
            [x] = ROW(vt, vt->alt, y)[x] =
                (vt_cell_t){' ', 0, VT_COLOR(VT_C_DEFAULT, VT_C_DEFAULT)};
    }
    vt->cols = cols;
    vt->rows = rows;
    vt->top = 0;
    vt->bot = rows - 1;
    if (vt->x >= cols)
        vt->x = cols - 1;
    if (vt->y >= rows)
        vt->y = rows - 1;
    vt->wrap_next = false;
    vt->all_dirty = true;
}

/* ---- For the app ----------------------------------------------------------------------- */

const vt_cell_t *vt_line(const vt_t *vt, int row, int back)
{
    if (back > vt->sb_count)
        back = vt->sb_count;
    int i = row - back; /* < 0: in the scrollback */
    if (i >= 0)
        return ROW(vt, vt->scr, i);
    int k = (vt->sb_head + vt->sb_cap + i) % vt->sb_cap;
    return vt->sb + (size_t)k * (size_t)vt->max_cols;
}

int vt_key(const vt_t *vt, int key, char out[8])
{
    const char *s = NULL;
    char ss3 = vt->app_keys ? 'O' : '[';
    switch (key) {
    case VT_KEY_UP:
    case VT_KEY_DOWN:
    case VT_KEY_RIGHT:
    case VT_KEY_LEFT:
        out[0] = 0x1B;
        out[1] = ss3;
        out[2] = (char)("ABCD"[key - VT_KEY_UP]);
        return 3;
    case VT_KEY_HOME:
        s = "\033[1~";
        break;
    case VT_KEY_END:
        s = "\033[4~";
        break;
    case VT_KEY_PGUP:
        s = "\033[5~";
        break;
    case VT_KEY_PGDN:
        s = "\033[6~";
        break;
    case VT_KEY_INSERT:
        s = "\033[2~";
        break;
    case VT_KEY_DELETE:
        s = "\033[3~";
        break;
    case '\n':
    case '\r':
        s = "\r";
        break;
    case '\b':
        s = "\177";
        break;
    default:
        if (key >= 0 && key < 0x80) {
            out[0] = (char)key;
            return 1;
        }
        if (key >= 0x80 && key < 0x800) { /* UTF-8 */
            out[0] = (char)(0xC0 | (key >> 6));
            out[1] = (char)(0x80 | (key & 0x3F));
            return 2;
        }
        if (key >= 0x800 && key < 0x10000 && !(key >= 0xD800 && key <= 0xDFFF)) {
            out[0] = (char)(0xE0 | (key >> 12));
            out[1] = (char)(0x80 | ((key >> 6) & 0x3F));
            out[2] = (char)(0x80 | (key & 0x3F));
            return 3;
        }
        return 0;
    }
    int n = (int)strlen(s);
    memcpy(out, s, (size_t)n);
    return n;
}

void vt_row_text(const vt_t *vt, int row, char *out, int cap)
{
    const vt_cell_t *r = vt_line(vt, row, 0);
    int n = 0, last = 0;
    for (int x = 0; x < vt->cols; x++) {
        uint16_t c = r[x].ch;
        if (c >= VT_CH_LINE && c < VT_CH_FULL) {
            int a = c & 0x0F;
            c = a == (VT_LINE_L | VT_LINE_R) ? '-' : a == (VT_LINE_U | VT_LINE_D) ? '|' : '+';
        } else if (c >= VT_CH_FULL && c < 0xA0) {
            c = '#';
        }
        char u[4];
        int k = 1;
        if (c < 0x80)
            u[0] = (char)c;
        else if (c < 0x800) {
            u[0] = (char)(0xC0 | (c >> 6));
            u[1] = (char)(0x80 | (c & 0x3F));
            k = 2;
        } else {
            u[0] = (char)(0xE0 | (c >> 12));
            u[1] = (char)(0x80 | ((c >> 6) & 0x3F));
            u[2] = (char)(0x80 | (c & 0x3F));
            k = 3;
        }
        if (n + k > cap - 1)
            break;
        memcpy(out + n, u, (size_t)k);
        n += k;
        if (c != ' ')
            last = n;
    }
    out[last] = 0;
}
