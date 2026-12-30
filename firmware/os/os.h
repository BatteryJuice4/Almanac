/*
 * os.h — app interface, app switching, and the UI event loop (runs on core 0).
 *
 * One app runs at a time and receives every event. The loop never polls: when the queue
 * is empty it blocks in evt_get(), which lets the platform drop into its lowest power
 * state. Switching apps delivers EVT_APP_STOP to the current app, calls its stop(), then
 * starts the next one.
 */
#ifndef PDA_OS_OS_H
#define PDA_OS_OS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/evt.h"

#define OS_APP_HIDDEN     0x01u /* not shown in the launcher (developer/test apps) */
#define OS_APP_FULLSCREEN 0x02u /* owns the silkscreen and every button (raw test apps) */
#define OS_APP_LOCKED     0x04u /* Home and app buttons go to the app (system screens) */
#define OS_APP_NEEDS_CARD 0x08u /* keeps its data on the microSD card: not started without */
#define OS_APP_STAY_AWAKE 0x10u /* never turned off while it runs (USB sync, phone sync) */
#define OS_APP_MODULE_OPTIONAL 0x20u /* stays open when its expansion module is taken out
                                        (it has other uses: Terminal) */
#define OS_APP_NEEDS_PEN 0x80u /* no use without a touch screen: a phone doesn't offer it */
#define OS_APP_NEEDS_CALLS 0x200u /* only where there are voice calls (os/call.h) */
#define OS_APP_LETTERS 0x100u /* its list takes letters (writing starts a new record): a phone's
                                 number keys type letters there, not digits */
#define OS_APP_NEEDS_TORCH 0x400u /* only where there is a flashlight (os/torch.h) */
#define OS_APP_RECEIVES 0x40u /* takes text sent to it (Send To: os/open.h, open_take) */

typedef struct {
    const char *name;  /* short id, used by scripts and the console */
    const char *title; /* form title and launcher name */
    const char *label; /* shorter launcher name if the title does not fit (NULL: title) */
    void (*start)(void);
    void (*handle)(const evt_t *e);
    void (*stop)(void);
    unsigned flags; /* OS_APP_* */
    /* Draws the 32x32 launcher icon with its top-left at x,y (NULL: generic icon). */
    void (*draw_icon)(int x, int y, bool selected);
    /* The launcher categories the app belongs in, best first, separated by '\n' (pda.h's
     * PDA_CAT_* names where one fits; NULL or "": none). */
    const char *categories;
    /* Its page in Settings > App Settings, as a modal dialog; true if something changed. NULL:
     * none. Card apps describe theirs in the manifest instead (os/appset.h). */
    bool (*settings)(void);
    /* Files (apps/files): true if the app shows this file (a full /sd path) when it
     * starts next, which it remembers; false if it isn't one of its own. NULL: none. */
    bool (*open_file)(const char *path);
    /* Links it opens (os/open.h): their schemes with the colon, a line each ("mailto:");
     * it finds the link with open_take() in its start. NULL: none. */
    const char *opens;
    /* The launcher's hold menu (2026-12-09): while the app has background work running
     * (an OS service of its own: a GPS track being recorded, a Mail check, the modem kept
     * on), the menu item that stops it ("Stop Recording"); NULL when nothing runs. NULL
     * hook: the app has none. bg_stop() stops it. */
    const char *(*bg_label)(void);
    void (*bg_stop)(void);
} os_app_t;

/* Initializes the event queue, framebuffer, and display. Safe without a display. */
void os_init(void);

/*
 * Runs `first`, then whatever apps it switches to, until os_quit(). A bare EVT_APP_STOP
 * (with no switch pending) returns to the home app, or quits if there is none or the
 * home app itself is stopping.
 */
void os_run(const os_app_t *first);

/* The app a bare EVT_APP_STOP returns to (the launcher). */
void os_set_home(const os_app_t *home);
const os_app_t *os_home(void);
/* The screen shown while USB sync shares /data with a computer: EVT_USB with
 * HAL_USB_HOST switches to it from any app. */
void os_set_sync_app(const os_app_t *app);

/* What the Find soft button runs (apps/find), outside modal dialogs only. */
void os_set_find(void (*fn)(void));
/* What the pen held still in the writing area opens (EVT_QUICKNOTE): Memo Pad's quick note.
 * Run from the app loop only, so never over a dialog. */
void os_set_quick_note(void (*fn)(void));

/* Binds a button (app buttons, the Calc soft button) to an app it launches. */
void os_bind_key(evt_key_t key, const os_app_t *app);
/* Asked at each press of a bound button: the user's own choice, or NULL for the bound app. */
void os_set_key_choice(const os_app_t *(*fn)(evt_key_t key));
const os_app_t *os_key_app_default(evt_key_t key); /* the one bound, or NULL */

/* Applies the look the settings ask for: theme, large text, time and date style. At start,
 * and after settings were put back (a backup, Reset). */
