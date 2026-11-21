/*
 * wifi_pico.c — Wi-Fi (hal.h) on the Pico 2 W's CYW43439, through pico_cyw43_arch with
 * lwIP on FreeRTOS. Rev 1 uses the same chip on the RM2 module.
 *
 * UNTESTED ON HARDWARE (no board available yet). Written against pico-sdk 2.3.1.
 *
 * Power (CLAUDE.md §3): the radio is powered only between hal_wifi_on() and
 * hal_wifi_off(). Off is cyw43_arch_deinit(), which ends in cyw43_init() driving
 * WL_REG_ON low (cyw43-driver src/cyw43_ctrl.c), so the chip is unpowered, not idle.
 * Its pins (GP23 WL_ON, GP24 data, GP25 CS, GP29 clock) are fixed by the Pico 2 W.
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
#include "board.h"
#include "hal.h"
#include "lwip/apps/sntp.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "os/evt.h"
#include "pico/async_context_freertos.h"
#include "pico/cyw43_arch.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#define TAG "wifi"

#define WIFI_STACK_WORDS 768
#define CONNECT_MS       20000
#define SCAN_MS          10000
#define SNTP_MS          10000
#define SNTP_SERVER      "pool.ntp.org"

typedef enum { CMD_ON, CMD_OFF, CMD_SCAN, CMD_CONNECT, CMD_DISCONNECT, CMD_TIME } cmd_kind_t;

typedef struct {
    cmd_kind_t kind;
    char ssid[HAL_WIFI_SSID_MAX + 1];
    char pass[HAL_WIFI_PASS_MAX + 1];
} cmd_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static volatile int s_state = HAL_WIFI_OFF;
static async_context_freertos_t s_ctx;
static bool s_ctx_ready;

/* Scan results: filled by the scan callback (async context), read under the lock. */
static hal_wifi_net_t s_found[HAL_WIFI_SCAN_MAX];
static int s_found_n;
static hal_wifi_net_t s_nets[HAL_WIFI_SCAN_MAX];
static int s_nets_n;
static SemaphoreHandle_t s_lock;

static volatile int64_t s_time;
static volatile unsigned long s_sntp_sec;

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

static void do_on(void)
{
    if (s_state != HAL_WIFI_OFF) {
        return;
    }
    set_state(HAL_WIFI_STARTING);
    if (!s_ctx_ready) {
        async_context_freertos_config_t cfg = async_context_freertos_default_config();
        cfg.task_stack_size = 1024; /* words */
        cfg.task_core_id = 1;
        if (!async_context_freertos_init(&s_ctx, &cfg)) {
            LOG_E(TAG, "no memory for the radio task");
            set_state(HAL_WIFI_OFF);
            post(HAL_WIFI_EV_CONNECT, HAL_WIFI_E_NO_RADIO);
            return;
        }
        s_ctx_ready = true;
    }
    cyw43_arch_set_async_context(&s_ctx.core);
    if (cyw43_arch_init() != 0) {
        LOG_E(TAG, "radio did not start");
        set_state(HAL_WIFI_OFF);
        post(HAL_WIFI_EV_CONNECT, HAL_WIFI_E_NO_RADIO);
        return;
    }
    cyw43_arch_enable_sta_mode();
    LOG_I(TAG, "radio on");
    set_state(HAL_WIFI_READY);
}

static void do_off(void)
{
    if (s_state == HAL_WIFI_OFF) {
        return;
    }
    if (s_state == HAL_WIFI_CONNECTED) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    }
    cyw43_arch_deinit(); /* powers the chip off (WL_REG_ON low) */
    LOG_I(TAG, "radio off");
    set_state(HAL_WIFI_OFF);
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

static void do_connect(const cmd_t *c)
{
    if (s_state != HAL_WIFI_READY && s_state != HAL_WIFI_CONNECTED) {
        return;
    }
    if (s_state == HAL_WIFI_CONNECTED) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    }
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
        set_state(HAL_WIFI_CONNECTED);
    } else {
        LOG_W(TAG, "join %s failed (%d)", c->ssid, rc);
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        set_state(HAL_WIFI_READY);
    }
    post(HAL_WIFI_EV_CONNECT, res);
}

static void do_disconnect(void)
{
    if (s_state == HAL_WIFI_CONNECTED) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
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
        xQueueReceive(s_queue, &c, portMAX_DELAY);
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
            do_connect(&c);
            break;
        case CMD_DISCONNECT:
            do_disconnect();
            break;
        case CMD_TIME:
            do_time();
            break;
        }
        memset(c.pass, 0, sizeof(c.pass)); /* do not leave the password on the stack */
    }
}

void wifi_pico_start(void)
{
    s_queue = xQueueCreate(4, sizeof(cmd_t));
    s_lock = xSemaphoreCreateMutex();
    xTaskCreate(wifi_task, "wifi", WIFI_STACK_WORDS, NULL, tskIDLE_PRIORITY + 2, &s_task);
    vTaskCoreAffinitySet(s_task, 1u << 1);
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
