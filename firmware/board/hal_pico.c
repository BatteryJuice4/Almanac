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

void hal_pico_init(void)
{
    s_lock = spin_lock_init((uint)spin_lock_claim_unused(true));
    board_i2c_setup();
}

void hal_pico_set_ui_task(void *task)
{
    s_ui_task = (TaskHandle_t)task;
}

/* ---- Display: board/lcd_pico.c ---------------------------------------------------------- */

/* ---- Time ------------------------------------------------------------------------------ */

uint64_t hal_time_ms(void)
{
    return time_us_64() / 1000;
}

void hal_delay_us(unsigned us)
{
    if (us >= 2000 && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS((us + 999) / 1000)); /* let other tasks run */
    } else {
        busy_wait_us_32(us);
    }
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

void *hal_mail_area(size_t *size)
{
    static uint64_t __uninitialized_psram("mail") area[HAL_MAIL_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_cell_area(size_t *size)
{
    static uint64_t __uninitialized_psram("cell") area[HAL_CELL_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_wxwatch_area(size_t *size)
{
    static uint64_t __uninitialized_psram("wxwatch") area[HAL_WXWATCH_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_clip_area(size_t *size)
{
    static uint64_t __uninitialized_psram("clip") area[HAL_CLIP_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_ctl_area(size_t *size)
{
    static uint64_t __uninitialized_psram("ctl") area[HAL_CTL_AREA_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

void *hal_handoff_area(size_t *size)
{
    static uint64_t __uninitialized_psram("handoff") area[HAL_HANDOFF_BYTES / 8u];
    *size = psram_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return area;
}

uint8_t *hal_irda_buffer(void)
{
    static uint64_t __uninitialized_psram("irda") area[HAL_IRDA_BEAM_MAX / 8u];
    return psram_ok(area, sizeof(area)) ? (uint8_t *)area : NULL;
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

/* hal_rtc_get / hal_rtc_set / hal_rtc_set_alarm: board/rtc_pico.c */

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

void hal_power_doze(bool on)
{
    /* Phase 2: the panel and its 5 V boost (GP30) off while dozing, a slower system clock;
     * measure with the PPK2 (CLAUDE.md §3 rule 7). Until then: the screen is only blank. */
    LOG_I("pwr", "%s", on ? "dozing" : "awake");
}

/* hal_power_source, hal_battery_mv: board/power_pico.c. */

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
