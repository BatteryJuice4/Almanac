/*
 * nfc_st25r3916.c — the NFC HAL (hal.h) with an ST25R3916B front end through the
 * st25r3916b-driver (third_party/), on its own SPI bus. Any chip.
 *
 * pins.h:
 *   PIN_NFC_INST      spi     =1            which of the chip's SPI blocks: its own, not the card's
 *   PIN_NFC_SCK       spi.sck
 *   PIN_NFC_MOSI      spi.mosi
 *   PIN_NFC_MISO      spi.miso
 *   PIN_NFC_CS        out                   BSS, active low
 *   PIN_NFC_IRQ       in                    IRQ, active high (docs/power.md: how it wakes)
 *   PIN_NFC_PWR       out                   its load switch, high = on
 *
 * UNTESTED ON HARDWARE (no board with the chip yet). The chip's analog settings for our antenna are still the reset defaults: they are tuned
 * on the real antenna and go in s_analog below.
 *
 * Power (CLAUDE.md §3): the chip is behind a load switch (PIN_NFC_PWR) and fully off
 * except while a HAL call, a listen session or "Wake on NFC tap" needs it. While it is off
 * the SPI pins are high-impedance inputs; MISO and IRQ keep pull-downs, which cannot feed
 * an unpowered chip, so the inputs never float.
 *
 * Contexts: every chip access holds s_lock. Listening runs in its own task, which owns the
 * chip until listen_stop() ends it; the other calls stop it first. The IRQ pin gives a
 * semaphore, which the driver's wait_irq waits on, so no code polls the chip in a loop.
 *
 * Frames (hal.h): with HAL_NFC_CRC the chip adds the CRC on transmit and leaves the answer's
 * CRC bytes in the FIFO for A, B and F, which are taken off here; the driver codes ISO 15693
 * itself and already takes its CRC off. To confirm on the chip, with the driver's README
 * list: that the CRC really stays in the FIFO, and that a frame received in listen mode
 * carries its CRC (here: frames of 3 bytes or more are taken to).
 */
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"
#include "st25r3916.h"
#include "st25r3916_regs.h"

#define TAG               "nfc"
#define NFC_SPI_HZ        5000000 /* DS13541: SPI up to 10 MHz; half that for the wiring */
#define POWER_UP_MS       10      /* load switch rise + the chip's POR; confirm on hardware */
#define LISTEN_SLICE_MS   50      /* how often the listen task checks for a stop */
#define LISTEN_STACK      4096    /* bytes; above the OS: answers within ~1 ms */
#define STOP_WAIT_MS      500
#define FRAME_MAX         520     /* the FIFO (512) and room for parity bits in RAW frames */
#define RAW_TX_MAX        256     /* RAW bits sent (MIFARE: 72 to authenticate, 162 to write) */

static const port_spi_t s_spi = {PIN_NFC_INST, PIN_NFC_SCK, PIN_NFC_MOSI, PIN_NFC_MISO,
                                 1 /* DS13541 §4.3.3 */};
static port_lock_t s_lock;
static port_sem_t s_irq_sem, s_listen_done;
static bool s_inited, s_probed, s_present, s_powered, s_field, s_wake;
static uint8_t s_tech;                /* HAL_NFC_* of the selected tag, 0 if none */
static volatile bool s_listen_stop;
static bool s_listening; /* the listen task runs, or has ended and is not collected yet */
static st25r_nfca_target_t s_target;  /* what we answer as while listening */
static hal_nfc_responder_t s_fn;
static void *s_fn_ctx;
static uint8_t s_rx[FRAME_MAX];       /* under s_lock (reader) or the listen task */
static uint8_t s_ltx[FRAME_MAX], s_lrx[FRAME_MAX];

/* The antenna's analog settings (st25r3916.h, "Analog configuration table"), tuned on the
 * real antenna. Until then the chip runs on its reset defaults (s_dev.analog = NULL). */

/* ---- The driver's transport ------------------------------------------------------------ */

