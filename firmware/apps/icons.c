#include "apps/icons.h"

#include "ui/draw.h"

/* Ink for a part of an icon: its accent color in the color theme, text color otherwise. */
static ui_color_t ink(bool sel, ui_color_t accent)
{
    if (sel) {
        return ui_role(UI_ROLE_SELECT_TEXT);
    }
    return ui_theme_is_color() ? accent : ui_role(UI_ROLE_TEXT);
}

static ui_color_t paper(bool sel)
{
    return ui_role(sel ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
}

void icon_datebook(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), red = ink(sel, UI_RED);
    ui_fb_fill_rect(x + 3, y + 7, 26, 23, paper(sel));
    ui_fb_rect(x + 3, y + 7, 26, 23, k);
    ui_fb_fill_rect(x + 3, y + 7, 26, 6, red);
    ui_fb_fill_rect(x + 9, y + 4, 2, 6, k);
    ui_fb_fill_rect(x + 21, y + 4, 2, 6, k);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 5; c++) {
            int cx = x + 6 + c * 4 + c, cy = y + 16 + r * 4;
            if (r == 1 && c == 2) {
                ui_fb_fill_rect(cx - 1, cy - 1, 4, 4, red);
            } else {
                ui_fb_fill_rect(cx, cy, 2, 2, k);
            }
        }
    }
}

void icon_address(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), blue = ink(sel, UI_BLUE);
    ui_rect_t card = ui_rect(x + 2, y + 6, 28, 21);
    ui_fill_round_rect(card, 2, paper(sel));
    ui_draw_round_rect(card, 2, k);
    /* Head and shoulders, cut off by the card's bottom edge. */
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t inner = ui_rect_intersect(old, ui_rect(x + 3, y + 7, 26, 19));
    ui_fb_set_clip(&inner);
    ui_fill_circle(x + 10, y + 13, 3, blue);
    ui_fill_round_rect(ui_rect(x + 5, y + 18, 11, 10), 3, blue);
    ui_fb_set_clip(&old);
    for (int i = 0; i < 3; i++) {
        ui_fb_hline(x + 19, y + 11 + i * 4, i == 2 ? 6 : 9, k);
    }
}

void icon_todo(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), green = ink(sel, UI_GREEN);
    ui_fb_fill_rect(x + 5, y + 3, 22, 27, paper(sel));
    ui_fb_rect(x + 5, y + 3, 22, 27, k);
    for (int i = 0; i < 3; i++) {
        int ry = y + 8 + i * 7;
        ui_fb_rect(x + 8, ry, 6, 6, k);
        if (i < 2) {
            ui_fb_line(x + 9, ry + 2, x + 10, ry + 4, green);
            ui_fb_line(x + 10, ry + 4, x + 14, ry - 1, green);
            ui_fb_line(x + 9, ry + 3, x + 10, ry + 5, green);
            ui_fb_line(x + 10, ry + 5, x + 14, ry, green);
        }
        ui_fb_hline(x + 16, ry + 3, 8, k);
    }
}

void icon_memo(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK);
    ui_color_t pad = sel ? paper(sel) : (ui_theme_is_color() ? UI_YELLOW : paper(sel));
    /* Page with a folded bottom-right corner. */
    ui_fb_fill_rect(x + 6, y + 4, 20, 25, pad);
    for (int i = 0; i < 6; i++) {
        ui_fb_hline(x + 26 - 6 + i, y + 28 - 5 + i, 6 - i, paper(sel));
    }
    ui_fb_hline(x + 6, y + 4, 20, k);
    ui_fb_vline(x + 6, y + 4, 25, k);
    ui_fb_vline(x + 25, y + 4, 19, k);
    ui_fb_hline(x + 6, y + 28, 14, k);
    ui_fb_line(x + 20, y + 28, x + 25, y + 23, k);
    ui_fb_line(x + 20, y + 23, x + 20, y + 28, k);
    ui_fb_line(x + 20, y + 23, x + 25, y + 23, k);
    /* Binding. */
    ui_fb_fill_rect(x + 6, y + 4, 20, 4, k);
    for (int i = 0; i < 6; i++) {
        ui_fb_fill_rect(x + 8 + i * 3, y + 5, 1, 2, pad);
    }
    for (int i = 0; i < 4; i++) {
        ui_fb_hline(x + 9, y + 12 + i * 4, i == 3 ? 8 : 14, k);
    }
}

void icon_calc(int x, int y, bool sel)
{
    ui_color_t body = ink(sel, UI_BLUE), p = paper(sel);
    ui_fill_round_rect(ui_rect(x + 7, y + 2, 18, 28), 2, body);
    ui_fb_fill_rect(x + 9, y + 4, 14, 6, p);
    ui_fb_hline(x + 15, y + 8, 6, body);
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 3; c++) {
            ui_fb_fill_rect(x + 9 + c * 5, y + 12 + r * 4, 4, 3, p);
        }
    }
}

