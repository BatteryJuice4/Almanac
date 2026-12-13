/*
 * lcd_mipi_spi.c — the display HAL (hal.h) with a common color TFT on SPI: an ILI9341,
 * ST7789 or ILI9488 module, through our driver (third_party/mipi-dbi-lcd-driver, MIT). Any
 * chip. For trying Almanac on a screen most people own: these panels need their light on
 * all the time, so a battery lasts hours or days with them, not weeks.
 *
 * pins.h:
 *   LCD_NAME          value   ="ili9341"    the panel's name, for the log
 *   LCD_CHIP          value   =DBI_ILI9341   its controller: DBI_ILI9341, DBI_ST7789, DBI_ILI9488
 *   LCD_PANEL_W       value   =240          its size, as its data sheet counts it
 *   LCD_PANEL_H       value   =320
 *   LCD_PANEL_X       value   =0            where it starts in the controller's memory
 *   LCD_PANEL_Y       value   =0
 *   LCD_PITCH_UM      value   =180          a pixel's size in 1/1000 mm
 *   LCD_ROT           value   =DBI_ROT_0    how the picture is turned on it (DBI_ROT_0, _90...)
 *   LCD_BGR           value   =true         change it if red is blue
 *   LCD_MIRROR        value   =true         change it if the picture is mirrored
 *   LCD_INVERT        value   =false        change it if black is white (IPS panels: true)
 *   LCD_SCLK_HZ       value   =10000000     the most its data sheet allows
 *   LCD_SPI_INST      spi     =1            an SPI block of its own
 *   PIN_LCD_SCK       spi.sck               SCK
 *   PIN_LCD_MOSI      spi.mosi              SDI
 *   PIN_LCD_CS        out                   CS, low while sending
 *   PIN_LCD_DC        out                   D/C (RS)
 *   PIN_LCD_RST       out?                  RESET, low = reset
 *
 * The light behind it is another part: light_pwm, on the module's LED pin.
 *
 * UNTESTED ON HARDWARE. The panel is only written to, so it cannot be asked whether it is
 * there: the build says so (CMake option PDA_LCD_FITTED). Without it the HAL reports no
 * display, touches no pins, and the firmware runs in serial-only test mode.
 *
 * A flush compares the picture with a copy of what the panel shows (s_shown, in the big
 * memory), keeps the changes there, and returns; a task sends the changed part of each row
 * while the OS goes on, and only the next flush waits for it. Datasheet clocks: a whole
 * picture takes 123 ms on an ILI9341 (10 MHz), 20 ms on an ST7789 (62.5 MHz), 31 ms on an
 * ILI9488 (20 MHz; its 8-color mode is just what the OS draws, so two pixels go in a byte).
 * Many modules work faster than that.
 *
 * Off and dozing: the picture off and the controller asleep. The module keeps its power.
 */
#include <string.h>

#include "dbi_lcd.h"
#include "drivers/drv.h"
#include "hal.h"
#include "pins.h"
#include "port.h"

#define TAG "lcd"
#ifdef PDA_LCD_FITTED
#define LCD_FITTED 1
#else
#define LCD_FITTED 0
#endif

#define TURNED (LCD_ROT == DBI_ROT_90 || LCD_ROT == DBI_ROT_270)
#define W      (TURNED ? LCD_PANEL_H : LCD_PANEL_W)
#define H      (TURNED ? LCD_PANEL_W : LCD_PANEL_H)
#define STRIDE (W / 2) /* bytes in a row: two pixels each */

_Static_assert(W <= HAL_LCD_MAX_WIDTH && H <= HAL_LCD_MAX_HEIGHT,
               "a screen this big needs PDA_DEVICE_LCD_MAX in device.cmake");
_Static_assert(W % 2 == 0, "an even width, please");

static const hal_lcd_info_t s_info = {LCD_NAME, W, H, LCD_PITCH_UM, true, false};

