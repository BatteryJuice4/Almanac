/*
 * dbk_subs.c — Date Book's calendar subscriptions: the Subscriptions page (Options >
 * Subscriptions...), downloading, and a subscribed event's details (dbk_subs.h, dbk_sub.h).
 */
#include "apps/datebook/dbk_subs.h"

#include <stdio.h>
#include <string.h>

#include "apps/datebook/dbk_db.h"
#include "apps/datebook/dbk_sub.h"
#include "hal.h"
#include "os/air.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/store.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "ui/theme.h"

#define TAG "dbksubs"

/* ---- Downloading ---------------------------------------------------------------------- */

/* The calendar at s->url into its file, with the progress box open. False with why in err
 * ("" if cancelled). */
static bool download(const dbk_sub_t *s, char *err, int errcap)
{
    err[0] = '\0';
    char ics[HAL_FS_PATH_MAX], part[HAL_FS_PATH_MAX + 8];
    dbk_sub_ics_path(s->id, ics, sizeof(ics));
    snprintf(part, sizeof(part), "%s.part", ics);
    fs_mkdirs(DBK_SUB_DIR);
    size_t mark = os_app_heap_mark();
    store_get_t *g = os_app_alloc_raw(sizeof(store_get_t));
    if (!g) {
        snprintf(err, (size_t)errcap, "%s", tr("Not enough memory."));
        return false;
    }
    bool ok = false;
    if (!store_get(g, s->url, NULL, 0, part, DBK_SUB_FILE_MAX)) {
        snprintf(err, (size_t)errcap, "%s",
                 hal_wifi_state() != HAL_WIFI_CONNECTED ? tr("Wi-Fi is not connected.")
                                                         : tr("That address can't be used."));
        goto out;
    }
    evt_t e;
    while (g->state == STORE_GET_BUSY) {
        if (!ui_modal_get(&e, 100)) {
            store_get_cancel(g);
            break;
        }
        if (store_get_handle(g, &e)) {
            char what[64];
            snprintf(what, sizeof(what), tr("%s: %d KB"), s->name, store_get_bytes(g) / 1024);
            ui_progress_draw(-1, what);
            continue;
        }
        if (e.type == EVT_NIL) {
            store_get_tick(g);
        } else {
            ui_progress_event(&e);
        }
        if (ui_progress_cancelled()) {
            store_get_cancel(g);
            break;
        }
    }
    if (g->state != STORE_GET_DONE || g->http.status != 200) {
        if (g->state == STORE_GET_DONE || g->http.status) {
            snprintf(err, (size_t)errcap, tr("The server answered %d."), g->http.status);
        } else if (!ui_progress_cancelled()) {
            snprintf(err, (size_t)errcap, "%s", tr("The calendar couldn't be downloaded."));
        }
        hal_fs_remove(part);
        goto out;
    }
    /* A calendar? (a web page, a sign-in form, are not) */
    char head[64];
    int fd = hal_fs_open(part, HAL_FS_READ);
    int n = fd >= 0 ? hal_fs_read(fd, head, sizeof(head) - 1) : -1;
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    head[n > 0 ? n : 0] = '\0';
    const char *h = head;
    if (!strncmp(h, "\xEF\xBB\xBF", 3)) {
        h += 3;
    }
    while (*h == ' ' || *h == '\r' || *h == '\n' || *h == '\t') {
        h++;
    }
    if (strncmp(h, "BEGIN:VCALENDAR", 15)) {
        snprintf(err, (size_t)errcap, "%s", tr("That address isn't a calendar."));
        hal_fs_remove(part);
        goto out;
    }
    hal_fs_remove(ics);
    if (hal_fs_rename(part, ics) < 0) {
        snprintf(err, (size_t)errcap, "%s", tr("The card can't be written."));
        goto out;
    }
    ok = true;
out:
    os_app_heap_release(mark);
    return ok;
}

/* Downloads (and reads) the subscriptions chosen in `which` (bit per index); the list is
 * saved. Returns how many changed; errors shown after. */
