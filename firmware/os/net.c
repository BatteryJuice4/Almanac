#include "os/net.h"

#include <stdio.h>
#include <string.h>

#include "os/cfg.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"

#define TAG       "net"
#define FILE_MAX  4096 /* the list's file: 8 networks, escaped, with room to spare */

static int s_prev = HAL_WIFI_OFF;
static bool s_join_saved; /* after this power-up's scan: join a remembered network */
static int s_auto_try;    /* joining by itself: which remembered network in range (0 first) */
static bool s_auto;       /* a join started by join_saved() is running */
static bool s_user_join;  /* a net_connect() is running: remember it if it works */
static char s_ssid[HAL_WIFI_SSID_MAX + 1], s_pass[HAL_WIFI_PASS_MAX + 1];

/* ---- The list -------------------------------------------------------------------------- */

int net_list_add(net_saved_t *list, int n, const char *ssid, const char *pass)
{
    n = net_list_remove(list, n, ssid);
    if (n >= NET_SAVED_MAX) {
        n = NET_SAVED_MAX - 1; /* the least recently joined goes */
    }
    memmove(list + 1, list, (size_t)n * sizeof(*list));
    memset(&list[0], 0, sizeof(list[0]));
    snprintf(list[0].ssid, sizeof(list[0].ssid), "%s", ssid);
    snprintf(list[0].pass, sizeof(list[0].pass), "%s", pass ? pass : "");
    return n + 1;
}

int net_list_remove(net_saved_t *list, int n, const char *ssid)
{
    for (int i = 0; i < n; i++) {
        if (!strcmp(list[i].ssid, ssid)) {
            memmove(list + i, list + i + 1, (size_t)(n - i - 1) * sizeof(*list));
            n--;
            memset(&list[n], 0, sizeof(list[n])); /* no password left behind */
            i--;
        }
    }
    return n;
}

/* Reads NET_FILE into list (NET_SAVED_MAX entries). The one network the settings
 * remembered before 2026-12-06 ("wifi.ssid" / "wifi.pass") moves into the file. */
static int load(net_saved_t *list)
{
    int n = 0;
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc(FILE_MAX);
    int len = text ? fs_read_file(NET_FILE, text, FILE_MAX) : -1;
    if (len > 0) {
        json_t j;
        char key[16];
        json_init(&j, text, (size_t)len);
        if (json_obj_begin(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (strcmp(key, "networks") || !json_arr_begin(&j)) {
                    json_skip(&j);
                    continue;
                }
                while (json_arr_next(&j)) {
                    net_saved_t e;
                    memset(&e, 0, sizeof(e));
                    if (!json_obj_begin(&j)) {
                        break;
                    }
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "ssid")) {
                            json_get_str(&j, e.ssid, sizeof(e.ssid));
                        } else if (!strcmp(key, "pass")) {
                            json_get_str(&j, e.pass, sizeof(e.pass));
                        } else {
                            json_skip(&j);
                        }
                    }
                    bool dup = false; /* one entry per name: the first (most recent) */
                    for (int i = 0; i < n; i++) {
                        dup = dup || !strcmp(list[i].ssid, e.ssid);
                    }
                    if (e.ssid[0] && !dup && n < NET_SAVED_MAX) {
                        list[n++] = e;
                    }
                    memset(&e, 0, sizeof(e));
                }
            }
        }
        if (j.err) {
            LOG_W(TAG, "%s is damaged: %d network(s) read", NET_FILE, n);
        }
        memset(text, 0, (size_t)len); /* passwords */
    }
    os_app_heap_release(mark);
    return n;
}

static int save(const net_saved_t *list, int n)
{
    fs_writer_t w;
    int rc = fs_writer_open(&w, NET_FILE);
    if (rc != 0) {
        return rc;
    }
    fs_writer_puts(&w, "{\"networks\":[");
    for (int i = 0; i < n; i++) {
        fs_writer_puts(&w, i ? ",\n {\"ssid\":" : "\n {\"ssid\":");
        json_write_str(&w, list[i].ssid);
        fs_writer_puts(&w, ",\"pass\":");
        json_write_str(&w, list[i].pass);
        fs_writer_puts(&w, "}");
    }
    fs_writer_puts(&w, "]}\n");
    return fs_writer_commit(&w);
}

/* The settings' single network (before 2026-12-06) into the file, once. */
static void migrate(void)
{
    const char *old = cfg_get_str("wifi.ssid", "");
    if (!old[0]) {
        return;
    }
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    if (list) {
        int n = load(list);
        n = net_list_add(list, n, old, cfg_get_str("wifi.pass", ""));
        if (save(list, n) == 0) {
            LOG_I(TAG, "the remembered network moved to %s", NET_FILE);
            cfg_set_str("wifi.ssid", "");
            cfg_set_str("wifi.pass", "");
            cfg_save();
        }
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    }
    os_app_heap_release(mark);
}

