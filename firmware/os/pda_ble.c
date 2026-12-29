/*
 * pda_ble.c — pda.h revision 50: a card app talks to Bluetooth LE devices near it (sensors,
 * lamps, scales) through the HAL's GATT client (hal_bt_gatt_*). The manifest's
 * "bluetooth": true, then the user's answer, asked once (os/app_perm.h). With Bluetooth off
 * the user is asked to turn it on. One device at a time; never while the device is off; all
 * of it ends when the app stops.
 */
#include "os/pda_ble.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/app_perm.h"
#include "os/bt.h"
#include "os/pda_rt.h"
#include "os/os.h"
#include "os/part.h"
#include "ui/form.h"

#define TAG "ble"

static bool asks(const pkg_info_t *info)
{
    return info->ble;
}

static const app_perm_t s_perm = {
    "bluetooth", PDA_BLE_PERM_FILE, "Bluetooth",
    "Allow %s to connect to nearby Bluetooth devices, such as sensors? You can change this later in the app's Info.",
    asks};

static const uint8_t k_base[16] = {0, 0, 0, 0, 0x00, 0x00, 0x10, 0x00,
                                   0x80, 0x00, 0x00, 0x80, 0x5f, 0x9b, 0x34, 0xfb};

static bool s_on;        /* the app uses Bluetooth (scanned or connected) */
static bool s_scan_wait; /* a scan waits for Bluetooth to be ready */
static bool s_scanning;
static uint8_t s_filter[16];
static bool s_filtered;
static hal_bt_dev_t s_found[HAL_BT_SCAN_MAX];
static int s_found_n;
static bool s_conn, s_connecting, s_op; /* connected; asked to; an operation runs */

/* News for the app, oldest first. */
#define NEWS 12
static struct {
    uint8_t key;
    int16_t value;
} s_news[NEWS];
static int s_news_n;

int pda_ble_perm(const char *id)
{
    return app_perm_get(&s_perm, id);
}

void pda_ble_set_perm(const char *id, int allowed)
{
    app_perm_set(&s_perm, id, allowed);
}

static void news(int key, int value)
{
    if (s_news_n == NEWS) { /* the app is not reading: the oldest goes */
        memmove(&s_news[0], &s_news[1], sizeof(s_news[0]) * (NEWS - 1));
        s_news_n--;
    }
    s_news[s_news_n].key = (uint8_t)key;
    s_news[s_news_n].value = (int16_t)value;
    s_news_n++;
}

/* ---- UUIDs and addresses --------------------------------------------------------------- */

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                                 : -1;
}

bool pda_ble_uuid_parse(const char *s, uint8_t out[16])
{
    if (!s) {
        return false;
    }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    uint8_t b[16];
    int n = 0, digits = 0;
    for (const char *p = s; *p; p++) {
        if (*p == '-') {
            continue;
        }
        int v = hexval(*p);
        if (v < 0 || n == 16) {
            return false;
        }
        if (digits % 2 == 0) {
            b[n] = (uint8_t)(v << 4);
        } else {
            b[n++] |= (uint8_t)v;
        }
        digits++;
    }
    if (digits == 4 || digits == 8) { /* a 16- or 32-bit UUID on the base */
        memcpy(out, k_base, 16);
        memcpy(out + 4 - digits / 2, b, (size_t)(digits / 2));
        return true;
    }
    if (digits != 32) {
        return false;
    }
    memcpy(out, b, 16);
    return true;
}

void pda_ble_uuid_text(const uint8_t u[16], char out[PDA_BLE_UUID_MAX])
{
    if (!memcmp(u + 4, k_base + 4, 12) && !u[0] && !u[1]) {
        snprintf(out, PDA_BLE_UUID_MAX, "%02x%02x", u[2], u[3]);
        return;
    }
    snprintf(out, PDA_BLE_UUID_MAX,
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", u[0], u[1],
             u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14],
             u[15]);
}

static void addr_text(const uint8_t a[6], char out[18])
{
    /* hal_bt_dev_t keeps it as received: the last byte is the first written */
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
}

/* ---- Scanning -------------------------------------------------------------------------- */

static int begin(void)
{
    if (os_background()) {
        return PDA_E_DENIED;
    }
    if (part_src(PDA_FEAT_BLUETOOTH) == PDA_HERE_NO) {
        return PDA_E_NOENT;
    }
    if (!app_perm_allowed(&s_perm)) {
        return PDA_E_DENIED;
    }
    return PDA_OK;
}

