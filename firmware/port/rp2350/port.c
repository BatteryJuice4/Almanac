/*
 * port.c — hal/port.h on the RP2350: time, tasks (FreeRTOS SMP), pins, SPI, UART, PWM, ADC,
 * flash and PSRAM. The I2C bus is i2c.c, the one-way display bus sout.c, turning off
 * pstate.c, the console console_rp2350.c and usb.c.
 *
 * Cores: what is started here (port_task) runs on core 0, with the OS and every pin's
 * interrupt. The radio's tasks put themselves on core 1 (radio_*.c). The GPIO block has
 * separate interrupt enables for each core, and gpio_set_irq_enabled() sets the calling
 * core's; so a pin is always watched through core 0's, whoever asks.
 *
 * UNTESTED ON HARDWARE.
 */
#include <string.h>

#include "FreeRTOS.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/regs/addressmap.h"
#include "hardware/spi.h"
#include "hardware/structs/iobank0.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "pico/flash.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#include "port.h"
#include "xpin.h"
#include "rp2350.h"
#include "semphr.h"
#include <stdio.h>

#include "task.h"
#include "timers.h"

#define CORE0 (1u << 0)
#define CORE1 (1u << 1)

static spin_lock_t *s_spin;

static bool running(void)
{
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

static bool in_isr(void)
{
    return __get_current_exception() != 0;
}

/* ---- Time ------------------------------------------------------------------------------ */

uint64_t port_time_us(void)
{
    return time_us_64();
}

void port_sleep_ms(unsigned ms)
{
    if (running()) {
        vTaskDelay(pdMS_TO_TICKS(ms) ? pdMS_TO_TICKS(ms) : 1);
    } else {
        busy_wait_ms(ms ? ms : 1);
    }
}

void port_spin_us(unsigned us)
{
    busy_wait_us_32(us);
}

/* ---- Tasks, locks and signals ---------------------------------------------------------- */

#define TASKS 12

static struct {
    bool used;
    void (*fn)(void *);
    void *arg;
    TaskHandle_t handle;   /* (port_task_stacks) */
    unsigned stack_bytes;
} s_tasks[TASKS];

static void task_main(void *slot)
{
    unsigned i = (unsigned)(uintptr_t)slot;
    s_tasks[i].fn(s_tasks[i].arg);
    s_tasks[i].handle = NULL;
    s_tasks[i].used = false;
    vTaskDelete(NULL);
}

bool port_task(const char *name, void (*fn)(void *arg), void *arg, unsigned stack_bytes,
               port_prio_t prio)
{
    unsigned i = 0;
    uint32_t st = port_critical_enter();
    while (i < TASKS && s_tasks[i].used) {
        i++;
    }
    if (i < TASKS) {
        s_tasks[i].used = true;
    }
    port_critical_exit(st);
    if (i == TASKS) {
        return false;
    }
    s_tasks[i].fn = fn;
    s_tasks[i].arg = arg;
    /* background work on core 1, with the radio's tasks, at their priority (CLAUDE.md §4) */
    bool work = prio == PORT_PRIO_WORK;
    if (xTaskCreateAffinitySet(task_main, name, stack_bytes / sizeof(StackType_t),
                               (void *)(uintptr_t)i, tskIDLE_PRIORITY + (work ? 1 : (UBaseType_t)prio),
                               work ? CORE1 : CORE0, &s_tasks[i].handle) != pdPASS) {
        s_tasks[i].used = false;
        return false;
    }
    s_tasks[i].stack_bytes = stack_bytes;
    return true;
}

int port_task_stacks(port_stack_t *out, int max)
{
    int n = 0;
    for (unsigned i = 0; i < TASKS && n < max; i++) {
        TaskHandle_t h = s_tasks[i].used ? s_tasks[i].handle : NULL;
        if (!h) {
            continue;
        }
        snprintf(out[n].name, sizeof(out[n].name), "%s", pcTaskGetName(h));
        out[n].stack_bytes = s_tasks[i].stack_bytes;
        /* (in StackType_t words on the RP2350's FreeRTOS, in bytes on ESP-IDF's) */
        out[n].free_min = (unsigned)uxTaskGetStackHighWaterMark(h) * sizeof(StackType_t);
        n++;
    }
    return n;
}

port_lock_t port_lock_new(void)
{
    return xSemaphoreCreateMutex();
}

void port_lock(port_lock_t l)
{
    if (l && running()) {
        xSemaphoreTake((SemaphoreHandle_t)l, portMAX_DELAY);
    }
}

bool port_trylock(port_lock_t l)
{
    return !l || !running() || xSemaphoreTake((SemaphoreHandle_t)l, 0) == pdTRUE;
}

void port_unlock(port_lock_t l)
{
    if (l && running()) {
        xSemaphoreGive((SemaphoreHandle_t)l);
    }
}

port_sem_t port_sem_new(void)
{
    return xSemaphoreCreateBinary();
}

void port_sem_give(port_sem_t s)
{
    if (in_isr()) {
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR((SemaphoreHandle_t)s, &woken);
        portYIELD_FROM_ISR(woken);
    } else {
        xSemaphoreGive((SemaphoreHandle_t)s);
    }
}

bool port_sem_take(port_sem_t s, int ms)
{
    TickType_t t = ms < 0 ? portMAX_DELAY : pdMS_TO_TICKS((uint32_t)ms);
    return xSemaphoreTake((SemaphoreHandle_t)s, t) == pdTRUE;
}

static void timer_main(TimerHandle_t t)
{
    ((void (*)(void))pvTimerGetTimerID(t))();
}

port_timer_t port_timer_new(const char *name, unsigned ms, void (*fn)(void))
{
    return xTimerCreate(name, pdMS_TO_TICKS(ms), pdFALSE, (void *)fn, timer_main);
}

void port_timer_start(port_timer_t t)
{
    if (t) {
        xTimerReset((TimerHandle_t)t, 0);
    }
}

void port_timer_stop(port_timer_t t)
{
    if (t) {
        xTimerStop((TimerHandle_t)t, 0);
    }
}

uint32_t port_critical_enter(void)
{
    return spin_lock_blocking(s_spin);
}

void port_critical_exit(uint32_t state)
{
    spin_unlock(s_spin, state);
}

/* ---- Pins ------------------------------------------------------------------------------ */

#define WATCHES 12

static struct {
    uint8_t pin;
    uint8_t events; /* GPIO_IRQ_* */
    bool once;
    void (*fn)(int pin);
} s_watch[WATCHES];
static volatile unsigned s_watches;

void port_pin(int pin, port_pin_mode_t mode)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_mode(pin - PORT_XPIN_BASE, mode);
        return;
    }
    uint p = (uint)pin;
    if (mode == PORT_LOW || mode == PORT_HIGH) {
        gpio_put(p, mode == PORT_HIGH); /* the level first, so the pin never glitches */
        gpio_set_dir(p, GPIO_OUT);
        gpio_set_function(p, GPIO_FUNC_SIO);
        return;
    }
    gpio_init(p); /* input, SIO */
    gpio_set_pulls(p, mode == PORT_PULLUP, mode == PORT_PULLDOWN);
}

