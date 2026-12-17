/*
 * radio_bt.c — Bluetooth Low Energy (hal.h) on the CYW43439 through BTstack, and the beam
 * transport between Almanacs (docs/beam.md).
 *
 * UNTESTED ON HARDWARE (no board available yet). Written against pico-sdk 2.3.1 and its
 * BTstack (v1.8). Settings in bt/btstack_config.h; GATT database in bt/pda_beam.gatt.
 *
 * Power: Bluetooth is on between hal_bt_on() and hal_bt_off() (the user's choice,
 * os/bt.c); the chip is shared with Wi-Fi (radio.h) and unpowered when both are off.
 *
 * Threads: hal_bt_*() queue commands for the radio task (radio_wifi.c), which calls
 * bt_pico_run() and makes BTstack calls under radio_lock(). BTstack's callbacks (events,
 * GATT writes, timers) run in the cyw43 async context on core 1, which holds that lock.
 * The beam buffer and the scan results are shared with the UI task under the same lock.
 *
 * While on, the device advertises the beam service (connectable, every ~1 s) with its
 * name in the scan response, so other Almanacs find it. Sending: connect, require an
 * encrypted link (LE Secure Connections, "just works", no bonding), find the beam
 * characteristic, write START / DATA... / END, disconnect. Receiving: the same writes
 * arrive in att_write(); a complete, intact beam posts HAL_BT_EV_RECEIVED.
 *
 * Keyboards (HID over GATT host, boot protocol): pairing connects to the keyboard and
 * pairs with bonding (passkey shown here, typed on the keyboard, when it asks for one),
 * finds the HID service's Boot Keyboard Input Report, turns on its notifications and
 * selects the boot protocol; each 8-byte report goes to os/hidkey.c. Bonding is asked
 * for only while a keyboard pairs, so beams still leave no keys behind. Afterwards the
 * keyboard in use is reconnected through the controller's filter list
 * (gap_auto_connection_start) at a low scan duty (30 ms every 1.28 s) whenever it is
 * not connected; a beam send, a scan or a pairing stops that first (BTstack allows one
 * outgoing connection request at a time) and it resumes afterwards. Keyboards with
 * private addresses are found through the controller's address resolution.
 * Phone link (docs/link.md; GATT server): a paired phone or a Web Bluetooth page
 * connects to us (we keep advertising), writes requests to the link characteristic in
 * beam-style packets and gets the responses as notifications. The request is handed to
 * os/link.c (HAL_BT_EV_LINK) in the shared buffer; hal_bt_link_reply() sends the answer
 * from the same buffer. Only the paired phone may use it: its link must be encrypted
 * with authentication (passkey) and its identity address must be the paired phone's.
 * Pairing is accepted only in phone pairing mode (Settings > Bluetooth > Pair Phone):
 * bonding + MITM are asked for, the passkey is shown here and typed on the phone. A
 * passkey pairing at any other time is refused by disconnecting.
 *
 * Connections: one keyboard, one phone and one beam at a time (btstack_config.h).
 *
 * Pairing keys (keyboards, phones) go to BTstack's flash bank, moved below the
 * LittleFS area by PICO_FLASH_BANK_STORAGE_OFFSET (CMakeLists.txt); the SDK's default
 * place is inside it.
 */
#include <stdio.h>
#include <string.h>

#include "port.h"
#include "rp2350.h"
#include "btstack.h"
#include "hardware/regs/addressmap.h"
#include "hal.h"
#include "os/evt.h"
#include "os/hidkey.h"
#include "pda_beam.h" /* generated from bt/pda_beam.gatt */
#include "pico/btstack_flash_bank.h"
#include "radio.h"

#define TAG "bt"

#define SCAN_MS      4000
#define SEND_MS      20000  /* whole beam, connect to disconnect */
#define ADV_INTERVAL 0x0640 /* 1 s in 0.625 ms units: found within a few seconds */
#define KBD_PAIR_MS  60000  /* connect, pair (the user types the passkey), set up */
/* Waiting for the keyboard: scan 30 ms every 1.28 s (0.625 ms units), ~2% duty. */
#define KBD_SCAN_INTERVAL 0x0800
#define KBD_SCAN_WINDOW   0x0030
#define AUTH_BEAM         SM_AUTHREQ_SECURE_CONNECTION /* no bonding */
#define AUTH_KBD (SM_AUTHREQ_SECURE_CONNECTION | SM_AUTHREQ_BONDING | SM_AUTHREQ_MITM_PROTECTION)

/* Beam packets (first byte of each GATT write) */
#define PKT_START 0x01 /* u32 total length */
#define PKT_DATA  0x02 /* bytes */
#define PKT_END   0x03 /* u32 CRC-32 of the whole beam */
/* Our ATT error codes (application range 0x80-0x9F) */
#define ATT_E_BUSY    0x80
#define ATT_E_TOO_BIG 0x81
#define ATT_E_BAD     0x82

#define BEAM_CHAR_HANDLE ATT_CHARACTERISTIC_7d1b0002_5c3e_4a8f_9b2e_6f1d8a3c4e50_01_VALUE_HANDLE
#define LINK_REQ_HANDLE  ATT_CHARACTERISTIC_7d1b0011_5c3e_4a8f_9b2e_6f1d8a3c4e50_01_VALUE_HANDLE
#define LINK_RSP_HANDLE  ATT_CHARACTERISTIC_7d1b0012_5c3e_4a8f_9b2e_6f1d8a3c4e50_01_VALUE_HANDLE
#define LINK_RSP_CCC                                                                               \
    ATT_CHARACTERISTIC_7d1b0012_5c3e_4a8f_9b2e_6f1d8a3c4e50_01_CLIENT_CONFIGURATION_HANDLE
#define NAME_CHAR_HANDLE ATT_CHARACTERISTIC_GAP_DEVICE_NAME_01_VALUE_HANDLE

/* 7d1b0001-5c3e-4a8f-9b2e-6f1d8a3c4e50 / ...0002, as BTstack takes them (big-endian). */
static const uint8_t s_svc_uuid[16] = {0x7d, 0x1b, 0x00, 0x01, 0x5c, 0x3e, 0x4a, 0x8f,
                                       0x9b, 0x2e, 0x6f, 0x1d, 0x8a, 0x3c, 0x4e, 0x50};
static const uint8_t s_chr_uuid[16] = {0x7d, 0x1b, 0x00, 0x02, 0x5c, 0x3e, 0x4a, 0x8f,
                                       0x9b, 0x2e, 0x6f, 0x1d, 0x8a, 0x3c, 0x4e, 0x50};

static volatile int s_state = HAL_BT_OFF;
static bool s_want_on; /* radio task: the user turned Bluetooth on */
static char s_name[HAL_BT_NAME_MAX + 1] = "Almanac";

/* Advertising: flags + our service UUID (little-endian); scan response: the name. */
static uint8_t s_adv[3 + 18];
static uint8_t s_scan_rsp[2 + HAL_BT_NAME_MAX];

/* Scan (async context fills, UI reads; under the lock) */
static hal_bt_dev_t s_found[HAL_BT_SCAN_MAX];
static int s_found_n;
static bool s_scan_pda_only;
static btstack_timer_source_t s_scan_timer;

/* Beam buffer (under the lock), in PSRAM: unusable if the PSRAM failed (port_big_size). */
static uint8_t __uninitialized_psram("btbeam") s_buf[HAL_BT_BEAM_MAX];
static enum {
    BUF_FREE,
    BUF_TX,        /* a beam being sent */
    BUF_RX_PART,   /* a beam arriving */
    BUF_RX,        /* a beam waiting for the user */
    BUF_LINK_PART, /* a phone request arriving */
    BUF_LINK,      /* a request with os/link.c */
    BUF_LINK_TX,   /* its response going out */
} s_buf_use;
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

/* Keyboard (async context and radio task, under the lock) */
enum { KS_IDLE, KS_CONNECTING, KS_SECURING, KS_SERVICE, KS_CHARS, KS_NOTIFY, KS_READY };
static struct {
    bool have; /* the keyboard to use (hal_bt_kbd_use) */
    hal_bt_dev_t dev;
    bool lost;      /* it no longer knows this device: stop reconnecting until paired */
    bool auto_on;   /* filter-list connecting to it is running */
    bool pairing;   /* hal_bt_kbd_pair() is running, with `pair` */
    bool pair_wait; /* waiting for the old keyboard to disconnect before pairing */
    hal_bt_dev_t pair;
    int pair_result;      /* reported when the pairing connection ends */
    hci_con_handle_t con; /* the keyboard connection (the one being paired, while pairing) */
    int stage;            /* KS_* */
    gatt_client_service_t svc;
    gatt_client_characteristic_t proto, input;
    bool have_svc, have_proto, have_input, listening;
    gatt_client_notification_t notif;
    btstack_context_callback_registration_t wwr; /* write without response request */
    btstack_timer_source_t timer;
    bool del_pending; /* pairing keys to delete once the stack runs (forgotten while off) */
    hal_bt_dev_t del;
} s_kb = {.con = HCI_CON_HANDLE_INVALID};
static volatile int s_kb_state = HAL_BT_KBD_NONE;
static volatile uint32_t s_passkey;
static uint8_t s_boot_mode = 0;     /* Protocol Mode value: 0 = boot */
static volatile bool s_log_reports; /* console "bt kbd log" */

