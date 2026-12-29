/*
 * front_sdl.c — the simulator's SDL2 window (pda-sim): shows the panel, mouse = stylus,
 * keyboard = buttons (sim/README.md). The HAL itself is hal_sim.c; this is one of its
 * front ends (sim_front_t), simlib.c the other.
 */
#include <SDL.h>
#include <string.h>

#include "aout_fake.h"
#include "apps/ir/ir_code.h"
#include "os/evt.h"
#include "os/os.h"
#include "phone_sim.h"
#include "sim.h"
#include "speed.h"
#include "ui/theme.h"

#define TAG     "sim"
/* What the window shows: the panel, or the whole phone. */
#define PANEL_W (sim_phone() ? PHONE_W : hal_lcd_info()->width)
#define PANEL_H (sim_phone() ? PHONE_H : hal_lcd_info()->height)

static SDL_Window *s_window;
static SDL_Renderer *s_renderer;
static SDL_Texture *s_texture;
static Uint32 s_wake_event_type = (Uint32)-1;

static void front_present(void);
static uint64_t front_ticks(void);
static void front_wait(int32_t wait_ms);
static void front_wake(void);
static void front_tones(const hal_tone_t *t, int n, int times);
static void front_pcm(const int16_t *lr, int frames, int volume);
static const sim_front_t s_front = {front_present, front_ticks, front_wait, front_wake, front_tones,
                                    front_pcm};

/* ---- The buzzer and the motor, on the PC's speaker -------------------------------------- */

#define AUDIO_HZ 44100
#define SHAKE_HZ 70 /* the motor: a low hum */

static SDL_AudioDeviceID s_audio;
static struct {
    hal_tone_t t[HAL_TONES_MAX];
    int n, times;
    int i;         /* the tone playing */
    unsigned left; /* samples of it */
    unsigned at;   /* samples since it began */
} s_row;           /* guarded by the audio device's lock */

static void audio_fill(void *ctx, Uint8 *out, int len)
{
    (void)ctx;
    Sint16 *o = (Sint16 *)(void *)out;
    for (int k = 0; k < len / 2; k++) {
        while (s_row.left == 0 && s_row.times > 0) {
            if (++s_row.i >= s_row.n) {
                s_row.i = 0;
                if (--s_row.times == 0) {
                    break;
                }
            }
            s_row.left = s_row.t[s_row.i].ms * (AUDIO_HZ / 100u) / 10u;
            s_row.at = 0;
        }
        int v = 0;
        if (s_row.left) {
            const hal_tone_t *t = &s_row.t[s_row.i];
            v += !t->hz ? 0 : (s_row.at * 2u * t->hz / AUDIO_HZ) & 1 ? 1500 : -1500;
            v += !t->shake ? 0 : (s_row.at * 2u * SHAKE_HZ / AUDIO_HZ) & 1 ? 1200 : -1200;
            s_row.left--;
            s_row.at++;
        }
        o[k] = (Sint16)v;
    }
}

static void front_tones(const hal_tone_t *t, int n, int times)
{
    if (!s_audio) {
        if (n <= 0 || SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            return; /* no speaker: the log has it */
        }
        SDL_AudioSpec want = {.freq = AUDIO_HZ, .format = AUDIO_S16SYS, .channels = 1,
                              .samples = 512, .callback = audio_fill};
        s_audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (!s_audio) {
            return;
        }
        SDL_PauseAudioDevice(s_audio, 0);
    }
    SDL_LockAudioDevice(s_audio);
    memset(&s_row, 0, sizeof(s_row));
    if (n > 0) {
        memcpy(s_row.t, t, (size_t)n * sizeof(*t));
        s_row.n = n;
        s_row.times = times;
        s_row.left = t[0].ms * (AUDIO_HZ / 100u) / 10u;
    }
    SDL_UnlockAudioDevice(s_audio);
}

/* The codec's and Bluetooth's sound (sim.h's pcm): queued on a second device at 48 kHz. */
static SDL_AudioDeviceID s_pcm;