void port_pin_set(int pin, bool high)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_set(pin - PORT_XPIN_BASE, high);
        return;
    }
    gpio_put((uint)pin, high);
}

bool port_pin_get(int pin)
{
    if (pin >= PORT_XPIN_BASE) {
        return xpin_get(pin - PORT_XPIN_BASE);
    }
    return gpio_get((uint)pin);
}

/* Core 0's enable bits for one pin's events, from either core. */
static void core0_enable(uint pin, uint32_t events, bool on)
{
    io_rw_32 *reg = &io_bank0_hw->proc0_irq_ctrl.inte[pin / 8];
    uint32_t bits = events << (4 * (pin % 8));
    if (on) {
        hw_set_bits(reg, bits);
    } else {
        hw_clear_bits(reg, bits);
    }
}

/* Shared with the radio's host-wake pin, which the SDK watches on core 1: there none of
 * our pins is enabled, so this finds nothing to do. One handler for all of ours: the SDK has
 * few places for shared handlers (PICO_MAX_SHARED_IRQ_HANDLERS, port.cmake). */
static void pins_irq(void)
{
    if (get_core_num() != 0) {
        return;
    }
    for (unsigned i = 0; i < s_watches; i++) {
        uint pin = s_watch[i].pin;
        uint32_t ev = io_bank0_hw->proc0_irq_ctrl.ints[pin / 8] >> (4 * (pin % 8)) & 0xFu;
        if (!ev) {
            continue;
        }
        gpio_acknowledge_irq(pin, ev);
        if (s_watch[i].once) {
            core0_enable(pin, s_watch[i].events, false);
        }
        s_watch[i].fn((int)pin);
    }
}