static void bus_txn(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    (void)ctx;
    port_pin_set(PIN_NFC_CS, false);
    port_spi_xfer(&s_spi, tx, rx, n, 0x00);
    port_pin_set(PIN_NFC_CS, true);
}

static void bus_delay_us(void *ctx, unsigned us)
{
    (void)ctx;
    if (us >= 1000) {
        port_sleep_ms((us + 999) / 1000);
    } else {
        port_spin_us(us); /* short settling waits only (oscillator checks, < 1 ms) */
    }
}

static bool bus_wait_irq(void *ctx, int timeout_ms)
{
    (void)ctx;
    if (port_pin_get(PIN_NFC_IRQ)) {
        return true; /* still high: an interrupt not yet read */
    }
    if (port_sem_take(s_irq_sem, timeout_ms > 0 ? timeout_ms : 1)) {
        return true;
    }
    return port_pin_get(PIN_NFC_IRQ);
}

static const st25r_bus_t s_bus = {
    .ctx = NULL, .txn = bus_txn, .delay_us = bus_delay_us, .wait_irq = bus_wait_irq};
static st25r_t s_dev = {.bus = &s_bus};

/* ---- Pins and power -------------------------------------------------------------------- */

static void chip_irq(int pin)
{
    (void)pin;
    port_sem_give(s_irq_sem);
}

/* Nothing drives the unpowered chip (CLAUDE.md §3 rule 5). */
static void pins_off(void)
{
    port_pin(PIN_NFC_SCK, PORT_FLOAT);
    port_pin(PIN_NFC_MOSI, PORT_FLOAT);
    port_pin(PIN_NFC_CS, PORT_FLOAT);
    port_pin(PIN_NFC_MISO, PORT_PULLDOWN);
}

static void init_once(void)
{
    if (s_inited) {
        return;
    }
    s_inited = true;
    s_lock = port_lock_new();
    s_irq_sem = port_sem_new();
    s_listen_done = port_sem_new();
    port_pin(PIN_NFC_PWR, PORT_LOW);
    pins_off();
    port_pin(PIN_NFC_IRQ, PORT_PULLDOWN);
    port_pin_watch(PIN_NFC_IRQ, PORT_RISES, chip_irq);
}

static void power_on(void)
{
    if (s_powered) {
        return;
    }
    port_pin_set(PIN_NFC_PWR, true);
    port_sleep_ms(POWER_UP_MS);
    port_spi_open(&s_spi, NFC_SPI_HZ);
    port_pin(PIN_NFC_CS, PORT_HIGH);
    port_sem_take(s_irq_sem, 0); /* drop a stale give */
    port_pin_watch_on(PIN_NFC_IRQ, true);
    s_powered = true;
}

static void power_off(void)
{
    if (!s_powered) {
        return;
    }
    port_pin_watch_on(PIN_NFC_IRQ, false);
    port_spi_close(&s_spi);
    pins_off();
    port_pin_set(PIN_NFC_PWR, false);
    s_powered = false;
    s_field = false;
    s_tech = 0;
}

/* Power on and check the chip answers (it lost its registers if it was off). */
static bool chip_on(void)
{
    bool was = s_powered;
    power_on();
    if (!was && !st25r3916_probe(&s_dev)) {
        power_off();
        return false;
    }
    return true;
}

static int map_err(int rc)
{
    switch (rc) {
    case ST25R_ERR_TIMEOUT:
        return HAL_NFC_E_TIMEOUT;
    case ST25R_ERR_CRC:
        return HAL_NFC_E_CRC;
    case ST25R_ERR_NODEV:
        return HAL_NFC_E_NOCHIP;
    default:
        return HAL_NFC_E_PROTO; /* collision, framing, buffer, parameter */
    }
}

static void lock(void)
{
    port_lock(s_lock);
}

static void unlock(void)
{
    port_unlock(s_lock);
}

/* ---- Probe ----------------------------------------------------------------------------- */

