#include "os/screenrd.h"
#include "os/aout.h"
#include "os/game.h"
#include "os/keyborrow.h"
#include "os/macro.h"
#include "os/mail.h"
#include "os/call.h"
#include "os/cell.h"
#include "os/fprint.h"
#include "os/lock.h"
#include "os/media.h"
#include "os/radio.h"
#include "os/pda_radio.h"
#include "os/pda_media.h"
#include "os/os.h"
#include "os/safe.h"
#include "os/seal.h"
#include "os/screenpic.h"
#include "os/qr_act.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/air.h"
#include "os/alarm.h"
#include "os/appnet.h"
#include "os/bgwake.h"
#include "os/open.h"
#include "os/remind.h"
#include "os/lowbatt.h"
#include "os/notify.h"
#include "os/powerlog.h"
#include "os/recent.h"
#include "os/sounds.h"
#include "os/speech.h"
#include "os/volume.h"
#include "os/battuse.h"
#include "os/fwupd.h"
#include "os/wxwatch.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/tr.h"
#include "os/light.h"
#include "os/beam.h"
#include "os/irbeam.h"
#include "os/nfcbeam.h"
#include "os/dbindex.h"
#include "os/late.h"
#include "os/keypad.h"
#include "os/lid.h"
#include "os/torch.h"
#include "ui/phonebar.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/pda_mic.h"
#include "os/pda_play.h"
#include "os/pda_ble.h"
#include "os/pkg.h"
#include "os/find.h"
#include "os/statusbar.h"
#include "os/gps.h"
#include "os/kbd.h"
#include "os/link.h"
#include "os/mesh.h"
#include "os/bt.h"
#include "os/net.h"
#include "os/linknet.h"
#include "os/touchcal.h"
#include "os/tz.h"
#include "ui/toast.h"
#include "ui/volbar.h"
#include "ui/theme.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/kbd.h"
#include "ui/say.h"
#include "os/announce.h"
#include "ui/silk.h"

#define TAG "os"

static bool s_bg_wake;   /* this start is a background wake: no screen (os_run) */
static bool s_in_bg;     /* running background jobs now */
static bool s_bg_app;    /* a card app's background run (os/remind.h) is the app now */
static bool s_bg_user;   /* ...and the user (or an alarm) wants the device: stop it */
static uint64_t s_bg_until; /* when its time is up */
static const os_app_t *s_current;
static void (*s_between)(void);
static const os_app_t *s_next;
static const os_app_t *s_home;
static const os_app_t *s_sync; /* USB sync screen */
static const os_app_t *s_key_app[KEY_COUNT];
static const os_app_t *(*s_key_choice)(evt_key_t key); /* the user's choice, or NULL */
static bool s_silk_pen; /* the pen went down on the silkscreen */
/* The current app wants raw pen readings (os_touch_raw). */
static bool s_touch_raw;
static volatile bool s_quit;
static volatile bool s_cut;         /* simulated power loss: leave without stopping the app */
static uint64_t s_deadline;         /* hal_time_ms() for the next EVT_NIL, 0 = none */
static volatile bool s_stop_posted; /* one EVT_APP_STOP per app, however many requests */
#define INDEX_IDLE_MS 1500 /* without input before index files are written */
static uint64_t s_last_input;       /* hal_time_ms() of the last pen or key event */
static bool s_off;                  /* turning off once the app has stopped */

static uint8_t *s_app_heap; /* hal_app_heap(), fetched on first use */
static size_t s_app_heap_size;
static size_t s_app_heap_used;
static size_t s_app_heap_top; /* bytes lent from its top end (os_app_take_top) */

static size_t app_heap_size(void)
{
    if (!s_app_heap) {
        s_app_heap = hal_app_heap(&s_app_heap_size);
        if (!s_app_heap_size) {
            LOG_E(TAG, "no app heap (PSRAM not working)");
        }
    }
    return s_app_heap_size;
}

void *os_app_alloc(size_t size)
{
    void *p = os_app_alloc_raw(size);
    if (p) {
        memset(p, 0, size);
    }
    return p;
}

void *os_app_alloc_raw(size_t size)
{
    size = (size + 7u) & ~(size_t)7u;
    size_t total = app_heap_size() - s_app_heap_top;
    if (size > total - s_app_heap_used) {
        LOG_E(TAG, "app heap full: %u bytes wanted, %u free", (unsigned)size,
              (unsigned)(total - s_app_heap_used));
        return NULL;
    }
    void *p = s_app_heap + s_app_heap_used;
    s_app_heap_used += size;
    return p;
}

size_t os_app_heap_mark(void)
{
    return s_app_heap_used;
}

void os_app_heap_release(size_t mark)
{
    if (mark <= s_app_heap_used) {
        s_app_heap_used = mark;
    }
}

size_t os_app_heap_free(void)
{
    return app_heap_size() - s_app_heap_top - s_app_heap_used;
}

void *os_app_take_top(size_t size)
{
    size = (size + 15u) & ~(size_t)15u;
    size_t total = app_heap_size();
    if (s_app_heap_top || size + 64u * 1024u > total - s_app_heap_used) {
        return NULL; /* taken already, or the app would be left with almost nothing */
    }
    s_app_heap_top = size;
    return s_app_heap + total - size;
}

void os_app_give_top(void *p)
{
    (void)p;
    s_app_heap_top = 0;
}

static void request_stop(void)
{
    if (!s_stop_posted) {
        s_stop_posted = true;
        evt_post_simple(EVT_APP_STOP);
    }
}

static bool s_wake_noted; /* os_resume noted this start in the power history */
static bool s_safe_told;  /* the safe mode message was shown this start */

/* A phone's side keys: the speaker's volume, also while it is closed. */
static bool volume_key(uint16_t code, bool show)
{
    if (code != KEY_VOL_UP && code != KEY_VOL_DOWN) {
        return false;
    }
    if (call_key(code)) { /* a call's own volume, or the ring silenced */
        return true;
    }
    /* The volume that matters now (os/volume.h), with its bar when it can be seen. */
    return vol_key(code, show && !hal_lid_closed());
}

static bool phone(void)
{
    return hal_keypad() == HAL_KEYPAD_PHONE;
}

#define SIDE_HOLD_MS 1000 /* a side key held this long while closed: the flashlight on or off */

static bool side_key(uint16_t code)
{
    return code == KEY_VOL_UP || code == KEY_VOL_DOWN;
}

/* A side key pressed and let go while closed: shows the small screen if it is set off and
 * Settings says so (lid.keywake); lights it when it has a light that is off and may be on (the
 * first press, as a watch's); else the volume. */
static void side_short(uint16_t code)
{
    if (!lid_showing() && cfg_get_bool("lid.keywake", true)) {
        lid_show();
        return;
    }
    if (lid_showing() && lid_light_pct() == 0 && lid_light_allowed()) {
        lid_show();
        return;
    }
    volume_key(code, false);
}

