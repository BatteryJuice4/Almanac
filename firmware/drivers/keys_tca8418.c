/*
 * keys_tca8418.c — a TCA8418 (third_party/tca8418-driver) on the shared I2C bus: a button
 * matrix, and its spare pins as outputs and status inputs for other parts
 * (drivers/keys_tca8418.h). Any chip.
 *
 * pins.h:
 *   I2C_ADDR_TCA8418  i2c     =0x34         fixed in the chip
 *   PIN_KEYPAD_INT    wake                  INT, active low
 *   KEYPAD_ROWS       value   =0x0Fu        which of ROW0-7 the matrix uses, a bit each
 *   KEYPAD_COLS       value   =0x00Fu       which of COL0-9
 *   KEYPAD_MAP(X)     value   =X(0, 0, KEY_POWER) X(0, 1, KEY_UP) X(0, 2, KEY_DOWN)   X(row, column, key) for each button
 *   TCA_SPARE_PINS    value                 {pin, what it does}, ... (drivers/keys_tca8418.h)
 *
 * Buttons: the chip scans and debounces the matrix itself and queues presses and
 * releases; a task sleeps on INT (low while anything is queued), empties the queue and
 * posts EVT_KEY_DOWN / EVT_KEY_UP for the positions listed in KEYPAD_MAP. Unlisted
 * positions (not fitted, or not yet given a job) are ignored. Nothing runs while no
 * button is touched (§3 rules 1 and 6).
 *
 * The chip is shared by this task and others (modules_conn.c switches EXP_3V3), and the
 * driver's GPIO calls are read-modify-write, so every use holds s_lock.
 *
 * Status inputs (BQ25185 STAT1/2, Qi, USB VBUS) go into the same queue as GPI events:
 * the chip then reports both edges (SCPS215G 8.3.1.2; its plain GPI interrupt fires on
 * one edge only, 8.6.2.14). Their debounce is off so their levels read true at any time
 * (keys_tca8418_inputs). A change is told to the functions given to keys_tca8418_on_status().
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/keys_tca8418.h"

#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"
#include "tca8418.h"

#define TAG "keypad"

#define KEYPAD_STACK 1536 /* bytes */

/* A status line: level readable at any time, both edges into the event queue. */
#define KEYPAD_STATUS_IN (TCA8418_IN_NODEBOUNCE | TCA8418_IN_EVENT)

static int bus_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                    size_t nrx)
{
    (void)ctx;
    return port_i2c(addr, tx, ntx, rx, nrx);
}

static const tca8418_bus_t s_bus = {NULL, bus_xfer};
static tca8418_t s_dev = {.bus = &s_bus, .addr = I2C_ADDR_TCA8418};
static bool s_present;
static port_lock_t s_lock;
static port_sem_t s_irq;
static void (*s_status[KEYS_TCA8418_LISTENERS])(void);

/* The key code for a chip key number, from KEYPAD_MAP; KEY_NONE if not fitted. */
static evt_key_t key_code(uint8_t key)
{
#define MAP_ONE(r, c, code)            \
    if (key == tca8418_key((r), (c))) { \
        return (code);                  \
    }
    KEYPAD_MAP(MAP_ONE)
#undef MAP_ONE
    return KEY_NONE;
}

static void lock(void)
{
    port_lock(s_lock);
}

static void unlock(void)
{
    port_unlock(s_lock);
}

static void int_irq(int pin)
{
    (void)pin;
    port_sem_give(s_irq);
}

static void handle_events(void)
{
    uint8_t ev[TCA8418_FIFO];
    bool overflow = false;
    lock();
    int n = tca8418_events(&s_dev, ev, TCA8418_FIFO, &overflow);
    unlock();
    if (n < 0) {
        LOG_W(TAG, "reading the key queue failed (%d)", n);
        port_sleep_ms(50); /* do not spin on a bus fault */
        return;
    }
    if (overflow) {
        LOG_W(TAG, "key queue overflowed; some presses were lost");
    }
    bool status = false;
    for (int i = 0; i < n; i++) {
        uint8_t key = tca8418_ev_key(ev[i]);
        if (tca8418_key_gpi_pin(key) >= 0) {
            status = true; /* a status line changed (the only GPIs with events) */
            continue;
        }
        evt_key_t k = key_code(key);
        if (k != KEY_NONE) {
            evt_post_key(tca8418_ev_pressed(ev[i]) ? EVT_KEY_DOWN : EVT_KEY_UP, k);
        }
    }
    for (int i = 0; (status || overflow) && i < KEYS_TCA8418_LISTENERS && s_status[i]; i++) {
        s_status[i](); /* after an overflow, one may have been lost */
    }
}

