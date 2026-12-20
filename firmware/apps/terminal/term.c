/*
 * term.c — Terminal: a VT100-style screen (os/vt.h) on a connection (docs/terminal.md).
 * Connections now: Local (the command line, term_shell.c) and Serial (the Maker module's
 * UART on the expansion connector). Telnet and SSH come next.
 *
 * The screen: the terminal fills the app area under the title; a key row at the bottom
 * gives Ctrl (for the next key), Esc, Tab, the arrows, and the on-screen keyboard. Typing
 * comes as EVT_CHAR (writing area, keyboard, Bluetooth keyboard); the hardware arrows send
 * arrow keys. Dragging the stylus on the terminal looks back through the scrollback.
 *
 * Settings: "term.view" (0 large / 40 columns, 1 medium / 60, 2 small / 80),
 * "term.conn" (0 local, 1 serial), "term.baud", "term.eol" (0 CR, 1 LF, 2 CR LF),
 * "term.echo", "term.fg" / "term.bg" (text and background: panel colours; a mono screen
 * shows the light ones white and the rest black).
 */
#include "apps/terminal/term.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/terminal/term_int.h"
#include "apps/terminal/term_shell.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/exp.h"
#include "os/keypad.h"
#include "os/part.h"
#include "os/vt.h"
#include "pda.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "ui/kbd.h"
#include "ui/phonebar.h"
#include "ui/theme.h"

#define SB_LINES 1000
#define KEYS_H   18
#define TOP      16

enum { ID_TERM = 1, ID_KEYS, ID_CONN };
enum {
    CMD_LOCAL = 1,
    CMD_SERIAL,
    CMD_SERIAL_SET,
    CMD_REMOTE,
    CMD_KEYS,
    CMD_ESC, /* a phone's Keys menu */
    CMD_TAB,
    CMD_CTRL_C,
    CMD_CTRL_D,
    CMD_CTRL_Z,
    CMD_CTRL,
    CMD_BACK,
    CMD_FORTH,
    CMD_VIEW0,
    CMD_VIEW1,
    CMD_VIEW2,
    CMD_CLEAR,
    CMD_RESET,
    CMD_COLORS,
    CMD_ABOUT,
};
enum { CONN_LOCAL, CONN_SERIAL, CONN_REMOTE, CONN_COUNT };
enum { K_CTRL, K_ESC, K_TAB, K_LEFT, K_DOWN, K_UP, K_RIGHT, K_KBD, K_COUNT };

static const struct {
    int cw, ch;
    const ui_font_t *font;
} k_views[] = {{6, 11, &ui_font_small}, {4, 8, &ui_font_term}, {3, 8, &ui_font_term}};

static const uint32_t k_bauds[] = {1200,  2400,   4800,   9600,   19200, 38400,
                                   57600, 115200, 230400, 460800, 921600};
#define N_BAUDS ((int)(sizeof(k_bauds) / sizeof(k_bauds[0])))

static void term_draw(ui_widget_t *w);
static bool term_pen(ui_widget_t *w, const evt_t *e);
static void keys_draw(ui_widget_t *w);
static bool keys_pen(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_term_g = {term_draw, term_pen};
static ui_gadget_t s_keys_g = {keys_draw, keys_pen};

static const char *const s_conn_items[] = {"Local", "Serial", "Remote"};
static ui_list_t s_conn_list = {s_conn_items, CONN_COUNT, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_TERM, UI_GADGET, 0, {0, TOP, 240, 240 - TOP - KEYS_H}, NULL, NULL, 0, &s_term_g, UI_A_FILL},
    {ID_KEYS,
     UI_GADGET,
     0,
     {0, 240 - KEYS_H, 240, KEYS_H},
     NULL,
     NULL,
     0,
     &s_keys_g,
     UI_A_BOTTOM | UI_A_WIDE},
    {ID_CONN, UI_POPUP, 0, {170, 0, 68, 16}, "Local", NULL, 0, &s_conn_list, UI_A_RIGHT},
};

static const ui_menu_item_t s_conn_items_m[] = {{CMD_LOCAL, "Local", 'L'},
                                                {CMD_SERIAL, "Serial", 'S'},
                                                {CMD_REMOTE, "Remote...", 'R'},
                                                {CMD_KEYS, "SSH Keys...", 0},
                                                {0, NULL, 0},
                                                {CMD_SERIAL_SET, "Serial Settings...", 0}};
static const ui_menu_item_t s_view_items[] = {
    {CMD_VIEW0, "Large (40 columns)", 0}, {CMD_VIEW1, "Medium (60 columns)", 0},
    {CMD_VIEW2, "Small (80 columns)", 0}, {0, NULL, 0},
    {CMD_CLEAR, "Clear Screen", 'C'},     {CMD_RESET, "Reset Terminal", 0},
    {CMD_COLORS, "Colors...", 0},         {0, NULL, 0},
    {CMD_ABOUT, "About Terminal", 0}};
static const ui_menu_t s_menus[] = {{"Connection", s_conn_items_m, 6}, {"View", s_view_items, 9}};
static const ui_menubar_t s_menubar = {s_menus, 2};

