#include "os/bt.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"

#define TAG "bt"

void bt_init(void)
{
    hal_bt_dev_t kb;
    if (bt_keyboard(&kb)) {
        hal_bt_kbd_use(&kb);
    }
    if (bt_enabled()) {
        LOG_I(TAG, "Bluetooth is on: starting it");
        hal_bt_on(bt_name());
    }
}

bool bt_enabled(void)
{
    return cfg_get_bool("bt.on", false);
}

void bt_set_enabled(bool on)
{
    cfg_set_bool("bt.on", on);
    cfg_save();
    if (on) {
        hal_bt_on(bt_name());
    } else {
        hal_bt_off();
    }
}

const char *bt_name(void)
{
    const char *n = cfg_get_str("bt.name", "");
    return n[0] ? n : BT_DEFAULT_NAME;
}

void bt_set_name(const char *name)
{
    while (*name == ' ') {
        name++;
    }
    cfg_set_str("bt.name", name);
    cfg_save();
    if (hal_bt_state() != HAL_BT_OFF) {
        hal_bt_on(bt_name()); /* renames */
    }
}

bool bt_keyboard(hal_bt_dev_t *out)
{
    const char *v = cfg_get_str("bt.kbd", "");
    unsigned a[6], type;
    int used = 0;
    memset(out, 0, sizeof(*out));
    if (sscanf(v, "%2x:%2x:%2x:%2x:%2x:%2x %u %n", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &type,
               &used) != 7 ||
        used == 0) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        out->addr[i] = (uint8_t)a[i];
    }
    out->addr_type = (uint8_t)type;
    out->keyboard = true;
    out->rssi = -127;
    snprintf(out->name, sizeof(out->name), "%s", v + used);
    return true;
}

void bt_keyboard_paired(const hal_bt_dev_t *kb)
{
    char v[24 + HAL_BT_NAME_MAX + 1];
    const uint8_t *a = kb->addr;
    snprintf(v, sizeof(v), "%02x:%02x:%02x:%02x:%02x:%02x %u %s", a[0], a[1], a[2], a[3], a[4],
             a[5], kb->addr_type, kb->name[0] ? kb->name : "Keyboard");
    cfg_set_str("bt.kbd", v);
    cfg_save();
    LOG_I(TAG, "keyboard \"%s\" paired", kb->name);
}

void bt_keyboard_forget(void)
{
    hal_bt_kbd_forget();
    cfg_set_str("bt.kbd", "");
    cfg_save();
    LOG_I(TAG, "keyboard forgotten");
}
