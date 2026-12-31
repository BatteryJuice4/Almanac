#include "port_fake.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "drivers/fat_vol.h"
#include "pins.h"
#include "port.h"
#include "xpin.h"
#include "rv3032.h"
#include "sd_fake.h"
#include "tca8418.h"

/* ---- Time, tasks, locks ---------------------------------------------------------------- */

uint64_t port_time_us(void)
{
    static uint64_t start;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    uint64_t us = (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
    if (!start) {
        start = us;
    }
    return us - start;
}

void port_sleep_ms(unsigned ms)
{
    usleep((ms ? ms : 1) * 1000);
}

void port_spin_us(unsigned us)
{
    usleep(us);
}

typedef struct {
    void (*fn)(void *);
    void *arg;
} task_t;

static void *task_main(void *p)
{
    task_t t = *(task_t *)p;
    free(p);
    t.fn(t.arg);
    return NULL;
}

bool port_task(const char *name, void (*fn)(void *arg), void *arg, unsigned stack_bytes,
               port_prio_t prio)
{
    (void)name;
    (void)stack_bytes;
    (void)prio;
    task_t *t = malloc(sizeof(*t));
    *t = (task_t){fn, arg};
    pthread_t id;
    if (pthread_create(&id, NULL, task_main, t)) {
        free(t);
        return false;
    }
    pthread_detach(id);
    return true;
}

int port_task_stacks(port_stack_t *out, int max)
{
    if (max < 1) {
        return 0;
    }
    snprintf(out[0].name, sizeof(out[0].name), "ui"); /* one made-up task, for the console's test */
    out[0].stack_bytes = 49152;
    out[0].free_min = 12000;
    return 1;
}

port_lock_t port_lock_new(void)
{
    pthread_mutex_t *m = malloc(sizeof(*m));
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK); /* as a FreeRTOS mutex: not twice */
    pthread_mutex_init(m, &a);
    return m;
}

static void must(int e, const char *what)
{
    if (e) {
        fprintf(stderr, "port_fake: %s: %s\n", what, strerror(e));
        abort();
    }
}

void port_lock(port_lock_t l)
{
    if (l) {
        must(pthread_mutex_lock(l), "lock");
    }
}

bool port_trylock(port_lock_t l)
{
    return !l || pthread_mutex_trylock(l) == 0;
}

void port_unlock(port_lock_t l)
{
    if (l) {
        must(pthread_mutex_unlock(l), "unlock");
    }
}

typedef struct {
    pthread_mutex_t m;
    pthread_cond_t c;
    bool given;
} sem_t_;

port_sem_t port_sem_new(void)
{
    sem_t_ *s = calloc(1, sizeof(*s));
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_mutex_init(&s->m, NULL);
    pthread_cond_init(&s->c, &a);
    return s;
}

void port_sem_give(port_sem_t p)
{
    sem_t_ *s = p;
    pthread_mutex_lock(&s->m);
    s->given = true;
    pthread_cond_signal(&s->c);
    pthread_mutex_unlock(&s->m);
}

bool port_sem_take(port_sem_t p, int ms)
{
    sem_t_ *s = p;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (ms > 0) {
        t.tv_sec += ms / 1000;
        t.tv_nsec += (ms % 1000) * 1000000L;
        if (t.tv_nsec >= 1000000000L) {
            t.tv_nsec -= 1000000000L;
            t.tv_sec++;
        }
    }
    pthread_mutex_lock(&s->m);
    int e = 0;
    while (!s->given && e != ETIMEDOUT && ms != 0) {
        e = ms < 0 ? pthread_cond_wait(&s->c, &s->m) : pthread_cond_timedwait(&s->c, &s->m, &t);
    }
    bool got = s->given;
    s->given = false;
    pthread_mutex_unlock(&s->m);
    return got;
}

typedef struct {
    unsigned ms;
    void (*fn)(void);
    pthread_mutex_t m;
    uint64_t due; /* us; 0: stopped */
} timer_t_;