/* A phone has no pen for the row of keys, and needs the room: a menu instead. */
static const ui_menu_item_t s_key_items[] = {
    {CMD_TAB, "Tab", 0},        {CMD_ESC, "Esc", 0},           {CMD_CTRL_C, "Ctrl-C", 0},
    {CMD_CTRL_D, "Ctrl-D", 0},  {CMD_CTRL_Z, "Ctrl-Z", 0},     {CMD_CTRL, "Ctrl + Letter...", 0},
    {0, NULL, 0},               {CMD_BACK, "Look Back", 0},    {CMD_FORTH, "Look Forward", 0}};
static const ui_menu_t s_phone_menus[] = {
    {"Keys", s_key_items, 9}, {"Connection", s_conn_items_m, 6}, {"View", s_view_items, 9}};
static const ui_menubar_t s_phone_menubar = {s_phone_menus, 3};

static ui_form_t s_form = {
    .title = "Terminal",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

static ui_form_t *s_shown; /* the form on screen */
static vt_t *s_vt;
static int s_view, s_conn;
static int s_back;         /* lines looked back into the scrollback */
static uint32_t s_sb_seen; /* s_vt->sb_total when last drawn */
static bool s_ctrl;        /* Ctrl tapped: the next key is a control key */
static int s_pressed = -1; /* key-row key under the pen */
static int s_drag_y, s_drag_back;
static uint32_t s_baud;
static int s_eol;
static bool s_echo;
static bool s_serial_open;

/* ---- Output to the screen -------------------------------------------------------------- */

static void say(const char *s) /* a note from the app, on a line of its own */
{
    if (s_vt->x)
        vt_puts(s_vt, "\r\n");
    vt_puts(s_vt, s);
    vt_puts(s_vt, "\r\n");
}

static void shell_out(const char *s, int n)
{
    vt_write(s_vt, s, n);
}

static void shell_clear(void)
{
    vt_puts(s_vt, "\033[H\033[2J\033[3J");
    s_back = 0;
}

static const tsh_io_t s_shell_io = {shell_out, shell_clear};

/* ---- Drawing --------------------------------------------------------------------------- */

static ui_rect_t term_rect(void)
{
    ui_form_layout(&s_form);
    return s_w[0].r;
}

/* The user's text and background colours ("term.fg", "term.bg": panel colours). */
static int s_fg = UI_BLACK, s_bg = UI_WHITE;

/* A panel colour as shown now: on a mono screen the light ones are white, the rest black. */
static ui_color_t shown(int c)
{
    if (ui_theme_is_color())
        return (ui_color_t)c;
    return c == UI_WHITE || c == UI_YELLOW || c == UI_CYAN || c == UI_GREEN ? UI_WHITE : UI_BLACK;
}

static bool light(ui_color_t c)
{
    return c == UI_WHITE || c == UI_YELLOW || c == UI_CYAN || c == UI_GREEN;
}

/* ANSI colour (red 1, green 2, blue 4) to the panel's (blue 1, green 2, red 4) */
static ui_color_t ansi(int a)
{
    return (ui_color_t)(((a & 1) << 2) | (a & 2) | ((a >> 2) & 1));
}

static void draw_cell(int px, int py, const vt_cell_t *c, bool cursor)
{
    int cw = k_views[s_view].cw, ch = k_views[s_view].ch;
    const ui_font_t *f = k_views[s_view].font;
    ui_color_t fg = shown(s_fg), bg = shown(s_bg);
    bool rev = (c->attr & VT_A_REVERSE) != 0;
    int cf = VT_FG(c->color), cb = VT_BG(c->color);
    if (ui_theme_is_color()) {
        if (cf == VT_C_DEFAULT && (c->attr & VT_A_DIM))
            cf = 4; /* faint: blue, the panel having no grey */
        if (cf != VT_C_DEFAULT)
            fg = ansi(cf);
        if (cb != VT_C_DEFAULT)
            bg = ansi(cb);
    } else if (cb >= 1 && cb <= 6) {
        rev = !rev; /* a coloured background (a status bar) shows reversed in mono */
    }
    if (rev != cursor) {
        ui_color_t t = fg;
        fg = bg;
        bg = t;
    }
    if (fg == bg) /* colours that look the same: keep the text readable */
        fg = light(bg) ? UI_BLACK : UI_WHITE;
    ui_fb_fill_rect(px, py, cw, ch, bg);
    uint16_t k = c->ch;
    const ui_glyph_t *g = (k > 0x20 && k < 0x7F) || k > 0xA0 ? ui_font_glyph(f, k) : NULL;
    if (g) { /* a letter the font lacks draws as its letter without accents */
        int gx = px + (cw - g->width) / 2;
        ui_glyph_draw(f, g, gx, py, fg);
        if ((c->attr & VT_A_BOLD) && g->width < cw)
            ui_glyph_draw(f, g, gx + 1, py, fg);
    } else if (k >= VT_CH_LINE && k < VT_CH_FULL) {
        int mx = px + (cw - 1) / 2, my = py + (ch - 1) / 2;
        if (k & VT_LINE_U)
            ui_fb_vline(mx, py, my - py + 1, fg);
        if (k & VT_LINE_D)
            ui_fb_vline(mx, my, py + ch - my, fg);
        if (k & VT_LINE_L)
            ui_fb_hline(px, my, mx - px + 1, fg);
        if (k & VT_LINE_R)
            ui_fb_hline(mx, my, px + cw - mx, fg);
    } else if (k == VT_CH_FULL) {
        ui_fb_fill_rect(px, py, cw, ch, fg);
    } else if (k == VT_CH_UPPER || k == VT_CH_LOWER) {
        ui_fb_fill_rect(px, k == VT_CH_UPPER ? py : py + ch / 2, cw, ch / 2, fg);
    } else if (k == VT_CH_SHADE) {
        ui_fb_fill_dither(px, py, cw, ch, fg);
    }
    if (c->attr & VT_A_UNDER)
        ui_fb_hline(px, py + f->ascent, cw, fg);
    /* Faint: the glyphs are too thin to half-tone and stay readable, so a dotted line
     * under it marks it instead (the shell's suggestions: not typed yet). */
    if ((c->attr & VT_A_DIM) && !(c->attr & VT_A_UNDER))
        for (int xx = (px & 1); xx < cw; xx += 2)
            ui_fb_set_pixel(px + xx, py + f->ascent + 1 < py + ch ? py + f->ascent + 1 : py + ch - 1, fg);
}

static void draw_row(const ui_rect_t *r, int y)
{
    int cw = k_views[s_view].cw, ch = k_views[s_view].ch;
    const vt_cell_t *l = vt_line(s_vt, y, s_back);
    bool cur_row = s_back == 0 && s_vt->cursor_on && y == s_vt->y;
    for (int x = 0; x < s_vt->cols; x++)
        draw_cell(r->x + x * cw, r->y + y * ch, &l[x], cur_row && x == s_vt->x);
}

/* A tag in the corner while looking back. */
static void draw_back_tag(const ui_rect_t *r)
{
    if (!s_back)
        return;
    char t[24];
    snprintf(t, sizeof(t), "-%d", s_back);
    int w = ui_text_width(&ui_font_small, t) + 6;
    ui_rect_t b = {(int16_t)(r->x + r->w - w), r->y, (int16_t)w, 12};
    ui_fb_fill_rect(b.x, b.y, b.w, b.h, ui_role(UI_ROLE_SELECT_BG));
    ui_text_draw(&ui_font_small, b.x + 3, b.y + 1, t, ui_role(UI_ROLE_SELECT_TEXT));
}

static void term_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    int cw = k_views[s_view].cw, ch = k_views[s_view].ch;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, shown(s_bg));
    if (!s_vt) {
        ui_text_draw(&ui_font_std, r.x + 4, r.y + 4, "Not enough memory.", ui_role(UI_ROLE_TEXT));
        return;
    }
    (void)cw;
    (void)ch;
    for (int y = 0; y < s_vt->rows; y++)
        draw_row(&r, y);
    memset(s_vt->dirty, 0, (size_t)s_vt->max_rows);
    s_vt->all_dirty = false;
    draw_back_tag(&r);
}