static bool probe_locked(void)
{
    if (s_probed) {
        return s_present;
    }
    s_probed = true;
    power_on();
    s_present = st25r3916_probe(&s_dev);
    if (s_present) {
        LOG_I(TAG, "ST25R3916B found (rev %u)", (unsigned)s_dev.ic_rev);
    } else {
        LOG_W(TAG, "no ST25R3916B (SCK pin %d, CS pin %d); NFC off", PIN_NFC_SCK, PIN_NFC_CS);
    }
    power_off();
    return s_present;
}

bool hal_nfc_present(void)
{
    init_once();
    lock();
    bool ok = probe_locked();
    unlock();
    return ok;
}

static drv_state_t start(void);
const drv_t drv_nfc_st25r3916 = {"NFC (ST25R3916B)", start};

static bool before_off(bool off);

static drv_state_t start(void)
{
    drv_note(&drv_nfc_st25r3916, "SPI %d, IRQ pin %d, power pin %d", PIN_NFC_INST, PIN_NFC_IRQ,
             PIN_NFC_PWR);
    if (!hal_nfc_present()) {
        return DRV_MISSING;
    }
    drv_before_off(before_off);
    return DRV_PRESENT;
}

/* ---- Listening (acting as a tag) ------------------------------------------------------- */

static void post(int id, int value)
{
    evt_post_ctl(EVT_NFC, id, value);
}

static void listen_task(void *param)
{
    (void)param;
    bool field = false, selected = false;
    while (!s_listen_stop) {
        int rlen = 0;
        st25r_listen_event_t ev =
            st25r3916_listen_poll(&s_dev, s_lrx, sizeof(s_lrx), &rlen, LISTEN_SLICE_MS);
        if (ev == ST25R_LISTEN_NONE) {
            continue;
        }
        if (ev == ST25R_LISTEN_FIELD_OFF) {
            if (field) {
                post(HAL_NFC_EV_FIELD, 0);
            }
            field = selected = false;
            st25r3916_listen_start(&s_dev, &s_target); /* back to waiting for a reader */
            continue;
        }
        if (!field) {
            field = true;
            post(HAL_NFC_EV_FIELD, 1);
        }
        if (!selected) { /* activation, perhaps reported with the first frame */
            selected = true;
            post(HAL_NFC_EV_SELECTED, 0);
            unsigned fl = 0;
            s_fn(s_fn_ctx, NULL, 0, s_ltx, sizeof(s_ltx), &fl); /* start the protocol over */
        }
        if (ev != ST25R_LISTEN_RECEIVED) {
            continue;
        }
        unsigned fl = rlen >= 3 ? HAL_NFC_CRC : 0;
        int n = fl ? rlen - 2 : rlen;
        int bits = s_fn(s_fn_ctx, s_lrx, n * 8, s_ltx, sizeof(s_ltx), &fl);
        if (bits < 0) { /* halted: wait for the next selection */
            selected = false;
            st25r3916_listen_start(&s_dev, &s_target);
        } else if (bits > 0) {
            st25r3916_listen_respond_bits(&s_dev, s_ltx, bits, (fl & HAL_NFC_CRC) != 0, 10);
        }
    }
    st25r3916_listen_stop(&s_dev);
    if (field) {
        post(HAL_NFC_EV_FIELD, 0);
    }
    port_sem_give(s_listen_done); /* returning ends the task */
}

/* End a listen session, if any. Called without s_lock held. False if the task is still
 * running (a responder that blocks): it keeps the chip, and its responder, until it ends,
 * so the caller must not touch the chip; a later call collects it. */
static bool listen_stop(void)
{
    if (!s_listening) {
        return true;
    }
    s_listen_stop = true;
    port_sem_give(s_irq_sem); /* cut the current wait short */
    if (!port_sem_take(s_listen_done, STOP_WAIT_MS)) {
        LOG_E(TAG, "listen task did not stop; the chip stays with it");
        return false;
    }
    s_listening = false;
    s_fn = NULL;
    s_fn_ctx = NULL;
    return true;
}