static void timer_task(void *arg)
{
    timer_t_ *t = arg;
    for (;;) {
        port_sleep_ms(5);
        pthread_mutex_lock(&t->m);
        bool go = t->due && port_time_us() >= t->due;
        if (go) {
            t->due = 0;
        }
        pthread_mutex_unlock(&t->m);
        if (go) {
            t->fn();
        }
    }
}

port_timer_t port_timer_new(const char *name, unsigned ms, void (*fn)(void))
{
    timer_t_ *t = calloc(1, sizeof(*t));
    t->ms = ms;
    t->fn = fn;
    pthread_mutex_init(&t->m, NULL);
    port_task(name, timer_task, t, 0, PORT_PRIO_NORMAL);
    return t;
}

static void timer_set(timer_t_ *t, uint64_t due)
{
    pthread_mutex_lock(&t->m);
    t->due = due;
    pthread_mutex_unlock(&t->m);
}

void port_timer_start(port_timer_t t)
{
    timer_set(t, port_time_us() + ((timer_t_ *)t)->ms * 1000u);
}

void port_timer_stop(port_timer_t t)
{
    timer_set(t, 0);
}

static pthread_mutex_t s_critical = PTHREAD_MUTEX_INITIALIZER;
static __thread bool s_in_critical;

uint32_t port_critical_enter(void)
{
    if (s_in_critical) {
        must(EDEADLK, "critical section inside a critical section");
    }
    pthread_mutex_lock(&s_critical);
    s_in_critical = true;
    return 0;
}

void port_critical_exit(uint32_t state)
{
    (void)state;
    s_in_critical = false;
    pthread_mutex_unlock(&s_critical);
}

/* ---- Pins ------------------------------------------------------------------------------ */

#define PINS 64

static struct {
    port_pin_mode_t mode;
    fake_drive_t drive;
    unsigned when;
    void (*fn)(int);
    bool on;
} s_pin[PINS];
static pthread_mutex_t s_pins = PTHREAD_MUTEX_INITIALIZER;

static bool level(int pin)
{
    switch (s_pin[pin].mode) {
    case PORT_LOW:
        return false;
    case PORT_HIGH:
        return true;
    default:
        return s_pin[pin].drive != FAKE_OPEN ? s_pin[pin].drive == FAKE_HIGH
                                             : s_pin[pin].mode == PORT_PULLUP;
    }
}

/* Under s_pins: whether the watcher is to be called, after the level was `was`. */
static bool fires(int pin, bool was)
{
    bool is = level(pin);
    unsigned w = s_pin[pin].when;
    if (!s_pin[pin].on || !(((w & PORT_FALLS) && was && !is) || ((w & PORT_RISES) && !was && is) ||
                            ((w & PORT_IS_LOW) && !is))) {
        return false;
    }
    if (w & PORT_ONCE) {
        s_pin[pin].on = false;
    }
    return true;
}

static void change(int pin, const port_pin_mode_t *mode, const fake_drive_t *drive, const bool *on)
{
    if (pin < 0 || pin >= PINS) {
        must(EINVAL, "pin number");
    }
    pthread_mutex_lock(&s_pins);
    bool was = level(pin);
    if (mode) {
        s_pin[pin].mode = *mode;
    }
    if (drive) {
        s_pin[pin].drive = *drive;
    }
    if (on) {
        s_pin[pin].on = *on;
    }
    bool fire = fires(pin, was);
    void (*fn)(int) = s_pin[pin].fn;
    pthread_mutex_unlock(&s_pins);
    if (fire && fn) {
        fn(pin);
    }
}

void port_pin(int pin, port_pin_mode_t mode)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_mode(pin - PORT_XPIN_BASE, mode);
        return;
    }
    change(pin, &mode, NULL, NULL);
}

void port_pin_set(int pin, bool high)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_set(pin - PORT_XPIN_BASE, high);
        return;
    }
    if (!fake_pin_is_output(pin)) {
        fprintf(stderr, "port_fake: pin %d set, but it is no output\n", pin);
        abort();
    }
    port_pin(pin, high ? PORT_HIGH : PORT_LOW);
}