/* Phone (async context and radio task, under the lock) */
#define PEERS 3
static struct {
    bool have; /* the paired phone (hal_bt_phone_use) */
    hal_bt_dev_t dev;
    hci_con_handle_t con; /* its connection, once secured */
    bool notify_on;       /* it subscribed to the Response characteristic */
    bool pairmode;        /* the Pair Phone dialog is open */
    hci_con_handle_t pair_con;
    hal_bt_dev_t pair;
    bool del_pending; /* pairing keys to delete once the stack runs */
    hal_bt_dev_t del;
    struct { /* incoming connections: who they are from */
        hci_con_handle_t con;
        bd_addr_t addr;
        uint8_t type;
    } peers[PEERS];
    struct { /* the response being notified */
        bool active;
        int len, sent, stage; /* 0 START, 1 DATA, 2 END */
    } tx;
} s_ph = {.con = HCI_CON_HANDLE_INVALID, .pair_con = HCI_CON_HANDLE_INVALID};
static volatile int s_ph_state = HAL_BT_PHONE_NONE;

static btstack_packet_callback_registration_t s_hci_reg, s_sm_reg;
static bool s_flash_ok = true;

static void kb_auto_update(void);
static bool app_connecting(void);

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

static bool bt_working(void) /* the stack is up: BTstack calls are fine */
{
    return s_want_on &&
           (s_state == HAL_BT_READY || s_state == HAL_BT_SCANNING || s_state == HAL_BT_SENDING);
}

/* Connection parameters for the next gap_connect / filter-list connection. */
static void conn_params(bool fast_scan, bool keyboard)
{
    uint16_t si = fast_scan ? 0x0060 : KBD_SCAN_INTERVAL, sw = fast_scan ? 0x0030 : KBD_SCAN_WINDOW;
    if (keyboard) { /* 15-30 ms events, may skip 30 while idle, 5 s timeout */
        gap_set_connection_parameters(si, sw, 0x000C, 0x0018, 30, 0x01F4, 0x0010, 0x0030);
    } else { /* BTstack's defaults: a short beam */
        gap_set_connection_parameters(si, sw, 0x0008, 0x0018, 4, 0x0048, 0x0010, 0x0030);
    }
}

/* Bonding (and MITM) while a keyboard pairs or the Pair Phone dialog is open. */
static void auth_update(void)
{
    sm_set_authentication_requirements(s_kb.pairing || s_ph.pairmode ? AUTH_KBD : AUTH_BEAM);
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

static void ph_send_next(void);

/* START / DATA / END reception into the shared buffer: a beam (part = BUF_RX_PART) or a
 * phone request (BUF_LINK_PART). */
static int rx_packet(hci_con_handle_t con, const uint8_t *buf, uint16_t size, int part)
{
    if (size < 1) {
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
        if (len == 0 || len > HAL_BT_BEAM_MAX || port_big_size() == 0) {
            return ATT_E_TOO_BIG;
        }
        s_buf_use = part;
        s_rx_len = (int)len;
        s_rx_got = 0;
        s_rx_con = con;
        return 0;
    }
    case PKT_DATA:
        if ((int)s_buf_use != part || con != s_rx_con) {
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
        if ((int)s_buf_use != part || con != s_rx_con || size < 5) {
            return ATT_E_BAD;
        }
        if (s_rx_got != s_rx_len || crc(s_buf, s_rx_len) != get_u32(buf + 1)) {
            LOG_W(TAG, "%s damaged (%d of %d bytes); dropped",
                  part == BUF_RX_PART ? "beam" : "request", s_rx_got, s_rx_len);
            s_buf_use = BUF_FREE;
            return ATT_E_BAD;
        }
        s_rx_con = HCI_CON_HANDLE_INVALID;
        if (part == BUF_RX_PART) {
            s_buf_use = BUF_RX;
            LOG_I(TAG, "beam received (%d bytes)", s_rx_len);
            post(HAL_BT_EV_RECEIVED, s_rx_len);
        } else {
            s_buf_use = BUF_LINK;
            post(HAL_BT_EV_LINK, s_rx_len);
        }
        return 0;
    default:
        return ATT_E_BAD;
    }
}

static int att_write(hci_con_handle_t con, uint16_t handle, uint16_t mode, uint16_t offset,
                     uint8_t *buf, uint16_t size)
{
    (void)mode;
    if (handle == BEAM_CHAR_HANDLE) {
        return offset != 0 ? ATT_E_BAD : rx_packet(con, buf, size, BUF_RX_PART);
    }
    if (handle == LINK_RSP_CCC) {
        if (con == s_ph.con && size >= 2) {
            s_ph.notify_on = (little_endian_read_16(buf, 0) & 1) != 0;
        }
        return 0;
    }
    if (handle == LINK_REQ_HANDLE) {
        if (con != s_ph.con) {
            /* Encrypted with a passkey, but not by the paired phone: make it pair (and be
             * refused unless the Pair Phone dialog is open). */
            return ATT_ERROR_INSUFFICIENT_AUTHENTICATION;
        }
        return offset != 0 ? ATT_E_BAD : rx_packet(con, buf, size, BUF_LINK_PART);
    }
    return 0;
}

/* ---- Phone (link responses, pairing) --------------------------------------------------- */

static void ph_set_state(int st)
{
    if (st != s_ph_state) {
        s_ph_state = st;
        LOG_I(TAG, "phone: %s", st == HAL_BT_PHONE_CONNECTED ? "connected" : "gone");
        post(HAL_BT_EV_PHONE, st);
    }
}

static bool ph_peer(hci_con_handle_t con, bd_addr_t addr, uint8_t *type)
{
    for (int i = 0; i < PEERS; i++) {
        if (s_ph.peers[i].con == con) {
            memcpy(addr, s_ph.peers[i].addr, 6);
            *type = s_ph.peers[i].type;
            return true;
        }
    }
    return false;
}

/* A secured incoming connection: is it the paired phone (by its identity address)? */
static void ph_check(hci_con_handle_t con)
{
    if (!s_ph.have || s_ph.con != HCI_CON_HANDLE_INVALID || !gap_authenticated(con)) {
        return;
    }
    int idx = sm_le_device_index(con);
    if (idx < 0) {
        return;
    }
    int type;
    bd_addr_t id;
    sm_key_t irk;
    le_device_db_info(idx, &type, id, irk);
    if (memcmp(id, s_ph.dev.addr, 6) == 0) {
        s_ph.con = con;
        s_ph.notify_on = false;
        ph_set_state(HAL_BT_PHONE_CONNECTED);
    }
}

static void ph_gone(void)
{
    s_ph.con = HCI_CON_HANDLE_INVALID;
    s_ph.notify_on = false;
    s_ph.tx.active = false;
    if (s_buf_use == BUF_LINK_PART || s_buf_use == BUF_LINK_TX) {
        s_buf_use = BUF_FREE;
    } /* BUF_LINK: os/link.c still holds it and frees it with its reply */
    ph_set_state(HAL_BT_PHONE_NONE);
}

static void ph_delete_bonding(const hal_bt_dev_t *d)
{
    bd_addr_t a;
    memcpy(a, d->addr, 6);
    gap_delete_bonding((bd_addr_type_t)d->addr_type, a);
}

static void ph_pair_end(int result)
{
    if (s_ph.pair_con == HCI_CON_HANDLE_INVALID) {
        return;
    }
    hci_con_handle_t con = s_ph.pair_con;
    s_ph.pair_con = HCI_CON_HANDLE_INVALID;
    if (result == HAL_BT_OK) {
        if (s_ph.have && memcmp(s_ph.dev.addr, s_ph.pair.addr, 6) != 0) {
            if (s_ph.con != HCI_CON_HANDLE_INVALID) {
                gap_disconnect(s_ph.con);
            }
            ph_delete_bonding(&s_ph.dev); /* the phone it replaces */
        }
        s_ph.dev = s_ph.pair;
        s_ph.have = true;
        s_ph.con = HCI_CON_HANDLE_INVALID;
        ph_check(con);
    } else {
        gap_disconnect(con);
    }
    LOG_I(TAG, "phone pairing: %d", result);
    post(HAL_BT_EV_PHONE_PAIRED, result);
}

/* Sends the next notification of the response (when BTstack can). */
static void ph_send_next(void)
{
    if (!s_ph.tx.active || s_ph.con == HCI_CON_HANDLE_INVALID) {
        return;
    }
    if (!att_server_can_send_packet_now(s_ph.con)) {
        att_server_request_can_send_now_event(s_ph.con);
        return;
    }
    uint8_t pkt[1 + 244];
    int room = (int)att_server_get_mtu(s_ph.con) - 3 - 1, n;
    if (room > (int)sizeof(pkt) - 1) {
        room = (int)sizeof(pkt) - 1;
    }
    if (s_ph.tx.stage == 0) {
        pkt[0] = PKT_START;
        put_u32(pkt + 1, (uint32_t)s_ph.tx.len);
        n = 5;
        s_ph.tx.stage = 1;
    } else if (s_ph.tx.stage == 1) {
        int left = s_ph.tx.len - s_ph.tx.sent;
        n = left < room ? left : room;
        pkt[0] = PKT_DATA;
        memcpy(pkt + 1, s_buf + s_ph.tx.sent, (size_t)n);
        s_ph.tx.sent += n;
        n++;
        if (s_ph.tx.sent >= s_ph.tx.len) {
            s_ph.tx.stage = 2;
        }
    } else {
        pkt[0] = PKT_END;
        put_u32(pkt + 1, crc(s_buf, s_ph.tx.len));
        n = 5;
        s_ph.tx.stage = 3;
    }
    att_server_notify(s_ph.con, LINK_RSP_HANDLE, pkt, (uint16_t)n);
    if (s_ph.tx.stage == 3) {
        s_ph.tx.active = false;
        s_buf_use = BUF_FREE;
    } else {
        att_server_request_can_send_now_event(s_ph.con);
    }
}

static void att_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type == HCI_EVENT_PACKET && hci_event_packet_get_type(packet) == ATT_EVENT_CAN_SEND_NOW) {
        ph_send_next();
    }
}

