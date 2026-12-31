/*
 * hal_common.c — the HAL functions (hal.h) that are the same on every chip: they need only
 * the port's (hal/port.h). Also hal_features(), from the parts the device was built with
 * (PDA_HAS_*, firmware/parts.cmake).
 */
#include <stdio.h>

#include "boot.h"
#include "hal.h"
#include "port.h"

static port_sem_t s_events;

void hal_common_init(void)
{
    s_events = port_sem_new();
}

/* ---- What this device has -------------------------------------------------------------- */

uint32_t hal_features(void)
{
    static const struct {
        bool has;
        uint8_t feature;
    } built[] = {
        {PDA_HAS_WIFI, PDA_FEAT_WIFI},       {PDA_HAS_BT, PDA_FEAT_BLUETOOTH},
        {PDA_HAS_IR, PDA_FEAT_REMOTE},       {PDA_HAS_TOUCH, PDA_FEAT_TOUCH},
        {PDA_HAS_LIGHT, PDA_FEAT_LIGHT},     {PDA_HAS_CARD, PDA_FEAT_CARD},
        {PDA_HAS_MODULES, PDA_FEAT_MODULES},
        {PDA_HAS_VIBRATE, PDA_FEAT_VIBRATE},
    };
    uint32_t f = 0;
    for (unsigned i = 0; i < sizeof(built) / sizeof(built[0]); i++) {
        if (built[i].has) {
            f |= HAL_FEAT(built[i].feature);
        }
    }
    /* Alert sounds: a buzzer, or the built-in speaker once its codec answered (tones.c). */
    f |= hal_tone_outs() ? HAL_FEAT(PDA_FEAT_SOUND) : 0;
    /* These say themselves whether their chip answered. */
    f |= hal_nfc_present() ? HAL_FEAT(PDA_FEAT_NFC) : 0;
    f |= hal_irda_present() ? HAL_FEAT(PDA_FEAT_IRBEAM) : 0;
    f |= hal_lcd_info()->color ? HAL_FEAT(PDA_FEAT_COLOR) : 0;
    return f;
}

/* A device whose pins.h defines PDA_KEYPAD_PHONE has a phone's keys (docs/phone.md). Its small
 * outer screen needs a driver, which no part has yet. */
hal_keypad_t hal_keypad(void)
{
#ifdef PDA_KEYPAD_PHONE
    return HAL_KEYPAD_PHONE;
#else
    return HAL_KEYPAD_NONE;
#endif
}

bool hal_lid_info(int *width, int *height)
{
    *width = *height = 0;
    return false;
}

bool hal_lid_closed(void)
{
    return false;
}

void hal_lid_flush(const uint8_t *px)
{
    (void)px;
}

hal_lid_kind_t hal_lid_kind(void)
{
    return HAL_LID_MEMORY;
}

void hal_lid_refresh(const uint8_t *px)
{
    hal_lid_flush(px);
}

bool hal_lid_light_present(void)
{
    return false;
}

void hal_lid_light(int pct)
{
    (void)pct;
}

/* Sleeping in place while dozing: not yet (Phase 2, written with the board in hand). Until then
 * a closed phone set to Sleep waits awake, as Doze does. */
bool hal_power_nap(int32_t ms)
{
    (void)ms;
    return false;
}

/* ---- Time, chance ---------------------------------------------------------------------- */

uint64_t hal_time_ms(void)
{
    return port_time_us() / 1000;
}

int hal_keys_settle_ms(void)
{
    return 200; /* keys_gpio's first look takes ~15 ms; the TCA8418's first event a little more */
}

void hal_restart(void)
{
    port_restart();
}

/* ---- Firmware updates (port_fw_*, hal/port.h) ---- */

#ifndef PDA_VERSION
#define PDA_VERSION "unknown"
#endif
#ifndef PDA_BUILD
#define PDA_BUILD 0
#endif
#ifndef PDA_FW_DEVICE
#define PDA_FW_DEVICE "unknown"
#endif

void hal_fw_id(hal_fw_id_t *id)
{
    id->version = PDA_VERSION;
    id->build = PDA_BUILD;
    id->device = PDA_FW_DEVICE;
}

uint32_t hal_fw_slot(void)
{
    return port_fw_slot();
}

bool hal_fw_trial(void)
{
    return port_fw_trial();
}

bool hal_fw_erase(uint32_t off, uint32_t n)
{
    return port_fw_erase(off, n);
}

bool hal_fw_write(uint32_t off, const void *buf, uint32_t n)
{
    return port_fw_write(off, buf, n);
}

void hal_fw_read(uint32_t off, void *buf, uint32_t n)
{
    port_fw_read(off, buf, n);
}

bool hal_fw_start(void)
{
    port_fw_start(); /* returns only if it can't */
    return false;
}

bool hal_fw_keep(void)
{
    return port_fw_keep();
}

void hal_delay_us(unsigned us)
{
    if (us >= 2000) {
        port_sleep_ms((us + 999) / 1000); /* let other tasks run */
    } else {
        port_spin_us(us);
    }
}

uint32_t hal_random(void)
{
    return port_random();
}

/* ---- Events ---------------------------------------------------------------------------- */

void hal_wait_for_event(int32_t timeout_ms)
{
    /* Nothing else to run: the kernel idles the core until a signal or the time. */
    port_sem_take(s_events, timeout_ms < 0 ? PORT_FOREVER : (int)timeout_ms);
}

void hal_signal_event(void)
{
    if (s_events) {
        port_sem_give(s_events);
    }
}

/* ---- Background work (hal.h): a task on port_task's PORT_PRIO_WORK (core 1 on the RP2350) ---- */

#define WORKERS 2

struct hal_worker {
    bool (*fn)(void *arg);
    void *arg;
    port_sem_t wake;
};

static struct hal_worker s_workers[WORKERS];
static int s_nworkers;

static void worker_task(void *p)
{
    struct hal_worker *w = p;
    for (;;) {
        port_sem_take(w->wake, PORT_FOREVER); /* asleep until there is work */
        while (w->fn(w->arg)) {
        }
    }
}

hal_worker_t *hal_worker_start(const char *name, bool (*fn)(void *arg), void *arg,
                               unsigned stack_bytes)
{
    if (s_nworkers >= WORKERS) {
        return NULL;
    }
    struct hal_worker *w = &s_workers[s_nworkers];
    w->fn = fn;
    w->arg = arg;
    w->wake = port_sem_new();
    if (!w->wake || !port_task(name, worker_task, w, stack_bytes, PORT_PRIO_WORK)) {
        LOG_W("hal", "no worker for %s: done in the OS's loop", name);
        return NULL; /* (the semaphore is kept: there are only two) */
    }
    s_nworkers++;
    return w;
}

void hal_worker_wake(hal_worker_t *w)
{
    if (w) {
        port_sem_give(w->wake);
    }
}

hal_mutex_t hal_mutex_new(void)
{
    return port_lock_new();
}

void hal_mutex_lock(hal_mutex_t m)
{
    if (m) {
        port_lock(m);
    }
}

void hal_mutex_unlock(hal_mutex_t m)
{
    if (m) {
        port_unlock(m);
    }
}

uint32_t hal_critical_enter(void)
{
    return port_critical_enter();
}

void hal_critical_exit(uint32_t state)
{
    port_critical_exit(state);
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

bool hal_is_const(const void *p)
{
#ifdef PORT_IS_CONST
    return PORT_IS_CONST(p);
#else
    (void)p;
    return true;
#endif
}