int net_saved_list(net_saved_t *out, int max)
{
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    int n = list ? load(list) : 0;
    n = n < max ? n : max;
    if (n > 0) {
        memcpy(out, list, (size_t)n * sizeof(*out));
    }
    if (list) {
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    }
    os_app_heap_release(mark);
    return n;
}

bool net_saved_password(const char *ssid, char *out, int cap)
{
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    int n = list ? load(list) : 0;
    bool found = false;
    for (int i = 0; i < n && !found; i++) {
        if (!strcmp(list[i].ssid, ssid)) {
            snprintf(out, (size_t)cap, "%s", list[i].pass);
            found = true;
        }
    }
    if (list) {
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    }
    os_app_heap_release(mark);
    return found;
}

static void remember(const char *ssid, const char *pass)
{
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    if (list) {
        int n = net_list_add(list, load(list), ssid, pass);
        if (save(list, n) != 0) {
            LOG_W(TAG, "%s could not be written", NET_FILE);
        }
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    } else {
        LOG_W(TAG, "no memory to remember %s", ssid);
    }
    os_app_heap_release(mark);
}

void net_forget(const char *ssid)
{
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    if (list) {
        int n = load(list);
        int left = net_list_remove(list, n, ssid);
        if (left != n && save(list, left) != 0) {
            LOG_W(TAG, "%s could not be written", NET_FILE);
        }
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    }
    os_app_heap_release(mark);
    char now[HAL_WIFI_SSID_MAX + 1];
    if (hal_wifi_ssid(now, sizeof(now)) && !strcmp(now, ssid)) {
        net_disconnect();
    }
}

/* ---- The radio ------------------------------------------------------------------------- */

void net_init(void)
{
    s_prev = hal_wifi_state();
    s_join_saved = s_auto = s_user_join = false;
    migrate();
    if (net_enabled()) {
        LOG_I(TAG, "Wi-Fi is on: starting the radio");
        hal_wifi_on();
    }
}

bool net_enabled(void)
{
    return cfg_get_bool("wifi.on", false);
}

void net_set_enabled(bool on)
{
    cfg_set_bool("wifi.on", on);
    cfg_save();
    if (on) {
        hal_wifi_on();
    } else {
        s_join_saved = s_auto = false;
        hal_wifi_off();
    }
}

void net_connect(const char *ssid, const char *password)
{
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%s", password ? password : "");
    s_user_join = true;
    s_join_saved = s_auto = false;
    hal_wifi_connect(s_ssid, s_pass);
}

void net_disconnect(void)
{
    s_join_saved = s_auto = false;
    hal_wifi_disconnect();
}

/* Joins the s_auto_try-th remembered network the last scan saw (the scan lists the
 * strongest first). False when there is none left to try. */
static bool join_saved(void)
{
    if (hal_wifi_state() != HAL_WIFI_READY) {
        return false;
    }
    static hal_wifi_net_t nets[HAL_WIFI_SCAN_MAX];
    int seen = hal_wifi_networks(nets, HAL_WIFI_SCAN_MAX);
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    int n = list ? load(list) : 0;
    bool joining = false;
    int k = 0;
    for (int i = 0; i < seen && !joining; i++) {
        for (int m = 0; m < n; m++) {
            if (strcmp(nets[i].ssid, list[m].ssid)) {
                continue;
            }
            if (k++ == s_auto_try) {
                LOG_I(TAG, "joining the remembered network %s", list[m].ssid);
                s_auto = true;
                hal_wifi_connect(list[m].ssid, list[m].pass);
                joining = true;
            }
            break;
        }
    }
    if (list) {
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    }
    os_app_heap_release(mark);
    return joining;
}

void net_handle(const evt_t *e)
{
    if (e->type != EVT_WIFI) {
        return;
    }
    switch (e->ctl.id) {
    case HAL_WIFI_EV_STATE:
        if (e->ctl.value == HAL_WIFI_READY && s_prev == HAL_WIFI_STARTING) {
            s_join_saved = true; /* just powered up: look around first */
            hal_wifi_scan();
        }
        if (e->ctl.value == HAL_WIFI_OFF) {
            s_join_saved = s_auto = s_user_join = false;
        }
        s_prev = e->ctl.value;
        break;
    case HAL_WIFI_EV_SCAN:
        if (s_join_saved) {
            s_join_saved = false;
            s_auto_try = 0;
            join_saved();
        }
        break;
    case HAL_WIFI_EV_CONNECT:
        if (s_user_join) {
            s_user_join = false;
            if (e->ctl.value == HAL_WIFI_OK) {
                remember(s_ssid, s_pass);
            }
            memset(s_pass, 0, sizeof(s_pass));
        } else if (s_auto) {
            s_auto = false;
            if (e->ctl.value != HAL_WIFI_OK) {
                s_auto_try++; /* the next strongest remembered one */
                join_saved();
            }
        }
        break;
    default:
        break;
    }
}
