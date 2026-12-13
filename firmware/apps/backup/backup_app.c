/*
 * backup_app.c — Settings > Options > Backup...: the nightly copies on the card
 * (os/backup.h). Back Up Now makes one; tapping one shows what is in it, and the parts
 * checked there are put back.
 */
#include "apps/backup/backup_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/backup.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/tz.h"
#include "pda.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum { ID_ON = 1, ID_HINT, ID_LIST, ID_NONE, ID_NOW, ID_DONE };

#define ROWS (BACKUP_KEEP + 8)

static backup_item_t s_it[ROWS];
static char s_rows[ROWS][40];
static const char *s_items[ROWS];
static ui_list_t s_list = {s_items, 0, -1, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_ON, UI_CHECK, 0, {4, 20, 232, 15}, "Back up every night", NULL, 0, NULL, UI_A_WIDE},
    {ID_HINT, UI_LABEL, 0, {4, 38, 232, 36},
     "Addresses, events, to-dos, memos, expenses and settings, kept on the card. The last seven "
     "stay. Tap one to put it back.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {ID_LIST, UI_LIST, 0, {4, 78, 232, 134}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL,
     UI_S_LIST_COLUMNS},
    {ID_NONE, UI_LABEL, UI_F_CENTER, {4, 120, 232, 15}, "No backups yet.", NULL, 0, NULL, UI_A_WIDE},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_NOW, UI_BUTTON, 0, {50, 220, 90, 18}, "Back Up Now", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_form = {.title = "Backup", .widgets = s_w, .count = 6};

static void name_of(const backup_item_t *it, char *out, int cap)
{
    char date[24];
    dt_format_date_wday(it->year, it->month, it->day, date, sizeof(date));
    if (it->nth > 1) {
        snprintf(out, (size_t)cap, "%s, no. %d", date, it->nth);
    } else {
        snprintf(out, (size_t)cap, "%s", date);
    }
}

static void show(void)
{
    int n = backup_list(s_it, ROWS);
    for (int i = 0; i < n; i++) {
        char name[28];
        name_of(&s_it[i], name, sizeof(name));
        snprintf(s_rows[i], sizeof(s_rows[i]), "%s\t%u KB", name,
                 (unsigned)((s_it[i].size + 1023u) / 1024u));
        s_items[i] = s_rows[i];
    }
    s_list.count = (int16_t)n;
    s_list.sel = -1;
    ui_form_get(&s_form, ID_ON)->flags = backup_enabled() ? UI_F_ON : 0;
    ui_form_get(&s_form, ID_LIST)->flags = n ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_form, ID_NONE)->flags = (uint8_t)(UI_F_CENTER | (n ? UI_F_HIDDEN : 0));
    ui_form_draw(&s_form);
}

/* ---- What to put back ---- */

/* Returns the BACKUP_* bits checked, or 0 for Cancel. */
static unsigned ask_parts(const char *title, unsigned parts, int memos)
{
    enum { P_TEXT = 20, P_NOTE, P_OK, P_CANCEL };
    static char memo_text[32];
    static const char *const names[] = {"Address", "Date Book", "To Do List", memo_text, "Expenses",
                                        "Settings and launcher"};
    snprintf(memo_text, sizeof(memo_text), memos == 1 ? "%d memo" : "%d memos", memos);
    ui_widget_t w[10];
    memset(w, 0, sizeof(w));
    w[0] = (ui_widget_t){P_TEXT, UI_LABEL, 0, {6, 22, 228, 15}, "Put back from this backup:", &ui_font_bold};
    int16_t y = 42;
    for (int i = 0; i < 6; i++) {
        bool in = (parts >> i) & 1u;
        w[1 + i] = (ui_widget_t){(uint16_t)(i + 1), UI_CHECK, in ? 0 : UI_F_HIDDEN,
                                 {14, y, 220, 15}, names[i]};
        y = (int16_t)(y + (in ? 18 : 0)); /* only what is in it, without gaps */
    }
    w[7] = (ui_widget_t){P_NOTE, UI_LABEL, 0, {6, 154, 228, 48},
                         "They replace what is there now. That is backed up first, so you can go "
                         "back. Memos made since then stay.",
                         &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP};
    w[8] = (ui_widget_t){P_OK, UI_BUTTON, 0, {6, 220, 60, 18}, "Put Back", NULL, 0, NULL, UI_A_BOTTOM};
    w[9] = (ui_widget_t){P_CANCEL, UI_BUTTON, 0, {72, 220, 50, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM};
    ui_form_t f = {.title = title, .widgets = w, .count = 10, .track = -1};
    ui_form_draw(&f);
    unsigned got = 0;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && e.ctl.id == P_OK) {
            for (int i = 0; i < 6; i++) {
                got |= w[1 + i].flags & UI_F_ON ? 1u << i : 0;
            }
            if (got) {
                break;
            }
            ui_alert(UI_ALERT_INFO, "Put Back", "Check what to put back first.", "OK");
            ui_form_draw(&f);
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == P_CANCEL) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    ui_form_closed(&f);
    return got;
}

static void open_row(int row)
{
    unsigned parts;
    int memos;
    char name[28];
    name_of(&s_it[row], name, sizeof(name));
    if (backup_look(s_it[row].name, &parts, &memos) < 0 || !parts) {
        ui_alert(UI_ALERT_ERROR, "Backup", "This backup can't be read.", "OK");
        return;
    }
    unsigned got = ask_parts(name, parts, memos);
    if (!got) {
        return;
    }
    ui_progress_open("Backup", "Putting it back...");
    int rc = backup_restore(s_it[row].name, got);
    ui_progress_close();
    if (got & BACKUP_SETTINGS) { /* those that are read only once */
        ui_theme_set_color(cfg_get_bool("display.color", false));
        tz_init();
        alarm_rearm_all();
    }
    if (rc < 0) {
        ui_alert(UI_ALERT_ERROR, "Backup",
                 rc == HAL_FS_ENOSPC ? "The card is full: not everything could be put back."
                                     : "Not everything could be put back.",
                 "OK");
    } else {
        ui_alert(UI_ALERT_INFO, "Backup", "It is back as it was in this backup.", "OK");
    }
}

static void make_now(void)
{
    ui_progress_open("Backup", "Backing up...");
    int rc = backup_make(NULL);
    ui_progress_close();
    if (rc == 1) {
        ui_alert(UI_ALERT_INFO, "Backup", "Nothing has changed since the newest backup.", "OK");
    } else if (rc < 0) {
        ui_alert(UI_ALERT_ERROR, "Backup",
                 rc == HAL_FS_ENOSPC ? "The card is full." : "The backup could not be made.", "OK");
    }
}

/* ---- App ---- */

static void app_start(void)
{
    s_form.track = -1;
    s_list.top = 0;
    show();
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_ON) {
        backup_set_enabled(e->ctl.value != 0);
    } else if (e->type == EVT_LST_SELECT && e->ctl.value >= 0 && e->ctl.value < s_list.count) {
        open_row(e->ctl.value);
        show();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NOW) {
        make_now();
        show();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
        os_switch_app(&settings_app);
    }
}

const os_app_t backup_app = {
    .name = "backup",
    .title = "Backup",
    .start = app_start,
    .handle = app_handle,
    .flags = OS_APP_HIDDEN | OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_SYSTEM,
};