void os_init(void)
{
    s_app_heap_used = 0; /* (a restart in the simulator is not a new process) */
    evt_init();
    ui_fb_init();
    keypad_reset();
    ui_soft_set(NULL);
    ui_fb_set_before_flush(phone() ? ui_phonebar_refresh : NULL);
    if (!hal_lcd_init()) {
        LOG_W(TAG, "display not present; running without screen");
    }
    hal_lcd_set_mode(ui_color_mode() ? HAL_LCD_MODE_COLOR : HAL_LCD_MODE_MONO);

    hal_fs_init();
    if (!hal_fs_mounted("/flash")) {
        LOG_W(TAG, "internal storage unavailable; nothing will be saved");
    }
    late_enable(true); /* small changes to big files saved beside them first */
    cfg_load();
    touchcal_load(); /* pen positions mapped before the first app runs */
    light_init();    /* the front light back at its level */
    tz_init();
    macro_init();
    notify_init(); /* the notification list kept while off */
    fwupd_init();  /* a new firmware on trial is kept, or one that went back is told of */
    lowbatt_init();
    snd_init(); /* quiet hours become Do Not Disturb's schedule, once */
    screenrd_init(); /* the screen reader, if turned on */
    announce_init(); /* Settings ▸ Speak Aloud */
    recent_load(); /* the launcher's Recent view */
    powerlog_init(); /* the power history (Power Log), trimmed if long */
    battuse_init();  /* what used the battery: the time off since the last turn-off */
    s_wake_noted = false;
    s_safe_told = false;
    ui_silk_set_notes(notify_count(), notify_unseen() > 0);
    ui_silk_set_dnd(snd_dnd_now() && snd_have());
    os_apply_style();
    net_init(); /* the radio back on if the user left Wi-Fi on */
    linknet_init(); /* listens once Wi-Fi joins, if Sync over Wi-Fi is on */
    mail_init(); /* accounts; timed checks */
    bt_init();  /* and Bluetooth */
    part_init(); /* what is built in; before the services that use it */
    call_init();
    cell_init(); /* before exp_init: a modem left on while off stays on */
    exp_init(); /* a module may already be plugged in */
    gps_init(); /* a track that was recording goes on */
    part_start(); /* the built-in parts in use */
    aout_init();  /* where sound goes: what is plugged in and connected now */
    media_init(); /* the music player (os/media.h) */
    pda_media_init();
    radio_init(); /* the radio receiver (os/radio.h) */
    pda_radio_init();
}

void os_set_home(const os_app_t *home)
{
    s_home = home;
}

void os_set_sync_app(const os_app_t *app)
{
    s_sync = app;
}

const os_app_t *os_home(void)
{
    return s_home;
}

void os_set_timeout(int32_t ms)
{
    s_deadline = ms < 0 ? 0 : hal_time_ms() + (uint64_t)ms;
}

void os_set_timeout_soon(int32_t ms)
{
    uint64_t at = hal_time_ms() + (uint64_t)(ms < 0 ? 0 : ms);
    if (!s_deadline || at < s_deadline)
        s_deadline = at;
}

/* Timeout for the next evt_get(): time left until the app's deadline or the next alarm,
 * or forever. */
static int32_t next_timeout(void)
{
    int64_t t = -1;
    if (s_deadline) {
        uint64_t now = hal_time_ms();
        t = now >= s_deadline ? 0 : (int64_t)(s_deadline - now);
    }
    int64_t a = alarm_next();
    if (a >= 0) {
        int64_t ms = (a - hal_rtc_get()) * 1000;
        ms = ms < 0 ? 0 : ms;
        if (t < 0 || ms < t) {
            t = ms;
        }
    }
    int32_t off = os_auto_off_wait();
    if (off >= 0 && (t < 0 || off < t)) {
        t = off;
    }
    int32_t m = mail_wait_ms();
    if (m >= 0 && (t < 0 || m < t)) {
        t = m;
    }
    int32_t an = appnet_wait_ms(); /* card apps' requests */
    if (an >= 0 && (t < 0 || an < t)) {
        t = an;
    }
    int32_t mw = macro_wait_ms();
    if (mw >= 0 && (t < 0 || mw < t)) {
        t = mw;
    }
    if (s_bg_app) { /* a background run's time */
        uint64_t now = hal_time_ms();
        int64_t b = now >= s_bg_until ? 0 : (int64_t)(s_bg_until - now);
        if (t < 0 || b < t) {
            t = b;
        }
    }
    int32_t fu = fwupd_wait_ms(); /* updates over Wi-Fi: writing, keeping a new version */
    if (fu >= 0 && (t < 0 || fu < t)) {
        t = fu;
    }
    int32_t wx = wxwatch_wait_ms();
    if (wx >= 0 && (t < 0 || wx < t)) {
        t = wx;
    }
    int32_t vb = volbar_wait_ms(); /* the volume bar's end */
    if (vb >= 0 && (t < 0 || vb < t)) {
        t = vb;
    }
    int32_t dn = snd_dnd_wait_ms(); /* Do Not Disturb's schedule: the bell's mark follows */
    if (dn >= 0 && (t < 0 || dn < t)) {
        t = dn;
    }
    int32_t to = ui_toast_wait_ms(); /* a short message's end (ui/toast.h) */
    if (to >= 0 && (t < 0 || to < t)) {
        t = to;
    }
    int32_t fp = fprint_wait_ms(); /* the fingerprint reader's answers */
    if (fp >= 0 && (t < 0 || fp < t)) {
        t = fp;
    }
    int32_t sr = screenrd_wait_ms(); /* the screen reader: its voice's end */
    if (sr >= 0 && (t < 0 || sr < t)) {
        t = sr;
    }
    if (late_pending() || dbx_pending()) { /* files to finish writing, once left alone */
        uint64_t due = s_last_input + INDEX_IDLE_MS, now = hal_time_ms();
        int32_t ix = now >= due ? 0 : (int32_t)(due - now);
        if (t < 0 || ix < t) {
            t = ix;
        }
    }
    int32_t ph = phone() && s_current ? ui_phonebar_wait_ms() : -1; /* its status line's time */
    if (ph >= 0 && (t < 0 || ph < t)) {
        t = ph;
    }
    int32_t cl = cell_wait_ms(); /* the modem's answers */
    if (cl >= 0 && (t < 0 || cl < t)) {
        t = cl;
    }
    int32_t ca = call_wait_ms();
    if (ca >= 0 && (t < 0 || ca < t)) {
        t = ca;
    }
    int32_t ra = radio_wait_ms(); /* the radio: powering up, tuning, its signal and RDS */
    if (ra >= 0 && (t < 0 || ra < t)) {
        t = ra;
    }
    int32_t sp = speech_wait_ms(); /* text read aloud: making its sound */
    if (sp >= 0 && (t < 0 || sp < t)) {
        t = sp;
    }
    int32_t held = announce_wait_ms(); /* Volume down held: the time */
    if (held >= 0 && (t < 0 || held < t)) {
        t = held;
    }
    return t > INT32_MAX ? INT32_MAX : (int32_t)t;
}

const os_app_t *os_current_app(void)
{
    return s_current;
}

