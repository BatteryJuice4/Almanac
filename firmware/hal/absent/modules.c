/* modules.c — hal_exp_* with no expansion connector (docs/porting.md): the device was built without
 * it. */
#include "hal.h"

bool hal_exp_present(void)
{
    return false;
}
void hal_exp_power(bool on)
{
    (void)on;
}
int hal_exp_read_id(uint8_t *buf, int len)
{
    (void)buf;
    (void)len;
    return -1;
}
bool hal_exp_uart_open(uint32_t baud)
{
    (void)baud;
    return false;
}
void hal_exp_uart_close(void) {}
int hal_exp_uart_write(const uint8_t *data, int len)
{
    (void)data;
    (void)len;
    return 0;
}
int hal_exp_uart_read(uint8_t *buf, int cap)
{
    (void)buf;
    (void)cap;
    return 0;
}
int hal_exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    (void)addr;
    (void)tx;
    (void)ntx;
    (void)rx;
    (void)nrx;
    return -1;
}

bool hal_exp_i2c_own(uint8_t addr)
{
    (void)addr;
    return false;
}