void icon_clock(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), red = ink(sel, UI_RED);
    ui_fill_circle(x + 16, y + 16, 13, k);
    ui_fill_circle(x + 16, y + 16, 11, paper(sel));
    ui_fb_fill_rect(x + 15, y + 6, 2, 3, k);
    ui_fb_fill_rect(x + 15, y + 24, 2, 3, k);
    ui_fb_fill_rect(x + 24, y + 15, 3, 2, k);
    ui_fb_fill_rect(x + 6, y + 15, 3, 2, k);
    ui_fb_fill_rect(x + 15, y + 9, 2, 8, k);
    ui_fb_line(x + 16, y + 16, x + 21, y + 20, red);
    ui_fb_line(x + 16, y + 17, x + 21, y + 21, red);
}

void icon_ir(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), red = ink(sel, UI_RED), p = paper(sel);
    ui_fill_round_rect(ui_rect(x + 4, y + 8, 12, 22), 2, k);
    ui_fb_fill_rect(x + 8, y + 10, 4, 2, red == k ? p : red);
    for (int r = 0; r < 3; r++) {
        ui_fb_fill_rect(x + 7, y + 15 + r * 4, 2, 2, p);
        ui_fb_fill_rect(x + 11, y + 15 + r * 4, 2, 2, p);
    }
    for (int i = 0; i < 3; i++) {
        int x0 = x + 18 + i * 4, h = 3 + i * 3, cy = y + 10;
        ui_fb_line(x0, cy - h, x0 + 2, cy, red);
        ui_fb_line(x0 + 2, cy, x0, cy + h, red);
    }
}

/* A tag with its antenna coil, held near the device's corner. */
void icon_nfc(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), coil = ink(sel, UI_BLUE);
    ui_draw_round_rect(ui_rect(x + 3, y + 6, 20, 24), 3, k);
    ui_fb_rect(x + 7, y + 10, 12, 16, coil);
    ui_fb_rect(x + 10, y + 13, 6, 10, coil);
    ui_fb_fill_rect(x + 12, y + 16, 2, 4, k);
    for (int i = 0; i < 2; i++) {
        int x0 = x + 25 + i * 3, h = 4 + i * 3, cy = y + 18;
        ui_fb_line(x0, cy - h, x0 + 2, cy, coil);
        ui_fb_line(x0 + 2, cy, x0, cy + h, coil);
    }
}

void icon_mesh(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), node = ink(sel, UI_MAGENTA);
    const int px[4] = {16, 6, 26, 16}, py[4] = {6, 24, 24, 17};
    ui_fb_line(x + px[0], y + py[0], x + px[1], y + py[1], k);
    ui_fb_line(x + px[0], y + py[0], x + px[2], y + py[2], k);
    ui_fb_line(x + px[1], y + py[1], x + px[2], y + py[2], k);
    for (int i = 0; i < 3; i++) {
        ui_fb_line(x + px[3], y + py[3], x + px[i], y + py[i], k);
    }
    for (int i = 0; i < 4; i++) {
        ui_fill_circle(x + px[i], y + py[i], i == 3 ? 2 : 3, node);
    }
}

void icon_mail(int x, int y, bool sel)
{
    /* An envelope, its flap closed, with a stamp. */
    ui_color_t k = ink(sel, UI_BLACK), stamp = ink(sel, UI_RED);
    ui_fb_fill_rect(x + 3, y + 8, 26, 17, paper(sel));
    ui_fb_rect(x + 3, y + 8, 26, 17, k);
    ui_fb_line(x + 3, y + 8, x + 16, y + 18, k);
    ui_fb_line(x + 28, y + 8, x + 16, y + 18, k);
    ui_fb_line(x + 3, y + 24, x + 12, y + 16, k);
    ui_fb_line(x + 28, y + 24, x + 20, y + 16, k);
    ui_fb_fill_rect(x + 23, y + 4, 7, 7, stamp);
    ui_fb_rect(x + 23, y + 4, 7, 7, k);
}

void icon_messages(int x, int y, bool sel)
{
    /* A speech balloon with its tail at the lower left and three lines of text. */
    ui_color_t k = ink(sel, UI_BLACK), txt = ink(sel, UI_GREEN);
    ui_fb_fill_rect(x + 3, y + 5, 26, 16, paper(sel));
    ui_fb_rect(x + 3, y + 5, 26, 16, k);
    ui_fb_line(x + 8, y + 20, x + 6, y + 27, k);
    ui_fb_line(x + 6, y + 27, x + 14, y + 20, k);
    ui_fb_fill_rect(x + 7, y + 9, 18, 2, txt);
    ui_fb_fill_rect(x + 7, y + 13, 18, 2, txt);
    ui_fb_fill_rect(x + 7, y + 17, 10, 2, txt);
}

