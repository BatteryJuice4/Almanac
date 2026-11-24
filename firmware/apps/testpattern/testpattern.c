/*
 * testpattern — Phase 0 display/input check.
 *
 * App area: color bars, 1- and 2-pixel checkerboards, a line fan, and a frame.
 * Silkscreen area: a 3x3 grid with one cell per hardware button; a held button fills
 * its cell. The pen draws ink (blue, shown black in mono) anywhere on screen.
 */
#include "apps/testpattern/testpattern.h"

#include "ui/fb.h"

static bool s_pen_down;
static int s_pen_x, s_pen_y;
static bool s_key_held[KEY_HW_COUNT];

/* Silkscreen button grid. */
#define GRID_X   8
#define GRID_Y   (UI_SILKSCREEN_Y + 8)
#define CELL_W   48
#define CELL_GAP 4
#define CELL_H   ((ui_silk_height() - 14 - 2 * CELL_GAP) / 3) /* 46 on the 2.7" panel */

static void cell_rect(evt_key_t k, int *x, int *y)
{
    int i = (int)k - 1; /* KEY_POWER .. KEY_RIGHT -> 0..8 */
    *x = GRID_X + (i % 3) * (CELL_W + CELL_GAP);
    *y = GRID_Y + (i / 3) * (CELL_H + CELL_GAP);
}

static void draw_cell(evt_key_t k)
{
    int x, y;
    cell_rect(k, &x, &y);
    ui_fb_fill_rect(x, y, CELL_W, CELL_H, s_key_held[k] ? UI_RED : UI_WHITE);
    ui_fb_rect(x, y, CELL_W, CELL_H, UI_BLACK);
    /* Small marker so cells are distinguishable without a font: k dots in the corner. */
    for (int d = 0; d < (int)k; d++) {
        ui_fb_fill_rect(x + 4 + d * 4, y + 4, 2, 2, s_key_held[k] ? UI_WHITE : UI_BLACK);
    }
}

static void draw_pattern(void)
{
    ui_fb_clear(UI_WHITE);

    /* Color bars (black..white in index order). */
    for (int i = 0; i < UI_COLOR_COUNT; i++) {
        ui_fb_fill_rect(i * 30, 0, 30, 40, (ui_color_t)i);
    }

    /* 1-pixel and 2-pixel checkerboards. */
    for (int y = 44; y < 84; y++) {
        for (int x = 4; x < 116; x++) {
            ui_fb_set_pixel(x, y, ((x ^ y) & 1) ? UI_BLACK : UI_WHITE);
        }
        for (int x = 124; x < 236; x++) {
            ui_fb_set_pixel(x, y, (((x >> 1) ^ (y >> 1)) & 1) ? UI_BLACK : UI_WHITE);
        }
    }

    /* Line fan from the bottom-left corner of the app area, alternating colors. */
    for (int i = 0; i <= 12; i++) {
        ui_color_t c = (i & 1) ? UI_BLUE : UI_BLACK;
        ui_fb_line(4, 235, 4 + i * 19, 88, c);
        ui_fb_line(4, 235, 235, 235 - i * 12, c);
    }

    /* Nested rectangles, top-right of the fan region. */
    for (int i = 0; i < 5; i++) {
        ui_fb_rect(160 + i * 6, 92 + i * 6, 72 - i * 12, 60 - i * 12,
                   (i & 1) ? UI_GREEN : UI_MAGENTA);
    }

    /* App-area frame and the app/silkscreen boundary. */
    ui_fb_rect(0, 0, ui_fb_width(), UI_APP_AREA_H, UI_BLACK);
    ui_fb_fill_rect(0, UI_SILKSCREEN_Y, ui_fb_width(), 2, UI_BLACK);

    /* Silkscreen: button cells plus an ink box on the right. */
    for (int k = 1; k < KEY_HW_COUNT; k++) {
        draw_cell((evt_key_t)k);
    }
    ui_fb_rect(164, GRID_Y, 68, 3 * CELL_H + 2 * CELL_GAP, UI_CYAN);
    ui_fb_rect(0, UI_SILKSCREEN_Y, ui_fb_width(), ui_silk_height(), UI_BLACK);
}

static void tp_start(void)
{
    s_pen_down = false;
    for (int k = 0; k < KEY_HW_COUNT; k++) {
        s_key_held[k] = false;
    }
    draw_pattern();
}

static void tp_handle(const evt_t *e)
{
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_pen_down = true;
        s_pen_x = e->pen.x;
        s_pen_y = e->pen.y;
        ui_fb_fill_rect(s_pen_x - 1, s_pen_y - 1, 3, 3, UI_BLUE);
        break;
    case EVT_PEN_MOVE:
        if (s_pen_down) {
            ui_fb_line(s_pen_x, s_pen_y, e->pen.x, e->pen.y, UI_BLUE);
            s_pen_x = e->pen.x;
            s_pen_y = e->pen.y;
        }
        break;
    case EVT_PEN_UP:
        s_pen_down = false;
        break;
    case EVT_KEY_DOWN:
    case EVT_KEY_UP:
        if (e->key.code > KEY_NONE && e->key.code < KEY_HW_COUNT) {
            s_key_held[e->key.code] = (e->type == EVT_KEY_DOWN);
            /* Power button clears the ink. */
            if (e->key.code == KEY_POWER && e->type == EVT_KEY_UP) {
                draw_pattern();
            } else {
                draw_cell((evt_key_t)e->key.code);
            }
        }
        break;
    default:
        break;
    }
}

const os_app_t testpattern_app = {
    .name = "testpattern",
    .title = "Test Pattern",
    .start = tp_start,
    .handle = tp_handle,
    .flags = OS_APP_HIDDEN | OS_APP_FULLSCREEN,
};
