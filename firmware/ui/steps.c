/*
 * steps.c — step-by-step pages (steps.h).
 */
#include "ui/steps.h"

#include <stdio.h>

#include "os/evt.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

static void draw(ui_widget_t *w);
static bool handle(ui_widget_t *w, const evt_t *e);
static bool spot(ui_widget_t *w, int i, ui_rect_t *r);

void ui_steps_init(ui_steps_t *s, const char *const *titles, int count)
{
    *s = (ui_steps_t){.gadget = {draw, handle, spot, 0}, .titles = titles, .count = (int16_t)count,
                      .down = -1, .pressed = -1};
}

static int head_h(void)
{
    return ui_font_bold.line_height + 6;
}

static int button_h(void)
{
    return ui_font_std.height + 4;
}

static int foot_h(void)
{
    return button_h() + 4;
}

ui_rect_t ui_steps_body(const ui_widget_t *w)
{
    return ui_rect(w->r.x, w->r.y + head_h(), w->r.w, w->r.h - head_h() - foot_h());
}

static const char *label_of(const ui_steps_t *s, int part)
{
    return part == UI_STEPS_BACK ? tr("Back") : s->cur >= s->count - 1 ? tr("Done") : tr("Next");
}

static ui_rect_t button_rect(const ui_steps_t *s, const ui_widget_t *w, int part)
{
    int bw = ui_text_width(&ui_font_std, label_of(s, part)) + 20;
    bw = bw < 50 ? 50 : bw;
    int y = w->r.y + w->r.h - button_h() - 1;
    return part == UI_STEPS_BACK ? ui_rect(w->r.x + 2, y, bw, button_h())
                                 : ui_rect(w->r.x + w->r.w - 2 - bw, y, bw, button_h());
}

static bool shown(const ui_steps_t *s, int part)
{
    return part == UI_STEPS_NEXT || s->cur > 0;
}

static bool ready(const ui_steps_t *s)
{
    return !(s->not_ready & (1u << s->cur));
}

static void draw_button(const ui_steps_t *s, const ui_widget_t *w, int part)
{
    ui_rect_t r = button_rect(s, w, part);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (!shown(s, part)) {
        return;
    }
    ui_widget_t b = {.id = 1, .kind = UI_BUTTON, .r = r, .text = label_of(s, part),
                     .style = part == UI_STEPS_NEXT ? UI_S_BUTTON_DEFAULT : 0};
    ui_form_t f = {.widgets = &b, .count = 1, .track = -1};
    ui_widget_draw(&f, &b, s->pressed == part);
    if (part == UI_STEPS_NEXT && !ready(s)) { /* greyed: half its pixels gone */
        ui_fb_fill_dither(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    }
}

static void draw(ui_widget_t *w)
{
    ui_steps_t *s = (ui_steps_t *)w->data;
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, w->r);
    if (clip.w <= 0 || clip.h <= 0) {
        return;
    }
    ui_fb_set_clip(&clip);
    int hh = head_h();
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, hh, ui_role(UI_ROLE_FORM_BG));
    ui_color_t text = ui_role(UI_ROLE_TEXT), frame = ui_role(UI_ROLE_FRAME);
    char of[32];
    snprintf(of, sizeof(of), tr("%d of %d"), s->cur + 1, s->count);
    int ow = ui_text_width(&ui_font_small, of);
    ui_text_draw(&ui_font_small, w->r.x + w->r.w - 2 - ow,
                 w->r.y + 1 + ui_font_bold.ascent - ui_font_small.ascent, of, text);
    const char *title = s->titles && s->cur < s->count && s->titles[s->cur] ? s->titles[s->cur]
                                                                            : "";
    ui_text_draw_trunc(&ui_font_bold, w->r.x + 2, w->r.y + 1, title, w->r.w - ow - 10, text);
    /* the strip: a piece a step, those done and this one filled */
    int sy = w->r.y + hh - 4, gap = 2, n = s->count > 0 ? s->count : 1;
    int pw = (w->r.w - 4 - gap * (n - 1)) / n;
    for (int k = 0; k < n; k++) {
        int px = w->r.x + 2 + k * (pw + gap);
        if (k <= s->cur) {
            ui_fb_fill_rect(px, sy, pw, 3, text);
        } else {
            ui_fb_rect(px, sy, pw, 3, frame);
        }
    }
    int fy = w->r.y + w->r.h - foot_h();
    ui_fb_fill_rect(w->r.x, fy, w->r.w, foot_h(), ui_role(UI_ROLE_FORM_BG));
    draw_button(s, w, UI_STEPS_BACK);
    draw_button(s, w, UI_STEPS_NEXT);
    ui_fb_set_clip(&old);
}

/* The keys' places: the buttons that show. */
static bool spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    const ui_steps_t *s = (const ui_steps_t *)w->data;
    for (int part = UI_STEPS_BACK; part <= UI_STEPS_NEXT; part++) {
        if (shown(s, part) && (part == UI_STEPS_BACK || ready(s)) && i-- == 0) {
            *r = button_rect(s, w, part);
            return true;
        }
    }
    return false;
}

static int part_at(const ui_steps_t *s, const ui_widget_t *w, int x, int y)
{
    for (int part = UI_STEPS_BACK; part <= UI_STEPS_NEXT; part++) {
        ui_rect_t r = button_rect(s, w, part);
        if (shown(s, part) && ui_rect_contains(&r, x, y) &&
            (part == UI_STEPS_BACK || ready(s))) {
            return part;
        }
    }
    return -1;
}

static void press(ui_steps_t *s, ui_widget_t *w, int part)
{
    if (part != s->pressed) {
        int was = s->pressed;
        s->pressed = (int8_t)part;
        if (was > 0) {
            draw_button(s, w, was);
        }
        if (part > 0) {
            draw_button(s, w, part);
        }
    }
}

static bool handle(ui_widget_t *w, const evt_t *e)
{
    ui_steps_t *s = (ui_steps_t *)w->data;
    int part = part_at(s, w, e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_DOWN) {
        s->down = (int8_t)part;
        press(s, w, part);
    } else if (e->type == EVT_PEN_MOVE) {
        press(s, w, part == s->down ? part : -1);
    } else {
        press(s, w, -1);
        if (part > 0 && part == s->down) {
            evt_t p = {.type = EVT_CTL_SELECT};
            p.ctl.id = w->id;
            p.ctl.value = (int16_t)part;
            evt_post(&p);
        }
        s->down = -1;
    }
    return true;
}