bool port_pin_get(int pin)
{
    if (pin >= PORT_XPIN_BASE) {
        return xpin_get(pin - PORT_XPIN_BASE);
    }
    pthread_mutex_lock(&s_pins);
    bool l = level(pin);
    pthread_mutex_unlock(&s_pins);
    return l;
}

bool port_pin_watch(int pin, unsigned when, void (*fn)(int pin))
{
    if (pin >= PORT_XPIN_BASE) {
        return false;
    }
    s_pin[pin].when = when;
    s_pin[pin].fn = fn;
    return true;
}

void port_pin_watch_on(int pin, bool on)
{
    if (pin >= PORT_XPIN_BASE) {
        return;
    }
    change(pin, NULL, NULL, &on);
}

void fake_pin_drive(int pin, fake_drive_t d)
{
    change(pin, NULL, &d, NULL);
}

bool fake_pin_is(int pin)
{
    return port_pin_get(pin);
}

bool fake_pin_is_output(int pin)
{
    return s_pin[pin].mode == PORT_LOW || s_pin[pin].mode == PORT_HIGH;
}

/* ---- The chips on the I2C bus ------------------------------------------------------------ */

static pthread_mutex_t s_i2c = PTHREAD_MUTEX_INITIALIZER;

static int s_pen_x, s_pen_y;
static uint8_t s_touch_cmd;

static void tsc2007(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    if (ntx) {
        s_touch_cmd = tx[0];
    }
    if (nrx >= 1) {
        int v = 0;
        switch (s_touch_cmd >> 4) {
        case 0xC:
            v = s_pen_x;
            break;
        case 0xD:
            v = s_pen_y;
            break;
        case 0xE:
            v = 1000; /* Z1, Z2: a firm press */
            break;
        case 0xF:
            v = 1200;
            break;
        default:
            break;
        }
        rx[0] = (uint8_t)(v >> 4);
        if (nrx > 1) {
            rx[1] = (uint8_t)(v << 4);
        }
    }
}

static uint8_t s_rtc[256], s_rtc_ee[256], s_rtc_at;

static void rv3032(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    if (ntx) {
        s_rtc_at = tx[0];
    }
    for (size_t i = 1; i < ntx; i++) {
        if (s_rtc_at == RV3032_REG_TEMP_LSB) {
            s_rtc[s_rtc_at] &= tx[i]; /* its flags can only be cleared */
        } else {
            s_rtc[s_rtc_at] = tx[i];
        }
        if (s_rtc_at++ == RV3032_REG_EECMD) {
            uint8_t at = s_rtc[RV3032_REG_EEADDR];
            if (tx[i] == RV3032_EECMD_WRITE) {
                s_rtc_ee[at] = s_rtc[RV3032_REG_EEDATA];
            } else if (tx[i] == RV3032_EECMD_READ) {
                s_rtc[RV3032_REG_EEDATA] = s_rtc_ee[at];
            }
        }
    }
    for (size_t i = 0; i < nrx; i++) {
        rx[i] = s_rtc[s_rtc_at++];
    }
}

static uint8_t s_tca[0x2F], s_tca_at, s_fifo[10];
static int s_fifo_n;

static void tca_int(void)
{
    s_tca[TCA8418_REG_KEY_LCK_EC] = (uint8_t)s_fifo_n;
    if (s_fifo_n) {
        s_tca[TCA8418_REG_INT_STAT] |= TCA8418_INT_K;
    }
    fake_pin_drive(PIN_KEYPAD_INT,
                   s_tca[TCA8418_REG_INT_STAT] & TCA8418_INT_K ? FAKE_LOW : FAKE_OPEN);
}

static void tca8418(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    if (ntx) {
        s_tca_at = tx[0];
    }
    for (size_t i = 1; i < ntx; i++, s_tca_at++) {
        if (s_tca_at == TCA8418_REG_INT_STAT) {
            s_tca[s_tca_at] &= (uint8_t)~tx[i];
        } else if (s_tca_at < sizeof(s_tca)) {
            s_tca[s_tca_at] = tx[i];
        }
    }
    for (size_t i = 0; i < nrx; i++) {
        if (s_tca_at == TCA8418_REG_KEY_EVENT_A) {
            rx[i] = s_fifo_n ? s_fifo[0] : 0;
            if (s_fifo_n) {
                memmove(s_fifo, s_fifo + 1, (size_t)--s_fifo_n);
            }
        } else {
            rx[i] = s_tca_at < sizeof(s_tca) ? s_tca[s_tca_at++] : 0;
        }
    }
    tca_int();
}

