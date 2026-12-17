/*
 * ble_fake.c — the simulated Bluetooth LE device apps connect to (hal_bt_gatt_*, HAL_VERSION 4):
 * the "Fitness Band" of the simulated scan (hal_sim.c), a heart-rate sensor with a battery.
 *
 *   Heart Rate 0x180D: Measurement 0x2A37 (notify: flags 0, beats a minute, once a second while
 *                      subscribed), Body Sensor Location 0x2A38 (read: 2, the wrist),
 *                      Control Point 0x2A39 (write)
 *   Battery    0x180F: Level 0x2A19 (read, notify)
 *
 * Script commands (sim/README.md): ble heart BPM | battery PCT | away | near |
 * written HEX | subscribed yes|no | slow yes|no (answers wait 300 ms).
 */
#include "ble_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/evt.h"

#define HR_SVC   0x180D
#define HR_MEAS  0x2A37
#define HR_LOC   0x2A38
#define HR_CTRL  0x2A39
#define BAT_SVC  0x180F
#define BAT_LVL  0x2A19
#define PERIOD   1000

static const uint8_t k_base[16] = {0, 0, 0, 0, 0x00, 0x00, 0x10, 0x00,
                                   0x80, 0x00, 0x00, 0x80, 0x5f, 0x9b, 0x34, 0xfb};

static bool s_conn, s_near = true, s_slow;
static bool s_busy; /* an operation waits to be answered (slow) */
static int s_bpm = 72, s_battery = 87;
static bool s_sub_hr, s_sub_bat;
static uint32_t s_next_beat;
static uint8_t s_written[HAL_BT_GATT_MAX];
static int s_written_len = -1;

/* What waits for hal_bt_gatt_value(): the value read, then notifications. */
static uint8_t s_read[HAL_BT_GATT_MAX], s_read_chr[16];
static int s_read_len = -1;
static struct {
    uint8_t data[4];
    int len;
    uint16_t chr;
} s_q[HAL_BT_GATT_QUEUE];
static int s_q_n;
static int s_pending_ev, s_pending_val; /* answered after 300 ms when slow */
static uint32_t s_pending_at;

static void post(int ev, int value)
{
    evt_post_ctl(EVT_BT, (unsigned)ev, value);
}

static void answer(int ev, int value)
{
    if (s_slow) {
        s_pending_ev = ev;
        s_pending_val = value;
        s_pending_at = (uint32_t)hal_time_ms() + 300;
        s_busy = true;
    } else {
        post(ev, value);
    }
}

static void uuid16(uint16_t n, uint8_t out[16])
{
    memcpy(out, k_base, 16);
    out[2] = (uint8_t)(n >> 8);
    out[3] = (uint8_t)n;
}

/* A 16-bit UUID's number, or 0 if it is not on the base. */
static uint16_t short_of(const uint8_t u[16])
{
    if (memcmp(u + 4, k_base + 4, 12) != 0 || u[0] || u[1]) {
        return 0;
    }
    return (uint16_t)(u[2] << 8 | u[3]);
}

/* Is chr a characteristic of svc here? */
static bool has(const uint8_t svc[16], const uint8_t chr[16])
{
    uint16_t s = short_of(svc), c = short_of(chr);
    return (s == HR_SVC && (c == HR_MEAS || c == HR_LOC || c == HR_CTRL)) ||
           (s == BAT_SVC && c == BAT_LVL);
}

void sim_ble_advert(hal_bt_dev_t *band)
{
    band->n_uuids = 2;
    uuid16(HR_SVC, band->uuids[0]);
    uuid16(BAT_SVC, band->uuids[1]);
}

static bool is_band(const hal_bt_dev_t *d)
{
    static const uint8_t addr[6] = {0xC4, 0x11, 0x22, 0x33, 0x44, 0x55};
    return !memcmp(d->addr, addr, 6);
}

static void push(uint16_t chr, const uint8_t *data, int len)
{
    if (s_q_n == HAL_BT_GATT_QUEUE) { /* full: the oldest goes */
        memmove(&s_q[0], &s_q[1], sizeof(s_q[0]) * (HAL_BT_GATT_QUEUE - 1));
        s_q_n--;
    }
    memcpy(s_q[s_q_n].data, data, (size_t)len);
    s_q[s_q_n].len = len;
    s_q[s_q_n].chr = chr;
    s_q_n++;
    post(HAL_BT_EV_GATT_VALUE, len);
}

static void drop(void)
{
    s_conn = s_sub_hr = s_sub_bat = s_busy = false;
    s_q_n = 0;
    s_read_len = -1;
    s_pending_ev = 0;
}

bool hal_bt_gatt_connect(const hal_bt_dev_t *dev)
{
    if (hal_bt_state() != HAL_BT_READY || s_conn || !dev) {
        return false;
    }
    if (!is_band(dev) || !s_near) {
        post(HAL_BT_EV_GATT_CONN, HAL_BT_E_NOT_FOUND);
        return true;
    }
    drop();
    s_conn = true;
    answer(HAL_BT_EV_GATT_CONN, HAL_BT_OK);
    return true;
}

void hal_bt_gatt_disconnect(void)
{
    if (s_conn) {
        drop();
        post(HAL_BT_EV_GATT_GONE, 0);
    }
}

