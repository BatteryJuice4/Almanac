/*
 * bt_pico.c — Bluetooth Low Energy (hal.h) on the CYW43439 through BTstack, and the beam
 * transport between Pico PDAs (docs/beam.md).
 *
 * UNTESTED ON HARDWARE (no board available yet). Written against pico-sdk 2.3.1 and its
 * BTstack (v1.8). Settings in bt/btstack_config.h; GATT database in bt/pda_beam.gatt.
 *
 * Power: Bluetooth is on between hal_bt_on() and hal_bt_off() (the user's choice,
 * os/bt.c); the chip is shared with Wi-Fi (radio.h) and unpowered when both are off.
 *
 * Threads: hal_bt_*() queue commands for the radio task (wifi_pico.c), which calls
 * bt_pico_run() and makes BTstack calls under radio_lock(). BTstack's callbacks (events,
 * GATT writes, timers) run in the cyw43 async context on core 1, which holds that lock.
 * The beam buffer and the scan results are shared with the UI task under the same lock.
 *
 * While on, the device advertises the beam service (connectable, every ~1 s) with its
 * name in the scan response, so other Pico PDAs find it. Sending: connect, require an
 * encrypted link (LE Secure Connections, "just works", no bonding), find the beam
 * characteristic, write START / DATA... / END, disconnect. Receiving: the same writes
 * arrive in att_write(); a complete, intact beam posts HAL_BT_EV_RECEIVED.
 *
 * Pairing keys (later: keyboards, phones) go to BTstack's flash bank, moved below the
 * LittleFS area by PICO_FLASH_BANK_STORAGE_OFFSET (CMakeLists.txt); the SDK's default
 * place is inside it.
 */
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "btstack.h"
#include "hardware/regs/addressmap.h"
#include "hal.h"
#include "os/evt.h"
#include "pda_beam.h" /* generated from bt/pda_beam.gatt */
#include "pico/btstack_flash_bank.h"
#include "radio.h"

#define TAG "bt"

#define SCAN_MS      4000
#define SEND_MS      20000  /* whole beam, connect to disconnect */
#define ADV_INTERVAL 0x0640 /* 1 s in 0.625 ms units: found within a few seconds */

/* Beam packets (first byte of each GATT write) */
#define PKT_START 0x01 /* u32 total length */
#define PKT_DATA  0x02 /* bytes */
#define PKT_END   0x03 /* u32 CRC-32 of the whole beam */
/* Our ATT error codes (application range 0x80-0x9F) */
#define ATT_E_BUSY    0x80
#define ATT_E_TOO_BIG 0x81
#define ATT_E_BAD     0x82

#define BEAM_CHAR_HANDLE ATT_CHARACTERISTIC_7d1b0002_5c3e_4a8f_9b2e_6f1d8a3c4e50_01_VALUE_HANDLE
#define NAME_CHAR_HANDLE ATT_CHARACTERISTIC_GAP_DEVICE_NAME_01_VALUE_HANDLE

/* 7d1b0001-5c3e-4a8f-9b2e-6f1d8a3c4e50 / ...0002, as BTstack takes them (big-endian). */
static const uint8_t s_svc_uuid[16] = {0x7d, 0x1b, 0x00, 0x01, 0x5c, 0x3e, 0x4a, 0x8f,
                                       0x9b, 0x2e, 0x6f, 0x1d, 0x8a, 0x3c, 0x4e, 0x50};
static const uint8_t s_chr_uuid[16] = {0x7d, 0x1b, 0x00, 0x02, 0x5c, 0x3e, 0x4a, 0x8f,
                                       0x9b, 0x2e, 0x6f, 0x1d, 0x8a, 0x3c, 0x4e, 0x50};

static volatile int s_state = HAL_BT_OFF;
static bool s_want_on; /* radio task: the user turned Bluetooth on */
static char s_name[HAL_BT_NAME_MAX + 1] = "Pico PDA";

/* Advertising: flags + our service UUID (little-endian); scan response: the name. */
static uint8_t s_adv[3 + 18];
static uint8_t s_scan_rsp[2 + HAL_BT_NAME_MAX];

/* Scan (async context fills, UI reads; under the lock) */
static hal_bt_dev_t s_found[HAL_BT_SCAN_MAX];
static int s_found_n;
static bool s_scan_pda_only;
static btstack_timer_source_t s_scan_timer;