static void keypad_task(void *arg)
{
    (void)arg;
    for (;;) {
        /* INT stays low while events are queued: a level interrupt, re-armed each time. */
        port_pin_watch_on(PIN_KEYPAD_INT, true);
        port_sem_take(s_irq, PORT_FOREVER);
        handle_events();
    }
}

static int configure(void)
{
    /* Key and status-line events pull INT low; a full queue keeps the newest events. */
    int e = tca8418_init(&s_dev, TCA8418_CFG_KE_IEN | TCA8418_CFG_OVR_FLOW_M |
                                     TCA8418_CFG_OVR_FLOW_IEN);
    if (!e) {
        e = tca8418_keypad(&s_dev, KEYPAD_ROWS, KEYPAD_COLS);
    }
    /* What the spare pins do is the board's business. */
    static const struct {
        int pin;
        keys_tca8418_use_t use;
    } spare[] = {TCA_SPARE_PINS};
    for (unsigned i = 0; !e && i < sizeof(spare) / sizeof(spare[0]); i++) {
        switch (spare[i].use) {
        case TCA_OUT_LOW:
            e = tca8418_gpio_output(&s_dev, spare[i].pin, false);
            break;
        case TCA_IN:
            e = tca8418_gpio_input(&s_dev, spare[i].pin, TCA8418_IN_NOPULL);
            break;
        case TCA_STATUS:
            e = tca8418_gpio_input(&s_dev, spare[i].pin, KEYPAD_STATUS_IN | TCA8418_IN_NOPULL);
            break;
        case TCA_STATUS_PULLUP:
            e = tca8418_gpio_input(&s_dev, spare[i].pin, KEYPAD_STATUS_IN);
            break;
        }
    }
    return e;
}

static drv_state_t start(void);
const drv_t drv_keys_tca8418 = {"buttons (TCA8418)", start};

static drv_state_t start(void)
{
    drv_note(&drv_keys_tca8418, "I2C 0x%02x, INT pin %d, %d x %d", I2C_ADDR_TCA8418,
             PIN_KEYPAD_INT, __builtin_popcount(KEYPAD_ROWS), __builtin_popcount(KEYPAD_COLS));
    if (!drv_i2c_there(I2C_ADDR_TCA8418)) {
        return DRV_MISSING;
    }
    int e = configure();
    if (e) {
        LOG_W(TAG, "TCA8418 set-up failed (%d); no buttons", e);
        return DRV_MISSING;
    }
    s_lock = port_lock_new();
    s_irq = port_sem_new();
    port_pin(PIN_KEYPAD_INT, PORT_PULLUP); /* open drain; a board pull-up can replace this */
    if (!s_lock || !s_irq || !port_pin_watch(PIN_KEYPAD_INT, PORT_IS_LOW | PORT_ONCE, int_irq) ||
        !port_task("keys", keypad_task, NULL, KEYPAD_STACK, PORT_PRIO_HIGH)) {
        LOG_E(TAG, "no room for the buttons' task");
        return DRV_MISSING;
    }
    s_present = true;
    drv_wake_line(PIN_KEYPAD_INT, false, false, NULL);
    return DRV_PRESENT;
}

void keys_tca8418_on_status(void (*fn)(void))
{
    for (int i = 0; i < KEYS_TCA8418_LISTENERS; i++) {
        if (!s_status[i] || s_status[i] == fn) {
            s_status[i] = fn;
            return;
        }
    }
    LOG_E(TAG, "no room for another status listener");
}

bool keys_tca8418_out(int pin, bool high)
{
    if (!s_present) {
        return false;
    }
    lock();
    int e = tca8418_gpio_write(&s_dev, pin, high);
    unlock();
    return e == TCA8418_OK;
}

bool keys_tca8418_status_events(int pin, bool on)
{
    if (!s_present) {
        return false;
    }
    lock();
    int e = tca8418_gpio_input(&s_dev, pin, on ? KEYPAD_STATUS_IN : TCA8418_IN_NODEBOUNCE);
    unlock();
    return e == TCA8418_OK;
}

bool keys_tca8418_inputs(uint32_t *levels)
{
    if (!s_present) {
        return false;
    }
    lock();
    int e = tca8418_gpio_read_all(&s_dev, levels);
    unlock();
    return e == TCA8418_OK;
}
