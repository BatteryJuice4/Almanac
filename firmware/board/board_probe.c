/*
 * board_probe.c — find out which peripherals are attached.
 *
 * On a bare Pico Plus 2 W everything but the PSRAM is missing; that is expected and must
 * not stop boot.
 * I2C pins get internal pull-ups only while probing, then return to high-Z (power rule 5).
 */
#include <stdio.h>

#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#include "board.h"
#include "hal.h"
#include "pins.h"

#define TAG "probe"

#define I2C_INST (PIN_I2C_INST ? i2c1 : i2c0)

static board_dev_t s_devs[] = {
    {"display (JDI LPM027M128C)", BOARD_DEV_UNDETECTABLE, "write-only SPI; driver in Phase 1"},
    {"touch (TSC2007)", BOARD_DEV_MISSING, "I2C 0x48"},
    {"keypad (TCA8418)", BOARD_DEV_MISSING, "I2C 0x34"},
    {"RTC (RV-3032-C7)", BOARD_DEV_MISSING, "I2C 0x51; time counts from boot"},
    {"expansion ID EEPROM", BOARD_DEV_MISSING, "I2C 0x50"},
    {"PSRAM (APS6404L)", BOARD_DEV_MISSING, "no ID at boot; apps and USB drive off"},
    {"microSD", BOARD_DEV_MISSING, "driver in Phase 4"},
    {"battery divider", BOARD_DEV_MISSING, "not read"},
    {"NFC (ST25R3916B)", BOARD_DEV_MISSING, "spi1; NFC app says there is no chip"},
    {"IrDA (TFDU4101)", BOARD_DEV_MISSING, "no carrier board: not set up"},
};
#define DEV_COUNT ((int)(sizeof(s_devs) / sizeof(s_devs[0])))

enum {
    DEV_DISPLAY,
    DEV_TOUCH,
    DEV_KEYPAD,
    DEV_RTC,
    DEV_EEPROM,
    DEV_PSRAM,
    DEV_SD,
    DEV_BATT,
    DEV_NFC,
    DEV_IRDA
};

const char *board_dev_status_name(board_dev_status_t s)
{
    switch (s) {
    case BOARD_DEV_PRESENT:
        return "present";
    case BOARD_DEV_MISSING:
        return "MISSING";
    case BOARD_DEV_UNDETECTABLE:
        return "not detectable";
    case BOARD_DEV_NOT_FITTED:
        return "not fitted";
    }
    return "?";
}

static bool i2c_probe(uint8_t addr)
{
    uint8_t b;
    /* A 1-byte read either ACKs (device present) or NACKs / times out. */
    return i2c_read_timeout_us(I2C_INST, addr, &b, 1, false, 2000) >= 0;
}

static void probe_i2c(void)
{
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_I2C_SDA);
    gpio_pull_up(PIN_I2C_SCL);
    sleep_us(50);

    /* With nothing attached the pull-ups hold both lines high. A line stuck low means a
     * wiring fault or a device holding the bus; skip probing then. */
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_SIO);
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_SIO);
    gpio_set_dir(PIN_I2C_SDA, GPIO_IN);
    gpio_set_dir(PIN_I2C_SCL, GPIO_IN);
    bool bus_ok = gpio_get(PIN_I2C_SDA) && gpio_get(PIN_I2C_SCL);

    if (bus_ok) {
        i2c_init(I2C_INST, I2C_BAUD_HZ);
        gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
        gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
        static const struct {
            int dev;
            uint8_t addr;
        } map[] = {
            {DEV_TOUCH, I2C_ADDR_TSC2007},
            {DEV_KEYPAD, I2C_ADDR_TCA8418},
            {DEV_RTC, I2C_ADDR_RV3032},
            {DEV_EEPROM, I2C_ADDR_ID_EEPROM},
        };
        for (unsigned i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
            s_devs[map[i].dev].status =
                i2c_probe(map[i].addr) ? BOARD_DEV_PRESENT : BOARD_DEV_MISSING;
        }
        i2c_deinit(I2C_INST);
    } else {
        LOG_W(TAG, "I2C bus (SDA=GP%d SCL=GP%d) held low; skipping I2C probe", PIN_I2C_SDA,
              PIN_I2C_SCL);
    }

    /* Back to high-Z with no pulls until a driver claims the bus. */
    gpio_deinit(PIN_I2C_SDA);
    gpio_deinit(PIN_I2C_SCL);
    gpio_disable_pulls(PIN_I2C_SDA);
    gpio_disable_pulls(PIN_I2C_SCL);
}