/* Redraws what changed since the last time. */
static void flush(void)
{
    if (!s_vt || s_shown != &s_form)
        return;
    if (s_vt->sb_total != s_sb_seen) { /* keep a looked-back view on the same lines */
        if (s_back) {
            s_back += (int)(s_vt->sb_total - s_sb_seen);
            if (s_back > s_vt->sb_count)
                s_back = s_vt->sb_count;
            s_vt->all_dirty = true;
        }
        s_sb_seen = s_vt->sb_total;
    }
    ui_rect_t r = term_rect();
    if (s_vt->all_dirty || s_back) {
        if (s_back)
            ui_form_draw_widget(&s_form, ID_TERM);
        else
            term_draw(&s_w[0]);
        return;
    }
    for (int y = 0; y < s_vt->rows; y++) {
        if (s_vt->dirty[y]) {
            draw_row(&r, y);
            s_vt->dirty[y] = 0;
        }
    }
}

/* The terminal's size for the view and the app area. */
static void fit(void)
{
    ui_rect_t r = term_rect();
    vt_resize(s_vt, r.w / k_views[s_view].cw, r.h / k_views[s_view].ch);
    tsh_set_cols(s_vt->cols);
    tnet_resize(s_vt->cols, s_vt->rows);
}

/* ---- The key row ----------------------------------------------------------------------- */

static ui_rect_t key_rect(const ui_widget_t *w, int k)
{
    int x0 = w->r.x + w->r.w * k / K_COUNT, x1 = w->r.x + w->r.w * (k + 1) / K_COUNT;
    return (ui_rect_t){(int16_t)x0, w->r.y, (int16_t)(x1 - x0), w->r.h};
}