void os_switch_app(const os_app_t *app)
{
    if (!app) {
        return;
    }
    if (lock_active() && s_current == &os_lock_app) {
        return; /* nothing opens past the lock screen; it opens the app itself */
    }
    s_next = app;
    request_stop();
}

void os_switch_app_after(const os_app_t *app, void (*between)(void))
{
    s_between = between;
    os_switch_app(app);
}

void os_quit(void)
{
    safe_clean_stop(); /* the OS stops on purpose: not a crash at start (os/safe.h) */
    s_quit = true;
    request_stop();
}

void os_power_cut(void)
{
    s_cut = true;
    evt_post_simple(EVT_NIL); /* wake the loop */
}

/* ---- Turning off ---- */

/* Work that goes on while the device is "off": it dozes instead (a GPS track, music). */
static bool keeps_going(void)
{
    return gps_recording() || media_playing() || radio_playing() || hal_lid_closed() /* its small screen */ ||
           call_busy() /* the screen goes dark at the ear */ || torch_on(); /* its pin stays driven */
}

/* A closed phone set to Sleep (Settings ▸ Phone, lid.sleep; docs/phone.md "Battery life"), with
 * nothing playing or recording: the processor sleeps in place between events (hal_power_nap),
 * woken by the modem, the lid, a side key, the RTC (the small screen's minute, an alarm). */
static bool closed_sleeps(void)
{
    return hal_lid_closed() && cfg_get_bool("lid.sleep", true) && !gps_recording() &&
           !media_playing() && !radio_playing() && !call_busy();
}

static bool s_cant_nap; /* the board can't sleep in place yet: Sleep waits awake */

static bool can_turn_off(void)
{
    return hal_power_can_off() || keeps_going(); /* dozing needs no wake source */
}

static bool stay_awake(void)
{
    if (s_current && (s_current->flags & OS_APP_STAY_AWAKE)) {
        return true; /* USB sync, a phone sync session */
    }
    return hal_bt_state() == HAL_BT_SENDING || mail_busy() || call_ringing() || /* a beam on its way, a mail check */
           speech_busy(); /* reading aloud */
}

static bool s_app_busy; /* os_app_busy(): the card app in front */

void os_app_busy(bool on)
{
    s_app_busy = on;
}

bool os_app_is_busy(void)
{
    return s_app_busy;
}

static bool turn_off(bool force)
{
    if (s_off) {
        return true;
    }
    if (!s_current || (!force && stay_awake())) {
        LOG_I(TAG, "not turning off: busy");
        return false;
    }
    if (!can_turn_off()) {
        LOG_W(TAG, "not turning off: this board has no wake source yet");
        return false;
    }
    LOG_I(TAG, "turning off");
    s_off = true;
    request_stop();
    return true;
}

bool os_power_off(void)
{
    return turn_off(false);
}

#define LID_OFF_S 30 /* woken while closed (an alarm): as long as this */

int32_t os_auto_off_wait(void)
{
    int32_t secs = cfg_get_int("power.auto_off", OS_AUTO_OFF_DEFAULT);
    if (s_off || !s_current || !can_turn_off() || s_in_bg) {
        return -1; /* (a background run turns off when it ends) */
    }
    if (hal_lid_closed() && (secs <= 0 || secs > LID_OFF_S)) {
        secs = LID_OFF_S; /* nobody sees the big screen */
    }
    int32_t empty = lowbatt_off_wait(); /* also when the user never wants auto-off */
    if (secs <= 0) {
        return empty;
    }
    uint64_t due = s_last_input + (uint64_t)secs * 1000u, now = hal_time_ms();
    int32_t idle = now >= due ? 0 : (int32_t)(due - now);
    return empty >= 0 && empty < idle ? empty : idle;
}

bool os_auto_off_due(void)
{
    if (os_auto_off_wait() != 0) {
        return false;
    }
    if (lowbatt_off_wait() == 0) {
        LOG_W(TAG, "battery empty");
        lid_flat_battery(); /* an e-paper lid screen keeps it with no power */
        return turn_off(true); /* whatever is going on */
    }
    if (stay_awake() || (s_app_busy && !lowbatt_saving())) {
        s_last_input = hal_time_ms(); /* busy: count again from now */
        return false;
    }
    LOG_I(TAG, "auto-off after %ld s idle",
          (long)cfg_get_int("power.auto_off", OS_AUTO_OFF_DEFAULT));
    return os_power_off();
}

#define RESUME_MAGIC 0x4F464634u /* "OFF4" */

typedef struct {
    uint32_t magic;
    char app[24];
    alarm_keep_t alarms;
    int64_t bg_last[BG_JOBS]; /* when each background job last ran (os/bgwake.c) */
    int32_t lowbatt;          /* what the user was told about the battery (os/lowbatt.c) */
    uint8_t safe;             /* started in safe mode (os/safe.h): it lasts */
} resume_t;


_Static_assert(sizeof(resume_t) <= HAL_POWER_KEEP_MAX, "resume record too big");

void os_activity(void)
{
    s_last_input = hal_time_ms();
}

const char *os_resume(void)
{
    static resume_t r;
    bool first = !s_wake_noted;
    s_wake_noted = true;
    if (hal_power_resume(&r, sizeof(r)) != sizeof(r) || r.magic != RESUME_MAGIC) {
        if (first) {
            powerlog_note(PWRLOG_START);
            safe_cold_start(); /* the Up button held, Settings asked, or crashes at start */
        }
        return NULL;
    }
    safe_restore(r.safe != 0);
    alarm_restore(&r.alarms);
    bgwake_restore(r.bg_last);
    lowbatt_restore(r.lowbatt);
    r.app[sizeof(r.app) - 1] = '\0';
    /* Woken by the timer for background work, with no alarm to ring: start without the
     * screen (os_run). */
    int64_t now = hal_rtc_get(), alarm = alarm_next(), bg = bgwake_next();
    s_bg_wake = hal_power_wake_cause() == HAL_WAKE_TIMER && (alarm < 0 || alarm > now) &&
                bg >= 0 && bg <= now + 60;
    if (first) {
        powerlog_note(s_bg_wake                                     ? PWRLOG_BACKGROUND
                      : hal_power_wake_cause() == HAL_WAKE_TIMER ? PWRLOG_ALARM
                                                                    : PWRLOG_ON);
    }
    return r.app[0] ? r.app : NULL;
}

/* With the app stopped and saved: blank the screen and turn off. True if the board
 * slept and woke (the OS restarts); false if it could not. */
