/*
 * hal_pico.c — HAL implementation for RP2350 (Pico SDK + FreeRTOS SMP).
 *
 * Phase 0: no display or RTC drivers yet. The display reports "absent" so the OS runs
 * in serial-only test mode; wall-clock time counts from boot.
 */
#include <stdio.h>

#include "pico/rand.h"
#include "FreeRTOS.h"
#include "task.h"

#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "board.h"
#include "hal.h"
#include "ui/fb.h"

#include "hardware/psram.h"

static spin_lock_t *s_lock;
static TaskHandle_t s_ui_task;
static int64_t s_rtc_base; /* seconds at boot (no RTC chip yet) */

void hal_pico_init(void)
{
    s_lock = spin_lock_init((uint)spin_lock_claim_unused(true));
}

void hal_pico_set_ui_task(void *task)
{
    s_ui_task = (TaskHandle_t)task;
}

/* ---- Display (driver arrives in Phase 1) ----------------------------------------------- */

/* The panel this build is for (docs/display.md): the Sharp LS044Q7DH01, 4.4" black and
 * white, 320 x 240 used as 240 x 320 portrait. A board setting will pick it when boards
 * differ. */
static const hal_lcd_info_t s_lcd = {"ls044", 240, 320, 284, false};

const hal_lcd_info_t *hal_lcd_info(void)
{
    return &s_lcd;
}

bool hal_lcd_init(void)
{
    /* The JDI panel is write-only over SPI, so it cannot be probed. Until the driver
     * exists (and a board flag says it is fitted) report it absent. */
    return false;
}

bool hal_lcd_present(void)
{
    return false;
}

void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    (void)mode;
}

void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    (void)fb;
    (void)y0;
    (void)y1;
}

/* ---- Time ------------------------------------------------------------------------------ */

uint64_t hal_time_ms(void)
{
    return time_us_64() / 1000;
}

/* ---- App memory ------------------------------------------------------------------------ */

/*
 * Big buffers, in PSRAM: sections the SDK's linker script maps there
 * (__uninitialized_psram). The SDK reads the chip's ID at boot; psram_check_address() says
 * if a buffer is usable, so a dead chip gives size 0 instead of a fault.
 * UNTESTED ON HARDWARE.
 */
#define APP_HEAP_BYTES (2u * 1024u * 1024u)
#define LUA_HEAP_BYTES (2u * 1024u * 1024u)
#define UI_SAVE_BYTES  (UI_APP_MAX_H * HAL_LCD_MAX_WIDTH / 2u)
#define PKG_AREA_BYTES (1024u * 1024u)
#define IDX_AREA_BYTES (2u * 1024u * 1024u)

/* True if all of [p, p + n) is in PSRAM that answered at boot. */
static bool psram_ok(const void *p, size_t n)
{
    return psram_check_address((void *)p) && psram_check_address((uint8_t *)p + n - 1);
}

void *hal_app_heap(size_t *size)
{
    static uint64_t __uninitialized_psram("app") heap[APP_HEAP_BYTES / 8u];
    *size = psram_ok(heap, sizeof(heap)) ? sizeof(heap) : 0;
    return heap;
}

void *hal_lua_arena(size_t *size)
{
    static uint64_t __uninitialized_psram("lua") arena[LUA_HEAP_BYTES / 8u];
    *size = psram_ok(arena, sizeof(arena)) ? sizeof(arena) : 0;
    return arena;
}

void *hal_pkg_area(size_t *size)
{
    static uint64_t __uninitialized_psram("pkg") area[PKG_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_index_cache(size_t *size)
{
    static uint64_t __uninitialized_psram("idx") area[IDX_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_nfc_area(size_t *size)
{
    static uint64_t __uninitialized_psram("nfc") area[HAL_NFC_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_ui_save_area(size_t *size)
{
    static uint8_t __uninitialized_psram("ui") area[UI_SAVE_BYTES];
    if (!psram_ok(area, sizeof(area))) {
        *size = 0;
        return NULL;
    }
    *size = sizeof(area);
    return area;
}

bool board_psram_ok(void)
{
    return psram_is_available();
}

size_t board_psram_size(void)
{
    return psram_get_size();
}

int64_t hal_rtc_get(void)
{
    return s_rtc_base + (int64_t)(time_us_64() / 1000000);
}

void hal_rtc_set(int64_t seconds)
{
    s_rtc_base = seconds - (int64_t)(time_us_64() / 1000000);
}

void hal_rtc_set_alarm(int64_t seconds)
{
    /* The RV-3032 driver (Phase 1) programs its alarm here. Until then the OS wakes
     * itself by timeout, which is enough while Pstate sleep is not in use. */
    (void)seconds;
}

/* ---- Events / power -------------------------------------------------------------------- */

void hal_wait_for_event(int32_t timeout_ms)
{
    /* Blocks the UI task; FreeRTOS idles the core (WFI) while nothing is runnable.
     * Deeper sleep (Pstate) is the power manager's job (Phase 2). */
    TickType_t ticks = timeout_ms < 0 ? portMAX_DELAY : pdMS_TO_TICKS((uint32_t)timeout_ms);
    ulTaskNotifyTake(pdTRUE, ticks);
}

/*
 * Turning off. Pstate sleep itself works (pwr_pstate.c, console `sleep <ms>`), but it can
 * only wake on the AON timer until the wake pins (touch PENIRQ, keypad INT, RTC INT) are
 * assigned in pins.h and programmed as powman wake sources (Phase 1/2 hardware). Until
 * then the board stays on rather than turn off with no way to wake by hand.
 */
bool hal_power_can_off(void)
{
    return false;
}

bool hal_power_off(int64_t wake_rtc, const void *keep, size_t len)
{
    (void)wake_rtc;
    (void)keep;
    (void)len;
    return false;
}

/* No charger status pins in pins.h yet (Phase 1 hardware): unknown, said as battery. */
unsigned hal_power_source(void)
{
    return 0;
}

size_t hal_power_resume(void *out, size_t cap)
{
    (void)out;
    (void)cap;
    return 0; /* will come from the persistent SRAM0 record once turning off works */
}

uint32_t hal_random(void)
{
    return get_rand_32();
}

static inline bool in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return (ipsr & 0x1FF) != 0;
}

void hal_signal_event(void)
{
    TaskHandle_t t = s_ui_task;
    if (!t) {
        return;
    }
    if (in_isr()) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(t, &woken);
        portYIELD_FROM_ISR(woken);
    } else {
        xTaskNotifyGive(t);
    }
}

uint32_t hal_critical_enter(void)
{
    return spin_lock_blocking(s_lock);
}

void hal_critical_exit(uint32_t state)
{
    spin_unlock(s_lock, state);
}

/* ---- Logging --------------------------------------------------------------------------- */

void hal_vlog(hal_log_level_t level, const char *tag, const char *fmt, va_list ap)
{
    static const char lv[] = {'D', 'I', 'W', 'E'};
#ifndef PDA_LOG_DEBUG
    if (level == HAL_LOG_DEBUG) {
        return;
    }
#endif
    printf("[%8llu] %c %s: ", (unsigned long long)hal_time_ms(), lv[level], tag);
    vprintf(fmt, ap);
    printf("\n");
}

void hal_log(hal_log_level_t level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    hal_vlog(level, tag, fmt, ap);
    va_end(ap);
}