static int refresh(dbk_sub_t *subs, int n, uint32_t which)
{
    if (air_on()) {
        ui_alert(UI_ALERT_INFO, tr("Subscriptions"), tr("Airplane mode is on."), "OK");
        return 0;
    }
    int done = 0;
    char err[96] = "", first_err[160] = "";
    ui_progress_open(tr("Subscriptions"), tr("Downloading..."));
    for (int i = 0; i < n; i++) {
        if (!(which & (1u << i))) {
            continue;
        }
        char what[64];
        snprintf(what, sizeof(what), tr("Downloading %s..."), subs[i].name);
        ui_progress_draw(-1, what);
        if (download(&subs[i], err, sizeof(err))) {
            subs[i].updated = hal_rtc_get();
            ui_progress_draw(-1, tr("Reading..."));
            dbk_sub_compile(subs[i].id);
            done++;
        } else if (!err[0]) {
            break; /* cancelled */
        } else if (!first_err[0]) {
            snprintf(first_err, sizeof(first_err), "%s: %s", subs[i].name, err);
        }
        if (ui_progress_cancelled()) {
            break;
        }
    }
    ui_progress_close();
    dbk_sub_save(subs, n);
    if (first_err[0]) {
        ui_alert(UI_ALERT_WARNING, tr("Subscriptions"), first_err, "OK");
    }
    return done;
}

bool dbk_subs_refresh_due(void)
{
    size_t mark = os_app_heap_mark();
    dbk_sub_t *subs = os_app_alloc_raw(sizeof(dbk_sub_t) * DBK_SUB_MAX);
    int n = subs ? dbk_sub_list(subs, DBK_SUB_MAX) : 0;
    if (!n) {
        os_app_heap_release(mark);
        return false;
    }
    bool changed = false;
    uint32_t due = 0;
    int64_t now = hal_rtc_get();
    for (int i = 0; i < n; i++) {
        if (dbk_sub_due(&subs[i], now)) {
            due |= 1u << i;
        }
    }
    if (due && hal_wifi_state() == HAL_WIFI_CONNECTED && !air_on()) {
        changed = refresh(subs, n, due) > 0;
    }
    os_app_heap_release(mark);
    return dbk_sub_compile_stale() || changed;
}

/* ---- The page ------------------------------------------------------------------------- */

enum { ID_LIST = 1, ID_DONE, ID_ADD, ID_REFRESH, ID_HINT };

