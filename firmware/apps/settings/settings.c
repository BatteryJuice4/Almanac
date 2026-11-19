/*
 * settings — system preferences. Phase 3: the display theme (mono or color), which
 * switches live and is saved as "display.color".
 */
#include "apps/settings/settings.h"

#include <stddef.h>

#include "apps/icons.h"
#include "os/cfg.h"
#include "ui/form.h"

enum { ID_DISPLAY = 1, ID_MONO, ID_COLOR, ID_HINT, ID_VERSION };

static ui_widget_t s_w[] = {
    {ID_DISPLAY, UI_LABEL, UI_F_RIGHT, {4, 30, 70, 18}, "Display:", &ui_font_bold, 0, NULL},
    {ID_MONO, UI_PUSH, 0, {80, 30, 56, 18}, "Mono", NULL, 1, NULL},
    {ID_COLOR, UI_PUSH, 0, {135, 30, 56, 18}, "Color", NULL, 1, NULL},
    {ID_HINT, UI_LABEL, 0, {80, 52, 156, 11}, "Mono is the classic look.", &ui_font_small, 0,
     NULL},
    {ID_VERSION, UI_LABEL, UI_F_CENTER, {0, 222, 240, 11}, "Pico PDA - Phase 3 preview",
     &ui_font_small, 0, NULL},
};

static ui_form_t s_form = {
    .title = "Settings",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
};

static void sync_buttons(void)
{
    bool color = ui_theme_is_color();
    s_w[1].flags = color ? 0 : UI_F_ON;
    s_w[2].flags = color ? UI_F_ON : 0;
}

static void settings_start(void)
{
    sync_buttons();
    ui_form_draw(&s_form);
}

static void settings_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        sync_buttons();
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && (e->ctl.id == ID_MONO || e->ctl.id == ID_COLOR)) {
        bool color = e->ctl.id == ID_COLOR;
        ui_theme_set_color(color); /* posts EVT_REDRAW */
        cfg_set_bool("display.color", color);
        cfg_save();
    }
}

const os_app_t settings_app = {
    .name = "settings",
    .title = "Settings",
    .start = settings_start,
    .handle = settings_handle,
    .draw_icon = icon_settings,
};