static bool power_off_now(const os_app_t *app)
{
    snd_finish(); /* a message's sound, if background work brought one */
    if (!lowbatt_saving()) {
        bgwake_backup(); /* due, and the device could not wake for it at night */
    }
    recent_save();
    sb_save();
    resume_t r = {.magic = RESUME_MAGIC};
    snprintf(r.app, sizeof(r.app), "%s", lock_resume_name(app)); /* the app behind the lock */
    alarm_keep(&r.alarms);
    bgwake_keep(r.bg_last);
    r.lowbatt = lowbatt_keep();
    r.safe = safe_on();
    safe_clean_stop(); /* turning off is not a crash at start */
    seal_forget(); /* encrypted private records need an unlock again (os/seal.h) */
    torch_set(false); /* (only an empty battery turns it off with the light on) */
    ui_clip_copies_clear(); /* the clipboard history lasts until the device turns off */
    cfg_save();
    ui_fb_set_clip(NULL);
    ui_fb_fill_rect(0, 0, ui_fb_width(), ui_fb_height(), ui_role(UI_ROLE_FORM_BG));
    ui_fb_mark_all_dirty();
    ui_fb_flush();
    light_off();
    irbeam_stop();
    /* Settings: Wake on NFC tap; never on a charging pad (its field would trip it). */
    hal_nfc_set_wake(cfg_get_bool("nfc.wake", false) && !air_on() && !(hal_power_source() & HAL_PWR_WIRELESS));
    kbd_sleep(); /* the keyboard sled's next key wakes the PDA through the module INT */
    int64_t wake = alarm_next(), bg = bgwake_next(); /* an alarm, or background work */
    if (bg >= 0 && !lowbatt_saving() && (wake < 0 || bg < wake)) {
        wake = bg;
    }
    LOG_I(TAG, "off; '%s' reopens on waking", app->name);
    powerlog_note(PWRLOG_OFF);
    battuse_save(true); /* from now on: Standby */
    if (hal_power_off(wake, &r, sizeof(r))) {
        return true;
    }
    kbd_wake();
    light_init(); /* still on */
    irbeam_start();
    return false;
}

/* Dozing: "off" for the user while a GPS track records. The screen and the light go off
 * and the app has stopped (and saved), as for turning off, but the OS goes on handling
 * the module's data (gps.c) instead of powering down: waking from deep sleep restarts
 * the OS, and the module's own current outweighs the PDA idling between its bytes.
 * Returns true when woken (a tap, a button, USB, an alarm due), false when the recording
 * ended meanwhile (the device then turns off for real). */
static bool doze(void)
{
    gps_flush();
    cfg_save();
    ui_fb_set_clip(NULL);
    ui_fb_fill_rect(0, 0, ui_fb_width(), ui_fb_height(), ui_role(UI_ROLE_FORM_BG));
    ui_fb_mark_all_dirty();
    ui_fb_flush();
    light_off();
    irbeam_stop();
    hal_power_doze(true);
    s_in_bg = true; /* no dialogs: nobody sees them */
    powerlog_note(PWRLOG_OFF);
    LOG_I(TAG, "dozing: %s", gps_recording()   ? "a track is recording"
                             : media_playing() ? "music is playing"
                             : radio_playing() ? "the radio is playing"
                             : call_busy()     ? "a call is going on"
                             : hal_lid_closed() ? (closed_sleeps() ? "closed, asleep" : "closed")
                                                : "the flashlight is on");
    lid_tick(true);
    bool woke = false;
    const char *held = NULL;
    uint16_t side = KEY_NONE; /* a side key pressed while closed: acts when let go, or held */
    uint64_t side_at = 0;
    bool side_used = false;
    while (!woke && keeps_going() && !s_cut && !s_quit) {
        bool nap = !s_cant_nap && closed_sleeps();
        const char *who = nap               ? "Asleep, closed"
                          : gps_recording() ? "GPS"
                          : media_playing() ? "Music"
                          : radio_playing() ? "Radio"
                          : call_busy()     ? "Calls"
                          : hal_lid_closed() ? "Small screen"
                                            : "Flashlight";
        if (who != held) { /* who keeps the processor busy (Battery Use) */
            held = who;
            battuse_hold_one(nap ? BU_STANDBY : BU_BG, who);
        }
        int64_t alarm = alarm_next();
        int32_t wait = -1;
        if (alarm >= 0) {
            int64_t secs = alarm - hal_rtc_get();
            wait = secs <= 0 ? 0 : secs > 3600 ? 3600000 : (int32_t)(secs * 1000);
        }
        int32_t empty = lowbatt_off_wait();
        if (empty == 0) {
            LOG_W(TAG, "battery empty: the track ends here");
            gps_record_stop(); /* saved; then off for real */
            media_stop();
            radio_stop();
            torch_set(false);
            lid_flat_battery();
            break;
        }
        wait = empty > 0 && (wait < 0 || empty < wait) ? empty : wait;
        evt_t e;
        int32_t lid = lid_wait_ms();
        wait = lid >= 0 && (wait < 0 || lid < wait) ? lid : wait;
        int32_t ca = call_wait_ms();
        wait = ca >= 0 && (wait < 0 || ca < wait) ? ca : wait;
        int32_t ra = radio_wait_ms(); /* the radio's signal and RDS, once a second */
        wait = ra >= 0 && (wait < 0 || ra < wait) ? ra : wait;
        if (side != KEY_NONE && !side_used) { /* held long enough: the flashlight */
            uint64_t gone = hal_time_ms() - side_at;
            int32_t left = gone >= SIDE_HOLD_MS ? 0 : (int32_t)(SIDE_HOLD_MS - gone);
            wait = wait < 0 || left < wait ? left : wait;
        }
        wait = wait < 0 || wait > 60000 ? 60000 : wait; /* a minute at most: battuse, mail */
        if (nap && wait > 0 && !hal_power_nap(wait)) {
            s_cant_nap = true; /* the board can't yet: wait awake from now on */
            nap = false;
        }
        evt_get(&e, nap ? 0 : wait);
        mail_tick(); /* texts, mail and alerts come in while it is closed */
        radio_tick();
        cell_tick();
        call_tick();
        wxwatch_tick();
        battuse_tick();
        switch (e.type) {
        case EVT_NIL:
            woke = alarm >= 0 && alarm <= hal_rtc_get(); /* an alarm rings when awake */
            break;
        case EVT_PEN_DOWN:
            woke = true;
            break;
        case EVT_KEY_DOWN:
            /* the side keys don't wake it while closed */
            snd_handle(&e); /* a ringing phone falls silent */
            if (hal_lid_closed() && side_key(e.key.code) && !call_busy()) {
                side = e.key.code; /* when let go: the volume or the small screen; held: the light */
                side_at = hal_time_ms();
                side_used = false;
                break;
            }
            woke = !volume_key(e.key.code, false) && !hal_lid_closed();
            break;
        case EVT_CHAR: /* a phone's OK and number keys */
            snd_handle(&e);
            woke = !hal_lid_closed();
            break;
        case EVT_USB:
            woke = e.ctl.value == HAL_USB_HOST;
            os_sys_handle(&e);
            break;
        case EVT_APP_STOP:
        case EVT_PEN_MOVE:
        case EVT_PEN_UP:
        case EVT_REDRAW:
            break; /* nobody to show them to */
        case EVT_KEY_UP:
            woke = e.key.code == KEY_LID; /* opened */
            if (woke) {
                call_lid(false); /* answers */
            }
            if (e.key.code == side) {
                if (!side_used) {
                    side_short(side);
                }
                side = KEY_NONE;
            }
            break;
        default:
            os_sys_handle(&e); /* the module's data, Wi-Fi, plugging... */
            break;
        }
        if (side != KEY_NONE && !side_used && hal_time_ms() - side_at >= SIDE_HOLD_MS &&
            ((evt_keys_held() >> side) & 1u)) {
            side_used = true;
            torch_toggle();
        }
        lid_tick(false);
        woke = woke || (call_ringing() && !hal_lid_closed());
    }
    s_in_bg = false;
    hal_power_doze(false);
    if (woke) {
        powerlog_note(PWRLOG_ON);
    }
    light_init();
    irbeam_start();
    s_last_input = hal_time_ms(); /* waking counts as use */
    return woke;
}

