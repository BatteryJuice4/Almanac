/*
 * radio_wifi.c — Wi-Fi (hal.h) on the Pico 2 W's CYW43439, through pico_cyw43_arch with
 * lwIP on FreeRTOS. Rev 1 uses the same chip on the RM2 module.
 *
 * UNTESTED ON HARDWARE (no board available yet). Written against pico-sdk 2.3.1.
 *
 * Power (CLAUDE.md §3): the radio is powered only between hal_wifi_on() and
 * hal_wifi_off(); when that happens is the user's choice (os/net.c). Off is
 * cyw43_arch_deinit(), which ends in cyw43_init() driving WL_REG_ON low (cyw43-driver
 * src/cyw43_ctrl.c), so the chip is unpowered, not idle. The chip is shared with
 * Bluetooth (radio.h): Wi-Fi off while Bluetooth is on only takes the Wi-Fi interface
 * down. Turning off (pstate.c) runs sleep_off() first, which turns both off: Pstate
 * cuts the radio's SPI and its task's core. Its pins (GP23 WL_ON, GP24 data, GP25 CS,
 * GP29 clock) are the Pico 2 W's, kept by the Pico Plus 2 W and Rev 1.
 *
 * Lost connection: lwIP's link callback (LWIP_NETIF_LINK_CALLBACK) queues a check; if the
 * chip confirms the link is gone the state drops to READY and the task rejoins the same
 * network after 30 s, 60 s, 120 s, 240 s, then every 5 min, by waiting on its queue with
 * that timeout (no timer runs otherwise).
 *
 * Threads: hal_wifi_*() only queue a command. The "wifi" task (core 1, CLAUDE.md §4)
 * does the slow work (firmware load, scan, join, DHCP, SNTP) and posts EVT_WIFI. The
 * cyw43 async-context task is created here once, pinned to core 1, and reused for every
 * power-on, as is lwIP's tcpip thread (lwIP cannot be shut down; the SDK parks it while
 * off). So the FreeRTOS heap is used once, on the first power-on, and never freed.
 *
 * Waiting: a scan has no completion callback in the cyw43 API, so the task checks
 * cyw43_wifi_scan_active() every 100 ms while one runs (a few seconds; blocking delays,
 * not a busy loop). Joining blocks the task in cyw43_arch_wifi_connect_timeout_ms(); SNTP
 * blocks it on a task notification with a timeout.
 */
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "drivers/drv.h"
#include "port.h"
#include "rp2350.h"
#include "hal.h"
#include "lwip/apps/sntp.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "os/evt.h"
#include "pico/async_context_freertos.h"
#include "pico/cyw43_arch.h"
#include "queue.h"
#include "radio.h"
#include "semphr.h"
#include "task.h"

#define TAG "wifi"

#define WIFI_STACK_WORDS 768
#define CONNECT_MS       20000
#define SCAN_MS          10000
#define SNTP_MS          10000
#define SNTP_SERVER      "pool.ntp.org"
#define REJOIN_FIRST_MS  30000
#define REJOIN_MAX_MS    300000
#define SLEEP_OFF_MS     30000 /* longest a join in progress can hold up deep sleep */

typedef enum {
    CMD_ON,
    CMD_OFF,
    CMD_SCAN,
    CMD_CONNECT,
    CMD_DISCONNECT,
    CMD_TIME,
    CMD_LINK_CHECK,
    CMD_BT,        /* bt_pico_run(bt, ssid = name, dev, arg) */
    CMD_SLEEP_OFF, /* deep sleep: Wi-Fi and Bluetooth off, chip unpowered */
} cmd_kind_t;

typedef struct {
    cmd_kind_t kind;
    char ssid[HAL_WIFI_SSID_MAX + 1];
    char pass[HAL_WIFI_PASS_MAX + 1];
    radio_bt_cmd_t bt;
    int arg;
    hal_bt_dev_t dev;
} cmd_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static volatile int s_state = HAL_WIFI_OFF;
static async_context_freertos_t s_ctx;
static bool s_ctx_ready;
static bool s_chip_on;

/* Scan results: filled by the scan callback (async context), read under the lock. */
static hal_wifi_net_t s_found[HAL_WIFI_SCAN_MAX];
static int s_found_n;
static hal_wifi_net_t s_nets[HAL_WIFI_SCAN_MAX];
static int s_nets_n;
static SemaphoreHandle_t s_lock;