/* Beam buffer (under the lock) */
static uint8_t s_buf[HAL_BT_BEAM_MAX];
static enum { BUF_FREE, BUF_TX, BUF_RX_PART, BUF_RX } s_buf_use;
static int s_rx_len, s_rx_got;
static hci_con_handle_t s_rx_con = HCI_CON_HANDLE_INVALID;

/* Sending (async context) */
static struct {
    bool active;
    hal_bt_dev_t to;
    int len, sent; /* bytes of the beam written so far */
    int stage;     /* 0 connect, 1 service, 2 characteristic, 3 START, 4 DATA, 5 END */
    int result;
    hci_con_handle_t con;
    gatt_client_service_t svc;
    gatt_client_characteristic_t chr;
    bool have_svc, have_chr;
    uint8_t pkt[1 + 244]; /* opcode + up to MTU 247 - 3 */
    btstack_timer_source_t timer;
} s_tx;

static btstack_packet_callback_registration_t s_hci_reg, s_sm_reg;
static bool s_flash_ok = true;

/* ---- Helpers --------------------------------------------------------------------------- */

static void post(int ev, int value)
{
    evt_post_ctl(EVT_BT, (unsigned)ev, value);
}

static void set_state(int st)
{
    if (st != s_state) {
        s_state = st;
        post(HAL_BT_EV_STATE, st);
    }
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t crc(const uint8_t *data, int len)
{
    return btstack_crc32_finalize(btstack_crc32_update(btstack_crc32_init(), data, (uint32_t)len));
}

/* ---- Advertising ----------------------------------------------------------------------- */

static void setup_advertising(void)
{
    s_adv[0] = 2;
    s_adv[1] = BLUETOOTH_DATA_TYPE_FLAGS;
    s_adv[2] = 0x06; /* LE general discoverable, no BR/EDR */
    s_adv[3] = 17;
    s_adv[4] = BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS;
    reverse_128(s_svc_uuid, &s_adv[5]);
    int n = (int)strlen(s_name);
    s_scan_rsp[0] = (uint8_t)(n + 1);
    s_scan_rsp[1] = BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME;
    memcpy(&s_scan_rsp[2], s_name, (size_t)n);
    bd_addr_t none = {0};
    gap_advertisements_set_params(ADV_INTERVAL, ADV_INTERVAL, 0 /* ADV_IND */, 0, none, 0x07, 0);
    gap_advertisements_set_data(sizeof(s_adv), s_adv);
    gap_scan_response_set_data((uint8_t)(n + 2), s_scan_rsp);
}

/* ---- GATT server (receiving) ----------------------------------------------------------- */

static uint16_t att_read(hci_con_handle_t con, uint16_t handle, uint16_t offset, uint8_t *buf,
                         uint16_t size)
{
    (void)con;
    if (handle == NAME_CHAR_HANDLE) {
        return att_read_callback_handle_blob((const uint8_t *)s_name, (uint16_t)strlen(s_name),
                                             offset, buf, size);
    }
    return 0;
}

static int att_write(hci_con_handle_t con, uint16_t handle, uint16_t mode, uint16_t offset,
                     uint8_t *buf, uint16_t size)
{
    (void)mode;
    if (handle != BEAM_CHAR_HANDLE) {
        return 0;
    }
    if (offset != 0 || size < 1) {
        return ATT_E_BAD;
    }
    switch (buf[0]) {
    case PKT_START: {
        if (size < 5) {
            return ATT_E_BAD;
        }
        uint32_t len = get_u32(buf + 1);
        if (s_buf_use != BUF_FREE) {
            return ATT_E_BUSY;
        }
        if (len == 0 || len > HAL_BT_BEAM_MAX) {
            return ATT_E_TOO_BIG;
        }
        s_buf_use = BUF_RX_PART;
        s_rx_len = (int)len;
        s_rx_got = 0;
        s_rx_con = con;
        return 0;
    }
    case PKT_DATA:
        if (s_buf_use != BUF_RX_PART || con != s_rx_con) {
            return ATT_E_BAD;
        }
        if (s_rx_got + size - 1 > s_rx_len) {
            s_buf_use = BUF_FREE;
            return ATT_E_TOO_BIG;
        }
        memcpy(s_buf + s_rx_got, buf + 1, size - 1u);
        s_rx_got += size - 1;
        return 0;
    case PKT_END:
        if (s_buf_use != BUF_RX_PART || con != s_rx_con || size < 5) {
            return ATT_E_BAD;
        }
        if (s_rx_got != s_rx_len || crc(s_buf, s_rx_len) != get_u32(buf + 1)) {
            LOG_W(TAG, "beam damaged (%d of %d bytes); dropped", s_rx_got, s_rx_len);
            s_buf_use = BUF_FREE;
            return ATT_E_BAD;
        }
        s_buf_use = BUF_RX;
        s_rx_con = HCI_CON_HANDLE_INVALID;
        LOG_I(TAG, "beam received (%d bytes)", s_rx_len);
        post(HAL_BT_EV_RECEIVED, s_rx_len);
        return 0;
    default:
        return ATT_E_BAD;
    }
}

/* ---- Sending (GATT client) ------------------------------------------------------------- */

static void tx_finish(int result)
{
    if (!s_tx.active) {
        return;
    }
    s_tx.active = false;
    btstack_run_loop_remove_timer(&s_tx.timer);
    s_buf_use = BUF_FREE;
    LOG_I(TAG, "beam to %s: %d", s_tx.to.name, result);
    if (s_state == HAL_BT_SENDING) {
        set_state(HAL_BT_READY);
    }
    if (s_want_on) {
        gap_advertisements_enable(1);
    }
    post(HAL_BT_EV_SENT, result);
}

/* Ends the connection; tx_finish() runs on the disconnection event. */
static void tx_fail(int result)
{
    s_tx.result = result;
    if (s_tx.con != HCI_CON_HANDLE_INVALID) {
        gap_disconnect(s_tx.con);
    } else {
        gap_connect_cancel();
        tx_finish(result);
    }
}

static void tx_timeout(btstack_timer_source_t *t)
{
    (void)t;
    LOG_W(TAG, "beam timed out at stage %d", s_tx.stage);
    tx_fail(s_tx.stage == 0 ? HAL_BT_E_NOT_FOUND : HAL_BT_E_FAILED);
}

static void gatt_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size);