void icon_calls(int x, int y, bool sel)
{
    /* A handset held aslant, its two ends thick, and two arcs of sound by the earpiece. */
    static const uint16_t hs[20] = {0x3800, 0x7c00, 0xfe00, 0xff00, 0xff00, 0x7e00, 0x7c00, 0x3c00, 0x3e00, 0x1f00,
                                    0x1f80, 0x0fc0, 0x07e6, 0x03ff, 0x01ff, 0x00ff, 0x007f, 0x003e, 0x001c, 0x0000};
    ui_color_t k = ink(sel, UI_BLACK), s = ink(sel, UI_GREEN);
    for (int j = 0; j < 20; j++) {
        for (int i = 0; i < 16; i++) {
            if (hs[j] & (0x8000u >> i)) {
                ui_fb_fill_rect(x + 4 + i, y + 8 + j, 1, 1, k);
            }
        }
    }
    static const int8_t a[][2] = {{0, 0}, {1, 1}, {2, 2}, {2, 3}, {3, 4}, {3, 5}};
    for (unsigned i = 0; i < sizeof(a) / sizeof(a[0]); i++) {
        ui_fb_fill_rect(x + 17 + a[i][0], y + 9 + a[i][1], 2, 2, s);
        ui_fb_fill_rect(x + 21 + a[i][0] * 3 / 2, y + 4 + a[i][1] * 9 / 5, 2, 3, s);
    }
}

void icon_macros(int x, int y, bool sel)
{
    /* A card of steps with a record dot and a play arrow beside it. */
    ui_color_t k = ink(sel, UI_BLACK), dot = ink(sel, UI_RED), arrow = ink(sel, UI_GREEN);
    ui_fb_fill_rect(x + 3, y + 3, 18, 24, paper(sel));
    ui_fb_rect(x + 3, y + 3, 18, 24, k);
    for (int i = 0; i < 4; i++) {
        ui_fb_fill_rect(x + 6, y + 7 + i * 5, i & 1 ? 9 : 12, 2, k);
    }
    ui_fb_fill_rect(x + 24, y + 5, 4, 6, dot); /* the record dot */
    ui_fb_fill_rect(x + 23, y + 6, 6, 4, dot);
    for (int i = 0; i < 6; i++) { /* the play arrow */
        ui_fb_vline(x + 23 + i, y + 15 + i, 12 - 2 * i, arrow);
    }
}

void icon_trash(int x, int y, bool sel)
{
    /* A wicker basket with a crumpled page on its way in. */
    ui_color_t k = ink(sel, UI_BLACK), page = ink(sel, UI_BLUE);
    ui_fb_rect(x + 12, y + 2, 8, 7, page);
    ui_fb_line(x + 13, y + 7, x + 18, y + 3, page);
    ui_fb_fill_rect(x + 4, y + 11, 24, 2, k); /* the rim */
    for (int i = 0; i < 16; i++) {            /* sides that lean in */
        int in = i / 5;
        ui_fb_fill_rect(x + 6 + in, y + 13 + i, 2, 1, k);
        ui_fb_fill_rect(x + 24 - in, y + 13 + i, 2, 1, k);
    }
    ui_fb_fill_rect(x + 9, y + 28, 14, 2, k);
    for (int i = 0; i < 3; i++) {
        ui_fb_vline(x + 11 + i * 4 + (i == 2), y + 15, 11, k);
    }
}

void icon_terminal(int x, int y, bool sel)
{
    /* A small screen with a prompt and a cursor. */
    ui_color_t k = ink(sel, UI_BLACK), scr = ink(sel, UI_BLACK), txt = paper(sel);
    ui_fb_rect(x + 2, y + 5, 28, 22, k);
    ui_fb_fill_rect(x + 4, y + 7, 24, 18, scr);
    ui_fb_line(x + 7, y + 11, x + 11, y + 15, txt); /* > */
    ui_fb_line(x + 11, y + 15, x + 7, y + 19, txt);
    ui_fb_fill_rect(x + 14, y + 18, 6, 2, txt); /* _ */
    ui_fb_fill_rect(x + 13, y + 28, 6, 2, k);   /* stand */
}

void icon_settings(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK);
    const ui_color_t knob[3] = {ink(sel, UI_RED), ink(sel, UI_GREEN), ink(sel, UI_BLUE)};
    const int pos[3] = {10, 21, 15};
    for (int i = 0; i < 3; i++) {
        int ty = y + 8 + i * 8;
        ui_fb_fill_rect(x + 4, ty, 24, 2, k);
        ui_fb_fill_rect(x + pos[i] - 2, ty - 3, 5, 8, knob[i]);
    }
}

void icon_gallery(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK);
    ui_fb_rect(x + 3, y + 14, 13, 13, k);
    ui_fill_circle(x + 21, y + 11, 7, ink(sel, UI_CYAN));
    ui_fb_line(x + 14, y + 29, x + 21, y + 17, ink(sel, UI_GREEN));
    ui_fb_line(x + 21, y + 17, x + 28, y + 29, ink(sel, UI_GREEN));
    ui_fb_hline(x + 14, y + 29, 15, ink(sel, UI_GREEN));
}

