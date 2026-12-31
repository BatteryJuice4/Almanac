/*
 * port.c — hal/port.h on the ESP32-S3, with ESP-IDF 5.5: time, tasks, pins, SPI, the display's
 * bus, UART, PWM, ADC, flash, PSRAM, turning off and the console. The I2C bus is i2c.c.
 *
 * A trial port (docs/porting.md "The ESP32-S3 port"): it compiles and links, and nothing
 * more is known. UNTESTED ON HARDWARE.
 *
 * Cores: ESP-IDF's radio runs on core 0, so the OS and every pin's interrupt are on core 1
 * (sdkconfig.defaults starts app_main there).
 *
 * SPI: the chip has two blocks for parts to use. Unit 0 is SPI2; unit 1 is SPI3, which the
 * one-way display bus (port_sout_*) takes when there is a memory LCD (pins.json "sout").
 */
#include <stdio.h>
#include <string.h>

#include "boot.h"
#include "bootloader_random.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/rtc_io.h"
#include "driver/spi_master.h"
#include "driver/uart.h"
#include "driver/uart_select.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_partition.h"
#include "esp_psram.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "hal.h"
#include "os/sha256.h"
#include "port.h"
#include "xpin.h"
#include "port_s3.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/soc_caps.h"

#define TAG     "s3"
#define OS_CORE 1

/* ---- Time ------------------------------------------------------------------------------ */

uint64_t port_time_us(void)
{
    return (uint64_t)esp_timer_get_time();
}

void port_sleep_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) ? pdMS_TO_TICKS(ms) : 1);
}

void port_spin_us(unsigned us)
{
    esp_rom_delay_us(us);
}

/* ---- Tasks, locks and signals ---------------------------------------------------------- */

#define TASKS 12

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static struct {
    bool used;
    void (*fn)(void *);
    void *arg;
    TaskHandle_t handle; /* (port_task_stacks) */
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
    /* ESP-IDF counts stacks in bytes */
    bool work = prio == PORT_PRIO_WORK; /* background work: on the other core */
    if (xTaskCreatePinnedToCore(task_main, name, stack_bytes, (void *)(uintptr_t)i,
                                tskIDLE_PRIORITY + (work ? 1 : (UBaseType_t)prio), &s_tasks[i].handle,
                                work ? 1 - OS_CORE : OS_CORE) != pdPASS) {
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
        out[n].free_min = (unsigned)uxTaskGetStackHighWaterMark(h) * 1u;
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
    if (l) {
        xSemaphoreTake((SemaphoreHandle_t)l, portMAX_DELAY);
    }
}

bool port_trylock(port_lock_t l)
{
    return !l || xSemaphoreTake((SemaphoreHandle_t)l, 0) == pdTRUE;
}

void port_unlock(port_lock_t l)
{
    if (l) {
        xSemaphoreGive((SemaphoreHandle_t)l);
    }
}

port_sem_t port_sem_new(void)
{
    return xSemaphoreCreateBinary();
}

void port_sem_give(port_sem_t s)
{
    if (xPortInIsrContext()) {
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR((SemaphoreHandle_t)s, &woken);
        if (woken) {
            portYIELD_FROM_ISR();
        }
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
    portENTER_CRITICAL_SAFE(&s_mux);
    return 0; /* the interrupt level is kept in the lock */
}

void port_critical_exit(uint32_t state)
{
    (void)state;
    portEXIT_CRITICAL_SAFE(&s_mux);
}

/* ---- Pins ------------------------------------------------------------------------------ */

static uint8_t s_mode[GPIO_NUM_MAX]; /* port_pin_mode_t: for turning off */
static struct {
    uint8_t when;
    void (*fn)(int pin);
} s_watch[GPIO_NUM_MAX];

void port_pin(int pin, port_pin_mode_t mode)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_mode(pin - PORT_XPIN_BASE, mode);
        return;
    }
    gpio_num_t p = (gpio_num_t)pin;
    bool out = mode == PORT_LOW || mode == PORT_HIGH;
    if (out) {
        gpio_set_level(p, mode == PORT_HIGH); /* the level first, so the pin never glitches */
    }
    gpio_config_t c = {
        .pin_bit_mask = 1ull << pin,
        .mode = out ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_INPUT,
        .pull_up_en = mode == PORT_PULLUP ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = mode == PORT_PULLDOWN ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&c);
    gpio_hold_dis(p); /* held since turning off (port_off) */
    s_mode[pin] = (uint8_t)mode;
}

