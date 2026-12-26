#include "os/air.h"
#include "os/exp.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/crc32.h"
#include "os/os.h"
#include "os/part.h"
#include "os/pkg.h"
#include "ui/form.h"

#define TAG   "exp"
#define TRIES 3 /* ID reads while the contacts settle */

static exp_state_t s_state = EXP_NONE;
static exp_module_t s_mod;
static bool s_powered; /* EXP_3V3 on for the ready module */
static bool s_at_start; /* the module was in when the OS started (a boot, or waking from off) */
static bool s_keep;    /* exp_keep_on(): powered even with its app closed */
static bool s_keep_boot; /* exp_keep_on_from_boot(): left on through exp_init() */
static bool s_hold;    /* exp_app_hold(): powered for the running app (pda_module_*) */
static uint8_t s_img[HAL_EXP_ID_SIZE];

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    wr16(p, (uint16_t)v);
    wr16(p + 2, (uint16_t)(v >> 16));
}

/* A NUL-padded string field: printable characters only. */
static void get_str(char *dst, const uint8_t *src, int n)
{
    int i = 0;
    for (; i < n && src[i]; i++) {
        dst[i] = src[i] < 0x20 || src[i] == 0x7F ? '?' : (char)src[i];
    }
    dst[i] = '\0';
}