static volatile int64_t s_time;
static volatile unsigned long s_sntp_sec;

/* The network joined or being joined (wifi task writes, hal_wifi_ssid() reads), and the
 * one to rejoin after a lost connection (wifi task only). */
static char s_ssid[HAL_WIFI_SSID_MAX + 1];
static char s_rejoin_ssid[HAL_WIFI_SSID_MAX + 1], s_rejoin_pass[HAL_WIFI_PASS_MAX + 1];
static bool s_rejoin;
static uint32_t s_rejoin_ms;
static SemaphoreHandle_t s_off_sem; /* given each time the radio is off */

/* ---- Helpers --------------------------------------------------------------------------- */

static void post(int ev, int value)
{
    evt_post_ctl(EVT_WIFI, (unsigned)ev, value);
}

static void set_state(int st)
{
    if (st != s_state) {
        s_state = st;
        post(HAL_WIFI_EV_STATE, st);
    }
}

static void set_ssid(const char *ssid)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    xSemaphoreGive(s_lock);
}

static void stop_rejoin(void)
{
    s_rejoin = false;
    memset(s_rejoin_pass, 0, sizeof(s_rejoin_pass));
}

static bool send_cmd(const cmd_t *c)
{
    if (!s_queue) {
        return false;
    }
    if (xQueueSend(s_queue, c, 0) != pdTRUE) {
        LOG_W(TAG, "command queue full; dropped");
        return false;
    }
    return true;
}

static void simple(cmd_kind_t kind)
{
    cmd_t c = {.kind = kind};
    send_cmd(&c);
}

/* ---- Work (wifi task) ------------------------------------------------------------------ */

static void link_cb(struct netif *n)
{
    if (!netif_is_link_up(n)) {
        cmd_t c = {.kind = CMD_LINK_CHECK};
        xQueueSend(s_queue, &c, 0); /* full: a check is queued already, or more work */
    }
}

/* ---- Chip power (radio.h) ------------------------------------------------------------- */

bool radio_chip_up(void)
{
    if (s_chip_on) {
        return true;
    }
    if (!s_ctx_ready) {
        async_context_freertos_config_t cfg = async_context_freertos_default_config();
        cfg.task_stack_size = 1536; /* words: lwIP, BTstack and its LE Secure Connections ECC */
        cfg.task_core_id = 1;
        if (!async_context_freertos_init(&s_ctx, &cfg)) {
            LOG_E(TAG, "no memory for the radio's async task");
            return false;
        }
        s_ctx_ready = true;
    }
    cyw43_arch_set_async_context(&s_ctx.core);
    if (cyw43_arch_init() != 0) { /* also sets up BTstack (btstack_cyw43_init) */
        LOG_E(TAG, "radio chip did not start");
        return false;
    }
    s_chip_on = true;
    LOG_I(TAG, "radio chip on");
    bt_pico_stack_init();
    return true;
}

void radio_chip_down_if_idle(void)
{
    if (s_chip_on && s_state == HAL_WIFI_OFF && !bt_pico_is_on()) {
        cyw43_arch_deinit(); /* powers the chip off (WL_REG_ON low) */
        s_chip_on = false;
        bt_pico_chip_off();
        LOG_I(TAG, "radio chip off");
    }
}

bool radio_lock(void)
{
    if (!s_ctx_ready) {
        return false;
    }
    async_context_acquire_lock_blocking(&s_ctx.core);
    return true;
}

void radio_unlock(void)
{
    async_context_release_lock(&s_ctx.core);
}

bool radio_bt_command(radio_bt_cmd_t cmd, const char *name, const hal_bt_dev_t *dev, int arg)
{
    cmd_t c = {.kind = CMD_BT, .bt = cmd, .arg = arg};
    if (name) {
        snprintf(c.ssid, sizeof(c.ssid), "%s", name);
    }
    if (dev) {
        c.dev = *dev;
    }
    return send_cmd(&c);
}

/* ---- Wi-Fi ------------------------------------------------------------------------------ */

static void do_on(void)
{
    if (s_state != HAL_WIFI_OFF) {
        return;
    }
    set_state(HAL_WIFI_STARTING);
    if (!radio_chip_up()) {
        set_state(HAL_WIFI_OFF);
        post(HAL_WIFI_EV_CONNECT, HAL_WIFI_E_NO_RADIO);
        return;
    }
    cyw43_arch_enable_sta_mode();
    cyw43_arch_lwip_begin();
    netif_set_link_callback(&cyw43_state.netif[CYW43_ITF_STA], link_cb);
    cyw43_arch_lwip_end();
    LOG_I(TAG, "radio on");
    set_state(HAL_WIFI_READY);
}