void port_pin_set(int pin, bool high)
{
    if (pin >= PORT_XPIN_BASE) {
        xpin_set(pin - PORT_XPIN_BASE, high);
        return;
    }
    gpio_set_level((gpio_num_t)pin, high);
    s_mode[pin] = high ? PORT_HIGH : PORT_LOW;
}

bool port_pin_get(int pin)
{
    if (pin >= PORT_XPIN_BASE) {
        return xpin_get(pin - PORT_XPIN_BASE);
    }
    return gpio_get_level((gpio_num_t)pin) != 0;
}

static void pin_irq(void *arg)
{
    int pin = (int)(intptr_t)arg;
    if (s_watch[pin].when & (PORT_ONCE | PORT_IS_LOW)) {
        gpio_intr_disable((gpio_num_t)pin);
    }
    s_watch[pin].fn(pin);
}

bool port_pin_watch(int pin, unsigned when, void (*fn)(int pin))
{
    if (pin >= PORT_XPIN_BASE) {
        return false;
    }
    s_watch[pin].when = (uint8_t)when;
    s_watch[pin].fn = fn;
    return gpio_isr_handler_add((gpio_num_t)pin, pin_irq, (void *)(intptr_t)pin) == ESP_OK &&
           gpio_intr_disable((gpio_num_t)pin) == ESP_OK; /* adding it turned it on */
}

void port_pin_watch_on(int pin, bool on)
{
    if (pin >= PORT_XPIN_BASE) {
        return;
    }
    if (!s_watch[pin].fn) {
        return;
    }
    if (!on) {
        gpio_intr_disable((gpio_num_t)pin);
        return;
    }
    unsigned w = s_watch[pin].when;
    /* here, not in port_pin_watch(): port_pin() in between takes the type away */
    gpio_set_intr_type((gpio_num_t)pin, w & PORT_IS_LOW ? GPIO_INTR_LOW_LEVEL
                                        : (w & PORT_FALLS) && (w & PORT_RISES) ? GPIO_INTR_ANYEDGE
                                        : w & PORT_FALLS                       ? GPIO_INTR_NEGEDGE
                                                                               : GPIO_INTR_POSEDGE);
    gpio_intr_enable((gpio_num_t)pin); /* forgets what happened before */
}

/* ---- SPI ------------------------------------------------------------------------------- */

#define SPI_UNITS 2
#define SPI_CHUNK 1024 /* through buffers the DMA can reach; the caller's may be in PSRAM */

static spi_device_handle_t s_spi[SPI_UNITS];
static DMA_ATTR uint8_t s_spi_tx[SPI_UNITS][SPI_CHUNK], s_spi_rx[SPI_UNITS][SPI_CHUNK];

static spi_host_device_t host_of(int unit)
{
    return unit ? SPI3_HOST : SPI2_HOST;
}

static uint32_t spi_attach(const port_spi_t *s, uint32_t hz)
{
    if (s_spi[s->unit]) {
        spi_bus_remove_device(s_spi[s->unit]);
        s_spi[s->unit] = NULL;
    }
    spi_device_interface_config_t d = {
        .mode = (uint8_t)s->mode,
        .clock_speed_hz = (int)hz,
        .spics_io_num = -1, /* the caller's */
        .queue_size = 1,
    };
    if (spi_bus_add_device(host_of(s->unit), &d, &s_spi[s->unit]) != ESP_OK) {
        LOG_E(TAG, "SPI %d can't be set up", s->unit);
        return 0;
    }
    int khz = 0;
    spi_device_get_actual_freq(s_spi[s->unit], &khz);
    return (uint32_t)khz * 1000u;
}