static void ph_command(radio_bt_cmd_t cmd, const hal_bt_dev_t *dev, int arg)
{
    switch (cmd) {
    case RADIO_BT_PHONE_USE:
        s_ph.have = arg && dev;
        if (s_ph.have) {
            s_ph.dev = *dev;
        }
        break;
    case RADIO_BT_PHONE_PAIR:
        s_ph.pairmode = arg && bt_working();
        if (bt_working()) {
            auth_update();
        }
        if (!arg && s_ph.pair_con != HCI_CON_HANDLE_INVALID) {
            ph_pair_end(HAL_BT_E_FAILED);
        }
        break;
    case RADIO_BT_PHONE_FORGET:
        if (!s_ph.have) {
            break;
        }
        if (s_ph.con != HCI_CON_HANDLE_INVALID && bt_working()) {
            gap_disconnect(s_ph.con);
        }
        if (bt_working()) {
            ph_delete_bonding(&s_ph.dev);
        } else {
            s_ph.del = s_ph.dev;
            s_ph.del_pending = true;
        }
        s_ph.have = false;
        break;
    case RADIO_BT_LINK_REPLY:
        if (s_buf_use != BUF_LINK_TX) {
            break;
        }
        if (s_ph.con == HCI_CON_HANDLE_INVALID || !s_ph.notify_on || !bt_working()) {
            LOG_W(TAG, "phone response dropped (%s)",
                  s_ph.con == HCI_CON_HANDLE_INVALID ? "gone" : "not subscribed");
            s_buf_use = BUF_FREE;
            break;
        }
        s_ph.tx.active = true;
        s_ph.tx.len = arg;
        s_ph.tx.sent = 0;
        s_ph.tx.stage = 0;
        ph_send_next();
        break;
    default:
        break;
    }
}

static void ph_reset(void) /* the radio stopped */
{
    s_ph.con = s_ph.pair_con = HCI_CON_HANDLE_INVALID;
    s_ph.notify_on = s_ph.pairmode = false;
    s_ph.tx.active = false;
    for (int i = 0; i < PEERS; i++) {
        s_ph.peers[i].con = HCI_CON_HANDLE_INVALID;
    }
    s_ph_state = HAL_BT_PHONE_NONE; /* bt_off() posts the state change */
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
    kb_auto_update();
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
                tx_fail(HAL_BT_E_NOT_FOUND); /* not an Almanac after all */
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

/* A service the device advertises, for apps' scans (HAL_VERSION 4): written order, as
 * reverse_128() and uuid_add_bluetooth_prefix() give it. */
static void keep_uuid(hal_bt_dev_t *d, const uint8_t u[16])
{
    for (int i = 0; i < d->n_uuids; i++) {
        if (!memcmp(d->uuids[i], u, 16)) {
            return;
        }
    }
    if (d->n_uuids < HAL_BT_UUIDS) {
        memcpy(d->uuids[d->n_uuids++], u, 16);
    }
}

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
    bool hid = false;
    int appearance = -1;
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
                keep_uuid(d, u);
            }
        } else if (t == BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS ||
                   t == BLUETOOTH_DATA_TYPE_INCOMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS) {
            for (int k = 0; k + 2 <= n; k += 2) {
                if (little_endian_read_16(v, k) == ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE) {
                    hid = true;
                }
                uint8_t u[16];
                uuid_add_bluetooth_prefix(u, little_endian_read_16(v, k));
                keep_uuid(d, u);
            }
        } else if (t == BLUETOOTH_DATA_TYPE_APPEARANCE && n >= 2) {
            appearance = little_endian_read_16(v, 0);
        }
    }
    /* HID and not a mouse, joystick, game pad... (appearance 0x03C0 generic HID, 0x03C1
     * keyboard; many keyboards send none). The advertisement and the scan response
     * arrive separately, so a flag once set stays set. */
    if (hid &&
        (appearance < 0 || appearance == 0 || appearance == 0x03C0 || appearance == 0x03C1)) {
        d->keyboard = true;
    }
    if (appearance > 0 && appearance != 0x03C0 && appearance != 0x03C1) {
        d->keyboard = false;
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
        LOG_I(TAG, "  %d. %02x:%02x:%02x:%02x:%02x:%02x %4d dBm %-24s%s", i + 1, a[0], a[1], a[2],
              a[3], a[4], a[5], s_found[i].rssi, s_found[i].name,
              s_found[i].pda        ? " (Almanac)"
              : s_found[i].keyboard ? " (keyboard)"
                                    : "");
    }
    if (s_state == HAL_BT_SCANNING) {
        set_state(HAL_BT_READY);
    }
    kb_auto_update();
    post(HAL_BT_EV_SCAN, s_found_n);
}

/* ---- Keyboard (HID over GATT host) ------------------------------------------------------ */

static void kb_set_state(int st)
{
    if (st != s_kb_state) {
        s_kb_state = st;
        post(HAL_BT_EV_KBD, st);
    }
}

/* The state when no pairing runs. */
static void kb_settle(void)
{
    if (!s_kb.pairing) {
        kb_set_state(!s_kb.have               ? HAL_BT_KBD_NONE
                     : s_kb.stage == KS_READY ? HAL_BT_KBD_CONNECTED
                                              : HAL_BT_KBD_WAITING);
    }
}

/* Filter-list connecting runs exactly while the keyboard in use is wanted and nothing
 * else needs the one outgoing connection request. */
static void kb_auto_update(void)
{
    bool want = bt_working() && s_kb.have && !s_kb.lost && !s_kb.pairing &&
                s_kb.con == HCI_CON_HANDLE_INVALID && !s_tx.active && !app_connecting() &&
                s_state == HAL_BT_READY;
    if (want == s_kb.auto_on) {
        return;
    }
    if (want) {
        conn_params(false, true);
        if (gap_auto_connection_start((bd_addr_type_t)s_kb.dev.addr_type, s_kb.dev.addr) ==
            ERROR_CODE_SUCCESS) {
            s_kb.auto_on = true;
        } else {
            LOG_W(TAG, "keyboard: could not start waiting for it");
        }
    } else {
        gap_auto_connection_stop_all();
        s_kb.auto_on = false;
    }
}

static void kb_delete_bonding(const hal_bt_dev_t *d)
{
    bd_addr_t a;
    memcpy(a, d->addr, 6);
    gap_delete_bonding((bd_addr_type_t)d->addr_type, a);
}

static void kb_pair_end(int result)
{
    if (!s_kb.pairing) {
        return;
    }
    s_kb.pairing = false;
    s_kb.pair_wait = false;
    btstack_run_loop_remove_timer(&s_kb.timer);
    auth_update();
    if (result == HAL_BT_OK) {
        if (s_kb.have && memcmp(s_kb.dev.addr, s_kb.pair.addr, 6) != 0) {
            kb_delete_bonding(&s_kb.dev); /* the keyboard it replaces */
        }
        s_kb.dev = s_kb.pair;
        s_kb.have = true;
        s_kb.lost = false;
    } else if (!s_kb.have || memcmp(s_kb.dev.addr, s_kb.pair.addr, 6) != 0) {
        kb_delete_bonding(&s_kb.pair); /* keys from a pairing that did not finish */
    }
    LOG_I(TAG, "keyboard pairing with %s: %d", s_kb.pair.name, result);
    kb_settle();
    kb_auto_update();
    post(HAL_BT_EV_PAIRED, result);
}

/* Ends the keyboard connection with `result` (for a pairing); the rest happens on the
 * disconnection event. */
static void kb_fail(int result)
{
    s_kb.pair_result = result;
    if (s_kb.con != HCI_CON_HANDLE_INVALID) {
        gap_disconnect(s_kb.con);
    } else if (s_kb.pairing) {
        if (s_kb.stage == KS_CONNECTING) {
            s_kb.stage = KS_IDLE;
            gap_connect_cancel(); /* its event is ignored: no pairing runs by then */
        }
        kb_pair_end(result);
    }
}