bool os_background(void)
{
    return s_in_bg;
}

static void run_app(const os_app_t *app);

/* Card apps' background runs (os/remind.h), one after another, each in run_app() with the
 * screen dark: true if the user (or an alarm) wants the device meanwhile. */
static bool background_apps(void)
{
    if (safe_on()) {
        return false; /* no card app runs in safe mode */
    }
    int64_t by = hal_rtc_get() + BGWAKE_BATCH_S;
    const char *id;
    for (int n = 0; n < BGAPP_MAX && !s_cut && (id = remind_bg_take(by)) != NULL; n++) {
        const pkg_t *p = pkg_find(id);
        if (!p) {
            continue;
        }
        LOG_I(TAG, "background run: '%s'", id);
        s_bg_app = true;
        s_bg_user = false;
        s_bg_until = hal_time_ms() + PDA_BACKGROUND_MS;
        run_app(&p->app);
        s_bg_app = false;
        s_next = NULL; /* pda_exit() asked for the launcher: nothing opens */
        if (s_bg_user || s_quit) {
            return s_bg_user;
        }
    }
    return false;
}

/* A background wake (bgwake.h): the screen stays off; Wi-Fi joins (net_init turned it on),
 * the jobs due run, then the device turns off again. True if it turned off (the caller
 * restarts the OS), false if the user woke it meanwhile (a tap, a button, USB) or an alarm
 * came due: the app then opens as usual. */
static bool background_run(const os_app_t *app)
{
    LOG_I(TAG, "background wake");
    s_in_bg = true;
    hal_power_doze(true);
    uint64_t start = hal_time_ms();
    bool started = false, user = false, net = bgwake_net_due();
    static const char *const job_names[BG_JOBS] = {"Mail", "Weather alerts", "Backup"};
    const char *due[BG_JOBS];
    int ndue = 0;
    for (int j = 0; j < BG_JOBS; j++) {
        if (bgwake_due((bg_job_t)j) >= 0 && bgwake_due((bg_job_t)j) <= hal_rtc_get() + BGWAKE_BATCH_S) {
            due[ndue++] = job_names[j];
        }
    }
    battuse_hold(BU_BG, due, ndue);
    bgwake_backup();
    for (;;) {
        uint64_t gone = hal_time_ms() - start;
        if (net && !started && hal_wifi_state() == HAL_WIFI_CONNECTED) {
            started = true;
            if (!bgwake_run_due()) {
                break;
            }
        }
        if (started && !bgwake_busy()) {
            break; /* done */
        }
        if ((!started && gone >= BGWAKE_WIFI_MS) || gone >= BGWAKE_MAX_MS) {
            LOG_W(TAG, "background wake: %s", started ? "out of time" : "no Wi-Fi");
            for (int j = 0; j < BG_JOBS && !started; j++) {
                if (bgwake_due((bg_job_t)j) >= 0 &&
                    bgwake_due((bg_job_t)j) <= hal_rtc_get() + BGWAKE_BATCH_S) {
                    bgwake_retry((bg_job_t)j, BGWAKE_RETRY_S * 6); /* not every 5 minutes */
                }
            }
            break;
        }
        int64_t alarm = alarm_next();
        if (alarm >= 0 && alarm <= hal_rtc_get()) {
            user = true; /* an alarm to ring: wake properly */
            break;
        }
        int32_t limit = (int32_t)((started ? BGWAKE_MAX_MS : BGWAKE_WIFI_MS) - gone);
        int32_t wait = bgwake_wait_ms();
        wait = !net ? 0 : wait < 0 || wait > limit ? limit : wait;
        evt_t e;
        evt_get(&e, wait);
        battuse_tick();
        if (s_cut || s_quit || (!net && e.type == EVT_NIL)) {
            break; /* only the backup was due, and nobody is there */
        }
        mail_tick();
        wxwatch_tick();
        if (e.type == EVT_PEN_DOWN || (e.type == EVT_KEY_DOWN && e.key.code < KEY_HW_COUNT) ||
            (e.type == EVT_USB && e.ctl.value == HAL_USB_HOST)) {
            user = true;
            break;
        }
        if (e.type != EVT_NIL && e.type != EVT_APP_STOP && e.type != EVT_REDRAW &&
            e.type != EVT_PEN_MOVE && e.type != EVT_PEN_UP && e.type != EVT_KEY_UP) {
            os_sys_handle(&e); /* the connections, Wi-Fi, modules */
        }
    }
    if (!user && !s_cut && !s_quit) {
        user = background_apps(); /* card apps due to run (os/remind.h) */
    }
    s_in_bg = false;
    hal_power_doze(false);
    if (user || s_cut || s_quit) {
        if (user) {
            LOG_I(TAG, "background wake: woken by the user");
            s_last_input = hal_time_ms();
        }
        return s_cut || s_quit;
    }
    return power_off_now(app);
}

static void (*s_find)(void);
static void (*s_quick)(void);

void os_set_quick_note(void (*fn)(void))
{
    s_quick = fn;
}

void os_set_find(void (*fn)(void))
{
    s_find = fn;
}

void os_apply_style(void)
{
    tr_refresh();
    dt_set_tr(tr);
    ui_theme_set_color(cfg_get_bool("display.color", false));
    ui_text_set_large(cfg_get_bool("display.large_text", phone())); /* its pixels are small */
    ui_comfort_set(cfg_get_bool("display.bold", false), cfg_get_bool("display.big", false),
                   cfg_get_bool("display.left", false));
    dt_set_style(cfg_get_bool("clock.h24", false), (int)cfg_get_int("clock.date", DT_MDY),
                 (int)cfg_get_int("clock.week", 0));
}

void os_set_key_choice(const os_app_t *(*fn)(evt_key_t key))
{
    s_key_choice = fn;
}

const os_app_t *os_key_app_default(evt_key_t key)
{
    return key < KEY_COUNT ? s_key_app[key] : NULL;
}

static const os_app_t *key_app(evt_key_t key)
{
    if (key >= KEY_COUNT || !s_key_app[key]) {
        return NULL;
    }
    const os_app_t *a = s_key_choice ? s_key_choice(key) : NULL;
    return a ? a : s_key_app[key];
}

void os_bind_key(evt_key_t key, const os_app_t *app)
{
    if ((unsigned)key < KEY_COUNT) {
        s_key_app[key] = app;
    }
}

static bool owns_silkscreen(void)
{
    return s_current && !(s_current->flags & OS_APP_FULLSCREEN);
}