static void tx_write_next(void)
{
    uint16_t mtu = 23;
    gatt_client_get_mtu(s_tx.con, &mtu);
    int room = (int)mtu - 3 - 1;
    if (room > (int)sizeof(s_tx.pkt) - 1) {
        room = (int)sizeof(s_tx.pkt) - 1;
    }
    int n;
    if (s_tx.stage == 3) {
        s_tx.pkt[0] = PKT_START;
        put_u32(s_tx.pkt + 1, (uint32_t)s_tx.len);
        n = 5;
    } else if (s_tx.stage == 4) {
        int left = s_tx.len - s_tx.sent;
        n = left < room ? left : room;
        s_tx.pkt[0] = PKT_DATA;
        memcpy(s_tx.pkt + 1, s_buf + s_tx.sent, (size_t)n);
        s_tx.sent += n;
        n++;
    } else {
        s_tx.pkt[0] = PKT_END;
        put_u32(s_tx.pkt + 1, crc(s_buf, s_tx.len));
        n = 5;
    }
    if (gatt_client_write_value_of_characteristic(gatt_handler, s_tx.con, s_tx.chr.value_handle,
                                                  (uint16_t)n, s_tx.pkt) != ERROR_CODE_SUCCESS) {
        tx_fail(HAL_BT_E_FAILED);
    }
}

static void gatt_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || !s_tx.active) {
        return;
    }
    switch (hci_event_packet_get_type(packet)) {
    case GATT_EVENT_SERVICE_QUERY_RESULT:
        gatt_event_service_query_result_get_service(packet, &s_tx.svc);
        s_tx.have_svc = true;
        break;
    case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT:
        gatt_event_characteristic_query_result_get_characteristic(packet, &s_tx.chr);
        s_tx.have_chr = true;
        break;
    case GATT_EVENT_QUERY_COMPLETE: {
        uint8_t st = gatt_event_query_complete_get_att_status(packet);
        if (st != ATT_ERROR_SUCCESS) {
            LOG_W(TAG, "beam refused at stage %d (ATT 0x%02x)", s_tx.stage, st);
            tx_fail(st == ATT_E_BUSY      ? HAL_BT_E_BUSY
                    : st == ATT_E_TOO_BIG ? HAL_BT_E_TOO_BIG
                                          : HAL_BT_E_FAILED);
            return;
        }
        if (s_tx.stage == 1) {
            if (!s_tx.have_svc) {
                tx_fail(HAL_BT_E_NOT_FOUND); /* not a Pico PDA after all */
                return;
            }
            s_tx.stage = 2;
            gatt_client_discover_characteristics_for_service_by_uuid128(gatt_handler, s_tx.con,
                                                                        &s_tx.svc, s_chr_uuid);
        } else if (s_tx.stage == 2) {
            if (!s_tx.have_chr) {
                tx_fail(HAL_BT_E_NOT_FOUND);
                return;
            }
            s_tx.stage = 3;
            tx_write_next();
        } else if (s_tx.stage == 3 || (s_tx.stage == 4 && s_tx.sent < s_tx.len)) {
            s_tx.stage = 4;
            tx_write_next();
        } else if (s_tx.stage == 4) {
            s_tx.stage = 5;
            tx_write_next();
        } else { /* END accepted: delivered */
            tx_fail(HAL_BT_OK);
        }
        break;
    }
    default:
        break;
    }
}