static void draw_key(const ui_widget_t *w, int k)
{
    static const char *const labels[K_COUNT] = {"Ctrl", "Esc", "Tab", NULL,
                                                NULL,   NULL,  NULL,  "abc"};
    ui_rect_t r = key_rect(w, k);
    bool on = k == s_pressed || (k == K_CTRL && s_ctrl);
    ui_color_t bg = on ? ui_role(UI_ROLE_SELECT_BG) : ui_role(UI_ROLE_FORM_BG);
    ui_color_t fg = on ? ui_role(UI_ROLE_SELECT_TEXT) : ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    ui_fb_rect(r.x, r.y + 1, r.w - 1, r.h - 1, ui_role(UI_ROLE_FRAME));
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (labels[k]) {
        int tw = ui_text_width(&ui_font_small, labels[k]);
        ui_text_draw(&ui_font_small, cx - tw / 2, ui_text_center_y(&ui_font_small, r.y + 1, r.h),
                     labels[k], fg);
    } else if (k == K_UP) {
        ui_draw_arrow_up(cx - 4, cy - 2, 9, fg);
    } else if (k == K_DOWN) {
        ui_draw_arrow_down(cx - 4, cy - 2, 9, fg);
    } else if (k == K_RIGHT) {
        ui_draw_arrow_right(cx - 2, cy - 4, 9, fg);
    } else if (k == K_LEFT) {
        for (int i = 0; i < 5; i++)
            ui_fb_vline(cx - 2 + i, cy - i, 2 * i + 1, fg);
    }
}

static void keys_draw(ui_widget_t *w)
{
    for (int k = 0; k < K_COUNT; k++)
        draw_key(w, k);
}

/* ---- Sending --------------------------------------------------------------------------- */

static void open_serial(void);

static void send(const char *s, int n)
{
    if (!s_vt || n <= 0)
        return;
    if (s_back) { /* typing goes back to the live screen */
        s_back = 0;
        s_vt->all_dirty = true;
    }
    if (s_conn == CONN_REMOTE) {
        tnet_send(s, n);
    } else if (s_conn == CONN_LOCAL) {
        tsh_input(s, n);
    } else if (s_conn == CONN_SERIAL) {
        if (!s_serial_open) {
            open_serial();
            if (!s_serial_open)
                return;
        }
        if (n == 1 && s[0] == '\r') { /* Enter */
            static const char *const eol[] = {"\r", "\n", "\r\n"};
            s = eol[s_eol % 3];
            n = (int)strlen(s);
        }
        part_uart_write(PDA_FEAT_SERIAL, (const uint8_t *)s, n);
        if (s_echo)
            vt_write(s_vt, s, n);
    }
    flush();
}

static void send_key(int key)
{
    char b[8];
    if (s_ctrl && key < 0x80) {
        if ((key >= '@' && key <= '_') || (key >= 'a' && key <= 'z'))
            key &= 0x1F;
        else if (key == ' ')
            key = 0;
        else if (key == '?')
            key = 0x7F;
    }
    if (s_ctrl) {
        s_ctrl = false;
        ui_form_draw_widget(&s_form, ID_KEYS);
    }
    if (key == 0) {
        send("", 1); /* Ctrl-space: NUL */
        return;
    }
    int n = vt_key(s_vt, key, b);
    send(b, n);
}

static void reply(void *ctx, const char *s, int n)
{
    (void)ctx;
    if (s_conn == CONN_SERIAL && s_serial_open)
        part_uart_write(PDA_FEAT_SERIAL, (const uint8_t *)s, n);
    else if (s_conn == CONN_REMOTE)
        tnet_reply(s, n);
}

static bool keys_pen(ui_widget_t *w, const evt_t *e)
{
    int k = -1;
    for (int i = 0; i < K_COUNT; i++) {
        ui_rect_t r = key_rect(w, i);
        if (ui_rect_contains(&r, e->pen.x, e->pen.y))
            k = i;
    }
    if (e->type == EVT_PEN_DOWN || e->type == EVT_PEN_MOVE) {
        if (k != s_pressed) {
            int old = s_pressed;
            s_pressed = k;
            if (old >= 0)
                draw_key(w, old);
            if (k >= 0)
                draw_key(w, k);
        }
        return true;
    }
    if (e->type != EVT_PEN_UP)
        return false;
    int was = s_pressed;
    s_pressed = -1;
    if (was >= 0)
        draw_key(w, was);
    if (k != was || k < 0)
        return true;
    switch (k) {
    case K_CTRL:
        s_ctrl = !s_ctrl;
        draw_key(w, K_CTRL);
        break;
    case K_ESC:
        send("\033", 1);
        break;
    case K_TAB:
        send_key('\t');
        break;
    case K_UP:
        send_key(VT_KEY_UP);
        break;
    case K_DOWN:
        send_key(VT_KEY_DOWN);
        break;
    case K_LEFT:
        send_key(VT_KEY_LEFT);
        break;
    case K_RIGHT:
        send_key(VT_KEY_RIGHT);
        break;
    case K_KBD:
        ui_kbd_set_mode(ui_kbd_mode() == UI_KBD_OFF ? UI_KBD_ALPHA : UI_KBD_OFF);
        break;
    default:
        break;
    }
    return true;
}

/* Dragging on the terminal moves through the scrollback. */
static bool term_pen(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    if (!s_vt)
        return false;
    if (e->type == EVT_PEN_DOWN) {
        s_drag_y = e->pen.y;
        s_drag_back = s_back;
    } else if (e->type == EVT_PEN_MOVE) {
        int b = s_drag_back + (e->pen.y - s_drag_y) / k_views[s_view].ch;
        b = b < 0 ? 0 : b > s_vt->sb_count ? s_vt->sb_count : b;
        if (b != s_back) {
            s_back = b;
            ui_form_draw_widget(&s_form, ID_TERM);
        }
    }
    return true;
}