static dbk_sub_t *s_subs; /* DBK_SUB_MAX, on the app heap while the page is open */
static int s_n;
static char s_items_buf[DBK_SUB_MAX][DBK_SUB_NAME_MAX + 32];
static const char *s_items[DBK_SUB_MAX];
static uint8_t s_checks[1];
static ui_list_t s_list = {s_items, 0, -1, 0, NULL, s_checks};
static ui_widget_t s_w[] = {
    {ID_LIST, UI_LIST, UI_F_HOLD, {4, 22, 232, 156}, NULL, NULL, 0, &s_list, UI_A_FILL, UI_S_LIST_CHECKS},
    {ID_HINT, UI_LABEL, 0, {4, 182, 232, 34}, NULL, NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE, UI_S_LABEL_WRAP},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_ADD, UI_BUTTON, 0, {50, 220, 46, 18}, "Add...", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_REFRESH, UI_BUTTON, 0, {102, 220, 56, 18}, "Refresh", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Subscriptions", .widgets = s_w, .count = 5, .track = -1};

static void when_text(int64_t t, char *out, int cap)
{
    if (t <= 0) {
        snprintf(out, (size_t)cap, "%s", tr("not yet"));
        return;
    }
    int64_t local = tz_now() + (t - hal_rtc_get());
    int y, m, d;
    dt_civil_from_days(dt_day_of(local), &y, &m, &d);
    if (dt_day_of(local) == dt_day_of(tz_now())) {
        int s = (int)(((local % 86400) + 86400) % 86400);
        dt_format_time(s / 3600, s / 60 % 60, out, cap);
    } else {
        dt_format_month_day(m, d, out, cap);
    }
}

static void fill(void)
{
    s_list.count = (int16_t)s_n;
    s_checks[0] = 0;
    for (int i = 0; i < s_n; i++) {
        char when[24];
        when_text(s_subs[i].updated, when, sizeof(when));
        snprintf(s_items_buf[i], sizeof(s_items_buf[i]), "%s (%s)", s_subs[i].name, when);
        s_items[i] = s_items_buf[i];
        if (s_subs[i].shown) {
            s_checks[0] |= (uint8_t)(1u << i);
        }
    }
    s_w[1].text = s_n ? tr("Tick the calendars to show. Hold one for more.")
                      : tr("Calendars from the web, shown beside yours. Tap Add... and give the address.");
}

static int free_id(void)
{
    for (int id = 1; id < 256; id++) {
        bool used = false;
        for (int i = 0; i < s_n; i++) {
            used = used || s_subs[i].id == id;
        }
        if (!used) {
            return id;
        }
    }
    return 0;
}

static void add(void)
{
    if (s_n >= DBK_SUB_MAX) {
        ui_alert(UI_ALERT_INFO, tr("Subscriptions"), tr("There are eight already: delete one first."), "OK");
        return;
    }
    char url[DBK_SUB_URL_MAX] = "";
    if (!ui_prompt(tr("Add Subscription"), tr("The calendar's address (https:// or webcal://):"), url,
                   sizeof(url))) {
        return;
    }
    dbk_sub_t s;
    memset(&s, 0, sizeof(s));
    if (!dbk_sub_url(url, s.url, sizeof(s.url))) {
        ui_alert(UI_ALERT_WARNING, tr("Subscriptions"),
                 tr("That isn't a calendar's address. It starts with https:// or webcal://."), "OK");
        return;
    }
    s.id = (uint8_t)free_id();
    s.shown = true;
    s.every = 24;
    const char *host = strstr(s.url, "://") + 3; /* a name until the calendar gives its own */
    int k = 0;
    while (host[k] && host[k] != '/' && k < DBK_SUB_NAME_MAX - 1) {
        s.name[k] = host[k];
        k++;
    }
    dbk_sub_forget(s.id);
    s_subs[s_n++] = s;
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        dbk_sub_save(s_subs, s_n);
        ui_alert(UI_ALERT_INFO, tr("Subscriptions"),
                 tr("Added. It is downloaded when Wi-Fi is connected: Refresh then."), "OK");
        return;
    }
    if (refresh(s_subs, s_n, 1u << (s_n - 1)) > 0) {
        dbk_sub_t *n = &s_subs[s_n - 1];
        if (dbk_sub_file_name(n->id, n->name, sizeof(n->name))) {
            dbk_sub_save(s_subs, s_n);
        }
    }
}

static void row_menu(int i)
{
    static const char *const every_items[] = {"Only When I Ask", "Every 6 Hours", "Every Day",
                                              "Every Week"};
    static const int16_t every_hours[] = {0, 6, 24, 24 * 7};
    const char *items[4] = {tr("Refresh"), tr("Rename..."), tr("Update How Often..."), tr("Delete...")};
    int k = ui_row_menu(items, 4);
    dbk_sub_t *s = &s_subs[i];
    if (k == 0) {
        refresh(s_subs, s_n, 1u << i);
    } else if (k == 1) {
        char name[DBK_SUB_NAME_MAX];
        snprintf(name, sizeof(name), "%s", s->name);
        if (ui_prompt(tr("Rename"), tr("Name:"), name, sizeof(name)) && name[0]) {
            snprintf(s->name, sizeof(s->name), "%s", name);
            dbk_sub_save(s_subs, s_n);
        }
    } else if (k == 2) {
        const char *shown[4];
        int sel = 2;
        for (int j = 0; j < 4; j++) {
            shown[j] = tr(every_items[j]);
            sel = every_hours[j] == s->every ? j : sel;
        }
        int c = ui_choose(tr("Update How Often"), shown, 4, sel);
        if (c >= 0 && c < 4) {
            s->every = every_hours[c];
            dbk_sub_save(s_subs, s_n);
        }
    } else if (k == 3) {
        char msg[128];
        snprintf(msg, sizeof(msg), tr("Delete the subscription \"%s\"? Its events leave Date Book."), s->name);
        if (ui_alert(UI_ALERT_CONFIRM, tr("Delete Subscription"), msg, "Delete|Cancel") == 0) {
            dbk_sub_forget(s->id);
            memmove(&s_subs[i], &s_subs[i + 1], (size_t)(s_n - i - 1) * sizeof(dbk_sub_t));
            s_n--;
            dbk_sub_save(s_subs, s_n);
        }
    }
}