void icon_generic(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK);
    ui_draw_round_rect(ui_rect(x + 4, y + 4, 24, 24), 3, k);
    ui_draw_round_rect(ui_rect(x + 5, y + 5, 22, 22), 3, k);
    ui_text_draw(&ui_font_bold, x + 13, y + 9, "?", k);
}

void icon_phone(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), blue = ink(sel, UI_BLUE), p = paper(sel);
    ui_fill_round_rect(ui_rect(x + 9, y + 2, 15, 28), 3, k);
    ui_fb_fill_rect(x + 11, y + 6, 11, 17, blue == k ? p : blue);
    ui_fb_hline(x + 14, y + 4, 5, p);
    ui_fill_circle(x + 16, y + 26, 1, p);
    /* a message bubble on the screen */
    ui_fb_fill_rect(x + 13, y + 9, 7, 4, p);
    ui_fb_set_pixel(x + 14, y + 13, p);
}

void icon_security(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel);
    /* Shackle: two posts and a rounded top. */
    ui_fb_fill_rect(x + 9, y + 9, 3, 7, k);
    ui_fb_fill_rect(x + 20, y + 9, 3, 7, k);
    ui_fb_fill_rect(x + 12, y + 3, 8, 3, k);
    ui_fb_fill_rect(x + 10, y + 5, 3, 4, k);
    ui_fb_fill_rect(x + 19, y + 5, 3, 4, k);
    /* Body and keyhole. */
    ui_fill_round_rect(ui_rect(x + 5, y + 15, 22, 15), 2,
                       ink(sel, UI_RED) == p ? k : ink(sel, UI_RED));
    ui_fill_circle(x + 16, y + 21, 2, p);
    ui_fb_fill_rect(x + 15, y + 22, 3, 5, p);
}

void icon_sketch(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel);
    /* A sheet with a scribble, and a pencil lying across its corner. */
    ui_fb_fill_rect(x + 2, y + 6, 22, 24, p);
    ui_fb_rect(x + 2, y + 6, 22, 24, k);
    ui_color_t sq = ink(sel, UI_BLUE);
    ui_fb_line(x + 5, y + 25, x + 8, y + 18, sq);
    ui_fb_line(x + 8, y + 18, x + 11, y + 24, sq);
    ui_fb_line(x + 11, y + 24, x + 14, y + 19, sq);
    /* Body: a band 5 pixels across along the down-left diagonal, outlined. */
    ui_color_t body = ink(sel, UI_YELLOW) == k ? p : ink(sel, UI_YELLOW);
    for (int pass = 0; pass < 2; pass++) {
        for (int t = 0; t <= 9; t++) {
            int cx = x + 28 - t, cy = y + 2 + t;
            for (int d = -2; d <= 2; d++) {
                bool edge = d == -2 || d == 2;
                if (edge == (pass == 1)) {
                    ui_fb_set_pixel(cx + d, cy + d, edge ? k : body);
                    ui_fb_set_pixel(cx + d, cy + d + 1, edge ? k : body);
                }
            }
        }
    }
    ui_fb_line(x + 26, y + 0, x + 30, y + 4, k); /* the end */
    /* Sharpened tip, to a point on the scribble's end. */
    ui_fb_line(x + 17, y + 9, x + 15, y + 15, k);
    ui_fb_line(x + 21, y + 14, x + 15, y + 15, k);
    ui_fb_line(x + 18, y + 11, x + 16, y + 14, k);
    ui_fb_line(x + 19, y + 12, x + 16, y + 14, k);
}

void icon_worldclock(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), g = ink(sel, UI_BLUE);
    /* A globe: round outline, equator and two lines of latitude, curved meridians. */
    int cx = x + 16, cy = y + 16, r = 12;
    ui_fb_hline(cx - r + 1, cy, 2 * r - 1, g);
    ui_fb_vline(cx, cy - r + 1, 2 * r - 1, g);
    for (int dy = -r + 1; dy < r; dy++) {
        /* Half-width of the outline and of a meridian ellipse (half as wide) at this row. */
        int w = 0, m = 0;
        while ((w + 1) * (w + 1) + dy * dy <= r * r) {
            w++;
        }
        while (4 * (m + 1) * (m + 1) + dy * dy <= r * r) {
            m++;
        }
        if (dy == -6 || dy == 6) {
            ui_fb_hline(cx - w + 1, cy + dy, 2 * w - 1, g);
        }
        ui_fb_set_pixel(cx - m, cy + dy, g);
        ui_fb_set_pixel(cx + m, cy + dy, g);
    }
    for (int a = 0; a < 2; a++) { /* the outline, drawn last, both ways for no gaps */
        for (int t = -r; t <= r; t++) {
            int w = 0;
            while ((w + 1) * (w + 1) + t * t <= r * r) {
                w++;
            }
            if (a == 0) {
                ui_fb_set_pixel(cx - w, cy + t, k);
                ui_fb_set_pixel(cx + w, cy + t, k);
            } else {
                ui_fb_set_pixel(cx + t, cy - w, k);
                ui_fb_set_pixel(cx + t, cy + w, k);
            }
        }
    }
}

