/*
 * launcher_pkg.c — the launcher's App menu: delete an installed app (a modal dialog
 * with the list of apps). Apps are installed by copying them to the card's PDA/apps.
 */
#include <stdio.h>

#include "apps/launcher/launcher.h"
#include "apps/launcher/launcher_db.h"
#include "hal.h"
#include "os/os.h"
#include "os/pkg.h"
#include "ui/form.h"

enum { ID_LIST = 1, ID_OK, ID_CANCEL, ID_NOTE };

/* The list, on the app heap while the dialog is open (any number of apps). */
#define ROW_MAX 48
static pkg_info_t *s_info;
static char (*s_rows)[ROW_MAX];
static const char **s_items;
static ui_list_t s_list;
static int s_choice;

static ui_widget_t s_w[] = {
    {ID_NOTE, UI_LABEL, 0, {6, 22, 228, 14}, NULL, NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST, UI_LIST, 0, {6, 40, 228, 166}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_OK, UI_BUTTON, 0, {6, 216, 60, 16}, NULL, NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {74, 216, 60, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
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
    /* No save-behind: the confirmation is shown over this list, then the launcher repaints
     * (its icons may have changed). */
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
    evt_post_simple(EVT_REDRAW);
    return s_choice;
}

static void row_text(char *out, const pkg_info_t *p)
{
    snprintf(out, ROW_MAX, "%.30s %.15s", p->name, p->version);
}

bool launcher_delete_app(void)
{
    int n = pkg_count();
    if (n == 0) {
        ui_alert(UI_ALERT_INFO, "Delete App",
                 "No apps are installed. Built-in apps cannot be deleted. To install one, "
                 "copy its folder (name.pda) to PDA/apps on the memory card.",
                 "OK");
        return false;
    }
    size_t mark = os_app_heap_mark();
    s_info = os_app_alloc((size_t)n * sizeof(*s_info));
    s_rows = os_app_alloc((size_t)n * sizeof(*s_rows));
    s_items = os_app_alloc((size_t)n * sizeof(*s_items));
    if (!s_info || !s_rows || !s_items) {
        os_app_heap_release(mark);
        ui_alert(UI_ALERT_ERROR, "Delete App", "Not enough memory to list the apps.", "OK");
        return false;
    }
    for (int i = 0; i < n; i++) {
        s_info[i] = pkg_get(i)->info;
        row_text(s_rows[i], &s_info[i]);
    }
    int i = choose("Delete App", "Choose an app to delete:", "Delete", n);
    pkg_info_t chosen;
    if (i >= 0) {
        chosen = s_info[i];
    }
    os_app_heap_release(mark);
    if (i < 0) {
        return false;
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "Delete %s and all of its data?", chosen.name);
    if (ui_alert(UI_ALERT_WARNING, "Delete App", msg, "Delete|Cancel") != 0) {
        return false;
    }
    int rc = pkg_remove(chosen.id);
    if (rc >= 0) {
        launcher_db_forget(chosen.id); /* its category and date */
        if (launcher_db_dirty() && launcher_db_writable()) {
            launcher_db_save();
        }
    }
    if (rc < 0) {
        snprintf(msg, sizeof(msg), "Could not delete %s (error %d).", chosen.name, rc);
        ui_alert(UI_ALERT_ERROR, "Delete App", msg, "OK");
    }
    return true;
}
