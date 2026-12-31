/*
 * port.c — a port to fill in: every function of hal/port.h, doing nothing yet. Copy this
 * folder to firmware/port/<chip>/ and follow docs/porting.md "A new chip"; the numbers are
 * the order that gets something working soonest. hal/port.h says exactly what each function
 * must do; port/rp2350/port.c is a finished example. Split the file as you like.
 *
 * It compiles and links as it is (the simulator's build checks it, so it can't fall behind
 * port.h), but it does nothing useful: don't run it.
 */
#include <stdio.h>
#include <string.h>

#include "port.h"
#include "xpin.h"

/* ---- 1. The console: printf and one character at a time ----------------------------------- */

int port_getchar(void)
{
    return '\n'; /* TODO: wait for a character, letting other tasks run */
}

bool port_console_wait(unsigned ms)
{
    (void)ms;
    return true; /* right for a UART; over USB, wait until a computer has opened it */
}

void port_restart(void)
{
    for (;;) { /* TODO: the watchdog, or the chip's reset register */
    }
}

void port_bootloader(void)
{
    port_restart(); /* TODO: if the chip has a mode for loading firmware */
}

void port_status(void)
{
    printf("template port: nothing is written yet\n"); /* TODO: free memory, tasks... */
}

/* No deepest sleep that restarts the chip on this port yet. */
int port_wake_note(char *out, int cap)
{
    if (cap > 0) {
        out[0] = '\0';
    }
    return 0;
}

void port_help(void) {}

bool port_command(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return false;
}

/* ---- 2. Time, tasks, locks: the boot log and the console's commands work after these ------ */

uint64_t port_time_us(void)
{
    return 0; /* TODO: a free-running 64-bit timer */
}

void port_sleep_ms(unsigned ms)
{
    (void)ms; /* TODO: vTaskDelay, rounded up; a plain wait before the kernel runs */
}

void port_spin_us(unsigned us)
{
    uint64_t end = port_time_us() + us;
    while (port_time_us() < end) {
    }
}

bool port_task(const char *name, void (*fn)(void *arg), void *arg, unsigned stack_bytes,
               port_prio_t prio)
{
    (void)name;
    (void)fn;
    (void)arg;
    (void)stack_bytes;
    (void)prio;
    return false; /* TODO: xTaskCreate. A task whose fn returns must end itself. On a chip
                   * with two cores: all on the first one, so interrupts stay there too, but
                   * PORT_PRIO_WORK on the second (at a low priority). */
}

int port_task_stacks(port_stack_t *out, int max)
{
    (void)out;
    (void)max;
    return 0; /* TODO: each task port_task started, its stack size and high-water mark */
}

port_lock_t port_lock_new(void)
{
    return NULL; /* TODO: xSemaphoreCreateMutex */
}

void port_lock(port_lock_t l)
{
    (void)l;
}

bool port_trylock(port_lock_t l)
{
    (void)l;
    return true;
}

void port_unlock(port_lock_t l)
{
    (void)l;
}

port_sem_t port_sem_new(void)
{
    return NULL; /* TODO: xSemaphoreCreateBinary */
}

void port_sem_give(port_sem_t s)
{
    (void)s; /* TODO: also from interrupts (xSemaphoreGiveFromISR) */
}

bool port_sem_take(port_sem_t s, int ms)
{
    (void)s;
    (void)ms;
    return false;
}

port_timer_t port_timer_new(const char *name, unsigned ms, void (*fn)(void))
{
    (void)name;
    (void)ms;
    (void)fn;
    return NULL; /* TODO: xTimerCreate, one-shot */
}

void port_timer_start(port_timer_t t)
{
    (void)t;
}

void port_timer_stop(port_timer_t t)
{
    (void)t;
}

uint32_t port_critical_enter(void)
{
    return 0; /* TODO: interrupts off on this core, and a spin lock if there are two */
}

void port_critical_exit(uint32_t state)
{
    (void)state;
}

/* ---- 3. Memory, chance ------------------------------------------------------------------- */

bool port_big_ok(const void *p, size_t n)
{
    (void)p;
    (void)n;
    return false; /* TODO: the PSRAM answered at the start, and p + n is inside it */
}

size_t port_big_size(void)
{
    return 0;
}

uint32_t port_random(void)
{
    return 0; /* TODO: the chip's random number generator. Keys are made with it: never a
               * plain rand(). */
}

void port_code_written(void)
{
    /* TODO, only if the chip runs app.bin (PDA_HAS_NATIVE): clean the data cache, drop the
     * instruction cache. */
}

/* ---- 4. The chip's flash: settings are kept after these (`check` says if they work) -------- */

uint32_t port_flash_size(void)
{
    return 0; /* TODO: 1 MB is plenty; 0 if the firmware has grown into it */
}

void port_flash_read(uint32_t off, void *buf, size_t n)
{
    (void)off;
    memset(buf, 0xFF, n);
}

bool port_flash_write(uint32_t off, const void *buf, size_t n)
{
    (void)off;
    (void)buf;
    (void)n;
    return false; /* TODO: if the firmware runs from the same flash, nothing else may run
                   * meanwhile: the chip's SDK has a way to do it safely */
}

bool port_flash_erase(uint32_t off, size_t n)
{
    (void)off;
    (void)n;
    return false;
}


