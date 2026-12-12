/*
 * no_parts.c — hal_part_* (hal.h) for a device without built-in parts of that kind: it
 * links this file instead of writing the functions (docs/porting.md).
 */
#include "hal.h"

int hal_part_count(void)
{
    return 0;
}
const hal_part_t *hal_part(int i)
{
    (void)i;
    return NULL;
}
void hal_part_power(int i, bool on)
{
    (void)i;
    (void)on;
}
bool hal_part_uart_open(int i, uint32_t baud)
{
    (void)i;
    (void)baud;
    return false;
}
void hal_part_uart_close(int i)
{
    (void)i;
}
int hal_part_uart_write(int i, const uint8_t *data, int len)
{
    (void)i;
    (void)data;
    (void)len;
    return 0;
}
int hal_part_uart_read(int i, uint8_t *buf, int cap)
{
    (void)i;
    (void)buf;
    (void)cap;
    return 0;
}
int hal_part_i2c(int i, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    (void)i;
    (void)addr;
    (void)tx;
    (void)ntx;
    (void)rx;
    (void)nrx;
    return -1;
}