int (*g_fake_i2c)(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx);
uint8_t g_fake_i2c_addr;

int port_i2c(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    int e = 0;
    pthread_mutex_lock(&s_i2c);
    switch (addr) {
    case I2C_ADDR_TSC2007:
        tsc2007(tx, ntx, rx, nrx);
        break;
    case I2C_ADDR_RV3032:
        rv3032(tx, ntx, rx, nrx);
        break;
    case I2C_ADDR_TCA8418:
        tca8418(tx, ntx, rx, nrx);
        break;
    default:
        e = g_fake_i2c && addr == g_fake_i2c_addr ? g_fake_i2c(tx, ntx, rx, nrx) : -1;
    }
    pthread_mutex_unlock(&s_i2c);
    return e;
}

bool port_i2c_there(uint8_t addr)
{
    return port_i2c(addr, NULL, 0, NULL, 0) == 0;
}

void fake_pen(bool down, int x, int y)
{
    pthread_mutex_lock(&s_i2c);
    s_pen_x = x;
    s_pen_y = y;
    pthread_mutex_unlock(&s_i2c);
    fake_pin_drive(PIN_TOUCH_PENIRQ, down ? FAKE_LOW : FAKE_HIGH); /* its own pull-up */
}

static uint8_t bcd(int v)
{
    return (uint8_t)(v / 10 << 4 | v % 10);
}

void fake_rtc_time(int hour, int min, int sec)
{
    s_rtc[RV3032_REG_SECONDS] = bcd(sec);
    s_rtc[RV3032_REG_MINUTES] = bcd(min);
    s_rtc[RV3032_REG_HOURS] = bcd(hour);
    s_rtc[RV3032_REG_WEEKDAY] = 4;
    s_rtc[RV3032_REG_DATE] = bcd(26);
    s_rtc[RV3032_REG_MONTH] = bcd(11);
    s_rtc[RV3032_REG_YEAR] = bcd(26);
}

uint8_t fake_rtc_reg(int reg)
{
    return s_rtc[reg];
}

void fake_key(uint8_t event)
{
    pthread_mutex_lock(&s_i2c);
    if (s_fifo_n < (int)sizeof(s_fifo)) {
        s_fifo[s_fifo_n++] = event;
    }
    tca_int();
    pthread_mutex_unlock(&s_i2c);
}

void fake_tca_input(int pin, bool high)
{
    uint8_t *r = &s_tca[TCA8418_REG_GPIO_DAT_STAT + pin / 8];
    uint8_t bit = (uint8_t)(1u << pin % 8);
    *r = (uint8_t)(high ? *r | bit : *r & ~bit);
}

bool fake_tca_output(int pin)
{
    return s_tca[TCA8418_REG_GPIO_DIR + pin / 8] >> pin % 8 & 1 &&
           s_tca[TCA8418_REG_GPIO_DAT_OUT + pin / 8] >> pin % 8 & 1;
}

/* ---- SPI: the card --------------------------------------------------------------------- */

static sd_fake_t s_card;
static sd_bus_t s_card_bus;

void (*g_fake_spi)(int unit, const uint8_t *tx, size_t n);

void port_spi_open(const port_spi_t *s, uint32_t hz)
{
    (void)s;
    (void)hz;
}

uint32_t port_spi_speed(const port_spi_t *s, uint32_t hz)
{
    if (s->unit == PIN_SD_INST) {
        s_card_bus.set_fast(&s_card, hz > 400000);
    }
    return hz;
}