bool hal_nfc_listen(const hal_nfc_target_t *as, hal_nfc_responder_t fn, void *ctx)
{
    if (!as || !fn || as->tech != HAL_NFC_A || (as->uid_len != 4 && as->uid_len != 7) ||
        !hal_nfc_present()) {
        return false; /* the driver emulates NFC-A with a 4- or 7-byte UID */
    }
    if (!listen_stop()) {
        return false;
    }
    lock();
    if (!chip_on()) {
        unlock();
        return false;
    }
    if (s_field) {
        st25r3916_field_off(&s_dev);
        s_field = false;
        s_tech = 0;
    }
    memset(&s_target, 0, sizeof(s_target));
    memcpy(s_target.nfcid1, as->uid, as->uid_len);
    s_target.nfcid1_len = as->uid_len;
    memcpy(s_target.atqa, as->atqa, 2);
    s_target.sak = as->sak;
    if (st25r3916_listen_start(&s_dev, &s_target) != ST25R_OK) {
        LOG_W(TAG, "could not start acting as a tag");
        power_off();
        unlock();
        return false;
    }
    s_fn = fn;
    s_fn_ctx = ctx;
    s_listen_stop = false;
    port_sem_take(s_listen_done, 0);
    bool ok = port_task("nfcl", listen_task, NULL, LISTEN_STACK, PORT_PRIO_HIGH);
    s_listening = ok;
    if (!ok) {
        st25r3916_listen_stop(&s_dev);
        power_off();
    }
    unlock(); /* the task owns the chip from here until listen_stop() */
    if (ok) {
        LOG_I(TAG, "acting as a tag");
    }
    return ok;
}

/* ---- Reading tags ---------------------------------------------------------------------- */

/* Field on in `tech`: true, or false with *err set for look() to return: 0 if another
 * reader's field is there (e.g. a phone; the driver's collision avoidance kept ours off,
 * so no look this time), else HAL_NFC_E_*. */
static bool field_on(st25r_tech_t tech, uint8_t br, int *err)
{
    int rc = st25r3916_field_on_tech(&s_dev, tech, br);
    if (rc == ST25R_OK) {
        s_field = true;
        return true;
    }
    *err = rc == ST25R_ERR_COLLISION ? 0 : map_err(rc);
    return false;
}

/* Field on in one protocol: 1 and *out if a tag answered (selected, field left on), 0 if
 * none, or HAL_NFC_E_*. */
static int look(unsigned tech, hal_nfc_target_t *out)
{
    int rc;
    memset(out, 0, sizeof(*out));
    switch (tech) {
    case HAL_NFC_A: {
        if (!field_on(ST25R_TECH_A, ST25R_BR_106, &rc)) {
            return rc;
        }
        st25r_nfca_t c;
        rc = st25r3916_nfca_select(&s_dev, &c);
        if (rc != ST25R_OK) {
            break;
        }
        out->uid_len = c.uid_len;
        memcpy(out->uid, c.uid, c.uid_len);
        memcpy(out->atqa, c.atqa, 2);
        out->sak = c.sak;
        break;
    }
    case HAL_NFC_B: {
        if (!field_on(ST25R_TECH_B, ST25R_BR_106, &rc)) {
            return rc;
        }
        st25r_nfcb_t c;
        rc = st25r3916_nfcb_poll(&s_dev, 0, false, &c, 1);
        if (rc <= 0) {
            rc = rc == 0 ? ST25R_ERR_TIMEOUT : rc;
            break;
        }
        if (st25r3916_nfcb_attrib(&s_dev, &c) < 0) { /* select it for ISO 14443-4 */
            LOG_W(TAG, "type B card did not take ATTRIB");
        }
        out->uid_len = 4;
        memcpy(out->uid, c.pupi, 4);
        rc = ST25R_OK;
        break;
    }
    case HAL_NFC_F: {
        if (!field_on(ST25R_TECH_F, ST25R_BR_212, &rc)) {
            return rc;
        }
        st25r_nfcf_t c;
        rc = st25r3916_nfcf_poll(&s_dev, 0xFFFF, 1, 0, &c);
        if (rc == ST25R_ERR_CRC) {
            rc = st25r3916_nfcf_poll(&s_dev, 0xFFFF, 1, 3, &c); /* two cards: use slots */
        }
        if (rc != ST25R_OK) {
            break;
        }
        out->uid_len = 8;
        memcpy(out->uid, c.idm, 8);
        memcpy(out->pmm, c.pmm, 8);
        if (c.has_rd) {
            memcpy(out->sys, c.rd, 2);
        }
        break;
    }
    case HAL_NFC_V: {
        if (!field_on(ST25R_TECH_V, 0, &rc)) {
            return rc;
        }
        st25r_nfcv_t c;
        rc = st25r3916_nfcv_inventory(&s_dev, &c, 1);
        if (rc <= 0) {
            rc = rc == 0 ? ST25R_ERR_TIMEOUT : rc;
            break;
        }
        out->uid_len = 8;
        memcpy(out->uid, c.uid, 8); /* as sent, LSB first */
        rc = ST25R_OK;
        break;
    }
    default:
        return 0;
    }
    if (rc == ST25R_OK) {
        out->tech = (uint8_t)tech;
        return 1;
    }
    return rc == ST25R_ERR_TIMEOUT ? 0 : map_err(rc);
}

