/*
 * draw.h — shared drawing helpers for widgets: rounded frames, arrows, check marks,
 * dotted lines, and the form title tab.
 */
#ifndef PDA_UI_DRAW_H
#define PDA_UI_DRAW_H

#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

static inline ui_rect_t ui_rect(int x, int y, int w, int h)
{
    ui_rect_t r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    return r;
}

/* Rounded rectangles; radius 0..4. */
void ui_draw_round_rect(ui_rect_t r, int radius, ui_color_t c);
void ui_fill_round_rect(ui_rect_t r, int radius, ui_color_t c);

/* Solid triangles `w` pixels wide (odd), (w + 1) / 2 rows tall, top-left at x,y. */
void ui_draw_arrow_down(int x, int y, int w, ui_color_t c);
void ui_draw_arrow_up(int x, int y, int w, ui_color_t c);
/* A bell, 8 x 9; crossed out (the line reaches a pixel around it) for Do Not Disturb. */
void ui_draw_bell(int x, int y, bool crossed, ui_color_t c, ui_color_t bg);
/* Points right (left): (w + 1) / 2 columns wide, w rows tall. */
void ui_draw_arrow_right(int x, int y, int w, ui_color_t c);
void ui_draw_arrow_left(int x, int y, int w, ui_color_t c);

/* 8x7 check mark, top-left at x,y. */
void ui_draw_check(int x, int y, ui_color_t c);

/* Every other pixel, phase-locked to the screen so adjacent lines match. */
void ui_draw_dotted_hline(int x, int y, int w, ui_color_t c);
void ui_draw_dotted_vline(int x, int y, int h, ui_color_t c);

/* Filled circle of radius r centered at cx,cy. */
void ui_fill_circle(int cx, int cy, int r, ui_color_t c);
/* Its 1-pixel outline. */
void ui_draw_circle(int cx, int cy, int r, ui_color_t c);

/* 1-pixel drop shadow along the right and bottom of r (menus, popups). */
void ui_draw_shadow(ui_rect_t r, ui_color_t c);

/* The letter of a weekday (0 Sunday) at the head of a calendar's column, in the user's
 * language; good until the next call. */
const char *ui_wday_letter(int wday);

/* Text centered in r (horizontally and by cap height). */
void ui_draw_text_centered(const ui_font_t *f, ui_rect_t r, const char *s, ui_color_t c);

/* s (translated) word-wrapped into r.w from r.y, one line every line height, each line
 * centered when `center`; lines below r.y + r.h are left out. Returns the lines drawn. */
int ui_draw_text_para(const ui_font_t *f, ui_rect_t r, const char *s, ui_color_t c, bool center);

/* Form title: a tab at the top-left with the title, and a rule across the screen. */
#define UI_TITLE_H 17
void ui_draw_title(const char *title);

#endif /* PDA_UI_DRAW_H */
