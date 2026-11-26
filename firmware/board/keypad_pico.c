/*
 * keypad_pico.c — Rev 0's TCA8418 (third_party/tca8418-driver) on the main I2C bus: the
 * button matrix, the expansion connector's power switch and spare line, and the charger
 * and Qi status inputs (pins.h: KEYPAD_*, TCA_*). INT on PIN_KEYPAD_INT.
 *
 * Buttons: the chip scans and debounces the 4 x 4 matrix itself and queues presses and
 * releases; a task sleeps on INT (low while anything is queued), empties the queue and
 * posts EVT_KEY_DOWN / EVT_KEY_UP for the positions listed in KEYPAD_MAP. Unlisted
 * positions (not fitted, or not yet given a job) are ignored. Nothing runs while no
 * button is touched (§3 rules 1 and 6).
 *
 * The chip is shared by this task and others (exp_pico.c switches EXP_3V3), and the
 * driver's GPIO calls are read-modify-write, so every use holds s_lock.
 *
 * Status inputs (BQ25185 STAT1/2, Qi, USB VBUS) go into the same queue as GPI events:
 * the chip then reports both edges (SCPS215G 8.3.1.2; its plain GPI interrupt fires on
 * one edge only, 8.6.2.14). Their debounce is off so their levels read true at any time
 * (board_tca_inputs). A change wakes board/power_pico.c, which decodes them.
 *
 * UNTESTED ON HARDWARE.
 */
#include "FreeRTOS.h"
#include "board.h"
#include "hal.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "os/evt.h"
#include "pins.h"
#include "semphr.h"
#include "task.h"
#include "tca8418.h"

#define TAG "keypad"

#define KEYPAD_STACK 384 /* words */
#define KEYPAD_PRIO  (tskIDLE_PRIORITY + 3)

/* A status line: level readable at any time, both edges into the event queue. */
#define KEYPAD_STATUS_IN (TCA8418_IN_NODEBOUNCE | TCA8418_IN_EVENT)

static int bus_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                    size_t nrx)
{
    (void)ctx;
    return board_i2c_xfer(addr, tx, ntx, rx, nrx);
}

static const tca8418_bus_t s_bus = {NULL, bus_xfer};
static tca8418_t s_dev = {.bus = &s_bus, .addr = I2C_ADDR_TCA8418};
static bool s_present;
static SemaphoreHandle_t s_lock, s_irq;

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
    if (s_lock && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreGive(s_lock);
    }
}

static void irq_handler(void)
{
    if (gpio_get_irq_event_mask(PIN_KEYPAD_INT) & GPIO_IRQ_LEVEL_LOW) {
        gpio_set_irq_enabled(PIN_KEYPAD_INT, GPIO_IRQ_LEVEL_LOW, false); /* the task reads */
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR(s_irq, &woken);
        portYIELD_FROM_ISR(woken);
    }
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
        vTaskDelay(pdMS_TO_TICKS(50)); /* do not spin on a bus fault */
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
    if (status || overflow) {
        power_pico_inputs_changed(); /* after an overflow, one may have been lost */
    }
}

static void keypad_task(void *arg)
{
    (void)arg;
    for (;;) {
        /* INT stays low while events are queued: a level interrupt, re-armed each time. */
        gpio_set_irq_enabled(PIN_KEYPAD_INT, GPIO_IRQ_LEVEL_LOW, true);
        xSemaphoreTake(s_irq, portMAX_DELAY);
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
    /* EXP_3V3 off at start; the spare line floats with the module unpowered (no pull-up
     * feeding it, §3 rule 5). */
    if (!e) {
        e = tca8418_gpio_output(&s_dev, TCA_EXP_PWR_EN, false);
    }
    if (!e) {
        e = tca8418_gpio_input(&s_dev, TCA_EXP_GPIO, TCA8418_IN_NOPULL);
    }
    /* BQ25185 STAT1/2 are open drain: pull-ups on (they sit low only on outside power;
     * the ~105 kΩ internal pull-up is inside the 1 µA leakage budget, SLUSF65B 5.5). The
     * Qi receiver's status and the VBUS divider are driven: no pull-up. PROVISIONAL until
     * the parts' pins are in the schematic. */
    if (!e) {
        e = tca8418_gpio_input(&s_dev, TCA_CHG_STAT1, KEYPAD_STATUS_IN);
    }
    if (!e) {
        e = tca8418_gpio_input(&s_dev, TCA_CHG_STAT2, KEYPAD_STATUS_IN);
    }
    if (!e) {
        e = tca8418_gpio_input(&s_dev, TCA_QI_STAT, KEYPAD_STATUS_IN | TCA8418_IN_NOPULL);
    }
    if (!e) {
        e = tca8418_gpio_input(&s_dev, TCA_VBUS_DET, KEYPAD_STATUS_IN | TCA8418_IN_NOPULL);
    }
    return e;
}

bool keypad_pico_init(void)
{
    int e = configure();
    if (e) {
        LOG_W(TAG, "TCA8418 set-up failed (%d); no buttons", e);
        return false;
    }
    s_lock = xSemaphoreCreateMutex();
    s_irq = xSemaphoreCreateBinary();
    gpio_init(PIN_KEYPAD_INT);
    gpio_set_dir(PIN_KEYPAD_INT, GPIO_IN);
    gpio_pull_up(PIN_KEYPAD_INT); /* open drain; a board pull-up can replace this */
    gpio_add_raw_irq_handler_with_order_priority_masked64(
        1ull << PIN_KEYPAD_INT, irq_handler, GPIO_RAW_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(IO_IRQ_BANK0, true);
    if (!s_lock || !s_irq ||
        xTaskCreate(keypad_task, "keypad", KEYPAD_STACK, NULL, KEYPAD_PRIO, NULL) != pdPASS) {
        LOG_E(TAG, "no memory for the keypad task");
        return false;
    }
    s_present = true;
    LOG_I(TAG, "TCA8418 ready: %u x %u matrix", (unsigned)__builtin_popcount(KEYPAD_ROWS),
          (unsigned)__builtin_popcount(KEYPAD_COLS));
    return true;
}

bool board_tca_gpio_write(int pin, bool high)
{
    if (!s_present) {
        return false;
    }
    lock();
    int e = tca8418_gpio_write(&s_dev, pin, high);
    unlock();
    return e == TCA8418_OK;
}

bool board_tca_status_events(int pin, bool on)
{
    if (!s_present) {
        return false;
    }
    lock();
    int e = tca8418_gpio_input(&s_dev, pin, on ? KEYPAD_STATUS_IN : TCA8418_IN_NODEBOUNCE);
    unlock();
    return e == TCA8418_OK;
}

bool board_tca_inputs(uint32_t *levels)
{
    if (!s_present) {
        return false;
    }
    lock();
    int e = tca8418_gpio_read_all(&s_dev, levels);
    unlock();
    return e == TCA8418_OK;
}