void port_spi_xfer(const port_spi_t *s, const uint8_t *tx, uint8_t *rx, size_t n, uint8_t fill)
{
    if (s->unit != PIN_SD_INST) {
        if (tx && g_fake_spi) {
            g_fake_spi(s->unit, tx, n);
        }
        if (rx) {
            memset(rx, 0, n); /* no NFC chip */
        }
        return;
    }
    static __thread uint8_t f[4096];
    if (!tx) {
        memset(f, fill, sizeof(f));
    }
    if (!fake_pin_is(PIN_SD_PWR)) {
        must(EIO, "the card is talked to without power");
    }
    for (size_t at = 0; at < n; at += sizeof(f)) {
        size_t part = n - at < sizeof(f) ? n - at : sizeof(f);
        s_card_bus.select(&s_card, !fake_pin_is(PIN_SD_CS));
        s_card_bus.xfer(&s_card, tx ? tx + at : f, rx ? rx + at : NULL, part);
    }
}

void port_spi_close(const port_spi_t *s)
{
    port_pin(s->sck, PORT_FLOAT);
    port_pin(s->mosi, PORT_FLOAT);
    port_pin(s->miso, PORT_FLOAT);
}

/* ---- Serial ports ------------------------------------------------------------------------ */

static port_uart_t *s_uart[4];
static char s_sent[4][256];
static size_t s_sent_n[4];

bool port_uart_open(port_uart_t *u, uint32_t baud)
{
    (void)baud;
    if (!u->open) {
        u->rx_head = u->rx_tail = u->tx_head = u->tx_tail = 0;
        u->told = false;
    }
    u->open = true;
    s_uart[u->unit] = u;
    return true;
}

int port_uart_write(port_uart_t *u, const uint8_t *data, int len)
{
    if (!u->open) {
        return 0;
    }
    for (int i = 0; i < len && s_sent_n[u->unit] < sizeof(s_sent[0]); i++) {
        s_sent[u->unit][s_sent_n[u->unit]++] = (char)data[i];
    }
    return len;
}

int port_uart_read(port_uart_t *u, uint8_t *buf, int cap)
{
    int n = 0;
    while (n < cap && u->rx_tail != u->rx_head) {
        buf[n++] = u->rxbuf[u->rx_tail++ & (u->rxsize - 1)];
    }
    if (u->rx_tail == u->rx_head) {
        u->told = false;
    }
    return n;
}

void port_uart_close(port_uart_t *u)
{
    u->open = false;
    port_pin(u->tx, PORT_FLOAT);
    port_pin(u->rx, PORT_FLOAT);
}

void fake_uart_rx(int unit, const char *s)
{
    port_uart_t *u = s_uart[unit];
    if (!u || !u->open) {
        return;
    }
    for (; *s; s++) {
        if (u->rx_head - u->rx_tail < u->rxsize) {
            u->rxbuf[u->rx_head++ & (u->rxsize - 1)] = (uint8_t)*s;
        }
    }
    if (!u->told) {
        u->told = true;
        u->arrived(u->ctx, (int)(u->rx_head - u->rx_tail));
    }
}

size_t fake_uart_tx(int unit, char *out, size_t cap)
{
    size_t n = s_sent_n[unit] < cap ? s_sent_n[unit] : cap;
    memcpy(out, s_sent[unit], n);
    s_sent_n[unit] = 0;
    return n;
}

/* ---- The display's bus, analog ------------------------------------------------------------- */

unsigned g_fake_pwm_duty;
unsigned g_fake_sout_bytes;
uint8_t g_fake_sout[32768];
size_t g_fake_sout_n;
unsigned g_fake_sout_us;
static const uint8_t *s_sout_data; /* on its way: read only when it is out */
static size_t s_sout_left;
static int s_adc[PINS];

bool port_sout_open(int clk, int data, uint32_t hz)
{
    (void)clk;
    (void)data;
    (void)hz;
    return true;
}

void port_sout_send(const uint8_t *data, size_t n)
{
    port_sout_wait();
    if (!fake_pin_is(PIN_LCD_SCS)) {
        fprintf(stderr, "port_fake: sending to a display that is not selected\n");
        abort();
    }
    s_sout_data = data;
    s_sout_left = n;
}