bool port_pin_watch(int pin, unsigned when, void (*fn)(int pin))
{
    if (pin >= PORT_XPIN_BASE) {
        return false;
    }
    uint32_t st = port_critical_enter();
    unsigned i = s_watches;
    bool ok = i < WATCHES;
    if (ok) {
        s_watch[i].pin = (uint8_t)pin;
        s_watch[i].events = (uint8_t)((when & PORT_FALLS ? GPIO_IRQ_EDGE_FALL : 0) |
                                      (when & PORT_RISES ? GPIO_IRQ_EDGE_RISE : 0) |
                                      (when & PORT_IS_LOW ? GPIO_IRQ_LEVEL_LOW : 0));
        s_watch[i].once = (when & (PORT_ONCE | PORT_IS_LOW)) != 0;
        s_watch[i].fn = fn;
        s_watches = i + 1;
    }
    port_critical_exit(st);
    return ok;
}

void port_pin_watch_on(int pin, bool on)
{
    if (pin >= PORT_XPIN_BASE) {
        return;
    }
    for (unsigned i = 0; i < s_watches; i++) {
        if (s_watch[i].pin == pin) {
            gpio_acknowledge_irq((uint)pin, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE);
            core0_enable((uint)pin, s_watch[i].events, on);
        }
    }
}

/* ---- SPI ------------------------------------------------------------------------------- */

static spi_inst_t *spi_of(const port_spi_t *s)
{
    return s->unit ? spi1 : spi0;
}