void os_touch_raw(bool on)
{
    s_touch_raw = on;
    hal_touch_raw(on);
}

void os_touch_raw_pause(void)
{
    if (s_touch_raw) {
        hal_touch_raw(false); /* run_app() turns it back on */
    }
}

int32_t os_modal_wait_ms(void)
{
    int32_t r = radio_wait_ms(), v = volbar_wait_ms(); /* the radio; the volume bar's end */
    int32_t t = r < 0 ? v : v < 0 || r < v ? r : v;
    int32_t sp = speech_wait_ms(); /* text read aloud goes on under a dialog */
    t = sp < 0 ? t : t < 0 || sp < t ? sp : t;
    int32_t sr = screenrd_wait_ms(); /* the screen reader, saying what a dialog shows */
    t = sr < 0 ? t : t < 0 || sr < t ? sr : t;
    int32_t an = announce_wait_ms(); /* Volume down held: the time */
    return an < 0 ? t : t < 0 || an < t ? an : t;
}

static void job_tick(void);

bool os_sys_handle(const evt_t *e)
{
    job_tick(); /* the console's (os_job_post) */
    mail_tick(); /* its timeouts also while a dialog is open */
    fprint_tick();
    radio_tick();
    speech_tick();
    announce_tick(); /* Volume down held long enough: the time */
    cell_tick();
    call_tick();
    wxwatch_tick(); /* weather alerts in the background, if turned on */
    fwupd_tick();   /* updates over Wi-Fi */
    if (e->type == EVT_PEN_DOWN || e->type == EVT_PEN_MOVE || e->type == EVT_PEN_UP ||
        e->type == EVT_KEY_DOWN || e->type == EVT_KEY_UP || e->type == EVT_CHAR) {
        s_last_input = hal_time_ms();
    }
    safe_tick(); /* a start that runs a minute was a good one */
    macro_tick();
    if (macro_observe(e) || macro_handle(e)) {
        return true; /* a macro's turn, or a tap that stopped one */
    }
    volbar_tick(); /* the volume bar's time is up: what was under it comes back */
    if (volbar_pen(e) || (phone() && volbar_key(e))) {
        return true; /* on the volume bar, or the tap that closed it (ui/volbar.h) */
    }
    snd_handle(e); /* the first tap silences an alarm */
    snd_dnd_tick(); /* the schedule turned it on or off: EVT_NOTIFY */
    if (ui_toast_pen(e) || (phone() && ui_toast_key(e))) {
        return true; /* on the short message's bar (ui/toast.h) */
    }
    if (s_silk_pen && e->type == EVT_NIL) {
        ui_kbd_tick(); /* a key held on the on-screen keyboard */
        ui_silk_tick();
    }
    if (e->type == EVT_CHAR) {
        ui_silk_saw_char(); /* typed elsewhere: accent strokes leave the letter alone */
    } else if (e->type == EVT_KEY_DOWN ||
               (e->type == EVT_PEN_DOWN && !(owns_silkscreen() && e->pen.y >= ui_silk_y()))) {
        ui_silk_forget();
    }
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_silk_pen = owns_silkscreen() && e->pen.y >= ui_silk_y();
        if (s_silk_pen) {
            ui_silk_pen(e);
        }
        return s_silk_pen;
    case EVT_PEN_MOVE:
    case EVT_PEN_UP:
        if (s_silk_pen) {
            ui_silk_pen(e);
            if (e->type == EVT_PEN_UP) {
                s_silk_pen = false;
            }
            return true;
        }
        return false;
    case EVT_NOTIFY:
        /* The silkscreen's marks follow the list and Do Not Disturb; the app hears of it too. */
        {
            bool notes = ui_silk_set_notes(notify_count(), notify_unseen() > 0);
            if ((ui_silk_set_dnd(snd_dnd_now() && snd_have()) || notes) && owns_silkscreen()) {
                ui_silk_draw();
            }
        }
        return false;
    case EVT_BT:
        /* A beam arrived (asks the user) or a phone request (answered); other news goes to
         * the app. */
        nfcbeam_handle(e); /* the NFC inbox follows Bluetooth on/off; never uses it */
        pda_ble_handle(e); /* a card app's devices */
        if (aout_handle(e)) { /* headphones: their sound wants more, or a button */
            return true;
        }
        return beam_handle(e) || link_handle(e);
    case EVT_AOUT:
        /* The jack, room for more sound, headphones' buttons; screens may redraw too. */
        return aout_handle(e);
    case EVT_FEATURE:
        aout_handle(e); /* the module's speaker came or went */
        radio_handle(e); /* the receiver went away */
        return false;
    case EVT_NFC:
        /* A beam written into the NFC inbox (asks the user); else the app's (NFC app). */
        return nfcbeam_handle(e);
    case EVT_IRDA:
        /* A beam arriving over infrared (asks the user once it is all here). */
        return irbeam_handle(e);
    case EVT_EXP:
    case EVT_PART:
        /* Plugging and unplugging; the GPS, keyboard sled and Meshtastic module's traffic;
         * the rest goes to the app. */
        pda_mic_handle(e);
        pda_play_handle(e);
        radio_handle(e); /* a module over the built-in receiver, or back */
        return exp_handle(e) || gps_handle(e) || kbd_handle(e) || mesh_handle(e) ||
               fprint_handle(e) || cell_handle(e);
    case EVT_POWER:
        lowbatt_check();
        powerlog_power_changed(); /* plugged in or unplugged: the power history */
        nfcbeam_handle(e); /* no NFC inbox on a charging pad; the app still sees it */
        return false;
    case EVT_WHEEL:
        return light_handle(e); /* the app still sees it */
    case EVT_NET:
    case EVT_MAIL:
        /* Mail's connections and the background weather check's; Mail's news only for
         * the Mail app */
        return linknet_handle(e) || mail_handle(e) || wxwatch_handle(e) || fwupd_handle(e) ||
               appnet_handle(e);
    case EVT_WIFI:
        net_handle(e); /* joins the remembered network; the app still sees the event */
        linknet_handle(e); /* listens while joined, if Sync over Wi-Fi is on */
        return false;
    case EVT_USB:
        gps_handle(e); /* a track's points to the card before the PC has it */
        if (e->ctl.value == HAL_USB_HOST && s_sync && s_current != s_sync && !lock_active() &&
            hal_fs_mounted("/sd")) { /* nothing to share without a card */
            os_switch_app(s_sync);   /* the app stops and saves first */
            return true;
        }
        return false;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_LID) {
            call_lid(true); /* hangs up */
            os_power_off(); /* closed: the small screen takes over (doze) */
            return true;
        }
        if (call_key(e->key.code)) {
            return true; /* a call's keys, over the lock screen too */
        }
        if (announce_key(e) != ANNOUNCE_NOT) {
            return true; /* Volume down: held, the time (over the lock screen too) */
        }
        if (s_current && (s_current->flags & OS_APP_LOCKED)) {
            return false;
        }
        if (s_silk_pen && e->key.code < KEY_HW_COUNT && e->key.code != KEY_POWER &&
            ui_silk_home_held()) {
            ui_silk_let_go(); /* Home is not pressed, and not in the picture */
            screenpic_take();
            return true;
        }
        if (volume_key(e->key.code, true)) {
            return true;
        }
        if (e->key.code == KEY_POWER && owns_silkscreen()) {
            os_power_off();
            return true;
        }
        if (e->key.code == KEY_HOME) {
            if (s_home && s_current == s_home && !(phone() && ui_modal_open())) {
                return false; /* the launcher's own: its Recent view */
            }
            if (s_home) {
                os_switch_app(s_home);
            }
            return true;
        }
        if (key_app(e->key.code) && owns_silkscreen() && !game_owns_keys() &&
            !keyborrow_has(e->key.code)) {
            if (s_current != key_app(e->key.code)) {
                os_switch_app(key_app(e->key.code));
            }
            return true;
        }
        return false;
    case EVT_KEY_UP:
        if (e->key.code == KEY_LID) {
            call_lid(false); /* it was awake all the same (a mail check) */
            return true;
        }
        switch (announce_key(e)) {
        case ANNOUNCE_VOLUME:
            volume_key(KEY_VOL_DOWN, true); /* only pressed: the volume after all */
            return true;
        case ANNOUNCE_TAKEN:
            return true;
        default:
            return false;
        }
    case EVT_REDRAW:
        if (owns_silkscreen()) {
            ui_silk_draw();
        }
        return false; /* the app repaints its own area */
    default:
        return false;
    }
}