void port_sout_wait(void)
{
    if (!s_sout_data) {
        return;
    }
    usleep(g_fake_sout_us);
    if (!fake_pin_is(PIN_LCD_SCS)) {
        fprintf(stderr, "port_fake: the display was deselected in the middle of a frame\n");
        abort();
    }
    size_t at = g_fake_sout_n;
    if (at + s_sout_left <= sizeof(g_fake_sout)) {
        memcpy(g_fake_sout + at, s_sout_data, s_sout_left);
        g_fake_sout_n = at + s_sout_left;
    }
    g_fake_sout_bytes += (unsigned)s_sout_left;
    s_sout_data = NULL;
}

void port_pwm(int pin, uint32_t hz, unsigned duty)
{
    (void)pin;
    (void)hz;
    g_fake_pwm_duty = duty;
}

int port_adc_mv(int pin)
{
    /* The divider and the wheel are fed only while they are read. */
    return fake_pin_is(PIN_SENSE_EN) ? s_adc[pin] : 0;
}

void fake_adc(int pin, int mv)
{
    s_adc[pin] = mv;
}

/* ---- Flash, memory, chance ----------------------------------------------------------------- */

static uint8_t s_flash[1024 * 1024];

uint32_t port_flash_size(void)
{
    return sizeof(s_flash);
}

void port_flash_read(uint32_t off, void *buf, size_t n)
{
    memcpy(buf, s_flash + off, n);
}

bool port_flash_write(uint32_t off, const void *buf, size_t n)
{
    const uint8_t *b = buf;
    if (off % PORT_FLASH_PAGE || n % PORT_FLASH_PAGE) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (b[i] & ~s_flash[off + i]) {
            return false; /* not erased before */
        }
        s_flash[off + i] &= b[i];
    }
    return true;
}

bool port_flash_erase(uint32_t off, size_t n)
{
    if (off % PORT_FLASH_SECTOR || n % PORT_FLASH_SECTOR) {
        return false;
    }
    memset(s_flash + off, 0xFF, n);
    return true;
}

/* ---- Firmware updates: a small fake slot ---- */

static uint8_t s_fw[64 * 1024];
static bool s_fw_trial;

uint32_t port_fw_slot(void)
{
    return sizeof(s_fw);
}

bool port_fw_trial(void)
{
    return s_fw_trial;
}

bool port_fw_erase(uint32_t off, size_t n)
{
    if (off % PORT_FLASH_SECTOR || n % PORT_FLASH_SECTOR || off + n > sizeof(s_fw)) {
        return false;
    }
    memset(s_fw + off, 0xFF, n);
    return true;
}

bool port_fw_write(uint32_t off, const void *buf, size_t n)
{
    if (off % PORT_FLASH_PAGE || n % PORT_FLASH_PAGE || off + n > sizeof(s_fw)) {
        return false;
    }
    const uint8_t *b = buf;
    for (size_t i = 0; i < n; i++) {
        s_fw[off + i] &= b[i];
    }
    return true;
}

void port_fw_read(uint32_t off, void *buf, size_t n)
{
    memcpy(buf, s_fw + off, n);
}

void port_fw_start(void)
{
    exit(3);
}

bool port_fw_keep(void)
{
    s_fw_trial = false;
    return true;
}

bool port_big_ok(const void *p, size_t n)
{
    (void)p;
    (void)n;
    return true;
}

size_t port_big_size(void)
{
    return 16u << 20;
}

uint32_t port_random(void)
{
    uint32_t v = 0;
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(&v, sizeof(v), 1, f) != 1) {
        must(EIO, "/dev/urandom");
    }
    fclose(f);
    return v;
}

void port_code_written(void) {}

/* ---- Turning off --------------------------------------------------------------------------- */

int g_fake_off_calls, g_fake_off_lines, g_fake_off_pins[8];

int port_wake_lines(void)
{
    return 4;
}

int port_off(const port_wake_line_t *line, int n, uint32_t timer_ms)
{
    (void)timer_ms;
    g_fake_off_calls++;
    g_fake_off_lines = n;
    for (int i = 0; i < n; i++) {
        g_fake_off_pins[i] = line[i].pin;
    }
    return -1; /* a PC can't: the caller undoes it all */
}

int port_woke_by(void)
{
    return PORT_WOKE_COLD;
}

/* ---- The console --------------------------------------------------------------------------- */

