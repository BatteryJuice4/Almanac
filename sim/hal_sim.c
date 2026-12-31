/*
 * hal_sim.c — HAL implementation for the desktop simulator.
 *
 * Interactive mode: a front end (sim_front_t) shows the panel and turns the host's input
 * into events: an SDL2 window (front_sdl.c, the pda-sim program) or an embedding app
 * (simlib.c, e.g. Almanac Studio).
 * Headless mode: no front end at all; a virtual clock and the input script drive
 * everything, so runs are fully deterministic.
 */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "psram_sizes.h"
#include <unistd.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include "host_win.h"
#else
#include <dlfcn.h>
#endif

#include "os/evt.h"
#include "os/open.h"
#include "pda.h"
#include "os/hidkey.h"
#include "os/os.h"
#include "os/pkg.h"
#include "fs_posix.h"
#include "nfc_fake.h"
#include "pda_native.h"
#include "apps/ir/ir_code.h"
#include "ble_fake.h"
#include "aout_fake.h"
#include "audio_fake.h"
#include "thermal_fake.h"
#include "fprint_fake.h"
#include "cell_fake.h"
#include "camera_fake.h"
#include "kbd_fake.h"
#include "gps_fake.h"
#include "env_fake.h"
#include "radio_fake.h"
#include "maker_fake.h"
#include "phone_sim.h"
#include "sim.h"
#include "speed.h"
#include "ui/color.h"
#include "ui/fb.h"
#include "ui/theme.h"

#define TAG "sim"

sim_config_t g_sim = {.zoom = 0};

/* ---- Panel ----------------------------------------------------------------------------- */

static uint32_t s_panel[HAL_LCD_MAX_WIDTH * HAL_LCD_MAX_HEIGHT];

/* The panels a device can have (docs/display.md), portrait, with their physical size for
 * --true-size. */
typedef struct {
    hal_lcd_info_t info;
    float w_mm, h_mm; /* active area, portrait */
    const char *source;
} sim_panel_t;

static const sim_panel_t s_panels[] = {
    /* The device's panel (the default): 320 x 240 on 90.8 x 68.4 mm (Sharp's spec), about
     * 0.284 mm pixels. */
    {{"ls044", 240, 320, 284, false, true}, 68.4f, 90.8f, "Sharp LS044Q7DH01, 4.4\" mono"},
    /* 400 x 240 on 58.8 x 35.28 mm, 0.147 mm pixels (JDI's MIP lineup sheet). */
    {{"jdi027", 240, 400, 147, true, true}, 35.28f, 58.8f, "JDI LPM027M128C, 2.7\" 8-color"},
    /* The flip phone's main screen (docs/phone.md): a common 2.8" color TFT's size, 43.2 x 57.6 mm. */
    {{"phone028", 240, 320, 180, true, false}, 43.2f, 57.6f, "2.8\" color TFT, the phone's"},
    /* A denser, bigger-format test panel for layouts beyond 240 x 240 (app area 336 x 336):
     * 536 x 336, about 0.127 mm pixels (check Sharp's datasheet before relying on it). */
    {{"ls032", 336, 536, 127, false, true}, 42.67f, 68.07f, "Sharp LS032B7DD02, 3.16\" mono"},
};

/* A panel of any size, for trying out a device: "320x480", "320x480c" (color), and the
 * pixels' size in 1/1000 mm: "320x480@165". */
static sim_panel_t s_any = {{"custom", 0, 0, 0, false, true}, 0, 0, "a panel of your own"};

static const sim_panel_t *cur_panel(void)
{
    if (g_sim.panel == &s_any.info) {
        return &s_any;
    }
    for (size_t i = 0; i < sizeof(s_panels) / sizeof(s_panels[0]); i++) {
        if (g_sim.panel == &s_panels[i].info) {
            return &s_panels[i];
        }
    }
    return &s_panels[0];
}

static bool set_any(const char *text)
{
    int w = 0, h = 0, um = 200, n = 0;
    bool color = false;
    if (sscanf(text, "%dx%d%n", &w, &h, &n) != 2) {
        return false;
    }
    if (text[n] == 'c') {
        color = true;
        n++;
    }
    if (text[n] == '@') {
        um = atoi(text + n + 1);
    } else if (text[n]) {
        return false;
    }
    if (w < 240 || h < 240 || w > HAL_LCD_MAX_WIDTH || h > HAL_LCD_MAX_HEIGHT || um < 20 || um > 1000) {
        fprintf(stderr, "a panel has from 240x240 to %dx%d pixels\n", HAL_LCD_MAX_WIDTH,
                HAL_LCD_MAX_HEIGHT);
        return false;
    }
    s_any.info = (hal_lcd_info_t){"custom", w, h, um, color, true};
    s_any.w_mm = (float)(w * um) / 1000.0f;
    s_any.h_mm = (float)(h * um) / 1000.0f;
    g_sim.panel = &s_any.info;
    return true;
}

bool sim_set_panel(const char *name)
{
    for (size_t i = 0; i < sizeof(s_panels) / sizeof(s_panels[0]); i++) {
        if (!strcmp(name, s_panels[i].info.name)) {
            g_sim.panel = &s_panels[i].info;
            return true;
        }
    }
    return set_any(name);
}

const char *sim_panel_names(void)
{
    return "ls044 (4.4\" mono, the default), jdi027 (2.7\" color), or a size: "
           "phone028 (the phone's), 320x480, 320x480c for color, 320x480@165 with the pixels' size in 1/1000 mm";
}

void sim_panel_physical(float *w_mm, float *h_mm, const char **source)
{
    *w_mm = cur_panel()->w_mm;
    *h_mm = cur_panel()->h_mm;
    *source = cur_panel()->source;
}

const hal_lcd_info_t *hal_lcd_info(void)
{
    return &cur_panel()->info;
}

#define PANEL_W (cur_panel()->info.width)
#define PANEL_H (cur_panel()->info.height)
static bool s_panel_color;
static bool s_panel_changed;

const sim_front_t *g_front; /* NULL: headless */
void (*g_sim_work_hook)(void);
void (*g_sim_log_hook)(int level, const char *tag, const char *msg);
static unsigned s_power;        /* HAL_PWR_* (script: power source) */
static int s_battery_mv = 3900; /* script: power battery; about 70 % */
static unsigned s_power_before; /* while off: what it was, to see power arrive */

/* ---- Clock / misc ---------------------------------------------------------------------- */

static uint64_t s_virtual_ms;
static int64_t s_rtc_offset; /* added to the base clock */
static int s_wheel = 50;     /* the brightness wheel's position */
static int s_light;          /* the front light, as the OS set it (hal_light_set) */
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t s_sleep_count;

/* Headless runs start at a fixed, reproducible wall-clock time. */
#define HEADLESS_EPOCH 1767225600LL /* 2026-01-01 00:00:00 */

const uint32_t *sim_panel_pixels(void)
{
    return s_panel;
}

bool sim_panel_color_mode(void)
{
    return s_panel_color;
}

/* ---- Display HAL ----------------------------------------------------------------------- */

bool hal_lcd_init(void)
{
    for (int i = 0; i < PANEL_W * PANEL_H; i++) {
        s_panel[i] = 0xFFFFFF;
    }
    s_panel_changed = true;
    return true;
}

bool hal_lcd_present(void)
{
    return true;
}

void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    s_panel_color = (mode == HAL_LCD_MODE_COLOR) && hal_lcd_info()->color;
}

static void window_present(void);

void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    speed_exclude_begin();
    /* The panels are landscape ones used upright, so one of their lines is a column here;
     * the board's driver sends those that changed. */
    static uint8_t changed[HAL_LCD_MAX_WIDTH];
    int lines = 0;
    memset(changed, 0, sizeof(changed));
    for (int y = y0; y <= y1; y++) {
        const uint8_t *row = fb + (size_t)y * PANEL_W / 2;
        const uint32_t *shown = s_panel + (size_t)y * PANEL_W;
        for (int x = 0; x < PANEL_W; x++) {
            uint8_t b = row[x >> 1];
            ui_color_t c = (x & 1) ? (b >> 4) : (b & 0x0F);
            if (!changed[x] && shown[x] != ui_color_rgb(ui_color_resolve(c, s_panel_color))) {
                changed[x] = 1;
                lines++;
            }
        }
    }
    speed_exclude_end();
    /* at the device's speed: the work before it, and the picture before it, pass first */
    speed_lcd(lines, PANEL_H, s_panel_color);
    speed_sync();
    speed_exclude_begin();
    if (s_panel_changed && g_front) { /* the picture before is out */
        s_panel_changed = false;
        g_front->present();
    }
    for (int y = y0; y <= y1; y++) {
        const uint8_t *row = fb + (size_t)y * PANEL_W / 2;
        uint32_t *out = s_panel + (size_t)y * PANEL_W;
        for (int x = 0; x < PANEL_W; x++) {
            uint8_t b = row[x >> 1];
            ui_color_t c = (x & 1) ? (b >> 4) : (b & 0x0F);
            out[x] = ui_color_rgb(ui_color_resolve(c, s_panel_color));
        }
    }
    s_panel_changed = true;
    window_present();
    speed_exclude_end();
}

/* ---- Time HAL -------------------------------------------------------------------------- */

uint64_t hal_time_ms(void)
{
    if (g_sim.headless || !g_front) {
        return s_virtual_ms;
    }
    return g_front->ticks_ms();
}

/* The simulated chips answer at once, but time still passes as it would. */
void hal_delay_us(unsigned us)
{
    static unsigned s_us; /* headless: not yet a whole millisecond */
    if (g_sim.headless || !g_front) {
        s_us += us;
        s_virtual_ms += s_us / 1000;
        s_us %= 1000;
    } else if (us >= 1000) {
        struct timespec t = {us / 1000000, (long)(us % 1000000) * 1000};
        nanosleep(&t, NULL);
    }
}