static void do_off(void)
{
    stop_rejoin();
    net_pico_wifi_down();
    if (s_state != HAL_WIFI_OFF) {
        if (s_state == HAL_WIFI_CONNECTED) {
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        }
        cyw43_arch_disable_sta_mode();
        set_ssid("");
        LOG_I(TAG, "Wi-Fi off");
        set_state(HAL_WIFI_OFF);
        radio_chip_down_if_idle(); /* stays powered while Bluetooth is on */
    }
}

/* Deep sleep: both off, chip unpowered; the user's choices are not touched. */
static void do_sleep_off(void)
{
    do_off();
    if (bt_pico_is_on()) {
        bt_pico_run(RADIO_BT_OFF, NULL, NULL, 0);
    }
    radio_chip_down_if_idle();
    xSemaphoreGive(s_off_sem);
}

static int scan_cb(void *env, const cyw43_ev_scan_result_t *r)
{
    (void)env;
    if (r->ssid_len == 0 || r->ssid_len > HAL_WIFI_SSID_MAX) {
        return 0; /* hidden network */
    }
    char ssid[HAL_WIFI_SSID_MAX + 1];
    memcpy(ssid, r->ssid, r->ssid_len);
    ssid[r->ssid_len] = '\0';
    for (int i = 0; i < s_found_n; i++) { /* one entry per name, strongest signal */
        if (!strcmp(s_found[i].ssid, ssid)) {
            if (r->rssi > s_found[i].rssi) {
                s_found[i].rssi = r->rssi;
            }
            return 0;
        }
    }
    if (s_found_n < HAL_WIFI_SCAN_MAX) {
        hal_wifi_net_t *n = &s_found[s_found_n++];
        memcpy(n->ssid, ssid, sizeof(ssid));
        n->rssi = r->rssi;
        n->secure = r->auth_mode != 0;
    }
    return 0;
}

static void do_scan(void)
{
    if (s_state != HAL_WIFI_READY && s_state != HAL_WIFI_CONNECTED) {
        return;
    }
    int back = s_state;
    set_state(HAL_WIFI_SCANNING);
    s_found_n = 0;
    cyw43_wifi_scan_options_t opts = {0};
    if (cyw43_wifi_scan(&cyw43_state, &opts, NULL, scan_cb) == 0) {
        for (int t = 0; t < SCAN_MS / 100 && cyw43_wifi_scan_active(&cyw43_state); t++) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    } else {
        LOG_W(TAG, "scan did not start");
    }
    /* Strongest first. */
    for (int i = 1; i < s_found_n; i++) {
        hal_wifi_net_t t = s_found[i];
        int k = i - 1;
        while (k >= 0 && s_found[k].rssi < t.rssi) {
            s_found[k + 1] = s_found[k];
            k--;
        }
        s_found[k + 1] = t;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_nets, s_found, sizeof(s_nets));
    s_nets_n = s_found_n;
    xSemaphoreGive(s_lock);
    LOG_I(TAG, "scan: %d network(s)", s_nets_n);
    for (int i = 0; i < s_nets_n; i++) {
        LOG_I(TAG, "  %-32s %4d dBm %s", s_nets[i].ssid, s_nets[i].rssi,
              s_nets[i].secure ? "secured" : "open");
    }
    set_state(back);
    post(HAL_WIFI_EV_SCAN, s_nets_n);
}

static bool in_last_scan(const char *ssid)
{
    for (int i = 0; i < s_nets_n; i++) {
        if (!strcmp(s_nets[i].ssid, ssid)) {
            return true;
        }
    }
    return false;
}

