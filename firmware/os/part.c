#include "os/part.h"

#include <stdio.h>
#include <string.h>

#include "os/air.h"
#include "os/cfg.h"
#include "os/os.h"

#define TAG "part"

typedef struct {
    const char *name, *title, *module;
} feat_t;

/* By PDA_FEAT_*. The names are part of the app API (manifests, Lua): never change one. */
static const feat_t s_feat[PDA_FEAT_COUNT] = {
    [PDA_FEAT_WIFI] = {"wifi", "Wi-Fi", NULL},
    [PDA_FEAT_BLUETOOTH] = {"bluetooth", "Bluetooth", NULL},
    [PDA_FEAT_NFC] = {"nfc", "NFC", NULL},
    [PDA_FEAT_REMOTE] = {"remote", "Infrared remote", NULL},
    [PDA_FEAT_IRBEAM] = {"irbeam", "Infrared beaming", NULL},
    [PDA_FEAT_LOCATION] = {"location", "GPS", "a GPS module"},
    [PDA_FEAT_CAMERA] = {"camera", "Camera", "a camera module"},
    [PDA_FEAT_MICROPHONE] = {"microphone", "Microphone", "an audio or camera module"},
    [PDA_FEAT_SPEAKER] = {"speaker", "Speaker", "an audio module"},
    [PDA_FEAT_MESH] = {"mesh", "Mesh radio", "a Meshtastic module"},
    [PDA_FEAT_CELLULAR] = {"cellular", "Cellular", "a cellular module"},
    [PDA_FEAT_CLIMATE] = {"climate", "Air sensors", "an environment sensor module"},
    [PDA_FEAT_THERMAL] = {"thermal", "Thermal camera", "a thermal camera module"},
    [PDA_FEAT_FINGERPRINT] = {"fingerprint", "Fingerprint reader", "a fingerprint module"},
    [PDA_FEAT_KEYBOARD] = {"keyboard", "Keyboard", "a keyboard module"},
    [PDA_FEAT_SERIAL] = {"serial", "Serial port", "a Maker module"},
    [PDA_FEAT_COLOR] = {"color", "Color screen", NULL},
    [PDA_FEAT_TOUCH] = {"touch", "Touchscreen", NULL},
    [PDA_FEAT_LIGHT] = {"light", "Screen light", NULL},
    [PDA_FEAT_CARD] = {"card", "Memory card", NULL},
    [PDA_FEAT_MODULES] = {"modules", "Module connector", NULL},
    [PDA_FEAT_SOUND] = {"sound", "Alert sounds", NULL}, /* a buzzer or the speaker */
    [PDA_FEAT_VIBRATE] = {"vibrate", "Vibration", NULL},
    [PDA_FEAT_RADIO] = {"radio", "Radio", "a radio module"},
};

static uint8_t s_src[PDA_FEAT_COUNT]; /* PDA_HERE_* */
static uint8_t s_part1[PDA_FEAT_COUNT]; /* the built-in part with it (hal_part()) + 1, or 0 */
static uint32_t s_module;             /* what the module that is in brings */
static uint32_t s_lost;               /* what went with the last module, with nothing left */
static uint32_t s_keep;               /* part_keep_on() */
static uint32_t s_on;                 /* the built-in parts that are powered, a bit each */
static bool s_started;                /* the services are ready for news */
static const char *s_app = "";        /* the app running */

/* Its built-in part, or -1. */
static int part_of(int f)
{
    return s_part1[f] - 1;
}

static bool valid(int f)
{
    return f > 0 && f < PDA_FEAT_COUNT;
}

const char *part_name(int f)
{
    return valid(f) ? s_feat[f].name : NULL;
}

const char *part_title(int f)
{
    return valid(f) ? s_feat[f].title : NULL;
}

const char *part_module_hint(int f)
{
    return valid(f) ? s_feat[f].module : NULL;
}

int part_by_name(const char *name)
{
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        if (!strcmp(name, s_feat[f].name)) {
            return f;
        }
    }
    return 0;
}

int part_src(int f)
{
    return valid(f) ? s_src[f] : PDA_HERE_NO;
}

static bool built_in(int f)
{
    return (hal_features() & HAL_FEAT(f)) || part_of(f) >= 0;
}

bool part_has_both(int f)
{
    return valid(f) && (s_module & HAL_FEAT(f)) && built_in(f);
}

static void key_of(int f, char *out, int cap)
{
    snprintf(out, (size_t)cap, "part.%s", s_feat[f].name);
}

bool part_prefers_builtin(int f)
{
    char k[24];
    if (!valid(f)) {
        return false;
    }
    key_of(f, k, sizeof(k));
    return !strcmp(cfg_get_str(k, ""), "builtin");
}