void os_apply_style(void);

/* Asks the current app to stop and starts `app`. Safe to call from inside handle(). */
void os_switch_app(const os_app_t *app);
/* Like os_switch_app(), and runs `between` after the current app has stopped (and saved)
 * and before `app` starts, with the app heap free (OS use: storing a received beam). */
void os_switch_app_after(const os_app_t *app, void (*between)(void));

/* Stops the current app and returns from os_run(). */
void os_quit(void);

const os_app_t *os_current_app(void);

/*
 * Turning off (Phase 4c). Every input event restarts the idle timer; after the Settings
 * choice ("power.auto_off", seconds, default OS_AUTO_OFF_DEFAULT) with no input, or on
 * the power button, the OS stops the app (it saves), blanks the screen and calls
 * hal_power_off(). Never while an OS_APP_STAY_AWAKE app runs or a beam is being sent:
 * the timer starts again instead. Waking restarts the OS in the app that was open.
 */
#define OS_AUTO_OFF_DEFAULT 120
/* Starts turning off; false (nothing done) if something keeps the device awake or the
 * board cannot turn off. */
bool os_power_off(void);
/* The card app in front is busy (pda_stay_awake): auto-off waits, until the battery is very
 * low. The power button still turns the device off. Cleared when the app stops. */
void os_app_busy(bool on);
/* The card app in front asked to stay awake (pda_stay_awake). */
bool os_app_is_busy(void);
/* For modal loops: ms until auto-off is due (-1: never), and the check when it is due
 * (starts turning off and returns true; the modal then sees EVT_APP_STOP). */
int32_t os_auto_off_wait(void);
/* For dialogs' loops (ui_modal_get): when a service that keeps going while one is open is next
 * due (the radio starting or tuning, os_sys_handle ticks it), -1 for none. */
int32_t os_modal_wait_ms(void);
bool os_auto_off_due(void);
/* Raw pen readings for the current app (the Digitizer), in place of hal_touch_raw(): the OS
 * turns them off while a dialog is open (os_touch_raw_pause, from ui_modal_get) and back
 * on when the app's own loop resumes, so no dialog ever sees raw positions. */
void os_touch_raw(bool on);
void os_touch_raw_pause(void);
/* After apps_setup() (owners have re-armed their alarms): if the OS just woke from being
 * off, restores what it kept (alarm slots) and returns the name of the app to reopen;
 * else NULL. */
const char *os_resume(void);
/* Counts as use: restarts the auto-off timer (a dialog that pops up by itself). */
void os_activity(void);
/* Background jobs are running with the screen off (os/bgwake.h): dialogs are not shown. */
bool os_background(void);

/*
 * App heap: working memory for the running app, all released when it stops. There is no
 * free(); a mark/release pair returns temporary buffers. Allocations are 8-byte aligned
 * and zeroed. Returns NULL (and logs) when the heap is full. 2 MB of PSRAM
 * (hal_app_heap()); Date Book and Address fill what is left with records.
 */
void *os_app_alloc(size_t size);
/* The same without zeroing it: for large areas that are filled before they are read. (The
 * heap is PSRAM: clearing all of it takes the RP2350 around 0.1 s.) */
void *os_app_alloc_raw(size_t size);
size_t os_app_heap_mark(void);
void os_app_heap_release(size_t mark);
size_t os_app_heap_free(void);
/* One block from the app heap's far end, lent beside the app (the screen reader's voice,
 * os/screenrd.c): the app's allocations stop short of it until os_app_give_top. NULL if it is
 * lent already or the app would keep less than 64 KB. */
/* From another task (the console): fn(arg) runs in the OS loop, between events (also under a
 * dialog). False if the loop is not running or another job waits: run it there and then.
 * os_job_done says when it has run; wait for it with port_sleep_ms, never spinning. */
bool os_job_post(void (*fn)(void *), void *arg);
bool os_job_done(void);
void *os_app_take_top(size_t size);
void os_app_give_top(void *p);

/*
 * Test hook (simulator): returns from os_run() at once without stopping the current app,
 * as if the battery were pulled. Data the app had not saved is lost.
 */
void os_power_cut(void);

/*
 * System handling that runs before the app sees an event (also inside modal loops):
 * soft and hardware buttons that switch apps. Returns true if the event was used.
 */
bool os_sys_handle(const evt_t *e);

/*
 * One-shot deadline: `ms` from now the app receives EVT_NIL (other events may arrive
 * first; the deadline stays). A new call replaces it; ms < 0 cancels. Used for repeating
 * controls. Never use it for animation: the default is to sleep.
 */
void os_set_timeout(int32_t ms);
/* The same, but only when it is sooner than the deadline already set (or none is): for
 * timers of an app's own beside the toolkit's (a held row's), which an EVT_NIL too early
 * does no harm to. */
void os_set_timeout_soon(int32_t ms);

#endif /* PDA_OS_OS_H */