void port_spi_open(const port_spi_t *s, uint32_t hz)
{
    spi_inst_t *u = spi_of(s);
    spi_init(u, hz);
    spi_set_format(u, 8, s->mode & 2 ? SPI_CPOL_1 : SPI_CPOL_0,
                   s->mode & 1 ? SPI_CPHA_1 : SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function((uint)s->sck, GPIO_FUNC_SPI);
    gpio_set_function((uint)s->mosi, GPIO_FUNC_SPI);
    if (s->miso != PORT_NO_PIN) {
        gpio_set_function((uint)s->miso, GPIO_FUNC_SPI);
    }
}

uint32_t port_spi_speed(const port_spi_t *s, uint32_t hz)
{
    return spi_set_baudrate(spi_of(s), hz);
}

void port_spi_xfer(const port_spi_t *s, const uint8_t *tx, uint8_t *rx, size_t n, uint8_t fill)
{
    spi_inst_t *u = spi_of(s);
    if (tx && rx) {
        spi_write_read_blocking(u, tx, rx, n);
    } else if (tx) {
        spi_write_blocking(u, tx, n);
    } else if (rx) {
        spi_read_blocking(u, fill, rx, n);
    } else {
        uint8_t drop;
        for (size_t i = 0; i < n; i++) {
            spi_read_blocking(u, fill, &drop, 1);
        }
    }
}

void port_spi_close(const port_spi_t *s)
{
    spi_deinit(spi_of(s));
    port_pin(s->sck, PORT_FLOAT);
    port_pin(s->mosi, PORT_FLOAT);
    if (s->miso != PORT_NO_PIN) {
        port_pin(s->miso, PORT_FLOAT);
    }
}

/* ---- UART ------------------------------------------------------------------------------ */

static port_uart_t *s_uart[2];

static void uart_irq(unsigned unit)
{
    port_uart_t *u = s_uart[unit];
    uart_inst_t *h = unit ? uart1 : uart0;
    if (!u) {
        return;
    }
    while (uart_is_readable(h)) {
        uint8_t c = (uint8_t)uart_getc(h);
        if (u->rx_head - u->rx_tail < u->rxsize) {
            u->rxbuf[u->rx_head % u->rxsize] = c;
            u->rx_head++;
        } /* else: dropped; the protocols' checksums catch it */
    }
    if (u->rx_head != u->rx_tail && !u->told) {
        u->told = true;
        u->arrived(u->ctx, (int)(u->rx_head - u->rx_tail));
    }
    while (uart_is_writable(h) && u->tx_tail != u->tx_head) {
        uart_putc_raw(h, (char)u->txbuf[u->tx_tail % u->txsize]);
        u->tx_tail++;
    }
    if (u->tx_tail == u->tx_head) {
        uart_set_irqs_enabled(h, true, false); /* nothing left to send */
    }
}

static void uart0_irq(void)
{
    uart_irq(0);
}

static void uart1_irq(void)
{
    uart_irq(1);
}

bool port_uart_open(port_uart_t *u, uint32_t baud)
{
    uart_inst_t *h = u->unit ? uart1 : uart0;
    uint irq = u->unit ? UART1_IRQ : UART0_IRQ;
    if (baud == 0 || (s_uart[u->unit] && s_uart[u->unit] != u)) {
        return false; /* another part has this UART open */
    }
    if (u->open) {
        uart_set_baudrate(h, baud);
        return true;
    }
    u->rx_head = u->rx_tail = u->tx_head = u->tx_tail = 0;
    u->told = false;
    s_uart[u->unit] = u;
    uart_init(h, baud);
    uart_set_format(h, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(h, true);
    gpio_set_function((uint)u->tx, GPIO_FUNC_UART);
    gpio_set_function((uint)u->rx, GPIO_FUNC_UART);
    irq_set_exclusive_handler(irq, u->unit ? uart1_irq : uart0_irq);
    irq_set_enabled(irq, true);
    uart_set_irqs_enabled(h, true, false);
    u->open = true;
    return true;
}

void port_uart_close(port_uart_t *u)
{
    if (!u->open) {
        return;
    }
    uart_inst_t *h = u->unit ? uart1 : uart0;
    uint irq = u->unit ? UART1_IRQ : UART0_IRQ;
    uart_set_irqs_enabled(h, false, false);
    irq_set_enabled(irq, false);
    irq_remove_handler(irq, u->unit ? uart1_irq : uart0_irq);
    uart_deinit(h);
    s_uart[u->unit] = NULL;
    port_pin(u->tx, PORT_FLOAT);
    port_pin(u->rx, PORT_FLOAT);
    u->open = false;
}

int port_uart_write(port_uart_t *u, const uint8_t *data, int len)
{
    if (!u->open) {
        return 0;
    }
    int n = 0;
    uint32_t st = port_critical_enter();
    while (n < len && u->tx_head - u->tx_tail < u->txsize) {
        u->txbuf[u->tx_head % u->txsize] = data[n++];
        u->tx_head++;
    }
    port_critical_exit(st);
    if (n > 0) {
        uart_set_irqs_enabled(u->unit ? uart1 : uart0, true, true);
        irq_set_pending(u->unit ? UART1_IRQ : UART0_IRQ); /* starts the first bytes */
    }
    return n;
}

int port_uart_read(port_uart_t *u, uint8_t *buf, int cap)
{
    int n = 0;
    uint32_t st = port_critical_enter();
    while (n < cap && u->rx_tail != u->rx_head) {
        buf[n++] = u->rxbuf[u->rx_tail % u->rxsize];
        u->rx_tail++;
    }
    if (u->rx_tail == u->rx_head) {
        u->told = false; /* the next byte tells again */
    }
    port_critical_exit(st);
    return n;
}

/* ---- Analog ---------------------------------------------------------------------------- */

#define ADC_VREF_MV 3300 /* PROVISIONAL: the module's ADC_AVDD (3V3 rail) */
#define ADC_SAMPLES 16

void port_pwm(int pin, uint32_t hz, unsigned duty)
{
    uint p = (uint)pin, slice = pwm_gpio_to_slice_num(p);
    if (duty == 0 || hz == 0) {
        port_pin(pin, PORT_LOW); /* before the slice stops, which may be at a high level */
        pwm_set_enabled(slice, false);
        return;
    }
    uint32_t sys = clock_get_hz(clk_sys), div = sys / hz / 65536u + 1; /* 1: above 2.3 kHz */
    uint32_t wrap = sys / div / hz - 1;
    pwm_set_clkdiv_int_frac4(slice, div > 255 ? 255 : div, 0);
    pwm_set_wrap(slice, (uint16_t)wrap);
    pwm_set_gpio_level(p, (uint16_t)((uint64_t)(wrap + 1) * duty / 65535u));
    if (gpio_get_function(p) != GPIO_FUNC_PWM) {
        gpio_set_function(p, GPIO_FUNC_PWM);
        pwm_set_enabled(slice, true);
    }
}

static port_lock_t s_adc_lock;

int port_adc_mv(int pin)
{
    static bool ready;
    if (pin < (int)ADC_BASE_PIN || pin >= (int)(ADC_BASE_PIN + NUM_ADC_CHANNELS - 1)) {
        return -1;
    }
    port_lock(s_adc_lock); /* one converter for all pins */
    if (!ready) {
        adc_init();
        ready = true;
    }
    adc_gpio_init((uint)pin); /* digital input off, no pulls */
    adc_select_input((uint)(pin - ADC_BASE_PIN));
    uint32_t sum = 0;
    for (int i = 0; i < ADC_SAMPLES; i++) {
        sum += adc_read(); /* 2 µs each */
    }
    port_unlock(s_adc_lock);
    return (int)((sum * ADC_VREF_MV + (ADC_SAMPLES * 4096u) / 2) / (ADC_SAMPLES * 4096u));
}

/* ---- Flash: the last PDA_FS_SIZE bytes (partitions.json: above both firmware slots) ------------------------------------------------- */

#define FS_OFFSET (PICO_FLASH_SIZE_BYTES - PDA_FS_SIZE)

_Static_assert(PORT_FLASH_PAGE == FLASH_PAGE_SIZE && PORT_FLASH_SECTOR == FLASH_SECTOR_SIZE,
               "hal/port.h has this chip's flash sizes");

extern char __flash_binary_end[]; /* linker symbol: end of the firmware image */

typedef struct {
    uint32_t offset;
    const void *data;
    size_t size;
} flash_op_t;

/* Both run in flash_safe_execute(), which parks the other core and disables interrupts (an
 * erase of a 4 KB sector takes ~45 ms, W25Q datasheet). */
static void do_program(void *p)
{
    flash_op_t *op = p;
    flash_range_program(op->offset, op->data, op->size);
}

static void do_erase(void *p)
{
    flash_op_t *op = p;
    flash_range_erase(op->offset, op->size);
}

uint32_t port_flash_size(void)
{
    return (uintptr_t)__flash_binary_end - XIP_BASE > FS_OFFSET ? 0 : PDA_FS_SIZE;
}

void port_flash_read(uint32_t off, void *buf, size_t n)
{
    /* Not through XIP_BASE: running from the second firmware slot, the boot ROM maps that slot
     * there (fwslot.c). This alias reads the flash as it is, and uncached, so never stale. */
    memcpy(buf, (const uint8_t *)(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE + FS_OFFSET + off), n);
}

bool port_flash_write(uint32_t off, const void *buf, size_t n)
{
    flash_op_t op = {FS_OFFSET + off, buf, n};
    return flash_safe_execute(do_program, &op, UINT32_MAX) == PICO_OK;
}

bool port_flash_erase(uint32_t off, size_t n)
{
    flash_op_t op = {FS_OFFSET + off, NULL, n};
    return flash_safe_execute(do_erase, &op, UINT32_MAX) == PICO_OK;
}

/* ---- Memory, chance, native code -------------------------------------------------------- */

/* PSRAM: found and set up at boot by the SDK (hardware_psram), which reads its ID. */
bool port_big_ok(const void *p, size_t n)
{
    return psram_check_address((void *)p) && psram_check_address((uint8_t *)p + n - 1);
}

size_t port_big_size(void)
{
    return psram_is_available() ? psram_get_size() : 0;
}

uint32_t port_random(void)
{
    return get_rand_32();
}

void port_code_written(void)
{
    __asm volatile("dsb\n isb" ::: "memory");
}

/* ---- Set-up, from main() on core 0 ------------------------------------------------------ */

void rp2350_port_init(void)
{
    s_spin = spin_lock_init((uint)spin_lock_claim_unused(true));
    s_adc_lock = port_lock_new();
    i2c_lock_init();
    irq_add_shared_handler(IO_IRQ_BANK0, pins_irq, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(IO_IRQ_BANK0, true);
}