int hal_nfc_poll(unsigned techs, hal_nfc_target_t *out)
{
    if (!hal_nfc_present()) {
        return HAL_NFC_E_NOCHIP;
    }
    if (!listen_stop()) {
        return HAL_NFC_E_TIMEOUT; /* busy acting as a tag: try again */
    }
    lock();
    if (!chip_on()) {
        unlock();
        return HAL_NFC_E_NOCHIP;
    }
    static const unsigned order[] = {HAL_NFC_A, HAL_NFC_B, HAL_NFC_F, HAL_NFC_V};
    int first_err = 0;
    int rc = 0;
    for (unsigned i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        if (!(techs & order[i])) {
            continue;
        }
        rc = look(order[i], out);
        if (rc == 1) {
            break;
        }
        if (rc < 0 && !first_err) {
            first_err = rc;
        }
        rc = 0;
    }
    if (rc == 1) {
        s_tech = out->tech;
    } else {
        st25r3916_field_off(&s_dev);
        s_field = false;
        s_tech = 0;
        rc = first_err;
    }
    unlock();
    return rc;
}

int hal_nfc_transceive(const uint8_t *tx, int tx_bits, uint8_t *rx, int rx_cap, unsigned flags,
                       int timeout_ms)
{
    if (!s_present) {
        return HAL_NFC_E_NOCHIP;
    }
    lock();
    if (!s_field || !s_tech) {
        unlock();
        return HAL_NFC_E_TIMEOUT; /* no tag selected (poll first) */
    }
    unsigned f = 0;
    if (flags & HAL_NFC_CRC) {
        f |= ST25R_TX_CRC;
    }
    if (flags & HAL_NFC_NO_RX_CRC) {
        f |= ST25R_RX_NO_CRC;
    }
    bool raw = (flags & HAL_NFC_RAW) != 0;
    uint8_t packed[RAW_TX_MAX / 8];
    if (raw) {
        /* hal.h: one bit per byte; the chip sends packed bits, first bit = bit 0. */
        if (tx_bits < 0 || tx_bits > RAW_TX_MAX) {
            unlock();
            return HAL_NFC_E_PROTO;
        }
        memset(packed, 0, sizeof(packed));
        for (int i = 0; i < tx_bits; i++) {
            packed[i / 8] |= (uint8_t)((tx[i] & 1u) << (i % 8));
        }
        tx = packed;
        f |= ST25R_TX_NO_PARITY;
    }
    int bits = 0;
    int n = st25r3916_transceive(&s_dev, tx, tx_bits, f, s_rx, sizeof(s_rx), &bits, timeout_ms);
    if (n < 0) {
        unlock();
        return map_err(n);
    }
    if ((flags & HAL_NFC_CRC) && !(flags & HAL_NFC_NO_RX_CRC) && bits >= 8 && s_tech != HAL_NFC_V) {
        if (bits < 16 + 8) {
            unlock();
            return HAL_NFC_E_PROTO; /* too short to hold data and a CRC */
        }
        bits -= 16; /* the chip checked the CRC and left it in the FIFO */
    }
    if (raw) {
        /* Parity bits arrive in the stream (no_rx_par): hand back one bit per byte. */
        if (bits > rx_cap) {
            unlock();
            return HAL_NFC_E_PROTO;
        }
        for (int i = 0; i < bits; i++) {
            rx[i] = (uint8_t)((s_rx[i / 8] >> (i % 8)) & 1u);
        }
        unlock();
        return bits > 0 ? bits : HAL_NFC_E_TIMEOUT;
    }
    int bytes = (bits + 7) / 8;
    if (bytes > rx_cap) {
        unlock();
        return HAL_NFC_E_PROTO;
    }
    memcpy(rx, s_rx, (size_t)bytes);
    unlock();
    return bits > 0 ? bits : HAL_NFC_E_TIMEOUT;
}