static void log_event(const evt_t *e)
{
    if (e->type == EVT_PEN_DOWN || e->type == EVT_PEN_UP) {
        LOG_D(TAG, "%s %d,%d", evt_type_name(e->type), e->pen.x, e->pen.y);
    } else if (e->type == EVT_KEY_DOWN || e->type == EVT_KEY_UP) {
        LOG_D(TAG, "%s %s", evt_type_name(e->type), evt_key_name(e->key.code));
    } else if (e->type >= EVT_CTL_SELECT && e->type <= EVT_MENU) {
        LOG_D(TAG, "%s id=%u value=%d col=%d", evt_type_name(e->type), e->ctl.id, e->ctl.value,
              e->ctl.col);
    }
}

/* An app that keeps its data on the card does not start without one: it could not load
 * or save anything. True if the app may start. */
static bool card_check(const os_app_t *app)
{
    if (!(app->flags & OS_APP_NEEDS_CARD) || hal_fs_mounted("/sd")) {
        return true;
    }
    LOG_W(TAG, "app '%s' needs the memory card", app->name);
    char msg[120];
    snprintf(msg, sizeof(msg), "%s keeps its data on the memory card. Insert the card to use it.",
             app->title ? app->title : app->name);
    ui_alert(UI_ALERT_INFO, "No SD Card", msg, "OK");
    ui_fb_flush();
    return false;
}