void icon_expense(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel);
    /* A receipt with a torn bottom edge, and a coin on it. */
    ui_fb_fill_rect(x + 6, y + 3, 16, 24, p);
    ui_fb_hline(x + 6, y + 3, 16, k);
    ui_fb_vline(x + 6, y + 3, 24, k);
    ui_fb_vline(x + 21, y + 3, 24, k);
    for (int i = 0; i < 15; i++) { /* zigzag */
        ui_fb_set_pixel(x + 6 + i, y + 27 + (i % 4 < 2 ? i % 2 : 1 - i % 2), k);
    }
    for (int r = 0; r < 4; r++) {
        ui_fb_hline(x + 9, y + 7 + r * 4, r == 3 ? 6 : 10, k);
    }
    ui_color_t gold = ink(sel, UI_YELLOW) == p ? k : ink(sel, UI_YELLOW);
    int cx = x + 22, cy = y + 22;
    for (int dy = -6; dy <= 6; dy++) {
        for (int dx = -6; dx <= 6; dx++) {
            int d = dx * dx + dy * dy;
            if (d <= 36) {
                ui_fb_set_pixel(cx + dx, cy + dy, d > 25 ? k : (gold == k ? p : gold));
            }
        }
    }
    for (int dy = -3; dy <= 3; dy++) { /* an inner ring */
        for (int dx = -3; dx <= 3; dx++) {
            int d = dx * dx + dy * dy;
            if (d > 4 && d <= 10) {
                ui_fb_set_pixel(cx + dx, cy + dy, k);
            }
        }
    }
}

void icon_reader(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), m = ink(sel, UI_RED);
    /* An open book with lines of text and a ribbon. */
    ui_fb_fill_rect(x + 3, y + 7, 26, 19, p);
    for (int i = 0; i < 2; i++) { /* the pages' top edges curve up to the spine */
        ui_fb_hline(x + 3, y + 8 - i, 6, k);
        ui_fb_hline(x + 23, y + 8 - i, 6, k);
    }
    ui_fb_hline(x + 9, y + 6, 6, k);
    ui_fb_hline(x + 17, y + 6, 6, k);
    ui_fb_set_pixel(x + 15, y + 7, k);
    ui_fb_set_pixel(x + 16, y + 7, k);
    ui_fb_vline(x + 3, y + 8, 18, k);
    ui_fb_vline(x + 28, y + 8, 18, k);
    ui_fb_vline(x + 15, y + 8, 18, k);
    ui_fb_vline(x + 16, y + 8, 18, k);
    ui_fb_hline(x + 3, y + 26, 26, k);
    for (int r = 0; r < 4; r++) { /* text */
        ui_fb_hline(x + 6, y + 11 + r * 3, 7, k);
        ui_fb_hline(x + 19, y + 11 + r * 3, r == 3 ? 4 : 7, k);
    }
    ui_fb_vline(x + 24, y + 6, 24, m); /* ribbon */
    ui_fb_vline(x + 25, y + 6, 23, m);
    ui_fb_set_pixel(x + 24, y + 29, p);
}

void icon_air(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), r = ink(sel, UI_RED), b = ink(sel, UI_BLUE);
    /* A thermometer (tube, bulb, the column, three ticks). */
    int tx = x + 7;
    ui_fb_vline(tx, y + 4, 18, k);           /* tube sides */
    ui_fb_vline(tx + 5, y + 4, 18, k);
    ui_fb_hline(tx + 1, y + 3, 4, k);        /* rounded top */
    ui_fill_circle(tx + 2, y + 25, 5, k);    /* bulb outline */
    ui_fill_circle(tx + 2, y + 25, 3, r);
    ui_fb_fill_rect(tx + 2, y + 10, 2, 14, r); /* the column */
    for (int i = 0; i < 3; i++) {
        ui_fb_hline(tx + 7, y + 7 + i * 5, 3, k); /* ticks */
    }
    /* Air: three wavy lines beside it. */
    static const int8_t wave[12] = {0, 0, -1, -1, -1, 0, 0, 0, 1, 1, 1, 0};
    for (int row = 0; row < 3; row++) {
        for (int i = 0; i < 12; i++) {
            ui_fb_set_pixel(x + 18 + i, y + 9 + row * 6 + wave[(i + row * 3) % 12], b);
            ui_fb_set_pixel(x + 18 + i, y + 10 + row * 6 + wave[(i + row * 3) % 12], b);
        }
    }
}

