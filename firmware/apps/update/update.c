/*
 * update.c — Settings ▸ Software Update (os/fwupd.h): this version, Check Now, download and
 * install, Restart Now, what is new, the weekly check by itself; Install from Card... for a
 * .fwu file, which Files also opens here.
 */
#include "apps/update/update.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/fs.h"
#include "os/fwupd.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum { ID_VERSION = 1, ID_STATUS, ID_BAR, ID_NOTES, ID_AUTO, ID_DONE, ID_ACT, ID_CANCEL };
enum { CMD_CARD = 1, CMD_ADDRESS, CMD_ABOUT };

#define FILES_MAX 16
#define FWIMG_NOTES_SHOWN (sizeof(((fwimg_manifest_t *)0)->notes) + 64)

static char s_version[64], s_status[200], s_notes[FWIMG_NOTES_SHOWN];
static ui_range_t s_bar = {0, 0, 100, 1};
static fwupd_state_t s_shown = (fwupd_state_t)-1;
static int s_shown_pct = -1;
static char s_open[HAL_FS_NAME_MAX * 2 + 8]; /* a file Files opened here */

static ui_widget_t s_w[] = {
    {ID_VERSION, UI_LABEL, 0, {4, 20, 232, 15}, s_version, &ui_font_bold, 0, NULL, UI_A_WIDE},
    {ID_STATUS, UI_LABEL, 0, {4, 38, 232, 54}, s_status, NULL, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {ID_BAR, UI_PROGRESS, 0, {4, 94, 232, 10}, NULL, NULL, 0, &s_bar, UI_A_WIDE},
    {ID_NOTES, UI_LABEL, 0, {4, 110, 232, 86}, s_notes, &ui_font_small, 0, NULL, UI_A_FILL,
     UI_S_LABEL_WRAP},
    {ID_AUTO, UI_CHECK, 0, {4, 200, 232, 15}, "Check for updates weekly", NULL, 0, NULL,
     UI_A_WIDE | UI_A_BOTTOM},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_ACT, UI_BUTTON, 0, {50, 220, 140, 18}, "Check Now", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {50, 220, 60, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};

static const ui_menu_item_t s_upd_items[] = {{CMD_CARD, "Install from Card...", 0},
                                             {CMD_ADDRESS, "Update Address...", 0}};
static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About Updates", 0}};
static const ui_menu_t s_menus[] = {{"Update", s_upd_items, 2}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_menubar = {s_menus, 2};

static ui_form_t s_form = {.title = "Software Update", .widgets = s_w, .count = 8, .menu = &s_menubar};

static void set_flags(uint16_t id, bool shown)
{
    ui_widget_t *w = ui_form_get(&s_form, id);
    w->flags = (uint8_t)(shown ? w->flags & ~UI_F_HIDDEN : w->flags | UI_F_HIDDEN);
}

static void show(void)
{
    hal_fw_id_t id;
    hal_fw_id(&id);
    snprintf(s_version, sizeof(s_version), tr("This version: %s"), id.version);
    fwupd_state_t st = fwupd_state();
    const fwimg_manifest_t *m = fwupd_manifest();
    const char *act = NULL;
    bool bar = false, notes = false, cancel = false;
    switch (st) {
    case FWUPD_CHECKING:
        snprintf(s_status, sizeof(s_status), "%s", tr("Looking for a new version..."));
        cancel = true;
        break;
    case FWUPD_CURRENT:
        snprintf(s_status, sizeof(s_status), "%s", tr("The Almanac is up to date."));
        act = "Check Now";
        break;
    case FWUPD_AVAILABLE:
        snprintf(s_status, sizeof(s_status), tr("Version %s can be installed. Your data stays as it is."),
                 m->version);
        act = "Download and Install";
        notes = true;
        break;
    case FWUPD_DOWNLOADING:
        snprintf(s_status, sizeof(s_status), tr("Downloading %s..."), m->version);
        bar = cancel = notes = true;
        break;
    case FWUPD_WRITING:
        snprintf(s_status, sizeof(s_status), tr("Installing %s. Keep the Almanac on."), m->version);
        bar = notes = true;
        break;
    case FWUPD_READY:
        snprintf(s_status, sizeof(s_status),
                 tr("%s is installed. It starts after a restart; if it doesn't start well, the "
                    "Almanac goes back to this version."),
                 m->version);
        act = "Restart Now";
        notes = true;
        break;
    case FWUPD_FAILED:
        snprintf(s_status, sizeof(s_status), "%s", tr(fwupd_error()));
        act = "Check Now";
        break;
    default:
        snprintf(s_status, sizeof(s_status), "%s",
                 fwupd_supported() ? tr("Tap Check Now to look for a new version.")
                                   : tr("This Almanac can only be updated over USB."));
        act = fwupd_supported() ? "Check Now" : NULL;
        break;
    }
    s_bar.value = (int16_t)fwupd_progress();
    s_notes[0] = '\0';
    if (notes && m->notes[0]) {
        snprintf(s_notes, sizeof(s_notes), tr("What's new in %s:"), m->version);
        size_t n = strlen(s_notes);
        snprintf(s_notes + n, sizeof(s_notes) - n, "\n%s", m->notes);
    }
    ui_form_get(&s_form, ID_ACT)->text = act;
    set_flags(ID_ACT, act != NULL);
    set_flags(ID_BAR, bar);
    set_flags(ID_CANCEL, cancel);
    ui_widget_t *a = ui_form_get(&s_form, ID_AUTO);
    a->flags = (uint8_t)((a->flags & ~UI_F_ON) | (fwupd_auto() ? UI_F_ON : 0));
    s_shown = st;
    s_shown_pct = s_bar.value;
    ui_form_draw(&s_form);
}

/* Files ending in .fwu at the card's top and in its PDA folder, sorted */
static void install(const char *path);

static void from_card(void)
{
    static char names[FILES_MAX][HAL_FS_NAME_MAX + 8];
    static const char *items[FILES_MAX];
    static const char *const dirs[] = {"/sd", "/sd/PDA"};
    int n = 0;
    for (int d = 0; d < 2 && n < FILES_MAX; d++) {
        int dh = hal_fs_dir_open(dirs[d]);
        hal_fs_entry_t e;
        while (dh >= 0 && n < FILES_MAX && hal_fs_dir_read(dh, &e) == 1) {
            size_t len = strlen(e.name);
            if (!e.is_dir && len > 4 && !strcmp(e.name + len - 4, ".fwu")) {
                snprintf(names[n], sizeof(names[n]), "%s%s", d ? "PDA/" : "", e.name);
                items[n] = names[n];
                n++;
            }
        }
        if (dh >= 0) {
            hal_fs_dir_close(dh);
        }
    }
    for (int i = 1; i < n; i++) { /* by name, the card's top first (folders list in any order) */
        char t[sizeof(names[0])];
        memcpy(t, names[i], sizeof(t));
        int j = i - 1;
        bool top = !strchr(t, '/');
        while (j >= 0 && ((!strchr(names[j], '/')) == top ? strcmp(names[j], t) > 0 : top)) {
            memcpy(names[j + 1], names[j], sizeof(t));
            j--;
        }
        memcpy(names[j + 1], t, sizeof(t));
    }
    if (!n) {
        ui_alert(UI_ALERT_INFO, "Install from SD Card",
                 "There is no update file (.fwu) at the top of the card or in its PDA folder.", "OK");
        return;
    }
    int k = ui_choose("Install from SD Card", items, n, -1);
    if (k >= 0) {
        char path[HAL_FS_NAME_MAX + 16];
        snprintf(path, sizeof(path), "/sd/%s", names[k]);
        install(path);
    }
}

/* A file from the card; an older version than this one only after a warning (user,
 * 2026-12-17: going back is allowed, but card apps may count on the newer system). */
static void install(const char *path)
{
    int rc = fwupd_install_file(path, false);
    os_set_timeout(250); /* the page follows the writing (EVT_NIL) */
    if (rc != FWUPD_OLDER) {
        return;
    }
    hal_fw_id_t id;
    hal_fw_id(&id);
    char msg[320];
    snprintf(msg, sizeof(msg),
             tr("Version %s is older than this one (%s). Some installed apps may need the newer "
                "version and stop working. Your data stays as it is. Install it anyway?"),
             fwupd_manifest()->version, id.version);
    if (ui_alert(UI_ALERT_WARNING, "Older Version", msg, "Install|Cancel") == 0) {
        fwupd_install_file(path, true);
    }
}

static void ask_address(void)
{
    char url[200];
    fwupd_address(url, sizeof(url));
    if (!ui_prompt("Update Address", "Where to look (empty: the usual place):", url, sizeof(url))) {
        return;
    }
    if (!fwupd_set_address(url)) {
        ui_alert(UI_ALERT_ERROR, "Update Address", "It must start with https://.", "OK");
    }
}

static void app_start(void)
{
    s_form.track = -1;
    if (s_open[0]) {
        install(s_open); /* a file opened from Files; the page says how it went */
        s_open[0] = '\0';
    }
    show();
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    if (e->type == EVT_NIL) {
        if (fwupd_state() != s_shown || fwupd_progress() != s_shown_pct) {
            show();
        }
        os_set_timeout(fwupd_state() == FWUPD_CHECKING || fwupd_state() == FWUPD_DOWNLOADING ||
                               fwupd_state() == FWUPD_WRITING
                           ? 250
                           : -1);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        if (e->ctl.id == CMD_CARD) {
            from_card();
        } else if (e->ctl.id == CMD_ADDRESS) {
            ask_address();
        } else if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "About Updates",
                     "A new version is checked for its maker's signature, then written beside the "
                     "one running. If it doesn't start well, the Almanac goes back to the old one. "
                     "Your data on the card is never touched.",
                     "OK");
        }
        show();
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_AUTO:
        fwupd_set_auto(e->ctl.value != 0);
        break;
    case ID_ACT:
        if (fwupd_state() == FWUPD_AVAILABLE) {
            fwupd_download();
        } else if (fwupd_state() == FWUPD_READY) {
            if (ui_alert(UI_ALERT_CONFIRM, "Restart Now",
                         "Restart into the new version? Open apps are closed first.",
                         "Restart|Cancel") == 0) {
                fwupd_restart(); /* this page is the only app running: nothing to save */
            }
        } else {
            fwupd_check();
        }
        show();
        os_set_timeout(250);
        break;
    case ID_CANCEL:
        fwupd_cancel();
        show();
        break;
    case ID_DONE:
        os_switch_app(&settings_app);
        break;
    default:
        break;
    }
}

static bool update_open_file(const char *path)
{
    size_t n = strlen(path);
    if (n < 5 || strcmp(path + n - 4, ".fwu") || n >= sizeof(s_open)) {
        return false;
    }
    strcpy(s_open, path); /* installed when the page starts */
    return true;
}

const os_app_t update_app = {
    .name = "update",
    .title = "Software Update",
    .start = app_start,
    .handle = app_handle,
    .open_file = update_open_file,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