int hal_keys_settle_ms(void)
{
    return 0; /* a key held is posted before the OS starts */
}

void hal_restart(void)
{
    g_sim.restart = true; /* the simulator starts the OS again (sim/boot.c) */
    os_quit();
}

void sim_advance_time(uint32_t ms)
{
    s_virtual_ms += ms;
}

static int64_t host_utc_seconds(void)
{
    return (int64_t)time(NULL);
}

void *hal_app_heap(size_t *size)
{
    static uint64_t heap[PSRAM16_APP_HEAP / 8u]; /* --psram: hal/psram_sizes.h */
    *size = g_sim.psram_mb == 8 ? PSRAM8_APP_HEAP : sizeof(heap);
    return heap;
}

void *hal_words_area(size_t *size)
{
    static uint64_t area[PSRAM16_WORDS_AREA / 8u]; /* --psram: hal/psram_sizes.h */
    *size = g_sim.psram_mb == 8 ? PSRAM8_WORDS_AREA : sizeof(area);
    return area;
}

void *hal_kanji_area(size_t *size)
{
    static uint64_t area[HAL_KANJI_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_nfc_area(size_t *size)
{
    static uint64_t area[HAL_NFC_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_wxwatch_area(size_t *size)
{
    static uint64_t area[HAL_WXWATCH_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_fwupd_area(size_t *size)
{
    static uint64_t area[HAL_FWUPD_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_clip_area(size_t *size)
{
    static uint64_t area[HAL_CLIP_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_macro_area(size_t *size)
{
    static uint64_t area[HAL_MACRO_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_ctl_area(size_t *size)
{
    static uint64_t area[HAL_CTL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_media_area(size_t *size)
{
    static uint64_t area[HAL_MEDIA_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_sched_area(size_t *size)
{
    static uint64_t area[HAL_SCHED_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_volbar_area(size_t *size)
{
    static uint64_t area[HAL_VOLBAR_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_tr_area(size_t *size)
{
    static uint64_t area[HAL_TR_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_alert_area(size_t *size)
{
    static uint64_t area[HAL_ALERT_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_handoff_area(size_t *size)
{
    static uint64_t area[HAL_HANDOFF_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_linknet_area(size_t *size)
{
    static uint64_t area[HAL_LINKNET_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_cell_area(size_t *size)
{
    static uint64_t area[HAL_CELL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_tpl_area(size_t *size)
{
    static uint64_t area[HAL_TPL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_mail_area(size_t *size)
{
    static uint64_t area[HAL_MAIL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_ui_save_area(size_t *size)
{
    static uint8_t area[2 * UI_APP_MAX_H * HAL_LCD_MAX_WIDTH / 2];
    *size = sizeof(area);
    return area;
}

void *hal_pkg_area(size_t *size)
{
    static uint64_t area[PSRAM16_PKG_AREA / 8u];
    *size = g_sim.psram_mb == 8 ? PSRAM8_PKG_AREA : sizeof(area);
    return area;
}

void *hal_index_cache(size_t *size)
{
    static uint64_t area[PSRAM16_IDX_AREA / 8u];
    *size = g_sim.psram_mb == 8 ? PSRAM8_IDX_AREA : sizeof(area);
    return area;
}

void *hal_lua_arena(size_t *size)
{
    /* As the board's PSRAM arena (--psram); --lua-heap tries other sizes. */
    static uint64_t arena[PSRAM16_LUA_HEAP / 8u];
    size_t kb = g_sim.lua_heap_kb ? g_sim.lua_heap_kb
                                  : (g_sim.psram_mb == 8 ? PSRAM8_LUA_HEAP : PSRAM16_LUA_HEAP) / 1024u;
    *size = kb * 1024u < sizeof(arena) ? kb * 1024u : sizeof(arena);
    return arena;
}

int64_t hal_rtc_get(void)
{
    int64_t base =
        g_sim.headless ? HEADLESS_EPOCH + (int64_t)(s_virtual_ms / 1000) : host_utc_seconds();
    return base + s_rtc_offset;
}

void sim_rtc_skip(int64_t seconds)
{
    s_rtc_offset += seconds;
    LOG_I(TAG, "clock skipped ahead %lld s", (long long)seconds);
    evt_post_simple(EVT_NIL); /* an off device works out its alarm again */
}

void hal_rtc_set(int64_t seconds)
{
    s_rtc_offset = 0;
    s_rtc_offset = seconds - hal_rtc_get();
    LOG_I(TAG, "rtc set to %lld", (long long)seconds);
}

void hal_rtc_set_alarm(int64_t seconds)
{
    /* The OS also wakes itself by timeout, so the simulator only logs the alarm. */
    if (seconds >= 0) {
        LOG_D(TAG, "rtc alarm at %lld", (long long)seconds);
    }
}

/* ---- Critical sections ----------------------------------------------------------------- */

uint32_t hal_critical_enter(void)
{
    pthread_mutex_lock(&s_lock);
    return 0;
}

void hal_critical_exit(uint32_t state)
{
    (void)state;
    pthread_mutex_unlock(&s_lock);
}

/* ---- Logging --------------------------------------------------------------------------- */

void hal_vlog(hal_log_level_t level, const char *tag, const char *fmt, va_list ap)
{
    static const char lv[] = {'D', 'I', 'W', 'E'};
    if (level == HAL_LOG_DEBUG && !g_sim.verbose) {
        return;
    }
    if (g_sim_log_hook) {
        char msg[512];
        vsnprintf(msg, sizeof(msg), fmt, ap);
        g_sim_log_hook((int)level, tag, msg);
        return;
    }
    fprintf(stderr, "[%8llu] %c %s: ", (unsigned long long)hal_time_ms(), lv[level], tag);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

void hal_log(hal_log_level_t level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    hal_vlog(level, tag, fmt, ap);
    va_end(ap);
}

/* ---- Power logging --------------------------------------------------------------------- */

static void power_log(const char *what, const char *reason)
{
    if (g_sim.power_log) {
        fprintf(g_sim.power_log, "%llu %s %s\n", (unsigned long long)hal_time_ms(), what,
                reason ? reason : "");
    }
    LOG_D("pwr", "%s %s", what, reason ? reason : "");
}

/* At the device's speed the picture shows once the display's bus has sent it: the app goes
 * on meanwhile, and wait_interactive() or the next flush comes back here. */
static void window_present(void)
{
    if (!g_front || !s_panel_changed || speed_lcd_left_ms() > 0) {
        return;
    }
    s_panel_changed = false;
    g_front->present();
}

void sim_panel_refresh(void)
{
    s_panel_changed = true;
    window_present();
}

int hal_wheel_level(void)
{
    return s_wheel;
}

void sim_set_wheel(int pct)
{
    if (pct == -1) {
        s_wheel = -1; /* gone: hal_wheel_level says so, no event */
        return;
    }
    pct = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
    if (pct != s_wheel) {
        s_wheel = pct;
        evt_post_ctl(EVT_WHEEL, 0, (int16_t)pct);
    }
}

void hal_light_set(int pct)
{
    if (pct != s_light) {
        s_light = pct;
        LOG_I(TAG, "light %d%%", pct);
        if (g_front) {
            g_front->present(); /* shows the light (the SDL window's title) */
        }
    }
}

void hal_tones(const hal_tone_t *t, int n, int times)
{
    if (g_front && g_front->tones) {
        g_front->tones(t, n, times);
    }
}

int sim_light(void)
{
    return s_light;
}

bool sim_screenshot(const char *path)
{
    bool ok = sim_png_write(path, s_panel, PANEL_W, PANEL_H);
    if (ok) {
        LOG_I(TAG, "screenshot -> %s", path);
    } else {
        LOG_E(TAG, "screenshot failed: %s", path);
    }
    return ok;
}

/* ---- Event wait (the simulated "sleep") ------------------------------------------------ */

static bool s_script_finished_posted;

static void script_finished(void)
{
    if (!s_script_finished_posted) {
        s_script_finished_posted = true;
        if (g_sim.headless) {
            os_quit();
        }
    }
}

/* Headless: the script is the only source of input; time is virtual. */
static uint32_t s_wait_left; /* rest of a script `wait` cut short by an OS timeout */

void sim_script_reset(void)
{
    s_script_finished_posted = false;
    s_wait_left = 0;
    s_virtual_ms = 0; /* the same clock each run: pictures with the time on them match */
    evt_keys_forget(); /* a new device: no button held from the last run */
}

/* Simulated modules that act on their own time: the GPS's second (gps_fake.c), the
 * keyboard sled's key steps and resent reports (kbd_fake.c), sound recorded and played
 * (audio_fake.c), the camera's unanswered message (camera_fake.c). */
static int32_t fakes_due_ms(void)
{
    int32_t due[9] = {sim_gps_due_ms(),     sim_kbd_due_ms(),    sim_audio_due_ms(),
                      sim_thermal_due_ms(), sim_fprint_due_ms(), sim_cell_due_ms(),
                      sim_camera_due_ms(),  sim_ble_due_ms(),    sim_aout_due_ms()},
            best = -1;
    for (int i = 0; i < 9; i++) {
        if (due[i] >= 0 && (best < 0 || due[i] < best)) {
            best = due[i];
        }
    }
    return best;
}

static void fakes_tick(void)
{
    sim_gps_tick();
    sim_kbd_tick();
    sim_audio_tick();
    sim_thermal_tick();
    sim_fprint_tick();
    sim_cell_tick();
    sim_camera_tick();
    sim_ble_tick();
    sim_aout_tick();
}

static void wait_headless(int32_t timeout_ms)
{
    if (timeout_ms == 0) {
        return; /* something is due now (an alarm): the script waits its turn */
    }
    for (;;) {
        if (evt_pending()) {
            return;
        }
        uint32_t wait_ms = 0;
        script_result_t r;
        if (s_wait_left) {
            r = SCRIPT_WAIT;
            wait_ms = s_wait_left;
            s_wait_left = 0;
        } else {
            r = script_active() ? script_step(&wait_ms) : SCRIPT_DONE;
        }
        switch (r) {
        case SCRIPT_CONTINUE:
            continue;
        case SCRIPT_POSTED:
            return;
        case SCRIPT_WAIT: {
            /* Modules acting on their own time (fakes_due_ms): the wait stops there too. */
            int32_t gps = fakes_due_ms();
            int32_t cut = timeout_ms;
            if (gps >= 0 && (cut < 0 || gps < cut)) {
                cut = gps;
            }
            if (cut >= 0 && wait_ms > (uint32_t)cut) {
                /* Woken by the OS timeout (or the module) before the script's wait ends. */
                sim_advance_time((uint32_t)cut);
                s_wait_left = wait_ms - (uint32_t)cut;
                fakes_tick();
                return;
            }
            sim_advance_time(wait_ms);
            fakes_tick();
            return;
        }
        case SCRIPT_DONE:
            script_finished();
            return;
        }
    }
}

static uint64_t s_script_due_ms; /* interactive: when the next script command may run */

static void wait_interactive(int32_t timeout_ms)
{
    uint64_t start = hal_time_ms();
    for (;;) {
        if (evt_pending()) {
            return;
        }
        uint64_t now = hal_time_ms();
        fakes_tick(); /* modules acting on their own time */
        if (evt_pending()) {
            return;
        }

        /* Run due script commands (scripts can drive the interactive window too). */
        while (script_active() && now >= s_script_due_ms && !evt_pending()) {
            uint32_t wait_ms = 0;
            script_result_t r = script_step(&wait_ms);
            if (r == SCRIPT_WAIT) {
                s_script_due_ms = now + wait_ms;
            } else if (r == SCRIPT_DONE) {
                script_finished();
                break;
            } else if (r == SCRIPT_POSTED) {
                return;
            }
        }

        int32_t wait = -1;
        if (timeout_ms >= 0) {
            int64_t left = (int64_t)timeout_ms - (int64_t)(now - start);
            if (left <= 0) {
                return;
            }
            wait = (int32_t)left;
        }
        if (script_active() && s_script_due_ms > now) {
            int32_t due = (int32_t)(s_script_due_ms - now);
            if (wait < 0 || due < wait) {
                wait = due;
            }
        }
        int32_t gps = fakes_due_ms();
        if (gps >= 0 && (wait < 0 || gps < wait)) {
            wait = gps;
        }
        window_present();
        int32_t lcd = (int32_t)speed_lcd_left_ms();
        if (s_panel_changed && lcd > 0 && (wait < 0 || lcd < wait)) {
            wait = lcd;
        }

        g_front->wait(wait); /* host input becomes events; then re-check */
    }
}

static char s_open_what[600];
static bool s_open_share, s_open_pending;

void sim_defer_open(bool share, const char *what)
{
    snprintf(s_open_what, sizeof(s_open_what), "%s", what);
    s_open_share = share;
    s_open_pending = true;
    evt_post_simple(EVT_NIL);
}

/* A script's or Studio's `open` / `share`, as an app would ask (os/open.c). */
static void run_deferred_open(void)
{
    if (!s_open_pending) {
        return;
    }
    s_open_pending = false;
    int r = s_open_share ? open_share(s_open_what) : open_thing(s_open_what);
    LOG_I(TAG, "%s \"%s\": %s", s_open_share ? "share" : "open", s_open_what,
          r == 1 ? "handed over" : r == 0 ? "cancelled" : r == PDA_E_NOENT ? "no app takes it"
                                                                        : "refused");
}

void hal_wait_for_event(int32_t timeout_ms)
{
    run_deferred_open();
    if (evt_pending()) {
        return;
    }
    speed_sync(); /* the device's time for the work since it woke */
    if (g_sim_work_hook) {
        g_sim_work_hook();
    }
    s_sleep_count++;
    power_log("sleep", NULL);
    if (g_sim.headless) {
        wait_headless(timeout_ms);
    } else {
        wait_interactive(timeout_ms);
    }
    power_log("wake", evt_pending() ? "event" : "timeout");
    speed_mark();
}

/* Sleeping in place (a closed phone set to Sleep): logged as "nap"; the simulated chip waits as
 * it does for events, so scripts run on meanwhile. */
static unsigned s_naps;

bool hal_power_nap(int32_t ms)
{
    s_naps++;
    power_log("nap", NULL);
    hal_wait_for_event(ms);
    return true;
}

unsigned sim_naps(void)
{
    return s_naps;
}

/* ---- Turning off (simulated) --------------------------------------------------------- */

static uint8_t s_keep[HAL_POWER_KEEP_MAX]; /* "retained RAM" across turning off */
static size_t s_keep_len;

bool hal_power_can_off(void)
{
    return true;
}

unsigned hal_power_source(void)
{
    return s_power;
}

int hal_battery_mv(void)
{
    return s_battery_mv;
}

void sim_battery_mv(int mv)
{
    if (mv != s_battery_mv) {
        s_battery_mv = mv;
        LOG_I("pwr", "battery: %d mV", mv);
        evt_post_ctl(EVT_POWER, 0, (int16_t)s_power);
    }
}

void sim_power_source(unsigned flags)
{
    if (flags != s_power) {
        s_power = flags;
        LOG_I("pwr", "source: %s%s%s%s", flags & HAL_PWR_USB ? "USB " : "",
              flags & HAL_PWR_WIRELESS ? "pad " : "", flags & HAL_PWR_CHARGING ? "charging" : "",
              flags & HAL_PWR_FULL ? "full" : (flags ? "" : "battery"));
        evt_post_ctl(EVT_POWER, 0, (int16_t)flags);
    }
}

/* Waits, with the screen blank, for a wake source: a tap, a button, the module or USB,
 * or the alarm. Other news (radios are off) is dropped. A quit (window closed, script
 * finished) ends the program instead. */
void hal_power_doze(bool on)
{
    g_sim.dozing = on;
    power_log(on ? "doze" : "awake", NULL);
    LOG_I("pwr", "%s", on ? "dozing" : "awake");
}

static hal_wake_t s_wake_cause; /* set when hal_power_off() wakes; the restarted OS reads it */

bool hal_power_off(int64_t wake_rtc, const void *keep, size_t len)
{
    s_keep_len = len < sizeof(s_keep) ? len : sizeof(s_keep);
    memcpy(s_keep, keep, s_keep_len);
    sim_wifi_sleep(); /* the board turns the radio off */
    power_log("off", NULL);
    g_sim.off = true;
    s_power_before = s_power;
    nfc_fake_set_off(true);
    LOG_I("pwr", "off (%s)", wake_rtc >= 0 ? "alarm set" : "no alarm");
    const char *why = NULL;
    while (!why) {
        int32_t t = -1;
        if (wake_rtc >= 0) {
            int64_t ms = (wake_rtc - hal_rtc_get()) * 1000;
            if (ms <= 0) {
                why = "alarm";
                break;
            }
            t = ms > INT32_MAX ? INT32_MAX : (int32_t)ms;
        }
        if (g_sim.headless) {
            wait_headless(t);
        } else {
            wait_interactive(t);
        }
        evt_t e;
        while (!why && evt_poll(&e)) {
            if (e.type == EVT_APP_STOP) {
                power_log("on", "quit");
                g_sim.off = false;
                nfc_fake_set_off(false);
                s_keep_len = 0;
                return true; /* g_sim.restart stays false: the program ends */
            }
            if (e.type == EVT_PEN_DOWN) {
                why = "tap";
            } else if (e.type == EVT_KEY_DOWN && e.key.code < KEY_HW_COUNT) {
                why = "button";
            } else if (e.type == EVT_EXP) {
                why = "module";
            } else if (e.type == EVT_USB) {
                why = "usb";
            } else if (e.type == EVT_NFC && e.ctl.id == HAL_NFC_EV_WOKE) {
                why = "nfc tap";
            } else if (e.type == EVT_POWER && (e.ctl.value & HAL_PWR_WIRELESS) &&
                       !(s_power_before & HAL_PWR_WIRELESS)) {
                why = "wireless power";
            } else if (e.type == EVT_POWER && (e.ctl.value & HAL_PWR_USB) &&
                       !(s_power_before & HAL_PWR_USB)) {
                why = "usb power";
            }
            if (e.type == EVT_POWER) {
                s_power_before = (unsigned)e.ctl.value;
            }
        }
        if (!why && g_sim.headless && !script_active()) {
            why = "end of script"; /* nothing left to wake it: end like the script would */
            s_keep_len = 0;
            power_log("on", why);
            g_sim.off = false;
            nfc_fake_set_off(false);
            return true;
        }
    }
    power_log("on", why);
    g_sim.off = false;
    nfc_fake_set_off(false);
    LOG_I("pwr", "woke (%s)", why);
    s_wake_cause = !strcmp(why, "alarm") ? HAL_WAKE_TIMER : HAL_WAKE_USER;
    g_sim.restart = true; /* like the board: waking restarts the OS */
    return true;
}

hal_wake_t hal_power_wake_cause(void)
{
    return s_wake_cause;
}

size_t hal_power_resume(void *out, size_t cap)
{
    size_t n = s_keep_len <= cap ? s_keep_len : 0;
    memcpy(out, s_keep, n);
    s_keep_len = 0;
    return n;
}

uint32_t hal_random(void)
{
    if (g_sim.repeat_random) { /* a test's pictures of keys and codes stay the same */
        static uint32_t x = 2463534242u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return x;
    }
    uint32_t v = 0;
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(&v, sizeof(v), 1, f) != 1) {
        v = (uint32_t)rand() ^ (uint32_t)time(NULL);
    }
    if (f) {
        fclose(f);
    }
    return v;
}

/* ---- Background work: a thread, as core 1 on the device. Not in headless scripts, whose
 * screenshots must come out the same every time (there the OS's loop does it, as before), unless
 * PDA_SIM_WORKER=1 asks for it. ---- */

struct hal_worker {
    bool (*fn)(void *arg);
    void *arg;
    pthread_mutex_t mx;
    pthread_cond_t cv;
    bool woken;
};

static bool workers_on(void)
{
    const char *e = getenv("PDA_SIM_WORKER");
    return e ? e[0] == '1' : !(g_sim.headless || !g_front);
}

static void *worker_main(void *p)
{
    struct hal_worker *w = p;
    for (;;) {
        pthread_mutex_lock(&w->mx);
        while (!w->woken) {
            pthread_cond_wait(&w->cv, &w->mx);
        }
        w->woken = false;
        pthread_mutex_unlock(&w->mx);
        while (w->fn(w->arg)) {
        }
    }
    return NULL;
}

hal_worker_t *hal_worker_start(const char *name, bool (*fn)(void *arg), void *arg,
                               unsigned stack_bytes)
{
    (void)name;
    if (!workers_on()) {
        return NULL;
    }
    struct hal_worker *w = calloc(1, sizeof(*w));
    pthread_attr_t at;
    pthread_attr_init(&at);
    /* the device's size, doubled for 64-bit pointers (and the sanitizers' padding) */
    pthread_attr_setstacksize(&at, stack_bytes * 4 > 65536 ? stack_bytes * 4 : 65536);
    pthread_t id;
    w->fn = fn;
    w->arg = arg;
    pthread_mutex_init(&w->mx, NULL);
    pthread_cond_init(&w->cv, NULL);
    if (pthread_create(&id, &at, worker_main, w)) {
        pthread_attr_destroy(&at);
        free(w);
        return NULL;
    }
    pthread_attr_destroy(&at);
    pthread_detach(id);
    return w;
}

void hal_worker_wake(hal_worker_t *w)
{
    if (w) {
        pthread_mutex_lock(&w->mx);
        w->woken = true;
        pthread_cond_signal(&w->cv);
        pthread_mutex_unlock(&w->mx);
    }
}

hal_mutex_t hal_mutex_new(void)
{
    if (!workers_on()) {
        return NULL;
    }
    pthread_mutex_t *m = malloc(sizeof(*m));
    pthread_mutex_init(m, NULL);
    return m;
}

void hal_mutex_lock(hal_mutex_t m)
{
    if (m) {
        pthread_mutex_lock(m);
    }
}

void hal_mutex_unlock(hal_mutex_t m)
{
    if (m) {
        pthread_mutex_unlock(m);
    }
}

void hal_signal_event(void)
{
    /* Ends the front end's wait if an event is posted from another thread. */
    if (g_front && g_front->wake) {
        g_front->wake();
    }
}

/* ---- USB sync -------------------------------------------------------------------------- */

static bool s_usb_host;

bool hal_usb_host_present(void)
{
    return s_usb_host;
}

bool hal_usb_share_card(bool share)
{
    if (share && !hal_fs_mounted("/sd")) {
        return false; /* no card */
    }
    fs_posix_share_card(share);
    LOG_I("usb", share ? "card shared with the computer" : "card back on the device");
    return true;
}

void sim_usb_event(int what)
{
    s_usb_host = what != HAL_USB_GONE;
    evt_post_ctl(EVT_USB, 0, what);
}

/* ---- Infrared: sends are logged and kept; codes are "heard" from scripts or F5 ---- */

static hal_ir_code_t s_ir_sent, s_ir_heard;
static int s_ir_sends;
static bool s_ir_learning, s_ir_have;

bool hal_ir_send(const hal_ir_code_t *code)
{
    if (!code || code->count == 0) {
        return false;
    }
    s_ir_sent = *code;
    s_ir_sends++;
    uint32_t nec;
    if (ir_nec_decode(code, &nec)) {
        LOG_I("ir", "send NEC 0x%08lX", (unsigned long)nec);
    } else {
        LOG_I("ir", "send %u timings at %lu Hz", code->count, (unsigned long)code->carrier);
    }
    return true;
}

bool hal_ir_busy(void)
{
    return false; /* sends finish at once */
}

/* ---- Expansion connector (docs/expansion.md) ----
 * A fake module: scripts plug one in (`exp insert mesh|other|blank|damaged`) and take it
 * out. The UART is two byte queues: what the PDA wrote (sim_exp_uart_sent) and what the
 * module sends (sim_exp_uart_feed). */

static bool s_exp_in, s_exp_pwr, s_exp_uart, s_exp_uart_posted;
static uint8_t s_exp_id[HAL_EXP_ID_SIZE];
static bool s_exp_id_ok; /* the EEPROM answers */
static uint8_t s_exp_rx[HAL_EXP_UART_RX], s_exp_tx[4096];
static int s_exp_rx_n, s_exp_tx_n;

bool hal_exp_present(void)
{
    return s_exp_in;
}

void hal_exp_power(bool on)
{
    if (on != s_exp_pwr) {
        LOG_I("exp", "3V3 %s", on ? "on" : "off");
    }
    s_exp_pwr = on && s_exp_in;
    if (!on) {
        s_exp_uart = false;
    }
    sim_exp_fakes_power();
}

/* The fakes follow EXP_3V3, but for those built in and in use (parts_sim.c). */
void sim_exp_fakes_power(void)
{
    if (!sim_part_owns(PDA_FEAT_KEYBOARD)) {
        sim_kbd_power(s_exp_pwr); /* the keyboard sled's MCU starts or stops */
    }
    sim_maker_power(s_exp_pwr);
    if (!sim_part_owns(PDA_FEAT_FINGERPRINT)) {
        sim_fprint_power(s_exp_pwr);
    }
    if (!sim_part_owns(PDA_FEAT_CELLULAR)) {
        sim_cell_power(s_exp_pwr);
    }
    if (!s_exp_pwr) {
        if (!sim_part_owns(PDA_FEAT_CAMERA)) {
            sim_camera_power_off();
        }
        if (!sim_part_owns(PDA_FEAT_MICROPHONE)) {
            sim_audio_power_off();
        }
        if (!sim_part_owns(PDA_FEAT_THERMAL)) {
            sim_thermal_power_off();
        }
    }
}

int hal_exp_read_id(uint8_t *buf, int len)
{
    if (!s_exp_pwr || !s_exp_id_ok) {
        return -1;
    }
    int n = len < HAL_EXP_ID_SIZE ? len : HAL_EXP_ID_SIZE;
    memcpy(buf, s_exp_id, (size_t)n);
    return n;
}

bool hal_exp_uart_open(uint32_t baud)
{
    if (!s_exp_pwr) {
        return false;
    }
    LOG_I("exp", "UART at %lu baud", (unsigned long)baud);
    s_exp_uart = true;
    s_exp_rx_n = s_exp_tx_n = 0;
    s_exp_uart_posted = false;
    return true;
}

void hal_exp_uart_close(void)
{
    s_exp_uart = false;
}

int hal_exp_uart_write(const uint8_t *data, int len)
{
    if (!s_exp_uart) {
        return 0;
    }
    if (sim_serial_on()) { /* the Maker module's device takes it all (serial_fake.c) */
        sim_serial_from_pda(data, len);
        return len;
    }
    if (sim_camera_on() && !sim_part_owns(PDA_FEAT_CAMERA)) { /* the camera module (camera_fake.c) */
        sim_camera_from_pda(data, len);
        return len;
    }
    if (sim_audio_on() && !sim_part_owns(PDA_FEAT_MICROPHONE)) { /* the audio module (audio_fake.c) */
        sim_audio_from_pda(data, len);
        return len;
    }
    if (sim_cell_on() && !sim_part_owns(PDA_FEAT_CELLULAR)) { /* the cellular modem (cell_fake.c) */
        sim_cell_from_pda(data, len);
        return len;
    }
    if (sim_fprint_on() && !sim_part_owns(PDA_FEAT_FINGERPRINT)) { /* the fingerprint reader (fprint_fake.c) */
        sim_fprint_from_pda(data, len);
        return len;
    }
    if (sim_thermal_on() && !sim_part_owns(PDA_FEAT_THERMAL)) { /* the thermal camera (thermal_fake.c) */
        sim_thermal_from_pda(data, len);
        return len;
    }
    if (sim_kbd_on() && !sim_part_owns(PDA_FEAT_KEYBOARD)) { /* the keyboard sled (kbd_fake.c) */
        sim_kbd_from_pda(data, len);
        return len;
    }
    int n = len < (int)sizeof(s_exp_tx) - s_exp_tx_n ? len : (int)sizeof(s_exp_tx) - s_exp_tx_n;
    memcpy(s_exp_tx + s_exp_tx_n, data, (size_t)n);
    s_exp_tx_n += n;
    sim_mesh_from_pda(data, n); /* the fake radio answers if it is the module plugged in */
    return n;
}

int hal_exp_uart_read(uint8_t *buf, int cap)
{
    int n = s_exp_rx_n < cap ? s_exp_rx_n : cap;
    memcpy(buf, s_exp_rx, (size_t)n);
    memmove(s_exp_rx, s_exp_rx + n, (size_t)(s_exp_rx_n - n));
    s_exp_rx_n -= n;
    if (s_exp_rx_n == 0) {
        s_exp_uart_posted = false;
    }
    return n;
}

int hal_exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!s_exp_pwr) {
        return -1;
    }
    if (sim_maker_i2c(addr, tx, ntx, rx, nrx) == 0) { /* maker_fake.c */
        return 0;
    }
    if (sim_radio_i2c(addr, tx, ntx, rx, nrx) == 0) { /* radio_fake.c */
        return 0;
    }
    return sim_env_i2c(addr, tx, ntx, rx, nrx); /* env_fake.c */
}

bool hal_exp_i2c_own(uint8_t addr)
{
    return addr == 0x34 || addr == 0x48 || addr == 0x51; /* as on Rev 0 */
}

void sim_exp_insert(const uint8_t *id, bool readable)
{
    if (id) {
        memcpy(s_exp_id, id, HAL_EXP_ID_SIZE);
    }
    s_exp_id_ok = readable;
    s_exp_in = true;
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 1);
}

void sim_exp_unplug_fakes(void)
{
    if (!sim_part_owns(PDA_FEAT_MESH)) {
        sim_mesh_plugged(false);
    }
    if (!sim_part_owns(PDA_FEAT_LOCATION)) {
        sim_gps_plugged(false);
    }
    sim_serial_plugged(false);
    sim_maker_plugged(false);
    if (!sim_part_owns(PDA_FEAT_KEYBOARD)) {
        sim_kbd_plugged(false);
    }
    if (!sim_part_owns(PDA_FEAT_MICROPHONE)) {
        sim_audio_plugged(false, 0, NULL);
    }
    if (!sim_part_owns(PDA_FEAT_THERMAL)) {
        sim_thermal_plugged(false);
    }
    if (!sim_part_owns(PDA_FEAT_FINGERPRINT)) {
        sim_fprint_plugged(false);
    }
    if (!sim_part_owns(PDA_FEAT_CELLULAR)) {
        sim_cell_plugged(false);
    }
    if (!sim_part_owns(PDA_FEAT_CLIMATE)) {
        sim_env_plugged(false, false);
    }
    if (!sim_part_owns(PDA_FEAT_CAMERA)) {
        sim_camera_plugged(false);
    }
    if (!sim_part_owns(PDA_FEAT_RADIO)) {
        sim_radio_plugged(false);
    }
}

void sim_exp_remove(void)
{
    sim_exp_unplug_fakes();
    s_exp_in = false;
    s_exp_pwr = s_exp_uart = false;
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 0);
}

bool sim_exp_powered(void)
{
    return s_exp_pwr;
}

void sim_exp_int(void)
{
    if (s_exp_pwr) {
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_INT, 0);
    }
}

int sim_exp_uart_feed(const uint8_t *data, int len)
{
    if (!s_exp_uart) {
        return -1;
    }
    if (len <= 0) {
        return 0; /* "is it open?" */
    }
    int n = len < HAL_EXP_UART_RX - s_exp_rx_n ? len : HAL_EXP_UART_RX - s_exp_rx_n;
    memcpy(s_exp_rx + s_exp_rx_n, data, (size_t)n);
    s_exp_rx_n += n;
    if (n > 0 && !s_exp_uart_posted) {
        s_exp_uart_posted = true;
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_UART, s_exp_rx_n);
    }
    return n;
}

int sim_exp_uart_sent(uint8_t *buf, int cap) /* takes what the PDA wrote */
{
    int n = s_exp_tx_n < cap ? s_exp_tx_n : cap;
    memcpy(buf, s_exp_tx, (size_t)n);
    memmove(s_exp_tx, s_exp_tx + n, (size_t)(s_exp_tx_n - n));
    s_exp_tx_n -= n;
    return n;
}

void hal_ir_learn(bool on)
{
    if (on != s_ir_learning) {
        LOG_I("ir", on ? "receiver on" : "receiver off");
    }
    s_ir_learning = on;
}

int hal_ir_learned(hal_ir_code_t *out)
{
    if (!s_ir_have) {
        return 0;
    }
    *out = s_ir_heard;
    return out->count;
}

bool sim_ir_receive(const hal_ir_code_t *code)
{
    if (!s_ir_learning) {
        LOG_I("ir", "code ignored: receiver off");
        return false;
    }
    /* A demodulating receiver stretches marks and shortens spaces a little. */
    s_ir_heard = *code;
    for (int i = 0; i < s_ir_heard.count; i++) {
        int t = s_ir_heard.us[i] + (i % 2 ? -40 : 40);
        s_ir_heard.us[i] = (uint16_t)(t < 1 ? 1 : t);
    }
    s_ir_have = true;
    return evt_post_ctl(EVT_IR, 0, s_ir_heard.count);
}

const hal_ir_code_t *sim_ir_last_sent(int *sends)
{
    *sends = s_ir_sends;
    return &s_ir_sent;
}

/* ---- Wi-Fi: a few made-up networks; results are posted at once ---- */

typedef struct {
    hal_wifi_net_t net;
    char password[HAL_WIFI_PASS_MAX + 1]; /* "" = open (net.secure false) */
    bool hidden;                          /* `wifi hide`: this one is out of range */
} sim_net_t;

static sim_net_t s_sim_nets[] = {
    /* strongest first, as a scan lists them */
    {{"HomeNet", -48, true}, "secret123", false},
    {{"CoffeeShop", -67, false}, "", false},
    {{"Neighbor 5G", -81, true}, "nope", false},
};
static hal_wifi_net_t s_wifi_seen[HAL_WIFI_SCAN_MAX]; /* the last scan */
#define SIM_NETS ((int)(sizeof(s_sim_nets) / sizeof(s_sim_nets[0])))

static int s_wifi_state = HAL_WIFI_OFF;
static int s_wifi_found;
static char s_wifi_ssid[HAL_WIFI_SSID_MAX + 1];
static char s_wifi_lost[HAL_WIFI_SSID_MAX + 1], s_wifi_lost_pass[HAL_WIFI_PASS_MAX + 1];
static char s_wifi_pass[HAL_WIFI_PASS_MAX + 1];
static bool s_wifi_in_range = true;
static int64_t s_wifi_time;

static void wifi_post(int ev, int value)
{
    evt_post_ctl(EVT_WIFI, (unsigned)ev, value);
}

static void wifi_set(int state)
{
    if (state != s_wifi_state) {
        s_wifi_state = state;
        wifi_post(HAL_WIFI_EV_STATE, state);
    }
}

void hal_wifi_on(void)
{
    if (s_wifi_state != HAL_WIFI_OFF) {
        return;
    }
    LOG_I("wifi", "radio on");
    wifi_set(HAL_WIFI_STARTING);
    wifi_set(HAL_WIFI_READY);
}

void hal_wifi_off(void)
{
    if (s_wifi_state == HAL_WIFI_OFF) {
        return;
    }
    LOG_I("wifi", "radio off");
    s_wifi_ssid[0] = '\0';
    s_wifi_lost[0] = '\0';
    wifi_set(HAL_WIFI_OFF);
}

int hal_wifi_state(void)
{
    return s_wifi_state;
}

void hal_wifi_scan(void)
{
    if (s_wifi_state != HAL_WIFI_READY && s_wifi_state != HAL_WIFI_CONNECTED) {
        return;
    }
    int back = s_wifi_state;
    wifi_set(HAL_WIFI_SCANNING);
    s_wifi_found = 0;
    for (int i = 0; i < SIM_NETS && s_wifi_in_range; i++) {
        if (!s_sim_nets[i].hidden) {
            s_wifi_seen[s_wifi_found++] = s_sim_nets[i].net;
        }
    }
    wifi_set(back);
    wifi_post(HAL_WIFI_EV_SCAN, s_wifi_found);
}

int hal_wifi_networks(hal_wifi_net_t *out, int cap)
{
    int n = s_wifi_found < cap ? s_wifi_found : cap;
    for (int i = 0; i < n; i++) {
        out[i] = s_wifi_seen[i];
    }
    return n;
}

void hal_wifi_connect(const char *ssid, const char *password)
{
    if (s_wifi_state != HAL_WIFI_READY && s_wifi_state != HAL_WIFI_CONNECTED) {
        return;
    }
    s_wifi_lost[0] = '\0';
    snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", ssid);
    wifi_set(HAL_WIFI_CONNECTING);
    int rc = HAL_WIFI_E_NOT_FOUND;
    for (int i = 0; i < SIM_NETS && s_wifi_in_range; i++) {
        const sim_net_t *n = &s_sim_nets[i];
        if (strcmp(n->net.ssid, ssid) == 0 && !n->hidden) {
            bool ok = n->net.secure ? strcmp(n->password, password ? password : "") == 0
                                    : !password || !password[0];
            rc = ok ? HAL_WIFI_OK : HAL_WIFI_E_AUTH;
        }
    }
    if (rc == HAL_WIFI_OK) {
        snprintf(s_wifi_pass, sizeof(s_wifi_pass), "%s", password ? password : "");
        LOG_I("wifi", "joined %s", ssid);
        wifi_set(HAL_WIFI_CONNECTED);
    } else {
        s_wifi_ssid[0] = '\0';
        LOG_I("wifi", "join %s failed (%d)", ssid, rc);
        wifi_set(HAL_WIFI_READY);
    }
    wifi_post(HAL_WIFI_EV_CONNECT, rc);
}

void hal_wifi_disconnect(void)
{
    s_wifi_lost[0] = '\0'; /* no more rejoining */
    if (s_wifi_state == HAL_WIFI_CONNECTED) {
        s_wifi_ssid[0] = '\0';
        wifi_set(HAL_WIFI_READY);
    }
}

bool hal_wifi_ssid(char *out, int cap)
{
    if ((s_wifi_state != HAL_WIFI_CONNECTED && s_wifi_state != HAL_WIFI_CONNECTING) ||
        !s_wifi_ssid[0]) {
        return false;
    }
    snprintf(out, (size_t)cap, "%s", s_wifi_ssid);
    return true;
}

bool hal_wifi_address(char *out, int cap)
{
    if (s_wifi_state != HAL_WIFI_CONNECTED) {
        return false;
    }
    snprintf(out, (size_t)cap, "192.168.1.23");
    return true;
}

void hal_wifi_get_time(void)
{
    if (s_wifi_state != HAL_WIFI_CONNECTED) {
        return;
    }
    /* Headless runs get a fixed answer (2026-11-20 17:30:00 UTC) so screenshots repeat. */
    s_wifi_time = g_sim.headless ? 1795195800 : (int64_t)time(NULL);
    wifi_post(HAL_WIFI_EV_TIME, HAL_WIFI_OK);
}

int64_t hal_wifi_time(void)
{
    return s_wifi_time;
}

/* Out of range drops a connection; back in range, the HAL's own retry rejoins it (on the
 * device that retry comes 30 s to 5 min later; here at once). */
void sim_wifi_set_range(bool in_range)
{
    s_wifi_in_range = in_range;
    if (!in_range && s_wifi_state == HAL_WIFI_CONNECTED) {
        LOG_I("wifi", "connection to %s lost", s_wifi_ssid);
        snprintf(s_wifi_lost, sizeof(s_wifi_lost), "%s", s_wifi_ssid);
        snprintf(s_wifi_lost_pass, sizeof(s_wifi_lost_pass), "%s", s_wifi_pass);
        s_wifi_ssid[0] = '\0';
        wifi_set(HAL_WIFI_READY);
    } else if (in_range && s_wifi_lost[0] && s_wifi_state == HAL_WIFI_READY) {
        char ssid[HAL_WIFI_SSID_MAX + 1];
        snprintf(ssid, sizeof(ssid), "%s", s_wifi_lost);
        LOG_I("wifi", "rejoining %s", ssid);
        hal_wifi_connect(ssid, s_wifi_lost_pass);
    }
}

/* `wifi hide|show SSID`: one network goes out of / comes into range (a connection to it
 * drops). `wifi rekey SSID PASSWORD`: its password changes, as if the router's was. */
bool sim_wifi_network(const char *ssid, int hidden, const char *password)
{
    for (int i = 0; i < SIM_NETS; i++) {
        sim_net_t *n = &s_sim_nets[i];
        if (strcmp(n->net.ssid, ssid)) {
            continue;
        }
        if (hidden >= 0) {
            n->hidden = hidden != 0;
            if (n->hidden && s_wifi_state == HAL_WIFI_CONNECTED && !strcmp(s_wifi_ssid, ssid)) {
                LOG_I("wifi", "connection to %s lost", ssid);
                s_wifi_ssid[0] = '\0';
                wifi_set(HAL_WIFI_READY);
            }
        }
        if (password) {
            snprintf(n->password, sizeof(n->password), "%s", password);
        }
        return true;
    }
    return false;
}

/* ---- Bluetooth (simulated) --------------------------------------------------------------
 * Four made-up devices; "Sam's PDA" is another Almanac that takes beams, "Travel
 * Keyboard" a keyboard that can pair. Results are posted at once. Scripts can move the
 * other PDA away, make it busy, and hand this device a beam (sim_bt_receive) or read the
 * last one sent (sim_bt_last_sent); and make the keyboard type, sleep or wake. */

static const hal_bt_dev_t s_bt_fake[] = {
    {.addr = {0x02, 0x50, 0x44, 0x41, 0x00, 0x01},
     .addr_type = 1,
     .pda = true,
     .rssi = -52,
     .name = "Sam's PDA"},
    {.addr = {0xD0, 0x4B, 0x45, 0x59, 0x00, 0x01},
     .addr_type = 1,
     .keyboard = true,
     .rssi = -61,
     .name = "Travel Keyboard"},
    {.addr = {0xC4, 0x11, 0x22, 0x33, 0x44, 0x55},
     .addr_type = 1,
     .rssi = -68,
     .name = "Fitness Band"},
    {.addr = {0x7A, 0x01, 0x02, 0x03, 0x04, 0x05}, .addr_type = 1, .rssi = -83, .name = ""},
};
#define SIM_KBD_PASSKEY 482916u

/* Keyboard */
static hal_bt_dev_t s_kb, s_kb_pairing;
static bool s_kb_have, s_kb_near = true;
static int s_kb_state = HAL_BT_KBD_NONE;
static void kb_update(void);

/* Phone ("Pixel 8"): pairs while the PDA is in phone pairing mode, then connects and
 * sends link requests from scripts or from a TCP client (sim/script.c). */
#define SIM_PHONE_PASSKEY 135792u
static const hal_bt_dev_t s_ph_fake = {
    .addr = {0x5C, 0x61, 0x99, 0x00, 0x00, 0x08}, .addr_type = 0, .rssi = -58, .name = "Pixel 8"};
static hal_bt_dev_t s_ph;
static bool s_ph_have, s_ph_near, s_ph_pairmode, s_ph_pairing;
static int s_ph_state = HAL_BT_PHONE_NONE;
static uint32_t s_passkey;
static void (*s_link_sink)(const uint8_t *data, int len); /* a TCP client, if any */
static uint8_t s_link_out[HAL_BT_BEAM_MAX];
static int s_link_out_len = -1;
static void ph_update(void);
static int s_bt_state = HAL_BT_OFF;
static char s_bt_name[HAL_BT_NAME_MAX + 1];
static hal_bt_dev_t s_bt_found[HAL_BT_SCAN_MAX];
static int s_bt_found_n;
static bool s_bt_peer_near = true, s_bt_peer_busy;
static uint8_t s_bt_buf[HAL_BT_BEAM_MAX];
static enum { BUF_FREE, BUF_TX, BUF_RX, BUF_LINK } s_bt_buf_use;
static int s_bt_rx_len;
static uint8_t s_bt_sent[HAL_BT_BEAM_MAX];
static int s_bt_sent_len = -1;

static void bt_post(int ev, int value)
{
    evt_post_ctl(EVT_BT, (unsigned)ev, value);
}

static void bt_set(int state)
{
    if (state != s_bt_state) {
        s_bt_state = state;
        bt_post(HAL_BT_EV_STATE, state);
    }
}

void hal_bt_on(const char *name)
{
    snprintf(s_bt_name, sizeof(s_bt_name), "%s", name);
    if (s_bt_state != HAL_BT_OFF) {
        LOG_I("bt", "now called \"%s\"", s_bt_name);
        return;
    }
    LOG_I("bt", "on, as \"%s\"", s_bt_name);
    bt_set(HAL_BT_STARTING);
    bt_set(HAL_BT_READY);
    kb_update();
    ph_update();
    sim_btaudio_update();
}

void hal_bt_off(void)
{
    if (s_bt_state == HAL_BT_OFF) {
        return;
    }
    LOG_I("bt", "off");
    sim_ble_bt_off();
    s_bt_found_n = 0;
    if (s_kb_state == HAL_BT_KBD_PAIRING) {
        s_kb_state = HAL_BT_KBD_NONE;
        bt_post(HAL_BT_EV_PAIRED, HAL_BT_E_FAILED);
    }
    if (s_bt_buf_use == BUF_RX || s_bt_buf_use == BUF_LINK) {
        s_bt_buf_use = BUF_FREE; /* an unanswered beam or request is lost with the radio */
    }
    bt_set(HAL_BT_OFF);
    kb_update();
    ph_update();
    sim_btaudio_update();
}

int hal_bt_state(void)
{
    return s_bt_state;
}

void hal_bt_scan(bool pda_only)
{
    if (s_bt_state != HAL_BT_READY) {
        return;
    }
    bt_set(HAL_BT_SCANNING);
    s_bt_found_n = 0;
    for (size_t i = 0; i < sizeof(s_bt_fake) / sizeof(s_bt_fake[0]); i++) {
        if ((pda_only && !s_bt_fake[i].pda) || (s_bt_fake[i].pda && !s_bt_peer_near)) {
            continue;
        }
        s_bt_found[s_bt_found_n] = s_bt_fake[i];
        if (!strcmp(s_bt_fake[i].name, "Fitness Band")) {
            sim_ble_advert(&s_bt_found[s_bt_found_n]); /* a heart-rate sensor (ble_fake.c) */
        }
        s_bt_found_n++;
    }
    bt_set(HAL_BT_READY);
    bt_post(HAL_BT_EV_SCAN, s_bt_found_n);
}

/* Headphones and speakers: a Classic inquiry finds them (aout_fake.c), added to the list. */
void sim_bt_scan_audio(void)
{
    if (s_bt_state != HAL_BT_READY) {
        bt_post(HAL_BT_EV_SCAN, 0);
        return;
    }
    int keep = 0; /* the LE devices found before stay, the headphones after them */
    for (int i = 0; i < s_bt_found_n; i++) {
        if (!s_bt_found[i].audio) {
            s_bt_found[keep++] = s_bt_found[i];
        }
    }
    s_bt_found_n = keep + sim_btaudio_scan(s_bt_found + keep, HAL_BT_SCAN_MAX - keep);
    bt_post(HAL_BT_EV_SCAN, s_bt_found_n);
}

int hal_bt_devices(hal_bt_dev_t *out, int cap)
{
    int n = s_bt_found_n < cap ? s_bt_found_n : cap;
    memcpy(out, s_bt_found, (size_t)n * sizeof(*out));
    return n;
}

uint8_t *hal_bt_beam_buffer(void)
{
    if (s_bt_buf_use != BUF_FREE) {
        return NULL;
    }
    s_bt_buf_use = BUF_TX;
    return s_bt_buf;
}

bool hal_bt_beam_send(const hal_bt_dev_t *to, int len)
{
    if (s_bt_state != HAL_BT_READY || s_bt_buf_use != BUF_TX || len <= 0 || len > HAL_BT_BEAM_MAX) {
        return false;
    }
    bt_set(HAL_BT_SENDING);
    int rc = HAL_BT_OK;
    if (!to->pda || !s_bt_peer_near) {
        rc = HAL_BT_E_NOT_FOUND;
    } else if (s_bt_peer_busy) {
        rc = HAL_BT_E_BUSY;
    } else {
        memcpy(s_bt_sent, s_bt_buf, (size_t)len);
        s_bt_sent_len = len;
        LOG_I("bt", "beamed %d bytes to %s", len, to->name);
    }
    s_bt_buf_use = BUF_FREE;
    bt_set(HAL_BT_READY);
    bt_post(HAL_BT_EV_SENT, rc);
    return true;
}

const uint8_t *hal_bt_beam_received(int *len)
{
    if (s_bt_buf_use != BUF_RX) {
        return NULL;
    }
    *len = s_bt_rx_len;
    return s_bt_buf;
}

bool hal_bt_address(uint8_t addr[6], uint8_t *addr_type)
{
    static const uint8_t mine[6] = {0x02, 0x50, 0x44, 0x41, 0x00, 0x09}; /* made up */
    if (s_bt_state == HAL_BT_OFF) {
        return false;
    }
    memcpy(addr, mine, 6);
    *addr_type = 1;
    return true;
}

void hal_bt_beam_done(void)
{
    if (s_bt_buf_use == BUF_TX || s_bt_buf_use == BUF_RX) {
        s_bt_buf_use = BUF_FREE;
    }
}

/* Keyboard: connected while Bluetooth is on and the keyboard is near (awake). */
static void kb_set(int st)
{
    if (st != s_kb_state) {
        s_kb_state = st;
        hidkey_reset(); /* nothing is held on a fresh connection, or without one */
        LOG_I("bt", "keyboard: %s",
              st == HAL_BT_KBD_CONNECTED ? "connected"
              : st == HAL_BT_KBD_WAITING ? "waiting"
              : st == HAL_BT_KBD_PAIRING ? "pairing"
                                         : "none");
        bt_post(HAL_BT_EV_KBD, st);
    }
}

static void kb_update(void)
{
    if (s_kb_state == HAL_BT_KBD_PAIRING) {
        return;
    }
    kb_set(!s_kb_have ? HAL_BT_KBD_NONE
           : s_bt_state != HAL_BT_OFF && s_bt_state != HAL_BT_STARTING && s_kb_near
               ? HAL_BT_KBD_CONNECTED
               : HAL_BT_KBD_WAITING);
}

void hal_bt_kbd_use(const hal_bt_dev_t *kb)
{
    s_kb_have = kb != NULL;
    if (kb) {
        s_kb = *kb;
    }
    kb_update();
}

void hal_bt_kbd_pair(const hal_bt_dev_t *kb)
{
    if (s_bt_state != HAL_BT_READY || s_kb_state == HAL_BT_KBD_PAIRING || !kb) {
        bt_post(HAL_BT_EV_PAIRED, HAL_BT_E_FAILED);
        return;
    }
    if (!kb->keyboard) {
        bt_post(HAL_BT_EV_PAIRED, HAL_BT_E_NOT_KBD); /* pairs, then turns out not to type */
        return;
    }
    if (!s_kb_near) {
        bt_post(HAL_BT_EV_PAIRED, HAL_BT_E_NOT_FOUND);
        return;
    }
    s_kb_pairing = *kb;
    kb_set(HAL_BT_KBD_PAIRING);
    s_passkey = SIM_KBD_PASSKEY;
    LOG_I("bt", "pairing with %s: passkey %06u", kb->name, SIM_KBD_PASSKEY);
    bt_post(HAL_BT_EV_PASSKEY, 0);
}

static void kb_pair_end(int result)
{
    if (s_kb_state != HAL_BT_KBD_PAIRING) {
        return;
    }
    s_kb_state = HAL_BT_KBD_NONE; /* kb_update() announces the state that follows */
    if (result == HAL_BT_OK) {
        s_kb = s_kb_pairing;
        s_kb_have = true;
    }
    LOG_I("bt", "pairing with %s: %d", s_kb_pairing.name, result);
    kb_update();
    bt_post(HAL_BT_EV_PAIRED, result);
}

void hal_bt_kbd_cancel(void)
{
    kb_pair_end(HAL_BT_E_FAILED);
}

void hal_bt_kbd_forget(void)
{
    s_kb_have = false;
    kb_update();
}

int hal_bt_kbd_state(void)
{
    return s_kb_state;
}

uint32_t hal_bt_passkey(void)
{
    return s_passkey;
}

bool hal_bt_kbd_device(hal_bt_dev_t *out)
{
    if (s_kb_have) {
        *out = s_kb;
    }
    return s_kb_have;
}

bool sim_bt_kbd_passkey(bool right)
{
    if (s_kb_state != HAL_BT_KBD_PAIRING) {
        return false;
    }
    kb_pair_end(right ? HAL_BT_OK : HAL_BT_E_AUTH);
    return true;
}

void sim_bt_kbd_near(bool near)
{
    s_kb_near = near;
    kb_update();
}

/* One key press and release, as boot reports. */
bool sim_bt_kbd_press(uint8_t mods, uint8_t usage)
{
    if (s_kb_state != HAL_BT_KBD_CONNECTED) {
        return false;
    }
    uint8_t r[HIDKEY_REPORT_LEN] = {mods, 0, usage};
    hidkey_report(r, sizeof(r));
    memset(r, 0, sizeof(r));
    hidkey_report(r, sizeof(r));
    return true;
}

/* ---- Phone ---- */

static void ph_set(int st)
{
    if (st != s_ph_state) {
        s_ph_state = st;
        LOG_I("bt", "phone: %s", st == HAL_BT_PHONE_CONNECTED ? "connected" : "gone");
        if (st != HAL_BT_PHONE_CONNECTED && s_bt_buf_use == BUF_LINK) {
            s_bt_buf_use = BUF_FREE; /* its request cannot be answered now */
        }
        bt_post(HAL_BT_EV_PHONE, st);
    }
}

static void ph_update(void)
{
    bool on = s_bt_state != HAL_BT_OFF && s_bt_state != HAL_BT_STARTING;
    if (!on) {
        s_ph_pairmode = false;
        if (s_ph_pairing) {
            s_ph_pairing = false;
            bt_post(HAL_BT_EV_PHONE_PAIRED, HAL_BT_E_FAILED);
        }
    }
    ph_set(on && s_ph_have && s_ph_near ? HAL_BT_PHONE_CONNECTED : HAL_BT_PHONE_NONE);
}

void hal_bt_phone_use(const hal_bt_dev_t *phone)
{
    s_ph_have = phone != NULL;
    if (phone) {
        s_ph = *phone;
    } else {
        s_ph_near = false;
    }
    ph_update();
}

void hal_bt_phone_pair(bool on)
{
    s_ph_pairmode = on && s_bt_state != HAL_BT_OFF;
    if (!on && s_ph_pairing) {
        s_ph_pairing = false;
        bt_post(HAL_BT_EV_PHONE_PAIRED, HAL_BT_E_FAILED);
    }
}

void hal_bt_phone_forget(void)
{
    s_ph_have = false;
    s_ph_near = false;
    ph_update();
}

int hal_bt_phone_state(void)
{
    return s_ph_state;
}

bool hal_bt_phone_device(hal_bt_dev_t *out)
{
    if (s_ph_have) {
        *out = s_ph;
    }
    return s_ph_have;
}

uint8_t *hal_bt_link_request(int *len)
{
    if (s_bt_buf_use != BUF_LINK) {
        return NULL;
    }
    *len = s_bt_rx_len;
    return s_bt_buf;
}

void hal_bt_link_reply(int len)
{
    if (s_bt_buf_use != BUF_LINK) {
        return;
    }
    if (len > 0 && len <= HAL_BT_BEAM_MAX) {
        memcpy(s_link_out, s_bt_buf, (size_t)len);
        s_link_out_len = len;
        if (s_link_sink) {
            s_link_sink(s_link_out, len);
        }
    }
    s_bt_buf_use = BUF_FREE;
}

bool sim_phone_pair(void)
{
    if (!s_ph_pairmode || s_ph_pairing) {
        return false; /* the PDA refuses pairing outside its Pair Phone dialog */
    }
    s_ph_pairing = true;
    s_passkey = SIM_PHONE_PASSKEY;
    LOG_I("bt", "phone pairing: passkey %06u", SIM_PHONE_PASSKEY);
    bt_post(HAL_BT_EV_PASSKEY, 0);
    return true;
}

bool sim_phone_passkey(bool right)
{
    if (!s_ph_pairing) {
        return false;
    }
    s_ph_pairing = false;
    if (right) {
        s_ph = s_ph_fake;
        s_ph_have = true;
        s_ph_near = true;
        ph_update();
    }
    bt_post(HAL_BT_EV_PHONE_PAIRED, right ? HAL_BT_OK : HAL_BT_E_AUTH);
    return true;
}

void sim_phone_near(bool near)
{
    s_ph_near = near;
    ph_update();
}

int sim_phone_request(const uint8_t *data, int len)
{
    if (s_ph_state != HAL_BT_PHONE_CONNECTED) {
        return -1;
    }
    if (s_bt_buf_use != BUF_FREE || len <= 0 || len > HAL_BT_BEAM_MAX) {
        return 0; /* busy (ATT error 0x80 on the device) */
    }
    memcpy(s_bt_buf, data, (size_t)len);
    s_bt_rx_len = len;
    s_bt_buf_use = BUF_LINK;
    s_link_out_len = -1;
    bt_post(HAL_BT_EV_LINK, len);
    return 1;
}

const uint8_t *sim_phone_last_reply(int *len)
{
    *len = s_link_out_len;
    return s_link_out_len >= 0 ? s_link_out : NULL;
}

void sim_phone_sink(void (*sink)(const uint8_t *data, int len))
{
    s_link_sink = sink;
}

void sim_bt_peer(bool near, bool busy)
{
    s_bt_peer_near = near;
    s_bt_peer_busy = busy;
}

/* The other PDA beams `len` bytes here. False if this device would answer busy or off. */
bool sim_bt_receive(const uint8_t *data, int len)
{
    if (s_bt_state == HAL_BT_OFF || s_bt_buf_use != BUF_FREE || len > HAL_BT_BEAM_MAX) {
        return false;
    }
    memcpy(s_bt_buf, data, (size_t)len);
    s_bt_rx_len = len;
    s_bt_buf_use = BUF_RX;
    bt_post(HAL_BT_EV_RECEIVED, len);
    return true;
}

const uint8_t *sim_bt_last_sent(int *len)
{
    *len = s_bt_sent_len;
    return s_bt_sent_len >= 0 ? s_bt_sent : NULL;
}

/* A restart (reboot, power cut, or waking from deep sleep): the radio starts unpowered. */
void sim_wifi_reset(void)
{
    s_bt_state = HAL_BT_OFF;
    s_kb_have = false; /* the OS hands it over again at start */
    s_ph_have = false;
    s_ph_pairmode = s_ph_pairing = false;
    s_ph_state = HAL_BT_PHONE_NONE;
    s_kb_state = HAL_BT_KBD_NONE;
    s_kb_near = true;
    s_bt_found_n = 0;
    s_bt_buf_use = BUF_FREE;
    s_wifi_state = HAL_WIFI_OFF;
    s_wifi_ssid[0] = '\0';
    s_wifi_lost[0] = '\0';
    s_wifi_found = 0;
}

/* Deep sleep: like the board's sleep code, the radio goes off without touching the user's
 * Wi-Fi choice. */
void sim_wifi_sleep(void)
{
    if (s_wifi_state != HAL_WIFI_OFF) {
        LOG_I("wifi", "radio off for deep sleep");
    }
    if (s_bt_state != HAL_BT_OFF) {
        LOG_I("bt", "off for deep sleep");
    }
    sim_wifi_reset();
}

/* ---- Touch --------------------------------------------------------------------------- */
/* The mouse gives exact pixels, so normal pen events need no calibration; raw mode turns
 * them into readings like a resistive panel's (Y flipped) for the Digitizer screen. */
static bool s_touch_raw;

bool hal_touch_needs_cal(void)
{
    return false;
}

void hal_touch_raw(bool on)
{
    s_touch_raw = on;
}

bool hal_touch_set_cal(const int32_t raw[6], const int32_t px[6])
{
    int64_t d = (int64_t)(raw[0] - raw[4]) * (raw[3] - raw[5]) -
                (int64_t)(raw[2] - raw[4]) * (raw[1] - raw[5]);
    (void)px;
    return d != 0; /* nothing to map in the simulator */
}

bool sim_post_pen(int type, int x, int y)
{
    if (sim_phone()) {
        if (type == EVT_PEN_DOWN) {
            LOG_W("sim", "the phone has no touch screen: the tap at %d,%d does nothing", x, y);
        }
        return false;
    }
    if (s_touch_raw) {
        const hal_lcd_info_t *p = hal_lcd_info();
        x = x * HAL_TOUCH_RAW_MAX / (p->width - 1);
        y = HAL_TOUCH_RAW_MAX - y * HAL_TOUCH_RAW_MAX / (p->height - 1);
    }
    return evt_post_pen((evt_type_t)type, x, y);
}

/* ---- Native apps ---------------------------------------------------------------------------
 * hal_native_open (hal.h): the package's app.so, the same source built for the PC, run
 * through the same function table and stubs as app.bin on the device. Each start loads a
 * private copy (a new file name), so a rebuilt app.so is always the one that runs and the
 * statics start fresh, as on the device, even if a library could not be unloaded (glibc
 * hands back an already loaded library of the same name; Rust's std can pin one). (Here rather
 * than in a file of its own: pda_shared calls it, and this file is always linked.) */

static void *s_native_lib;
typedef void (*heap_fn)(size_t *, size_t *);
static heap_fn s_native_heap; /* pda__heap, if the app has one */
static char s_native_copy[700]; /* the loaded copy, if it can't be deleted while in use (Windows) */

const pda_app_t *hal_native_open(const char *dir, const char *native,
                                 const struct pda_api_table *table, char *err, int cap)
{
    hal_native_close();
    char so[40], path[HAL_FS_PATH_MAX], host[700];
    pkg_native_host_name(native, so, sizeof(so));
    snprintf(path, sizeof(path), "%s/%s", dir, so);
    if (fs_posix_host_path(path, host, sizeof(host)) < 0) {
        snprintf(err, (size_t)cap, "the simulator can't load %s from here", so);
        return NULL;
    }
    FILE *f = fopen(host, "rb");
    if (!f) {
        snprintf(err, (size_t)cap, "%s is missing: build the app for the simulator", so);
        return NULL;
    }
#ifdef _WIN32
    char tmp[MAX_PATH + 1], copy[MAX_PATH + 48]; /* (the folder is the user's own) */
    DWORD got = GetTempPathA(sizeof(tmp), tmp);
    static unsigned s_copies;
    snprintf(copy, sizeof(copy), "%spda-native-%lu-%u.so", got && got < sizeof(tmp) ? tmp : ".\\",
             (unsigned long)GetCurrentProcessId(), s_copies++);
    int fd = 0; /* (used below as "there is a file") */
    FILE *o = fopen(copy, "wb");
#else
    /* mkstemps: a new, unguessable name created only by us (O_EXCL, mode 0600), so nobody
     * else sharing /tmp can plant or swap the library that gets loaded. */
    const char *tmp = getenv("TMPDIR");
    char copy[512];
    snprintf(copy, sizeof(copy), "%s/pda-native-XXXXXX.so", tmp && *tmp ? tmp : "/tmp");
    int fd = mkstemps(copy, 3);
    FILE *o = fd >= 0 ? fdopen(fd, "wb") : NULL;
    if (fd >= 0 && !o) {
        close(fd);
    }
#endif
    bool ok = o != NULL;
    char buf[64 * 1024];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof(buf), f)) > 0) {
        ok = fwrite(buf, 1, n, o) == n;
    }
    ok = ok && !ferror(f);
    if (o && fclose(o) != 0) {
        ok = false;
    }
    fclose(f);
    if (!ok) {
        if (fd >= 0) {
            remove(copy);
        }
        snprintf(err, (size_t)cap, "cannot copy %s to %s", so, copy);
        return NULL;
    }
    s_native_lib = dlopen(copy, RTLD_NOW | RTLD_LOCAL);
    if (remove(copy) != 0) { /* elsewhere the mapping stays; nothing is left behind */
        snprintf(s_native_copy, sizeof(s_native_copy), "%s", copy);
    }
    if (!s_native_lib) {
        snprintf(err, (size_t)cap, "%s", dlerror());
        return NULL;
    }
    typedef const pda_app_t *(*entry_fn)(const pda_api_table_t *);
    entry_fn entry = (entry_fn)dlsym(s_native_lib, "pda__entry");
    if (!entry) {
        snprintf(err, (size_t)cap, "%s has no pda__entry (not built with pda_stubs.c?)", so);
        hal_native_close();
        return NULL;
    }
    s_native_heap = (heap_fn)dlsym(s_native_lib, "pda__heap"); /* optional */
    const pda_app_t *app = entry(table);
    if (!app) {
        snprintf(err, (size_t)cap, "the app's entry returned nothing");
        hal_native_close();
    }
    return app;
}

bool sim_native_heap(size_t *in_use, size_t *peak)
{
    if (!s_native_lib || !s_native_heap) {
        return false;
    }
    s_native_heap(in_use, peak);
    return true;
}

static int s_machine = PDA_MACHINE_ARMV8M; /* like Rev 0 */

int hal_native_machine(void)
{
    return s_machine;
}

bool sim_machine_set(const char *name)
{
    int m = !strcmp(name, "arm")       ? PDA_MACHINE_ARMV8M
            : !strcmp(name, "riscv32") ? PDA_MACHINE_RISCV32
            : !strcmp(name, "none")    ? -1
                                       : -2;
    if (m < -1) {
        return false;
    }
    s_machine = m;
    return true;
}

void hal_native_close(void)
{
    if (s_native_lib) {
        dlclose(s_native_lib);
        s_native_lib = NULL;
        s_native_heap = NULL;
    }
    if (s_native_copy[0]) {
        remove(s_native_copy);
        s_native_copy[0] = '\0';
    }
}

#ifndef PDA_SIM_ROOT_DIR
#define PDA_SIM_ROOT_DIR "."
#endif
const char *sim_root_dir(void)
{
    const char *d = getenv("PDA_SIM_ROOT"); /* Almanac Studio, installed somewhere else */
    return d && d[0] ? d : PDA_SIM_ROOT_DIR;
}

bool hal_is_const(const void *p)
{
    return sim_is_const(p);
}