static const char *volatile s_typed = "";

static bool img_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t n)
{
    (void)ctx;
    memcpy(buf, s_card.data + (size_t)lba * 512, (size_t)n * 512);
    return true;
}

static bool img_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t n)
{
    (void)ctx;
    memcpy(s_card.data + (size_t)lba * 512, buf, (size_t)n * 512);
    return true;
}

static bool img_sync(void *ctx)
{
    (void)ctx;
    return true;
}

void fake_card_format(void)
{
    fat_blk_t b = {NULL, img_read, img_write, img_sync, s_card.sectors};
    must(fat_vol_format(FAT_VOL_SD, &b, false, 0, NULL), "formatting the card");
}

void fake_type(const char *s)
{
    s_typed = s;
}

int port_getchar(void)
{
    while (!*s_typed) {
        port_sleep_ms(5);
    }
    return *s_typed++;
}

bool port_console_wait(unsigned ms)
{
    (void)ms;
    return true;
}

void port_restart(void)
{
    exit(3);
}

void port_bootloader(void)
{
    exit(3);
}

void port_status(void) {}

/* The PC's board: g_fake_wake_note pretends the start was a wake (bring-up's card run). */
const char *g_fake_wake_note;
int port_wake_note(char *out, int cap)
{
    const char *n = g_fake_wake_note ? g_fake_wake_note : "";
    snprintf(out, (size_t)cap, "%s", n);
    int len = (int)strlen(n);
    return len < cap ? len : cap - 1;
}

void port_help(void) {}

bool port_command(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return false;
}

void fake_board_start(void)
{
    memset(s_flash, 0xFF, sizeof(s_flash));
    fake_pin_drive(PIN_TOUCH_PENIRQ, FAKE_HIGH);
    fake_rtc_time(9, 41, 0);
    fake_tca_input(TCA_CHG_STAT1, true); /* not charging, nothing plugged in */
    fake_tca_input(TCA_CHG_STAT2, true);
#ifdef TCA_EXP_DET
    fake_tca_input(TCA_EXP_DET, true); /* no module; its INT and the clock's INT idle high */
    fake_tca_input(TCA_EXP_INT, true);
    fake_tca_input(TCA_RTC_INT, true);
#endif
    sd_fake_init(&s_card, FAKE_SDHC, 131072);
    s_card_bus = sd_fake_bus(&s_card);
#ifdef TCA_SD_DET
    fake_tca_input(TCA_SD_DET, false); /* a card is in */
#else
    fake_pin_drive(PIN_SD_DET, FAKE_LOW); /* a card is in */
#endif
}

/* ---- I2S out: the test plays halves with fake_i2s_run() ---------------------------------- */

static int16_t *s_i2s_ring;
static unsigned s_i2s_frames, s_i2s_half;
static void (*s_i2s_cb)(int which);
uint32_t g_fake_i2s_rate;
uint64_t g_fake_i2s_sum; /* of |sample| over every frame "played" */

bool port_i2s_open(int bclk, int lrclk, int data, uint32_t rate, int16_t *ring, unsigned frames,
                   void (*half)(int which))
{
    (void)data;
    if (lrclk != bclk + 1 || !ring || frames < 2 || !half) {
        return false;
    }
    s_i2s_ring = ring;
    s_i2s_frames = frames;
    s_i2s_cb = half;
    s_i2s_half = 0;
    g_fake_i2s_rate = rate;
    return true;
}

void port_i2s_close(void)
{
    s_i2s_ring = NULL;
    g_fake_i2s_rate = 0;
}

int fake_i2s_run(int halves)
{
    int n = 0;
    for (; n < halves && s_i2s_ring; n++) {
        unsigned h = s_i2s_frames / 2;
        const int16_t *p = s_i2s_ring + (size_t)s_i2s_half * h * 2;
        for (unsigned i = 0; i < h * 2; i++) {
            g_fake_i2s_sum += (uint64_t)(p[i] < 0 ? -p[i] : p[i]);
        }
        s_i2s_cb((int)s_i2s_half);
        s_i2s_half ^= 1;
    }
    return n;
}