static void kb_pair_timeout(btstack_timer_source_t *t)
{
    (void)t;
    LOG_W(TAG, "keyboard pairing timed out at stage %d", s_kb.stage);
    kb_fail(s_kb.stage <= KS_CONNECTING ? HAL_BT_E_NOT_FOUND
            : s_kb.stage == KS_SECURING ? HAL_BT_E_AUTH
                                        : HAL_BT_E_FAILED);
}

static void kb_pair_connect(void)
{
    s_kb.pair_wait = false;
    kb_auto_update(); /* stops: a pairing runs */
    conn_params(true, true);
    s_kb.stage = KS_CONNECTING;
    if (gap_connect(s_kb.pair.addr, (bd_addr_type_t)s_kb.pair.addr_type) != ERROR_CODE_SUCCESS) {
        s_kb.stage = KS_IDLE;
        kb_pair_end(HAL_BT_E_FAILED);
    }
}

static void kb_report(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)type;
    (void)channel;
    (void)size;
    if (hci_event_packet_get_type(packet) == GATT_EVENT_NOTIFICATION &&
        gatt_event_notification_get_handle(packet) == s_kb.con) {
        if (s_log_reports) {
            const uint8_t *r = gatt_event_notification_get_value(packet);
            if (gatt_event_notification_get_value_length(packet) >= 8) {
                LOG_I(TAG, "keys: mods %02x  %02x %02x %02x %02x %02x %02x", r[0], r[2], r[3], r[4],
                      r[5], r[6], r[7]);
            }
        }
        hidkey_report(gatt_event_notification_get_value(packet),
                      gatt_event_notification_get_value_length(packet));
    }
}

static void kb_ready(void)
{
    s_kb.stage = KS_READY;
    hidkey_reset();
    LOG_I(TAG, "keyboard connected");
    if (s_kb.pairing) {
        kb_pair_end(HAL_BT_OK);
    } else {
        kb_settle();
    }
}

static void kb_write_boot_mode(void *ctx)
{
    (void)ctx;
    if (s_kb.stage != KS_NOTIFY) {
        return;
    }
    if (gatt_client_write_value_of_characteristic_without_response(
            s_kb.con, s_kb.proto.value_handle, 1, &s_boot_mode) != ERROR_CODE_SUCCESS) {
        LOG_W(TAG, "keyboard: could not select the boot protocol");
    }
    kb_ready();
}

static void kb_gatt(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || s_kb.con == HCI_CON_HANDLE_INVALID) {
        return;
    }
    switch (hci_event_packet_get_type(packet)) {
    case GATT_EVENT_SERVICE_QUERY_RESULT:
        if (!s_kb.have_svc) {
            gatt_event_service_query_result_get_service(packet, &s_kb.svc);
            s_kb.have_svc = true;
        }
        break;
    case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT: {
        gatt_client_characteristic_t c;
        gatt_event_characteristic_query_result_get_characteristic(packet, &c);
        if (c.uuid16 == ORG_BLUETOOTH_CHARACTERISTIC_PROTOCOL_MODE) {
            s_kb.proto = c;
            s_kb.have_proto = true;
        } else if (c.uuid16 == ORG_BLUETOOTH_CHARACTERISTIC_BOOT_KEYBOARD_INPUT_REPORT) {
            s_kb.input = c;
            s_kb.have_input = true;
        }
        break;
    }
    case GATT_EVENT_QUERY_COMPLETE: {
        uint8_t st = gatt_event_query_complete_get_att_status(packet);
        if (st != ATT_ERROR_SUCCESS) {
            LOG_W(TAG, "keyboard: GATT error 0x%02x at stage %d", st, s_kb.stage);
            kb_fail(HAL_BT_E_FAILED);
            return;
        }
        if (s_kb.stage == KS_SERVICE) {
            if (!s_kb.have_svc) {
                kb_fail(HAL_BT_E_NOT_KBD);
                return;
            }
            s_kb.stage = KS_CHARS;
            gatt_client_discover_characteristics_for_service(kb_gatt, s_kb.con, &s_kb.svc);
        } else if (s_kb.stage == KS_CHARS) {
            if (!s_kb.have_input) {
                LOG_W(TAG, "keyboard: no boot keyboard report (a mouse, or report mode only)");
                kb_fail(HAL_BT_E_NOT_KBD);
                return;
            }
            gatt_client_listen_for_characteristic_value_updates(&s_kb.notif, kb_report, s_kb.con,
                                                                &s_kb.input);
            s_kb.listening = true;
            s_kb.stage = KS_NOTIFY;
            gatt_client_write_client_characteristic_configuration(
                kb_gatt, s_kb.con, &s_kb.input,
                GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION);
        } else if (s_kb.stage == KS_NOTIFY) {
            if (s_kb.have_proto) { /* select boot mode when a write buffer is free */
                s_kb.wwr.callback = kb_write_boot_mode;
                gatt_client_request_to_write_without_response(&s_kb.wwr, s_kb.con);
            } else {
                kb_ready();
            }
        }
        break;
    }
    default:
        break;
    }
}

/* The link is encrypted: find the keyboard's boot report. */
static void kb_secured(void)
{
    s_kb.stage = KS_SERVICE;
    s_kb.have_svc = s_kb.have_proto = s_kb.have_input = false;
    gatt_client_discover_primary_services_by_uuid16(kb_gatt, s_kb.con,
                                                    ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE);
}

static void kb_connected(hci_con_handle_t con)
{
    s_kb.con = con;
    s_kb.stage = KS_SECURING;
    sm_request_pairing(con); /* pairs, or re-encrypts with the stored keys */
}

static void kb_disconnected(void)
{
    s_kb.con = HCI_CON_HANDLE_INVALID;
    if (s_kb.listening) {
        gatt_client_stop_listening_for_characteristic_value_updates(&s_kb.notif);
        s_kb.listening = false;
    }
    bool was_ready = s_kb.stage == KS_READY;
    s_kb.stage = KS_IDLE;
    hidkey_reset();
    if (s_kb.pairing && s_kb.pair_wait) {
        kb_pair_connect(); /* the old keyboard let go */
        return;
    }
    if (s_kb.pairing) {
        kb_pair_end(s_kb.pair_result);
        return;
    }
    if (was_ready) {
        LOG_I(TAG, "keyboard disconnected");
    }
    kb_settle();
    kb_auto_update();
}

/* Radio task, under the lock (or with the stack never started). */
static void kb_command(radio_bt_cmd_t cmd, const hal_bt_dev_t *dev, int arg)
{
    switch (cmd) {
    case RADIO_BT_KBD_USE:
        if (arg && dev) {
            s_kb.dev = *dev;
            s_kb.have = true;
            s_kb.lost = false;
        } else {
            s_kb.have = false;
            if (bt_working() && s_kb.con != HCI_CON_HANDLE_INVALID && !s_kb.pairing) {
                gap_disconnect(s_kb.con);
            }
        }
        if (bt_working()) {
            kb_auto_update();
        }
        kb_settle();
        break;
    case RADIO_BT_KBD_PAIR:
        if (s_state != HAL_BT_READY || s_kb.pairing || !dev) {
            post(HAL_BT_EV_PAIRED, HAL_BT_E_FAILED);
            return;
        }
        s_kb.pairing = true;
        s_kb.pair = *dev;
        s_kb.pair_result = HAL_BT_E_NOT_FOUND;
        s_passkey = 0;
        kb_set_state(HAL_BT_KBD_PAIRING);
        LOG_I(TAG, "keyboard: pairing with %s", dev->name);
        btstack_run_loop_set_timer_handler(&s_kb.timer, kb_pair_timeout);
        btstack_run_loop_set_timer(&s_kb.timer, KBD_PAIR_MS);
        btstack_run_loop_add_timer(&s_kb.timer);
        auth_update();          /* s_kb.pairing is set */
        kb_delete_bonding(dev); /* a fresh pairing, even with a keyboard paired before */
        if (s_kb.con != HCI_CON_HANDLE_INVALID) {
            s_kb.pair_wait = true; /* one keyboard connection at a time */
            gap_disconnect(s_kb.con);
        } else {
            kb_pair_connect();
        }
        break;
    case RADIO_BT_KBD_CANCEL:
        if (s_kb.pairing) {
            if (s_kb.pair_wait) {
                s_kb.pair_wait = false; /* the old keyboard's disconnect then just settles */
                kb_pair_end(HAL_BT_E_FAILED);
            } else {
                kb_fail(HAL_BT_E_FAILED);
            }
        }
        break;
    case RADIO_BT_KBD_FORGET:
        if (s_kb.pairing) {
            kb_command(RADIO_BT_KBD_CANCEL, NULL, 0);
        }
        if (s_kb.have) {
            if (bt_working()) {
                kb_delete_bonding(&s_kb.dev);
                if (s_kb.con != HCI_CON_HANDLE_INVALID) {
                    gap_disconnect(s_kb.con);
                }
            } else {
                s_kb.del = s_kb.dev;
                s_kb.del_pending = true;
            }
        }
        s_kb.have = false;
        if (bt_working()) {
            kb_auto_update();
        }
        kb_settle();
        break;
    default:
        break;
    }
}

