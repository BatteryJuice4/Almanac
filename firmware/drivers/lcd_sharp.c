/*
 * lcd_sharp.c — the display HAL (hal.h) with a Sharp memory LCD (LS044Q7DH01 and its
 * relatives) through our driver (third_party/sharp-memory-lcd-driver, MIT). Any chip.
 *
 * pins.h:
 *   LCD_NAME          value   ="ls044"      the panel's name, for the log
 *   LCD_PANEL_W       value   =320          its width, as its spec counts it
 *   LCD_PANEL_H       value   =240
 *   LCD_PITCH_UM      value   =284          a pixel's size in 1/1000 mm
 *   LCD_ROT           value   =MIP_ROT_90   how it sits in the device (MIP_ROT_0, _90...)
 *   LCD_WHITE_ONE     value   =true         whether a 1 bit is white
 *   LCD_SCLK_HZ       value   =2000000      the most its spec allows
 *   LCD_EXTCOMIN(on)  value   =((void)(on))   starts and stops its COM inversion clock
 *   PIN_LCD_DISP      out                   DISP, high = the picture shows
 *   PIN_LCD_SCLK      sout.clk              SCLK
 *   PIN_LCD_SI        sout.data             SI
 *   PIN_LCD_SCS       out                   SCS, high while sending
 *   PIN_LCD_BOOST_EN  out                   the switch of the panel's supply, high = on
 *
 * UNTESTED ON HARDWARE. The panel is write-only, so it cannot be asked whether it is there:
 * the build says so (CMake option PDA_LCD_FITTED, off by default). Without it the HAL
 * reports no display, touches no pins, and the firmware runs in serial-only test mode.
 *
 * Bus: port_sout_* (hal/port.h) clocks bytes out LSB first. A flush turns the picture into a
 * whole frame in s_frame (under 2 ms for all of it) and returns; a small task sends it
 * (40 ms for all of it at 2 MHz) while the OS goes on, and only the next flush waits for
 * it. The task, not the next flush, ends the frame: SCS must not stay high, the COM inversion
 * stops meanwhile. SCS is a plain pin with the spec's setup (3 us) and hold (1 us) times.
 *
 * Power (LCP2111038A §6-2), with the panel's supply on PIN_LCD_BOOST_EN:
 *   on:  supply on, wait for 5 V; All Clear (T2); DISP high; >= 100 us (T3); EXTCOMIN on;
 *        >= 100 us (T4).
 *   off: All Clear (T5); DISP low; EXTCOMIN off; >= 100 us (T6); supply off; pins low.
 * EXTCOMIN must be off whenever the panel is unpowered, or it would feed the panel (CLAUDE.md
 * §3 rule 5). Without it there is no COM inversion: fine for a bench test of a few
 * minutes, not for use.
 */
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "mip_lcd.h"
#include "pins.h"
#include "port.h"

#define TAG             "lcd"
#define LCD_POWER_UP_MS 5     /* supply rise; set from the chosen boost's datasheet */
#define LCD_REFRESH_MS  60000 /* rewrite every line this often (static, LCP2111038A p.4) */
#define LCD_PIECE       2048  /* bytes sent at a time: short enough for any port's bus */
#ifdef PDA_LCD_FITTED
#define LCD_FITTED 1
#else
#define LCD_FITTED 0
#endif

#define TURNED (LCD_ROT == MIP_ROT_90 || LCD_ROT == MIP_ROT_270)

static const hal_lcd_info_t s_info = {LCD_NAME, TURNED ? LCD_PANEL_H : LCD_PANEL_W,
                                      TURNED ? LCD_PANEL_W : LCD_PANEL_H, LCD_PITCH_UM, false, TURNED};

static bool s_present, s_powered;
static uint64_t s_last_full_ms;
static uint8_t s_shadow[LCD_PANEL_W * LCD_PANEL_H / 8]; /* what it shows; read on every flush */

const hal_lcd_info_t *hal_lcd_info(void)
{
    return &s_info;
}

/* ---- Bus ------------------------------------------------------------------------------- */

static void bus_select(void *ctx, bool on)
{
    (void)ctx;
    if (on) {
        port_pin_set(PIN_LCD_SCS, true);
        port_spin_us(3); /* tsSCS */
    } else {
        port_spin_us(1); /* thSCS, after the last bit (bus_wait came first) */
        port_pin_set(PIN_LCD_SCS, false);
        port_spin_us(1); /* SCS low width before the next frame */
    }
}

static void bus_send(void *ctx, const uint8_t *data, size_t n)
{
    (void)ctx;
    while (n > 0) {
        size_t k = n < LCD_PIECE ? n : LCD_PIECE;
        port_sout_send(data, k); /* returns once the piece before is out */
        data += k;
        n -= k;
    }
}

static void bus_wait(void *ctx)
{
    (void)ctx;
    port_sout_wait();
}

static const mip_bus_t s_bus = {NULL, bus_select, bus_send, bus_wait};
static mip_lcd_t s_lcd = {.bus = &s_bus,
                          .panel_w = LCD_PANEL_W,
                          .panel_h = LCD_PANEL_H,
                          .rot = LCD_ROT,
                          .white_one = LCD_WHITE_ONE,
                          .shadow = s_shadow};

/* ---- Sending in the background ----------------------------------------------------------- */

static uint8_t s_frame[MIP_FRAME_MAX(LCD_PANEL_W, LCD_PANEL_H)];
static size_t s_frame_n;
static port_sem_t s_go, s_free; /* s_free: the bus and s_frame are nobody's */
static bool s_task;             /* else flushes send the frame themselves */