bool exp_parse_id(const uint8_t *img, int len, exp_module_t *out)
{
    if (len < HAL_EXP_ID_SIZE || memcmp(img, "PDAX", 4) != 0 || img[4] != 1 ||
        crc32_update(0, img, 252) != rd32(img + 252)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->flags = img[5];
    out->vendor = rd16(img + 6);
    out->product = rd16(img + 8);
    out->revision = img[10];
    out->max_ma = rd16(img + 12);
    out->baud = rd32(img + 14);
    get_str(out->app, img + 18, 16);
    get_str(out->name, img + 34, 32);
    if (!out->name[0]) {
        snprintf(out->name, sizeof(out->name), "Module %04x:%04x", out->vendor, out->product);
    }
    return true;
}

void exp_build_id(const exp_module_t *m, uint8_t img[256])
{
    memset(img, 0, 256);
    memcpy(img, "PDAX", 4);
    img[4] = 1;
    img[5] = m->flags;
    wr16(img + 6, m->vendor);
    wr16(img + 8, m->product);
    img[10] = m->revision;
    wr16(img + 12, m->max_ma);
    wr32(img + 14, m->baud);
    memcpy(img + 18, m->app, strnlen(m->app, 16)); /* NUL-padded fields, no NUL when full */
    memcpy(img + 34, m->name, strnlen(m->name, 32));
    wr32(img + 252, crc32_update(0, img, 252));
}

void exp_id_set_data(uint8_t img[256], const uint8_t *data, int n)
{
    if (n > EXP_ID_DATA_SIZE) {
        n = EXP_ID_DATA_SIZE;
    }
    memset(img + EXP_ID_DATA_OFFSET, 0, EXP_ID_DATA_SIZE);
    if (n > 0) {
        memcpy(img + EXP_ID_DATA_OFFSET, data, (size_t)n);
    }
    wr32(img + 252, crc32_update(0, img, 252));
}

const uint8_t *exp_id_data(void)
{
    return s_state == EXP_READY ? s_img + EXP_ID_DATA_OFFSET : NULL;
}

exp_state_t exp_state(void)
{
    return s_state;
}

const exp_module_t *exp_module(void)
{
    return s_state == EXP_READY ? &s_mod : NULL;
}

static void tell_app(int id)
{
    evt_post_ctl(EVT_EXP, (unsigned)id, 0);
}

bool exp_powered(void)
{
    return s_state == EXP_READY && s_powered;
}

static bool its_app(const char *app)
{
    return app && s_mod.app[0] && !strcmp(app, s_mod.app);
}

static void power_off(void);

/* EXP_3V3 and the UART on (the board waits for the rail to settle). */
static void power_on(void)
{
    if (air_stops(part_module_features(&s_mod))) {
        if (s_powered) { /* on to read its ID */
            power_off();
        }
        return; /* airplane mode: it would send */
    }
    if (!s_powered) {
        hal_exp_power(true);
        s_powered = true;
    }
    if ((s_mod.flags & EXP_FLAG_UART) && s_mod.baud && !hal_exp_uart_open(s_mod.baud)) {
        LOG_W(TAG, "UART at %lu baud did not open", (unsigned long)s_mod.baud);
    }
}

static void power_off(void)
{
    hal_exp_uart_close();
    hal_exp_power(false);
    s_powered = false;
}

void exp_keep_on(bool on)
{
    s_keep = on;
    if (s_state != EXP_READY || !(s_mod.flags & EXP_FLAG_APP_POWER)) {
        return;
    }
    const os_app_t *now = os_current_app();
    if (on && !s_powered) {
        LOG_I(TAG, "\"%s\" kept on", s_mod.name);
        power_on();
        tell_app(EXP_EV_READY);
    } else if (!on && s_powered && !s_hold && !(now && its_app(now->name))) {
        LOG_I(TAG, "\"%s\" off until its app runs", s_mod.name);
        power_off();
    }
}

void exp_air_changed(void)
{
    if (s_state != EXP_READY) {
        return;
    }
    bool stop = air_stops(part_module_features(&s_mod));
    const os_app_t *now = os_current_app();
    /* (The modem goes by cell_set_on(): it leaves its network first.) */
    bool modem = (part_module_features(&s_mod) & HAL_FEAT(PDA_FEAT_CELLULAR)) != 0;
    if (stop && s_powered && !modem) {
        LOG_I(TAG, "\"%s\" off: airplane mode", s_mod.name);
        power_off();
        tell_app(EXP_EV_READY); /* its service starts afresh, and finds it off */
    } else if (!stop && !s_powered &&
               (!(s_mod.flags & EXP_FLAG_APP_POWER) || s_keep || s_hold ||
                (now && its_app(now->name)))) {
        power_on();
        tell_app(EXP_EV_READY);
    }
}

void exp_keep_on_from_boot(bool on)
{
    s_keep_boot = on;
}

void exp_app_hold(bool on)
{
    s_hold = on;
    if (s_state != EXP_READY || !(s_mod.flags & EXP_FLAG_APP_POWER)) {
        return;
    }
    const os_app_t *now = os_current_app();
    if (on && !s_powered) {
        LOG_I(TAG, "\"%s\" on for \"%s\"", s_mod.name, now ? now->name : "?");
        power_on();
        tell_app(EXP_EV_READY);
    } else if (!on && s_powered && !s_keep && !(now && its_app(now->name))) {
        LOG_I(TAG, "\"%s\" off until its app runs", s_mod.name);
        power_off();
    }
}

void exp_app_starting(const char *app)
{
    if (s_state == EXP_READY && (s_mod.flags & EXP_FLAG_APP_POWER) && its_app(app) &&
        !s_powered) {
        LOG_I(TAG, "\"%s\" on for its app", s_mod.name);
        power_on();
        tell_app(EXP_EV_READY); /* the app sees it start, after its own start */
    }
}

void exp_app_stopped(const char *app)
{
    if (s_state == EXP_READY && (s_mod.flags & EXP_FLAG_APP_POWER) && its_app(app) &&
        s_powered && !s_keep && !s_hold) {
        LOG_I(TAG, "\"%s\" off until its app runs again", s_mod.name);
        power_off();
    }
}

static void plugged(bool quiet)
{
    s_at_start = false; /* plugged in later: a real insertion */
    hal_exp_power(true); /* to read the EEPROM */
    s_powered = true;
    bool ok = false;
    for (int i = 0; i < TRIES && !ok; i++) {
        ok = hal_exp_read_id(s_img, sizeof(s_img)) == (int)sizeof(s_img) &&
             exp_parse_id(s_img, sizeof(s_img), &s_mod);
    }
    if (!ok) {
        power_off();
        s_state = EXP_UNKNOWN;
        LOG_W(TAG, "a module is in, but its ID could not be read");
        ui_alert(UI_ALERT_WARNING, "Expansion",
                 "This module is not known to the PDA, or it is not plugged in all the way. "
                 "Take it out and put it in again.",
                 "OK");
        return;
    }
    s_state = EXP_READY;
    if (part_module_in(&s_mod)) { /* a service waits for what it brings */
        s_keep = true;
    }
    LOG_I(TAG, "\"%s\" (%04x:%04x rev %u) is in; app \"%s\"", s_mod.name, s_mod.vendor,
          s_mod.product, s_mod.revision, s_mod.app);
    const os_app_t *app = s_mod.app[0] ? apps_find(s_mod.app) : NULL;
    const os_app_t *now = os_current_app();
    /* With EXP_FLAG_APP_POWER it stays on only if its app runs or is about to open. */
    const pkg_t *pkg = now ? pkg_of(now) : NULL;
    /* Not over an installed app that uses what the module brings: it was waiting for it. */
    bool wanted = pkg && ((pkg->info.needs | pkg->info.uses) & part_module_features(&s_mod));
    bool opening = (s_mod.flags & EXP_FLAG_OPEN) && app && app != now && !wanted && !quiet;
    if ((s_mod.flags & EXP_FLAG_APP_POWER) && !opening && !s_keep && !s_hold &&
        !(now && its_app(now->name))) {
        LOG_I(TAG, "\"%s\" off until its app runs", s_mod.name);
        power_off();
    } else {
        power_on();
    }
    tell_app(EXP_EV_READY);
    if ((s_mod.flags & EXP_FLAG_OPEN) && !wanted && !quiet) {
        if (app && app != os_current_app()) {
            os_switch_app(app);
        } else if (!app) {
            char msg[96];
            snprintf(msg, sizeof(msg), "The %.32s needs an app this PDA does not have.",
                     s_mod.name);
            ui_alert(UI_ALERT_INFO, "Expansion", msg, "OK");
        }
    }
}

static void unplugged(void)
{
    exp_state_t was = s_state;
    power_off();
    s_state = EXP_NONE;
    s_keep = false; /* the service hears EXP_EV_REMOVED and stops */
    s_hold = false; /* asked again by the app's next call */
    if (was != EXP_READY) {
        return;
    }
    LOG_I(TAG, "\"%s\" was taken out", s_mod.name);
    uint32_t had = part_module_features(&s_mod);
    part_module_out();
    tell_app(EXP_EV_REMOVED);
    const os_app_t *app = s_mod.app[0] ? apps_find(s_mod.app) : NULL;
    bool gone = had == 0; /* a module that brings no feature takes its app's work with it */
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        if ((had & HAL_FEAT(f)) && part_src(f) == PDA_HERE_NO) {
            gone = true; /* nothing built in to go on with */
        }
    }
    if (gone && app && app == os_current_app() && !(app->flags & OS_APP_MODULE_OPTIONAL)) {
        char msg[80];
        snprintf(msg, sizeof(msg), "The %.32s was taken out.", s_mod.name);
        ui_alert(UI_ALERT_INFO, "Expansion", msg, "OK");
        os_switch_app(os_home());
    }
}