/* Bluetooth went off: no connection, no pairing. No BTstack calls. */
static void kb_reset(void)
{
    if (s_kb.pairing) {
        s_kb.pairing = false;
        s_kb.pair_wait = false;
        post(HAL_BT_EV_PAIRED, HAL_BT_E_FAILED);
    }
    s_kb.con = HCI_CON_HANDLE_INVALID;
    s_kb.stage = KS_IDLE;
    s_kb.auto_on = false;
    s_kb.listening = false;
    hidkey_reset();
    kb_settle();
}

/* ---- HCI events ------------------------------------------------------------------------ */

/* ---- Apps' devices (GATT client, hal.h HAL_VERSION 4) -----------------------------------
 * One connection at a time, unencrypted: sensors and lamps seldom pair. BTstack 1.8's
 * required security level is one setting for all its GATT queries, so it is LEVEL_0 while an
 * app's device is connected and back to LEVEL_2 after; a beam sent meanwhile may be refused by
 * the other Almanac (it wants encryption) and is reported as failed. TO CHECK on hardware.
 * Each operation finds its service and characteristic (16-bit ones by their short number, as
 * servers compare them; kept in a small cache), then reads, writes, or writes the Client
 * Characteristic Configuration for notifications (indications if that is all it has).
 * Notifications wait in a queue for hal_bt_gatt_value(). About 3 KB of SRAM. */
#define APP_CACHE 6
#define APP_SUBS 4
#define APP_MS 10000 /* connecting or an operation gives up after this */

enum { AOP_READ = 1, AOP_WRITE, AOP_WRITE_NR, AOP_SUB, AOP_UNSUB };

static struct {
    bool connecting, busy;
    hal_bt_dev_t dev;
    hci_con_handle_t con;
    btstack_timer_source_t timer;
    int op; /* AOP_*, with svc, chr, data and len: set by hal_bt_gatt_*() under the lock */
    uint8_t svc[16], chr[16];
    uint8_t data[HAL_BT_GATT_MAX];
    int len;
    int stage; /* 0 finding the service, 1 the characteristic, 2 doing it */
    bool found;
    gatt_client_service_t s;
    gatt_client_characteristic_t c;
    struct {
        uint8_t svc[16], chr[16];
        gatt_client_characteristic_t c;
    } cache[APP_CACHE];
    int cache_n, cache_next;
    struct {
        bool on;
        uint8_t chr[16];
        uint16_t value_handle;
        gatt_client_notification_t n;
    } subs[APP_SUBS];
    uint8_t read[HAL_BT_GATT_MAX], read_chr[16];
    int read_len;
    struct {
        uint8_t data[HAL_BT_GATT_MAX];
        uint8_t len;
        uint8_t chr[16];
    } q[HAL_BT_GATT_QUEUE];
    int q_n;
} s_app = {.con = HCI_CON_HANDLE_INVALID, .read_len = -1};

static bool app_connecting(void)
{
    return s_app.connecting;
}

/* A 16-bit UUID on the Bluetooth base: its number; else 0. */
static uint16_t app_short(const uint8_t u[16])
{
    uint8_t b[16];
    uuid_add_bluetooth_prefix(b, (uint16_t)(u[2] << 8 | u[3]));
    return !memcmp(b, u, 16) ? (uint16_t)(u[2] << 8 | u[3]) : 0;
}

static void app_timer(int ms);

static void app_finish(int v)
{
    btstack_run_loop_remove_timer(&s_app.timer);
    s_app.busy = false;
    post(HAL_BT_EV_GATT_DONE, v);
}

static void app_gone(void)
{
    btstack_run_loop_remove_timer(&s_app.timer);
    for (int i = 0; i < APP_SUBS; i++) {
        if (s_app.subs[i].on) {
            gatt_client_stop_listening_for_characteristic_value_updates(&s_app.subs[i].n);
            s_app.subs[i].on = false;
        }
    }
    bool was = s_app.con != HCI_CON_HANDLE_INVALID;
    if (s_app.connecting) {
        post(HAL_BT_EV_GATT_CONN, HAL_BT_E_NOT_FOUND);
    }
    s_app.con = HCI_CON_HANDLE_INVALID;
    s_app.connecting = s_app.busy = false;
    s_app.cache_n = s_app.cache_next = s_app.q_n = 0;
    s_app.read_len = -1;
    gatt_client_set_required_security_level(LEVEL_2);
    if (was) {
        post(HAL_BT_EV_GATT_GONE, 0);
    }
    kb_auto_update();
}

static void app_timeout(btstack_timer_source_t *t)
{
    (void)t;
    if (s_app.connecting) {
        LOG_W(TAG, "app device: no answer");
        gap_connect_cancel();
        s_app.connecting = false;
        gatt_client_set_required_security_level(LEVEL_2);
        post(HAL_BT_EV_GATT_CONN, HAL_BT_E_NOT_FOUND);
        kb_auto_update();
    } else if (s_app.busy) {
        LOG_W(TAG, "app device: operation %d timed out", s_app.op);
        app_finish(HAL_BT_E_FAILED);
    }
}

static void app_timer(int ms)
{
    btstack_run_loop_remove_timer(&s_app.timer);
    btstack_run_loop_set_timer_handler(&s_app.timer, app_timeout);
    btstack_run_loop_set_timer(&s_app.timer, (uint32_t)ms);
    btstack_run_loop_add_timer(&s_app.timer);
}

static void app_connected(uint8_t status, hci_con_handle_t con)
{
    btstack_run_loop_remove_timer(&s_app.timer);
    s_app.connecting = false;
    if (status != ERROR_CODE_SUCCESS) {
        gatt_client_set_required_security_level(LEVEL_2);
        post(HAL_BT_EV_GATT_CONN, HAL_BT_E_NOT_FOUND);
        kb_auto_update();
        return;
    }
    s_app.con = con;
    LOG_I(TAG, "app device connected");
    post(HAL_BT_EV_GATT_CONN, HAL_BT_OK);
}

static void app_value(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET) {
        return;
    }
    uint8_t t = hci_event_packet_get_type(packet);
    uint16_t handle, len;
    const uint8_t *v;
    if (t == GATT_EVENT_NOTIFICATION) {
        handle = gatt_event_notification_get_value_handle(packet);
        len = gatt_event_notification_get_value_length(packet);
        v = gatt_event_notification_get_value(packet);
    } else if (t == GATT_EVENT_INDICATION) {
        handle = gatt_event_indication_get_value_handle(packet);
        len = gatt_event_indication_get_value_length(packet);
        v = gatt_event_indication_get_value(packet);
    } else {
        return;
    }
    int i = 0;
    while (i < APP_SUBS && !(s_app.subs[i].on && s_app.subs[i].value_handle == handle)) {
        i++;
    }
    if (i == APP_SUBS) {
        return;
    }
    if (s_app.q_n == HAL_BT_GATT_QUEUE) { /* the app is not taking them: the oldest goes */
        memmove(&s_app.q[0], &s_app.q[1], sizeof(s_app.q[0]) * (HAL_BT_GATT_QUEUE - 1));
        s_app.q_n--;
    }
    int n = len < HAL_BT_GATT_MAX ? len : HAL_BT_GATT_MAX;
    memcpy(s_app.q[s_app.q_n].data, v, (size_t)n);
    s_app.q[s_app.q_n].len = (uint8_t)n;
    memcpy(s_app.q[s_app.q_n].chr, s_app.subs[i].chr, 16);
    s_app.q_n++;
    post(HAL_BT_EV_GATT_VALUE, n);
}

static void app_gatt(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size);

/* The characteristic is known: do the operation. */
static void app_do(void)
{
    s_app.stage = 2;
    uint8_t st = ERROR_CODE_SUCCESS;
    uint16_t props = s_app.c.properties;
    switch (s_app.op) {
    case AOP_READ:
        if (!(props & ATT_PROPERTY_READ)) {
            app_finish(HAL_BT_E_NOT_FOUND);
            return;
        }
        s_app.read_len = -1;
        st = gatt_client_read_value_of_characteristic(app_gatt, s_app.con, &s_app.c);
        break;
    case AOP_WRITE:
        st = gatt_client_write_value_of_characteristic(app_gatt, s_app.con, s_app.c.value_handle,
                                                       (uint16_t)s_app.len, s_app.data);
        break;
    case AOP_WRITE_NR:
        st = gatt_client_write_value_of_characteristic_without_response(
            s_app.con, s_app.c.value_handle, (uint16_t)s_app.len, s_app.data);
        app_finish(st == ERROR_CODE_SUCCESS ? HAL_BT_OK : HAL_BT_E_FAILED); /* no answer comes */
        return;
    case AOP_SUB: {
        uint16_t ccc = (props & ATT_PROPERTY_NOTIFY) ? GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION
                       : (props & ATT_PROPERTY_INDICATE)
                           ? GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_INDICATION
                           : 0;
        int i = 0;
        while (i < APP_SUBS && s_app.subs[i].on && s_app.subs[i].value_handle != s_app.c.value_handle) {
            i++;
        }
        if (!ccc || i == APP_SUBS) {
            app_finish(ccc ? HAL_BT_E_BUSY : HAL_BT_E_NOT_FOUND);
            return;
        }
        if (!s_app.subs[i].on) {
            s_app.subs[i].on = true;
            s_app.subs[i].value_handle = s_app.c.value_handle;
            memcpy(s_app.subs[i].chr, s_app.chr, 16);
            gatt_client_listen_for_characteristic_value_updates(&s_app.subs[i].n, app_value, s_app.con,
                                                                &s_app.c);
        }
        st = gatt_client_write_client_characteristic_configuration(app_gatt, s_app.con, &s_app.c, ccc);
        break;
    }
    case AOP_UNSUB:
        st = gatt_client_write_client_characteristic_configuration(
            app_gatt, s_app.con, &s_app.c, GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NONE);
        break;
    default:
        app_finish(HAL_BT_E_FAILED);
        return;
    }
    if (st != ERROR_CODE_SUCCESS) {
        app_finish(HAL_BT_E_FAILED);
    }
}