/* ---- Firmware updates (HAL_VERSION 6): a second slot for the next version, if the chip can hold one ---- */

uint32_t port_fw_slot(void)
{
    return 0; /* TODO, optional: the other slot's bytes; 0 and the rest stays as it is (no updates over Wi-Fi) */
}

bool port_fw_trial(void)
{
    return false;
}

bool port_fw_erase(uint32_t off, size_t n)
{
    (void)off;
    (void)n;
    return false;
}

bool port_fw_write(uint32_t off, const void *buf, size_t n)
{
    (void)off;
    (void)buf;
    (void)n;
    return false;
}

void port_fw_read(uint32_t off, void *buf, size_t n)
{
    (void)off;
    memset(buf, 0xFF, n);
}

void port_fw_start(void) {}

bool port_fw_keep(void)
{
    return true;
}

/* ---- 5. Pins and I2C: buttons, touch, the clock -------------------------------------------- */

void port_pin(int pin, port_pin_mode_t mode)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_mode(pin - PORT_XPIN_BASE, mode);
        return;
    }
    (void)pin;
    (void)mode;
}

void port_pin_set(int pin, bool high)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_set(pin - PORT_XPIN_BASE, high);
        return;
    }
    (void)pin;
    (void)high;
}

bool port_pin_get(int pin)
{
    if (pin >= PORT_XPIN_BASE) {
        return xpin_get(pin - PORT_XPIN_BASE);
    }
    (void)pin;
    return true;
}

bool port_pin_watch(int pin, unsigned when, void (*fn)(int pin))
{
    if (pin >= PORT_XPIN_BASE) {
        return false;
    }
    (void)pin;
    (void)when;
    (void)fn;
    return false; /* TODO: keep fn in a table; one interrupt handler for all pins calls it */
}

void port_pin_watch_on(int pin, bool on)
{
    if (pin >= PORT_XPIN_BASE) {
        return;
    }
    (void)pin;
    (void)on;
}

int port_i2c(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)addr;
    (void)tx;
    (void)ntx;
    (void)rx;
    (void)nrx;
    return -1; /* TODO: with a lock of its own, and a time limit (about 50 ms) */
}

bool port_i2c_there(uint8_t addr)
{
    uint8_t b;
    return port_i2c(addr, NULL, 0, &b, 1) == 0;
}

/* ---- 6. The display's bus ------------------------------------------------------------------ */

bool port_sout_open(int clk, int data, uint32_t hz)
{
    (void)clk;
    (void)data;
    (void)hz;
    return false; /* TODO: an SPI block in mode 0 that can send the low bit first will do,
                   * with DMA */
}

void port_sout_send(const uint8_t *data, size_t n)
{
    (void)data;
    (void)n;
}

void port_sout_wait(void) {}

/* I2S out (HAL_VERSION 5), for an audio DAC part: TODO: an I2S block, or a timer and DMA, playing the ring
 * round and round with an interrupt at each half. */
bool port_i2s_open(int bclk, int lrclk, int data, uint32_t rate, int16_t *ring, unsigned frames,
                   void (*half)(int which))
{
    (void)bclk;
    (void)lrclk;
    (void)data;
    (void)rate;
    (void)ring;
    (void)frames;
    (void)half;
    return false;
}

void port_i2s_close(void) {}

/* ---- 7. SPI: the card, NFC ----------------------------------------------------------------- */

void port_spi_open(const port_spi_t *s, uint32_t hz)
{
    (void)s;
    (void)hz;
}

uint32_t port_spi_speed(const port_spi_t *s, uint32_t hz)
{
    (void)s;
    return hz;
}

void port_spi_xfer(const port_spi_t *s, const uint8_t *tx, uint8_t *rx, size_t n, uint8_t fill)
{
    (void)s;
    (void)tx;
    (void)fill;
    if (rx) {
        memset(rx, 0xFF, n);
    }
}

void port_spi_close(const port_spi_t *s)
{
    (void)s;
}

/* ---- 8. Serial ports: modules, a built-in GPS or modem --------------------------------------- */

bool port_uart_open(port_uart_t *u, uint32_t baud)
{
    (void)u;
    (void)baud;
    return false;
}

int port_uart_write(port_uart_t *u, const uint8_t *data, int len)
{
    (void)u;
    (void)data;
    (void)len;
    return 0;
}

int port_uart_read(port_uart_t *u, uint8_t *buf, int cap)
{
    (void)u;
    (void)buf;
    (void)cap;
    return 0;
}

void port_uart_close(port_uart_t *u)
{
    (void)u;
}

/* ---- 9. The battery, the light --------------------------------------------------------------- */

void port_pwm(int pin, uint32_t hz, unsigned duty)
{
    (void)hz;
    port_pin(pin, duty ? PORT_HIGH : PORT_LOW); /* TODO: full or off until then */
}

int port_adc_mv(int pin)
{
    (void)pin;
    return -1;
}

/* ---- 10. Turning off: last, with a current meter -----------------------------------------------
 */

int port_wake_lines(void)
{
    return 0; /* the OS stays on and only blanks the screen */
}

int port_off(const port_wake_line_t *line, int n, uint32_t timer_ms)
{
    (void)line;
    (void)n;
    (void)timer_ms;
    return -1;
}

int port_woke_by(void)
{
    return PORT_WOKE_COLD;
}
