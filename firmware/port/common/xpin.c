/*
 * xpin.c — see xpin.h. The expander is a TI TCA6408A (Rev 0's power switches; SCPS192, section
 * 8.6: input 0x00, output 0x01, polarity 0x02, configuration 0x03, 1 = input). NXP's PCA9554
 * and TI's TCA9554 have the same four registers, so either works at its own address.
 * pins.h: XPIN_I2C_ADDR (none: every expander pin is ignored, reads low).
 *
 * The chip starts with every pin an input (configuration 0xFF); the board's pull resistors
 * hold the rails off until a pin is set. Its outputs have no pull-ups or pull-downs of their
 * own: PORT_PULLUP and PORT_PULLDOWN make the pin an input like PORT_FLOAT. Not from an
 * interrupt (I2C). UNTESTED ON HARDWARE.
 */
#include "xpin.h"

#include <stdint.h>

#include "pins.h"

#ifdef XPIN_I2C_ADDR

#define REG_INPUT  0x00
#define REG_OUTPUT 0x01
#define REG_CONFIG 0x03

static port_lock_t s_lock;
static uint8_t s_out = 0xFF; /* the chip's power-on values (Tables 8-6, 8-8) */
static uint8_t s_cfg = 0xFF;
static bool s_there;

static bool put(uint8_t reg, uint8_t v)
{
    uint8_t tx[2] = {reg, v};
    return port_i2c(XPIN_I2C_ADDR, tx, sizeof tx, NULL, 0) == 0;
}

static void lock(void)
{
    if (!s_lock) {
        s_lock = port_lock_new(); /* the first use is at the start, before any other task */
    }
    port_lock(s_lock);
}

void xpin_mode(int n, port_pin_mode_t mode)
{
    if (n < 0 || n > 7) {
        return;
    }
    uint8_t bit = (uint8_t)(1u << n);
    lock();
    if (mode == PORT_LOW || mode == PORT_HIGH) {
        s_out = mode == PORT_HIGH ? (uint8_t)(s_out | bit) : (uint8_t)(s_out & ~bit);
        s_cfg &= (uint8_t)~bit;
        /* The level first, so the pin never glitches (as port_pin does). */
        s_there = put(REG_OUTPUT, s_out) && put(REG_CONFIG, s_cfg);
    } else {
        s_cfg |= bit;
        s_there = put(REG_CONFIG, s_cfg);
    }
    port_unlock(s_lock);
}

void xpin_set(int n, bool high)
{
    if (n < 0 || n > 7) {
        return;
    }
    uint8_t bit = (uint8_t)(1u << n);
    lock();
    s_out = high ? (uint8_t)(s_out | bit) : (uint8_t)(s_out & ~bit);
    s_there = put(REG_OUTPUT, s_out);
    port_unlock(s_lock);
}

bool xpin_get(int n)
{
    if (n < 0 || n > 7) {
        return false;
    }
    uint8_t bit = (uint8_t)(1u << n);
    if (!(s_cfg & bit)) {
        return (s_out & bit) != 0;
    }
    uint8_t reg = REG_INPUT, v = 0;
    lock();
    s_there = port_i2c(XPIN_I2C_ADDR, &reg, 1, &v, 1) == 0;
    port_unlock(s_lock);
    return (v & bit) != 0;
}

bool xpin_there(void)
{
    return s_there || port_i2c_there(XPIN_I2C_ADDR);
}

#else /* no expander on this device */

void xpin_mode(int n, port_pin_mode_t mode)
{
    (void)n;
    (void)mode;
}

void xpin_set(int n, bool high)
{
    (void)n;
    (void)high;
}

bool xpin_get(int n)
{
    (void)n;
    return false;
}

bool xpin_there(void)
{
    return false;
}

#endif