bool hal_bt_gatt_read(const uint8_t svc[16], const uint8_t chr[16])
{
    if (!s_conn || s_busy) {
        return false;
    }
    uint16_t c = short_of(chr);
    if (!has(svc, chr) || c == HR_CTRL || c == HR_MEAS) {
        answer(HAL_BT_EV_GATT_DONE, HAL_BT_E_NOT_FOUND); /* not readable */
        return true;
    }
    s_read[0] = (uint8_t)(c == HR_LOC ? 2 : s_battery);
    s_read_len = 1;
    memcpy(s_read_chr, chr, 16);
    answer(HAL_BT_EV_GATT_DONE, 1);
    return true;
}

bool hal_bt_gatt_write(const uint8_t svc[16], const uint8_t chr[16], const uint8_t *data, int len,
                       bool response)
{
    if (!s_conn || s_busy || len < 0 || len > HAL_BT_GATT_MAX) {
        return false;
    }
    if (!has(svc, chr) || short_of(chr) != HR_CTRL) {
        answer(HAL_BT_EV_GATT_DONE, HAL_BT_E_NOT_FOUND);
        return true;
    }
    memcpy(s_written, data, (size_t)len);
    s_written_len = len;
    (void)response; /* both are answered: without a response it is done once sent */
    answer(HAL_BT_EV_GATT_DONE, HAL_BT_OK);
    return true;
}

bool hal_bt_gatt_subscribe(const uint8_t svc[16], const uint8_t chr[16], bool on)
{
    if (!s_conn || s_busy) {
        return false;
    }
    uint16_t c = short_of(chr);
    if (!has(svc, chr) || (c != HR_MEAS && c != BAT_LVL)) {
        answer(HAL_BT_EV_GATT_DONE, HAL_BT_E_NOT_FOUND);
        return true;
    }
    if (c == HR_MEAS) {
        s_sub_hr = on;
        s_next_beat = (uint32_t)hal_time_ms() + PERIOD;
    } else {
        s_sub_bat = on;
    }
    answer(HAL_BT_EV_GATT_DONE, HAL_BT_OK);
    return true;
}

int hal_bt_gatt_value(uint8_t *out, int cap, uint8_t chr[16])
{
    if (s_read_len >= 0) {
        int n = s_read_len < cap ? s_read_len : cap;
        memcpy(out, s_read, (size_t)n);
        if (chr) {
            memcpy(chr, s_read_chr, 16);
        }
        s_read_len = -1;
        return n;
    }
    if (!s_q_n) {
        return -1;
    }
    int n = s_q[0].len < cap ? s_q[0].len : cap;
    memcpy(out, s_q[0].data, (size_t)n);
    if (chr) {
        uuid16(s_q[0].chr, chr);
    }
    memmove(&s_q[0], &s_q[1], sizeof(s_q[0]) * (size_t)(s_q_n - 1));
    s_q_n--;
    return n;
}

void sim_ble_bt_off(void)
{
    hal_bt_gatt_disconnect();
}

void sim_ble_tick(void)
{
    uint32_t now = (uint32_t)hal_time_ms();
    if (s_pending_ev && (int32_t)(now - s_pending_at) >= 0) {
        int ev = s_pending_ev;
        s_pending_ev = 0;
        s_busy = false;
        post(ev, s_pending_val);
    }
    if (s_conn && s_sub_hr && (int32_t)(now - s_next_beat) >= 0) {
        s_next_beat += PERIOD;
        uint8_t m[2] = {0, (uint8_t)s_bpm};
        push(HR_MEAS, m, 2);
    }
}

int32_t sim_ble_due_ms(void)
{
    uint32_t now = (uint32_t)hal_time_ms();
    int32_t best = -1;
    if (s_pending_ev) {
        int32_t d = (int32_t)(s_pending_at - now);
        best = d > 0 ? d : 0;
    }
    if (s_conn && s_sub_hr) {
        int32_t d = (int32_t)(s_next_beat - now);
        d = d > 0 ? d : 0;
        best = best < 0 || d < best ? d : best;
    }
    return best;
}

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                                 : -1;
}

bool sim_ble_command(int argc, char **argv, const char **why)
{
    static char msg[96];
    *why = msg;
    if (argc == 2 && !strcmp(argv[0], "heart")) {
        s_bpm = atoi(argv[1]);
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "battery")) {
        s_battery = atoi(argv[1]);
        if (s_conn && s_sub_bat) {
            uint8_t v = (uint8_t)s_battery;
            push(BAT_LVL, &v, 1);
        }
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "away")) {
        s_near = false;
        hal_bt_gatt_disconnect();
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "near")) {
        s_near = true;
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "slow")) {
        s_slow = !strcmp(argv[1], "yes");
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "subscribed")) {
        bool want = !strcmp(argv[1], "yes");
        if (s_sub_hr != want) {
            snprintf(msg, sizeof(msg), "ble subscribed: the heart rate is %ssubscribed",
                     s_sub_hr ? "" : "not ");
            return false;
        }
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "written")) {
        uint8_t want[HAL_BT_GATT_MAX];
        int n = 0;
        for (const char *p = argv[1]; p[0] && p[1] && n < HAL_BT_GATT_MAX; p += 2) {
            int hi = hexval(p[0]), lo = hexval(p[1]);
            if (hi < 0 || lo < 0) {
                snprintf(msg, sizeof(msg), "ble written: '%s' is not hex", argv[1]);
                return false;
            }
            want[n++] = (uint8_t)(hi << 4 | lo);
        }
        if (s_written_len != n || memcmp(want, s_written, (size_t)n) != 0) {
            snprintf(msg, sizeof(msg), "ble written: the control point got %d bytes, not %s",
                     s_written_len, argv[1]);
            return false;
        }
        s_written_len = -1;
        return true;
    }
    snprintf(msg, sizeof(msg), "ble: unknown command '%s'", argc ? argv[0] : "");
    return false;
}