/* Joins c->ssid; `retry` = the task rejoining by itself after a lost connection. */
static void do_connect(const cmd_t *c, bool retry)
{
    if (s_state != HAL_WIFI_READY && s_state != HAL_WIFI_CONNECTED) {
        return;
    }
    if (!retry) {
        stop_rejoin(); /* the user chose a network */
    }
    if (s_state == HAL_WIFI_CONNECTED) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    }
    set_ssid(c->ssid);
    set_state(HAL_WIFI_CONNECTING);
    /* WPA/WPA2 covers nearly every home router; WPA3-only networks are not supported. */
    uint32_t auth = c->pass[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
    int rc =
        cyw43_arch_wifi_connect_timeout_ms(c->ssid, c->pass[0] ? c->pass : NULL, auth, CONNECT_MS);
    int res;
    if (rc == 0) {
        res = HAL_WIFI_OK;
    } else if (rc == PICO_ERROR_BADAUTH) {
        res = HAL_WIFI_E_AUTH;
    } else if (rc == PICO_ERROR_TIMEOUT && !in_last_scan(c->ssid)) {
        res = HAL_WIFI_E_NOT_FOUND; /* the SDK reports "no such network" as a timeout */
    } else {
        res = HAL_WIFI_E_FAILED;
    }
    if (res == HAL_WIFI_OK) {
        char ip[20];
        hal_wifi_address(ip, sizeof(ip));
        LOG_I(TAG, "joined %s, address %s", c->ssid, ip);
        stop_rejoin();
        /* Kept for rejoining if the connection is lost later. */
        snprintf(s_rejoin_ssid, sizeof(s_rejoin_ssid), "%s", c->ssid);
        snprintf(s_rejoin_pass, sizeof(s_rejoin_pass), "%s", c->pass);
        set_state(HAL_WIFI_CONNECTED);
    } else {
        LOG_W(TAG, "join %s failed (%d)%s", c->ssid, rc, retry ? "; will retry" : "");
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        set_ssid("");
        set_state(HAL_WIFI_READY);
        if (retry) {
            s_rejoin = true;
            s_rejoin_ms = s_rejoin_ms * 2 > REJOIN_MAX_MS ? REJOIN_MAX_MS : s_rejoin_ms * 2;
        }
    }
    post(HAL_WIFI_EV_CONNECT, res);
}

/* The link went down: if the chip agrees, the connection is lost; rejoin later. */
static void do_link_check(void)
{
    if (s_state != HAL_WIFI_CONNECTED ||
        cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_JOIN) {
        return; /* left on purpose, or a stale check */
    }
    LOG_W(TAG, "connection to %s lost; rejoining in %d s", s_rejoin_ssid, REJOIN_FIRST_MS / 1000);
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    set_ssid("");
    set_state(HAL_WIFI_READY);
    s_rejoin = true;
    s_rejoin_ms = REJOIN_FIRST_MS;
}

static void do_rejoin(void)
{
    cmd_t c = {.kind = CMD_CONNECT};
    snprintf(c.ssid, sizeof(c.ssid), "%s", s_rejoin_ssid);
    snprintf(c.pass, sizeof(c.pass), "%s", s_rejoin_pass);
    s_rejoin = false;
    LOG_I(TAG, "rejoining %s", c.ssid);
    do_connect(&c, true);
    memset(c.pass, 0, sizeof(c.pass));
}

static void do_disconnect(void)
{
    stop_rejoin();
    if (s_state == HAL_WIFI_CONNECTED) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        set_ssid("");
        LOG_I(TAG, "left the network");
        set_state(HAL_WIFI_READY);
    }
}

/* Called by lwIP's SNTP client (tcpip thread) with Unix seconds. */
void wifi_pico_sntp_time(unsigned long sec)
{
    s_sntp_sec = sec;
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

static void do_time(void)
{
    if (s_state != HAL_WIFI_CONNECTED) {
        return;
    }
    s_sntp_sec = 0;
    ulTaskNotifyTake(pdTRUE, 0); /* drop a stale notification */
    cyw43_arch_lwip_begin();
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, SNTP_SERVER);
    sntp_init();
    cyw43_arch_lwip_end();
    bool got = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SNTP_MS)) > 0 && s_sntp_sec > 0;
    cyw43_arch_lwip_begin();
    sntp_stop();
    cyw43_arch_lwip_end();
    if (got) {
        s_time = (int64_t)s_sntp_sec;
        LOG_I(TAG, "time from %s: %lu", SNTP_SERVER, s_sntp_sec);
    } else {
        LOG_W(TAG, "no answer from %s", SNTP_SERVER);
    }
    post(HAL_WIFI_EV_TIME, got ? HAL_WIFI_OK : HAL_WIFI_E_FAILED);
}

