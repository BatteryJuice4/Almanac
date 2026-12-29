/*
 * fb.h — the palette framebuffer, 4 bits per pixel, sized for the panel at start-up
 * (hal_lcd_info(): 240x400 = 48,000 bytes on the 2.7" JDI, 240x320 on the 4.4" Sharp).
 *
 * Drawing marks rows dirty; ui_fb_flush() sends only the dirty rows to the panel, one
 * contiguous run at a time, which matches how the memory-in-pixel LCD is updated (whole
 * lines at a time, any subset of lines per transfer).
 *
 * Every primitive is clipped to the current clip rectangle (the whole screen by default).
 */
#ifndef PDA_UI_FB_H
#define PDA_UI_FB_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "ui/color.h"

/* Screen size in pixels (portrait): the panel's, fixed after ui_fb_init(). */
int ui_fb_width(void);
int ui_fb_height(void);

/*
 * Screen regions (portrait): the app area on top (full width, y 0 .. ui_app_height() - 1),
 * the OS-drawn input area (silkscreen: soft buttons and writing area) below it. Worked
 * out in ui_fb_init() from the panel's size and pixel pitch (docs/display.md): the app
 * area is square when that leaves a silkscreen 18-30 mm tall. 240 x 240 on both the
 * 2.7" JDI and the 4.4" Sharp.
 */
int ui_app_height(void);
int ui_app_height_for(int w, int h, int pitch_um); /* the rule, for any panel */
static inline int ui_app_width(void)
{
    return ui_fb_width();
}
static inline int ui_silk_y(void)
{
    return ui_app_height();
}
static inline int ui_silk_height(void)
{
    return ui_fb_height() - ui_app_height();
}
/*
 * A phone (hal_keypad(): keys, no pen) has no writing area. Below its app area is the soft keys'
 * line, and its status line is at the top of the panel, above the app area: in the coordinates
 * used here that is the last UI_STATUS_H rows, so row 0 is the app area's first on every device.
 */
#define UI_STATUS_H 16
#define UI_SOFT_H   20
static inline int ui_status_y(void)
{
    return ui_fb_height() - UI_STATUS_H;
}
/* Forms are designed for this app area; anchors (form.h) fit them to the real one. */
#define UI_DESIGN_W 240
#define UI_DESIGN_H 240
/* Bounds for buffers sized at build time (the save-behind area). */
#define UI_APP_MAX_H HAL_LCD_MAX_HEIGHT

typedef struct {
    int16_t x, y, w, h;
} ui_rect_t;

static inline bool ui_rect_contains(const ui_rect_t *r, int x, int y)
{
    return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

/* Intersection of a and b; w/h are 0 if they do not overlap. */
ui_rect_t ui_rect_intersect(ui_rect_t a, ui_rect_t b);

void ui_fb_init(void);
/* Draws on px (w x h, 4 bits a pixel, w even) until ui_fb_target(NULL, 0, 0): a phone's lid
 * screen. Nothing is sent to the panel meanwhile. */
void ui_fb_target(uint8_t *px, int w, int h);
/* Called before each flush (a phone's status line and soft keys); NULL: nothing. */
void ui_fb_set_before_flush(void (*fn)(void));
/* The phone's pointer, its tip at x, y, drawn over everything; x -1: none. */
void ui_fb_set_pointer(int x, int y);
const uint8_t *ui_fb_pixels(void);

void ui_fb_set_pixel(int x, int y, ui_color_t c);
/* w pixels from (x, y) on, one color each: for pictures worked out pixel by pixel. */
void ui_fb_pixels_row(int x, int y, int w, const uint8_t *colors);
ui_color_t ui_fb_get_pixel(int x, int y);
void ui_fb_fill_rect(int x, int y, int w, int h, ui_color_t c);
/* Every pixel of the screen c -> 7 - c (black and white swapped), ignoring the clip. */
void ui_fb_invert(void);
void ui_fb_hline(int x, int y, int w, ui_color_t c);
void ui_fb_vline(int x, int y, int h, ui_color_t c);
void ui_fb_rect(int x, int y, int w, int h, ui_color_t c); /* 1-pixel outline */
void ui_fb_line(int x0, int y0, int x1, int y1, ui_color_t c);
void ui_fb_clear(ui_color_t c);

/* 50% checkerboard of `c` over the rectangle (the classic "gray" on a 1-bit screen). */
void ui_fb_fill_dither(int x, int y, int w, int h, ui_color_t c);

/*
 * Draw a 1-bit bitmap: set bits are drawn in `fg`, clear bits are left untouched.
 * Rows are `stride` bytes long, most significant bit first.
 */
void ui_fb_bitmap(int x, int y, const uint8_t *bits, int w, int h, int stride, ui_color_t fg);

/* Clipping. NULL restores the whole screen. The rectangle is intersected with the screen. */
void ui_fb_set_clip(const ui_rect_t *r);
ui_rect_t ui_fb_get_clip(void);

/* Dirty tracking (per row). */
void ui_fb_mark_dirty(int y0, int y1); /* inclusive */
void ui_fb_mark_all_dirty(void);
bool ui_fb_is_dirty(void);

/* Send dirty rows to the display, one hal_lcd_flush() per contiguous run. */
void ui_fb_flush(void);
/* Whether row y changed since the last flush. */
bool ui_fb_row_dirty(int y);
/* Called by ui_fb_flush before it sends anything: something drawn over every screen (the
 * toast, ui/toast.h) draws itself again if its rows changed. One at a time; NULL: none. */
void ui_fb_set_overlay(void (*fn)(void));
/* A second one, under it: the simulator's game tools (os/game.c), drawn only when turned on. */
void ui_fb_set_tools_overlay(void (*fn)(void));
/* A third, over both: the volume bar (ui/volbar.h). */
void ui_fb_set_vol_overlay(void (*fn)(void));
/* The same, but left for later while more events wait (`more`: evt_pending()), so that a
 * pen's points are not held up by a slow display; never for longer than FLUSH_LATEST_MS. */
#define FLUSH_LATEST_MS 60
void ui_fb_flush_soon(bool more);

/*
 * Save-behind for modal UI (menus, alerts, popup lists): copies whole rows y0..y1 so they
 * can be put back when the modal closes, the newest first (a menu over a dialog). Up to
 * ui_app_height() rows each, four deep while the HAL's area has room. Returns false if there
 * is none or the range is too big; the caller then repaints instead.
 */
bool ui_fb_save_rows(int y0, int y1);
void ui_fb_restore_rows(void);
void ui_fb_peek_rows(void); /* put the newest saved rows back but keep them */

/* Color mode (user setting). Switching repaints the whole panel. */
void ui_set_color_mode(bool color);
bool ui_color_mode(void);

#endif /* PDA_UI_FB_H */