static void app_stop_listening(uint16_t value_handle)
{
    for (int i = 0; i < APP_SUBS; i++) {
        if (s_app.subs[i].on && s_app.subs[i].value_handle == value_handle) {
            gatt_client_stop_listening_for_characteristic_value_updates(&s_app.subs[i].n);
            s_app.subs[i].on = false;
        }
    }
}

static int app_att_error(uint8_t st)
{
    switch (st) {
    case ATT_ERROR_INSUFFICIENT_AUTHENTICATION:
    case ATT_ERROR_INSUFFICIENT_ENCRYPTION:
    case ATT_ERROR_INSUFFICIENT_AUTHORIZATION:
        return HAL_BT_E_AUTH;
    case ATT_ERROR_READ_NOT_PERMITTED:
    case ATT_ERROR_WRITE_NOT_PERMITTED:
    case ATT_ERROR_ATTRIBUTE_NOT_FOUND:
        return HAL_BT_E_NOT_FOUND;
    case ATT_ERROR_INVALID_ATTRIBUTE_VALUE_LENGTH:
        return HAL_BT_E_TOO_BIG;
    default:
        return HAL_BT_E_FAILED;
    }
}

static void app_gatt(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || !s_app.busy) {
        return;
    }
    switch (hci_event_packet_get_type(packet)) {
    case GATT_EVENT_SERVICE_QUERY_RESULT:
        gatt_event_service_query_result_get_service(packet, &s_app.s);
        s_app.found = true;
        break;
    case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT:
        gatt_event_characteristic_query_result_get_characteristic(packet, &s_app.c);
        s_app.found = true;
        break;
    case GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT: {
        uint16_t n = gatt_event_characteristic_value_query_result_get_value_length(packet);
        n = n < HAL_BT_GATT_MAX ? n : HAL_BT_GATT_MAX;
        memcpy(s_app.read, gatt_event_characteristic_value_query_result_get_value(packet), n);
        memcpy(s_app.read_chr, s_app.chr, 16);
        s_app.read_len = n;
        break;
    }
    case GATT_EVENT_QUERY_COMPLETE: {
        uint8_t st = gatt_event_query_complete_get_att_status(packet);
        if (st != ATT_ERROR_SUCCESS) {
            if (s_app.op == AOP_SUB) {
                app_stop_listening(s_app.c.value_handle);
            }
            s_app.read_len = -1;
            app_finish(app_att_error(st));
            return;
        }
        if (s_app.stage == 0) {
            if (!s_app.found) {
                app_finish(HAL_BT_E_NOT_FOUND);
                return;
            }
            s_app.stage = 1;
            s_app.found = false;
            uint16_t c16 = app_short(s_app.chr);
            st = c16 ? gatt_client_discover_characteristics_for_service_by_uuid16(app_gatt, s_app.con,
                                                                                  &s_app.s, c16)
                     : gatt_client_discover_characteristics_for_service_by_uuid128(
                           app_gatt, s_app.con, &s_app.s, s_app.chr);
            if (st != ERROR_CODE_SUCCESS) {
                app_finish(HAL_BT_E_FAILED);
            }
        } else if (s_app.stage == 1) {
            if (!s_app.found) {
                app_finish(HAL_BT_E_NOT_FOUND);
                return;
            }
            int k = s_app.cache_n < APP_CACHE ? s_app.cache_n++ : s_app.cache_next++ % APP_CACHE;
            memcpy(s_app.cache[k].svc, s_app.svc, 16);
            memcpy(s_app.cache[k].chr, s_app.chr, 16);
            s_app.cache[k].c = s_app.c;
            app_do();
        } else {
            if (s_app.op == AOP_UNSUB) {
                app_stop_listening(s_app.c.value_handle);
            }
            app_finish(s_app.op == AOP_READ ? (s_app.read_len >= 0 ? s_app.read_len : 0) : HAL_BT_OK);
        }
        break;
    }
    default:
        break;
    }
}

