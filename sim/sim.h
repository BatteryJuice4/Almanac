/*
 * sim.h — simulator internals shared between hal_sim.c, front_sdl.c, simlib.c, boot.c,
 * script.c and main.c.
 */
#ifndef PDA_SIM_H
#define PDA_SIM_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "hal.h"

typedef struct {
    bool headless;
    float zoom;                  /* window scale; 0 = fit the screen (at most 2) */
    bool true_size;              /* --true-size: the panel at its real physical size */
    float ppi;                   /* --ppi: the monitor's pixels per inch (0 = ask SDL) */
    const hal_lcd_info_t *panel; /* --panel (sim_set_panel()); NULL = the default */
    bool verbose;
    const char *script_path;
    const char *screenshot_path; /* written when the sim exits */
    const char *ref_dir;         /* reference images for `check` */
    const char *out_dir;         /* where failing `check` images are written */
    const char *data_dir;        /* sim-data/ (flash/ and sd/ live inside) */
    bool update_refs;
    unsigned lua_heap_kb; /* --lua-heap: Lua arena size (0: as psram_mb's board) */
    bool repeat_random;   /* --repeat-random: hal_random a fixed sequence (screen tests of keys, codes) */
    int psram_mb;         /* --psram 8|16: which board's PSRAM areas (hal/psram_sizes.h) */
    bool welcome;         /* a fresh device starts with the welcome (--welcome, or a window) */
    const char *start_commands; /* script command lines run once the OS is up, before the
                                   first app (simlib_options_t.commands); NULL: none */
    bool restart;         /* script asked for a reboot or power cut: run the OS again */
    FILE *power_log;
    bool off; /* turned off (auto-off or the power button) until a wake source */
    bool dozing; /* "off" while background work goes on (hal_power_doze) */
} sim_config_t;

extern sim_config_t g_sim;

/* ---- Panel (what the simulated LCD is showing, 0xRRGGBB per pixel) ---- */
const uint32_t *sim_panel_pixels(void);
bool sim_panel_color_mode(void);

/* ---- Front end (interactive mode): shows the panel, turns host input into events ---- */
typedef struct {
    void (*present)(void);      /* the panel (sim_panel_pixels) or the light changed */
    uint64_t (*ticks_ms)(void); /* a monotonic clock */
    /* Waits for host input for at most wait_ms (-1: until some), turning it into events
     * (sim_post_pen, evt_post_key, ...), then returns. Runs on the OS thread. */
    void (*wait)(int32_t wait_ms);
    void (*wake)(void); /* any thread: ends a wait() early */
    /* hal_tones(): for the PC's speaker; NULL: silent */
    void (*tones)(const hal_tone_t *t, int n, int times);
    /* The codec's and Bluetooth's sound (aout_fake.c), 48 kHz stereo, for the PC's speaker:
     * frames < 0 drops what is queued. NULL: silent */
    void (*pcm)(const int16_t *lr, int frames, int volume);
} sim_front_t;
extern const sim_front_t *g_front; /* NULL: headless */

/* The SDL window (front_sdl.c): sets g_front. */
bool sim_window_open(void);
void sim_window_close(void);

/* The panel's physical size and name (for --true-size). */
void sim_panel_physical(float *w_mm, float *h_mm, const char **source);
/* Shows the whole panel again (a window was uncovered). */
void sim_panel_refresh(void);

/* Log lines go here too when set (simlib: the embedding app). */
/* The OS has done its work and waits (simlib.c), or NULL. */
extern void (*g_sim_work_hook)(void);
extern void (*g_sim_log_hook)(int level, const char *tag, const char *msg);

/* Boots the OS on `first` and runs it until it quits, restarting it for reboots and
 * waking up (main.c, simlib.c). */
void sim_run_os(const char *first, bool start_color);
/* Prepares the storage folders under g_sim.data_dir (clean: empty it first; no_sd: no
 * card) and points the file system at them. */
