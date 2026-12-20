/* keyspots.c — places an app draws itself, for a phone's keys (keyspots.h). */
#include "ui/keyspots.h"

#include <string.h>

#include "hal.h"
#include "ui/fb.h"

static ui_spot_t s_spot[UI_SPOTS_MAX];
static int s_n, s_at, s_cell;
static const ui_form_t *s_f;
static bool s_on;   /* the keys are on them, not on a control */
static bool s_news; /* the keys moved, and the app has not heard */
static ui_rect_t s_shown; /* the frame on the screen, w 0: none */

static int cells(const ui_spot_t *s)
{
    return (s->cols ? s->cols : 1) * (s->rows ? s->rows : 1);
}

static ui_rect_t cell_rect(const ui_spot_t *s, int c)
{
    int cols = s->cols ? s->cols : 1, rows = s->rows ? s->rows : 1;
    int i = c % cols, j = c / cols;
    int x0 = s->x + s->w * i / cols, x1 = s->x + s->w * (i + 1) / cols;
    int y0 = s->y + s->h * j / rows, y1 = s->y + s->h * (j + 1) / rows;
    return ui_rect(x0, y0, x1 - x0, y1 - y0);
}

static void fit(void)
{
    s_at = s_at < 0 ? 0 : s_at >= s_n ? s_n - 1 : s_at;
    int n = s_n ? cells(&s_spot[s_at]) : 1;
    s_cell = s_cell < 0 ? 0 : s_cell >= n ? n - 1 : s_cell;
}

void ui_spots_set(ui_form_t *f, const ui_spot_t *s, int n)
{
    bool first = s_n == 0;
    n = n < 0 || !s ? 0 : n > UI_SPOTS_MAX ? UI_SPOTS_MAX : n;
    if (n) {
        memcpy(s_spot, s, (size_t)n * sizeof(*s));
        s_n = n;
        fit();
        if (first) {
            ui_form_key_focus(f, 0); /* the app's places are what the screen is about */
            s_on = !f->focus;
        }
        s_f = f;
    } else {
        ui_spots_clear();
    }
}

void ui_spots_clear(void)
{
    s_n = 0;
    s_on = s_news = false;
}

void ui_spots_reset(void)
{
    ui_spots_clear();
    s_at = s_cell = 0;
    s_f = NULL;
}

int ui_spots_at(int *cell)
{
    if (cell) {
        *cell = s_on ? s_cell : -1;
    }
    return s_on && s_n ? s_at : -1;
}

bool ui_spots_go(int at, int cell)
{
    if (at < 0 || at >= s_n || cell < 0 || cell >= cells(&s_spot[at])) {
        return false;
    }
    s_at = at;
    s_cell = cell;
    s_on = true;
    return true;
}

bool ui_spots_on(const ui_form_t *f)
{
    return s_on && s_n > 0 && f && f == s_f;
}

void ui_spots_off(void)
{
    s_news = s_news || (s_on && s_n > 0);
    s_on = false;
}

bool ui_spots_all(void)
{
    return s_n && (s_spot[s_at].flags & UI_SPOT_ALL) == UI_SPOT_ALL;
}

ui_rect_t ui_spots_rect(void)
{
    return s_n ? cell_rect(&s_spot[s_at], s_cell) : ui_rect(0, 0, 0, 0);
}

ui_spot_move_t ui_spots_step(int key)
{
    const ui_spot_t *s = &s_spot[s_at];
    int cols = s->cols ? s->cols : 1, rows = s->rows ? s->rows : 1;
    int i = s_cell % cols, j = s_cell / cols;
    i += key == KEY_LEFT ? -1 : key == KEY_RIGHT ? 1 : 0;
    j += key == KEY_UP ? -1 : key == KEY_DOWN ? 1 : 0;
    if (i >= 0 && i < cols && j >= 0 && j < rows) {
        s_cell = j * cols + i;
        s_news = true;
        return UI_SPOT_MOVED;
    }
    int side = key == KEY_UP     ? UI_SPOT_UP
               : key == KEY_DOWN ? UI_SPOT_DOWN
               : key == KEY_LEFT ? UI_SPOT_LEFT
                                 : UI_SPOT_RIGHT;
    return s->flags & side ? UI_SPOT_APPS : UI_SPOT_NOT;
}