void port_spi_open(const port_spi_t *s, uint32_t hz)
{
    spi_bus_config_t b = {
        .sclk_io_num = s->sck,
        .mosi_io_num = s->mosi,
        .miso_io_num = s->miso, /* PORT_NO_PIN is ESP-IDF's -1 too */
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = SPI_CHUNK,
    };
    if (spi_bus_initialize(host_of(s->unit), &b, SPI_DMA_CH_AUTO) != ESP_OK) {
        LOG_E(TAG, "SPI %d is in use", s->unit);
        return;
    }
    spi_attach(s, hz);
}

uint32_t port_spi_speed(const port_spi_t *s, uint32_t hz)
{
    return spi_attach(s, hz);
}

void port_spi_xfer(const port_spi_t *s, const uint8_t *tx, uint8_t *rx, size_t n, uint8_t fill)
{
    if (!s_spi[s->unit]) {
        if (rx) {
            memset(rx, 0xFF, n);
        }
        return;
    }
    uint8_t *out = s_spi_tx[s->unit], *in = s_spi_rx[s->unit];
    while (n > 0) {
        size_t k = n < SPI_CHUNK ? n : SPI_CHUNK;
        if (tx) {
            memcpy(out, tx, k);
            tx += k;
        } else {
            memset(out, fill, k);
        }
        spi_transaction_t t = {.length = k * 8, .tx_buffer = out, .rx_buffer = rx ? in : NULL};
        if (k < 32) {
            spi_device_polling_transmit(s_spi[s->unit], &t); /* no task switch for a few bytes */
        } else {
            spi_device_transmit(s_spi[s->unit], &t);
        }
        if (rx) {
            memcpy(rx, in, k);
            rx += k;
        }
        n -= k;
    }
}

void port_spi_close(const port_spi_t *s)
{
    if (s_spi[s->unit]) {
        spi_bus_remove_device(s_spi[s->unit]);
        s_spi[s->unit] = NULL;
        spi_bus_free(host_of(s->unit));
    }
    port_pin(s->sck, PORT_FLOAT);
    port_pin(s->mosi, PORT_FLOAT);
    if (s->miso != PORT_NO_PIN) {
        port_pin(s->miso, PORT_FLOAT);
    }
}

/* ---- The display's one-way bus: SPI3, least significant bit first ----------------------- */

#define SOUT_HOST SPI3_HOST
#define SOUT_MAX  (32 * 1024)

static spi_device_handle_t s_sout;
static spi_transaction_t s_sending;
static bool s_in_flight;

bool port_sout_open(int clk, int data, uint32_t hz)
{
    if (s_sout) {
        return true;
    }
    spi_bus_config_t b = {.sclk_io_num = clk, .mosi_io_num = data, .miso_io_num = -1,
                          .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = SOUT_MAX};
    spi_device_interface_config_t d = {.mode = 0, .clock_speed_hz = (int)hz, .spics_io_num = -1,
                                       .queue_size = 1, .flags = SPI_DEVICE_BIT_LSBFIRST};
    if (spi_bus_initialize(SOUT_HOST, &b, SPI_DMA_CH_AUTO) != ESP_OK ||
        spi_bus_add_device(SOUT_HOST, &d, &s_sout) != ESP_OK) {
        LOG_E(TAG, "the display's bus can't be set up: does another part use SPI 1?");
        return false;
    }
    return true;
}

void port_sout_wait(void)
{
    spi_transaction_t *t;
    if (s_in_flight) {
        spi_device_get_trans_result(s_sout, &t, portMAX_DELAY);
        s_in_flight = false;
    }
}

/* I2S out (HAL_VERSION 5), for an audio DAC part: not yet in this trial port (the chip's I2S block would do it). */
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

void port_sout_send(const uint8_t *data, size_t n)
{
    port_sout_wait();
    if (!s_sout || n == 0) {
        return;
    }
    s_sending = (spi_transaction_t){.length = n * 8, .tx_buffer = data};
    s_in_flight = spi_device_queue_trans(s_sout, &s_sending, portMAX_DELAY) == ESP_OK;
}

/* ---- UART: ESP-IDF's driver has its own buffers, so the caller's are not used ------------ */

static port_uart_t *s_uart[SOC_UART_HP_NUM];

