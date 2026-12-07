/*
 * mlx_i2c.c — the I2C functions Melexis's library calls (MLX90640_I2C_Driver.h), on the
 * RP2350's I2C. The sensor's registers and RAM are 16-bit words at 16-bit addresses, both
 * sent most significant byte first (MLX90640 datasheet §8.1). Untested on hardware.
 */
#include <stdint.h> /* before Melexis's headers, which need it */

#include "MLX90640_I2C_Driver.h"

#include "board.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#define CHUNK 128 /* words read per transfer: 256 bytes in a buffer on the stack */

void MLX90640_I2CInit(void)
{
    i2c_init(MLX_I2C, MLX_I2C_HZ);
    gpio_set_function(MLX_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(MLX_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(MLX_SDA_PIN); /* the board has its own 2.2k; these only help a bare one */
    gpio_pull_up(MLX_SCL_PIN);
}

int MLX90640_I2CGeneralReset(void)
{
    uint8_t cmd = 0x06; /* the general call reset */
    return i2c_write_blocking(MLX_I2C, 0x00, &cmd, 1, false) == 1 ? 0 : -1;
}

int MLX90640_I2CRead(uint8_t addr, uint16_t start, uint16_t n, uint16_t *data)
{
    uint8_t buf[2 * CHUNK];
    while (n > 0) {
        uint16_t k = n < CHUNK ? n : CHUNK;
        uint8_t a[2] = {(uint8_t)(start >> 8), (uint8_t)start};
        if (i2c_write_blocking(MLX_I2C, addr, a, 2, true) != 2 ||
            i2c_read_blocking(MLX_I2C, addr, buf, 2 * k, false) != 2 * k) {
            return -1;
        }
        for (int i = 0; i < k; i++) {
            data[i] = (uint16_t)(buf[2 * i] << 8 | buf[2 * i + 1]);
        }
        data += k;
        start += k;
        n -= k;
    }
    return 0;
}

int MLX90640_I2CWrite(uint8_t addr, uint16_t reg, uint16_t value)
{
    uint8_t b[4] = {(uint8_t)(reg >> 8), (uint8_t)reg, (uint8_t)(value >> 8), (uint8_t)value};
    if (i2c_write_blocking(MLX_I2C, addr, b, 4, false) != 4) {
        return -1;
    }
    uint16_t check; /* the library expects a write to be read back (-2 if it differs) */
    if (MLX90640_I2CRead(addr, reg, 1, &check) != 0) {
        return -1;
    }
    return check == value ? 0 : -2;
}

void MLX90640_I2CFreqSet(int khz)
{
    i2c_set_baudrate(MLX_I2C, (unsigned)khz * 1000u);
}