void sim_prepare_storage(bool clean, bool no_sd);

/* ---- Firmware slots (fw_sim.c) ---- */
void sim_fw_boot(void); /* before each start of the OS: the new version, or back to the old */
void sim_fw_set(uint32_t build, const char *version); /* script `fw build` */
void sim_fw_fail_next(void);                          /* script `fw fail` */

/* ---- Virtual clock (headless) ---- */
void sim_advance_time(uint32_t ms);
/* Moves the wall clock (hal_rtc_get) forward, not the running time, and wakes the loop, so
 * alarms, reminders and background runs that fall due happen (script `skip`). */
void sim_rtc_skip(int64_t seconds);
/* Script `open` / `share`: done as an app's pda_open / pda_share would, the next time the
 * device waits for an event (not inside the command: a chooser may open). */
void sim_defer_open(bool share, const char *what);

/* Posts a pen event at screen pixel x,y: as raw readings while the Digitizer screen asks
 * for them (hal_touch_raw). The simulated panel's raw Y runs bottom to top. */
bool sim_post_pen(int type, int x, int y);

/* ---- Brightness wheel and front light (0..100) ---- */
/* Turns the wheel to pct (posts EVT_WHEEL if it moved; -1 = no wheel, no event); the
 * light the OS set. */
void sim_set_wheel(int pct);
int sim_light(void);
unsigned sim_naps(void); /* times the closed phone slept in place (hal_power_nap) */

/* Where the repository's files are (copydir's relative folders, the camera's pictures):
 * $PDA_SIM_ROOT, else where the build says. */
const char *sim_root_dir(void);

/* ---- PNG ---- */
bool sim_png_write(const char *path, const uint32_t *rgb, int w, int h);
/* Returns a malloc'd 0xRRGGBB buffer, or NULL. */
uint32_t *sim_png_read(const char *path, int *w, int *h);

/* Screenshot of the current panel contents. */
bool sim_screenshot(const char *path);
/* USB sync: the PC connects, ejects the drive, or the cable is pulled (HAL_USB_*). */
void sim_usb_event(int what);
/* IR: a code reaches the receiver (false if it is off); the last code sent and how many. */
bool sim_ir_receive(const hal_ir_code_t *code);
/* Power source (script: power source): HAL_PWR_* flags; a change posts EVT_POWER. */
void sim_power_source(unsigned flags);
/* The processor the simulated device has (script: machine): arm, riscv32, none. */
bool sim_machine_set(const char *name);
/* The running native app's own heap (Rust apps: the SDK's counted allocator, `pda__heap`):
   bytes in use now and at most; false if the app gives none. */
bool sim_native_heap(size_t *in_use, size_t *peak);
/* Battery voltage in mV (script: power battery; -1 = unknown); a change posts EVT_POWER. */
void sim_battery_mv(int mv);
const hal_ir_code_t *sim_ir_last_sent(int *sends);
/* Wi-Fi: whether the made-up networks are in range (default yes). */
void sim_wifi_set_range(bool in_range);
/* One simulated network: hidden 1/0 (-1 unchanged), a new password (NULL unchanged).
 * False if there is no such network. */
bool sim_wifi_network(const char *ssid, int hidden, const char *password);
void sim_wifi_reset(void); /* restart: the radio starts unpowered */
void sim_wifi_sleep(void); /* deep sleep: radios off (Wi-Fi and Bluetooth), choices kept */
void sim_bt_peer(bool near, bool busy);            /* the simulated other Almanac */
bool sim_bt_receive(const uint8_t *data, int len); /* it beams this here */
const uint8_t *sim_bt_last_sent(int *len);         /* the last beam sent, or NULL */
bool sim_bt_kbd_passkey(bool right);               /* the keyboard being paired types the passkey */
void sim_bt_kbd_near(bool near); /* the paired keyboard wakes up / sleeps or leaves */
bool sim_bt_kbd_press(uint8_t mods, uint8_t usage); /* false unless connected */
bool sim_phone_pair(void);                          /* "Pixel 8" pairs: false if the PDA refuses */
bool sim_phone_passkey(bool right);                 /* the user types the passkey on the phone */
void sim_phone_near(bool near);                     /* the paired phone connects / leaves */
/* A link request from the phone: 1 delivered, 0 busy, -1 not connected. */
int sim_phone_request(const uint8_t *data, int len);
const uint8_t *sim_phone_last_reply(int *len); /* NULL if none since the last request */
void sim_phone_sink(void (*sink)(const uint8_t *data, int len)); /* responses also go here */