static void start_scan(void)
{
    s_scan_wait = false;
    s_scanning = true;
    hal_bt_scan(false);
}

int pda_ble_scan(const char *service)
{
    int rc = begin();
    if (rc < 0) {
        return rc;
    }
    s_filtered = service && service[0];
    if (s_filtered && !pda_ble_uuid_parse(service, s_filter)) {
        return PDA_E_INVAL;
    }
    if (s_scanning || s_scan_wait) {
        return PDA_OK; /* already looking: the same answer comes */
    }
    s_on = true;
    if (hal_bt_state() == HAL_BT_READY) {
        start_scan();
        return PDA_OK;
    }
    if (hal_bt_state() == HAL_BT_OFF) {
        if (ui_alert(UI_ALERT_CONFIRM, "Bluetooth",
                     "Bluetooth is off. Turn it on to scan for devices?", "Turn On|Cancel") != 0) {
            return PDA_E_DENIED;
        }
        bt_set_enabled(true);
    }
    s_scan_wait = true; /* it starts when Bluetooth is ready */
    return PDA_OK;
}

static bool advertises(const hal_bt_dev_t *d, const uint8_t uuid[16])
{
    for (int i = 0; i < d->n_uuids && i < HAL_BT_UUIDS; i++) {
        if (!memcmp(d->uuids[i], uuid, 16)) {
            return true;
        }
    }
    return false;
}

static void scanned(void)
{
    hal_bt_dev_t all[HAL_BT_SCAN_MAX];
    int n = hal_bt_devices(all, HAL_BT_SCAN_MAX);
    s_found_n = 0;
    for (int i = 0; i < n; i++) {
        if (all[i].pda || all[i].keyboard) {
            continue; /* the system's: beams and typing */
        }
        if (s_filtered && !advertises(&all[i], s_filter)) {
            continue;
        }
        s_found[s_found_n++] = all[i];
    }
    s_scanning = false;
    news(PDA_BLE_SCANNED, s_found_n);
}

int pda_ble_devices(pda_ble_device_t *out, int cap)
{
    if (cap < 0 || (cap && !out)) {
        return PDA_E_INVAL;
    }
    int n = s_found_n < cap ? s_found_n : cap;
    for (int i = 0; i < n; i++) {
        memset(&out[i], 0, sizeof(out[i]));
        addr_text(s_found[i].addr, out[i].addr);
        snprintf(out[i].name, sizeof(out[i].name), "%s", s_found[i].name);
        out[i].rssi = s_found[i].rssi;
    }
    return s_found_n;
}

/* ---- The connection -------------------------------------------------------------------- */

int pda_ble_connect(const char *addr)
{
    int rc = begin();
    if (rc < 0) {
        return rc;
    }
    if (!addr) {
        return PDA_E_INVAL;
    }
    if (s_conn || s_connecting) {
        return PDA_E_BUSY;
    }
    for (int i = 0; i < s_found_n; i++) {
        char t[18];
        addr_text(s_found[i].addr, t);
        if (!strcasecmp(t, addr)) {
            if (!hal_bt_gatt_connect(&s_found[i])) {
                return hal_bt_state() == HAL_BT_READY ? PDA_E_BUSY : PDA_E_NOENT;
            }
            s_on = s_connecting = true;
            LOG_I(TAG, "%s: connecting to %s", pda_rt_id(), t);
            return PDA_OK;
        }
    }
    return PDA_E_NOENT; /* not found by the last scan */
}

void pda_ble_disconnect(void)
{
    if (s_conn || s_connecting) {
        hal_bt_gatt_disconnect();
        s_conn = s_connecting = s_op = false;
    }
}

static int op_begin(const char *service, const char *characteristic, uint8_t svc[16],
                    uint8_t chr[16])
{
    if (!s_conn) {
        return PDA_E_NOENT;
    }
    if (!pda_ble_uuid_parse(service, svc) || !pda_ble_uuid_parse(characteristic, chr)) {
        return PDA_E_INVAL;
    }
    return s_op ? PDA_E_BUSY : PDA_OK;
}

static int op_started(bool ok)
{
    if (!ok) {
        return PDA_E_BUSY;
    }
    s_op = true;
    return PDA_OK;
}

int pda_ble_read(const char *service, const char *characteristic)
{
    uint8_t svc[16], chr[16];
    int rc = op_begin(service, characteristic, svc, chr);
    return rc < 0 ? rc : op_started(hal_bt_gatt_read(svc, chr));
}