void icon_camera(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), b = ink(sel, UI_BLUE);
    /* A camera body with a raised top, a lens and a small window. */
    ui_fb_fill_rect(x + 3, y + 10, 26, 17, p);
    ui_fb_rect(x + 3, y + 10, 26, 17, k);
    ui_fb_rect(x + 11, y + 6, 10, 5, k); /* the top, around the viewfinder */
    ui_fb_fill_rect(x + 5, y + 8, 4, 2, k); /* the shutter button */
    ui_fill_circle(x + 16, y + 18, 6, k);
    ui_fill_circle(x + 16, y + 18, 4, ui_theme_is_color() && !sel ? b : p);
    ui_fill_circle(x + 16, y + 18, 2, k);
    ui_fb_set_pixel(x + 15, y + 16, p); /* a glint */
    ui_fb_fill_rect(x + 24, y + 12, 3, 2, k); /* the window */
}

void icon_gps(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), r = ink(sel, UI_RED), g = ink(sel, UI_GREEN);
    /* A folded map with a route across it, and a pin standing on it. */
    ui_fb_line(x + 2, y + 20, x + 11, y + 17, k);
    ui_fb_line(x + 11, y + 17, x + 20, y + 20, k);
    ui_fb_line(x + 20, y + 20, x + 29, y + 17, k);
    ui_fb_line(x + 2, y + 29, x + 11, y + 26, k);
    ui_fb_line(x + 11, y + 26, x + 20, y + 29, k);
    ui_fb_line(x + 20, y + 29, x + 29, y + 26, k);
    ui_fb_vline(x + 2, y + 20, 10, k);
    ui_fb_vline(x + 11, y + 17, 10, k);
    ui_fb_vline(x + 20, y + 20, 10, k);
    ui_fb_vline(x + 29, y + 17, 10, k);
    for (int i = 0; i < 4; i++) { /* the route, dotted */
        ui_fb_set_pixel(x + 5 + i * 3, y + 25 - (i & 1), g);
        ui_fb_set_pixel(x + 6 + i * 3, y + 25 - (i & 1), g);
    }
    /* The pin: a round head with a hole, narrowing to its point on the map. */
    ui_fill_circle(x + 21, y + 8, 6, k);
    ui_fill_circle(x + 21, y + 8, 5, ui_theme_is_color() && !sel ? r : k);
    for (int i = 0; i < 9; i++) {
        int half = 4 - i / 2;
        ui_fb_hline(x + 21 - half, y + 13 + i, 2 * half + 1, k);
    }
    ui_fill_circle(x + 21, y + 8, 2, p);
}

void icon_voice(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), r = ink(sel, UI_RED);
    /* A microphone on a stand, with sound waves beside it. */
    ui_fill_circle(x + 14, y + 7, 5, k); /* the head's round top */
    ui_fb_fill_rect(x + 9, y + 7, 11, 10, k);
    ui_fill_circle(x + 14, y + 16, 5, k); /* and its round bottom */
    ui_fb_fill_rect(x + 11, y + 6, 7, 11, ui_theme_is_color() && !sel ? r : p);
    for (int i = 0; i < 3; i++) { /* the grille */
        ui_fb_hline(x + 11, y + 8 + i * 3, 7, k);
    }
    /* The holder: a U around the head, then the stand and its foot. */
    ui_fb_vline(x + 6, y + 13, 5, k);
    ui_fb_vline(x + 22, y + 13, 5, k);
    ui_fb_line(x + 6, y + 18, x + 10, y + 22, k);
    ui_fb_line(x + 22, y + 18, x + 18, y + 22, k);
    ui_fb_hline(x + 10, y + 23, 9, k);
    ui_fb_fill_rect(x + 13, y + 23, 3, 5, k);
    ui_fb_fill_rect(x + 8, y + 28, 13, 2, k);
    /* Waves */
    ui_fb_vline(x + 26, y + 9, 6, k);
    ui_fb_set_pixel(x + 25, y + 8, k);
    ui_fb_set_pixel(x + 25, y + 15, k);
    ui_fb_vline(x + 29, y + 7, 10, k);
    ui_fb_set_pixel(x + 28, y + 6, k);
    ui_fb_set_pixel(x + 28, y + 17, k);
}

void icon_photos(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), g = ink(sel, UI_GREEN), s = ink(sel, UI_YELLOW);
    /* Two prints, one behind the other; on the front one, hills and a sun. */
    ui_fb_fill_rect(x + 8, y + 4, 21, 17, p);
    ui_fb_rect(x + 8, y + 4, 21, 17, k);
    ui_fb_fill_rect(x + 3, y + 10, 21, 18, p);
    ui_fb_rect(x + 3, y + 10, 21, 18, k);
    ui_fb_rect(x + 5, y + 12, 17, 12, k); /* the picture's edge, a white border around it */
    for (int i = 0; i < 6; i++) {         /* hills */
        ui_fb_line(x + 6, y + 22 - i / 2, x + 11, y + 17 + i / 3, g);
        ui_fb_line(x + 11, y + 17 + i / 3, x + 15, y + 21 - i / 3, g);
        ui_fb_line(x + 15, y + 21 - i / 3, x + 18, y + 18 + i / 3, g);
        ui_fb_line(x + 18, y + 18 + i / 3, x + 21, y + 21, g);
    }
    ui_fb_hline(x + 6, y + 23, 16, g);
    ui_fill_circle(x + 18, y + 15, 1, s == p ? k : s);
}