static void front_pcm(const int16_t *lr, int frames, int volume)
{
    if (!s_pcm) {
        if (frames <= 0 || SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            return;
        }
        SDL_AudioSpec want = {.freq = 48000, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024};
        s_pcm = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (!s_pcm) {
            return;
        }
        SDL_PauseAudioDevice(s_pcm, 0);
    }
    if (frames < 0) {
        SDL_ClearQueuedAudio(s_pcm);
        return;
    }
    Sint16 out[1024];
    int scale = volume * volume; /* of 100 * 100: a level heard about as the device's */
    while (frames > 0) {
        int n = frames > 512 ? 512 : frames;
        for (int i = 0; i < n * 2; i++) {
            out[i] = (Sint16)((int32_t)lr[i] * scale / 10000);
        }
        SDL_QueueAudio(s_pcm, out, (Uint32)(n * 4));
        lr += n * 2;
        frames -= n;
    }
}

/* ---- Window ---------------------------------------------------------------------------- */

static void update_title(void)
{
    if (!s_window) {
        return;
    }
    char title[160], speed[64] = "";
    if (speed_on()) {
        snprintf(speed, sizeof(speed), " — %s speed (%.0fx slower)", speed_device()->name, speed_ratio());
    }
    snprintf(title, sizeof(title), "Almanac sim — %s — light %d%%%s",
             sim_panel_color_mode() ? "color" : "mono", sim_light(), speed);
    SDL_SetWindowTitle(s_window, title);
}

/* Physical sizes: s_panels[] above (confirm with each panel's own datasheet). */

static float true_size_zoom(void)
{
    float ppi = g_sim.ppi;
    const char *from = "--ppi";
    if (ppi <= 0) {
        float d = 0, h = 0, v = 0;
        if (SDL_GetDisplayDPI(0, &d, &h, &v) == 0 && v >= 50 && v <= 600) {
            ppi = v;
            from = "SDL (often wrong: pass --ppi)";
        } else {
            ppi = 96;
            from = "a guess (pass --ppi)";
        }
    }
    float w_mm, h_mm;
    const char *source;
    sim_panel_physical(&w_mm, &h_mm, &source);
    float zoom = ppi / (25400.0f / hal_lcd_info()->pitch_um);
    LOG_I(TAG, "true size: monitor %.0f ppi from %s, zoom %.3f", ppi, from, zoom);
    LOG_I(TAG, "panel: %s", source);
    LOG_I(TAG, "the panel should measure %.1f mm wide x %.1f mm tall; hold a ruler to it", w_mm,
          h_mm);
    return zoom;
}