/* Expansion module: plug one in (its 256-byte ID image; readable = false: the EEPROM
 * does not answer), take it out, pull EXP_INT, and its UART. */
void sim_exp_insert(const uint8_t *id, bool readable);
void sim_exp_remove(void);
bool sim_exp_powered(void);
void sim_exp_int(void);
int sim_exp_uart_feed(const uint8_t *data, int len); /* module -> PDA; -1 if closed */
int sim_exp_uart_sent(uint8_t *buf, int cap);        /* PDA -> module, taken */
void sim_exp_unplug_fakes(void); /* every fake that is not built in (parts_sim.c) */
void sim_exp_fakes_power(void);
/* parts_sim.c: built-in parts. sim_part_set: names for the next start; false if unknown. */
bool sim_part_set(const char *list, bool builtin);
int sim_tone_out(void); /* HAL_TONE_*: where the OS last sent alert tones */
void sim_parts_boot(void);
bool sim_part_owns(int feat); /* its fake is the built-in one now, not a module */
/* The fakes talk through these, whichever they are. */
int sim_link_feed(int feat, const uint8_t *data, int len);
void sim_link_int(int feat);
bool sim_link_powered(int feat);

/* The simulated Meshtastic module (sim/mesh_fake.c) behind the expansion UART. */
void sim_mesh_plugged(bool on);
void sim_mesh_set(bool silent, int ack_status); /* silent: no INFO or nodes */
void sim_mesh_from_pda(const uint8_t *data, int len);
/* serial_fake.c: the device on the Maker module's serial port */
void sim_serial_plugged(bool on);
bool sim_serial_on(void);
void sim_serial_from_pda(const uint8_t *data, int len);
void sim_serial_send(const uint8_t *data, int len); /* as if the device sent it */
bool sim_mesh_text(const char *from_short, bool dm, const char *text);
void sim_mesh_resend(void);
int sim_mesh_waiting(void); /* texts the PDA has not answered with GOT */
const char *sim_mesh_last_sent(uint32_t *to, int *count);
void sim_mesh_garbage(void);

/* ---- Script ---- */
typedef enum {
    SCRIPT_CONTINUE, /* command done, nothing posted: run the next one */
    SCRIPT_POSTED,   /* events were posted: let the OS process them */
    SCRIPT_WAIT,     /* wait *wait_ms before the next command */
    SCRIPT_DONE,     /* end of script */
} script_result_t;

bool script_open(const char *path);
/* Before another headless script in the same process (simlib_run_script): its end not
 * yet seen, the virtual clock back at its start. */
void sim_script_reset(void);
/* Runs one script command (a line as in a script file, sim/README.md) outside any file:
 * for an embedding app. Multi-step commands (type, phone socket) may not finish. */
script_result_t script_command(const char *line, uint32_t *wait_ms);
bool script_active(void);
script_result_t script_step(uint32_t *wait_ms);
int script_failures(void);
int script_line(void); /* the line last run, from 1 */

/* Picks the simulated panel by name ("jdi027", "ls044"); false if there is none. Call
 * before the OS starts. sim_panel_names() lists them for --help. */
bool sim_set_panel(const char *name);
const char *sim_panel_names(void);

bool sim_is_const(const void *p); /* is_const.c */

#endif /* PDA_SIM_H */