const char *part_provider(int f)
{
    if (part_src(f) == PDA_HERE_MODULE) {
        const exp_module_t *m = exp_module();
        return m ? m->name : "";
    }
    if (part_src(f) == PDA_HERE_BUILTIN && part_of(f) >= 0) {
        return hal_part(part_of(f))->name;
    }
    return part_src(f) == PDA_HERE_BUILTIN ? s_feat[f].title : "";
}

/* ---- Which one is used ---- */

static int pick(int f)
{
    bool module = (s_module & HAL_FEAT(f)) != 0;
    if (built_in(f) && (!module || part_prefers_builtin(f))) {
        return PDA_HERE_BUILTIN;
    }
    return module ? PDA_HERE_MODULE : PDA_HERE_NO;
}

static void post(int part, int id)
{
    evt_post_ctl(EVT_PART, (unsigned)id, part);
}

/* Powers the built-in parts that are used now, and turns the others off. One that is only
 * powered for its app (EXP_FLAG_APP_POWER) needs the app, or a service keeping it on. */
static void power(void)
{
    if (!s_started) {
        return;
    }
    for (int i = 0; i < hal_part_count(); i++) {
        const hal_part_t *p = hal_part(i);
        bool want = false;
        for (int f = 1; f < PDA_FEAT_COUNT; f++) {
            if (part_of(f) == i && s_src[f] == PDA_HERE_BUILTIN &&
                (!(p->flags & EXP_FLAG_APP_POWER) || (s_keep & HAL_FEAT(f)) ||
                 (p->app && !strcmp(p->app, s_app)))) {
                want = true;
            }
        }
        bool on = (s_on & (1u << i)) != 0;
        if (air_stops(p->features)) { /* airplane mode; a modem goes by cell_set_on() */
            want = want && on && (p->features & HAL_FEAT(PDA_FEAT_CELLULAR));
        }
        if (want && !on) {
            LOG_I(TAG, "built-in \"%s\" on", p->name);
            hal_part_power(i, true);
            s_on |= 1u << i;
            if (p->baud && !hal_part_uart_open(i, p->baud)) {
                LOG_W(TAG, "its UART at %lu baud did not open", (unsigned long)p->baud);
            }
            post(i, EXP_EV_READY);
        } else if (!want && on) {
            LOG_I(TAG, "built-in \"%s\" off", p->name);
            hal_part_uart_close(i);
            hal_part_power(i, false);
            s_on &= ~(1u << i);
        }
    }
}

void part_air_changed(void)
{
    power();
}

/* Works out the sources again and tells the OS and the app what changed. */
static void update(void)
{
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        int now = pick(f);
        if (now == s_src[f]) {
            continue;
        }
        s_src[f] = (uint8_t)now;
        if (s_started) {
            static const char *const where[] = {"not here", "built in", "from the module"};
            LOG_I(TAG, "%s: %s", s_feat[f].name, where[now]);
            evt_post_ctl(EVT_FEATURE, (unsigned)f, now);
        }
    }
    power();
}

void part_init(void)
{
    s_module = s_lost = s_keep = s_on = 0;
    s_started = false;
    s_app = "";
    for (int f = 0; f < PDA_FEAT_COUNT; f++) {
        s_part1[f] = 0;
        s_src[f] = PDA_HERE_NO;
        for (int i = 0; f && i < hal_part_count(); i++) {
            if (hal_part(i)->features & HAL_FEAT(f)) {
                s_part1[f] = (uint8_t)(i + 1);
                break;
            }
        }
    }
    update();
}

void part_start(void)
{
    s_started = true;
    power();
    for (int i = 0; i < hal_part_count(); i++) {
        if (!(s_on & (1u << i))) {
            hal_part_power(i, false); /* one left on while the device was off */
        }
    }
}

void part_set_builtin(int f, bool builtin)
{
    char k[24];
    if (!valid(f)) {
        return;
    }
    key_of(f, k, sizeof(k));
    cfg_set_str(k, builtin ? "builtin" : "");
    int was = s_src[f];
    if (was == PDA_HERE_MODULE && builtin && built_in(f) && (s_keep & HAL_FEAT(f))) {
        exp_keep_on(false); /* the module is let go; the built-in part is kept on instead */
    }
    update();
    if (was != s_src[f] && s_src[f] == PDA_HERE_MODULE) { /* the module takes over */
        if (s_keep & HAL_FEAT(f)) {
            exp_keep_on(true);
        }
        evt_post_ctl(EVT_EXP, EXP_EV_READY, 0);
    }
}

/* ---- The module ---- */