bool sim_window_open(void)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        LOG_E(TAG, "SDL_Init: %s", SDL_GetError());
        return false;
    }
    float zoom = g_sim.zoom;
    if (g_sim.true_size) {
        zoom = true_size_zoom();
    } else if (zoom <=
               0) { /* fit: 2x if it fits, else as large as the screen's usable height allows */
        SDL_Rect r;
        zoom = 2;
        if (SDL_GetDisplayUsableBounds(0, &r) == 0) {
            float fit = (r.h - 60) / (float)PANEL_H; /* room for the title bar */
            zoom = fit < zoom ? (fit < 1 ? 1 : fit) : zoom;
        }
    }
    /* Resizable: the panel image scales to the window (SDL_RenderSetLogicalSize), and mouse
     * positions are mapped back to panel pixels. */
    /* True size: a fixed window (tiling window managers float it rather than stretch it),
     * smoothed, since the panel's pixels may be smaller than the monitor's. */
    if (g_sim.true_size) {
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    }
    s_window = SDL_CreateWindow("Almanac sim", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                (int)(PANEL_W * zoom + 0.5f), (int)(PANEL_H * zoom + 0.5f),
                                g_sim.true_size ? 0 : SDL_WINDOW_RESIZABLE);
    if (!s_window) {
        LOG_E(TAG, "SDL_CreateWindow: %s", SDL_GetError());
        return false;
    }
    s_renderer = SDL_CreateRenderer(s_window, -1, 0);
    if (!s_renderer) {
        LOG_E(TAG, "SDL_CreateRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_RenderSetLogicalSize(s_renderer, PANEL_W, PANEL_H);
    s_texture = SDL_CreateTexture(s_renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                  PANEL_W, PANEL_H);
    s_wake_event_type = SDL_RegisterEvents(1);
    update_title();
    g_front = &s_front;
    return true;
}

void sim_window_close(void)
{
    if (s_audio) {
        SDL_CloseAudioDevice(s_audio);
        s_audio = 0;
    }
    if (s_texture) {
        SDL_DestroyTexture(s_texture);
    }
    if (s_renderer) {
        SDL_DestroyRenderer(s_renderer);
    }
    if (s_window) {
        SDL_DestroyWindow(s_window);
    }
    s_texture = NULL;
    s_renderer = NULL;
    s_window = NULL;
    g_front = NULL;
    if (!g_sim.headless) {
        SDL_Quit();
    }
}

static void front_present(void)
{
    if (!s_window) {
        return;
    }
    SDL_UpdateTexture(s_texture, NULL, sim_phone() ? sim_phone_body() : sim_panel_pixels(), PANEL_W * (int)sizeof(uint32_t));
    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, NULL, NULL);
    SDL_RenderPresent(s_renderer);
    update_title();
}

/* ---- Input translation (interactive) --------------------------------------------------- */

static bool s_mouse_down;
static int s_last_x = -1, s_last_y = -1;

static void mouse_to_screen(int wx, int wy, int *x, int *y)
{
    /* Window coordinates -> panel pixels; SDL_RenderSetLogicalSize already maps mouse
     * coordinates to the logical size. */
    *x = wx < 0 ? 0 : (wx >= PANEL_W ? PANEL_W - 1 : wx);
    *y = wy < 0 ? 0 : (wy >= PANEL_H ? PANEL_H - 1 : wy);
}

static evt_key_t map_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_p:
        return KEY_POWER;
    case SDLK_1:
        return KEY_APP1;
    case SDLK_2:
        return KEY_APP2;
    case SDLK_3:
        return KEY_APP3;
    case SDLK_4:
        return KEY_APP4;
    case SDLK_UP:
        return KEY_UP;
    case SDLK_DOWN:
        return KEY_DOWN;
    case SDLK_LEFT:
        return KEY_LEFT;
    case SDLK_RIGHT:
        return KEY_RIGHT;
    case SDLK_h:
        return KEY_HOME;
    case SDLK_TAB:
        return KEY_MENU;
    case SDLK_c:
        return KEY_CALC;
    case SDLK_f:
        return KEY_FIND;
    case SDLK_PAGEUP: /* the side buttons, as the phone's */
    case SDLK_RIGHTBRACKET:
        return KEY_VOL_UP;
    case SDLK_PAGEDOWN:
    case SDLK_LEFTBRACKET:
        return KEY_VOL_DOWN;
    default:
        return KEY_NONE;
    }
}

/* ---- The phone: its keys with the mouse or on the PC's keyboard (sim/README.md) ---- */

static int s_mouse_key;

static void phone_press(int key, bool down)
{
    if (key != KEY_NONE) {
        evt_post_key(down ? EVT_KEY_DOWN : EVT_KEY_UP, (evt_key_t)key);
        front_present();
    }
}