static bool s_present, s_powered, s_color;
static uint8_t PORT_BIG("lcd") s_shown[STRIDE * H]; /* as hal.h's framebuffer */
/* The changed bytes of each row, [from, to); none: from >= to. */
static uint16_t s_from[H], s_to[H];

const hal_lcd_info_t *hal_lcd_info(void)
{
    return &s_info;
}

/* ---- Bus ------------------------------------------------------------------------------- */

static const port_spi_t s_spi = {LCD_SPI_INST, PIN_LCD_SCK, PIN_LCD_MOSI, PORT_NO_PIN, 0};

static void bus_select(void *ctx, bool on)
{
    (void)ctx;
    port_pin_set(PIN_LCD_CS, !on);
}

static void bus_data(void *ctx, bool data)
{
    (void)ctx;
    port_pin_set(PIN_LCD_DC, data);
}

static void bus_send(void *ctx, const uint8_t *bytes, size_t n)
{
    (void)ctx;
    port_spi_xfer(&s_spi, bytes, NULL, n, 0);
}

static void bus_wait(void *ctx, unsigned ms)
{
    (void)ctx;
    port_sleep_ms(ms);
}

#ifdef PIN_LCD_RST
static void bus_reset(void *ctx, bool on)
{
    (void)ctx;
    port_pin_set(PIN_LCD_RST, !on);
}
#define BUS_RESET bus_reset
#else
#define BUS_RESET NULL
#endif

static const dbi_bus_t s_bus = {NULL, bus_select, bus_data, bus_send, bus_wait, BUS_RESET};
static dbi_lcd_t s_lcd = {.bus = &s_bus,
                          .chip = LCD_CHIP,
                          .format = LCD_CHIP == DBI_ILI9488 ? DBI_RGB111 : DBI_RGB565,
                          .rot = LCD_ROT,
                          .w = LCD_PANEL_W,
                          .h = LCD_PANEL_H,
                          .x_off = LCD_PANEL_X,
                          .y_off = LCD_PANEL_Y,
                          .bgr = LCD_BGR,
                          .mirror = LCD_MIRROR,
                          .invert = LCD_INVERT};

/* ---- Sending --------------------------------------------------------------------------- */

static port_sem_t s_go, s_free; /* s_free: the bus, s_shown and the changes are nobody's */
static bool s_task;             /* else flushes send the changes themselves */

/* ui/color.h: a color is its red, green and blue bit, as the driver wants them; in mono
 * mode all but white is black. */
static const uint8_t k_color[16] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7};
static const uint8_t k_mono[16] = {0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 7};

/* The changes: rows one below the other go together, as wide as the widest needs. */
static void send_changes(void)
{
    static uint8_t line[W * 2];
    for (int y = 0; y < H;) {
        if (s_from[y] >= s_to[y]) {
            y++;
            continue;
        }
        int y0 = y, from = s_from[y], to = s_to[y];
        for (y++; y < H && s_from[y] < s_to[y]; y++) {
            from = s_from[y] < from ? s_from[y] : from;
            to = s_to[y] > to ? s_to[y] : to;
        }
        if (!dbi_lcd_begin(&s_lcd, from * 2, y0, to * 2 - 1, y - 1)) {
            continue;
        }
        for (int r = y0; r < y; r++) {
            size_t n = dbi_lcd_pack_nibbles(&s_lcd, &s_shown[r * STRIDE + from], (to - from) * 2,
                                            s_color ? k_color : k_mono, line);
            dbi_lcd_pixels(&s_lcd, line, n);
            s_from[r] = s_to[r] = 0;
        }
        dbi_lcd_end(&s_lcd);
    }
}

static void change_all(void)
{
    for (int y = 0; y < H; y++) {
        s_from[y] = 0;
        s_to[y] = STRIDE;
    }
}

static void send_task(void *arg)
{
    (void)arg;
    for (;;) {
        port_sem_take(s_go, PORT_FOREVER);
        send_changes();
        port_sem_give(s_free);
    }
}

