/*
 * i2c.c — the device's I2C bus on the ESP32-S3 (port_i2c, hal/port.h), shared by the clock,
 * touch, buttons and the module connector. Set up on first use; it relies on the board's
 * pull-ups.
 *
 * pins.h:
 *   PIN_I2C_INST      i2cbus  =0            which of the chip's I2C blocks
 *   PIN_I2C_SDA       i2c.sda
 *   PIN_I2C_SCL       i2c.scl
 *   I2C_BAUD_HZ       value   =100000
 *
 * UNTESTED ON HARDWARE.
 */
#include "driver/i2c_master.h"
#include "hal.h"
#include "pins.h"
#include "port.h"
#include "port_s3.h"

#define TAG "i2c"

/* ESP-IDF wants a handle for each address. A module may have any, so they are made when
 * first asked for, and the oldest goes when there are too many. */
#define DEVS 12

static port_lock_t s_lock;
static i2c_master_bus_handle_t s_bus;
static struct {
    uint8_t addr;
    i2c_master_dev_handle_t dev;
} s_dev[DEVS];
static unsigned s_next;

void i2c_lock_init(void)
{
    s_lock = port_lock_new();
}

static bool bus_on(void)
{
    if (!s_bus) {
        i2c_master_bus_config_t c = {.i2c_port = PIN_I2C_INST, .sda_io_num = PIN_I2C_SDA,
                                     .scl_io_num = PIN_I2C_SCL, .clk_source = I2C_CLK_SRC_DEFAULT,
                                     .glitch_ignore_cnt = 7};
        if (i2c_new_master_bus(&c, &s_bus) != ESP_OK) {
            s_bus = NULL;
        }
    }
    return s_bus != NULL;
}

static i2c_master_dev_handle_t dev_of(uint8_t addr)
{
    for (unsigned i = 0; i < DEVS; i++) {
        if (s_dev[i].dev && s_dev[i].addr == addr) {
            return s_dev[i].dev;
        }
    }
    unsigned i = s_next++ % DEVS;
    if (s_dev[i].dev) {
        i2c_master_bus_rm_device(s_dev[i].dev);
        s_dev[i].dev = NULL;
    }
    i2c_device_config_t d = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr,
                             .scl_speed_hz = I2C_BAUD_HZ};
    if (i2c_master_bus_add_device(s_bus, &d, &s_dev[i].dev) != ESP_OK) {
        s_dev[i].dev = NULL;
    }
    s_dev[i].addr = addr;
    return s_dev[i].dev;
}

int port_i2c(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    port_lock(s_lock);
    esp_err_t e = ESP_FAIL;
    i2c_master_dev_handle_t d = bus_on() ? dev_of(addr) : NULL;
    int ms = 10 + (int)(ntx + nrx) / 5; /* 90 us a byte at 100 kHz, plus a margin */
    if (d && ntx && nrx) {
        e = i2c_master_transmit_receive(d, tx, ntx, rx, nrx, ms);
    } else if (d && ntx) {
        e = i2c_master_transmit(d, tx, ntx, ms);
    } else if (d && nrx) {
        e = i2c_master_receive(d, rx, nrx, ms);
    }
    port_unlock(s_lock);
    return e == ESP_OK ? 0 : -1;
}

bool port_i2c_there(uint8_t addr)
{
    port_lock(s_lock);
    bool there = false;
    if (!s_bus) {
        /* Perhaps a bare board: are the lines up, with a little help? */
        port_pin(PIN_I2C_SDA, PORT_PULLUP);
        port_pin(PIN_I2C_SCL, PORT_PULLUP);
        port_spin_us(50);
        if (port_pin_get(PIN_I2C_SDA) && port_pin_get(PIN_I2C_SCL) && bus_on()) {
            there = i2c_master_probe(s_bus, addr, 10) == ESP_OK;
            if (!there) { /* nobody yet: the pins go back to high impedance */
                i2c_del_master_bus(s_bus);
                s_bus = NULL;
            }
        } else {
            LOG_W(TAG, "the bus (SDA %d, SCL %d) is held low", PIN_I2C_SDA, PIN_I2C_SCL);
        }
        if (!s_bus) {
            port_pin(PIN_I2C_SDA, PORT_FLOAT);
            port_pin(PIN_I2C_SCL, PORT_FLOAT);
        }
    } else {
        there = i2c_master_probe(s_bus, addr, 10) == ESP_OK;
    }
    port_unlock(s_lock);
    return there;
}