static int phone_map(SDL_Keycode k)
{
    static const struct {
        SDL_Keycode sym;
        int key;
    } m[] = {
        {SDLK_UP, KEY_UP}, {SDLK_DOWN, KEY_DOWN}, {SDLK_LEFT, KEY_LEFT}, {SDLK_RIGHT, KEY_RIGHT},
        {SDLK_RETURN, KEY_OK}, {SDLK_KP_ENTER, KEY_OK}, {SDLK_BACKSPACE, KEY_BACK},
        {SDLK_F1, KEY_SOFT1}, {SDLK_F2, KEY_SOFT2}, {SDLK_F3, KEY_CALL}, {SDLK_F4, KEY_END},
        {SDLK_F6, KEY_APP1}, {SDLK_F7, KEY_APP2}, {SDLK_F8, KEY_APP3},
        {SDLK_PAGEUP, KEY_VOL_UP}, {SDLK_PAGEDOWN, KEY_VOL_DOWN},
        {SDLK_RIGHTBRACKET, KEY_VOL_UP}, {SDLK_LEFTBRACKET, KEY_VOL_DOWN},
        {SDLK_ASTERISK, KEY_STAR}, {SDLK_KP_MULTIPLY, KEY_STAR}, {SDLK_s, KEY_STAR},
        {SDLK_HASH, KEY_HASH}, {SDLK_KP_DIVIDE, KEY_HASH}, {SDLK_d, KEY_HASH},
    };
    for (size_t i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
        if (m[i].sym == k) {
            return m[i].key;
        }
    }
    if (k >= SDLK_0 && k <= SDLK_9) {
        return KEY_0 + (int)(k - SDLK_0);
    }
    if (k >= SDLK_KP_1 && k <= SDLK_KP_9) {
        return KEY_0 + 1 + (int)(k - SDLK_KP_1);
    }
    return k == SDLK_KP_0 ? KEY_0 : KEY_NONE;
}

/* True: it was the phone's. */
static bool phone_event(const SDL_Event *ev)
{
    switch (ev->type) {
    case SDL_MOUSEBUTTONDOWN:
        s_mouse_key = ev->button.button == SDL_BUTTON_LEFT ? sim_phone_key_at(ev->button.x, ev->button.y)
                                                           : KEY_NONE;
        phone_press(s_mouse_key, true);
        return true;
    case SDL_MOUSEBUTTONUP:
        phone_press(s_mouse_key, false);
        s_mouse_key = KEY_NONE;
        return true;
    case SDL_MOUSEMOTION:
        return true;
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        int key = phone_map(ev->key.keysym.sym);
        if (ev->key.keysym.sym == SDLK_l) {
            if (ev->type == SDL_KEYDOWN && !ev->key.repeat) {
                sim_phone_lid(!hal_lid_closed());
                front_present();
            }
            return true;
        }
        if (key != KEY_NONE && !ev->key.repeat && (!hal_lid_closed() || key == KEY_VOL_UP || key == KEY_VOL_DOWN)) {
            phone_press(key, ev->type == SDL_KEYDOWN);
        }
        return key != KEY_NONE;
    }
    default:
        return false;
    }
}

