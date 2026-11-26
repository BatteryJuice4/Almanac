/*
 * i2c_pico.c — the main I2C bus (pins.h: PIN_I2C_*), shared by the RTC, touch, keypad
 * and the expansion module's ID EEPROM. Each transfer holds a mutex, so drivers in
 * different tasks do not interleave. The bus is set up on first use; it relies on the
 * board's pull-ups (the always-on domain: the RTC is never powered off).
 *
 * UNTESTED ON HARDWARE.
 */
#include "FreeRTOS.h"
#include "board.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pins.h"
#include "semphr.h"
#include "task.h"

#define I2C_INST     (PIN_I2C_INST ? i2c1 : i2c0)
#define BYTE_US      200   /* timeout per byte at 100 kHz: 90 us on the wire, plus margin */
#define XFER_BASE_US 2000  /* plus a fixed margin per transfer (clock stretching) */

static SemaphoreHandle_t s_lock;
static bool s_ready;

void board_i2c_setup(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex(); /* once, at boot (hal_pico_init) */
    }
}

static bool lock(void)
{
    if (!s_lock || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
        return false; /* single-threaded still: no lock needed */
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    return true;
}

int board_i2c_xfer(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    bool locked = lock();
    if (!s_ready) {
        i2c_init(I2C_INST, I2C_BAUD_HZ);
        gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
        gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
        s_ready = true;
    }
    int r = 0;
    if (ntx && i2c_write_timeout_us(I2C_INST, addr, tx, ntx, nrx > 0,
                                    XFER_BASE_US + (uint)(ntx + 1) * BYTE_US) != (int)ntx) {
        r = -1;
    }
    if (!r && nrx &&
        i2c_read_timeout_us(I2C_INST, addr, rx, nrx, false,
                            XFER_BASE_US + (uint)(nrx + 1) * BYTE_US) != (int)nrx) {
        r = -1;
    }
    if (locked) {
        xSemaphoreGive(s_lock);
    }
    return r;
}