/* Radio task, under the lock. */
static void app_command(radio_bt_cmd_t cmd, const hal_bt_dev_t *dev)
{
    if (cmd == RADIO_BT_GATT_CONNECT) {
        if (!bt_working() || s_state != HAL_BT_READY || s_app.con != HCI_CON_HANDLE_INVALID ||
            s_app.connecting || !dev || s_kb.pairing || s_tx.active) {
            post(HAL_BT_EV_GATT_CONN, HAL_BT_E_FAILED);
            return;
        }
        s_app.dev = *dev;
        s_app.connecting = true;
        kb_auto_update(); /* stops waiting for the keyboard: one connection request at a time */
        gatt_client_set_required_security_level(LEVEL_0);
        conn_params(true, false);
        app_timer(APP_MS);
        if (gap_connect(dev->addr, (bd_addr_type_t)dev->addr_type) != ERROR_CODE_SUCCESS) {
            app_connected(ERROR_CODE_UNSPECIFIED_ERROR, HCI_CON_HANDLE_INVALID);
        }
    } else if (cmd == RADIO_BT_GATT_DISCONNECT) {
        if (s_app.connecting) {
            gap_connect_cancel();
            btstack_run_loop_remove_timer(&s_app.timer);
            s_app.connecting = false;
            gatt_client_set_required_security_level(LEVEL_2);
            kb_auto_update();
        } else if (s_app.con != HCI_CON_HANDLE_INVALID) {
            gap_disconnect(s_app.con); /* app_gone() on HCI_EVENT_DISCONNECTION_COMPLETE */
        }
    } else if (cmd == RADIO_BT_GATT_OP) {
        if (s_app.con == HCI_CON_HANDLE_INVALID || !s_app.busy) {
            if (s_app.busy) {
                app_finish(HAL_BT_E_NOT_FOUND);
            }
            return;
        }
        app_timer(APP_MS);
        for (int i = 0; i < s_app.cache_n; i++) {
            if (!memcmp(s_app.cache[i].svc, s_app.svc, 16) && !memcmp(s_app.cache[i].chr, s_app.chr, 16)) {
                s_app.c = s_app.cache[i].c;
                app_do();
                return;
            }
        }
        s_app.stage = 0;
        s_app.found = false;
        uint16_t s16 = app_short(s_app.svc);
        uint8_t st = s16 ? gatt_client_discover_primary_services_by_uuid16(app_gatt, s_app.con, s16)
                         : gatt_client_discover_primary_services_by_uuid128(app_gatt, s_app.con, s_app.svc);
        if (st != ERROR_CODE_SUCCESS) {
            app_finish(HAL_BT_E_FAILED);
        }
    }
}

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
            if (s_kb.del_pending) { /* forgotten while off */
                kb_delete_bonding(&s_kb.del);
                s_kb.del_pending = false;
            }
            if (s_ph.del_pending) {
                ph_delete_bonding(&s_ph.del);
                s_ph.del_pending = false;
            }
            kb_auto_update();
            a2dp_pico_ready();
        }
        break;
    case GAP_EVENT_ADVERTISING_REPORT:
        if (s_state == HAL_BT_SCANNING) {
            scan_report(packet);
        }
        break;
    case HCI_EVENT_META_GAP: {
        if (hci_event_gap_meta_get_subevent_code(packet) != GAP_SUBEVENT_LE_CONNECTION_COMPLETE) {
            break;
        }
        if (gap_subevent_le_connection_complete_get_role(packet) != HCI_ROLE_MASTER) {
            /* Incoming: a beam or the phone. Note who it is; keep advertising so others
             * can still connect. */
            if (gap_subevent_le_connection_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
                for (int i = 0; i < PEERS; i++) {
                    if (s_ph.peers[i].con == HCI_CON_HANDLE_INVALID) {
                        s_ph.peers[i].con =
                            gap_subevent_le_connection_complete_get_connection_handle(packet);
                        gap_subevent_le_connection_complete_get_peer_address(packet,
                                                                             s_ph.peers[i].addr);
                        s_ph.peers[i].type =
                            gap_subevent_le_connection_complete_get_peer_address_type(packet);
                        break;
                    }
                }
                if (s_want_on && !s_tx.active) {
                    gap_advertisements_enable(1);
                }
            }
            break;
        }
        uint8_t status = gap_subevent_le_connection_complete_get_status(packet);
        hci_con_handle_t con = gap_subevent_le_connection_complete_get_connection_handle(packet);
        bd_addr_t peer;
        gap_subevent_le_connection_complete_get_peer_address(packet, peer);
        if (s_app.connecting && !memcmp(peer, s_app.dev.addr, 6)) {
            app_connected(status, con);
        } else if (s_tx.active && s_tx.stage == 0 && !memcmp(peer, s_tx.to.addr, 6)) {
            if (status != ERROR_CODE_SUCCESS) {
                s_tx.con = HCI_CON_HANDLE_INVALID;
                tx_finish(HAL_BT_E_NOT_FOUND);
                break;
            }
            s_tx.con = con;
            s_tx.stage = 1;
            /* The first query waits for encryption (required security level 2). */
            gatt_client_discover_primary_services_by_uuid128(gatt_handler, s_tx.con, s_svc_uuid);
        } else if (s_kb.pairing && s_kb.stage == KS_CONNECTING) {
            if (status != ERROR_CODE_SUCCESS) {
                s_kb.stage = KS_IDLE;
                kb_pair_end(HAL_BT_E_NOT_FOUND);
            } else {
                kb_connected(con);
            }
        } else if (status == ERROR_CODE_SUCCESS && s_kb.con == HCI_CON_HANDLE_INVALID &&
                   s_kb.auto_on) {
            gap_auto_connection_stop_all(); /* the filter list found the keyboard */
            s_kb.auto_on = false;
            kb_connected(con);
        } else if (status == ERROR_CODE_SUCCESS) {
            gap_disconnect(con); /* nobody asked for it (a late, cancelled request) */
        }
        break;
    }
    case HCI_EVENT_DISCONNECTION_COMPLETE: {
        hci_con_handle_t h = hci_event_disconnection_complete_get_connection_handle(packet);
        if (h == s_kb.con) {
            kb_disconnected();
        }
        if (h == s_app.con) {
            app_gone();
        }
        for (int i = 0; i < PEERS; i++) {
            if (s_ph.peers[i].con == h) {
                s_ph.peers[i].con = HCI_CON_HANDLE_INVALID;
            }
        }
        if (h == s_ph.pair_con) {
            ph_pair_end(HAL_BT_E_FAILED);
        }
        if (h == s_ph.con) {
            ph_gone();
        }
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
    case HCI_EVENT_ENCRYPTION_CHANGE:
        if (hci_event_encryption_change_get_status(packet) == ERROR_CODE_SUCCESS) {
            ph_check(hci_event_encryption_change_get_connection_handle(packet)); /* reconnected */
        }
        break;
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
    case SM_EVENT_NUMERIC_COMPARISON_REQUEST: /* a keyboard with a display: nothing to type */
        sm_numeric_comparison_confirm(sm_event_numeric_comparison_request_get_handle(packet));
        break;
    case SM_EVENT_PASSKEY_DISPLAY_NUMBER: {
        hci_con_handle_t h = sm_event_passkey_display_number_get_handle(packet);
        if (s_kb.pairing && h == s_kb.con) {
            s_passkey = sm_event_passkey_display_number_get_passkey(packet);
            LOG_I(TAG, "keyboard: type %06lu on it, then Enter", (unsigned long)s_passkey);
            post(HAL_BT_EV_PASSKEY, 0);
        } else if (s_ph.pairmode && s_ph.pair_con == HCI_CON_HANDLE_INVALID &&
                   ph_peer(h, s_ph.pair.addr, &s_ph.pair.addr_type)) {
            s_ph.pair_con = h; /* a phone pairing while the dialog is open */
            s_ph.pair.name[0] = '\0';
            s_ph.pair.rssi = -127;
            s_passkey = sm_event_passkey_display_number_get_passkey(packet);
            LOG_I(TAG, "phone: type %06lu on it", (unsigned long)s_passkey);
            post(HAL_BT_EV_PASSKEY, 0);
        } else {
            LOG_W(TAG, "pairing refused (not in Pair Phone)");
            gap_disconnect(h);
        }
        break;
    }
    case SM_EVENT_IDENTITY_CREATED: /* remember the keyboard by its identity address */
        if (s_kb.pairing && sm_event_identity_created_get_handle(packet) == s_kb.con) {
            bd_addr_t id;
            sm_event_identity_created_get_identity_address(packet, id);
            memcpy(s_kb.pair.addr, id, 6);
            s_kb.pair.addr_type = sm_event_identity_created_get_identity_addr_type(packet);
        } else if (sm_event_identity_created_get_handle(packet) == s_ph.pair_con) {
            bd_addr_t id; /* phones use private addresses: keep the identity */
            sm_event_identity_created_get_identity_address(packet, id);
            memcpy(s_ph.pair.addr, id, 6);
            s_ph.pair.addr_type = sm_event_identity_created_get_identity_addr_type(packet);
        }
        break;
    case SM_EVENT_PAIRING_COMPLETE: {
        hci_con_handle_t h = sm_event_pairing_complete_get_handle(packet);
        uint8_t st = sm_event_pairing_complete_get_status(packet);
        if (st != ERROR_CODE_SUCCESS) {
            LOG_W(TAG, "pairing/encryption failed (%u)", st);
        }
        if (h == s_kb.con && s_kb.stage == KS_SECURING) {
            if (st == ERROR_CODE_SUCCESS) {
                kb_secured();
            } else {
                kb_fail(HAL_BT_E_AUTH);
            }
        } else if (h == s_ph.pair_con) {
            ph_pair_end(st == ERROR_CODE_SUCCESS ? HAL_BT_OK : HAL_BT_E_AUTH);
        }
        break;
    }
    case SM_EVENT_REENCRYPTION_COMPLETE: {
        hci_con_handle_t h = sm_event_reencryption_complete_get_handle(packet);
        if (h != s_kb.con || s_kb.stage != KS_SECURING) {
            break;
        }
        if (sm_event_reencryption_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
            kb_secured();
        } else if (!s_kb.pairing) {
            /* The keyboard lost its keys for this device (paired elsewhere, reset). */
            LOG_W(TAG, "keyboard no longer knows this device; pair it again");
            s_kb.lost = true;
            kb_fail(HAL_BT_E_AUTH);
        } else {
            kb_fail(HAL_BT_E_AUTH);
        }
        break;
    }
    default:
        break;
    }
}

/* ---- Headphones found by radio_a2dp.c's inquiry (async context, under the lock) ---------- */

void bt_pico_found_audio(const hal_bt_dev_t *d)
{
    for (int i = 0; i < s_found_n; i++) {
        if (memcmp(s_found[i].addr, d->addr, 6) == 0) {
            s_found[i].audio = true;
            if (!s_found[i].name[0]) {
                memcpy(s_found[i].name, d->name, sizeof(d->name));
            }
            return;
        }
    }
    if (s_found_n < HAL_BT_SCAN_MAX) {
        s_found[s_found_n++] = *d;
    }
}

void bt_pico_scan_done(void)
{
    LOG_I(TAG, "headphones scan: %d device(s) in all", s_found_n);
    post(HAL_BT_EV_SCAN, s_found_n);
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
    /* Display only: a keyboard asks for a passkey shown here; two Almanacs (both display
     * only) still pair "just works". Bonding only while a keyboard pairs. */
    sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);
    sm_set_authentication_requirements(AUTH_BEAM);
    att_server_init(profile_data, att_read, att_write);
    att_server_register_packet_handler(att_handler);
    gatt_client_init();
    gatt_client_set_required_security_level(LEVEL_2); /* encrypted before any query */
    s_hci_reg.callback = hci_handler;
    hci_add_event_handler(&s_hci_reg);
    s_sm_reg.callback = sm_handler;
    sm_add_event_handler(&s_sm_reg);
    a2dp_pico_init(); /* headphones: Classic Bluetooth (radio_a2dp.c) */
    radio_unlock();
}

bool bt_pico_toggle_report_log(void)
{
    s_log_reports = !s_log_reports;
    return s_log_reports;
}

bool bt_pico_is_on(void)
{
    return s_want_on;
}