uint32_t part_module_features(const exp_module_t *m)
{
    static const uint32_t of[] = {
        [EXP_PRODUCT_MESH] = HAL_FEAT(PDA_FEAT_MESH),
        [EXP_PRODUCT_CAMERA] = HAL_FEAT(PDA_FEAT_CAMERA) | HAL_FEAT(PDA_FEAT_MICROPHONE),
        [EXP_PRODUCT_GPS] = HAL_FEAT(PDA_FEAT_LOCATION),
        [EXP_PRODUCT_ENV] = HAL_FEAT(PDA_FEAT_CLIMATE),
        [EXP_PRODUCT_KEYBOARD] = HAL_FEAT(PDA_FEAT_KEYBOARD),
        [EXP_PRODUCT_AUDIO] = HAL_FEAT(PDA_FEAT_MICROPHONE) | HAL_FEAT(PDA_FEAT_SPEAKER),
        [EXP_PRODUCT_THERMAL] = HAL_FEAT(PDA_FEAT_THERMAL),
        [EXP_PRODUCT_FINGERPRINT] = HAL_FEAT(PDA_FEAT_FINGERPRINT),
        [EXP_PRODUCT_MAKER] = HAL_FEAT(PDA_FEAT_SERIAL),
        [EXP_PRODUCT_CELLULAR] = HAL_FEAT(PDA_FEAT_CELLULAR),
        [EXP_PRODUCT_RADIO] = HAL_FEAT(PDA_FEAT_RADIO),
    };
    return m->vendor == EXP_VENDOR_PICO_PDA && m->product < sizeof(of) / sizeof(of[0])
               ? of[m->product]
               : 0;
}

bool part_module_in(const exp_module_t *m)
{
    s_module = part_module_features(m);
    update();
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        if (s_src[f] == PDA_HERE_MODULE && (s_keep & HAL_FEAT(f))) {
            return true;
        }
    }
    return false;
}

void part_module_out(void)
{
    s_lost = 0;
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        if (s_src[f] == PDA_HERE_MODULE && !built_in(f)) {
            s_lost |= HAL_FEAT(f);
        }
    }
    s_keep &= ~s_lost; /* its service hears EXP_EV_REMOVED and stops */
    s_module = 0;
    update();
}

void part_app_starting(const char *app)
{
    s_app = app ? app : "";
    power();
}

void part_app_stopped(const char *app)
{
    (void)app;
    s_app = "";
    power();
}

/* ---- For the services ---- */

static bool part_on(int f)
{
    return part_src(f) == PDA_HERE_BUILTIN && part_of(f) >= 0 && (s_on & (1u << part_of(f)));
}

bool part_powered(int f)
{
    return part_src(f) == PDA_HERE_MODULE ? exp_powered() : part_on(f);
}

void part_keep_on(int f, bool on)
{
    uint32_t was = s_keep;
    s_keep = on ? s_keep | HAL_FEAT(f) : s_keep & ~HAL_FEAT(f);
    if (part_src(f) == PDA_HERE_MODULE) {
        exp_keep_on(on);
    }
    if (s_keep != was) {
        power();
    }
}

void part_keep_on_from_boot(int f, bool on)
{
    s_keep = on ? s_keep | HAL_FEAT(f) : s_keep & ~HAL_FEAT(f);
    exp_keep_on_from_boot(on);
    power();
}

bool part_uart_open(int f, uint32_t baud)
{
    if (!part_powered(f)) {
        return false;
    }
    if (s_src[f] == PDA_HERE_MODULE) {
        return hal_exp_uart_open(baud ? baud : exp_module()->baud);
    }
    return hal_part_uart_open(part_of(f), baud ? baud : hal_part(part_of(f))->baud);
}

int part_uart_write(int f, const uint8_t *data, int len)
{
    if (part_src(f) == PDA_HERE_MODULE) {
        return hal_exp_uart_write(data, len);
    }
    return part_on(f) ? hal_part_uart_write(part_of(f), data, len) : 0;
}

int part_uart_read(int f, uint8_t *buf, int cap)
{
    if (part_src(f) == PDA_HERE_MODULE) {
        return hal_exp_uart_read(buf, cap);
    }
    return part_on(f) ? hal_part_uart_read(part_of(f), buf, cap) : 0;
}

int part_i2c(int f, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (part_src(f) == PDA_HERE_MODULE) {
        return exp_i2c(addr, tx, ntx, rx, nrx);
    }
    return part_on(f) ? hal_part_i2c(part_of(f), addr, tx, ntx, rx, nrx) : -1;
}

int part_event(const evt_t *e, int f)
{
    if (e->type == EVT_PART) {
        return part_src(f) == PDA_HERE_BUILTIN && part_of(f) == e->ctl.value ? e->ctl.id : 0;
    }
    if (e->type != EVT_EXP) {
        return 0;
    }
    switch (e->ctl.id) {
    case EXP_EV_REMOVED:
        return s_lost & HAL_FEAT(f) ? EXP_EV_REMOVED : 0;
    case EXP_EV_READY:
    case HAL_EXP_EV_INT:
    case HAL_EXP_EV_UART:
        return part_src(f) == PDA_HERE_MODULE ? e->ctl.id : 0;
    default:
        return 0; /* a service's own news, for its app */
    }
}
