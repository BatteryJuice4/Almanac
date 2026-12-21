/*
 * flashlight — the Flashlight app (os/torch.h; docs/phone.md "Flashlight"): a big lamp to tap,
 * On/Off, and the brightness. Only where there is a flashlight (OS_APP_NEEDS_TORCH). The light
 * stays on when the app closes, until it is turned off here, from the launcher's quick button or
 * with a side key held while the phone is closed.
 */
#include "apps/flashlight/flashlight.h"

#include "apps/icons.h"
#include "hal.h"
#include "os/torch.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum { F_LAMP = 1, F_ONOFF, F_LABEL, F_LOW, F_MED, F_HIGH, F_HOLD, F_DONE };

static void lamp_draw(ui_widget_t *w);
static ui_gadget_t s_lamp = {lamp_draw, NULL};

static ui_widget_t s_w[] = {
    {F_LAMP, UI_GADGET, 0, {70, 26, 100, 100}, NULL, NULL, 0, &s_lamp, UI_A_HCENTER},
    {F_ONOFF, UI_BUTTON, 0, {80, 134, 80, 20}, "Turn On", NULL, 0, NULL, UI_A_HCENTER},
    {F_LABEL, UI_LABEL, UI_F_RIGHT, {4, 166, 76, 18}, "Brightness:", &ui_font_bold, 0, NULL},
    {F_LOW, UI_PUSH, 0, {86, 166, 48, 18}, "Low", NULL, 1, NULL},
    {F_MED, UI_PUSH, 0, {133, 166, 56, 18}, "Medium", NULL, 1, NULL},
    {F_HIGH, UI_PUSH, 0, {188, 166, 46, 18}, "High", NULL, 1, NULL},
    {F_HOLD, UI_LABEL, 0, {6, 190, 228, 24},
     "Or hold a side key for a second while the phone is closed.", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_WRAP},
    {F_DONE, UI_BUTTON, 0, {6, 218, 44, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Flashlight", .widgets = s_w, .count = sizeof(s_w) / sizeof(s_w[0])};

static void lamp_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, rad = (r.w < r.h ? r.w : r.h) / 2 - 2;
    bool on = torch_on();
    ui_color_t ink = ui_role(UI_ROLE_TEXT), bg = ui_role(UI_ROLE_FORM_BG);
    ui_color_t lit = ui_theme_is_color() ? UI_YELLOW : ink;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    ui_fill_circle(cx, cy, rad, ink);
    ui_fill_circle(cx, cy, rad - 3, on ? lit : bg);
    if (on && !ui_theme_is_color()) {
        ui_fill_circle(cx, cy, rad - 14, bg); /* a ring of light round a bright centre */
        ui_fill_circle(cx, cy, rad - 20, ink);
    }
}

static void show(void)
{
    bool torch = torch_present(), on = torch_on();
    s_w[1].text = on ? "Turn Off" : "Turn On";
    for (int i = 3; i < 6; i++) {
        s_w[i].flags = 0;
    }
    s_w[2 + torch_level()].flags = UI_F_ON;
    s_w[6].flags = hal_keypad() == HAL_KEYPAD_PHONE ? 0 : UI_F_HIDDEN;
    if (!torch) {
        s_w[1].flags = UI_F_DISABLED;
    }
    s_form.track = -1;
    ui_form_draw(&s_form);
}

static void start(void)
{
    ui_form_set_focus(&s_form, F_ONOFF);
    show();
}

static void handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    if (e->type == EVT_PEN_UP && ui_rect_contains(&s_w[0].r, e->pen.x, e->pen.y)) {
        torch_toggle();
        show();
        return;
    }
    if (ui_form_handle(&s_form, e) || e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case F_ONOFF:
        torch_toggle();
        break;
    case F_LOW:
    case F_MED:
    case F_HIGH:
        torch_set_level(e->ctl.id - F_LOW + 1);
        break;
    case F_DONE:
        os_switch_app(NULL);
        return;
    default:
        return;
    }
    show();
}

const os_app_t flashlight_app = {
    .name = "flashlight",
    .title = "Flashlight",
    .start = start,
    .handle = handle,
    .flags = OS_APP_NEEDS_TORCH,
    .draw_icon = icon_flashlight,
    .categories = PDA_CAT_UTILITIES,
};
