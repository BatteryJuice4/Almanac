/*
 * app_perm.c — the user's word for what card apps may do (app_perm.h).
 */
#include "os/app_perm.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/appnet.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "ui/form.h"

#define TAG "perm"

/* What the running app's manifest says, read once: the records calls ask each time. */
static struct {
    const app_perm_t *perm;
    bool ok;
} s_seen[4];

void app_perm_app_stopped(void)
{
    memset(s_seen, 0, sizeof(s_seen));
}

static bool manifest_asks(const app_perm_t *p, const char *id)
{
    int n = 0;
    while (n < 4 && s_seen[n].perm && s_seen[n].perm != p) {
        n++;
    }
    if (n < 4 && s_seen[n].perm) {
        return s_seen[n].ok;
    }
    char dir[HAL_FS_PATH_MAX];
    pkg_info_t info;
    if (pda_rt_package_dir()[0]) {
        snprintf(dir, sizeof(dir), "%s", pda_rt_package_dir());
    } else {
        pkg_dir(id, dir, sizeof(dir));
    }
    bool ok = pkg_read_manifest(dir, id, &info) && p->asks(&info);
    if (!ok) {
        LOG_W(TAG, "%s: no \"%s\": true in its manifest", id, p->key);
    }
    if (n < 4) {
        s_seen[n].perm = p;
        s_seen[n].ok = ok;
    }
    return ok;
}

int app_perm_get(const app_perm_t *p, const char *id)
{
    char v[4];
    return appnet_kv_get(p->file, id, v, sizeof(v)) ? v[0] == '1' : -1;
}

void app_perm_set(const app_perm_t *p, const char *id, int allowed)
{
    appnet_kv_put(p->file, id, allowed < 0 ? NULL : allowed ? "1" : "0", 1000);
}

bool app_perm_allowed(const app_perm_t *p)
{
    const char *id = pda_rt_id();
    if (!id[0] || !manifest_asks(p, id)) {
        return false;
    }
    int v = app_perm_get(p, id);
    if (v < 0) {
        if (os_background()) {
            return false;
        }
        const pkg_t *k = pkg_find(id);
        char msg[220];
        snprintf(msg, sizeof(msg), p->question, k && k->info.name[0] ? k->info.name : id);
        v = ui_alert(UI_ALERT_CONFIRM, p->title, msg, "Allow|Don't Allow") == 0;
        app_perm_set(p, id, v);
        LOG_I(TAG, "%s: \"%s\" %s by the user", id, p->key, v ? "allowed" : "refused");
    }
    return v > 0;
}
