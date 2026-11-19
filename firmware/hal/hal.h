/*
 * hal.h — hardware abstraction layer used by all shared code (os/, ui/, apps/, lua/).
 *
 * Two implementations exist:
 *   firmware/board/hal_pico.c   real RP2350 hardware (Pico SDK + FreeRTOS)
 *   sim/hal_sdl.c               SDL2 desktop simulator
 *
 * Shared code includes only this header (never Pico SDK or SDL headers).
 */
#ifndef PDA_HAL_H
#define PDA_HAL_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Display --------------------------------------------------------------------------- */

/* Portrait orientation of the 400x240 JDI LPM027M128C panel. */
#define HAL_LCD_WIDTH  240
#define HAL_LCD_HEIGHT 400

typedef enum {
    HAL_LCD_MODE_MONO = 0, /* black/white only */
    HAL_LCD_MODE_COLOR = 1 /* 8 panel colors */
} hal_lcd_mode_t;

/* Returns false if the display is absent; callers must keep working without it. */
bool hal_lcd_init(void);
bool hal_lcd_present(void);
void hal_lcd_set_mode(hal_lcd_mode_t mode);

/*
 * Push rows [y0, y1] (inclusive) of a 4-bit-per-pixel palette framebuffer to the panel.
 * Pixel x of row y lives in byte (y * HAL_LCD_WIDTH + x) / 2; even x in the low nibble.
 * Each nibble is a ui_color_t (see ui/color.h). The driver applies the mono mapping.
 */
void hal_lcd_flush(const uint8_t *fb, int y0, int y1);

/* ---- Time ------------------------------------------------------------------------------ */

/* Monotonic milliseconds since boot. */
uint64_t hal_time_ms(void);

/* Wall-clock time, seconds since 1970-01-01 00:00:00 local time (no time zones on a PDA). */
int64_t hal_rtc_get(void);
void hal_rtc_set(int64_t seconds);

/* ---- Events / power -------------------------------------------------------------------- */

/*
 * Called by the OS when its event queue is empty. Blocks (in the lowest power state the
 * platform allows) until an event has been posted or timeout_ms elapses.
 * timeout_ms < 0 means wait forever.
 */
void hal_wait_for_event(int32_t timeout_ms);

/* Wake whoever is blocked in hal_wait_for_event(). Safe to call from interrupts. */
void hal_signal_event(void);

/* Interrupt-safe critical section for short sections that touch shared state. */
uint32_t hal_critical_enter(void);
void hal_critical_exit(uint32_t state);

/* ---- Logging --------------------------------------------------------------------------- */

typedef enum { HAL_LOG_DEBUG, HAL_LOG_INFO, HAL_LOG_WARN, HAL_LOG_ERROR } hal_log_level_t;

void hal_log(hal_log_level_t level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void hal_vlog(hal_log_level_t level, const char *tag, const char *fmt, va_list ap);

#define LOG_D(tag, ...) hal_log(HAL_LOG_DEBUG, tag, __VA_ARGS__)
#define LOG_I(tag, ...) hal_log(HAL_LOG_INFO, tag, __VA_ARGS__)
#define LOG_W(tag, ...) hal_log(HAL_LOG_WARN, tag, __VA_ARGS__)
#define LOG_E(tag, ...) hal_log(HAL_LOG_ERROR, tag, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* PDA_HAL_H */