/* Addresses on the shared main bus that modules must not use (docs/expansion.md): the
 * module's own ID EEPROM, and the PDA's chips (on Rev 0 the TCA8418 at 0x34, the TSC2007 at
 * 0x48 and the RV-3032 at 0x51). */
#define ID_EEPROM_ADDR 0x50

bool exp_i2c_reserved(uint8_t addr)
{
    return addr == ID_EEPROM_ADDR || hal_exp_i2c_own(addr);
}

int exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!exp_powered() || addr > 0x7F || exp_i2c_reserved(addr)) {
        return -1;
    }
    return hal_exp_i2c(addr, tx, ntx, rx, nrx);
}

void exp_init(void)
{
    s_state = EXP_NONE; /* a restart without a reset (the simulator) starts over too */
    s_powered = false;
    s_keep = s_keep_boot; /* gps_init() asks again after this */
    s_hold = false;
    if (!s_keep) {
        hal_exp_power(false);
    }
    s_at_start = hal_exp_present();
    if (s_at_start) { /* handled once the first app runs */
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 1);
    }
}

void exp_settle(void)
{
    if (s_state == EXP_NONE && hal_exp_present()) {
        plugged(true); /* not opening its app (over an alarm); the waiting HAL_EXP_EV_DETECT
                          then finds it done */
    }
}

bool exp_handle(const evt_t *e)
{
    if (e->type != EVT_EXP) {
        return false;
    }
    switch (e->ctl.id) {
    case HAL_EXP_EV_DETECT: {
        bool in = hal_exp_present(); /* the settled state, not the edge */
        s_at_start = s_at_start && in; /* out before it was handled: the next one is new */
        if (in && s_state == EXP_NONE) {
            /* In since the start (waking from off): back to the app the user had, unless
             * Settings > Parts says to open the module's app (EXP_OPEN_ON_WAKE). */
            plugged(s_at_start && !cfg_get_bool(EXP_OPEN_ON_WAKE, false));
        } else if (!in && s_state != EXP_NONE) {
            unplugged();
        }
        return true;
    }
    case HAL_EXP_EV_INT:
    case HAL_EXP_EV_UART:
        return !exp_powered(); /* for the module's app */
    default:
        return false; /* EXP_EV_*: for the app */
    }
}
