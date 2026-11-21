#include "os/net.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"

#define TAG "net"

static int s_prev = HAL_WIFI_OFF;
static bool s_join_saved; /* after this power-up's scan: join the remembered network */
static bool s_user_join;  /* a net_connect() is running: remember it if it works */
static char s_ssid[HAL_WIFI_SSID_MAX + 1], s_pass[HAL_WIFI_PASS_MAX + 1];

void net_init(void)
{
    s_prev = hal_wifi_state();
    s_join_saved = false;
    s_user_join = false;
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
        s_join_saved = false;
        hal_wifi_off();
    }
}

const char *net_saved_ssid(void)
{
    return cfg_get_str("wifi.ssid", "");
}

const char *net_saved_password(void)
{
    return cfg_get_str("wifi.pass", "");
}

void net_connect(const char *ssid, const char *password)
{
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%s", password ? password : "");
    s_user_join = true;
    s_join_saved = false;
    hal_wifi_connect(s_ssid, s_pass);
}

void net_disconnect(void)
{
    s_join_saved = false;
    hal_wifi_disconnect();
}

void net_forget(void)
{
    cfg_set_str("wifi.ssid", "");
    cfg_set_str("wifi.pass", "");
    char now[HAL_WIFI_SSID_MAX + 1];
    if (hal_wifi_ssid(now, sizeof(now))) {
        net_disconnect();
    }
}

static void join_saved_if_seen(void)
{
    const char *saved = net_saved_ssid();
    if (!saved[0] || hal_wifi_state() != HAL_WIFI_READY) {
        return;
    }
    static hal_wifi_net_t nets[HAL_WIFI_SCAN_MAX];
    int n = hal_wifi_networks(nets, HAL_WIFI_SCAN_MAX);
    for (int i = 0; i < n; i++) {
        if (!strcmp(nets[i].ssid, saved)) {
            LOG_I(TAG, "joining the remembered network %s", saved);
            hal_wifi_connect(saved, net_saved_password());
            return;
        }
    }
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
            s_join_saved = false;
            s_user_join = false;
        }
        s_prev = e->ctl.value;
        break;
    case HAL_WIFI_EV_SCAN:
        if (s_join_saved) {
            s_join_saved = false;
            join_saved_if_seen();
        }
        break;
    case HAL_WIFI_EV_CONNECT:
        if (s_user_join) {
            s_user_join = false;
            if (e->ctl.value == HAL_WIFI_OK) {
                cfg_set_str("wifi.ssid", s_ssid);
                cfg_set_str("wifi.pass", s_pass);
                cfg_save();
            }
            memset(s_pass, 0, sizeof(s_pass));
        }
        break;
    default:
        break;
    }
}
