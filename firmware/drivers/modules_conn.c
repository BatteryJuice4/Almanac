/*
 * modules_conn.c — the expansion connector (hal.h, docs/expansion.md). Any chip.
 *
 * pins.h:
 *   PIN_EXP_DET         in    !TCA_EXP_DET  grounded by a module (pulled up here)
 *   TCA_EXP_DET         tca?                or on a TCA8418 spare pin, listed in TCA_SPARE_PINS as
 *                                           TCA_STATUS_PULLUP
 *   PIN_EXP_INT         wake  !TCA_EXP_INT  the module's interrupt, active low (pulled up here)
 *   TCA_EXP_INT         tca?                or on a TCA8418 spare pin, listed in TCA_SPARE_PINS as
 *                                           TCA_STATUS_PULLUP: it then wakes through the keypad's INT
 *   PIN_EXP_CS          out                 the module's SPI chip select, active low
 *   PIN_EXP_UART_INST   uart  =0            which of the chip's UARTs
 *   PIN_EXP_UART_TX     uart.tx
 *   PIN_EXP_UART_RX     uart.rx
 *   I2C_ADDR_ID_EEPROM  i2c   =0x50         the module's ID memory
 *   EXP_POWER(on)       value               switches EXP_3V3; false: it could not
 *
 * The ID EEPROM and the module's I2C chips are on the device's own bus. With EXP_3V3 off
 * the UART and CS pins float with no pulls, so nothing feeds a module through them
 * (CLAUDE.md §3).
 *
 * UNTESTED ON HARDWARE (no module or carrier board yet).
 */
#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"
#if defined(TCA_EXP_INT) || defined(TCA_EXP_DET)
#define EXP_ON_TCA 1
#include "drivers/keys_tca8418.h"
#endif

#define TAG       "exp"
#define SETTLE_MS 10 /* EXP_3V3 rise and the EEPROM's power-up */

static bool s_powered, s_hooked;
static uint8_t s_rx[HAL_EXP_UART_RX], s_tx[1024];

static void arrived(void *ctx, int waiting)
{
    (void)ctx;
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_UART, waiting);
}

static port_uart_t s_uart = {.unit = PIN_EXP_UART_INST,
                             .tx = PIN_EXP_UART_TX,
                             .rx = PIN_EXP_UART_RX,
                             .txbuf = s_tx,
                             .rxbuf = s_rx,
                             .txsize = sizeof(s_tx),
                             .rxsize = sizeof(s_rx),
                             .arrived = arrived};

#if defined(PIN_EXP_DET) || defined(PIN_EXP_INT)
static void pin_changed(int pin)
{
#ifdef PIN_EXP_DET
    if (pin == PIN_EXP_DET) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, !port_pin_get(PIN_EXP_DET));
        return;
    }
#endif
    (void)pin;
    if (s_powered) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_INT, 0);
    }
}
#endif

#ifdef EXP_ON_TCA
/* From the buttons' task when a TCA8418 status pin changed: INT falling is the module's call,
 * DET changing a module put in or taken out. */
static void tca_changed(void)
{
    uint32_t lv;
    if (!keys_tca8418_inputs(&lv)) {
        return;
    }
#ifdef TCA_EXP_INT
    static bool int_low;
    bool low = !(lv >> TCA_EXP_INT & 1u);
    if (low && !int_low && s_powered) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_INT, 0);
    }
    int_low = low;
#endif
#ifdef TCA_EXP_DET
    static int was_in = -1;
    int in = !(lv >> TCA_EXP_DET & 1u);
    if (was_in >= 0 && in != was_in) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, in);
    }
    was_in = in;
#endif
}
#endif

static void hook_pins(void)
{
    if (s_hooked) {
        return;
    }
    s_hooked = true;
#ifdef PIN_EXP_DET
    port_pin(PIN_EXP_DET, PORT_PULLUP);
#endif
#ifdef PIN_EXP_INT
    port_pin(PIN_EXP_INT, PORT_PULLUP);
#endif
    port_pin(PIN_EXP_UART_TX, PORT_FLOAT);
    port_pin(PIN_EXP_UART_RX, PORT_FLOAT);
    port_pin(PIN_EXP_CS, PORT_FLOAT);
#ifdef PIN_EXP_DET
    port_pin_watch(PIN_EXP_DET, PORT_FALLS | PORT_RISES, pin_changed);
    port_pin_watch_on(PIN_EXP_DET, true);
#endif
#ifdef PIN_EXP_INT
    port_pin_watch(PIN_EXP_INT, PORT_FALLS, pin_changed);
    port_pin_watch_on(PIN_EXP_INT, true);
#endif
#ifdef EXP_ON_TCA
    keys_tca8418_on_status(tca_changed); /* lines on the TCA8418 (pulled up there) */
    tca_changed();                       /* the levels now, to tell changes from */
#endif
}

static drv_state_t start(void);
const drv_t drv_modules_conn = {"module connector", start};

static drv_state_t start(void)
{
    hook_pins();
    port_spin_us(50); /* the pull-ups settle */
#ifdef PIN_EXP_INT
    drv_wake_line(PIN_EXP_INT, false, false, hal_exp_present);
#endif
    drv_note(&drv_modules_conn, "%s", hal_exp_present() ? "a module is in" : "empty");
    return DRV_PRESENT;
}

bool hal_exp_present(void)
{
    hook_pins();
#ifdef PIN_EXP_DET
    return !port_pin_get(PIN_EXP_DET);
#else
    uint32_t lv;
    return keys_tca8418_inputs(&lv) && !(lv >> TCA_EXP_DET & 1u); /* false before the TCA8418 starts */
#endif
}

void hal_exp_power(bool on)
{
    hook_pins();
    if (!on) {
        hal_exp_uart_close();
        port_pin(PIN_EXP_CS, PORT_FLOAT);
    }
    if (on == s_powered) {
        return;
    }
    if (!EXP_POWER(on) && on) {
        LOG_W(TAG, "EXP_3V3 cannot be switched");
    }
    s_powered = on;
    if (on) {
        port_sleep_ms(SETTLE_MS);
        port_pin(PIN_EXP_CS, PORT_HIGH); /* SPI deselected while the module is up */
    }
}

int hal_exp_read_id(uint8_t *buf, int len)
{
    if (!s_powered) {
        return -1;
    }
    uint8_t addr = 0;
    int n = len < HAL_EXP_ID_SIZE ? len : HAL_EXP_ID_SIZE;
    return port_i2c(I2C_ADDR_ID_EEPROM, &addr, 1, buf, (size_t)n) == 0 ? n : -1;
}

int hal_exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!s_powered || ntx < 0 || nrx < 0) {
        return -1;
    }
    return port_i2c(addr, tx, (size_t)ntx, rx, (size_t)nrx) == 0 ? 0 : -1;
}

bool hal_exp_i2c_own(uint8_t addr)
{
    return drv_i2c_own(addr);
}

bool hal_exp_uart_open(uint32_t baud)
{
    return s_powered && port_uart_open(&s_uart, baud);
}

void hal_exp_uart_close(void)
{
    port_uart_close(&s_uart);
}

int hal_exp_uart_write(const uint8_t *data, int len)
{
    return port_uart_write(&s_uart, data, len);
}

int hal_exp_uart_read(uint8_t *buf, int cap)
{
    return port_uart_read(&s_uart, buf, cap);
}
