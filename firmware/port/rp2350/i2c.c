/*
 * i2c.c — the device's I2C bus, shared by the clock, touch, buttons and the module connector
 * (port_i2c, hal/port.h). Each transfer holds a lock, so parts in
 * different tasks do not interleave. Set up on first use; it relies on the board's
 * pull-ups (the always-on domain: the clock is never powered off).
 *
 * pins.h:
 *   PIN_I2C_INST      i2cbus  =0            which of the chip's I2C blocks
 *   PIN_I2C_SDA       i2c.sda
 *   PIN_I2C_SCL       i2c.scl
 *   I2C_BAUD_HZ       value   =100000
 *
 * UNTESTED ON HARDWARE.
 */
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hal.h"
#include "pins.h"
#include "port.h"
#include "rp2350.h"

#define I2C          (PIN_I2C_INST ? i2c1 : i2c0)
#define BYTE_US      200  /* timeout per byte at 100 kHz: 90 us on the wire, plus margin */
#define XFER_BASE_US 2000 /* plus a fixed margin per transfer (clock stretching) */

static port_lock_t s_lock;
static bool s_ready;

void i2c_lock_init(void)
{
    s_lock = port_lock_new();
}

static void bus_on(void)
{
    if (!s_ready) {
        i2c_init(I2C, I2C_BAUD_HZ);
        gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
        gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
        s_ready = true;
    }
}

int port_i2c(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    port_lock(s_lock);
    bus_on();
    int r = 0;
    if (ntx && i2c_write_timeout_us(I2C, addr, tx, ntx, nrx > 0,
                                    XFER_BASE_US + (uint)(ntx + 1) * BYTE_US) != (int)ntx) {
        r = -1;
    }
    if (!r && nrx &&
        i2c_read_timeout_us(I2C, addr, rx, nrx, false,
                            XFER_BASE_US + (uint)(nrx + 1) * BYTE_US) != (int)nrx) {
        r = -1;
    }
    port_unlock(s_lock);
    return r;
}

/* Looking for a part, perhaps on a bare board: the pins get their own pull-ups for the
 * moment, then go back to high impedance (CLAUDE.md §3 rule 5) if the bus was not in use. */
bool port_i2c_there(uint8_t addr)
{
    port_lock(s_lock);
    port_pin(PIN_I2C_SDA, PORT_PULLUP);
    port_pin(PIN_I2C_SCL, PORT_PULLUP);
    port_spin_us(50);
    /* With nothing attached the pull-ups hold both lines high. A line stuck low is a wiring
     * fault, or a part holding the bus. */
    bool there = false;
    if (port_pin_get(PIN_I2C_SDA) && port_pin_get(PIN_I2C_SCL)) {
        bool was = s_ready;
        s_ready = false;
        bus_on();
        uint8_t b; /* a 1-byte read is answered, or not */
        there = i2c_read_timeout_us(I2C, addr, &b, 1, false, 2000) >= 0;
        if (!there && !was) {
            i2c_deinit(I2C);
            s_ready = false;
        }
    } else {
        LOG_W("i2c", "the bus (SDA GP%d, SCL GP%d) is held low", PIN_I2C_SDA, PIN_I2C_SCL);
        s_ready = false;
    }
    if (!s_ready) {
        port_pin(PIN_I2C_SDA, PORT_FLOAT);
        port_pin(PIN_I2C_SCL, PORT_FLOAT);
    } else {
        gpio_disable_pulls(PIN_I2C_SDA); /* the board has its own */
        gpio_disable_pulls(PIN_I2C_SCL);
    }
    port_unlock(s_lock);
    return there;
}
