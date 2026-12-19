/*
 * launcher_pkg.c — the launcher's App menu: delete an installed app (a modal dialog
 * with the list of apps). Apps are installed by copying them to the card's PDA/apps.
 * Also the menu of an icon held in the grid (2026-12-09): Info, Category..., Settings...,
 * Delete... and the app's Stop item while its background work runs.
 */
#include <stdio.h>
#include <string.h>

#include "apps/launcher/launcher.h"
#include "apps/launcher/launcher_db.h"
#include "hal.h"
#include "os/remind.h"
#include "os/os.h"
#include "os/appnet.h"
#include "os/pda_docread.h"
#include "os/pda_ble.h"
#include "os/pda_mic.h"
#include "os/pda_records.h"
#include "os/appset.h"
#include "os/beam.h"
#include "os/beam_app.h"
#include "os/part.h"
#include "os/pkg.h"
#include "os/glance.h"
#include "os/statusbar.h"
#include "os/tr.h"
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

static bool delete_pkg(const pkg_info_t *p);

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
    return delete_pkg(&chosen);
}

/* Asks, then deletes a card app with its data. True if the installed apps changed. */
static bool delete_pkg(const pkg_info_t *p)
{
    pkg_info_t chosen = *p;
    char msg[160];
    snprintf(msg, sizeof(msg), tr("Delete %s and all of its data?"), chosen.name);
    if (ui_alert(UI_ALERT_WARNING, "Delete App", msg, "Delete|Cancel") != 0) {
        return false;
    }
    int rc = pkg_remove(chosen.id);
    if (rc >= 0) {
        if (appnet_perm(chosen.id) >= 0) {
            appnet_set_perm(chosen.id, -1); /* a new copy asks again */
        }
        if (pda_records_perm(chosen.id) >= 0) {
            pda_records_set_perm(chosen.id, -1);
        }
        if (pda_tracks_perm(chosen.id) >= 0) {
            pda_tracks_set_perm(chosen.id, -1);
        }
        if (pda_mic_perm(chosen.id) >= 0) {
            pda_mic_set_perm(chosen.id, -1);
        }
        if (pda_ble_perm(chosen.id) >= 0) {
            pda_ble_set_perm(chosen.id, -1);
        }
        if (remind_perm(chosen.id) >= 0) {
            remind_set_perm(chosen.id, -1);
        }
        remind_forget_app(chosen.id); /* its reminders and background runs */
        if (sb_perm(chosen.id) >= 0) {
            sb_set_perm(chosen.id, -1);
        }
        sb_forget_app(chosen.id); /* its icons in the title row */
        glance_forget_app(chosen.id); /* and its glance card */
        launcher_db_forget(chosen.id); /* its category and date */
        if (launcher_db_dirty() && launcher_db_writable()) {
            launcher_db_save();
        }
    }
    if (rc < 0) {
        snprintf(msg, sizeof(msg), tr("Could not delete %s (error %d)."), chosen.name, rc);
        ui_alert(UI_ALERT_ERROR, "Delete App", msg, "OK");
    }
    return true;
}

/* ---- The menu of a held icon ------------------------------------------------------------ */

/* " Needs: GPS. Uses: Camera." from the manifest's "uses"; "" without. */
static void uses_text(const pkg_info_t *p, char *out, size_t cap)
{
    out[0] = '\0';
    for (int pass = 0; pass < 2; pass++) {
        uint32_t set = pass ? p->uses : p->needs;
        bool first = true;
        for (int f = 1; f < PDA_FEAT_COUNT; f++) {
            if (set & HAL_FEAT(f)) {
                size_t l = strlen(out);
                snprintf(out + l, cap - l, "%s%s", first ? (pass ? " Uses: " : " Needs: ") : ", ",
                         part_title(f));
                first = false;
            }
        }
        size_t l = strlen(out);
        if (!first) {
            snprintf(out + l, cap - l, ".");
        }
    }
}