/* ---- Connections ----------------------------------------------------------------------- */

static bool maker_ready(void)
{
    return part_src(PDA_FEAT_SERIAL) != PDA_HERE_NO;
}

static void open_serial(void)
{
    s_serial_open = false;
    if (!maker_ready()) {
        say("[No serial module: plug in the Maker module.]");
        return;
    }
    if (!part_uart_open(PDA_FEAT_SERIAL, s_baud)) {
        say("[The serial port did not open.]");
        return;
    }
    s_serial_open = true;
    char t[64];
    snprintf(t, sizeof(t), "[Serial: %lu baud, 8N1]", (unsigned long)s_baud);
    say(t);
}

static void read_serial(void)
{
    uint8_t b[256];
    int n;
    while ((n = part_uart_read(PDA_FEAT_SERIAL, b, sizeof(b))) > 0)
        vt_write(s_vt, b, n);
}

static void set_conn(int c, bool save)
{
    if (c < 0 || c >= CONN_COUNT)
        return;
    if (c == CONN_REMOTE) { /* chosen from the Hosts list; connecting switches over */
        thosts_open();
        return;
    }
    if (s_conn == CONN_REMOTE)
        tnet_close();
    s_conn = c;
    s_conn_list.sel = c;
    s_w[2].text = s_conn_items[c];
    if (save) {
        cfg_set_int("term.conn", c);
        cfg_save();
    }
    if (s_shown == &s_form)
        ui_form_draw_widget(&s_form, ID_CONN);
    if (!s_vt)
        return;
    if (c == CONN_LOCAL) {
        s_serial_open = false;
        say("");
        tsh_start(&s_shell_io, s_vt->cols);
    } else {
        open_serial();
    }
    flush();
}

/* ---- Serial Settings ------------------------------------------------------------------- */

enum { ID_S_BAUD = 1, ID_S_EOL, ID_S_ECHO, ID_S_OK, ID_S_CANCEL, ID_S_L1, ID_S_L2 };
static const char *const s_baud_items[] = {"1200",  "2400",   "4800",   "9600",   "19200", "38400",
                                           "57600", "115200", "230400", "460800", "921600"};
static const char *const s_eol_items[] = {"CR", "LF", "CR LF"};
static ui_list_t s_baud_list = {s_baud_items, N_BAUDS, 0, 0, NULL};
static ui_list_t s_eol_list = {s_eol_items, 3, 0, 0, NULL};