int board_probe_all(void)
{
    probe_i2c();
    /* The SDK read the chip's ID during boot (hardware_psram). */
    if (board_psram_ok()) {
        static char note[32];
        snprintf(note, sizeof(note), "%u MB, CS GP%d", (unsigned)(board_psram_size() >> 20),
                 PICO_PSRAM_CS_PIN);
        s_devs[DEV_PSRAM].status = BOARD_DEV_PRESENT;
        s_devs[DEV_PSRAM].note = note;
    }

    if (s_devs[DEV_RTC].status == BOARD_DEV_PRESENT && !rtc_pico_init()) {
        s_devs[DEV_RTC].status = BOARD_DEV_MISSING;
        s_devs[DEV_RTC].note = "answered the probe, then failed; time counts from boot";
    } else if (s_devs[DEV_RTC].status == BOARD_DEV_PRESENT) {
        s_devs[DEV_RTC].note = "I2C 0x51; CLKOUT 1 Hz for the display";
    }

    if (s_devs[DEV_TOUCH].status == BOARD_DEV_PRESENT && !touch_pico_init()) {
        s_devs[DEV_TOUCH].status = BOARD_DEV_MISSING;
        s_devs[DEV_TOUCH].note = "answered the probe, then failed";
    } else if (s_devs[DEV_TOUCH].status == BOARD_DEV_PRESENT) {
        s_devs[DEV_TOUCH].note = "I2C 0x48; PENIRQ GP38";
    }

    if (s_devs[DEV_KEYPAD].status == BOARD_DEV_PRESENT && !keypad_pico_init()) {
        s_devs[DEV_KEYPAD].status = BOARD_DEV_MISSING;
        s_devs[DEV_KEYPAD].note = "answered the probe, then failed";
    } else if (s_devs[DEV_KEYPAD].status == BOARD_DEV_PRESENT) {
        s_devs[DEV_KEYPAD].note = "I2C 0x34; 4 x 4 matrix, INT GP39";
    }

    bool carrier = s_devs[DEV_KEYPAD].status == BOARD_DEV_PRESENT;
    if (power_pico_init(carrier)) {
        s_devs[DEV_BATT].status = BOARD_DEV_UNDETECTABLE;
        s_devs[DEV_BATT].note = "GP40, sense GP42; no reading yet";
    } else {
        s_devs[DEV_BATT].note = "no carrier board (TCA8418): not read";
    }
    light_pico_init(carrier); /* PWM always; the wheel only with the carrier */
    if (irda_pico_init(carrier)) { /* nothing to ask it: it has no ID */
        s_devs[DEV_IRDA].status = BOARD_DEV_UNDETECTABLE;
        s_devs[DEV_IRDA].note = "GP32-34 on PIO; cannot be probed";
    } else if (carrier) {
        s_devs[DEV_IRDA].note = "no free PIO state machine: off";
    }

    if (nfc_pico_probe()) {
        s_devs[DEV_NFC].status = BOARD_DEV_PRESENT;
        s_devs[DEV_NFC].note = "spi1, IRQ GP7, power GP8";
    }

    int missing = 0;
    for (int i = 0; i < DEV_COUNT; i++) {
        const board_dev_t *d = &s_devs[i];
        if (d->status == BOARD_DEV_MISSING) {
            missing++;
            LOG_W(TAG, "%-26s %-15s (%s)", d->name, board_dev_status_name(d->status), d->note);
        } else {
            LOG_I(TAG, "%-26s %-15s (%s)", d->name, board_dev_status_name(d->status), d->note);
        }
    }
    return missing;
}

void board_probe_battery(int mv)
{
    static char note[40];
    if (mv < 0) {
        s_devs[DEV_BATT].status = BOARD_DEV_MISSING;
        s_devs[DEV_BATT].note = "GP40: no plausible reading";
        return;
    }
    snprintf(note, sizeof(note), "GP40, sense GP42; %d mV", mv);
    s_devs[DEV_BATT].status = BOARD_DEV_PRESENT;
    s_devs[DEV_BATT].note = note;
}

int board_probe_results(const board_dev_t **out)
{
    *out = s_devs;
    return DEV_COUNT;
}