static void uart_told(uart_port_t unit, uart_select_notif_t what, BaseType_t *woken)
{
    (void)woken;
    port_uart_t *u = s_uart[unit];
    if (u && what == UART_SELECT_READ_NOTIF && !u->told) {
        u->told = true;
        u->arrived(u->ctx, 1);
    }
}

bool port_uart_open(port_uart_t *u, uint32_t baud)
{
    uart_port_t h = (uart_port_t)u->unit;
    if (baud == 0 || u->unit >= SOC_UART_HP_NUM || (s_uart[h] && s_uart[h] != u)) {
        return false; /* another part has this UART open */
    }
    if (u->open) {
        return uart_set_baudrate(h, baud) == ESP_OK;
    }
    uart_config_t c = {.baud_rate = (int)baud, .data_bits = UART_DATA_8_BITS,
                       .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
                       .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    /* the driver wants more than the chip's own 128 bytes each way */
    int rx = u->rxsize > 256 ? (int)u->rxsize : 256, tx = u->txsize > 256 ? (int)u->txsize : 256;
    if (uart_driver_install(h, rx, tx, 0, NULL, 0) != ESP_OK) {
        return false;
    }
    if (uart_param_config(h, &c) != ESP_OK ||
        uart_set_pin(h, u->tx, u->rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        uart_driver_delete(h);
        return false;
    }
    u->told = false;
    s_uart[h] = u;
    u->open = true;
    uart_set_select_notif_callback(h, uart_told);
    return true;
}

void port_uart_close(port_uart_t *u)
{
    if (!u->open) {
        return;
    }
    u->open = false;
    uart_set_select_notif_callback((uart_port_t)u->unit, NULL);
    uart_driver_delete((uart_port_t)u->unit);
    s_uart[u->unit] = NULL;
    port_pin(u->tx, PORT_FLOAT);
    port_pin(u->rx, PORT_FLOAT);
}

int port_uart_write(port_uart_t *u, const uint8_t *data, int len)
{
    size_t room = 0;
    if (!u->open || len <= 0 || uart_get_tx_buffer_free_size((uart_port_t)u->unit, &room) != ESP_OK) {
        return 0;
    }
    size_t n = (size_t)len < room ? (size_t)len : room; /* more would wait */
    int r = n ? uart_write_bytes((uart_port_t)u->unit, data, n) : 0;
    return r > 0 ? r : 0;
}

int port_uart_read(port_uart_t *u, uint8_t *buf, int cap)
{
    if (!u->open || cap <= 0) {
        return 0;
    }
    int r = uart_read_bytes((uart_port_t)u->unit, buf, (uint32_t)cap, 0);
    if (r < cap) {
        u->told = false; /* empty: the next byte tells again */
        size_t more = 0;
        if (uart_get_buffered_data_len((uart_port_t)u->unit, &more) == ESP_OK && more > 0 &&
            !u->told) { /* one that came just before that line */
            u->told = true;
            u->arrived(u->ctx, (int)more);
        }
    }
    return r > 0 ? r : 0;
}

/* ---- Analog ---------------------------------------------------------------------------- */

#define PWMS 4 /* one timer each, so each can have its own frequency */

void port_pwm(int pin, uint32_t hz, unsigned duty)
{
    static struct {
        int pin;
        uint32_t hz, bits;
    } pwm[PWMS] = {{-1, 0, 0}, {-1, 0, 0}, {-1, 0, 0}, {-1, 0, 0}};
    int i = 0;
    while (i < PWMS && pwm[i].pin != pin && pwm[i].pin >= 0) {
        i++;
    }
    if (i == PWMS) {
        LOG_E(TAG, "no PWM left for pin %d", pin);
        return;
    }
    if (duty == 0 || hz == 0) {
        if (pwm[i].hz) {
            ledc_stop(LEDC_LOW_SPEED_MODE, (ledc_channel_t)i, 0);
            pwm[i].hz = 0;
        }
        port_pin(pin, PORT_LOW);
        return;
    }
    pwm[i].pin = pin;
    if (pwm[i].hz != hz) {
        pwm[i].bits = ledc_find_suitable_duty_resolution(80000000u, hz);
        ledc_timer_config_t t = {.speed_mode = LEDC_LOW_SPEED_MODE,
                                 .duty_resolution = (ledc_timer_bit_t)pwm[i].bits,
                                 .timer_num = (ledc_timer_t)i, .freq_hz = hz,
                                 .clk_cfg = LEDC_USE_APB_CLK};
        ledc_channel_config_t c = {.gpio_num = pin, .speed_mode = LEDC_LOW_SPEED_MODE,
                                   .channel = (ledc_channel_t)i, .timer_sel = (ledc_timer_t)i};
        if (ledc_timer_config(&t) != ESP_OK || ledc_channel_config(&c) != ESP_OK) {
            LOG_E(TAG, "no PWM at %lu Hz", (unsigned long)hz);
            return;
        }
        pwm[i].hz = hz;
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)i,
                  (uint32_t)(((uint64_t)duty << pwm[i].bits) / 65535u));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, (ledc_channel_t)i);
}