static ui_widget_t s_set_w[] = {
    {ID_S_L1, UI_LABEL, UI_F_RIGHT, {2, 26, 94, 12}, "Speed:", &ui_font_bold, 0, NULL},
    {ID_S_BAUD, UI_POPUP, 0, {100, 24, 100, 16}, NULL, NULL, 0, &s_baud_list},
    {ID_S_L2, UI_LABEL, UI_F_RIGHT, {2, 48, 94, 12}, "Enter sends:", &ui_font_bold, 0, NULL},
    {ID_S_EOL, UI_POPUP, 0, {100, 46, 100, 16}, NULL, NULL, 0, &s_eol_list},
    {ID_S_ECHO, UI_CHECK, 0, {2, 70, 236, 16}, "Show what I type (local echo)", NULL, 0, NULL},
    {ID_S_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_S_CANCEL, UI_BUTTON, 0, {46, 220, 46, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};

static void set_draw(ui_form_t *f)
{
    (void)f;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    static const char *const lines[] = {
        "For the Maker module's serial port: 8 data",
        "bits, no parity, 1 stop bit. Turn on local",
        "echo if the other device does not repeat",
        "what you type.",
    };
    for (int i = 0; i < 4; i++)
        ui_text_draw(&ui_font_small, 4, 100 + i * 12, lines[i], c);
}

static ui_form_t s_set_form = {
    .title = "Serial Settings",
    .widgets = s_set_w,
    .count = (int)(sizeof(s_set_w) / sizeof(s_set_w[0])),
    .draw = set_draw,
};

static bool phone(void)
{
    return hal_keypad() == HAL_KEYPAD_PHONE;
}

/* Into the terminal go a phone's letters and OK; its other screens are forms. */
static void phone_keys(bool typing)
{
    if (phone()) {
        keypad_want_typing(typing);
        ui_phonebar_set_names(typing ? "Menu" : NULL, "Enter", "Back");
    }
}

static void show(ui_form_t *f)
{
    s_shown = f;
    phone_keys(f == &s_form);
    ui_form_draw(f);
}

static void set_popup(int idx, ui_list_t *l, int sel)
{
    l->sel = sel;
    s_set_w[idx].text = l->items[sel];
}

static void open_settings(void)
{
    int b = 7;
    for (int i = 0; i < N_BAUDS; i++)
        if (k_bauds[i] == s_baud)
            b = i;
    set_popup(1, &s_baud_list, b);
    set_popup(3, &s_eol_list, s_eol % 3);
    ui_form_set_on(&s_set_form, ID_S_ECHO, s_echo);
    show(&s_set_form);
}

static void settings_handle(const evt_t *e)
{
    if (ui_form_handle(&s_set_form, e))
        return;
    if (e->type == EVT_POPUP_SELECT && e->ctl.value >= 0) {
        if (e->ctl.id == ID_S_BAUD)
            set_popup(1, &s_baud_list, e->ctl.value);
        else if (e->ctl.id == ID_S_EOL)
            set_popup(3, &s_eol_list, e->ctl.value);
        ui_form_draw_widget(&s_set_form, e->ctl.id);
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    if (e->ctl.id == ID_S_OK) {
        uint32_t baud = k_bauds[s_baud_list.sel];
        s_eol = s_eol_list.sel;
        s_echo = ui_form_is_on(&s_set_form, ID_S_ECHO);
        cfg_set_int("term.baud", (int32_t)baud);
        cfg_set_int("term.eol", s_eol);
        cfg_set_bool("term.echo", s_echo);
        cfg_save();
        bool reopen = baud != s_baud && s_serial_open;
        s_baud = baud;
        show(&s_form);
        if (reopen)
            open_serial();
        flush();
    } else if (e->ctl.id == ID_S_CANCEL) {
        show(&s_form);
    }
}

/* ---- Colors -------------------------------------------------------------------------- */

enum { ID_C_FG = 1, ID_C_BG, ID_C_PREVIEW, ID_C_OK, ID_C_CANCEL, ID_C_L1, ID_C_L2 };
static const char *const s_col_items[] = {"Black", "White",  "Red",  "Green",
                                          "Blue",  "Yellow", "Cyan", "Magenta"};
static const uint8_t k_col_pal[] = {UI_BLACK, UI_WHITE,  UI_RED,  UI_GREEN,
                                    UI_BLUE,  UI_YELLOW, UI_CYAN, UI_MAGENTA};
static ui_list_t s_fg_list = {s_col_items, 8, 0, 0, NULL};
static ui_list_t s_bg_list = {s_col_items, 8, 0, 0, NULL};
static void preview_draw(ui_widget_t *w);
static ui_gadget_t s_preview_g = {preview_draw, NULL};

static ui_widget_t s_col_w[] = {
    {ID_C_L1, UI_LABEL, UI_F_RIGHT, {2, 26, 94, 12}, "Text:", &ui_font_bold, 0, NULL},
    {ID_C_FG, UI_POPUP, 0, {100, 24, 100, 16}, NULL, NULL, 0, &s_fg_list},
    {ID_C_L2, UI_LABEL, UI_F_RIGHT, {2, 48, 94, 12}, "Background:", &ui_font_bold, 0, NULL},
    {ID_C_BG, UI_POPUP, 0, {100, 46, 100, 16}, NULL, NULL, 0, &s_bg_list},
    {ID_C_PREVIEW, UI_GADGET, 0, {8, 74, 224, 60}, NULL, NULL, 0, &s_preview_g},
    {ID_C_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_C_CANCEL, UI_BUTTON, 0, {46, 220, 46, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_col_form = {
    .title = "Terminal Colors",
    .widgets = s_col_w,
    .count = (int)(sizeof(s_col_w) / sizeof(s_col_w[0])),
};

static int col_index(int pal)
{
    for (int i = 0; i < 8; i++)
        if (k_col_pal[i] == pal)
            return i;
    return 0;
}

static void preview_draw(ui_widget_t *w)
{
    ui_color_t fg = shown(k_col_pal[s_fg_list.sel]), bg = shown(k_col_pal[s_bg_list.sel]);
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    ui_fb_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FRAME));
    static const char *const lines[] = {"Almanac command line.", "/$ ls", "PDA/  notes.txt", "/$"};
    for (int i = 0; i < 4; i++)
        ui_text_draw(&ui_font_small, r.x + 4, r.y + 3 + i * 14, lines[i], fg);
    ui_fb_fill_rect(r.x + 4 + ui_text_width(&ui_font_small, "/$ "), r.y + 3 + 3 * 14, 5, 10, fg);
}

static void open_colors(void)
{
    bool mono = !ui_theme_is_color();
    /* a mono screen offers black and white only (the first two) */
    s_fg_list.count = s_bg_list.count = mono ? 2 : 8;
    int f = col_index(s_fg), b = col_index(s_bg);
    if (mono) {
        f = shown(s_fg) == UI_WHITE ? 1 : 0;
        b = shown(s_bg) == UI_WHITE ? 1 : 0;
    }
    s_fg_list.sel = f;
    s_bg_list.sel = b;
    s_col_w[1].text = s_col_items[f];
    s_col_w[3].text = s_col_items[b];
    show(&s_col_form);
}

static void colors_handle(const evt_t *e)
{
    if (ui_form_handle(&s_col_form, e))
        return;
    if (e->type == EVT_POPUP_SELECT && e->ctl.value >= 0) {
        if (e->ctl.id == ID_C_FG || e->ctl.id == ID_C_BG) {
            ui_list_t *l = e->ctl.id == ID_C_FG ? &s_fg_list : &s_bg_list;
            l->sel = e->ctl.value;
            s_col_w[e->ctl.id == ID_C_FG ? 1 : 3].text = s_col_items[l->sel];
        }
        ui_form_draw_widget(&s_col_form, e->ctl.id);
        ui_form_draw_widget(&s_col_form, ID_C_PREVIEW);
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    if (e->ctl.id == ID_C_OK) {
        if (s_fg_list.sel == s_bg_list.sel) {
            ui_alert(UI_ALERT_INFO, "Terminal Colors",
                     "Choose a text color different from the background.", "OK");
            ui_form_draw(&s_col_form);
            return;
        }
        s_fg = k_col_pal[s_fg_list.sel];
        s_bg = k_col_pal[s_bg_list.sel];
        cfg_set_int("term.fg", s_fg);
        cfg_set_int("term.bg", s_bg);
        cfg_save();
        show(&s_form);
    } else if (e->ctl.id == ID_C_CANCEL) {
        show(&s_form);
    }
}

/* ---- App ------------------------------------------------------------------------------- */

static void set_view(int v)
{
    s_view = v < 0 || v > 2 ? 1 : v;
    cfg_set_int("term.view", s_view);
    cfg_save();
    if (s_vt) {
        fit();
        s_back = 0;
    }
    ui_form_draw(&s_form);
}

static void term_start(void)
{
    s_shown = &s_form;
    if (phone()) {
        s_form.menu = &s_phone_menubar;
        s_w[0].r.h = 240 - TOP;
        s_w[1].flags = UI_F_HIDDEN;
        phone_keys(true);
    }
    s_view = (int)cfg_get_int("term.view", 1);
    if (s_view < 0 || s_view > 2)
        s_view = 1;
    s_baud = (uint32_t)cfg_get_int("term.baud", 115200);
    s_eol = (int)cfg_get_int("term.eol", 0) % 3;
    s_echo = cfg_get_bool("term.echo", false);
    s_fg = (int)cfg_get_int("term.fg", UI_BLACK) & 7;
    s_bg = (int)cfg_get_int("term.bg", UI_WHITE) & 7;
    if (s_fg == s_bg)
        s_fg = light((ui_color_t)s_bg) ? UI_BLACK : UI_WHITE;
    s_back = 0;
    s_ctrl = false;
    s_pressed = -1;
    s_serial_open = false;
    thosts_start();
    tnet_start();
    tkeys_start();
    /* sized for the smallest cells, so changing the view never allocates */
    ui_rect_t r = term_rect();
    int maxc = r.w / 3, maxr = r.h / 8, sb = SB_LINES;
    void *mem = os_app_alloc(vt_mem_size(maxc, maxr, sb));
    if (!mem) {
        sb = 100;
        mem = os_app_alloc(vt_mem_size(maxc, maxr, sb));
    }
    static vt_t vt;
    s_vt = mem ? &vt : NULL;
    if (s_vt) {
        vt_init(s_vt, mem, maxc, maxr, sb, r.w / k_views[s_view].cw, r.h / k_views[s_view].ch);
        s_vt->reply = reply;
        s_sb_seen = 0;
    }
    int c = (int)cfg_get_int("term.conn", CONN_LOCAL);
    if (maker_ready()) /* opened by plugging the module in */
        c = CONN_SERIAL;
    ui_form_draw(&s_form);
    if (s_vt) {
        s_conn = -1;
        set_conn(c < 0 || c >= CONN_REMOTE ? CONN_LOCAL : c, false);
        if (s_conn == CONN_SERIAL && !s_serial_open)
            vt_puts(s_vt, "Choose Local in the title bar for the Almanac's own command line.\r\n");
        flush();
    }
}

static void term_stop(void)
{
    tnet_close();
    tsh_forget();
    if (s_serial_open && maker_ready())
        part_uart_open(PDA_FEAT_SERIAL, 0); /* back to the module's own speed */
    s_serial_open = false;
    s_vt = NULL;
}

static void look(int lines)
{
    int b = s_back + lines;
    s_back = b < 0 ? 0 : b > s_vt->sb_count ? s_vt->sb_count : b;
    ui_form_draw_widget(&s_form, ID_TERM);
}

/* A phone's Keys menu; false: not one of its commands. */
static bool phone_command(int cmd)
{
    int page = term_rect().h / k_views[s_view].ch - 1;
    char t[8] = "";
    switch (cmd) {
    case CMD_TAB:
        send_key('\t');
        return true;
    case CMD_ESC:
        send("\033", 1);
        return true;
    case CMD_CTRL_C:
        send("\003", 1);
        return true;
    case CMD_CTRL_D:
        send("\004", 1);
        return true;
    case CMD_CTRL_Z:
        send("\032", 1);
        return true;
    case CMD_CTRL:
        if (ui_prompt("Ctrl", "Letter:", t, sizeof(t)) && t[0]) {
            s_ctrl = true;
            send_key((uint8_t)t[0] | 0x20);
        }
        return true;
    case CMD_BACK:
        look(page);
        return true;
    case CMD_FORTH:
        look(-page);
        return true;
    default:
        return false;
    }
}

static void term_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        if (s_vt && s_shown == &s_form)
            fit();
        ui_form_draw(s_shown);
        return;
    }
    if (part_news(e) && s_vt) {
        if (e->ctl.id == HAL_EXP_EV_UART && s_conn == CONN_SERIAL && s_serial_open) {
            read_serial();
        } else if (part_event(e, PDA_FEAT_SERIAL) == EXP_EV_READY) {
            if (s_conn == CONN_SERIAL)
                open_serial();
            else
                set_conn(CONN_SERIAL, false);
        } else if (part_event(e, PDA_FEAT_SERIAL) == EXP_EV_REMOVED && s_conn == CONN_SERIAL) {
            s_serial_open = false;
            say("[The module was unplugged.]");
        }
        flush();
        return;
    }
    if (e->type == EVT_NET) {
        if (s_vt)
            tnet_event(e);
        return;
    }
    if (e->type == EVT_NIL) { /* the timer: SSH keepalives */
        if (s_vt)
            tnet_tick();
        return;
    }
    if (thosts_showing()) {
        thosts_handle(e);
        return;
    }
    if (tkeys_showing()) {
        tkeys_handle(e);
        return;
    }
    if (s_shown == &s_set_form) {
        settings_handle(e);
        return;
    }
    if (s_shown == &s_col_form) {
        colors_handle(e);
        return;
    }
    if (e->type == EVT_KEY_DOWN && s_vt) { /* hardware arrows */
        static const int keys[] = {VT_KEY_UP, VT_KEY_DOWN, VT_KEY_LEFT, VT_KEY_RIGHT};
        if (e->key.code >= KEY_UP && e->key.code <= KEY_RIGHT) {
            send_key(keys[e->key.code - KEY_UP]);
            return;
        }
    }
    if (phone() && e->type == EVT_KEY_DOWN && e->key.code == KEY_STAR && s_vt) {
        int c = ui_pick_symbol();
        if (c)
            send_key(c);
        return;
    }
    if (e->type == EVT_CHAR && s_vt) {
        if (e->key.code == EVT_CH_BACKTAB) {
            send("\x1b[Z", 3); /* Shift+Tab: back-tab */
            return;
        }
        send_key(e->key.code);
        return;
    }
    if (ui_form_handle(&s_form, e))
        return;
    switch (e->type) {
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_CONN && e->ctl.value >= 0 && e->ctl.value != s_conn)
            set_conn(e->ctl.value, true);
        else
            ui_form_draw_widget(&s_form, ID_CONN);
        break;
    case EVT_MENU:
        if (s_vt && phone_command(e->ctl.id))
            break;
        switch (e->ctl.id) {
        case CMD_LOCAL:
            set_conn(CONN_LOCAL, true);
            break;
        case CMD_SERIAL:
            set_conn(CONN_SERIAL, true);
            break;
        case CMD_REMOTE: thosts_open(); break;
        case CMD_KEYS: tkeys_open(); break;
        case CMD_SERIAL_SET:
            open_settings();
            break;
        case CMD_VIEW0:
        case CMD_VIEW1:
        case CMD_VIEW2:
            set_view(e->ctl.id - CMD_VIEW0);
            break;
        case CMD_CLEAR:
            if (s_vt) {
                shell_clear();
                if (s_conn == CONN_LOCAL)
                    tsh_input("\014", 1); /* Ctrl-L: the prompt again */
                flush();
            }
            break;
        case CMD_RESET:
            if (s_vt) {
                vt_reset(s_vt);
                s_back = 0;
                ui_form_draw(&s_form);
            }
            break;
        case CMD_COLORS:
            open_colors();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Terminal",
                     "A VT100-style terminal. Local: the Almanac's own command line for the "
                     "card's files. Serial: the Maker module's serial port. Drag on the screen "
                     "to look back.",
                     "OK");
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

/* ---- For the other parts (term_int.h) ------------------------------------------------- */

void term_show(ui_form_t *f)
{
    show(f);
}

void term_show_main(void)
{
    if (s_vt)
        fit();
    show(&s_form);
}

void term_put(const void *d, int n)
{
    if (s_vt && n > 0)
        vt_write(s_vt, d, n);
}

void term_say(const char *s)
{
    if (s_vt)
        say(s);
}

void term_flush(void)
{
    flush();
}

int term_cols(void)
{
    return s_vt ? s_vt->cols : 80;
}

int term_rows(void)
{
    return s_vt ? s_vt->rows : 24;
}

void term_remote_title(const char *name)
{
    if (s_conn == CONN_SERIAL)
        s_serial_open = false;
    s_conn = CONN_REMOTE;
    s_conn_list.sel = CONN_REMOTE;
    static char title[16];
    snprintf(title, sizeof(title), "%s", name);
    s_w[2].text = title;
    if (s_shown == &s_form)
        ui_form_draw_widget(&s_form, ID_CONN);
}

bool term_screen_has(const char *text)
{
    if (!s_vt)
        return false;
    char row[256];
    for (int y = 0; y < s_vt->rows; y++) {
        vt_row_text(s_vt, y, row, sizeof(row));
        if (strstr(row, text))
            return true;
    }
    return false;
}

const os_app_t terminal_app = {
    .name = "terminal",
    .title = "Terminal",
    .start = term_start,
    .handle = term_handle,
    .stop = term_stop,
    .flags = OS_APP_MODULE_OPTIONAL, /* Local works without the Maker module */
    .draw_icon = icon_terminal,
    .categories = PDA_CAT_UTILITIES,
};
