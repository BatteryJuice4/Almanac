/*
 * glance.c — glance cards (glance.h, pda.h revision 51).
 */
#include "os/glance.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/cfg.h"
#include "os/fs.h"
#include "os/pda_rt.h"
#include "os/pkg.h"

#define TAG "glance"

typedef struct {
    char app[32];
    int64_t changed;
    char text[PDA_GLANCE_MAX + 1];
} card_t;

static card_t s_card[GLANCE_MAX];
static int s_n;
static bool s_loaded;

bool glance_on(void)
{
    return cfg_get_bool(GLANCE_KEY, false);
}

void glance_set_on(bool on)
{
    cfg_set_bool(GLANCE_KEY, on);
}

/* The text as written in the file and back. */
static void unescape(const char *in, char *out, int cap)
{
    int n = 0;
    for (const char *p = in; *p && n < cap - 1; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            out[n++] = *p == 'n' ? '\n' : *p;
        } else {
            out[n++] = *p;
        }
    }
    out[n] = '\0';
}

static void escape(const char *in, char *out, int cap)
{
    int n = 0;
    for (const char *p = in; *p && n < cap - 2; p++) {
        if (*p == '\n' || *p == '\\') {
            out[n++] = '\\';
            out[n++] = *p == '\n' ? 'n' : '\\';
        } else {
            out[n++] = *p;
        }
    }
    out[n] = '\0';
}

static void load(void)
{
    if (s_loaded) {
        return;
    }
    s_loaded = true;
    s_n = 0;
    fs_reader_t r;
    if (fs_reader_open(&r, GLANCE_FILE) < 0) {
        return;
    }
    char line[2 * PDA_GLANCE_MAX + 64];
    while (s_n < GLANCE_MAX && fs_reader_line(&r, line, sizeof(line)) >= 0) {
        char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t2) {
            continue;
        }
        *t1 = *t2 = '\0';
        if (!pkg_valid_id(line) || strlen(line) >= sizeof(s_card[0].app)) {
            continue; /* damaged */
        }
        card_t *c = &s_card[s_n++];
        memcpy(c->app, line, strlen(line) + 1); /* shorter than c->app: checked above */
        c->changed = strtoll(t1 + 1, NULL, 10);
        unescape(t2 + 1, c->text, sizeof(c->text));
    }
    fs_reader_close(&r);
}

void glance_reload(void)
{
    s_loaded = false;
    load();
}

static void save(void)
{
    fs_writer_t w;
    fs_mkdirs("/sd/PDA/apps");
    if (fs_writer_open(&w, GLANCE_FILE) < 0) {
        return; /* no card */
    }
    for (int i = 0; i < s_n; i++) {
        char t[2 * PDA_GLANCE_MAX + 1];
        escape(s_card[i].text, t, sizeof(t));
        fs_writer_printf(&w, "%s\t%lld\t%s\n", s_card[i].app, (long long)s_card[i].changed, t);
    }
    fs_writer_commit(&w);
}

static int find(const char *app)
{
    load();
    for (int i = 0; i < s_n; i++) {
        if (!strcmp(s_card[i].app, app)) {
            return i;
        }
    }
    return -1;
}

static void drop(int i)
{
    memmove(&s_card[i], &s_card[i + 1], (size_t)(s_n - i - 1) * sizeof(s_card[0]));
    s_n--;
}

bool glance_set(const char *app, const char *text, int64_t now)
{
    if (!app || !app[0] || strlen(app) >= sizeof(s_card[0].app)) {
        return false;
    }
    int i = find(app);
    if (!text || !text[0]) {
        if (i >= 0) {
            drop(i);
            save();
        }
        return true;
    }
    char t[PDA_GLANCE_MAX + 1];
    snprintf(t, sizeof(t), "%s", text);
    for (char *p = t; *p; p++) {
        *p = *p == '\t' || *p == '\r' ? ' ' : *p;
    }
    char *nl = strchr(t, '\n'); /* two lines at most */
    if (nl && (nl = strchr(nl + 1, '\n')) != NULL) {
        *nl = '\0';
    }
    if (i >= 0 && !strcmp(s_card[i].text, t)) {
        return true; /* unchanged: no write, and it keeps its place */
    }
    if (i >= 0) {
        drop(i);
    } else if (s_n == GLANCE_MAX) {
        s_n--; /* the oldest goes */
    }
    memmove(&s_card[1], &s_card[0], (size_t)s_n * sizeof(s_card[0])); /* newest first */
    s_n++;
    snprintf(s_card[0].app, sizeof(s_card[0].app), "%s", app);
    snprintf(s_card[0].text, sizeof(s_card[0].text), "%s", t);
    s_card[0].changed = now;
    save();
    return true;
}

void glance_forget_app(const char *app)
{
    int i = find(app);
    if (i >= 0) {
        drop(i);
        save();
    }
}

/* The i-th card whose app is installed. */
static int nth(int i)
{
    load();
    for (int k = 0; k < s_n; k++) {
        if (pkg_find(s_card[k].app) && i-- == 0) {
            return k;
        }
    }
    return -1;
}

int glance_count(void)
{
    load();
    int n = 0;
    for (int k = 0; k < s_n; k++) {
        n += pkg_find(s_card[k].app) != NULL;
    }
    return n;
}

bool glance_get(int i, pda_glance_t *out)
{
    int k = nth(i);
    if (k < 0) {
        return false;
    }
    const pkg_t *p = pkg_find(s_card[k].app);
    memset(out, 0, sizeof(*out));
    snprintf(out->app, sizeof(out->app), "%s", s_card[k].app);
    snprintf(out->name, sizeof(out->name), "%s",
             p->app.title && p->app.title[0] ? p->app.title : p->info.id);
    snprintf(out->text, sizeof(out->text), "%s", s_card[k].text);
    out->changed = s_card[k].changed;
    return true;
}

void glance_tap(int i)
{
    int k = nth(i);
    const pkg_t *p = k >= 0 ? pkg_find(s_card[k].app) : NULL;
    if (p) {
        os_switch_app(&p->app);
    }
}

/* ---- pda.h ---- */

int pda_glance_set(const char *text)
{
    const char *app = pda_rt_id();
    if (!app[0]) {
        return PDA_E_INVAL;
    }
    if (text && strlen(text) > PDA_GLANCE_MAX) {
        return PDA_E_LIMIT;
    }
    return glance_set(app, text, pda_time()) ? PDA_OK : PDA_E_IO;
}

int pda_glances(pda_glance_t *out, int cap)
{
    if (!glance_on()) {
        return PDA_E_DENIED;
    }
    int n = glance_count();
    for (int i = 0; i < n && i < cap; i++) {
        glance_get(i, &out[i]);
    }
    return n;
}