static port_lock_t s_adc_lock;

int port_adc_mv(int pin)
{
    static adc_oneshot_unit_handle_t unit[2];
    static adc_cali_handle_t cali[2];
    adc_unit_t u;
    adc_channel_t ch;
    if (adc_oneshot_io_to_channel(pin, &u, &ch) != ESP_OK) {
        return -1;
    }
    int sum = -1;
    port_lock(s_adc_lock);
    if (!unit[u]) {
        adc_oneshot_unit_init_cfg_t c = {.unit_id = u};
        adc_cali_curve_fitting_config_t k = {.unit_id = u, .atten = ADC_ATTEN_DB_12,
                                             .bitwidth = ADC_BITWIDTH_DEFAULT};
        if (adc_oneshot_new_unit(&c, &unit[u]) == ESP_OK) {
            adc_cali_create_scheme_curve_fitting(&k, &cali[u]);
        }
    }
    adc_oneshot_chan_cfg_t cc = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    if (unit[u] && cali[u] && adc_oneshot_config_channel(unit[u], ch, &cc) == ESP_OK) {
        int n = 0, total = 0;
        for (int i = 0; i < 16; i++) {
            int mv;
            if (adc_oneshot_get_calibrated_result(unit[u], cali[u], ch, &mv) == ESP_OK) {
                total += mv;
                n++;
            }
        }
        sum = n ? total / n : -1;
    }
    port_unlock(s_adc_lock);
    return sum;
}

/* ---- Flash: the partition "flash" (idf/partitions.csv) ---------------------------------- */

static const esp_partition_t *fs_area(void)
{
    static const esp_partition_t *p;
    if (!p) {
        p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "flash");
    }
    return p;
}

uint32_t port_flash_size(void)
{
    return fs_area() ? fs_area()->size : 0;
}

void port_flash_read(uint32_t off, void *buf, size_t n)
{
    if (!fs_area() || esp_partition_read(fs_area(), off, buf, n) != ESP_OK) {
        memset(buf, 0xFF, n);
    }
}

bool port_flash_write(uint32_t off, const void *buf, size_t n)
{
    return fs_area() && esp_partition_write(fs_area(), off, buf, n) == ESP_OK;
}

bool port_flash_erase(uint32_t off, size_t n)
{
    return fs_area() && esp_partition_erase_range(fs_area(), off, n) == ESP_OK;
}


/* ---- Firmware updates (HAL_VERSION 6): none yet (ESP-IDF has its own OTA slots: esp_ota_*) ---- */