void icon_thermal(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), r = ink(sel, UI_RED), b = ink(sel, UI_BLUE);
    bool col = ui_theme_is_color() && !sel;
    /* A thermometer beside a little picture with a hot spot in it. */
    ui_fb_fill_rect(x + 2, y + 6, 18, 14, p);
    ui_fb_rect(x + 2, y + 6, 18, 14, k);
    ui_fb_fill_rect(x + 3, y + 7, 16, 12, col ? b : p);
    if (!col) {
        ui_fb_fill_dither(x + 3, y + 7, 16, 12, k);
    }
    ui_fill_circle(x + 11, y + 13, 4, col ? r : p);
    ui_fill_circle(x + 11, y + 13, 1, col ? UI_YELLOW : k);
    /* The thermometer: a tube and a bulb */
    ui_fb_rect(x + 24, y + 4, 5, 18, k);
    ui_fb_fill_rect(x + 25, y + 5, 3, 16, p);
    ui_fill_circle(x + 26, y + 24, 4, k);
    ui_fill_circle(x + 26, y + 24, 2, col ? r : p);
    ui_fb_fill_rect(x + 26, y + 10, 1, 13, col ? r : k);
    for (int t = 0; t < 3; t++) { /* marks */
        ui_fb_hline(x + 29, y + 7 + t * 4, 2, k);
    }
}

void icon_weather(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), sun = ink(sel, UI_YELLOW);
    bool color = ui_theme_is_color() && !sel;
    /* A sun behind a cloud. Rays, then the sun's disc. */
    static const int8_t rays[8][4] = {{11, 1, 11, 4},  {11, 18, 11, 21}, {1, 11, 4, 11},
                                      {18, 11, 21, 11}, {4, 4, 6, 6},    {16, 4, 18, 6},
                                      {4, 18, 6, 16},  {16, 16, 18, 18}};
    for (int i = 0; i < 8; i++) {
        ui_fb_line(x + rays[i][0], y + rays[i][1], x + rays[i][2], y + rays[i][3], k);
    }
    ui_fill_circle(x + 11, y + 11, 6, k);
    ui_fill_circle(x + 11, y + 11, 5, color ? sun : p);
    /* The cloud: three bumps on a flat base, outlined. */
    static const int8_t bump[3][3] = {{12, 22, 5}, {19, 17, 7}, {25, 22, 5}};
    for (int i = 0; i < 3; i++) {
        ui_fill_circle(x + bump[i][0], y + bump[i][1], bump[i][2] + 1, k);
    }
    ui_fb_fill_rect(x + 8, y + 22, 22, 6, k);
    for (int i = 0; i < 3; i++) {
        ui_fill_circle(x + bump[i][0], y + bump[i][1], bump[i][2], p);
    }
    ui_fb_fill_rect(x + 9, y + 22, 20, 5, p);
}

void icon_files(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), y2 = ink(sel, UI_YELLOW);
    bool col = ui_theme_is_color() && !sel;
    /* An open folder with two pages standing in it. */
    ui_fb_fill_rect(x + 3, y + 8, 12, 4, p); /* the back's tab */
    ui_fb_rect(x + 3, y + 8, 12, 4, k);
    ui_fb_fill_rect(x + 3, y + 11, 27, 17, col ? y2 : p);
    ui_fb_rect(x + 3, y + 11, 27, 17, k);
    for (int i = 0; i < 2; i++) { /* pages */
        int px = x + 8 + i * 7, py = y + 5 + i * 3;
        ui_fb_fill_rect(px, py, 14, 14, p);
        ui_fb_rect(px, py, 14, 14, k);
        for (int l = 0; l < 3; l++) {
            ui_fb_hline(px + 3, py + 3 + l * 3, 8, k);
        }
    }
    /* the front flap, leaning out */
    for (int r = 0; r < 12; r++) {
        int inset = r / 4;
        ui_fb_hline(x + 2 + inset, y + 16 + r, 29 - 2 * inset, col ? y2 : p);
    }
    ui_fb_line(x + 2, y + 16, x + 31, y + 16, k);
    ui_fb_line(x + 2, y + 16, x + 5, y + 27, k);
    ui_fb_line(x + 31, y + 16, x + 28, y + 27, k);
    ui_fb_hline(x + 5, y + 27, 24, k);
}