/* Waits for the picture under way; the bus and the copy are then the caller's. */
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

/* Has the changes sent, and the bus given back. */
static void bus_go(void)
{
    if (s_task) {
        port_sem_give(s_go);
    } else {
        send_changes();
    }
}

void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    if (!s_present || !s_powered) {
        return;
    }
    bus_take();
    bool any = false;
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < H; y++) {
        const uint8_t *now = fb + y * STRIDE;
        uint8_t *was = &s_shown[y * STRIDE];
        int a = 0, b = STRIDE;
        while (a < b && now[a] == was[a]) {
            a++;
        }
        while (b > a && now[b - 1] == was[b - 1]) {
            b--;
        }
        if (a < b) {
            memcpy(was + a, now + a, (size_t)(b - a));
            s_from[y] = (uint16_t)a;
            s_to[y] = (uint16_t)b;
            any = true;
        }
    }
    if (any) {
        bus_go();
    } else {
        bus_give();
    }
}

void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    bool color = mode == HAL_LCD_MODE_COLOR;
    if (color == s_color) {
        return;
    }
    if (!s_present) {
        s_color = color;
        return;
    }
    bus_take();
    s_color = color;
    change_all(); /* the same picture looks different now */
    if (s_powered) {
        bus_go();
    } else {
        bus_give(); /* with the next flush */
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
        dbi_lcd_wake(&s_lcd);
        dbi_lcd_on(&s_lcd, true);
    } else {
        dbi_lcd_on(&s_lcd, false);
        dbi_lcd_sleep(&s_lcd);
    }
    s_powered = on;
    bus_give();
}

static bool before_off(bool off)
{
    power(!off);
    return true;
}

void hal_power_doze(bool on)
{
    power(!on);
    LOG_I(TAG, "%s", on ? "dozing" : "awake");
}

/* ---- Start ----------------------------------------------------------------------------- */

static drv_state_t start(void);
const drv_t drv_lcd_mipi_spi = {"display (" LCD_NAME ")", start};

static drv_state_t start(void)
{
    drv_note(&drv_lcd_mipi_spi, LCD_FITTED ? "write-only: can't be asked"
                                           : "not in this build (PDA_LCD_FITTED)");
    return LCD_FITTED ? DRV_UNSEEN : DRV_OFF;
}

bool hal_lcd_init(void)
{
    if (!LCD_FITTED) {
        return false;
    }
    if (!port_big_ok(s_shown, sizeof(s_shown))) {
        LOG_E(TAG, "no big memory for the picture's copy: no display");
        return false;
    }
    port_pin(PIN_LCD_CS, PORT_HIGH);
    port_pin(PIN_LCD_DC, PORT_HIGH);
#ifdef PIN_LCD_RST
    port_pin(PIN_LCD_RST, PORT_HIGH);
#endif
    port_spi_open(&s_spi, LCD_SCLK_HZ);
    if (!dbi_lcd_init(&s_lcd)) {
        LOG_E(TAG, "pins.h: LCD_PANEL_* doesn't fit the controller (LCD_CHIP)");
        return false;
    }
    memset(s_shown, 0x77, sizeof(s_shown)); /* white, before anything is seen */
    change_all();
    send_changes();
    dbi_lcd_on(&s_lcd, true);
    s_present = s_powered = true;
    s_go = port_sem_new();
    s_free = port_sem_new();
    if (s_go && s_free) {
        port_sem_give(s_free);
        s_task = port_task("lcd", send_task, NULL, 2048, PORT_PRIO_NORMAL);
    }
    if (!s_task) {
        LOG_W(TAG, "no memory for its task: the OS waits while pictures go out");
    }
    drv_before_off(before_off);
    LOG_I(TAG, "%s, %d x %d, SCK %u kHz", s_info.name, s_info.width, s_info.height,
          (unsigned)(port_spi_speed(&s_spi, LCD_SCLK_HZ) / 1000));
    return true;
}

bool hal_lcd_present(void)
{
    return s_present;
}