int pda_ble_write(const char *service, const char *characteristic, const void *data, int len,
                  int flags)
{
    uint8_t svc[16], chr[16];
    if (len < 0 || len > PDA_BLE_MAX || (len && !data)) {
        return PDA_E_INVAL;
    }
    int rc = op_begin(service, characteristic, svc, chr);
    return rc < 0 ? rc
                  : op_started(hal_bt_gatt_write(svc, chr, data, len,
                                                 !(flags & PDA_BLE_NO_RESPONSE)));
}

int pda_ble_subscribe(const char *service, const char *characteristic, int on)
{
    uint8_t svc[16], chr[16];
    int rc = op_begin(service, characteristic, svc, chr);
    return rc < 0 ? rc : op_started(hal_bt_gatt_subscribe(svc, chr, on != 0));
}

int pda_ble_value(void *out, int cap, char *characteristic)
{
    if (cap < 0 || (cap && !out)) {
        return PDA_E_INVAL;
    }
    uint8_t buf[HAL_BT_GATT_MAX], chr[16];
    int n = hal_bt_gatt_value(buf, sizeof(buf), chr);
    if (n < 0) {
        return PDA_E_NOENT;
    }
    if (characteristic) {
        pda_ble_uuid_text(chr, characteristic);
    }
    if (n > cap) {
        memcpy(out, buf, (size_t)cap);
        return PDA_E_LIMIT;
    }
    memcpy(out, buf, (size_t)n);
    return n;
}

/* ---- Events ---------------------------------------------------------------------------- */

static int from_hal(int v)
{
    return v >= 0                      ? v
           : v == HAL_BT_E_NOT_FOUND   ? PDA_E_NOENT
           : v == HAL_BT_E_AUTH        ? PDA_E_DENIED
           : v == HAL_BT_E_BUSY        ? PDA_E_BUSY
           : v == HAL_BT_E_TOO_BIG     ? PDA_E_LIMIT
                                       : PDA_E_IO;
}

void pda_ble_handle(const evt_t *e)
{
    if (!s_on || e->type != EVT_BT) {
        return;
    }
    int v = e->ctl.value;
    switch (e->ctl.id) {
    case HAL_BT_EV_STATE:
        if (v == HAL_BT_READY && s_scan_wait) {
            start_scan();
        } else if (v == HAL_BT_OFF) {
            if (s_scan_wait || s_scanning) {
                s_scan_wait = s_scanning = false;
                news(PDA_BLE_SCANNED, PDA_E_NOENT);
            }
            if (s_conn || s_connecting) {
                s_conn = s_connecting = s_op = false;
                news(PDA_BLE_GONE, 0);
            }
        }
        break;
    case HAL_BT_EV_SCAN:
        if (s_scanning) {
            scanned();
        }
        break;
    case HAL_BT_EV_GATT_CONN:
        if (s_connecting) {
            s_connecting = false;
            s_conn = v == HAL_BT_OK;
            news(PDA_BLE_CONNECTED, v == HAL_BT_OK ? PDA_OK : from_hal(v));
        }
        break;
    case HAL_BT_EV_GATT_DONE:
        if (s_op) {
            s_op = false;
            news(PDA_BLE_DONE, from_hal(v));
        }
        break;
    case HAL_BT_EV_GATT_VALUE:
        if (s_conn) {
            news(PDA_BLE_VALUE, v);
        }
        break;
    case HAL_BT_EV_GATT_GONE:
        if (s_conn || s_connecting) {
            s_conn = s_connecting = s_op = false;
            news(PDA_BLE_GONE, 0);
        }
        break;
    default:
        break;
    }
}

bool pda_ble_news(pda_event_t *out)
{
    if (!s_news_n) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_BLE;
    out->key = s_news[0].key;
    out->value = s_news[0].value;
    memmove(&s_news[0], &s_news[1], sizeof(s_news[0]) * (size_t)(s_news_n - 1));
    s_news_n--;
    return true;
}

void pda_ble_remind(void)
{
    if (s_news_n) {
        evt_post_ctl(EVT_EXP, 0, 0); /* no part's: it reaches the app's loop */
    }
}

void pda_ble_app_stopped(void)
{
    pda_ble_disconnect();
    s_on = s_scan_wait = s_scanning = false;
    s_found_n = 0;
    s_news_n = 0;
}