static void wifi_task(void *param)
{
    (void)param;
    cmd_t c;
    for (;;) {
        TickType_t wait = s_rejoin ? pdMS_TO_TICKS(s_rejoin_ms) : portMAX_DELAY;
        if (xQueueReceive(s_queue, &c, wait) != pdTRUE) {
            if (s_rejoin && s_state == HAL_WIFI_READY) {
                do_rejoin();
            } else {
                s_rejoin = false;
            }
            continue;
        }
        switch (c.kind) {
        case CMD_ON:
            do_on();
            break;
        case CMD_OFF:
            do_off();
            break;
        case CMD_SCAN:
            do_scan();
            break;
        case CMD_CONNECT:
            do_connect(&c, false);
            break;
        case CMD_DISCONNECT:
            do_disconnect();
            break;
        case CMD_TIME:
            do_time();
            break;
        case CMD_LINK_CHECK:
            do_link_check();
            break;
        case CMD_BT:
            bt_pico_run(c.bt, c.ssid, &c.dev, c.arg);
            break;
        case CMD_SLEEP_OFF:
            do_sleep_off();
            break;
        }
        memset(c.pass, 0, sizeof(c.pass)); /* do not leave the password on the stack */
    }
}

/* Before deep sleep (drv_before_off): the radio off, and wait for it. The user's Wi-Fi
 * choice is left alone, so the OS turns it back on after waking. */
static bool sleep_off(bool off)
{
    if (!off) {
        return true;
    }
    if (!s_queue || !s_chip_on) {
        return true;
    }
    LOG_I(TAG, "turning the radio off for deep sleep (Wi-Fi and Bluetooth settings unchanged)");
    xSemaphoreTake(s_off_sem, 0); /* drop a stale give */
    cmd_t c = {.kind = CMD_SLEEP_OFF};
    if (xQueueSendToFront(s_queue, &c, pdMS_TO_TICKS(1000)) != pdTRUE) {
        return false;
    }
    if (xSemaphoreTake(s_off_sem, pdMS_TO_TICKS(SLEEP_OFF_MS)) != pdTRUE || s_chip_on) {
        LOG_E(TAG, "the radio did not turn off; staying on");
        return false;
    }
    return true;
}

void wifi_pico_start(void)
{
    s_queue = xQueueCreate(6, sizeof(cmd_t));
    s_lock = xSemaphoreCreateMutex();
    s_off_sem = xSemaphoreCreateBinary();
    xTaskCreate(wifi_task, "wifi", WIFI_STACK_WORDS, NULL, tskIDLE_PRIORITY + 2, &s_task);
    vTaskCoreAffinitySet(s_task, 1u << 1);
    drv_before_off(sleep_off);
}

/* ---- hal.h ----------------------------------------------------------------------------- */

void hal_wifi_on(void)
{
    simple(CMD_ON);
}

void hal_wifi_off(void)
{
    simple(CMD_OFF);
}

int hal_wifi_state(void)
{
    return s_state;
}

void hal_wifi_scan(void)
{
    simple(CMD_SCAN);
}

int hal_wifi_networks(hal_wifi_net_t *out, int cap)
{
    if (!s_lock) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_nets_n < cap ? s_nets_n : cap;
    memcpy(out, s_nets, (size_t)n * sizeof(*out));
    xSemaphoreGive(s_lock);
    return n;
}

void hal_wifi_connect(const char *ssid, const char *password)
{
    cmd_t c = {.kind = CMD_CONNECT};
    snprintf(c.ssid, sizeof(c.ssid), "%s", ssid);
    snprintf(c.pass, sizeof(c.pass), "%s", password ? password : "");
    send_cmd(&c);
    memset(c.pass, 0, sizeof(c.pass));
}

void hal_wifi_disconnect(void)
{
    simple(CMD_DISCONNECT);
}

bool hal_wifi_ssid(char *out, int cap)
{
    if (!s_lock || (s_state != HAL_WIFI_CONNECTED && s_state != HAL_WIFI_CONNECTING)) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(out, (size_t)cap, "%s", s_ssid);
    xSemaphoreGive(s_lock);
    return out[0] != '\0';
}

bool hal_wifi_address(char *out, int cap)
{
    if (s_state != HAL_WIFI_CONNECTED && s_state != HAL_WIFI_CONNECTING) {
        return false;
    }
    const ip4_addr_t *a = netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]);
    if (ip4_addr_isany(a)) {
        return false;
    }
    snprintf(out, (size_t)cap, "%s", ip4addr_ntoa(a));
    return true;
}

void hal_wifi_get_time(void)
{
    simple(CMD_TIME);
}

int64_t hal_wifi_time(void)
{
    return s_time;
}