bool ui_spots_enter(const ui_form_t *f, ui_rect_t from, int key, int near, ui_spot_way_t way)
{
    int at = -1, cell = 0, off = 0;
    bool updown = key == KEY_UP || key == KEY_DOWN;
    for (int k = 0; k < s_n && f == s_f; k++) {
        if (s_on && k == s_at) {
            continue;
        }
        for (int c = 0, n = cells(&s_spot[k]); c < n; c++) {
            ui_rect_t to = cell_rect(&s_spot[k], c);
            int d = way(from, to, key);
            /* of two as near, the one more in line */
            int o = updown ? 2 * (to.x - from.x) + to.w - from.w : 2 * (to.y - from.y) + to.h - from.h;
            o = o < 0 ? -o : o;
            if (d >= 0 && (near < 0 || d < near || (d == near && at >= 0 && o < off))) {
                near = d;
                off = o;
                at = k;
                cell = c;
            }
        }
    }
    if (at < 0) {
        return false;
    }
    ui_spots_go(at, cell);
    s_news = true;
    return true;
}

bool ui_spots_tap(int *x, int *y)
{
    if (ui_modal_open() || !ui_spots_on(ui_form_active())) {
        return false;
    }
    ui_rect_t r = ui_spots_rect();
    *x = r.x + r.w / 2;
    *y = r.y + r.h / 2;
    return true;
}

bool ui_spots_news(int *at, int *cell)
{
    if (!s_news) {
        return false;
    }
    s_news = false;
    *at = ui_spots_at(cell);
    return true;
}

/* ---- The frame ----------------------------------------------------------------------------
 * Two pixels dark between two light ones, so it shows on any drawing. Around a small place it
 * goes outside. Four bits a pixel kept of what is under it. */
#define RING     4
#define RING_MAX (2 * RING * (HAL_LCD_MAX_WIDTH + HAL_LCD_MAX_HEIGHT))

static ui_rect_t frame(void)
{
    int x, y;
    if (hal_keypad() != HAL_KEYPAD_PHONE || !ui_spots_tap(&x, &y)) {
        return ui_rect(0, 0, 0, 0);
    }
    ui_rect_t r = ui_spots_rect();
    int out = r.w < 16 || r.h < 16 ? RING : 0;
    r = ui_rect(r.x - out, r.y - out, r.w + 2 * out, r.h + 2 * out);
    ui_rect_t all = ui_rect(0, 0, ui_fb_width(), ui_app_height());
    return ui_rect_intersect(r, all);
}

void ui_spots_refresh(void)
{
    ui_rect_t r = frame();
    if (r.x == s_shown.x && r.y == s_shown.y && r.w == s_shown.w && r.h == s_shown.h) {
        return;
    }
    if (s_shown.w) {
        ui_fb_mark_dirty(s_shown.y, s_shown.y + s_shown.h - 1);
    }
    if (r.w) {
        ui_fb_mark_dirty(r.y, r.y + r.h - 1);
    }
    s_shown = r;
}

void ui_spots_draw(bool on)
{
    static uint8_t under[(RING_MAX + 1) / 2];
    ui_rect_t r = s_shown, old = ui_fb_get_clip();
    if (r.w <= 0) {
        return;
    }
    ui_color_t dark = ui_role(UI_ROLE_TEXT), light = ui_role(UI_ROLE_FORM_BG);
    ui_fb_set_clip(NULL);
    unsigned n = 0;
    for (int y = r.y; y < r.y + r.h; y++) {
        int dy = y - r.y < r.y + r.h - 1 - y ? y - r.y : r.y + r.h - 1 - y;
        for (int x = r.x; x < r.x + r.w; x++) {
            int dx = x - r.x < r.x + r.w - 1 - x ? x - r.x : r.x + r.w - 1 - x;
            int d = dx < dy ? dx : dy;
            if (d >= RING) {
                x = r.x + r.w - 1 - RING; /* over the middle */
                continue;
            }
            if (n >= RING_MAX) {
                break;
            }
            uint8_t *b = &under[n / 2];
            int sh = n % 2 ? 4 : 0;
            if (on) {
                *b = (uint8_t)((*b & (0xF0 >> sh)) | ((ui_fb_get_pixel(x, y) & 15) << sh));
                ui_fb_set_pixel(x, y, d == 1 || d == 2 ? dark : light);
            } else {
                ui_fb_set_pixel(x, y, (ui_color_t)((*b >> sh) & 15));
            }
            n++;
        }
    }
    ui_fb_set_clip(&old);
}
