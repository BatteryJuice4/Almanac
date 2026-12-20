/*
 * open.c — links, files and text handed to the app that takes them (open.h).
 */
#include "os/call.h"
#include "os/open.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "hal.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "os/tr.h"
#include "ui/form.h"

#define TAG "open"

static struct {
    open_kind_t kind;            /* 0: nothing waiting */
    char app[PKG_ID_MAX + 1];    /* for this app (os_app_t.name) */
    char text[PDA_SHARE_MAX];
} s_in;

static bool same_ci(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

/* The link's scheme with its ':' ("mailto:"), or the file's extension with its '.'; the
 * length, 0 for none. */
static size_t key_of(const char *what, open_kind_t kind, const char **key)
{
    if (kind == OPEN_URL) {
        const char *c = strchr(what, ':');
        *key = what;
        return c && c > what && c - what < 16 ? (size_t)(c - what) + 1 : 0;
    }
    const char *slash = strrchr(what, '/'), *dot = strrchr(what, '.');
    if (!dot || (slash && dot < slash) || !dot[1]) {
        return 0;
    }
    *key = dot;
    return strlen(dot);
}

/* Does a list of "scheme:" and ".ext" lines, one per line, hold the key? */
static bool in_list(const char *list, const char *key, size_t n)
{
    for (const char *p = list; p && *p;) {
        size_t len = strcspn(p, "\n");
        if (len == n && same_ci(p, key, n)) {
            return true;
        }
        p += len + (p[len] == '\n');
    }
    return false;
}

static bool looks_like_url(const char *what)
{
    const char *c = strchr(what, ':');
    if (!c || c == what || what[0] == '/') {
        return false;
    }
    for (const char *p = what; p < c; p++) {
        if (!isalnum((unsigned char)*p) && *p != '+' && *p != '-' && *p != '.') {
            return false;
        }
    }
    return true;
}

static void hand(const os_app_t *app, open_kind_t kind, const char *what)
{
    s_in.kind = kind;
    snprintf(s_in.app, sizeof(s_in.app), "%s", app->name);
    snprintf(s_in.text, sizeof(s_in.text), "%s", what);
    LOG_I(TAG, "%s to '%s'", kind == OPEN_TEXT ? "text" : kind == OPEN_URL ? "link" : "file", app->name);
    os_switch_app(app);
}

/* The apps offered: built-in first, then card apps; the user chooses among two or more. */
static int offer(const char *title, const os_app_t *const *apps, int n, open_kind_t kind, const char *what)
{
    if (n == 0) {
        return PDA_E_NOENT;
    }
    int k = 0;
    if (n > 1) {
        const char *names[OPEN_CHOICES];
        for (int i = 0; i < n; i++) {
            names[i] = tr(apps[i]->title);
        }
        k = ui_choose(tr(title), names, n, 0);
        if (k < 0) {
            return 0;
        }
    }
    hand(apps[k], kind, what);
    return 1;
}

int open_thing(const char *what)
{
    if (os_background()) {
        return PDA_E_DENIED; /* nobody to show it to */
    }
    if (!what || !what[0] || strlen(what) >= PDA_SHARE_MAX) {
        return PDA_E_INVAL;
    }
    open_kind_t kind = looks_like_url(what) ? OPEN_URL : OPEN_FILE;
    const char *key = NULL;
    size_t n = key_of(what, kind, &key);
    const os_app_t *apps[OPEN_CHOICES];
    int count = 0;
    const os_app_t *me = os_current_app();
    if (kind == OPEN_FILE) {
        /* A built-in app's own file (a memo, a book, a photo): it takes it, as in Files. */
        for (int i = 0; i < apps_builtin_count; i++) {
            const os_app_t *a = apps_builtin[i];
            if (a->open_file && a != me && a->open_file(what)) {
                LOG_I(TAG, "file to '%s'", a->name);
                os_switch_app(a);
                return 1;
            }
        }
    } else {
        for (int i = 0; i < apps_builtin_count && count < OPEN_CHOICES; i++) {
            const os_app_t *a = apps_builtin[i];
            if (a->opens && a != me && !((a->flags & OS_APP_NEEDS_CALLS) && !call_can()) && n && in_list(a->opens, key, n)) {
                apps[count++] = a;
            }
        }
    }
    char list[PKG_OPENS_MAX];
    for (int i = 0; i < pkg_count() && count < OPEN_CHOICES && n; i++) {
        const pkg_t *p = pkg_get(i);
        if (p->info.opens && &p->app != me) {
            pkg_read_opens(p->info.id, list, sizeof(list));
            if (in_list(list, key, n)) {
                apps[count++] = &p->app;
            }
        }
    }
    return offer("Open With", apps, count, kind, what);
}

int open_share(const char *text)
{
    if (os_background()) {
        return PDA_E_DENIED;
    }
    if (!text || !text[0] || strlen(text) >= PDA_SHARE_MAX) {
        return PDA_E_INVAL;
    }
    const os_app_t *apps[OPEN_CHOICES];
    int count = 0;
    const os_app_t *me = os_current_app();
    for (int i = 0; i < apps_builtin_count && count < OPEN_CHOICES; i++) {
        const os_app_t *a = apps_builtin[i];
        if ((a->flags & OS_APP_RECEIVES) && a != me) {
            apps[count++] = a;
        }
    }
    for (int i = 0; i < pkg_count() && count < OPEN_CHOICES; i++) {
        const pkg_t *p = pkg_get(i);
        if (p->info.receives_text && &p->app != me) {
            apps[count++] = &p->app;
        }
    }
    if (count == 1) { /* still asked: the user should see where it goes */
        const char *names[1] = {tr(apps[0]->title)};
        if (ui_choose(tr("Send To"), names, 1, 0) < 0) {
            return 0;
        }
        hand(apps[0], OPEN_TEXT, text);
        return 1;
    }
    return offer("Send To", apps, count, OPEN_TEXT, text);
}

const char *open_take(const os_app_t *app, open_kind_t *kind)
{
    if (!s_in.kind || strcmp(s_in.app, app->name)) {
        return NULL;
    }
    *kind = s_in.kind;
    s_in.kind = 0;
    return s_in.text; /* stays until something else is handed over */
}

static bool for_running_card_app(void)
{
    const pkg_t *p = pkg_of(os_current_app());
    return s_in.kind && p && !strcmp(s_in.app, p->info.id);
}

int open_launch_kind(void)
{
    if (!for_running_card_app()) {
        return -1;
    }
    return s_in.kind == OPEN_TEXT ? PDA_LAUNCH_SHARE : PDA_LAUNCH_OPEN;
}

int open_launch_text(char *out, int cap)
{
    if (!for_running_card_app()) {
        if (cap > 0) {
            out[0] = '\0';
        }
        return PDA_E_NOENT;
    }
    int n = (int)strlen(s_in.text);
    if (cap <= n) {
        return PDA_E_LIMIT;
    }
    memcpy(out, s_in.text, (size_t)n + 1);
    return n;
}

bool open_launch_file(const char *path)
{
    return path && path[0] == '/' && for_running_card_app() && s_in.kind == OPEN_FILE &&
           !strcmp(path, s_in.text);
}

void open_app_stopped(const os_app_t *app)
{
    if (s_in.kind && !strcmp(s_in.app, app->name)) {
        s_in.kind = 0; /* it had its chance */
    }
}

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* Decodes s[0..n) (%XX, and '+' as a space in a query) into out. */
static void decode(const char *s, size_t n, bool query, char *out, int cap)
{
    int o = 0;
    for (size_t i = 0; i < n && o < cap - 1; i++) {
        if (s[i] == '%' && i + 2 < n && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            out[o++] = (char)(hexval(s[i + 1]) * 16 + hexval(s[i + 2]));
            i += 2;
        } else {
            out[o++] = query && s[i] == '+' ? ' ' : s[i];
        }
    }
    out[o] = '\0';
}

void open_url_target(const char *url, char *out, int cap)
{
    const char *c = strchr(url, ':');
    const char *p = c ? c + 1 : url;
    decode(p, strcspn(p, "?"), false, out, cap);
}

void open_url_param(const char *url, const char *key, char *out, int cap)
{
    out[0] = '\0';
    const char *q = strchr(url, '?');
    size_t kn = strlen(key);
    for (const char *p = q ? q + 1 : NULL; p && *p;) {
        size_t len = strcspn(p, "&");
        if (len > kn && p[kn] == '=' && same_ci(p, key, kn)) {
            decode(p + kn + 1, len - kn - 1, true, out, cap);
            return;
        }
        p += len + (p[len] == '&');
    }
}

/* ---- pda.h revision 45 ---- */

int pda_open(const char *what)
{
    char path[HAL_FS_PATH_MAX];
    if (what && what[0] && !looks_like_url(what) && what[0] != '/') {
        /* the app's own file: in its folder */
        if (snprintf(path, sizeof(path), "%s/%s", pda_rt_data_dir(), what) >= (int)sizeof(path)) {
            return PDA_E_INVAL;
        }
        what = path;
    }
    return open_thing(what);
}

int pda_share(const char *text)
{
    return open_share(text);
}

int pda_launch_text(char *out, int cap)
{
    return open_launch_text(out, cap);
}