/* Returns true if an OS event was posted. */
static bool handle_sdl_event(const SDL_Event *ev)
{
    int x, y;
    if (sim_phone() && phone_event(ev)) {
        return true;
    }
    switch (ev->type) {
    case SDL_QUIT:
        os_quit();
        return true;
    case SDL_MOUSEBUTTONDOWN:
        if (ev->button.button != SDL_BUTTON_LEFT) {
            return false;
        }
        mouse_to_screen(ev->button.x, ev->button.y, &x, &y);
        s_mouse_down = true;
        s_last_x = x;
        s_last_y = y;
        return sim_post_pen(EVT_PEN_DOWN, x, y);
    case SDL_MOUSEMOTION:
        if (!s_mouse_down) {
            return false;
        }
        mouse_to_screen(ev->motion.x, ev->motion.y, &x, &y);
        if (x == s_last_x && y == s_last_y) {
            return false;
        }
        s_last_x = x;
        s_last_y = y;
        return sim_post_pen(EVT_PEN_MOVE, x, y);
    case SDL_MOUSEBUTTONUP:
        if (ev->button.button != SDL_BUTTON_LEFT || !s_mouse_down) {
            return false;
        }
        mouse_to_screen(ev->button.x, ev->button.y, &x, &y);
        s_mouse_down = false;
        return sim_post_pen(EVT_PEN_UP, x, y);
    case SDL_MOUSEWHEEL:
        sim_set_wheel((hal_wheel_level() < 0 ? 0 : hal_wheel_level()) + ev->wheel.y * 5);
        return true;
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        SDL_Keycode k = ev->key.keysym.sym;
        bool down = ev->type == SDL_KEYDOWN;
        if (down && k == SDLK_ESCAPE) {
            os_quit();
            return true;
        }
        if (down && (k == SDLK_m || k == SDLK_F2)) {
            ui_theme_set_color(!ui_theme_is_color());
            return evt_post_simple(EVT_NIL); /* let the loop flush */
        }
        if (down && (k == SDLK_PLUS || k == SDLK_EQUALS || k == SDLK_KP_PLUS)) {
            sim_set_wheel((hal_wheel_level() < 0 ? 0 : hal_wheel_level()) + 5);
            return true;
        }
        if (down && (k == SDLK_MINUS || k == SDLK_KP_MINUS)) {
            sim_set_wheel(hal_wheel_level() <= 0 ? 0 : hal_wheel_level() - 5);
            return true;
        }
        if (down && (k == SDLK_j || k == SDLK_b)) {
            /* J: headphones into or out of the jack; B: the Bluetooth headphones come into
             * range or leave (aout_fake.c, as the scripts' jack and btaudio) */
            static bool jack, away;
            char a0[8], a1[8];
            snprintf(a0, sizeof(a0), "%s", k == SDLK_j ? "jack" : "btaudio");
            if (k == SDLK_j) {
                jack = !jack;
                snprintf(a1, sizeof(a1), "%s", jack ? "in" : "out");
            } else {
                away = !away;
                snprintf(a1, sizeof(a1), "%s", away ? "away" : "near");
            }
            char *argv[] = {a0, a1};
            const char *why;
            if (!sim_aout_command(2, argv, &why)) {
                fprintf(stderr, "%s\n", why);
            }
            return false;
        }
        if (down && k == SDLK_F5) { /* a remote's button pressed at the IR receiver */
            static uint32_t sample = 0x20DF10EFu;
            hal_ir_code_t c;
            ir_nec_encode(sample, &c);
            sample += 0x00010001u;
            sim_ir_receive(&c);
            return false;
        }
        if (down && k == SDLK_F9) { /* the device's speed on or off (speed.h) */
            speed_set(!speed_on());
            char t[160];
            speed_describe(t, sizeof(t));
            LOG_I("speed", "%s", t);
            update_title();
            return false;
        }
        if (down && k == SDLK_F12) {
            sim_screenshot(g_sim.screenshot_path ? g_sim.screenshot_path : "screenshot.png");
            return false;
        }
        evt_key_t key = map_key(k);
        if (key == KEY_NONE || ev->key.repeat) {
            return false;
        }
        return evt_post_key(down ? EVT_KEY_DOWN : EVT_KEY_UP, key);
    }
    case SDL_WINDOWEVENT:
        if (ev->window.event == SDL_WINDOWEVENT_EXPOSED) {
            front_present();
        }
        return false;
    default:
        return false;
    }
}

static uint64_t front_ticks(void)
{
    return SDL_GetTicks64();
}

static void front_wait(int32_t wait_ms)
{
    SDL_Event ev;
    int got = wait_ms < 0 ? SDL_WaitEvent(&ev) : SDL_WaitEventTimeout(&ev, wait_ms);
    if (!got) {
        return; /* timeout: the HAL re-checks the script and the OS timeout */
    }
    do {
        if (ev.type != s_wake_event_type) {
            handle_sdl_event(&ev);
        }
    } while (SDL_PollEvent(&ev));
}

static void front_wake(void)
{
    /* Wakes SDL_WaitEvent if an event is posted from another thread. */
    if (s_window && s_wake_event_type != (Uint32)-1) {
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = s_wake_event_type;
        SDL_PushEvent(&ev);
    }
}