uint32_t port_fw_slot(void)
{
    return 0; /* TODO: an "ota_1" partition and esp_ota_begin/write/set_boot_partition */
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

/* ---- Memory, chance, native code -------------------------------------------------------- */

bool port_big_ok(const void *p, size_t n)
{
    return esp_psram_is_initialized() && esp_ptr_external_ram(p) &&
           esp_ptr_external_ram((const uint8_t *)p + n - 1);
}

size_t port_big_size(void)
{
    return esp_psram_is_initialized() ? esp_psram_get_size() : 0;
}

/* Without a radio running, esp_random() alone is not good enough for keys (ESP-IDF's
 * "Random Number Generation"). So 32 bytes are taken at the start with the converter's noise
 * switched on, and every answer is a hash of them, a counter and esp_random(). */
static uint8_t s_seed[32];

uint32_t port_random(void)
{
    static uint32_t count;
    struct {
        uint8_t seed[32];
        uint32_t count, now;
    } in;
    memcpy(in.seed, s_seed, sizeof(in.seed));
    uint32_t st = port_critical_enter();
    in.count = count++;
    port_critical_exit(st);
    in.now = esp_random();
    uint8_t out[32];
    sha256_t h;
    sha256_init(&h);
    sha256_update(&h, &in, sizeof(in));
    sha256_final(&h, out);
    uint32_t r;
    memcpy(&r, out, sizeof(r));
    return r;
}

void port_code_written(void)
{
    /* no native apps on this chip: they are Arm Cortex-M33 code */
}

/* ---- Turning off: deep sleep -------------------------------------------------------------
 *
 * Two ways for a pin to wake it, both only on GPIO 0-21: one pin at either level (ext0), and
 * any number of pins that all wake at the same level (ext1). So of the lines that wake high
 * and those that wake low, one kind must be a single pin. */

#define WAKES 8

typedef struct {
    uint32_t magic;
    int8_t pin[WAKES];
    int8_t single; /* the line on ext0, or -1 */
} s_off_t;
static RTC_NOINIT_ATTR s_off_t s_off;
#define OFF_MAGIC 0x53334F46u

int port_wake_lines(void)
{
    return WAKES;
}

static bool single_line(const port_wake_line_t *line, int n, bool high, int *which)
{
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (line[i].high == high) {
            *which = i;
            found++;
        }
    }
    return found == 1;
}

