/*
 * alertsnd_pick.c — choosing an alert sound (alertsnd.h): ui_choose_marked over the sounds
 * there are, each played as it is marked. The list is built in hal_alert_area()'s part from
 * HAL_ALERT_PICK_AT (not the app heap, which Address Book fills).
 */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alertsnd.h"
#include "os/sounds.h"
#include "os/tr.h"
#include "ui/form.h"

#define PICK_MAX   72
#define APP_SOUNDS 16
#define FILES      32

typedef struct {
    char spec[PICK_MAX][ALERTSND_SPEC];
    char title[PICK_MAX][ALERTSND_TITLE];
    const char *items[PICK_MAX];
    char app[ALERTSND_SPEC];
    int kind, n;
} pick_t;

_Static_assert(sizeof(pick_t) <= HAL_ALERT_AREA_BYTES - HAL_ALERT_PICK_AT,
               "the chooser's list fits its part of the area");

static void add(pick_t *p, const char *spec, const char *title)
{
    if (p->n < PICK_MAX) {
        snprintf(p->spec[p->n], ALERTSND_SPEC, "%s", spec);
        snprintf(p->title[p->n], ALERTSND_TITLE, "%.*s", ALERTSND_TITLE - 1, title); /* cut short */
        p->items[p->n] = p->title[p->n];
        p->n++;
    }
}

static void add_spec(pick_t *p, const char *spec)
{
    char t[ALERTSND_TITLE];
    alertsnd_title(p->app, spec, p->kind, t, sizeof(t));
    add(p, spec, t);
}

/* n specs just put at p->spec[p->n]: their titles, and they join the list. */
static void add_listed(pick_t *p, int n)
{
    for (int i = 0; i < n; i++, p->n++) {
        alertsnd_title(p->app, p->spec[p->n], p->kind, p->title[p->n], ALERTSND_TITLE);
        p->items[p->n] = p->title[p->n];
    }
}

static void marked(void *ctx, int row)
{
    pick_t *p = ctx;
    const char *spec = p->spec[row];
    if (!spec[0]) { /* the app's own, or the default */
        char own[ALERTSND_SPEC];
        if (p->app[0]) {
            alertsnd_app_default(p->app, own, sizeof(own));
        } else {
            snprintf(own, sizeof(own), "system");
        }
        snd_try_sound(p->app, own, p->kind);
    } else {
        snd_try_sound(p->app, spec, p->kind);
    }
}

bool alertsnd_pick(const char *title, const char *app, int kind, int flags, char *spec, int cap)
{
    size_t size = 0;
    char *area = hal_alert_area(&size);
    if (!area || size < HAL_ALERT_AREA_BYTES) {
        return false;
    }
    pick_t *p = (pick_t *)(void *)(area + HAL_ALERT_PICK_AT);
    p->n = 0;
    p->kind = kind;
    snprintf(p->app, sizeof(p->app), "%s", app ? app : "");
    if (flags & ALERTSND_PICK_OWN) {
        char own[ALERTSND_SPEC], t[ALERTSND_TITLE], line[ALERTSND_TITLE + 24];
        alertsnd_app_default(p->app, own, sizeof(own));
        alertsnd_title(p->app, own, kind, t, sizeof(t));
        snprintf(line, sizeof(line), tr("App's own (%s)"), t);
        add(p, "", line);
    }
    if (flags & ALERTSND_PICK_DEFAULT) {
        add(p, "", tr("Default"));
    }
    if (flags & ALERTSND_PICK_SYSTEM) {
        add_spec(p, "system");
    }
    add_spec(p, "none");
    if (snd_have() & SND_SHAKE) {
        add_spec(p, "vibrate");
    }
    if ((flags & ALERTSND_PICK_APPS) && p->app[0]) {
        int room = PICK_MAX - p->n < APP_SOUNDS ? PICK_MAX - p->n : APP_SOUNDS;
        add_listed(p, alertsnd_app_list(p->app, &p->spec[p->n], room));
    }
    /* the built-in sounds: Standard (what the kind came with), then those made for this kind */
    add_spec(p, "standard");
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < alertsnd_builtins(); i++) {
            bool ring;
            const char *s = alertsnd_builtin(i, NULL, &ring);
            if (strcmp(s, "standard") != 0 && (ring == (kind != ALERTSND_MESSAGE)) == (pass == 0)) {
                add_spec(p, s);
            }
        }
    }
    int room = PICK_MAX - p->n < FILES ? PICK_MAX - p->n : FILES;
    add_listed(p, alertsnd_files(&p->spec[p->n], room));
    int sel = -1;
    for (int i = 0; i < p->n && sel < 0; i++) {
        if (!strcmp(p->spec[i], spec)) {
            sel = i;
        }
    }
    int row = ui_choose_marked(tr(title), p->items, p->n, sel, marked, p);
    snd_stop();
    if (row < 0) {
        return false;
    }
    snprintf(spec, (size_t)cap, "%s", p->spec[row]);
    return true;
}