bool dbk_subs_page(void)
{
    size_t mark = os_app_heap_mark();
    s_subs = os_app_alloc_raw(sizeof(dbk_sub_t) * DBK_SUB_MAX);
    if (!s_subs) {
        return false;
    }
    s_n = dbk_sub_list(s_subs, DBK_SUB_MAX);
    bool changed = false;
    s_list.sel = -1;
    fill();
    ui_form_layout(&s_form);
    ui_form_draw(&s_form);
    evt_t e;
    while (ui_modal_get(&e, 100)) { /* ticks for holding a row */
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_form);
            continue;
        }
        if (ui_form_handle(&s_form, &e)) {
            continue;
        }
        bool redraw = true;
        if (e.type == EVT_LST_SELECT && e.ctl.id == ID_LIST && e.ctl.value >= 0 && e.ctl.value < s_n) {
            s_subs[e.ctl.value].shown = (s_checks[0] >> e.ctl.value) & 1;
            dbk_sub_save(s_subs, s_n);
            s_list.sel = -1;
        } else if (e.type == EVT_ROW_HOLD && e.ctl.id == ID_LIST && e.ctl.value < s_n) {
            row_menu(e.ctl.value);
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_ADD) {
            add();
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_REFRESH) {
            if (!s_n) {
                redraw = false;
            } else {
                refresh(s_subs, s_n, (1u << s_n) - 1);
            }
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == ID_DONE) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        } else {
            redraw = false;
        }
        if (redraw) {
            changed = true;
            fill();
            ui_form_draw(&s_form);
        }
    }
    ui_form_closed(&s_form);
    os_app_heap_release(mark);
    s_subs = NULL;
    return changed;
}

/* ---- A subscribed event --------------------------------------------------------------- */

void dbk_subs_show(uint32_t ref)
{
    const dbk_sub_occ_t *o = dbk_sub_get(ref);
    if (!o) {
        return;
    }
    char msg[DBK_SUB_NOTE_MAX + 200], when[64], t0[16], t1[16];
    int y, m, d;
    dt_civil_from_days(o->day, &y, &m, &d);
    dt_format_date_wday(y, m, d, when, sizeof(when));
    if (o->start != DBK_UNTIMED) {
        dt_format_time(o->start / 60 % 24, o->start % 60, t0, sizeof(t0));
        size_t l = strlen(when);
        if (o->end > o->start) {
            dt_format_time(o->end / 60 % 24, o->end % 60, t1, sizeof(t1));
            snprintf(when + l, sizeof(when) - l, ", %s - %s", t0, t1);
        } else {
            snprintf(when + l, sizeof(when) - l, ", %s", t0);
        }
    }
    const char *sum = dbk_sub_summary(ref), *note = dbk_sub_note(ref);
    snprintf(msg, sizeof(msg), "%s\n%s%s%s", *sum ? sum : tr("(no description)"), when, *note ? "\n\n" : "",
             note);
    ui_alert(UI_ALERT_INFO, dbk_sub_cal_name(ref), msg, "OK");
}