int port_off(const port_wake_line_t *line, int n, uint32_t timer_ms)
{
    int single = -1, highs = 0;
    for (int i = 0; i < n; i++) {
        if (!rtc_gpio_is_valid_gpio((gpio_num_t)line[i].pin)) {
            LOG_E(TAG, "pin %d can't wake this chip", line[i].pin);
            return -1;
        }
        highs += line[i].high;
    }
    if (highs && highs < n && !single_line(line, n, true, &single) &&
        !single_line(line, n, false, &single)) {
        LOG_E(TAG, "too many wake lines of both kinds");
        return -2;
    }
    uint64_t mask = 0;
    s_off.magic = OFF_MAGIC;
    s_off.single = (int8_t)single;
    for (int i = 0; i < n && i < WAKES; i++) {
        gpio_num_t p = (gpio_num_t)line[i].pin;
        s_off.pin[i] = (int8_t)p;
        rtc_gpio_init(p); /* from now on it is the sleeping chip's */
        rtc_gpio_set_direction(p, RTC_GPIO_MODE_INPUT_ONLY);
        if (s_mode[p] == PORT_PULLUP) {
            rtc_gpio_pullup_en(p);
        } else {
            rtc_gpio_pullup_dis(p);
        }
        if (s_mode[p] == PORT_PULLDOWN) {
            rtc_gpio_pulldown_en(p);
        } else {
            rtc_gpio_pulldown_dis(p);
        }
        if (i != single) {
            mask |= 1ull << p;
        }
    }
    /* the pull-ups need it on */
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_err_t e = ESP_OK;
    if (mask) {
        bool high = single >= 0 ? !line[single].high : highs > 0;
        e = esp_sleep_enable_ext1_wakeup_io(mask, high ? ESP_EXT1_WAKEUP_ANY_HIGH
                                                       : ESP_EXT1_WAKEUP_ANY_LOW);
    }
    if (e == ESP_OK && single >= 0) {
        e = esp_sleep_enable_ext0_wakeup((gpio_num_t)line[single].pin, line[single].high);
    }
    if (e == ESP_OK && timer_ms) {
        e = esp_sleep_enable_timer_wakeup((uint64_t)timer_ms * 1000u);
    }
    /* Pins would float in deep sleep: what is driven (power switches) stays driven. */
    for (int p = 0; p < GPIO_NUM_MAX; p++) {
        if (GPIO_IS_VALID_OUTPUT_GPIO(p) && (s_mode[p] == PORT_LOW || s_mode[p] == PORT_HIGH)) {
            gpio_hold_en((gpio_num_t)p);
        }
    }
    gpio_deep_sleep_hold_en();
    if (e == ESP_OK) {
        e = esp_deep_sleep_try_to_start(); /* returns only if it did not */
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    gpio_deep_sleep_hold_dis();
    for (int p = 0; p < GPIO_NUM_MAX; p++) {
        if (GPIO_IS_VALID_OUTPUT_GPIO(p)) {
            gpio_hold_dis((gpio_num_t)p);
        }
    }
    for (int i = 0; i < n; i++) {
        rtc_gpio_deinit((gpio_num_t)line[i].pin);
        port_pin(line[i].pin, (port_pin_mode_t)s_mode[line[i].pin]);
    }
    s_off.magic = 0;
    return e == ESP_OK ? -3 : e;
}

static int s_woke = PORT_WOKE_COLD;

int port_woke_by(void)
{
    return s_woke;
}

static void read_wake(void)
{
    if (s_off.magic != OFF_MAGIC) {
        return;
    }
    esp_sleep_wakeup_cause_t c = esp_sleep_get_wakeup_cause();
    if (c == ESP_SLEEP_WAKEUP_TIMER) {
        s_woke = PORT_WOKE_TIMER;
    } else if (c == ESP_SLEEP_WAKEUP_EXT0) {
        s_woke = s_off.single;
    } else if (c == ESP_SLEEP_WAKEUP_EXT1) {
        uint64_t st = esp_sleep_get_ext1_wakeup_status();
        s_woke = PORT_WOKE_OTHER;
        for (int i = 0; i < WAKES; i++) {
            if (i != s_off.single && s_off.pin[i] >= 0 && (st >> s_off.pin[i] & 1)) {
                s_woke = i;
                break;
            }
        }
    } else if (c != ESP_SLEEP_WAKEUP_UNDEFINED) {
        s_woke = PORT_WOKE_OTHER;
    }
    for (int i = 0; i < WAKES; i++) {
        if (s_woke != PORT_WOKE_COLD && s_off.pin[i] >= 0) {
            rtc_gpio_deinit((gpio_num_t)s_off.pin[i]);
        }
    }
}

/* ---- The console: the chip's own USB serial port ----------------------------------------- */

int port_getchar(void)
{
    uint8_t c;
    while (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) {
    }
    return c;
}

bool port_console_wait(unsigned ms)
{
    for (unsigned t = 0; !usb_serial_jtag_is_connected(); t += 50) {
        if (t >= ms) {
            return false;
        }
        port_sleep_ms(50);
    }
    return true;
}

void port_restart(void)
{
    esp_restart();
}

void port_bootloader(void)
{
    REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}

void port_status(void)
{
    printf("free: %u bytes of fast memory (largest piece %u)\n",
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

/* No deepest sleep that restarts the chip on this port yet. */
int port_wake_note(char *out, int cap)
{
    if (cap > 0) {
        out[0] = '\0';
    }
    return 0;
}

void port_help(void)
{
}

bool port_command(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return false;
}

/* ---- Starting up ------------------------------------------------------------------------- */

void app_main(void) /* the kernel is running already */
{
    usb_serial_jtag_driver_config_t usb = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb_serial_jtag_driver_install(&usb);
    usb_serial_jtag_vfs_use_driver();
    setvbuf(stdout, NULL, _IONBF, 0);

    read_wake();
    for (int i = 0; i < WAKES; i++) {
        s_off.pin[i] = -1;
    }
    s_off.magic = 0;
    gpio_deep_sleep_hold_dis(); /* each held pin is let go by port_pin() */

    bootloader_random_enable();
    esp_fill_random(s_seed, sizeof(s_seed));
    bootloader_random_disable(); /* it uses the analog converter */

    s_adc_lock = port_lock_new();
    i2c_lock_init();
    gpio_install_isr_service(0); /* on this core: OS_CORE */
    boot_start();
}
