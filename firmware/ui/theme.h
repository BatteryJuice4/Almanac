/*
 * theme.h — color roles. UI code draws with roles, never raw colors.
 *
 * A theme maps every role to one of the 8 panel colors. The mono theme uses only black
 * and white and is the default, Palm-faithful look; the color theme is a user option.
 * Switching themes also switches the panel between mono and color mode and posts
 * EVT_REDRAW so the current screen repaints.
 */
#ifndef PDA_UI_THEME_H
#define PDA_UI_THEME_H

#include <stdbool.h>

#include "ui/color.h"
#include "ui/font.h"

typedef enum {
    UI_ROLE_FORM_BG,       /* form / app area background */
    UI_ROLE_TEXT,          /* body text, labels */
    UI_ROLE_FRAME,         /* widget outlines, separators */
    UI_ROLE_ACCENT,        /* small highlights: check marks, popup arrows */
    UI_ROLE_TITLE_BG,      /* form title tab */
    UI_ROLE_TITLE_TEXT,
    UI_ROLE_SELECT_BG,     /* pressed buttons, selected list rows, menu highlight */
    UI_ROLE_SELECT_TEXT,
    UI_ROLE_FIELD_LINE,    /* dotted underline of editable fields */
    UI_ROLE_FIELD_TEXT,
    UI_ROLE_CURSOR,        /* insertion point */
    UI_ROLE_SCROLL_TRACK,  /* scroll bar track (drawn dithered) */
    UI_ROLE_SCROLL_THUMB,
    UI_ROLE_MENU_BG,
    UI_ROLE_MENU_TEXT,
    UI_ROLE_MENU_FRAME,
    UI_ROLE_ALERT_FRAME,   /* modal dialog frame and title bar */
    UI_ROLE_ALERT_ICON,    /* warning / error icons */
    UI_ROLE_SILK_BG,       /* silkscreen area below the app area */
    UI_ROLE_SILK_INK,      /* silkscreen graphics and labels */
    UI_ROLE_INK,           /* pen ink (handwriting trail, sketches) */
    UI_ROLE_COUNT
} ui_role_t;

typedef struct {
    const char *name;
    bool panel_color; /* panel mode this theme needs */
    ui_color_t role[UI_ROLE_COUNT];
} ui_theme_t;

extern const ui_theme_t ui_theme_mono;
extern const ui_theme_t ui_theme_color;

/* Makes `t` current, sets the panel mode, and posts EVT_REDRAW if anything changed. */
void ui_theme_set(const ui_theme_t *t);
const ui_theme_t *ui_theme(void);

/* Shorthand: the color the current theme gives a role. */
ui_color_t ui_role(ui_role_t r);

/* Toggles between the mono and color themes (the user's "color display" setting). */
void ui_theme_set_color(bool color);
bool ui_theme_is_color(void);

/*
 * Larger text (Settings ▸ Large text): what people read, the text in multi-line fields,
 * text lists and the built-in apps' lists and pages, uses ui_font_large instead of
 * ui_font_std. Titles, buttons, menus and one-line fields keep their size: forms are laid
 * out around them. Changing it posts EVT_REDRAW.
 */
void ui_text_set_large(bool large);
bool ui_text_large(void);
const ui_font_t *ui_font_body(void); /* std, or large when the setting is on */

/*
 * Comfort (Settings ▸ Comfort, 2026-12-17). Each change posts EVT_REDRAW.
 * Bold text: ui_font_std draws with ui_font_bold's letters (ui/font.c; same sizes, a little
 * wider). Larger buttons: a tap just outside a button, check box, popup or arrow still works it
 * (ui/form.c's hit_widget), check boxes are drawn bigger. Left-handed: scroll bars at the left
 * of their lists and text views (ui_form_layout), the writing area's buttons swapped (ui/silk.c).
 */
void ui_comfort_set(bool bold, bool big, bool left);
bool ui_bold_text(void);
bool ui_big_taps(void);
bool ui_left_handed(void);

#endif /* PDA_UI_THEME_H */
