/*
 * fb.h — 240x400 palette framebuffer (4 bits per pixel, 48,000 bytes).
 *
 * Drawing marks rows dirty; ui_fb_flush() sends only the dirty rows to the panel, which
 * matches how the memory-in-pixel LCD is updated (whole lines at a time).
 */
#ifndef PDA_UI_FB_H
#define PDA_UI_FB_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "ui/color.h"

#define UI_FB_WIDTH  HAL_LCD_WIDTH
#define UI_FB_HEIGHT HAL_LCD_HEIGHT
#define UI_FB_BYTES  (UI_FB_WIDTH * UI_FB_HEIGHT / 2)

/* Screen regions (portrait). */
#define UI_APP_AREA_H        240 /* y 0..239: app area */
#define UI_SILKSCREEN_Y      240 /* y 240..399: silkscreen / input area */
#define UI_SILKSCREEN_HEIGHT 160

void ui_fb_init(void);
const uint8_t *ui_fb_pixels(void);

void ui_fb_set_pixel(int x, int y, ui_color_t c);
ui_color_t ui_fb_get_pixel(int x, int y);
void ui_fb_fill_rect(int x, int y, int w, int h, ui_color_t c);
void ui_fb_hline(int x, int y, int w, ui_color_t c);
void ui_fb_vline(int x, int y, int h, ui_color_t c);
void ui_fb_rect(int x, int y, int w, int h, ui_color_t c); /* 1-pixel outline */
void ui_fb_line(int x0, int y0, int x1, int y1, ui_color_t c);
void ui_fb_clear(ui_color_t c);

/* Dirty tracking. */
void ui_fb_mark_dirty(int y0, int y1);
void ui_fb_mark_all_dirty(void);
bool ui_fb_is_dirty(void);

/* Send dirty rows to the display (no-op without a display). */
void ui_fb_flush(void);

/* Color mode (user setting). Switching repaints the whole panel. */
void ui_set_color_mode(bool color);
bool ui_color_mode(void);

#endif /* PDA_UI_FB_H */