/* Runs one app until it is told to stop. */
static void run_app(const os_app_t *app)
{
    ui_toast_reset(); /* the last app's message goes with it */
    volbar_reset();   /* and the volume bar */
    if (!card_check(app)) {
        return; /* os_run() goes back to the launcher */
    }
    if (safe_on() && pkg_of(app)) {
        LOG_W(TAG, "safe mode: card app '%s' not started", app->name);
        char msg[160];
        snprintf(msg, sizeof(msg), tr("%s can't run in safe mode. Restart to use it."),
                 app->title ? app->title : app->name);
        ui_alert(UI_ALERT_INFO, "Safe Mode", msg, "OK");
        ui_fb_flush();
        return;
    }
    s_current = app;
    s_deadline = 0;
    if (!speech_is_aside() || speech_in_app_memory()) {
        speech_close(); /* its voice was in the previous app's memory */
    }
    s_app_heap_used = 0; /* the previous app's memory is gone */
    s_silk_pen = false;
    screenpic_app_started();
    s_last_input = hal_time_ms(); /* a new app counts as use */
    LOG_I(TAG, "starting app '%s'", app->name);
    battuse_hold_one(s_bg_app ? BU_BG : BU_APP, app->title ? app->title : app->name);
    if (!(app->flags & (OS_APP_HIDDEN | OS_APP_LOCKED)) && !s_bg_app) {
        recent_note(app->name);
    }
    keypad_want_letters((app->flags & OS_APP_LETTERS) != 0);
    keypad_want_typing(false);
    keypad_want_dial(false);
    call_set_here(NULL);
    ui_keys_fresh();
    ui_phonebar_set_names(NULL, NULL, NULL);
    if (owns_silkscreen()) {
        ui_silk_reset();
        ui_silk_draw();
    }
    part_app_starting(app->name); /* a built-in part, the same */
    exp_app_starting(app->name); /* a module powered only while its app runs */
    ui_undo_clear(); /* the last app's fields are gone */
    ui_form_forget_all(); /* and its forms */
    if (notify_clears(app->name) && !s_bg_app) {
        notify_clear_app(app->name); /* its news is no longer news */
    }
    if (app->start) {
        app->start();
    }
    const pkg_t *pkg = pkg_of(app);
    if (pkg && (pkg->info.needs) && !s_stop_posted) {
        pkg_tell_missing(pkg); /* over the app's first screen; it runs all the same */
    }
    if (safe_on() && !s_safe_told && !s_bg_app && !s_stop_posted) {
        s_safe_told = true; /* once a start, over its first app */
        ui_alert(UI_ALERT_INFO, "Safe Mode", safe_message(), "OK");
    }
    call_show(); /* a call going on since before: after waking */
    macro_app_started(app); /* recorded, or the macro playing goes on */
    ui_fb_flush();

    for (;;) {
        evt_t e;
        hal_touch_raw(s_touch_raw); /* back on if a dialog paused it */
        ui_modal_post_missed();     /* news a dialog had while it was open */
        screenrd_check();           /* what the screen reader has to say */
        evt_get(&e, next_timeout());
        ui_modal_over(); /* dialogs are closed: the app has this one */
        if (s_cut) {
            LOG_W(TAG, "power cut: app '%s' gets no chance to save", app->name);
            s_current = NULL;
            return;
        }
        if (s_bg_app) { /* a background run (os/remind.h) */
            int64_t alarm = alarm_next();
            bool user = e.type == EVT_PEN_DOWN || (e.type == EVT_KEY_DOWN && e.key.code < KEY_HW_COUNT) ||
                        (e.type == EVT_USB && e.ctl.value == HAL_USB_HOST) ||
                        (alarm >= 0 && alarm <= hal_rtc_get());
            if (user || hal_time_ms() >= s_bg_until) {
                s_bg_user = s_bg_user || user;
                if (!s_stop_posted) {
                    LOG_I(TAG, "background run of '%s': %s", app->name, user ? "the user is here" : "time is up");
                }
                request_stop();
            }
            if (e.type == EVT_PEN_DOWN || e.type == EVT_PEN_MOVE || e.type == EVT_PEN_UP ||
                e.type == EVT_KEY_DOWN || e.type == EVT_KEY_UP || e.type == EVT_CHAR) {
                continue; /* not the app's: it is not showing */
            }
        }
        battuse_tick();
        ui_toast_tick(); /* a short message's time is up: its news comes next */
        volbar_tick();   /* the volume bar's time is up */
        snd_dnd_tick();  /* Do Not Disturb's schedule began or ended: the bell's mark */
        if (e.type == EVT_QUICKNOTE) { /* only from here: never over a dialog */
            if (s_quick && !s_bg_app) {
                s_quick();
            }
            continue;
        }
        if (e.type != EVT_APP_STOP && !s_bg_app) { /* a dialog opened now would miss the stop and stay */
            alarm_check();
            mail_tick();
            fprint_tick();
            radio_tick();
            speech_tick(); /* text read aloud: making its sound */
            announce_tick();
            cell_tick();
            call_tick();
            wxwatch_tick();
            fwupd_tick();
            appnet_tick();
            powerlog_tick();
            if (e.type == EVT_NIL && hal_time_ms() >= s_last_input + INDEX_IDLE_MS) {
                if (late_pending()) {
                    late_tick(); /* first: an index is written for the finished file */
                    const char *lost = late_conflict();
                    if (lost) {
                        char msg[160];
                        snprintf(msg, sizeof(msg),
                                 "%s was changed elsewhere before the last changes made here were "
                                 "in it. They are in %s.unsaved on the card.", lost, lost);
                        notify_post("files", "Changes Not Saved", msg);
                    }
                } else {
                    dbx_tick();
                }
            }
            lowbatt_check(); /* after a start, too: no event then */
        }
        if (e.type != EVT_APP_STOP && s_bg_app) {
            mail_tick();
            radio_tick();
            appnet_tick(); /* its requests */
        }
        if (e.type == EVT_NIL && os_auto_off_due()) {
            continue; /* the app gets EVT_APP_STOP next */
        }
        if (e.type == EVT_NIL) {
            if (!s_deadline || hal_time_ms() < s_deadline) {
                ui_fb_flush(); /* woke for an alarm, a repaint, or early: nothing for the app */
                continue;
            }
            s_deadline = 0; /* one-shot */
        }
        log_event(&e);
        if (ui_say_pen(&e)) { /* touch to hear: a first tap only says what is there */
            s_last_input = hal_time_ms();
            os_activity();
            ui_fb_flush_soon(false);
            continue;
        }
        if (os_sys_handle(&e)) {
            call_show(); /* (after the event is dealt with: its data would wait) */
            ui_fb_flush_soon(evt_pending() > 0);
            continue;
        }
        if (e.type == EVT_KEY_DOWN && e.key.code == KEY_FIND && s_find && owns_silkscreen() &&
            !(app->flags & OS_APP_LOCKED)) {
            s_find(); /* not in os_sys_handle: never from inside another dialog */
            ui_fb_flush();
            continue;
        }
        if (phone() && e.type == EVT_KEY_DOWN && e.key.code == KEY_BACK && s_home && app != s_home &&
            !ui_form_back_button(ui_form_active()) && !ui_form_leave_spot(ui_form_active()) &&
            !keypad_dial() /* Calls: it rubs out */) {
            os_switch_app(s_home); /* no way out of its own: the app closes */
            continue;
        }
        ui_say_event(&e); /* the screen reader: a control tapped */
        if (app->handle) {
            app->handle(&e);
        }
        if (phone()) {
            ui_modal_over(); /* the soft keys are the app's again */
            lid_tick(false);
        }
        macro_tick(); /* a password question it waited for answered */
        if (e.type != EVT_APP_STOP) {
            call_show();
        }
        ui_fb_flush_soon(evt_pending() > 0);
        if (e.type == EVT_APP_STOP) {
            s_stop_posted = false;
            break;
        }
    }

    screenrd_app_stop(); /* its voice may be in the app's memory */
    if (app->stop) {
        app->stop();
    }
    ui_form_forget_all();
    ui_say_forget(); /* its forms may be in memory that is free now */
    /* Raw readings never outlive the app that asked. */
    os_touch_raw(false);
    find_target_stopped(app);
    open_app_stopped(app); /* a link or text handed to it */
    sb_app_stopped(app); /* and its icons saved, if changed */
    qr_act_app_stopped(app); /* a scanned code an installed app was opened with */
    exp_app_stopped(app->name);
    part_app_stopped(app->name);
    if (!speech_is_aside() || speech_in_app_memory()) {
        speech_close(); /* the voice was in its memory (not the screen reader's in lent memory) */
    }
    if (s_between) { /* os_switch_app_after(): with the old app saved, the new not started */
        void (*between)(void) = s_between;
        s_between = NULL;
        s_app_heap_used = 0;
        between();
    }
    cfg_save(); /* settings changed while the app ran: one write per app switch */
    ui_fb_flush();
    LOG_I(TAG, "app '%s' stopped", app->name);
    s_current = NULL;
}

/* A job another task (the console) hands the OS loop: os_job_post. */
static void (*volatile s_job_fn)(void *);
static void *volatile s_job_arg;
static volatile bool s_job_done;
static volatile bool s_running; /* os_run's loop is going */

bool os_job_post(void (*fn)(void *), void *arg)
{
    if (!s_running || s_job_fn) {
        return false;
    }
    s_job_done = false;
    s_job_arg = arg;
    s_job_fn = fn;
    evt_post_simple(EVT_NIL); /* wakes the loop */
    return true;
}

bool os_job_done(void)
{
    return s_job_done;
}

static void job_tick(void)
{
    void (*fn)(void *) = s_job_fn;
    if (fn) {
        fn(s_job_arg);
        s_job_fn = NULL;
        s_job_done = true;
    }
}

void os_run(const os_app_t *first)
{
    s_running = true;
    const os_app_t *app = lock_wrap(first); /* turning on: the lock screen first, if set */
    s_quit = false;
    s_cut = false;
    s_stop_posted = false;
    s_off = false;
    if (s_bg_wake) {
        s_bg_wake = false;
        if (background_run(first)) {
            return; /* off again: the caller restarts the OS on the next wake */
        }
    }
    while (app) {
        s_next = NULL;
        run_app(app);
        if ((s_quit || s_off) && !s_cut) {
            late_settle(NULL); /* what the ticks had no time for */
            dbx_flush();
        }
        if (s_quit || s_cut) {
            break;
        }
        if (s_off) {
            s_off = false;
            if (keeps_going() && doze()) {
                app = lock_wrap(app); /* woken: the same app again, behind the lock */
                continue;
            }
            if (s_quit || s_cut) {
                break;
            }
            if (power_off_now(app)) {
                break; /* woke: the caller restarts the OS */
            }
            continue; /* could not: the same app again */
        }
        if (s_next) {
            app = s_next;
        } else {
            app = (s_home && app != s_home) ? s_home : NULL;
        }
    }
    gps_flush(); /* a track's buffered points (the simulator quitting; a restart) */
    /* Drop stale stop requests so a later os_run() starts clean. */
    evt_t e;
    while (evt_poll(&e)) {
    }
}