/* ---- Scanning -------------------------------------------------------------------------- */

static void scan_report(const uint8_t *packet)
{
    bd_addr_t addr;
    gap_event_advertising_report_get_address(packet, addr);
    uint8_t len = gap_event_advertising_report_get_data_length(packet);
    const uint8_t *data = gap_event_advertising_report_get_data(packet);
    int i = 0;
    while (i < s_found_n && memcmp(s_found[i].addr, addr, 6) != 0) {
        i++;
    }
    if (i == s_found_n) {
        if (s_found_n == HAL_BT_SCAN_MAX) {
            return;
        }
        memset(&s_found[i], 0, sizeof(s_found[i]));
        memcpy(s_found[i].addr, addr, 6);
        s_found[i].addr_type = gap_event_advertising_report_get_address_type(packet);
        s_found[i].rssi = -127;
        s_found_n++;
    }
    hal_bt_dev_t *d = &s_found[i];
    int8_t rssi = gap_event_advertising_report_get_rssi(packet);
    if (rssi > d->rssi) {
        d->rssi = rssi;
    }
    ad_context_t ad;
    for (ad_iterator_init(&ad, len, data); ad_iterator_has_more(&ad); ad_iterator_next(&ad)) {
        uint8_t t = ad_iterator_get_data_type(&ad);
        uint8_t n = ad_iterator_get_data_len(&ad);
        const uint8_t *v = ad_iterator_get_data(&ad);
        if (t == BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME ||
            (t == BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME && !d->name[0])) {
            int k = n < HAL_BT_NAME_MAX ? n : HAL_BT_NAME_MAX;
            memcpy(d->name, v, (size_t)k);
            d->name[k] = '\0';
        } else if (t == BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS ||
                   t == BLUETOOTH_DATA_TYPE_INCOMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS) {
            for (int k = 0; k + 16 <= n; k += 16) {
                uint8_t u[16];
                reverse_128(v + k, u);
                if (!memcmp(u, s_svc_uuid, 16)) {
                    d->pda = true;
                }
            }
        }
    }
}

static void scan_end(btstack_timer_source_t *t)
{
    (void)t;
    gap_stop_scan();
    int n = 0;
    for (int i = 0; i < s_found_n; i++) { /* drop non-PDAs if asked */
        if (!s_scan_pda_only || s_found[i].pda) {
            s_found[n++] = s_found[i];
        }
    }
    s_found_n = n;
    for (int i = 1; i < s_found_n; i++) { /* strongest first */
        hal_bt_dev_t d = s_found[i];
        int k = i - 1;
        while (k >= 0 && s_found[k].rssi < d.rssi) {
            s_found[k + 1] = s_found[k];
            k--;
        }
        s_found[k + 1] = d;
    }
    LOG_I(TAG, "scan: %d device(s)", s_found_n);
    for (int i = 0; i < s_found_n; i++) {
        const uint8_t *a = s_found[i].addr;
        LOG_I(TAG, "  %02x:%02x:%02x:%02x:%02x:%02x %4d dBm %-24s%s", a[0], a[1], a[2], a[3], a[4],
              a[5], s_found[i].rssi, s_found[i].name, s_found[i].pda ? " (Pico PDA)" : "");
    }
    if (s_state == HAL_BT_SCANNING) {
        set_state(HAL_BT_READY);
    }
    post(HAL_BT_EV_SCAN, s_found_n);
}

/* ---- HCI events ------------------------------------------------------------------------ */