static void show_info(const os_app_t *app)
{
    const pkg_t *p = pkg_of(app);
    int cat = launcher_db_app_cat(app->name);
    const char *cname = cat == LDB_UNFILED ? tr("Unfiled") : launcher_cat_shown(cat);
    char msg[520], uses[120] = "";
    if (p) {
        uses_text(&p->info, uses, sizeof(uses));
    }
    if (p && (p->info.net || p->info.records || p->info.tracks || p->info.mic)) {
        /* revisions 29, 31, 32 and 39: the user's answers, and a way to change them */
        unsigned kb = (unsigned)((p->bytes + 1023u) / 1024u);
        static const char *const words[] = {"it will ask first", "not allowed", "allowed"};
        typedef struct {
            const char *what, *button;
            int (*get)(const char *);
            void (*set)(const char *, int);
        } perm_t;
        perm_t perm[6];
        int np = 0;
        if (p->info.net) {
            perm[np++] = (perm_t){"Network", "Network", appnet_perm, appnet_set_perm};
        }
        if (p->info.records) {
            perm[np++] = (perm_t){"Calendar, contacts, to-dos and expenses", "Records",
                                  pda_records_perm, pda_records_set_perm};
        }
        if (p->info.tracks) {
            perm[np++] = (perm_t){"GPS tracks", "Tracks", pda_tracks_perm, pda_tracks_set_perm};
        }
        if (p->info.mic) {
            perm[np++] = (perm_t){"Microphone", "Microphone", pda_mic_perm, pda_mic_set_perm};
        }
        if (p->info.ble) {
            perm[np++] = (perm_t){"Bluetooth devices", "Bluetooth", pda_ble_perm, pda_ble_set_perm};
        }
        if (p->info.background) {
            perm[np++] = (perm_t){"Running while off", "Background", remind_perm, remind_set_perm};
        }
        if (sb_perm(p->info.id) >= 0) { /* it asked to show icons in the title row */
            perm[np++] = (perm_t){"Icons in the title row", "Title Row", sb_perm, sb_set_perm};
        }
        int v[6];
        char perms[200] = "";
        for (int i = 0; i < np; i++) {
            v[i] = perm[i].get(p->info.id);
            size_t l = strlen(perms);
            snprintf(perms + l, sizeof(perms) - l, " %s: %s.", perm[i].what, words[v[i] + 1]);
        }
        snprintf(msg, sizeof(msg),
                 "Version %s%s%s. A %s app on the memory card, %u KB with its files. Category: "
                 "%s.%s%s",
                 p->info.version[0] ? p->info.version : "?", p->info.author[0] ? ", by " : "",
                 p->info.author, p->info.native[0] ? "native" : "Lua", kb,
                 cname ? cname : "Unfiled", uses, perms);
        char buttons[64] = "OK";
        if (np <= 2) {
            for (int i = 0; i < np; i++) {
                size_t l = strlen(buttons);
                snprintf(buttons + l, sizeof(buttons) - l, "|%s %s", v[i] > 0 ? "Block" : "Allow",
                         perm[i].button);
            }
        } else {
            snprintf(buttons, sizeof(buttons), "OK|Change...");
        }
        int b = ui_alert(UI_ALERT_INFO, launcher_app_title(app), msg, buttons);
        if (b >= 1 && np > 2) {
            char items[6][48];
            const char *list[6];
            for (int i = 0; i < np; i++) {
                /* (a long name, as the records', by its button's word: the list is narrow) */
                const char *name = strlen(perm[i].what) > 30 ? perm[i].button : perm[i].what;
                snprintf(items[i], sizeof(items[i]), "%s %s", v[i] > 0 ? "Block" : "Allow", name);
                list[i] = items[i];
            }
            b = ui_choose("Change", list, np, -1) + 1;
        }
        if (b >= 1 && b <= np) {
            perm[b - 1].set(p->info.id, v[b - 1] > 0 ? 0 : 1);
        }
        return;
    }
    if (p) {
        unsigned kb = (unsigned)((p->bytes + 1023u) / 1024u);
        snprintf(msg, sizeof(msg),
                 "Version %s%s%s. A %s app on the memory card, %u KB with its files. It uses "
                 "version %u of the app interface. Category: %s.%s",
                 p->info.version[0] ? p->info.version : "?", p->info.author[0] ? ", by " : "",
                 p->info.author, p->info.native[0] ? "native" : "Lua", kb, (unsigned)p->info.api,
                 cname ? cname : "Unfiled", uses);
    } else {
        snprintf(msg, sizeof(msg), tr("Built into the system: it can't be deleted. Category: %s."),
                 cname ? cname : "Unfiled");
    }
    ui_alert(UI_ALERT_INFO, launcher_app_title(app), msg, "OK");
}

/* Packs the package's folder into the beam (os/beam_app.c). */
static int fill_pkg(char *out, int cap, void *ctx)
{
    char dir[HAL_FS_PATH_MAX];
    pkg_dir(((const pkg_info_t *)ctx)->id, dir, sizeof(dir));
    return beam_app_pack(dir, out, cap);
}

/* Beam...: the app to another Almanac (never its data). */
static void beam_pkg(const pkg_info_t *info)
{
    beam_send_app(info->id, info->name[0] ? info->name : info->id, info->version, fill_pkg,
                  (void *)info);
}

bool launcher_app_options(const os_app_t *app)
{
    enum { O_INFO, O_FAVORITE, O_CATEGORY, O_SETTINGS, O_BEAM, O_DELETE, O_STOP };
    const pkg_t *p = pkg_of(app);
    const char *items[7];
    int what[7], n = 0;
    items[n] = "Info";
    what[n++] = O_INFO;
    bool fav = launcher_db_favorite(app->name);
    if (launcher_db_writable()) {
        items[n] = fav ? "Remove from Favorites" : "Add to Favorites";
        what[n++] = O_FAVORITE;
    }
    items[n] = "Category...";
    what[n++] = O_CATEGORY;
    if (p ? p->info.has_settings : app->settings != NULL) {
        items[n] = "Settings...";
        what[n++] = O_SETTINGS;
    }
    if (p) {
        items[n] = "Beam...";
        what[n++] = O_BEAM;
        items[n] = "Delete...";
        what[n++] = O_DELETE;
    }
    const char *stop = app->bg_label && app->bg_stop ? app->bg_label() : NULL;
    if (stop) {
        items[n] = stop;
        what[n++] = O_STOP;
    }
    int k = ui_row_menu(items, n);
    if (k < 0) {
        return false;
    }
    switch (what[k]) {
    case O_INFO:
        show_info(app);
        return false;
    case O_FAVORITE:
        launcher_db_set_favorite(app->name, !fav);
        launcher_db_save();
        return true;
    case O_CATEGORY: {
        const os_app_t *one[1] = {app};
        launcher_assign_categories(one, 1);
        return true;
    }
    case O_SETTINGS:
        if (p) {
            appset_dialog(p->info.id, launcher_app_title(app));
        } else {
            app->settings();
        }
        return false;
    case O_BEAM:
        beam_pkg(&p->info);
        return false;
    case O_DELETE:
        return delete_pkg(&p->info);
    case O_STOP: {
        char msg[96];
        snprintf(msg, sizeof(msg), tr("%s now?"), tr(stop));
        if (ui_alert(UI_ALERT_CONFIRM, launcher_app_title(app), msg, "Yes|No") == 0) {
            app->bg_stop();
        }
        return false;
    }
    default:
        return false;
    }
}
