#include "ui/silk.h"

#include <stddef.h>

#include "ui/draw.h"

#define BTN_Y   245
#define BTN_H   28
#define BTN_W   54
#define BTN_GAP 4
#define ICON    14

typedef struct {
    evt_key_t key;
    const char *label;
} silk_button_t;

static const silk_button_t s_buttons[4] = {
    {KEY_HOME, "Home"},
    {KEY_MENU, "Menu"},
    {KEY_CALC, "Calc"},
    {KEY_FIND, "Find"},
};

static int s_pressed = -1; /* button index held by the pen */
static int s_down = -1;    /* button the pen went down on */

static ui_rect_t button_rect(int i)
{
    return ui_rect(4 + i * (BTN_W + BTN_GAP), BTN_Y, BTN_W, BTN_H);
}

/* 14x14 soft-button icons, original line art. */
static void icon_home(int x, int y, ui_color_t c)
{
    ui_fb_line(x, y + 6, x + 6, y, c);
    ui_fb_line(x + 7, y, x + 13, y + 6, c);
    ui_fb_rect(x + 2, y + 6, 10, 8, c);
    ui_fb_fill_rect(x + 6, y + 9, 2, 5, c);
}

static void icon_menu(int x, int y, ui_color_t c)
{
    ui_fb_fill_rect(x, y, 14, 3, c);
    ui_fb_rect(x + 2, y + 3, 10, 11, c);
    for (int i = 0; i < 3; i++) {
        ui_fb_hline(x + 4, y + 6 + i * 3, 6, c);
    }
}

static void icon_calc(int x, int y, ui_color_t c)
{
    ui_fb_rect(x + 1, y, 12, 14, c);
    ui_fb_rect(x + 3, y + 2, 8, 3, c);
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) {
            ui_fb_fill_rect(x + 3 + k * 3, y + 6 + r * 2 + r, 2, 2, c);
        }
    }
}

static void icon_find(int x, int y, ui_color_t c, ui_color_t bg)
{
    ui_fill_circle(x + 5, y + 5, 5, c);
    ui_fill_circle(x + 5, y + 5, 3, bg);
    for (int i = 0; i < 2; i++) {
        ui_fb_line(x + 9 + i, y + 9, x + 13, y + 13 - i, c);
    }
}

static void draw_button(int i, bool pressed)
{
    ui_rect_t r = button_rect(i);
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SILK_INK : UI_ROLE_SILK_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SILK_BG : UI_ROLE_SILK_INK);
    ui_fill_round_rect(r, 3, bg);
    ui_draw_round_rect(r, 3, ui_role(UI_ROLE_SILK_INK));
    int ix = r.x + 7, iy = r.y + (r.h - ICON) / 2;
    switch (s_buttons[i].key) {
    case KEY_HOME:
        icon_home(ix, iy, fg);
        break;
    case KEY_MENU:
        icon_menu(ix, iy, fg);
        break;
    case KEY_CALC:
        icon_calc(ix, iy, fg);
        break;
    default:
        icon_find(ix, iy, fg, bg);
        break;
    }
    const ui_font_t *f = &ui_font_small;
    ui_text_draw(f, ix + ICON + 5, ui_text_center_y(f, r.y, r.h), s_buttons[i].label, fg);
}

void ui_silk_draw(void)
{
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK);
    ui_fb_fill_rect(0, UI_SILKSCREEN_Y, UI_FB_WIDTH, UI_SILKSCREEN_HEIGHT,
                    ui_role(UI_ROLE_SILK_BG));
    ui_fb_hline(0, UI_SILKSCREEN_Y, UI_FB_WIDTH, ink);
    for (int i = 0; i < 4; i++) {
        draw_button(i, i == s_pressed);
    }

    /* Writing area with the letters/numbers divider and its tick marks. */
    ui_rect_t wa = {UI_SILK_WRITE_X, UI_SILK_WRITE_Y, UI_SILK_WRITE_W, UI_SILK_WRITE_H};
    ui_draw_round_rect(wa, 4, ink);
    int dx = UI_SILK_DIVIDER_X;
    ui_draw_dotted_vline(dx, wa.y + 8, wa.h - 16, ink);
    ui_draw_arrow_down(dx - 3, wa.y + 1, 7, ink);
    ui_draw_arrow_up(dx - 3, wa.y + wa.h - 5, 7, ink);
    const ui_font_t *f = &ui_font_small;
    int ly = wa.y + wa.h - f->line_height - 2;
    ui_text_draw(f, wa.x + 6, ly, "abc", ink);
    ui_text_draw(f, wa.x + wa.w - 6 - ui_text_width(f, "123"), ly, "123", ink);
    ui_fb_set_clip(&old);
}

static int button_at(int x, int y)
{
    for (int i = 0; i < 4; i++) {
        ui_rect_t r = button_rect(i);
        if (ui_rect_contains(&r, x, y)) {
            return i;
        }
    }
    return -1;
}

void ui_silk_pen(const evt_t *e)
{
    int b = button_at(e->pen.x, e->pen.y);
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_down = b;
        s_pressed = b;
        if (b >= 0) {
            draw_button(b, true);
        }
        break;
    case EVT_PEN_MOVE:
        if (s_down >= 0) {
            int p = b == s_down ? b : -1;
            if (p != s_pressed) {
                s_pressed = p;
                draw_button(s_down, p >= 0);
            }
        }
        break;
    case EVT_PEN_UP:
        if (s_down >= 0) {
            s_pressed = -1;
            draw_button(s_down, false);
            if (b == s_down) {
                evt_post_key(EVT_KEY_DOWN, s_buttons[b].key);
                evt_post_key(EVT_KEY_UP, s_buttons[b].key);
            }
        }
        s_down = -1;
        break;
    default:
        break;
    }
}
