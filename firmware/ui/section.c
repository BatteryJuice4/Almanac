/*
 * section.c — folding sections (section.h).
 */
#include "ui/section.h"

#include "os/evt.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

static void draw(ui_widget_t *w);
static bool handle(ui_widget_t *w, const evt_t *e);

static bool spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    *r = w->r;
    return i == 0;
}

void ui_section_init(ui_section_t *s, const char *title, int body_h, bool open)
{
    *s = (ui_section_t){.gadget = {draw, handle, spot, 0}, .title = title, .body_h = (int16_t)body_h,
                        .open = open};
}

int ui_section_head_h(void)
{
    return ui_font_bold.line_height + 5;
}

static void draw(ui_widget_t *w)
{
    ui_section_t *s = (ui_section_t *)w->data;
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, w->r);
    if (clip.w <= 0 || clip.h <= 0) {
        return;
    }
    ui_fb_set_clip(&clip);
    bool dark = s->pressed;
    ui_color_t bg = ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(dark ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    int th = ui_font_bold.height, ty = w->r.y + 2;
    if (s->open) {
        ui_draw_arrow_down(w->r.x + 2, ty + (th - 5) / 2, 9, fg);
    } else {
        ui_draw_arrow_right(w->r.x + 4, ty + (th - 9) / 2, 9, fg);
    }
    int nx = w->r.x + w->r.w - 2;
    if (s->note[0]) {
        int nw = ui_text_width(&ui_font_std, s->note);
        nx -= nw;
        ui_text_draw(&ui_font_std, nx, ty + ui_font_bold.ascent - ui_font_std.ascent, s->note,
                     fg);
        nx -= 6;
    }
    int tx = w->r.x + 14;
    ui_text_draw_trunc(&ui_font_bold, tx, ty, s->title ? s->title : "", nx - tx, fg);
    ui_fb_hline(w->r.x, w->r.y + w->r.h - 2, w->r.w, ui_role(UI_ROLE_FRAME));
    ui_fb_set_clip(&old);
}

static bool handle(ui_widget_t *w, const evt_t *e)
{
    ui_section_t *s = (ui_section_t *)w->data;
    bool in = ui_rect_contains(&w->r, e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_DOWN) {
        s->down = true;
    }
    bool press = s->down && in && e->type != EVT_PEN_UP;
    if (press != s->pressed) {
        s->pressed = press;
        draw(w);
    }
    if (e->type == EVT_PEN_UP) {
        if (s->down && in) {
            evt_t p = {.type = EVT_CTL_SELECT};
            p.ctl.id = w->id;
            evt_post(&p);
        }
        s->down = false;
    }
    return true;
}
