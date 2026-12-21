/*
 * modules_conn.c — the expansion connector (hal.h, docs/expansion.md). Any chip.
 *
 * pins.h:
 *   PIN_EXP_DET         in                  grounded by a module (pulled up here)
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
#ifdef TCA_EXP_INT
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

static void pin_changed(int pin)
{
    if (pin == PIN_EXP_DET) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, !port_pin_get(PIN_EXP_DET));
    } else if (s_powered) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_INT, 0);
    }
}

#ifdef TCA_EXP_INT
/* From the buttons' task when a TCA8418 status pin changed: INT falling is the module's call. */
static void tca_changed(void)
{
    static bool was_low;
    uint32_t lv;
    if (!keys_tca8418_inputs(&lv)) {
        return;
    }
    bool low = !(lv >> TCA_EXP_INT & 1u);
    if (low && !was_low && s_powered) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_INT, 0);
    }
    was_low = low;
}
#endif

static void hook_pins(void)
{
    if (s_hooked) {
        return;
    }
    s_hooked = true;
    port_pin(PIN_EXP_DET, PORT_PULLUP);
#ifdef PIN_EXP_INT
    port_pin(PIN_EXP_INT, PORT_PULLUP);
#endif
    port_pin(PIN_EXP_UART_TX, PORT_FLOAT);
    port_pin(PIN_EXP_UART_RX, PORT_FLOAT);
    port_pin(PIN_EXP_CS, PORT_FLOAT);
    port_pin_watch(PIN_EXP_DET, PORT_FALLS | PORT_RISES, pin_changed);
    port_pin_watch_on(PIN_EXP_DET, true);
#ifdef PIN_EXP_INT
    port_pin_watch(PIN_EXP_INT, PORT_FALLS, pin_changed);
    port_pin_watch_on(PIN_EXP_INT, true);
#else
    keys_tca8418_on_status(tca_changed); /* INT on the TCA8418 (pulled up there) */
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
    return !port_pin_get(PIN_EXP_DET);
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