void icon_transfer(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), c = ink(sel, UI_BLUE), g = ink(sel, UI_GREEN);
    /* A computer's screen at the top right, a memory card at the bottom left, and two arrows
     * between them, one each way. */
    ui_fb_fill_rect(x + 15, y + 3, 16, 12, p); /* the screen */
    ui_fb_rect(x + 15, y + 3, 16, 12, k);
    ui_fb_fill_rect(x + 17, y + 5, 12, 8, c);
    ui_fb_fill_rect(x + 22, y + 15, 2, 2, k); /* its stand */
    ui_fb_hline(x + 19, y + 17, 8, k);
    /* the card: a cut corner, its contacts */
    for (int r = 0; r < 14; r++) {
        int cut = r < 3 ? 3 - r : 0;
        ui_fb_hline(x + 3 + cut, y + 16 + r, 11 - cut, p);
    }
    ui_fb_line(x + 6, y + 16, x + 13, y + 16, k);
    ui_fb_line(x + 3, y + 19, x + 6, y + 16, k);
    ui_fb_vline(x + 3, y + 19, 11, k);
    ui_fb_vline(x + 13, y + 16, 14, k);
    ui_fb_hline(x + 3, y + 29, 11, k);
    for (int i = 0; i < 3; i++)
        ui_fb_vline(x + 6 + i * 2, y + 18, 3, g);
    /* the arrows: up to the computer, down to the card */
    ui_fb_line(x + 6, y + 13, x + 12, y + 7, k);
    ui_fb_hline(x + 9, y + 7, 4, k);
    ui_fb_vline(x + 12, y + 7, 4, k);
    ui_fb_line(x + 20, y + 21, x + 26, y + 27, k);
    ui_fb_hline(x + 23, y + 27, 4, k);
    ui_fb_vline(x + 26, y + 24, 4, k);
}

void icon_store(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), c = ink(sel, UI_BLUE);
    bool col = ui_theme_is_color() && !sel;
    /* A shopping bag with a down arrow on it: apps to get. Handles first. */
    for (int i = 0; i < 2; i++) {
        int hx = x + 10 + i * 9;
        ui_fb_vline(hx, y + 4, 6, k);
        ui_fb_vline(hx + 4, y + 4, 6, k);
        ui_fb_hline(hx, y + 3, 5, k);
    }
    ui_fb_fill_rect(x + 5, y + 9, 23, 20, p);
    ui_fb_rect(x + 5, y + 9, 23, 20, k);
    /* the arrow */
    ui_color_t a = col ? c : k;
    ui_fb_fill_rect(x + 15, y + 12, 3, 8, a);
    for (int r = 0; r < 5; r++) {
        ui_fb_hline(x + 12 + r, y + 20 + r, 9 - 2 * r, a);
    }
}

void icon_flashlight(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), c = ink(sel, UI_YELLOW);
    bool col = ui_theme_is_color() && !sel;
    /* A torch lying on its side, its head at the right, and rays of light from it. */
    ui_fb_fill_rect(x + 2, y + 13, 14, 7, p);
    ui_fb_rect(x + 2, y + 13, 14, 7, k);
    ui_fb_fill_rect(x + 7, y + 15, 4, 3, k); /* the switch */
    for (int i = 0; i < 6; i++) { /* the head, widening */
        ui_fb_vline(x + 16 + i, y + 12 - i / 2, 9 + (i / 2) * 2, k);
    }
    ui_fb_vline(x + 22, y + 9, 15, col ? c : k); /* the glass */
    ui_color_t r = col ? c : k;
    ui_fb_line(x + 24, y + 16, x + 31, y + 16, r);
    ui_fb_line(x + 24, y + 12, x + 30, y + 6, r);
    ui_fb_line(x + 24, y + 20, x + 30, y + 26, r);
}

void icon_radio(int x, int y, bool sel)
{
    ui_color_t k = ink(sel, UI_BLACK), p = paper(sel), a = ink(sel, UI_RED);
    bool col = ui_theme_is_color() && !sel;
    /* A small portable radio: its antenna up at a slant, a speaker grille and a dial. */
    ui_fb_line(x + 20, y + 11, x + 28, y + 1, k);
    ui_fill_circle(x + 28, y + 1, 1, k);
    ui_fb_fill_rect(x + 2, y + 11, 28, 18, k);
    ui_fb_fill_rect(x + 3, y + 12, 26, 16, p);
    for (int r = 0; r < 4; r++) { /* the grille */
        for (int c = 0; c < 4; c++) {
            ui_fb_fill_rect(x + 5 + c * 3, y + 15 + r * 3, 2, 2, k);
        }
    }
    ui_fb_rect(x + 18, y + 14, 9, 5, k); /* the dial's window and its needle */
    ui_fb_vline(x + 22, y + 15, 3, col ? a : k);
    ui_fill_circle(x + 22, y + 24, 2, k); /* the tuning knob */
    ui_fb_hline(x + 4, y + 29, 4, k);    /* feet */
    ui_fb_hline(x + 24, y + 29, 4, k);
}
