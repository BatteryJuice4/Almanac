/*
 * statusbar.c — apps' icons for the launcher's title row (statusbar.h, pda.h revision 42).
 */
#include "os/statusbar.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/app_perm.h"
#include "os/fs.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "os/tr.h"

#define TAG "status"

static sb_item_t s_item[SB_MAX];
static int s_n;
static bool s_loaded, s_dirty;
static struct {
    char app[32];
    int id;
} s_tapped = {"", -1};

/* Tabs and line breaks would break the file's lines. */
static void clean(char *s, int cap)
{
    s[cap - 1] = '\0';
    for (char *p = s; *p; p++) {
        *p = *p == '\t' || *p == '\n' || *p == '\r' ? ' ' : *p;
    }
}

static int hexv(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                                 : -1;
}

static void load(void)
{
    if (s_loaded) {
        return;
    }
    s_loaded = true;
    s_n = 0;
    fs_reader_t r;
    if (fs_reader_open(&r, SB_FILE) < 0) {
        return;
    }
    char line[200];
    while (s_n < SB_MAX && fs_reader_line(&r, line, sizeof(line)) >= 0) {
        char *f[8];
        int n = 0;
        for (char *p = line; n < 8;) {
            f[n++] = p;
            p = strchr(p, '\t');
            if (!p) {
                break;
            }
            *p++ = '\0';
        }
        bool name_ok = f[0][0] == '@' ? f[0][1] != '\0' && pkg_valid_id(f[0] + 1) : pkg_valid_id(f[0]);
        if (n < 7 || strlen(f[0]) >= sizeof(s_item[0].app) || !name_ok || strlen(f[5]) != 64) {
            continue; /* not ours, or damaged */
        }
        sb_item_t *it = &s_item[s_n];
        memset(it, 0, sizeof(*it));
        snprintf(it->app, sizeof(it->app), "%s", f[0]);
        int id = atoi(f[1]);
        bool ok = id >= 0 && id < SB_PER_APP;
        for (int i = 0; i < 32 && ok; i++) {
            int a = hexv(f[5][2 * i]), b = hexv(f[5][2 * i + 1]);
            ok = a >= 0 && b >= 0;
            it->icon.bits[i] = (uint8_t)(a << 4 | b);
        }
        if (!ok) {
            continue;
        }
        it->id = (uint8_t)id;
        it->shown = f[2][0] == '1';
        it->side = f[3][0] == 'L' ? SB_LEFT : SB_RIGHT;
        it->icon.on = f[4][0] == '1';
        it->quiet = f[0][0] == '@'; /* until its app says */
        snprintf(it->icon.label, sizeof(it->icon.label), "%s", f[6]);
        snprintf(it->icon.text, sizeof(it->icon.text), "%s", n > 7 ? f[7] : "");
        s_n++;
    }
    fs_reader_close(&r);
}

void sb_reload(void)
{
    s_loaded = s_dirty = false;
    load();
}

int sb_count(void)
{
    load();
    return s_n;
}

const sb_item_t *sb_get(int i)
{
    load();
    return i >= 0 && i < s_n ? &s_item[i] : NULL;
}

static int find(const char *app, int id)
{
    load();
    for (int i = 0; i < s_n; i++) {
        if (s_item[i].id == id && !strcmp(s_item[i].app, app)) {
            return i;
        }
    }
    return -1;
}

bool sb_set(const char *app, int id, const pda_title_icon_t *icon)
{
    if (id < 0 || id >= SB_PER_APP || !icon || !app[0]) {
        return false;
    }
    int i = find(app, id);
    if (i < 0) {
        if (s_n >= SB_MAX) {
            LOG_W(TAG, "%s: no room for another icon", app);
            return false;
        }
        i = s_n++;
        memset(&s_item[i], 0, sizeof(s_item[i]));
        snprintf(s_item[i].app, sizeof(s_item[i].app), "%s", app);
        s_item[i].id = (uint8_t)id;
        s_item[i].shown = true;
        s_item[i].side = SB_RIGHT;
        s_dirty = true;
    }
    pda_title_icon_t c = *icon;
    clean(c.label, sizeof(c.label));
    clean(c.text, sizeof(c.text));
    c.on = c.on ? 1 : 0;
    memset(c.pad, 0, sizeof(c.pad));
    if (memcmp(&c, &s_item[i].icon, sizeof(c))) {
        s_item[i].icon = c;
        s_dirty = true;
    }
    return true;
}

static void drop(int i)
{
    memmove(&s_item[i], &s_item[i + 1], (size_t)(s_n - i - 1) * sizeof(s_item[0]));
    s_n--;
    s_dirty = true;
}

bool sb_clear(const char *app, int id)
{
    int i = find(app, id);
    if (i < 0) {
        return false;
    }
    drop(i);
    return true;
}

