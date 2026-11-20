/*
 * launcher_pkg.c — the launcher's App menu: install packages from the card, delete
 * installed ones. Each is a modal dialog with a list of apps.
 */
#include <stdio.h>

#include "apps/launcher/launcher.h"
#include "hal.h"
#include "os/pkg.h"
#include "ui/form.h"

enum { ID_LIST = 1, ID_OK, ID_CANCEL, ID_NOTE };

static pkg_info_t s_info[PKG_MAX];
static char s_rows[PKG_MAX][48];
static const char *s_items[PKG_MAX];
static ui_list_t s_list;
static int s_choice;

static ui_widget_t s_w[] = {
    {ID_NOTE, UI_LABEL, 0, {6, 22, 228, 14}, NULL, NULL, 0, NULL},
    {ID_LIST, UI_LIST, 0, {6, 40, 228, 166}, NULL, NULL, 0, &s_list},
    {ID_OK, UI_BUTTON, 0, {6, 216, 60, 16}, NULL, NULL, 0, NULL},
    {ID_CANCEL, UI_BUTTON, 0, {74, 216, 60, 16}, "Cancel", NULL, 0, NULL},
};

static ui_form_t s_form = {.widgets = s_w, .count = 4};

/* Lets the user pick one of `count` rows. Returns the index or -1. */
static int choose(const char *title, const char *note, const char *ok, int count)
{
    for (int i = 0; i < count; i++) {
        s_items[i] = s_rows[i];
    }
    s_list = (ui_list_t){.items = s_items, .count = (int16_t)count, .sel = count ? 0 : -1};
    s_form.title = title;
    s_form.track = -1;
    s_w[0].text = note;
    s_w[2].text = ok;
    s_choice = -1;
    bool saved = ui_fb_save_rows(0, UI_APP_AREA_H);
    ui_form_draw(&s_form);
    evt_t e;
    bool done = false;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_form);
            continue;
        }
        if (ui_form_handle(&s_form, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_OK) {
            s_choice = s_list.sel;
            done = s_choice >= 0;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_CANCEL) {
            done = true;
        }
    }
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    return s_choice;
}

static void row_text(char *out, const pkg_info_t *p)
{
    snprintf(out, sizeof(s_rows[0]), "%.30s %.15s", p->name, p->version);
}

bool launcher_install_from_card(void)
{
    int n = pkg_list_card(s_info, PKG_MAX);
    if (n == 0) {
        ui_alert(UI_ALERT_INFO, "Install from Card",
                 "No apps found. Put app folders (name.pda) in the card's /apps folder.", "OK");
        return false;
    }
    for (int i = 0; i < n; i++) {
        row_text(s_rows[i], &s_info[i]);
    }
    int i = choose("Install from Card", "Choose an app to install:", "Install", n);
    if (i < 0) {
        return false;
    }
    const pkg_info_t *p = &s_info[i];
    char msg[160];
    if (pkg_find(p->id)) {
        snprintf(msg, sizeof(msg), "%s is already installed. Replace it? Its data is kept.",
                 p->name);
        if (ui_alert(UI_ALERT_CONFIRM, "Install from Card", msg, "Replace|Cancel") != 0) {
            return false;
        }
    }
    int rc = pkg_install(p->id);
    if (rc == 0) {
        return true;
    }
    if (rc == PKG_E_API) {
        snprintf(msg, sizeof(msg), "%s needs a newer system (API %u).", p->name, p->api);
    } else if (rc == HAL_FS_ENOSPC) {
        snprintf(msg, sizeof(msg), "Not enough room to install %s.", p->name);
    } else {
        snprintf(msg, sizeof(msg), "Could not install %s (error %d).", p->name, rc);
    }
    ui_alert(UI_ALERT_ERROR, "Install from Card", msg, "OK");
    return false;
}

bool launcher_delete_app(void)
{
    int n = pkg_count();
    if (n == 0) {
        ui_alert(UI_ALERT_INFO, "Delete App",
                 "No apps are installed. Built-in apps cannot be deleted.", "OK");
        return false;
    }
    for (int i = 0; i < n; i++) {
        s_info[i] = pkg_get(i)->info;
        row_text(s_rows[i], &s_info[i]);
    }
    int i = choose("Delete App", "Choose an app to delete:", "Delete", n);
    if (i < 0) {
        return false;
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "Delete %s and all of its data?", s_info[i].name);
    if (ui_alert(UI_ALERT_WARNING, "Delete App", msg, "Delete|Cancel") != 0) {
        return false;
    }
    int rc = pkg_remove(s_info[i].id);
    if (rc < 0) {
        snprintf(msg, sizeof(msg), "Could not delete %s (error %d).", s_info[i].name, rc);
        ui_alert(UI_ALERT_ERROR, "Delete App", msg, "OK");
    }
    return true;
}