static void hci_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET) {
        return;
    }
    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING && s_want_on) {
            setup_advertising();
            gap_advertisements_enable(1);
            LOG_I(TAG, "on, as \"%s\"", s_name);
            set_state(HAL_BT_READY);
        }
        break;
    case GAP_EVENT_ADVERTISING_REPORT:
        if (s_state == HAL_BT_SCANNING) {
            scan_report(packet);
        }
        break;
    case HCI_EVENT_META_GAP:
        if (hci_event_gap_meta_get_subevent_code(packet) == GAP_SUBEVENT_LE_CONNECTION_COMPLETE &&
            s_tx.active && s_tx.stage == 0 &&
            gap_subevent_le_connection_complete_get_role(packet) == HCI_ROLE_MASTER) {
            if (gap_subevent_le_connection_complete_get_status(packet) != ERROR_CODE_SUCCESS) {
                s_tx.con = HCI_CON_HANDLE_INVALID;
                tx_finish(HAL_BT_E_NOT_FOUND);
                break;
            }
            s_tx.con = gap_subevent_le_connection_complete_get_connection_handle(packet);
            s_tx.stage = 1;
            /* The first query waits for encryption (required security level 2). */
            gatt_client_discover_primary_services_by_uuid128(gatt_handler, s_tx.con, s_svc_uuid);
        }
        break;
    case HCI_EVENT_DISCONNECTION_COMPLETE: {
        hci_con_handle_t h = hci_event_disconnection_complete_get_connection_handle(packet);
        if (s_tx.active && h == s_tx.con) {
            s_tx.con = HCI_CON_HANDLE_INVALID;
            tx_finish(s_tx.result);
        }
        if (h == s_rx_con && s_buf_use == BUF_RX_PART) {
            LOG_W(TAG, "sender left during a beam (%d of %d bytes)", s_rx_got, s_rx_len);
            s_buf_use = BUF_FREE;
            s_rx_con = HCI_CON_HANDLE_INVALID;
        }
        break;
    }
    default:
        break;
    }
}

static void sm_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET) {
        return;
    }
    switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST:
        sm_just_works_confirm(sm_event_just_works_request_get_handle(packet));
        break;
    case SM_EVENT_PAIRING_COMPLETE:
        if (sm_event_pairing_complete_get_status(packet) != ERROR_CODE_SUCCESS) {
            LOG_W(TAG, "encryption failed (%u)", sm_event_pairing_complete_get_status(packet));
        }
        break;
    default:
        break;
    }
}

/* ---- radio.h --------------------------------------------------------------------------- */

void bt_pico_stack_init(void)
{
    extern char __flash_binary_end[];
    uint32_t bank = XIP_BASE + PICO_FLASH_BANK_STORAGE_OFFSET;
    if ((uint32_t)(uintptr_t)__flash_binary_end > bank) {
        LOG_E(TAG, "firmware reaches the pairing-key flash area; Bluetooth disabled");
        s_flash_ok = false;
        return;
    }
    radio_lock();
    l2cap_init();
    sm_init();
    sm_set_io_capabilities(IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION); /* no bonding */
    att_server_init(profile_data, att_read, att_write);
    gatt_client_init();
    gatt_client_set_required_security_level(LEVEL_2); /* encrypted before any query */
    s_hci_reg.callback = hci_handler;
    hci_add_event_handler(&s_hci_reg);
    s_sm_reg.callback = sm_handler;
    sm_add_event_handler(&s_sm_reg);
    radio_unlock();
}

bool bt_pico_is_on(void)
{
    return s_want_on;
}

void bt_pico_chip_off(void)
{
    s_want_on = false;
    s_state = HAL_BT_OFF; /* already announced by bt_off() */
}

static void bt_off(void)
{
    if (!s_want_on) {
        return;
    }
    radio_lock();
    btstack_run_loop_remove_timer(&s_scan_timer);
    if (s_tx.active) {
        s_tx.con = HCI_CON_HANDLE_INVALID;
        tx_finish(HAL_BT_E_FAILED);
    }
    s_want_on = false;
    gap_advertisements_enable(0);
    hci_power_control(HCI_POWER_OFF);
    if (s_buf_use == BUF_RX_PART || s_buf_use == BUF_RX) {
        s_buf_use = BUF_FREE; /* an unanswered beam is lost with the radio */
    }
    s_found_n = 0;
    radio_unlock();
    LOG_I(TAG, "off");
    set_state(HAL_BT_OFF);
}

