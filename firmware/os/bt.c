#include "os/bt.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/cfg.h"

#define TAG "bt"

void bt_init(void)
{
    hal_bt_dev_t kb;
    if (bt_keyboard(&kb)) {
        hal_bt_kbd_use(&kb);
    }
    hal_bt_dev_t ph;
    if (bt_phone(&ph)) {
        hal_bt_phone_use(&ph);
    }
    aout_bt_init(); /* the headphones used last */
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

static bool dev_load(const char *key, hal_bt_dev_t *out)
{
    const char *v = cfg_get_str(key, "");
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
    out->rssi = -127;
    snprintf(out->name, sizeof(out->name), "%s", v + used);
    return true;
}

static void dev_save(const char *key, const hal_bt_dev_t *d, const char *def_name)
{
    char v[24 + HAL_BT_NAME_MAX + 1];
    const uint8_t *a = d->addr;
    snprintf(v, sizeof(v), "%02x:%02x:%02x:%02x:%02x:%02x %u %s", a[0], a[1], a[2], a[3], a[4],
             a[5], d->addr_type, d->name[0] ? d->name : def_name);
    cfg_set_str(key, v);
    cfg_save();
}

bool bt_keyboard(hal_bt_dev_t *out)
{
    if (!dev_load("bt.kbd", out)) {
        return false;
    }
    out->keyboard = true;
    return true;
}

void bt_keyboard_paired(const hal_bt_dev_t *kb)
{
    dev_save("bt.kbd", kb, "Keyboard");
    LOG_I(TAG, "keyboard \"%s\" paired", kb->name);
}

void bt_keyboard_forget(void)
{
    hal_bt_kbd_forget();
    cfg_set_str("bt.kbd", "");
    cfg_save();
    LOG_I(TAG, "keyboard forgotten");
}

bool bt_phone(hal_bt_dev_t *out)
{
    return dev_load("bt.phone", out);
}

void bt_phone_paired(const hal_bt_dev_t *phone)
{
    dev_save("bt.phone", phone, "Phone");
    LOG_I(TAG, "phone \"%s\" paired", phone->name);
}

void bt_phone_forget(void)
{
    hal_bt_phone_forget();
    cfg_set_str("bt.phone", "");
    cfg_save();
    LOG_I(TAG, "phone forgotten");
}
