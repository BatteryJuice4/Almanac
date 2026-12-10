/*
 * stroke_help.c — the stroke help chart: every shape the recognizer knows, drawn from
 * its own templates with a dot where the stroke starts. Opened by a stroke from the
 * writing area up into the app area; any tap or key closes it.
 */
#include <stdio.h>

#include "ui/draw.h"
#include "ui/form.h"
#include "ui/stroke.h"
#include "ui/theme.h"
#include "ui/utf8.h"

#define COLS    6 /* 8 when the alphabet's letters and the digits are more than 36 */
#define CELL_H  26
#define GRID_Y  17
#define SPEC_Y  (GRID_Y + 6 * CELL_H + 1)
#define SPEC_H  33 /* two rows of five */
#define SPEC_W  48
#define MAX_PTS 128

static void draw_shape(int ch, bool numbers, ui_rect_t r)
{
    static ui_pt_t p[MAX_PTS];
    int n = ui_stroke_render(ch, numbers, r, p, MAX_PTS);
    ui_color_t ink = ui_role(UI_ROLE_TEXT);
    for (int i = 1; i < n; i++) {
        ui_fb_line(p[i - 1].x, p[i - 1].y, p[i].x, p[i].y, ink);
    }
    if (n > 0) {
        ui_fb_fill_rect(p[0].x - 1, p[0].y - 1, 3, 3, ui_role(UI_ROLE_ACCENT));
    }
}

static const char *special_name(int ch)
{
    switch (ch) {
    case ' ': return "space";
    case '\b': return "back";
    case '\n': return "return";
    case '.': return "period";
    case UI_STROKE_COMMAND: return "command";
    case UI_STROKE_ACUTE: return "\xc2\xb4 acute";
    case UI_STROKE_GRAVE: return "` grave";
    case UI_STROKE_CIRCUMFLEX: return "^ circ.";
    case UI_STROKE_ACCENT: return "more";
    default: return "shift";
    }
}

/* A letter or digit (a grid cell), not a gesture (UI_STROKE_* share code point values). */
static bool is_glyph(int ch)
{
    if (ch >= UI_STROKE_SHIFT && ch <= UI_STROKE_ACCENT) {
        return false;
    }
    return utf8_is_letter((uint32_t)ch) || (ch >= '0' && ch <= '9');
}

static void draw_chart(void)
{
    ui_fb_set_clip(NULL);
    ui_fb_fill_rect(0, 0, ui_fb_width(), ui_app_height(), ui_role(UI_ROLE_FORM_BG));
    ui_draw_title("Stroke Help");
    const ui_font_t *sf = &ui_font_small;
    ui_color_t text = ui_role(UI_ROLE_TEXT), line = ui_role(UI_ROLE_FIELD_LINE);
    const char *hint = "Dot = start. Tap to close.";
    ui_text_draw(sf, ui_fb_width() - 2 - ui_text_width(sf, hint), 3, hint, text);
    int cell = 0, spec = 0, glyphs = 0;
    for (int i = 0; i < ui_stroke_count(); i++) {
        int ch;
        bool numbers;
        ui_stroke_entry(i, &ch, &numbers);
        glyphs += is_glyph(ch);
    }
    int cols = glyphs > COLS * 6 ? 8 : COLS, cw = ui_fb_width() / cols;
    for (int i = 0; i < ui_stroke_count(); i++) {
        int ch;
        bool numbers;
        ui_stroke_entry(i, &ch, &numbers);
        bool glyph = is_glyph(ch);
        if (glyph && cell < cols * 6) {
            int x = (cell % cols) * cw, y = GRID_Y + (cell / cols) * CELL_H;
            char s[5] = {0};
            utf8_encode((uint32_t)ch, s);
            ui_text_draw(&ui_font_bold, x + 2, y + 2, s, text);
            /* the shape beside its letter: 22 x 20 in a 40-pixel cell, narrower in 8 */
            draw_shape(ch, numbers, ui_rect(x + cw * 16 / 40, y + 3, cw * 22 / 40, 20));
            cell++;
        } else if (!glyph && spec < 10) {
            int x = (spec % 5) * SPEC_W, y = SPEC_Y + (spec / 5) * SPEC_H;
            const char *nm = special_name(ch);
            ui_text_draw(sf, x + (SPEC_W - ui_text_width(sf, nm)) / 2, y + 1, nm, text);
            draw_shape(ch, numbers, ui_rect(x + 12, y + 13, SPEC_W - 24, 18));
            spec++;
        }
    }
    for (int r = 1; r <= 6; r++) {
        ui_draw_dotted_hline(0, GRID_Y + r * CELL_H - 1, ui_fb_width(), line);
    }
}

void ui_stroke_help(void)
{
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    draw_chart();
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            draw_chart();
        } else if (e.type == EVT_PEN_UP || e.type == EVT_KEY_DOWN || e.type == EVT_CHAR) {
            break;
        }
    }
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
}