void bt_pico_run(radio_bt_cmd_t cmd, const char *name, const hal_bt_dev_t *dev, int arg)
{
    switch (cmd) {
    case RADIO_BT_ON:
        if (name && name[0]) {
            snprintf(s_name, sizeof(s_name), "%s", name);
        }
        if (s_want_on) { /* rename */
            radio_lock();
            setup_advertising();
            radio_unlock();
            LOG_I(TAG, "now called \"%s\"", s_name);
            return;
        }
        set_state(HAL_BT_STARTING);
        if (!s_flash_ok || !radio_chip_up() || !s_flash_ok) {
            set_state(HAL_BT_OFF);
            radio_chip_down_if_idle();
            return;
        }
        s_want_on = true;
        radio_lock();
        hci_power_control(HCI_POWER_ON); /* READY on HCI_STATE_WORKING */
        radio_unlock();
        break;
    case RADIO_BT_OFF:
        bt_off();
        radio_chip_down_if_idle();
        break;
    case RADIO_BT_SCAN:
        if (s_state != HAL_BT_READY) {
            return;
        }
        radio_lock();
        s_found_n = 0;
        s_scan_pda_only = arg != 0;
        set_state(HAL_BT_SCANNING);
        gap_set_scan_params(1 /* active: ask for the name */, 0x0030, 0x0030, 0);
        gap_start_scan();
        btstack_run_loop_set_timer_handler(&s_scan_timer, scan_end);
        btstack_run_loop_set_timer(&s_scan_timer, SCAN_MS);
        btstack_run_loop_add_timer(&s_scan_timer);
        radio_unlock();
        break;
    case RADIO_BT_SEND:
        radio_lock();
        if (s_state != HAL_BT_READY || s_buf_use != BUF_TX || !dev) {
            s_buf_use = s_buf_use == BUF_TX ? BUF_FREE : s_buf_use;
            radio_unlock();
            post(HAL_BT_EV_SENT, HAL_BT_E_FAILED);
            return;
        }
        memset(&s_tx, 0, sizeof(s_tx));
        s_tx.active = true;
        s_tx.to = *dev;
        s_tx.len = arg;
        s_tx.con = HCI_CON_HANDLE_INVALID;
        s_tx.result = HAL_BT_E_FAILED;
        set_state(HAL_BT_SENDING);
        gap_advertisements_enable(0); /* one connection at a time */
        btstack_run_loop_set_timer_handler(&s_tx.timer, tx_timeout);
        btstack_run_loop_set_timer(&s_tx.timer, SEND_MS);
        btstack_run_loop_add_timer(&s_tx.timer);
        if (gap_connect(dev->addr, (bd_addr_type_t)dev->addr_type) != ERROR_CODE_SUCCESS) {
            tx_finish(HAL_BT_E_FAILED);
        }
        radio_unlock();
        break;
    }
}

/* ---- hal.h ----------------------------------------------------------------------------- */

void hal_bt_on(const char *name)
{
    radio_bt_command(RADIO_BT_ON, name, NULL, 0);
}

void hal_bt_off(void)
{
    radio_bt_command(RADIO_BT_OFF, NULL, NULL, 0);
}

int hal_bt_state(void)
{
    return s_state;
}

void hal_bt_scan(bool pda_only)
{
    radio_bt_command(RADIO_BT_SCAN, NULL, NULL, pda_only);
}

int hal_bt_devices(hal_bt_dev_t *out, int cap)
{
    bool locked = radio_lock();
    int n = s_found_n < cap ? s_found_n : cap;
    memcpy(out, s_found, (size_t)n * sizeof(*out));
    if (locked) {
        radio_unlock();
    }
    return n;
}

uint8_t *hal_bt_beam_buffer(void)
{
    bool locked = radio_lock();
    uint8_t *b = NULL;
    if (s_buf_use == BUF_FREE) {
        s_buf_use = BUF_TX;
        b = s_buf;
    }
    if (locked) {
        radio_unlock();
    }
    return b;
}

bool hal_bt_beam_send(const hal_bt_dev_t *to, int len)
{
    if (len <= 0 || len > HAL_BT_BEAM_MAX || s_buf_use != BUF_TX || s_state != HAL_BT_READY) {
        return false;
    }
    return radio_bt_command(RADIO_BT_SEND, NULL, to, len);
}

const uint8_t *hal_bt_beam_received(int *len)
{
    bool locked = radio_lock();
    const uint8_t *b = NULL;
    if (s_buf_use == BUF_RX) {
        *len = s_rx_len;
        b = s_buf;
    }
    if (locked) {
        radio_unlock();
    }
    return b;
}

void hal_bt_beam_done(void)
{
    bool locked = radio_lock();
    if (s_buf_use == BUF_RX || (s_buf_use == BUF_TX && !s_tx.active)) {
        s_buf_use = BUF_FREE;
    }
    if (locked) {
        radio_unlock();
    }
}
