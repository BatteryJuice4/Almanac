/* help.c — see help.h. */
#include "apps/help/help.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/lang.h"
#include "os/os.h"
#include "os/tr.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

/* Lang's page about app ("en"; its "-keys" one if keys); NULL if there is none. */
static const char *page_in(const char *lang, size_t k, bool keys, const char *app)
{
    for (int i = 0; i < help_page_count; i++) {
        if (!strncmp(help_pages[i].lang, lang, k) &&
            !strcmp(help_pages[i].lang + k, keys ? "-keys" : "") &&
            !strcmp(help_pages[i].app, app)) {
            return help_pages[i].text;
        }
    }
    return NULL;
}

const char *help_text(const char *app)
{
    bool keys = hal_keypad() == HAL_KEYPAD_PHONE;
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    const char *found = NULL;
    int n = lang_user(tags);
    for (int l = 0; l < n && !found; l++) {
        size_t k = strcspn(tags[l], "-"); /* "de-AT" reads "de" */
        found = keys ? page_in(tags[l], k, true, app) : NULL;
        found = found ? found : page_in(tags[l], k, false, app);
    }
    found = found || !keys ? found : page_in("en", 2, true, app);
    return found ? found : page_in("en", 2, false, app);
}

static const char *page(void)
{
    const os_app_t *a = os_current_app();
    return a ? help_text(a->name) : NULL;
}

static bool have(void)
{
    return page() != NULL;
}

/* Over the app's screen until Done (or a button on the case). */
static void show(void)
{
    enum { H_TEXT = 1, H_DONE };
    const char *text = page();
    if (!text) {
        return;
    }
    char title[40];
    snprintf(title, sizeof(title), tr("Help: %s"), tr(os_current_app()->title));
    ui_rich_t rt = {.text = text, .len = (uint16_t)strlen(text), .height = -1, .bar = -1};
    ui_widget_t w[] = {
        {H_TEXT, UI_RICH, 0, {4, 18, 234, 196}, NULL, NULL, 0, &rt, UI_A_FILL},
        {H_DONE, UI_BUTTON, 0, {4, 220, 46, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM,
         UI_S_BUTTON_DEFAULT},
    };
    ui_form_t f = {.title = title, .widgets = w, .count = 2, .track = -1};
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
        } else if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN)) {
            int page_h = w[0].r.h - 16;
            ui_rich_scroll(&f, H_TEXT, rt.top + (e.key.code == KEY_UP ? -page_h : page_h));
        } else if (!ui_form_handle(&f, &e) && e.type == EVT_CTL_SELECT && e.ctl.id == H_DONE) {
            break;
        }
    }
    ui_form_closed(&f);
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
}

void help_setup(void)
{
    static const ui_help_hooks_t hooks = {have, show};
    ui_set_help_hooks(&hooks);
}