/* ---- Off and wake on tap --------------------------------------------------------------- */

void hal_nfc_off(void)
{
    if (!s_inited) {
        return;
    }
    if (!listen_stop()) {
        return; /* told to stop; it powers nothing new and is collected next time */
    }
    lock();
    if (s_powered) {
        st25r3916_field_off(&s_dev);
        power_off();
    }
    unlock();
}

void hal_nfc_set_wake(bool on)
{
    s_wake = on;
}

/* Before turning off: wake-up mode if "Wake on NFC tap" is on, else the chip off. Its IRQ
 * pin is high if a tag is there already: then not now. Waking goes through the buttons'
 * INT line, which the IRQ pulls low (docs/power.md), so this part has no line of its own. */
static bool arm(void)
{
    if (!s_wake || !hal_nfc_present()) {
        hal_nfc_off();
        return false;
    }
    if (!listen_stop()) {
        return false; /* no wake on tap this time */
    }
    lock();
    bool ok = chip_on();
    if (ok) {
        /* Amplitude only, every 500 ms, a tracking reference so slow drift does not wake
         * us. The deltas are placeholders: tune them on the antenna, and measure the sleep
         * current with this on (CLAUDE.md §3 rule 7). */
        st25r_wakeup_cfg_t cfg = {.measure_amplitude = true,
                                  .measure_phase = false,
                                  .period = 4,
                                  .fast_period = false,
                                  .am_delta = 4,
                                  .ph_delta = 0,
                                  .auto_average = true};
        ok = st25r3916_wakeup_start(&s_dev, &cfg) == ST25R_OK;
        if (!ok) {
            power_off();
        }
    }
    unlock();
    if (!ok) {
        LOG_W(TAG, "wake on NFC tap could not be armed");
    }
    return ok;
}

static bool before_off(bool off)
{
    if (!off) {
        hal_nfc_off();
        return true;
    }
    if (arm() && port_pin_get(PIN_NFC_IRQ)) {
        LOG_I(TAG, "a tag is there already; staying on");
        return false;
    }
    return true;
}

/* Not called yet. Waking starts the firmware again, and start() has power-cycled the chip
 * and lost its wake-up cause by then: it must be read before that, with s_wake kept in
 * PORT_KEEP memory (docs/power.md; with the board in hand). */
__attribute__((unused)) static void after_wake(void)
{
    if (!s_wake || !hal_nfc_present()) {
        return;
    }
    lock();
    /* The chip stayed powered in wake-up mode while we slept: talk to it again. */
    power_on();
    int cause = st25r3916_wakeup_cause(&s_dev);
    st25r3916_wakeup_stop(&s_dev);
    st25r3916_field_off(&s_dev);
    power_off();
    unlock();
    if (cause & (ST25R_WAKE_AMPLITUDE | ST25R_WAKE_PHASE)) {
        post(HAL_NFC_EV_WOKE, 0);
    }
}
