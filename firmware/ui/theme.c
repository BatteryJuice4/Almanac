#include "ui/theme.h"

#include "os/evt.h"
#include "ui/fb.h"
#include "ui/font.h"

/* clang-format off */
const ui_theme_t ui_theme_mono = {
    .name = "mono",
    .panel_color = false,
    .role = {
        [UI_ROLE_FORM_BG]      = UI_WHITE,
        [UI_ROLE_TEXT]         = UI_BLACK,
        [UI_ROLE_FRAME]        = UI_BLACK,
        [UI_ROLE_ACCENT]       = UI_BLACK,
        [UI_ROLE_TITLE_BG]     = UI_BLACK,
        [UI_ROLE_TITLE_TEXT]   = UI_WHITE,
        [UI_ROLE_SELECT_BG]    = UI_BLACK,
        [UI_ROLE_SELECT_TEXT]  = UI_WHITE,
        [UI_ROLE_FIELD_LINE]   = UI_BLACK,
        [UI_ROLE_FIELD_TEXT]   = UI_BLACK,
        [UI_ROLE_CURSOR]       = UI_BLACK,
        [UI_ROLE_SCROLL_TRACK] = UI_BLACK,
        [UI_ROLE_SCROLL_THUMB] = UI_BLACK,
        [UI_ROLE_MENU_BG]      = UI_WHITE,
        [UI_ROLE_MENU_TEXT]    = UI_BLACK,
        [UI_ROLE_MENU_FRAME]   = UI_BLACK,
        [UI_ROLE_ALERT_FRAME]  = UI_BLACK,
        [UI_ROLE_ALERT_ICON]   = UI_BLACK,
        [UI_ROLE_SILK_BG]      = UI_WHITE,
        [UI_ROLE_SILK_INK]     = UI_BLACK,
        [UI_ROLE_INK]          = UI_BLACK,
    },
};

/*
 * The panel's colors are saturated and reflective, so the color theme stays mostly black
 * on white and uses color for structure: blue titles and frames, cyan selection.
 */
const ui_theme_t ui_theme_color = {
    .name = "color",
    .panel_color = true,
    .role = {
        [UI_ROLE_FORM_BG]      = UI_WHITE,
        [UI_ROLE_TEXT]         = UI_BLACK,
        [UI_ROLE_FRAME]        = UI_BLUE,
        [UI_ROLE_ACCENT]       = UI_RED,
        [UI_ROLE_TITLE_BG]     = UI_BLUE,
        [UI_ROLE_TITLE_TEXT]   = UI_WHITE,
        [UI_ROLE_SELECT_BG]    = UI_CYAN,
        [UI_ROLE_SELECT_TEXT]  = UI_BLACK,
        [UI_ROLE_FIELD_LINE]   = UI_BLUE,
        [UI_ROLE_FIELD_TEXT]   = UI_BLACK,
        [UI_ROLE_CURSOR]       = UI_RED,
        [UI_ROLE_SCROLL_TRACK] = UI_BLUE,
        [UI_ROLE_SCROLL_THUMB] = UI_BLUE,
        [UI_ROLE_MENU_BG]      = UI_WHITE,
        [UI_ROLE_MENU_TEXT]    = UI_BLACK,
        [UI_ROLE_MENU_FRAME]   = UI_BLUE,
        [UI_ROLE_ALERT_FRAME]  = UI_BLUE,
        [UI_ROLE_ALERT_ICON]   = UI_RED,
        [UI_ROLE_SILK_BG]      = UI_WHITE,
        [UI_ROLE_SILK_INK]     = UI_BLUE,
        [UI_ROLE_INK]          = UI_BLUE,
    },
};
/* clang-format on */

static const ui_theme_t *s_theme = &ui_theme_mono;

void ui_theme_set(const ui_theme_t *t)
{
    if (t && t->panel_color && !hal_lcd_info()->color) {
        t = &ui_theme_mono; /* a black-and-white panel */
    }
    if (!t || t == s_theme) {
        return;
    }
    s_theme = t;
    ui_set_color_mode(t->panel_color);
    evt_post_simple(EVT_REDRAW);
}

const ui_theme_t *ui_theme(void)
{
    return s_theme;
}

ui_color_t ui_role(ui_role_t r)
{
    return (unsigned)r < UI_ROLE_COUNT ? s_theme->role[r] : UI_BLACK;
}

void ui_theme_set_color(bool color)
{
    ui_theme_set(color ? &ui_theme_color : &ui_theme_mono);
}

bool ui_theme_is_color(void)
{
    return s_theme == &ui_theme_color;
}

static bool s_large;

void ui_text_set_large(bool large)
{
    if (large != s_large) {
        s_large = large;
        evt_post_simple(EVT_REDRAW);
    }
}

static bool s_bold, s_big, s_left;

void ui_comfort_set(bool bold, bool big, bool left)
{
    if (bold != s_bold || big != s_big || left != s_left) {
        s_bold = bold;
        s_big = big;
        s_left = left;
        evt_post_simple(EVT_REDRAW);
    }
}

bool ui_bold_text(void)
{
    return s_bold;
}

bool ui_big_taps(void)
{
    return s_big;
}

bool ui_left_handed(void)
{
    return s_left;
}

bool ui_text_large(void)
{
    return s_large;
}

const ui_font_t *ui_font_body(void)
{
    return s_large ? &ui_font_large : &ui_font_std;
}
