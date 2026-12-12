/*
 * parts_serial.c — hal_part_* (hal.h) for the parts in the device's list
 * (drivers/parts_serial.h). Any chip. While a part is off its UART pins float, so nothing
 * feeds it through them (CLAUDE.md §3 rule 5).
 *
 * pins.h: nothing. The pins are in the device's device.c (devices/template/device.c).
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/parts_serial.h"

#include "drivers/drv.h"
#include "os/evt.h"
#include "port.h"

#define MAX 4
#define BUF 1024

static struct {
    bool on;
    port_uart_t uart;
} s_part[MAX];

/* In plain RAM: interrupts fill them. */
static uint8_t s_rx[MAX][BUF], s_tx[MAX][256];

static const serial_part_t *get(int i)
{
    return i >= 0 && i < device_serial_part_count && i < MAX ? &device_serial_parts[i] : NULL;
}

static void arrived(void *ctx, int waiting)
{
    (void)waiting;
    evt_post_ctl(EVT_PART, HAL_EXP_EV_UART, (int)(intptr_t)ctx);
}

static void pin_fell(int pin)
{
    for (int i = 0; get(i); i++) {
        if (get(i)->irq == pin && s_part[i].on) {
            evt_post_ctl(EVT_PART, HAL_EXP_EV_INT, i);
        }
    }
}

static drv_state_t start(void);
const drv_t drv_parts_serial = {"built-in parts", start};

static drv_state_t start(void)
{
    for (int i = 0; get(i); i++) {
        const serial_part_t *p = get(i);
        if (p->pwr != NO_PIN) {
            port_pin(p->pwr, PORT_LOW);
        }
        if (p->part.baud) {
            port_pin(p->tx, PORT_FLOAT);
            port_pin(p->rx, PORT_FLOAT);
            s_part[i].uart = (port_uart_t){.unit = p->unit,
                                           .tx = p->tx,
                                           .rx = p->rx,
                                           .txbuf = s_tx[i],
                                           .rxbuf = s_rx[i],
                                           .txsize = sizeof(s_tx[i]),
                                           .rxsize = sizeof(s_rx[i]),
                                           .arrived = arrived,
                                           .ctx = (void *)(intptr_t)i};
        }
        if (p->irq != NO_PIN) {
            port_pin(p->irq, PORT_PULLUP);
            port_pin_watch(p->irq, PORT_FALLS, pin_fell);
        }
    }
    drv_note(&drv_parts_serial, "%d: %s%s", device_serial_part_count,
             get(0) ? get(0)->part.name : "none", get(1) ? "..." : "");
    return DRV_UNSEEN;
}

int hal_part_count(void)
{
    return device_serial_part_count < MAX ? device_serial_part_count : MAX;
}

const hal_part_t *hal_part(int i)
{
    const serial_part_t *p = get(i);
    return p ? &p->part : NULL;
}

void hal_part_power(int i, bool on)
{
    const serial_part_t *p = get(i);
    if (!p || on == s_part[i].on) {
        return;
    }
    if (!on) {
        hal_part_uart_close(i);
    }
    if (p->irq != NO_PIN) {
        port_pin_watch_on(p->irq, on);
    }
    if (p->pwr != NO_PIN) {
        port_pin_set(p->pwr, on);
    }
    s_part[i].on = on;
    if (on && p->settle_ms > 0) {
        port_sleep_ms((unsigned)p->settle_ms);
    }
}

bool hal_part_uart_open(int i, uint32_t baud)
{
    const serial_part_t *p = get(i);
    return p && p->part.baud && s_part[i].on && port_uart_open(&s_part[i].uart, baud);
}

void hal_part_uart_close(int i)
{
    if (get(i)) {
        port_uart_close(&s_part[i].uart);
    }
}

int hal_part_uart_write(int i, const uint8_t *data, int len)
{
    return get(i) ? port_uart_write(&s_part[i].uart, data, len) : 0;
}

int hal_part_uart_read(int i, uint8_t *buf, int cap)
{
    return get(i) ? port_uart_read(&s_part[i].uart, buf, cap) : 0;
}

int hal_part_i2c(int i, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!get(i) || !s_part[i].on || ntx < 0 || nrx < 0) {
        return -1;
    }
    return port_i2c(addr, tx, (size_t)ntx, rx, (size_t)nrx);
}