void sb_forget_app(const char *app)
{
    load();
    for (int i = s_n - 1; i >= 0; i--) {
        if (!strcmp(s_item[i].app, app)) {
            drop(i);
        }
    }
    sb_save();
}

void sb_choose(int i, bool shown, int side)
{
    if (i >= 0 && i < s_n && (s_item[i].shown != shown || s_item[i].side != side)) {
        s_item[i].shown = shown;
        s_item[i].side = (uint8_t)(side == SB_LEFT ? SB_LEFT : SB_RIGHT);
        s_dirty = true;
    }
}

void sb_tap(int i)
{
    const sb_item_t *it = sb_get(i);
    if (it && sb_is_system(it)) {
        if (it->sys) {
            os_switch_app(it->sys);
        }
        return;
    }
    const pkg_t *p = it ? pkg_find(it->app) : NULL;
    if (!p) {
        return;
    }
    snprintf(s_tapped.app, sizeof(s_tapped.app), "%s", it->app);
    s_tapped.id = it->id;
    os_switch_app(&p->app);
}

void sb_save(void)
{
    if (!s_dirty) {
        return;
    }
    fs_writer_t w;
    fs_mkdirs("/sd/PDA/apps");
    if (fs_writer_open(&w, SB_FILE) < 0) {
        return; /* no card: kept until there is one */
    }
    for (int i = 0; i < s_n; i++) {
        const sb_item_t *it = &s_item[i];
        char hex[65];
        for (int k = 0; k < 32; k++) {
            snprintf(hex + 2 * k, 3, "%02x", it->icon.bits[k]);
        }
        fs_writer_printf(&w, "%s\t%d\t%d\t%c\t%d\t%s\t%s\t%s\n", it->app, it->id, it->shown,
                         it->side == SB_LEFT ? 'L' : 'R', it->icon.on, hex, it->icon.label, it->icon.text);
    }
    if (fs_writer_commit(&w) == 0) {
        s_dirty = false;
    }
}

void sb_app_stopped(const os_app_t *a)
{
    if (pkg_of(a)) {
        s_tapped.app[0] = '\0';
        s_tapped.id = -1;
    }
    sb_save();
}

/* ---- Built-in apps ---- */

bool sb_is_system(const sb_item_t *it)
{
    return it && it->app[0] == '@';
}

void sb_system(const os_app_t *app, int id, const pda_title_icon_t *icon)
{
    char name[32];
    snprintf(name, sizeof(name), "@%s", app->name);
    int i = find(name, id);
    if (i < 0 && (!icon || !sb_set(name, id, icon))) {
        return;
    }
    i = find(name, id);
    if (icon) {
        sb_set(name, id, icon);
    }
    s_item[i].sys = app;
    s_item[i].quiet = icon == NULL;
}

bool sb_live(int i)
{
    const sb_item_t *it = sb_get(i);
    if (!it || !it->shown) {
        return false;
    }
    if (sb_is_system(it)) {
        return it->sys && !it->quiet;
    }
    return pkg_find(it->app) && sb_perm(it->app) == 1;
}

const char *sb_label(const sb_item_t *it)
{
    return sb_is_system(it) ? tr(it->icon.label) : it->icon.label;
}

const char *sb_app_name(const sb_item_t *it)
{
    if (sb_is_system(it)) {
        return it->sys ? tr(it->sys->title) : NULL;
    }
    const pkg_t *p = pkg_find(it->app);
    return !p ? NULL : p->info.name[0] ? p->info.name : p->info.id;
}

/* ---- pda.h ---- */

static bool asks(const pkg_info_t *info)
{
    (void)info;
    return true; /* any app may ask: the user answers */
}

static const app_perm_t s_perm = {
    "status", SB_PERM_FILE, "Title Row",
    "Allow %s to show icons next to the battery and Wi-Fi on the home screen? You can change this later in the app's Info and in Quick Buttons.",
    asks};

int sb_perm(const char *id)
{
    return app_perm_get(&s_perm, id);
}

void sb_set_perm(const char *id, int allowed)
{
    app_perm_set(&s_perm, id, allowed);
}

int pda_title_icon_set(int id, const pda_title_icon_t *icon)
{
    const char *app = pda_rt_id();
    if (id < 0 || id >= SB_PER_APP || !icon || !app[0]) {
        return PDA_E_INVAL;
    }
    if (!app_perm_allowed(&s_perm)) {
        return 0;
    }
    return sb_set(app, id, icon) ? 1 : 0;
}

int pda_title_icon_clear(int id)
{
    const char *app = pda_rt_id();
    return app[0] && sb_clear(app, id) ? 1 : 0;
}

int pda_title_icon_tapped(void)
{
    const char *app = pda_rt_id();
    return app[0] && !strcmp(app, s_tapped.app) ? s_tapped.id : -1;
}