static void send_task(void *arg)
{
    (void)arg;
    for (;;) {
        port_sem_take(s_go, PORT_FOREVER);
        mip_lcd_send(&s_lcd, s_frame, s_frame_n);
        port_sem_give(s_free);
    }
}

/* Waits for the frame under way; the bus and s_frame are then the caller's until bus_give. */
static void bus_take(void)
{
    if (s_task) {
        port_sem_take(s_free, PORT_FOREVER);
    }
}

static void bus_give(void)
{
    if (s_task) {
        port_sem_give(s_free);
    }
}

/* ---- Power ----------------------------------------------------------------------------- */

static void power(bool on)
{
    if (!s_present || on == s_powered) {
        return;
    }
    bus_take();
    if (on) {
        port_pin_set(PIN_LCD_BOOST_EN, true);
        port_sleep_ms(LCD_POWER_UP_MS);
        mip_lcd_clear(&s_lcd); /* T2: pixel memory initialised to white */
        port_pin_set(PIN_LCD_DISP, true);
        port_spin_us(100); /* T3 */
        if (!LCD_EXTCOMIN(true)) {
            LOG_W(TAG, "no clock for EXTCOMIN: COM inversion is off (bench test only)");
        }
        port_spin_us(100); /* T4 */
        s_last_full_ms = hal_time_ms();
        s_powered = true;
    } else {
        mip_lcd_clear(&s_lcd); /* T5 */
        port_pin_set(PIN_LCD_DISP, false);
        LCD_EXTCOMIN(false);
        port_spin_us(100); /* T6 */
        port_pin_set(PIN_LCD_SCS, false);
        port_pin_set(PIN_LCD_BOOST_EN, false); /* SI and SCLK idle low already */
        s_powered = false;
    }
    bus_give();
}

static bool before_off(bool off)
{
    power(!off);
    return true;
}

/* Dozing (a GPS track, a background wake): the screen off, the panel's supply too. */
void hal_power_doze(bool on)
{
    power(!on);
    LOG_I(TAG, "%s", on ? "dozing" : "awake");
}

static drv_state_t start(void);
const drv_t drv_lcd_sharp = {"display (" LCD_NAME ")", start};

static drv_state_t start(void)
{
    drv_note(&drv_lcd_sharp, LCD_FITTED ? "write-only: can't be asked"
                                        : "not in this build (PDA_LCD_FITTED)");
    return LCD_FITTED ? DRV_UNSEEN : DRV_OFF;
}

bool hal_lcd_init(void)
{
    if (!LCD_FITTED) {
        return false;
    }
    port_pin(PIN_LCD_BOOST_EN, PORT_LOW);
    port_pin(PIN_LCD_DISP, PORT_LOW);
    port_pin(PIN_LCD_SCS, PORT_LOW);
    if (!mip_lcd_init(&s_lcd) || !port_sout_open(PIN_LCD_SCLK, PIN_LCD_SI, LCD_SCLK_HZ)) {
        return false;
    }
    s_present = true;
    s_go = port_sem_new();
    s_free = port_sem_new();
    if (s_go && s_free) {
        port_sem_give(s_free);
        s_task = port_task("lcd", send_task, NULL, 1024, PORT_PRIO_HIGH);
    }
    if (!s_task) {
        LOG_W(TAG, "no memory for its task: the OS waits while pictures go out");
    }
    power(true);
    drv_before_off(before_off);
    LOG_I(TAG, "%s, %d x %d, SCLK %u kHz", s_info.name, s_info.width, s_info.height,
          (unsigned)(LCD_SCLK_HZ / 1000));
    return true;
}

bool hal_lcd_present(void)
{
    return s_present;
}

void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    (void)mode; /* black and white panel: the mono mapping always applies */
}

/* hal.h's framebuffer (4 bits per pixel, even x in the low nibble) to a bit a pixel, eight
 * pixels at a time: white is color 7 and every other color is black, as in mono mode
 * (ui/color.h). */
static void fb_row(void *ctx, int y, uint8_t *row)
{
    const int w = s_info.width;
    const uint8_t *p = (const uint8_t *)ctx + (size_t)y * (size_t)w / 2;
    int x = 0;
    for (; x + 8 <= w; x += 8, p += 4) {
        uint32_t v;
        memcpy(&v, p, 4); /* little-endian: pixel x is the lowest nibble */
        v = v & (v >> 1) & (v >> 2) & 0x11111111u;
        v = (v | v >> 3) & 0x03030303u;
        v = (v | v >> 6) & 0x000F000Fu;
        *row++ = (uint8_t)(v | v >> 12);
    }
    if (x < w) {
        uint8_t v = 0;
        for (int i = 0; x + i < w; i++) {
            uint8_t b = (i & 1) ? (uint8_t)(p[i / 2] >> 4) : p[i / 2];
            v |= (uint8_t)(((b & 7u) == 7u) << i);
        }
        *row = v;
    }
}

void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    if (!s_present || !s_powered) {
        return;
    }
    uint64_t now = hal_time_ms();
    bool all = now - s_last_full_ms >= LCD_REFRESH_MS;
    if (all) {
        s_last_full_ms = now;
    }
    bus_take();
    s_frame_n = mip_lcd_frame(&s_lcd, fb_row, (void *)(uintptr_t)fb, y0, y1, all, s_frame);
    if (s_frame_n && s_task) {
        port_sem_give(s_go); /* the task gives the bus back */
        return;
    }
    mip_lcd_send(&s_lcd, s_frame, s_frame_n);
    bus_give();
}