void bt_pico_chip_off(void)
{
    s_want_on = false;
    s_state = HAL_BT_OFF; /* already announced by bt_off() */
    a2dp_pico_off();
    kb_reset();
    ph_reset();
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
    if (s_kb.pairing) {
        kb_pair_end(HAL_BT_E_FAILED);
    }
    if (s_kb.listening) {
        gatt_client_stop_listening_for_characteristic_value_updates(&s_kb.notif);
        s_kb.listening = false;
    }
    if (s_kb.auto_on) {
        gap_auto_connection_stop_all();
    }
    if (s_app.con != HCI_CON_HANDLE_INVALID || s_app.connecting) {
        app_gone();
    }
    s_want_on = false;
    a2dp_pico_off();
    gap_advertisements_enable(0);
    hci_power_control(HCI_POWER_OFF);
    kb_reset();
    bool had_phone = s_ph_state == HAL_BT_PHONE_CONNECTED;
    if (s_ph.pair_con != HCI_CON_HANDLE_INVALID) {
        post(HAL_BT_EV_PHONE_PAIRED, HAL_BT_E_FAILED);
    }
    ph_reset();
    if (s_buf_use != BUF_TX && s_buf_use != BUF_LINK) {
        s_buf_use = BUF_FREE; /* an unanswered beam or request is lost with the radio */
    }
    s_found_n = 0;
    radio_unlock();
    LOG_I(TAG, "off");
    if (had_phone) {
        post(HAL_BT_EV_PHONE, HAL_BT_PHONE_NONE);
    }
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
        kb_auto_update(); /* stops waiting for the keyboard during the scan */
        gap_set_scan_params(1 /* active: ask for the name */, 0x0030, 0x0030, 0);
        gap_start_scan();
        btstack_run_loop_set_timer_handler(&s_scan_timer, scan_end);
        btstack_run_loop_set_timer(&s_scan_timer, SCAN_MS);
        btstack_run_loop_add_timer(&s_scan_timer);
        radio_unlock();
        break;
    case RADIO_BT_SEND:
        radio_lock();
        if (s_state != HAL_BT_READY || s_buf_use != BUF_TX || !dev || s_kb.pairing) {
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
        gap_advertisements_enable(0); /* no incoming beam meanwhile */
        kb_auto_update();             /* stops: gap_connect needs the request slot */
        conn_params(true, false);
        btstack_run_loop_set_timer_handler(&s_tx.timer, tx_timeout);
        btstack_run_loop_set_timer(&s_tx.timer, SEND_MS);
        btstack_run_loop_add_timer(&s_tx.timer);
        if (gap_connect(dev->addr, (bd_addr_type_t)dev->addr_type) != ERROR_CODE_SUCCESS) {
            tx_finish(HAL_BT_E_FAILED);
        }
        radio_unlock();
        break;
    case RADIO_BT_KBD_USE:
    case RADIO_BT_KBD_PAIR:
    case RADIO_BT_KBD_CANCEL:
    case RADIO_BT_KBD_FORGET: {
        bool locked = radio_lock(); /* false: the chip never started; nothing runs */
        kb_command(cmd, dev, arg);
        if (locked) {
            radio_unlock();
        }
        break;
    }
    case RADIO_BT_PHONE_USE:
    case RADIO_BT_PHONE_PAIR:
    case RADIO_BT_PHONE_FORGET:
    case RADIO_BT_LINK_REPLY: {
        bool locked = radio_lock();
        ph_command(cmd, dev, arg);
        if (locked) {
            radio_unlock();
        }
        break;
    }
    case RADIO_BT_GATT_CONNECT:
    case RADIO_BT_GATT_DISCONNECT:
    case RADIO_BT_GATT_OP:
        if (radio_lock()) {
            app_command(cmd, dev);
            radio_unlock();
        }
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
    if (s_buf_use == BUF_FREE && port_big_size() > 0) {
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

bool hal_bt_address(uint8_t addr[6], uint8_t *addr_type)
{
    if (s_state == HAL_BT_OFF || s_state == HAL_BT_STARTING) {
        return false;
    }
    bd_addr_t a;
    gap_local_bd_addr(a); /* set once the controller is up; read-only afterwards */
    memcpy(addr, a, 6);
    *addr_type = 0; /* advertised with the public address (gap_advertisements_set_params) */
    return true;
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

void hal_bt_kbd_use(const hal_bt_dev_t *kb)
{
    radio_bt_command(RADIO_BT_KBD_USE, NULL, kb, kb != NULL);
}

void hal_bt_kbd_pair(const hal_bt_dev_t *kb)
{
    if (!kb || !radio_bt_command(RADIO_BT_KBD_PAIR, NULL, kb, 0)) {
        post(HAL_BT_EV_PAIRED, HAL_BT_E_FAILED);
    }
}

void hal_bt_kbd_cancel(void)
{
    radio_bt_command(RADIO_BT_KBD_CANCEL, NULL, NULL, 0);
}

void hal_bt_kbd_forget(void)
{
    radio_bt_command(RADIO_BT_KBD_FORGET, NULL, NULL, 0);
}

int hal_bt_kbd_state(void)
{
    return s_kb_state;
}

uint32_t hal_bt_passkey(void)
{
    return s_passkey;
}

bool hal_bt_kbd_device(hal_bt_dev_t *out)
{
    bool locked = radio_lock();
    bool have = s_kb.have;
    if (have) {
        *out = s_kb.dev;
    }
    if (locked) {
        radio_unlock();
    }
    return have;
}

void hal_bt_phone_use(const hal_bt_dev_t *phone)
{
    radio_bt_command(RADIO_BT_PHONE_USE, NULL, phone, phone != NULL);
}

void hal_bt_phone_pair(bool on)
{
    if (!radio_bt_command(RADIO_BT_PHONE_PAIR, NULL, NULL, on) && on) {
        post(HAL_BT_EV_PHONE_PAIRED, HAL_BT_E_FAILED);
    }
}

void hal_bt_phone_forget(void)
{
    radio_bt_command(RADIO_BT_PHONE_FORGET, NULL, NULL, 0);
}

int hal_bt_phone_state(void)
{
    return s_ph_state;
}

bool hal_bt_phone_device(hal_bt_dev_t *out)
{
    bool locked = radio_lock();
    bool have = s_ph.have;
    if (have) {
        *out = s_ph.dev;
    }
    if (locked) {
        radio_unlock();
    }
    return have;
}

uint8_t *hal_bt_link_request(int *len)
{
    bool locked = radio_lock();
    uint8_t *b = NULL;
    if (s_buf_use == BUF_LINK) {
        *len = s_rx_len;
        b = s_buf;
    }
    if (locked) {
        radio_unlock();
    }
    return b;
}

void hal_bt_link_reply(int len)
{
    bool locked = radio_lock();
    bool send = false;
    if (s_buf_use == BUF_LINK) {
        send = len > 0 && len <= HAL_BT_BEAM_MAX;
        s_buf_use = send ? BUF_LINK_TX : BUF_FREE;
    }
    if (locked) {
        radio_unlock();
    }
    if (send && !radio_bt_command(RADIO_BT_LINK_REPLY, NULL, NULL, len)) {
        locked = radio_lock(); /* the radio task's queue is full: drop it */
        if (s_buf_use == BUF_LINK_TX) {
            s_buf_use = BUF_FREE;
        }
        if (locked) {
            radio_unlock();
        }
    }
}

/* Apps' devices (above, "Apps' devices"). */
bool hal_bt_gatt_connect(const hal_bt_dev_t *dev)
{
    if (!dev || s_state != HAL_BT_READY || s_app.con != HCI_CON_HANDLE_INVALID || s_app.connecting) {
        return false;
    }
    return radio_bt_command(RADIO_BT_GATT_CONNECT, NULL, dev, 0);
}

void hal_bt_gatt_disconnect(void)
{
    radio_bt_command(RADIO_BT_GATT_DISCONNECT, NULL, NULL, 0);
}

static bool app_op(int op, const uint8_t svc[16], const uint8_t chr[16], const uint8_t *data, int len)
{
    if (len < 0 || len > HAL_BT_GATT_MAX || !radio_lock()) {
        return false;
    }
    bool ok = s_app.con != HCI_CON_HANDLE_INVALID && !s_app.busy;
    if (ok) {
        s_app.busy = true;
        s_app.op = op;
        memcpy(s_app.svc, svc, 16);
        memcpy(s_app.chr, chr, 16);
        if (len) {
            memcpy(s_app.data, data, (size_t)len);
        }
        s_app.len = len;
    }
    radio_unlock();
    if (ok && !radio_bt_command(RADIO_BT_GATT_OP, NULL, NULL, 0)) {
        if (radio_lock()) {
            s_app.busy = false;
            radio_unlock();
        }
        ok = false;
    }
    return ok;
}

bool hal_bt_gatt_read(const uint8_t svc[16], const uint8_t chr[16])
{
    return app_op(AOP_READ, svc, chr, NULL, 0);
}

bool hal_bt_gatt_write(const uint8_t svc[16], const uint8_t chr[16], const uint8_t *data, int len,
                       bool response)
{
    return app_op(response ? AOP_WRITE : AOP_WRITE_NR, svc, chr, data, len);
}

bool hal_bt_gatt_subscribe(const uint8_t svc[16], const uint8_t chr[16], bool on)
{
    return app_op(on ? AOP_SUB : AOP_UNSUB, svc, chr, NULL, 0);
}

int hal_bt_gatt_value(uint8_t *out, int cap, uint8_t chr[16])
{
    if (!radio_lock()) {
        return -1;
    }
    int n = -1;
    if (s_app.read_len >= 0) {
        n = s_app.read_len < cap ? s_app.read_len : cap;
        memcpy(out, s_app.read, (size_t)n);
        if (chr) {
            memcpy(chr, s_app.read_chr, 16);
        }
        s_app.read_len = -1;
    } else if (s_app.q_n) {
        n = s_app.q[0].len < cap ? s_app.q[0].len : cap;
        memcpy(out, s_app.q[0].data, (size_t)n);
        if (chr) {
            memcpy(chr, s_app.q[0].chr, 16);
        }
        memmove(&s_app.q[0], &s_app.q[1], sizeof(s_app.q[0]) * (size_t)(s_app.q_n - 1));
        s_app.q_n--;
    }
    radio_unlock();
    return n;
}
