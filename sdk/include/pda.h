/*
 * pda.h — the Almanac app API, version 1, revision 34.
 *
 * STATUS: v1 FROZEN (2026-11-20). Revision 1 (2026-11-24) adds pda_screen(); revision 2
 * standard app categories; revision 3 (2026-11-26) more controls (repeat button, scroll
 * bar, table, gadget, date and time selectors, slider, progress bar, stepper, tabs,
 * bitmap); revision 4 (2026-11-26) memory for native apps (pda_malloc); revision 5
 * (2026-12-05) scanned codes (pda_qr_body, pda_qr_field); revision 6 (2026-12-06) the
 * location from the GPS module (pda_location); revision 7 (2026-12-06) expansion modules
 * (pda_module_*, PDA_EVT_MODULE, PDA_E_BUSY); revision 8 (2026-12-08) control styles
 * (pda_ctl_set_style, password and number fields, check lists) and dialogs (pda_prompt,
 * pda_choose, pda_progress_*, pda_status); revision 9 (2026-12-08) charts, system icons,
 * month calendars and keypads (PDA_CTL_CHART .. PDA_CTL_KEYPAD, pda_ctl_set_data,
 * PDA_ICON_*) and more styles (badge, rule, group box and digit labels, search fields,
 * detail lists); revision 10 (2026-12-08) the ink pad (PDA_CTL_SKETCH,
 * pda_ctl_get_bitmap, pda_bitmap_save_png) and more styles (hold buttons, gauges, page
 * dots, star ratings, icon grids, outlines, combo fields, toolbars, swatches);
 * revision 11 (2026-12-08) the scroll pane (PDA_CTL_PANE, pda_ctl_set_pane); revision
 * 12 (2026-12-08) 256 controls at once (PDA_MAX_CONTROLS; 32 before); revision 13
 * (2026-12-08) more styles (list icons, button popups, suggesting fields, text views,
 * inline/wheel/page steppers, meters, busy bars, heart and dot ratings, segmented and
 * bottom tabs, arrow scroll bars, middle-cut labels) and pda_prompt_number; revision 14
 * (2026-12-08) the clipboard (pda_clipboard_set/get) and, with no change to the API,
 * text selection, undo, an Edit menu added to forms with fields, and working shortcut
 * letters (the command stroke, Ctrl+letter on a keyboard); revision 15 (2026-12-08) row
 * menus (pda_ctl_set_row_menu, PDA_EVT_ROW_MENU); revision 16 (2026-12-08) rows dragged to
 * a new place (PDA_STYLE_LIST_REORDER, PDA_EVT_ROW_MOVED); revision 17 (2026-12-08) Large
 * text (pda_body_font); revision 18 (2026-12-08) the notification list (pda_notify);
 * revision 19 (2026-12-08) settings pages (pda_setting_*, pda_settings_open; the
 * manifest's "settings"); revision 20 (2026-12-08) read-only summaries of the built-in
 * apps' data (pda_agenda, pda_todos, pda_unread, pda_forecast, pda_power_history,
 * pda_power_source, pda_home_place); revision 21 (2026-12-09) cryptography
 * (pda_random_bytes, pda_sha256, pda_hmac_sha256, pda_pbkdf2_sha256, pda_aes_gcm_seal/open,
 * pda_wipe, PDA_E_AUTH); revision 22 (2026-12-09) styled text views and finding
 * (PDA_CTL_TEXTVIEW, pda_ctl_set_long_text, pda_ctl_get_link, pda_ctl_find,
 * pda_find_bar); revision 23 (2026-12-09) QR codes (PDA_CTL_QR) and the symbol picker
 * (pda_pick_symbol); revision 24 (2026-12-09) picture views (PDA_CTL_PICTURE,
 * pda_ctl_set_picture, pda_picture_size; PNG and JPEG) and PDA_E_FORMAT; revision 25
 * (2026-12-09) sortable table columns (pda_ctl_set_heads, pda_ctl_set_sort,
 * pda_ctl_get_sort, PDA_EVT_SORT), choosing several list rows (PDA_STYLE_LIST_MULTI;
 * row -1 in pda_ctl_set/get_checked), tree views (outline + icons), path bars
 * (PDA_STYLE_TABS_PATH) and field hints (pda_ctl_set_hint); revision 26 (2026-12-09)
 * durations and countdowns (PDA_CTL_DURATION, PDA_CTL_COUNTDOWN, pda_ctl_set_running,
 * pda_ctl_get_running, pda_prompt_duration) and week strips (PDA_STYLE_MONTH_WEEK);
 * revision 27 (2026-12-09) two sides, a list and its details (PDA_CTL_SPLIT,
 * pda_ctl_set_side, pda_ctl_get_side); revision 28 (2026-12-09) keyboard focus (Tab and
 * Shift+Tab move it, Enter or Space works the control, arrows move in lists and the like;
 * pda_ctl_focus takes any such control, pda_ctl_get_focus); revision 29 (2026-12-09) the
 * network: web requests (pda_http_*), connections (pda_net_*), PDA_EVT_NET, PDA_E_DENIED;
 * revision 30 (2026-12-09) documents saved for other apps (pda_save_document: Reader's
 * books); revision 31 (2026-12-09) the built-in apps' records for sync apps
 * (pda_records, pda_record_get/put/delete; the manifest's "records"); revision 32
 * (2026-12-09) reading the card's maps and tracks, and files in parts (pda_doc_list,
 * pda_doc_size, pda_doc_read, pda_file_read_at; the manifest's "tracks"); revision 33
 * (2026-12-10) languages (pda_language, pda_app_language, pda_tr; the manifest's
 * "languages" and "names", string files lang/<tag>.txt in the package), and all text
 * UTF-8 with accented Latin letters drawn; revision 34 (2026-12-10) word suggestions and
 * spelling correction turned off for a field (pda_ctl_set_words); revision 35 (2026-12-10)
 * more text-view markup (indents ": ", line breaks, spans {r|...} {s|...} {1|...}; no new
 * functions); revision 36 (2026-12-10) big files written in parts (pda_file_append,
 * pda_file_write_at, pda_file_rename); revision 37 (2026-12-12) what the device can do,
 * built in or from a module (pda_feature, PDA_EVT_FEATURE, the manifest's "uses"); revision
 * 38 (2026-12-12) the buzzer and the vibration motor (pda_sound; pda_beep is heard now);
 * revision 39 (2026-12-13) a long list to choose from by typing (pda_choose_find), keeping
 * the device on (pda_stay_awake), and the microphone (pda_mic_*, PDA_EVT_MIC; the
 * manifest's "mic"); revision 40 (2026-12-13) times and dates the way the user likes
 * them (pda_format_time, pda_time_style); revision 41 (2026-12-14) the Find button in an app's
 * own files (the manifest's "find", pda_find_target); revision 42 (2026-12-14) icons in the
 * launcher's title row (pda_title_icon_set, pda_title_icon_tapped); revision 43 (2026-12-16)
 * more text-view markup ({i|...} italic, a block starting {c| centred; no new functions);
 * revision 44 (2026-12-16) reminders and background runs (pda_reminder_set/get,
 * pda_background_every, pda_launch_reason, PDA_EVT_REMINDER; the manifest's "background");
 * revision 45 (2026-12-16) opening things in other apps (pda_open, pda_share,
 * pda_launch_text, PDA_LAUNCH_OPEN/SHARE; the manifest's "opens" and "receives"); revision 46
 * (2026-12-16) the app's memory (pda_memory); revision 47 (2026-12-16) pictures decoded for the
 * app's own drawing (pda_picture_decode, pda_gray); revision 48 (2026-12-16) logs and crash
 * reports on the card (pda_crash_report, pda_last_crash); revision 49 (2026-12-16) playing
 * sounds (pda_play, pda_play_stop, pda_play_position, PDA_EVT_PLAYED); revision 50 (2026-12-16)
 * Bluetooth LE devices (pda_ble_*, PDA_EVT_BLE; the manifest's "bluetooth"); revision 51
 * (2026-12-16) glance cards for Today and the launcher (pda_glance_set, pda_glances);
 * revision 52 (2026-12-17) UTC time (pda_time_utc); revision 53 (2026-12-17) music and
 * podcasts: a player that goes on after the app stops (pda_media_*, PDA_EVT_MEDIA), the card's
 * music and podcast folders (PDA_DOC_MUSIC, PDA_DOC_PODCAST, pda_doc_remove) and downloads
 * into a file (pda_http_download, PDA_NET_PROGRESS); revision 54 (2026-12-17) short messages
 * with an action such as Undo (pda_toast, PDA_EVT_TOAST); revision 55 (2026-12-17) editable
 * grids (PDA_CTL_GRID, pda_ctl_grid, pda_grid_*); revision 56 (2026-12-18) day timelines
 * (PDA_CTL_TIMELINE, pda_ctl_timeline, pda_timeline_*); revision 57 (2026-12-18) token fields
 * (PDA_CTL_TOKENS, pda_ctl_tokens, pda_tokens_*); revision 58 (2026-12-18) step-by-step pages
 * (PDA_CTL_STEPS, pda_ctl_steps, pda_steps_*); revision 59 (2026-12-18) folding sections
 * (PDA_CTL_SECTION, pda_ctl_section, pda_section_*); revision 60 (2026-12-18) field checks
 * (pda_ctl_set_check, pda_ctl_set_problem, pda_ctl_get_problem, pda_form_check); revision 61
 * (2026-12-18) rich-text fields (PDA_CTL_F_RICH, pda_field_format, pda_field_formats); revision
 * 62 (2026-12-18) date ranges (PDA_CTL_DATE_RANGE, pda_prompt_date_range, pda_date_add, ...);
 * revision 63 (2026-12-18) Expenses' records (PDA_REC_EXPENSE), pda_records_read; revision 64
 * (2026-12-19) a key of the app's own, kept in the device (pda_app_key). Revision 65 (2026-12-20)
 * adds places the app draws itself for a device worked with keys (pda_key_spots, PDA_EVT_SPOT).
 * Revision 66 (2026-12-20) is for games: pictures kept whole (pda_image_*), sprite sheets
 * (pda_sheet_*), Tiled maps (pda_map_*), the camera, steady frames (pda_game_frames,
 * PDA_EVT_FRAME), held buttons (pda_game_pad), tunes (pda_tune_*), saves and high scores,
 * particles. docs/games.md. Revision 67 (2026-12-21) adds tiles (PDA_CTL_TILES, pda_ctl_tiles,
 * pda_tiles_*) and home icons (PDA_ICON_BULB ... PDA_ICON_POWER). Revision 68 (2026-12-21) scans
 * a code or product barcode with the camera (pda_scan_code). Revision 69 (2026-12-25) is the
 * FM / AM / shortwave / longwave radio (PDA_FEAT_RADIO, pda_radio_*, PDA_EVT_RADIO). Revision
 * 70 (2026-12-25) gives a QR code any bytes (pda_ctl_set_qr_bytes). Revision 71 (2026-12-28) lets
 * an app have its own notification sounds (manifest "sounds" and "notify_sound",
 * pda_notify_sound); the user may choose another for any app (docs/alert-sounds.md). Revision 72
 * (2026-12-29) gives each app PDA_REMINDERS_MAX reminders (64) instead of PDA_REMINDERS (4).
 * Revision 73 (2026-12-29) lets an app borrow the front buttons, and a phone's shortcut, soft and
 * number keys, while it is open (pda_keys_borrow, pda_keys_held, PDA_KEY_APP1 ...).
 * Revision 74 (2026-12-29) adds audiobooks (PDA_DOC_AUDIOBOOK, places kept) and the player's
 * speed (pda_media_speed, the pitch kept).
 * Revision 75 (2026-12-29) lets apps read text aloud with the system's voices (pda_speech_*,
 * PDA_EVT_SPEECH).
 * Revision 76 (2026-12-29) says which word is heard (pda_speech_words, pda_speech_word,
 * PDA_SPEECH_EV_WORD) and highlights a chosen match in a text view (pda_ctl_find_nth).
 * Revision 77 (2026-12-30) lets apps tell the screen reader what they draw (pda_say*,
 * PDA_EVT_DESCRIBE).
 * v1 is implemented in firmware/os/pda_api.c and used by the
 * Lua runtime. Nothing below may be removed or change meaning, value or layout without
 * bumping PDA_API_VERSION; firmware/os/pda_abi.c checks this at compile time.
 *
 * Everything a third-party app may use: drawing in the app area, controls and menus in
 * the system style, events, timers, the clock, and files in the app's own folder. The
 * Lua `pda` module is a thin layer over these functions, and future native apps (C, C++,
 * Rust or WebAssembly) will link against exactly this header.
 *
 * Compatibility rules:
 *   - PDA_API_VERSION changes only when something is removed or changes meaning. An app
 *     built for version N runs on any system whose version is N.
 *   - PDA_API_REVISION counts additions within a version (new functions, new enum
 *     values at the end). An app needing revision R checks pda_api_revision() >= R.
 *   - Numeric values of every enum and constant here are part of the ABI.
 *
 * Conventions:
 *   - Coordinates are pixels in the app area, (0,0) at its top left. Drawing is clipped
 *     to it; the silkscreen around it belongs to the system. Devices have different
 *     screens: an app is given 240 x 240 (PDA_SCREEN_W/H) unless its manifest says
 *     "screen": "any", in which case it gets the whole app area, whose size
 *     pda_screen() reports (never smaller than 240 x 240).
 *   - Strings are UTF-8 and NUL-terminated. The built-in fonts show ASCII; other
 *     characters draw as a box.
 *   - Functions returning int use negative PDA_E_* codes for errors.
 *   - Everything runs on the UI task. Nothing here is safe to call from another thread.
 */
#ifndef PDA_H
#define PDA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PDA_API_VERSION  1
#define PDA_API_REVISION 77

uint32_t pda_api_version(void);
uint32_t pda_api_revision(void);

/* ---- Launcher categories (revision 2) ---------------------------------------------------
 * The standard category names. An app lists the categories it belongs in, in order of
 * preference, in its manifest ("categories": ["Games"]); the launcher files it under the
 * first one the user has, creating the first one the user has not deleted if they have
 * none of them, and the user can move it. Use these names where one fits, so apps line
 * up; an app may add its own name (up to 20 characters) where none does. Names may be
 * added in later revisions, never removed. */
#define PDA_CAT_ORGANIZER     "Organizer"
#define PDA_CAT_UTILITIES     "Utilities"
#define PDA_CAT_COMMUNICATION "Communication"
#define PDA_CAT_READING       "Reading"
#define PDA_CAT_CREATIVE      "Creative"
#define PDA_CAT_GAMES         "Games"
#define PDA_CAT_SYSTEM        "System"
#define PDA_CATS_MAX          4  /* categories an app may list */
#define PDA_CAT_NAME_MAX      20 /* characters in a category name */

/* ---- Errors ---------------------------------------------------------------------------- */

enum {
    PDA_OK = 0,
    PDA_E_IO = -1,    /* storage error */
    PDA_E_NOENT = -2, /* no such file */
    PDA_E_EXIST = -3, /* already exists */
    PDA_E_NOSPC = -4, /* storage full */
    PDA_E_INVAL = -5, /* bad argument (name, id, size) */
    PDA_E_LIMIT = -6, /* a fixed limit was reached (controls, menu items, files) */
    PDA_E_NOMEM = -7, /* out of memory */
    PDA_E_BUSY = -8,  /* revision 7: in use by the system (a module it drives itself) */
    PDA_E_AUTH = -9,  /* revision 21: sealed data was changed, or the key is wrong */
    PDA_E_FORMAT = -10, /* revision 24: a file is not in a format the call reads */
    PDA_E_DENIED = -11, /* revision 29: the network is not allowed for this app (revision
                           31: nor the records, or a private record while they are hidden) */
};

/* ---- Screen and colors ----------------------------------------------------------------- */

/* The app area of an app that does not ask for "screen": "any" (every device has at
 * least this much). */
#define PDA_SCREEN_W 240
#define PDA_SCREEN_H 240

/* Revision 1. The screen as this app sees it. */
typedef struct {
    int16_t width; /* the app's area in pixels: 240 x 240, or more with "screen": "any" */
    int16_t height;
    uint16_t pitch_um; /* size of one pixel in micrometres: lay out by size, not pixels
                        * (e.g. 147 on a 2.7" panel, 284 on a 4.4" one) */
    uint8_t flags;     /* PDA_SCREEN_* */
    uint8_t reserved;  /* 0 */
} pda_screen_t;

enum {
    PDA_SCREEN_COLOR = 0x01, /* the panel can show color (see pda_color_mode()) */
};

void pda_screen(pda_screen_t *out);

/*
 * A color is either one of the panel's 8 colors (0..7) or a theme role (0x80 and up).
 * Prefer roles: they follow the user's theme, and in mono mode the system shows every
 * panel color except white as black, so raw colors must still read as black on white.
 */
typedef uint8_t pda_color_t;

enum {
    PDA_BLACK = 0,
    PDA_BLUE = 1,
    PDA_GREEN = 2,
    PDA_CYAN = 3,
    PDA_RED = 4,
    PDA_MAGENTA = 5,
    PDA_YELLOW = 6,
    PDA_WHITE = 7,
};

enum {
    PDA_ROLE_BG = 0x80, /* form background */
    PDA_ROLE_TEXT,      /* body text */
    PDA_ROLE_FRAME,     /* outlines and separators */
    PDA_ROLE_ACCENT,    /* small highlights */
    PDA_ROLE_SELECT_BG, /* selected or pressed items */
    PDA_ROLE_SELECT_TEXT,
    PDA_ROLE_FIELD_LINE, /* dotted underline of text fields */
    PDA_ROLE_INK,        /* pen ink, sketches */
    PDA_ROLE_TITLE_BG,   /* the form title tab */
    PDA_ROLE_TITLE_TEXT,
};

/* True when the user has chosen the color theme (false: mono). */
bool pda_color_mode(void);

/* ---- Drawing --------------------------------------------------------------------------- */

typedef enum {
    PDA_FONT_STD = 0, /* body text */
    PDA_FONT_BOLD = 1,
    PDA_FONT_LARGE = 2,
    PDA_FONT_SMALL = 3, /* captions */
} pda_font_t;

void pda_clear(pda_color_t c); /* the whole app area */
void pda_pixel(int x, int y, pda_color_t c);
void pda_line(int x0, int y0, int x1, int y1, pda_color_t c);
void pda_rect(int x, int y, int w, int h, pda_color_t c); /* 1-pixel outline */
void pda_fill_rect(int x, int y, int w, int h, pda_color_t c);
void pda_round_rect(int x, int y, int w, int h, int radius, pda_color_t c);
void pda_fill_round_rect(int x, int y, int w, int h, int radius, pda_color_t c);
void pda_fill_circle(int cx, int cy, int r, pda_color_t c);
/* 1 bit per pixel, most significant bit leftmost, each row padded to whole bytes; set
 * bits draw in `c`, clear bits are transparent. */
void pda_bitmap(int x, int y, int w, int h, const uint8_t *bits, pda_color_t c);
/* Draws text with its top at y; returns the x just after it. */
int pda_text(pda_font_t f, int x, int y, const char *s, pda_color_t c);
int pda_text_width(pda_font_t f, const char *s);
int pda_font_height(pda_font_t f); /* line height in pixels */
/* Revision 17. The font for what people read: PDA_FONT_LARGE when the user turned on
 * Large text in Settings, else PDA_FONT_STD. Multi-line fields and text lists follow it by
 * themselves (unless given a font); use it for text the app draws, such as table cells.
 * A change sends PDA_EVT_REDRAW. */
pda_font_t pda_body_font(void);

/* Revision 18. Adds a notification to the system's list (the bell on the silkscreen),
 * under the app's name: tapping it opens the app, and opening the app clears the app's
 * notifications. title: up to 39 bytes (not empty: PDA_E_INVAL), text: up to 99 (one
 * line; longer is cut). For news the user would want later, such as a finished timer,
 * not for every change. */
int pda_notify(const char *title, const char *text);

/* Revision 19: the app's settings page. The app describes it in manifest.json as
 * "settings" (up to 10 items: "heading", "switch", "choice", "number", "text"; see the
 * SDK guide), and Settings > App Settings shows it without starting the app. Values are kept in
 * the app's folder; one never set, or out of range, reads as its default.
 * pda_setting_int: a switch (0/1), a choice (its index from 0) or a number; 0 for a key
 * the page doesn't have. pda_setting_text: a text's value or a choice's name; its length,
 * or PDA_E_INVAL. The setters take only values the page allows (PDA_E_INVAL otherwise)
 * and save at once. pda_settings_open shows the same page from inside the app (an app may
 * keep its own copy of it in a menu); true if the user changed something. */
int32_t pda_setting_int(const char *key);
int pda_setting_text(const char *key, char *out, int cap);
int pda_setting_set_int(const char *key, int32_t value);
int pda_setting_set_text(const char *key, const char *text);
bool pda_settings_open(void);

/* Sets and draws the form's title tab. */
void pda_title(const char *title);

/* ---- Events ---------------------------------------------------------------------------- */

typedef enum {
    PDA_EVT_NONE = 0,
    PDA_EVT_PEN_DOWN = 1, /* x, y (app area; the system keeps pen events below it) */
    PDA_EVT_PEN_MOVE = 2,
    PDA_EVT_PEN_UP = 3,
    PDA_EVT_KEY_DOWN = 4, /* key: pda_key_t */
    PDA_EVT_KEY_UP = 5,
    PDA_EVT_CHAR = 6,       /* key: the character ('\b' backspace, '\n' return) */
    PDA_EVT_CONTROL = 7,    /* id, value: a control was used (see pda_ctl_kind_t) */
    PDA_EVT_MENU = 8,       /* id: the menu command chosen */
    PDA_EVT_TIMER = 9,      /* the pda_set_timer() deadline passed */
    PDA_EVT_REDRAW = 10,    /* repaint everything (the theme changed) */
    PDA_EVT_MODULE = 11,    /* revision 7: id: PDA_MODULE_* (expansion modules, below) */
    PDA_EVT_ROW_MENU = 12,  /* revision 15: id: the list or table, value: its row, key: the
                               item chosen from its row menu (0-based), x: a table's column */
    PDA_EVT_ROW_MOVED = 13, /* revision 16: id: the list, value: the row dragged, key: the
                               row it should now be (0-based). The app moves the item and
                               gives the list its new items. */
    PDA_EVT_SORT = 14,      /* revision 25: id: the table, value: the column (0-based) whose
                               title was tapped, key: 1 if from the end (descending), else
                               0. The app sorts its rows and draws the table again. */
    PDA_EVT_NET = 15,       /* revision 29: id: the request or connection, key: PDA_NET_*
                               (what happened), value: an HTTP status for PDA_NET_DONE, else
                               0, or a PDA_NET_E_* error. See "Network" below. */
    PDA_EVT_FEATURE = 16,   /* revision 37: id: PDA_FEAT_*, value: PDA_HERE_* (a module was
                               plugged in or taken out, or the user chose another part) */
    PDA_EVT_MIC = 17,       /* revision 39: value: samples waiting (pda_mic_read), or a
                               PDA_E_*: the microphone stopped */
    PDA_EVT_REMINDER = 18,  /* revision 44: value: the reminder's slot (pda_reminder_set). It
                               rang while the app was open, or before it started */
    PDA_EVT_PLAYED = 19,    /* revision 49: value: PDA_OK, the sound from pda_play ended, or a
                               PDA_E_*: it stopped (the speaker was taken out) */
    PDA_EVT_BLE = 20,       /* revision 50: key: PDA_BLE_* (what happened), value: as it says.
                               See "Bluetooth LE" below */
    PDA_EVT_MEDIA = 21,     /* revision 53: key: PDA_MEDIA_EV_* (what happened), value: as it
                               says. Only for the app that started the music. See "Music" */
    PDA_EVT_TOAST = 22,     /* revision 54: id: the short message (pda_toast), value: 1 if its
                               action was tapped, 0 if it went unused. PDA_EVT_REDRAW follows */
    PDA_EVT_SPOT = 23,      /* revision 65: the keys moved the frame: id: the place in
                               pda_key_spots' list, value: its cell (0 for a single place), or
                               -1: it went to a control */
    PDA_EVT_FRAME = 24,     /* revision 66: the next frame is due (pda_game_frames): x: ms since
                               the last one (more than a frame's time when the app was late; at
                               most 250), value: frames since they started (to 32767, then 0) */
    PDA_EVT_RADIO = 25,     /* revision 69: key: what changed, PDA_RADIO_EV_* bits (several at
                               once). For an app that has used a pda_radio_* call. See "Radio" */
    PDA_EVT_SPEECH = 26,    /* revision 75: key: PDA_SPEECH_EV_*, value: the part's tag. For the
                               app that opened a voice. See "Text read aloud" */
    PDA_EVT_DESCRIBE = 27,  /* revision 77: x, y: the screen reader asks what the app drew there
                               (touch to hear). Only after pda_say_describe(1). See "Screen reader" */
} pda_event_type_t;

/* Keys an app can receive. The power and Home buttons belong to the system; the app buttons and
 * a phone's soft and number keys too, unless the app borrows them (revision 73, pda_keys_borrow). */
typedef enum {
    PDA_KEY_UP = 1,
    PDA_KEY_DOWN = 2,
    PDA_KEY_LEFT = 3,
    PDA_KEY_RIGHT = 4,
    PDA_KEY_MENU = 5, /* only when the app has no menu (pda_menu_add) */
    PDA_KEY_FIND = 6,
    /* Revision 73: only when borrowed (pda_keys_borrow). */
    PDA_KEY_APP1 = 7, /* a PDA's front buttons, left to right (a phone's shortcut keys: 1-3) */
    PDA_KEY_APP2 = 8,
    PDA_KEY_APP3 = 9,
    PDA_KEY_APP4 = 10,
    PDA_KEY_SOFT1 = 11, /* a phone's left and right soft keys */
    PDA_KEY_SOFT2 = 12,
    PDA_KEY_0 = 16, /* a phone's number keys: PDA_KEY_0 + n */
    PDA_KEY_STAR = 26,
    PDA_KEY_HASH = 27,
} pda_key_t;

typedef struct {
    uint16_t type;    /* pda_event_type_t */
    uint16_t key;     /* PDA_EVT_KEY_*: pda_key_t; PDA_EVT_CHAR: the character */
    int16_t x, y;     /* pen events */
    uint16_t id;      /* control id or menu command */
    int16_t value;    /* control value */
    uint32_t time_ms; /* when it happened (pda_millis() clock) */
} pda_event_t;

/* A native app (Phase 10). Lua apps return a table with the same entry points. */
typedef struct {
    uint32_t api_version; /* PDA_API_VERSION the app was built for */
    void (*start)(void);  /* set up controls, draw */
    void (*event)(const pda_event_t *e);
    void (*stop)(void); /* save; the app's memory is released afterwards */
} pda_app_t;

/* One-shot timer: PDA_EVT_TIMER arrives after `ms` (other events may come first).
 * A new call replaces the old deadline; ms < 0 cancels. The device sleeps between
 * events, so keep timers infrequent. */
void pda_set_timer(int32_t ms);

/* Ends the app and returns to the launcher (after `stop` runs). */
void pda_exit(void);

/* ---- Controls -------------------------------------------------------------------------- */

/*
 * Controls are system-drawn widgets placed on the app's form, identified by an id
 * (1..65535) chosen by the app. The system handles the pen on them and sends
 * PDA_EVT_CONTROL with the control's new value. pda_form_draw() paints the background,
 * the title and every control; draw custom content after it.
 */
typedef enum {
    PDA_CTL_LABEL = 0,  /* static text */
    PDA_CTL_BUTTON = 1, /* tap: value 1 */
    PDA_CTL_PUSH = 2,   /* push button; one per group is on; tap: value 1 */
    PDA_CTL_CHECK = 3,  /* check box; tap toggles: value 0/1 */
    PDA_CTL_FIELD = 4,  /* text input; edits: value = text length */
    PDA_CTL_LIST = 5,   /* list; tap a row: value = row (0-based) */
    PDA_CTL_POPUP = 6,  /* popup trigger with a list; choice: value = item (0-based) */
    /* Revision 3. */
    PDA_CTL_REPEAT = 7,    /* button that repeats while held: value 1, again and again */
    PDA_CTL_SCROLL = 8,    /* vertical scroll bar (pda_ctl_set_range; step = a page): value =
                              position. Link it to a field or table: pda_ctl_link_scroll() */
    PDA_CTL_TABLE = 9,     /* rows of cells the app draws: pda_ctl_table(); tap a cell:
                              value = row, event x = column */
    PDA_CTL_GADGET = 10,   /* area the app draws: pda_ctl_gadget(); pen events inside it
                              come as usual, with id = the gadget */
    PDA_CTL_DATE = 11,     /* date selector: shows a date, a tap opens the date picker;
                              chosen: value 1, read it with pda_ctl_get_date() */
    PDA_CTL_TIME = 12,     /* time selector: shows a time, a tap opens the time picker;
                              chosen: value = minutes after midnight (-1 = no time) */
    PDA_CTL_SLIDER = 13,   /* horizontal slider (pda_ctl_set_range): value */
    PDA_CTL_PROGRESS = 14, /* progress / level bar (pda_ctl_set_range); display only */
    PDA_CTL_STEPPER = 15,  /* number with up/down arrows (pda_ctl_set_range): value */
    PDA_CTL_TABS = 16,     /* row of tabs (pda_ctl_set_items); tap: value = tab (0-based).
                              Controls put on a tab (pda_ctl_set_tab) show only with it */
    PDA_CTL_BITMAP = 17,   /* 1-bit image (pda_ctl_set_bitmap); display only */
    /* Revision 9. */
    PDA_CTL_CHART = 18,  /* numbers as a line, bars or dots (pda_ctl_set_data; the range from
                            pda_ctl_set_range, or from the numbers); display only */
    PDA_CTL_ICON = 19,   /* a system icon: pda_ctl_set_value(id, PDA_ICON_*); 16 x 16, or 32,
                            48... when the control is that big; display only */
    PDA_CTL_MONTH = 20,  /* a month of days (pda_ctl_set_date / get_date; marked days with
                            pda_ctl_set_checked(id, day - 1, on)): tap a day: value = the day;
                            its arrows change the month (marks cleared): value 0 */
    PDA_CTL_KEYPAD = 21, /* keys that type into the field with the cursor (or come as
                            PDA_EVT_CHAR when none has it; '\b' for the delete key) */
    /* Revision 10. */
    PDA_CTL_SKETCH = 22, /* an ink pad: the pen draws in it; value 1 after each stroke.
                            pda_ctl_get_bitmap reads the ink, pda_ctl_set_bitmap sets or
                            (bits NULL) clears it */
    /* Revision 11. */
    PDA_CTL_PANE = 23, /* a scrolling area for content taller than it (a long settings
                          page): controls put in it with pda_ctl_set_pane scroll inside
                          it, with a scroll bar on its right (9 pixels). Value: how far
                          it is scrolled, in pixels; set it to scroll. The pen drags the
                          content too, and Up/Down scroll it a page */
    /* Revision 22. */
    PDA_CTL_TEXTVIEW = 24, /* styled text, wrapped and scrolled (pda_ctl_set_long_text):
                              light Markdown: lines next to each other make one
                              paragraph, a blank line starts the next; blocks start
                              with a mark:
                                # Heading   ## Heading   - item   * item   1. item
                                > quote     ---   (a rule)
                              (indented lines carry a list item on)
                              and in a line **bold**, [link text](target), and \ before
                              a character to show it as it is. A tap on a link: the
                              control event, value = the link's number (1.. in the
                              text's order; pda_ctl_get_link gives its target). Value:
                              how far it is scrolled, in pixels; set it to scroll. The
                              pen drags the text; Up/Down scroll it a page (after any
                              pane). A scroll bar shows when the text is taller */
    /* Revision 23. */
    PDA_CTL_QR = 25, /* a QR code of pda_ctl_set_long_text's text (bytes, as given: UTF-8
                        or ASCII), black on white in any theme, centred and as big as
                        fits with its quiet zone (a whole number of pixels a module;
                        "Too small" / "Too long" when it cannot be shown). Error
                        correction by style (default medium). Value: its size in
                        modules (21 = version 1 ... 177), 0 if none. Display only */
    /* Revision 24. */
    PDA_CTL_PICTURE = 26, /* a picture (pda_ctl_set_picture: PNG or baseline JPEG), shown in
                           black and white (dithered), fitted into the control and centred
                           (never enlarged), or zoomed: value = the zoom as a percent of
                           the picture's own pixels (1..800), 0 = fitted. Unless plain:
                           the pen drags a zoomed picture, and zoom out / in buttons at the
                           bottom right step through fitted, 25, 50, 100, 200, 400, 800 %
                           and send PDA_EVT_CONTROL with value = the new zoom. Pictures
                           over 393,216 pixels are kept shrunk to that (zooming further
                           enlarges its pixels) */
    /* Revision 26. */
    PDA_CTL_DURATION = 27, /* a length of time in a dotted frame, "1 h 30 min"; a tap opens
                              the duration picker; chosen: value 1. pda_ctl_get_value /
                              set_value: seconds (0..PDA_DURATION_MAX) */
    PDA_CTL_COUNTDOWN = 28, /* a time counting down to 0 ("4:59", "1:02:03") or, with
                               PDA_STYLE_COUNTDOWN_UP, up like a stopwatch. pda_ctl_set_value
                               sets its seconds, pda_ctl_get_value reads them now;
                               pda_ctl_set_running starts and stops it. It keeps time by the
                               clock (right after sleep) and redraws itself each second while
                               it runs and the app is open. Reaching 0 stops it and sends
                               PDA_EVT_CONTROL with value 0. Its text uses the control's font
                               and alignment (pda_ctl_add flags); display only */
    /* Revision 27. */
    PDA_CTL_SPLIT = 29, /* two sides, a list (0) and its details (1), for controls put in
                           them with pda_ctl_set_side. Side by side when 320 pixels wide or
                           more (the list two fifths, at least 120 while the details keep
                           120), with a line between;
                           otherwise one side at a time, and over the details a Back bar
                           (text = its label, "" for "Back"). A tap on Back shows the list
                           and sends PDA_EVT_CONTROL with value 0. pda_ctl_set_value(id,
                           side) chooses the side shown one at a time (drawn with the next
                           pda_form_draw); pda_ctl_get_value: that side, or 2 when side by
                           side. Give it the whole app area from pda_screen() */
    /* Revision 55. */
    PDA_CTL_GRID = 30, /* text cells the user types into in place: pda_ctl_grid() */
    /* Revision 56. */
    PDA_CTL_TIMELINE = 31, /* a day's hours with items as blocks: pda_ctl_timeline() */
    /* Revision 57. */
    PDA_CTL_TOKENS = 32, /* short texts as chips, typed in after them: pda_ctl_tokens() */
    /* Revision 58. */
    PDA_CTL_STEPS = 33, /* pages done one after another, Back and Next: pda_ctl_steps() */
    /* Revision 59. */
    PDA_CTL_SECTION = 34, /* a heading that folds the controls under it: pda_ctl_section() */
    /* Revision 62. */
    PDA_CTL_DATE_RANGE = 35, /* a first and last day in a dotted frame; a tap opens the range
                                picker: pda_ctl_set_date_range() */
    /* Revision 67. */
    PDA_CTL_TILES = 36, /* tiles in columns, each a name, a state and an icon, dark when on:
                           pda_ctl_tiles() */
} pda_ctl_kind_t;

/* Revision 26: the longest duration or countdown, 99:59:59 in seconds. */
#define PDA_DURATION_MAX 359999

/* Controls at once, on every tab and in every pane. 32 before revision 12: an app that
 * makes more checks PDA_API_REVISION. */
#define PDA_MAX_CONTROLS 256
#define PDA_TEXT_MAX     63 /* longest label / button / check box text (bytes) */

/* Flags for pda_ctl_add(). */
#define PDA_CTL_F_CENTER    0x01u /* label: centred in its rect */
#define PDA_CTL_F_RIGHT     0x02u /* label: right-aligned */
#define PDA_CTL_F_NOFRAME   0x04u /* button without its frame */
#define PDA_CTL_F_MULTILINE 0x08u /* field: wraps, accepts return */
#define PDA_CTL_F_READONLY  0x10u /* field: display only */
#define PDA_CTL_F_NO_TIME   0x20u /* time selector: the picker offers No Time (rev. 3) */
#define PDA_CTL_F_PASSWORD  0x40u /* field: one line shown as '*'s (revision 8) */
#define PDA_CTL_F_NUMBER    0x80u /* field: digits, a leading '-' and one '.' (revision 8) */
#define PDA_CTL_F_RICH      0x100u /* field: Markdown drawn as it reads, a Format menu (rev. 61) */

/* Adds a control. `text` is copied (labels, buttons, push buttons, check boxes).
 * Fields use pda_ctl_field(), lists and popups pda_ctl_set_items(). */
int pda_ctl_add(uint16_t id, pda_ctl_kind_t kind, int x, int y, int w, int h, const char *text,
                unsigned flags);
/* A text field editing the app's buffer `buf` (capacity `cap` including the NUL), which
 * must stay valid while the control exists. */
int pda_ctl_field(uint16_t id, int x, int y, int w, int h, char *buf, int cap, unsigned flags);
/* Removes every control and the title (a new screen); the menus stay (they went too
 * before 2026-12-09, within revision 21: set them again for older systems). */
void pda_ctl_clear(void);
int pda_ctl_remove(uint16_t id);
int pda_ctl_set_text(uint16_t id, const char *text); /* labels etc.: copied; fields: set */
int pda_ctl_set_value(uint16_t id, int value);       /* check/push on, list/popup choice */
int pda_ctl_get_value(uint16_t id);                  /* or a negative PDA_E_* */
/* List and popup items; the array and strings must stay valid while shown. */
int pda_ctl_set_items(uint16_t id, const char *const *items, int count);
/* Revision 15. A menu for every row of a list or table, opened by holding the pen still on
 * a row for half a second (lifting it then selects nothing). A choice sends
 * PDA_EVT_ROW_MENU; a tap outside the menu sends nothing. The items are borrowed like
 * pda_ctl_set_items' (at most 10 show; more scroll). count 0 takes the menu away. */
int pda_ctl_set_row_menu(uint16_t id, const char *const *items, int count);
int pda_ctl_set_group(uint16_t id, int group); /* push buttons */
int pda_ctl_set_font(uint16_t id, pda_font_t f);
int pda_ctl_show(uint16_t id, bool show);
int pda_ctl_focus(uint16_t id); /* text input goes to this field; revision 28: or the
                                   keyboard focus to any control Tab reaches (below) */
/* ---- Revision 3 controls ---- */

/* Slider, progress bar, stepper: range and step (step >= 1); the value is kept inside
 * it. Scroll bar: min..max positions, step = how far a tap in its track moves (a page).
 * Set the value with pda_ctl_set_value(). Defaults: 0..100, step 1. */
int pda_ctl_set_range(uint16_t id, int min, int max, int step);
/* Date selector. Defaults to today. year 1970..2099. */
int pda_ctl_set_date(uint16_t id, int year, int month, int day);
int pda_ctl_get_date(uint16_t id, int *year, int *month, int *day);
/* Time selector: pda_ctl_set_value(id, minutes after midnight, or -1 for no time). */

/* Gadget: `draw` paints the area (x, y, w, h) whenever the system draws the control. */
typedef void (*pda_gadget_fn)(uint16_t id, int x, int y, int w, int h, void *ctx);
int pda_ctl_gadget(uint16_t id, int x, int y, int w, int h, pda_gadget_fn draw, void *ctx);

/* Table: `rows` x `cols` cells of `row_h` pixels; col_w[cols] widths (a 0 takes what is
 * left; NULL: equal), which must stay valid. `draw` paints one cell over the background
 * the table has already painted (inverted when selected). */
typedef void (*pda_cell_fn)(uint16_t id, int row, int col, int x, int y, int w, int h,
                            bool selected, void *ctx);
int pda_ctl_table(uint16_t id, int x, int y, int w, int h, int rows, int cols, int row_h,
                  const uint8_t *col_w, pda_cell_fn draw, void *ctx);
int pda_ctl_set_rows(uint16_t id, int rows); /* the table's row count changed */
/* Revision 25. Column titles in a header row above the rows (heads[cols], borrowed like
 * items; NULL takes them away). A tap on a title sorts by that column, again the other
 * way: an arrow shows which, and PDA_EVT_SORT tells the app, which sorts its rows.
 * set_sort shows an order the app chose (col -1: none); get_sort returns the column
 * (-1: none) and sets *desc if not NULL. */
int pda_ctl_set_heads(uint16_t id, const char *const *heads);
int pda_ctl_set_sort(uint16_t id, int col, bool desc);
int pda_ctl_get_sort(uint16_t id, bool *desc);
/* Highlighted row of a table (-1 = none), also pda_ctl_set_value(). */

/* ---- Revision 55: editable grids ----
 * A table whose cells are text the system keeps, with lines between them: rows x cols cells
 * (room for max_rows rows; 0: rows), col_w as for a table (borrowed). One cell is the current
 * one, drawn dark. A tap makes a cell current; a tap on the current one, or a letter written or
 * typed while the grid was tapped last, edits it in place in a one-line field (Edit menu,
 * undo, accents and word suggestions as in any field). Return ends the edit and moves down,
 * Tab to the right; a tap elsewhere ends it there. Backspace on a current cell empties it.
 * Numbers sit at the right of their cells. Locked columns (pda_grid_lock_column) are only
 * shown. pda_ctl_set_heads gives column titles; a tap on one sorts the rows (numbers as
 * numbers, words ignoring case and accents, empty cells last) and PDA_EVT_SORT follows.
 * News: PDA_EVT_CONTROL, value = row, x = column (from 0), key 1 when the user changed that
 * cell's text, 0 when the current cell moved. pda_ctl_link_scroll works as for tables.
 * The functions below draw what they change. */
#define PDA_GRID_CELL_MAX  63   /* bytes of UTF-8 in a cell (one line) */
#define PDA_GRID_MAX_CELLS 4096 /* max_rows x cols */
#define PDA_GRID_MAX_COLS  16
int pda_ctl_grid(uint16_t id, int x, int y, int w, int h, int rows, int cols, int max_rows,
                 const uint8_t *col_w);
int pda_grid_set(uint16_t id, int row, int col, const char *text);
/* Copies the cell's text into out; returns its length. */
int pda_grid_get(uint16_t id, int row, int col, char *out, int cap);
/* The row count: a new one (new rows empty; returns it), rows now, a row put in before `row`
 * (the rest move down) or taken out; these return the new count. */
int pda_grid_set_rows(uint16_t id, int rows);
int pda_grid_rows(uint16_t id);
int pda_grid_insert_row(uint16_t id, int row);
int pda_grid_delete_row(uint16_t id, int row);
/* The current cell (-1, -1: none). */
int pda_grid_set_cursor(uint16_t id, int row, int col);
int pda_grid_get_cursor(uint16_t id, int *row, int *col);
int pda_grid_lock_column(uint16_t id, int col, bool locked);

/* ---- Revision 56: day timelines ----
 * A day from first_hour:00 to last_hour:00 (0..24) down the left, the hours in the user's time
 * style, and items (pda_timeline_add) as blocks across the rest at their times, side by side
 * where they overlap, the title and the times inside. Times are minutes from midnight
 * (0..1440; an item's end is after its start). Dragging an empty part scrolls the day. Taps
 * and drags are rounded to `step` minutes (1..120). The chosen item is drawn dark.
 * Flags: PDA_TL_NOW draws a line at the time now, kept up to date each minute (for a timeline
 * of today); PDA_TL_MOVE lets the user drag an item to another time, or its bottom edge to
 * another end (items with PDA_TL_FIXED stay put).
 * News: PDA_EVT_CONTROL, key = what happened:
 *   PDA_TL_TAPPED   an empty time: value = -1, x = that minute (rounded down to the step);
 *   PDA_TL_CHOSEN   an item: value = its index, x = its start;
 *   PDA_TL_MOVED    an item dragged: value = its index, x = its new start (its end moved too);
 *   PDA_TL_RESIZED  its end dragged: value = its index, x = its new end.
 * The item has its new times already. The functions below draw what they change. */
#define PDA_TIMELINE_MAX       64 /* items */
#define PDA_TIMELINE_TITLE_MAX 47 /* bytes of UTF-8 in an item's title */
#define PDA_TL_NOW   1 /* timeline flags */
#define PDA_TL_MOVE  2
#define PDA_TL_MARK  1 /* item flags: a bar at its left, for what matters most */
#define PDA_TL_FIXED 2 /*   never dragged */
#define PDA_TL_TAPPED  0
#define PDA_TL_CHOSEN  1
#define PDA_TL_MOVED   2
#define PDA_TL_RESIZED 3
int pda_ctl_timeline(uint16_t id, int x, int y, int w, int h, int first_hour, int last_hour,
                     int step, int flags);
/* Adds an item; returns its index (from 0), which stays its own until one before it is
 * removed, or PDA_E_LIMIT when it holds PDA_TIMELINE_MAX. */
int pda_timeline_add(uint16_t id, int start, int end, const char *title, int flags);
int pda_timeline_set(uint16_t id, int item, int start, int end, const char *title, int flags);
/* An item's times and title (any pointer may be NULL); returns its flags. */
int pda_timeline_get(uint16_t id, int item, int *start, int *end, char *title, int cap);
/* Takes an item out (those after it move down one) or all of them. */
int pda_timeline_remove(uint16_t id, int item);
int pda_timeline_clear(uint16_t id);
int pda_timeline_count(uint16_t id);
/* The chosen item (-1: none), scrolled into view; pda_timeline_chosen returns it (-1: none,
 * PDA_E_INVAL: not a timeline). */
int pda_timeline_choose(uint16_t id, int item);
int pda_timeline_chosen(uint16_t id);
/* Scrolls so that `minute` is at the top, as far as the day goes. */
int pda_timeline_scroll(uint16_t id, int minute);

/* ---- Revision 57: token fields ----
 * A box of short texts (tokens: people, tags, places) drawn as rounded chips that wrap from
 * line to line, with room after them to type. A tap on the room types a new one in place;
 * Return, Tab, a comma or a semicolon makes the text a token and goes on with the next; a tap
 * elsewhere keeps what was typed as one too. Backspace with nothing typed chooses the last
 * token, and again takes it out. A tap on a token chooses it (drawn dark, with an x that takes
 * it out); while one is chosen, Backspace takes it out and a letter starts typing. The same
 * text (case and accents ignored) is never there twice; spaces at the ends are dropped.
 * pda_ctl_set_items gives choices suggested while typing (borrowed), pda_ctl_set_hint a hint
 * shown while it is empty. More lines than fit scroll to show where one types.
 * News, one event per change: PDA_EVT_CONTROL, value = the token's index (from 0), key =
 *   PDA_TOK_ADDED    the user made a token (it is the last);
 *   PDA_TOK_REMOVED  the user took the token at that index out (those after it moved down);
 *   PDA_TOK_CHOSEN   the user chose it.
 * The functions below draw what they change. */
#define PDA_TOKENS_MAX 32 /* tokens */
#define PDA_TOKEN_MAX  47 /* bytes of UTF-8 in a token */
#define PDA_TOK_ADDED   0
#define PDA_TOK_REMOVED 1
#define PDA_TOK_CHOSEN  2
int pda_ctl_tokens(uint16_t id, int x, int y, int w, int h);
/* Adds a token; returns its index, PDA_E_EXIST if it is there already, PDA_E_LIMIT when it
 * holds PDA_TOKENS_MAX, PDA_E_INVAL if empty. */
int pda_tokens_add(uint16_t id, const char *text);
/* Copies token i into out; returns its length. */
int pda_tokens_get(uint16_t id, int i, char *out, int cap);
int pda_tokens_remove(uint16_t id, int i);
int pda_tokens_clear(uint16_t id);
int pda_tokens_count(uint16_t id);

/* ---- Revision 58: step-by-step pages ----
 * Pages the user goes through in order (setting something up, a form in parts): a heading with
 * the step's title (titles borrowed), "2 of 4" and a strip of the steps done, and at the bottom
 * Back (not on the first step) and Next, which is Done on the last. Controls join a step with
 * pda_ctl_set_tab(control, steps_id, step), as on a tab row, and show only on it; put them in
 * pda_steps_body's rectangle. A step not ready (pda_steps_set_ready) greys Next or Done until
 * the app says it is. News: PDA_EVT_CONTROL, value = the step shown now, key =
 *   PDA_STEP_NEXT  the user went on to it;
 *   PDA_STEP_BACK  the user went back to it;
 *   PDA_STEP_DONE  the user tapped Done on the last step (still shown).
 * pda_steps_go shows a step (drawn now, no news). */
#define PDA_STEPS_MAX 32
#define PDA_STEP_NEXT 0
#define PDA_STEP_BACK 1
#define PDA_STEP_DONE 2
int pda_ctl_steps(uint16_t id, int x, int y, int w, int h, const char *const *titles, int count);
int pda_steps_go(uint16_t id, int step);
int pda_steps_current(uint16_t id);
int pda_steps_set_ready(uint16_t id, int step, bool ready);
/* Where its steps' controls go: under the heading, over the buttons. */
int pda_steps_body(uint16_t id, int *x, int *y, int *w, int *h);

/* ---- Revision 59: folding sections ----
 * A heading row (a triangle, the title in bold (borrowed), a note at the right, a line under)
 * that opens and closes the part of the form under it. Lay the form out as if every section
 * were open: h is the heading's height plus the body's (pda_section_head_height()), and the
 * section's controls go in the body and join it with pda_ctl_set_tab(control, section_id, 0).
 * While a section is closed its controls are hidden and the controls under it (in the same
 * pane, or outside panes) move up by the body's height, so a long form in a scroll pane gets
 * shorter; they move back when it opens. Sections may not be put in sections.
 * A tap on the heading opens or closes it: PDA_EVT_CONTROL with value 1 opened, 0 closed.
 * PDA_SECTION_ALONE: opening it closes the other ALONE sections (one open at a time), with
 * no news for them. Outside a pane the form is drawn again after a fold: an app drawing on
 * the form itself draws again on the news. */
#define PDA_SECTION_OPEN 0x01 /* starts open */
#define PDA_SECTION_ALONE 0x02
#define PDA_SECTION_NOTE_MAX 23
int pda_ctl_section(uint16_t id, int x, int y, int w, int h, const char *title, uint32_t flags);
int pda_section_open(uint16_t id, bool open); /* no news */
int pda_section_is_open(uint16_t id);         /* 1, 0, or PDA_E_INVAL */
int pda_section_set_note(uint16_t id, const char *note); /* NULL or "" for none */
int pda_section_head_height(void);

/* ---- Revision 60: field checks ----
 * What a field's text must be. A field is checked when the cursor leaves it, and from then on as
 * the user types, so a problem goes away as soon as it is mended; pda_form_check() checks every
 * field at once (for a Save or Next button). A problem shows as a solid underline, a "!" at the
 * field's right and a short message (in the user's language) in the small font right under the
 * field: leave pda_font_height(PDA_FONT_SMALL) + 1 pixels free there.
 *   PDA_CHECK_REQUIRED  something must be typed;
 *   PDA_CHECK_NUMBER    a whole number from min to max;
 *   PDA_CHECK_LENGTH    min to max characters (an empty field passes unless REQUIRED);
 *   PDA_CHECK_EMAIL     an email address.
 * NUMBER and LENGTH share min and max: not both. flags 0 takes the checks away.
 * pda_ctl_set_problem gives the app's own message (a name already taken, ...), shown at once and
 * kept until the app clears it with NULL; it goes before the field's checks. */
#define PDA_CHECK_REQUIRED 0x01
#define PDA_CHECK_NUMBER 0x02
#define PDA_CHECK_LENGTH 0x04
#define PDA_CHECK_EMAIL 0x08
#define PDA_PROBLEM_MAX 47
int pda_ctl_set_check(uint16_t id, uint32_t flags, int32_t min, int32_t max);
int pda_ctl_set_problem(uint16_t id, const char *message);
/* 1 and the message if the field's text has a problem now (whether or not it shows yet), 0 if
 * not. */
int pda_ctl_get_problem(uint16_t id, char *buf, int size);
/* Checks every field that has checks, shows their problems, puts the cursor in the first field
 * with one (scrolled into view in a pane) and returns how many there are. */
int pda_form_check(void);

/* ---- Revision 61: rich-text fields ----
 * A field made with PDA_CTL_F_RICH keeps its text as Markdown, exactly as typed (so it saves as
 * an open .md file), and draws it as it reads while it is edited: **bold** heavier, *italic*
 * (or _italic_) slanted, ~~struck~~ through, `code` boxed, "# " lines as headings, "- " items
 * with a bullet, "> " lines with a bar; the marks themselves greyed. Each character keeps its
 * width, so the cursor and the wrapping are a plain field's. While it has the cursor the OS adds a
 * Format menu after Edit (Bold /B, Italic /I, Strikethrough, Code, Heading, List, Quote).
 * pda_field_format does the same for the app's own buttons: marks put around the selection (an
 * empty pair at the cursor to type into), or taken away when they are there; a line kind put at
 * the start of every line the selection touches, or taken away. One step to undo; the field's
 * change comes as usual. pda_field_formats says what is at the cursor (to show a toolbar's
 * state). */
#define PDA_FMT_BOLD 0x01
#define PDA_FMT_ITALIC 0x02
#define PDA_FMT_STRIKE 0x04
#define PDA_FMT_CODE 0x08
#define PDA_FMT_HEADING 0x10
#define PDA_FMT_LIST 0x20
#define PDA_FMT_QUOTE 0x40
int pda_field_format(uint16_t id, uint32_t fmt); /* one PDA_FMT_*; PDA_E_NOMEM: no room */
int pda_field_formats(uint16_t id);              /* PDA_FMT_* bits at the cursor */

/* ---- Revision 62: date ranges ----
 * Dates here are whole numbers YYYYMMDD (20270612 for 12 June 2027), 1970 to 2099.
 * PDA_CTL_DATE_RANGE (made with pda_ctl_add) shows a first and last day ("6/12/27 - 6/15/27",
 * in the user's date style); a tap opens the range picker: a month with arrows, the first and
 * last day as two buttons choosing which one the next tap sets (a tap on the first day goes on
 * to the last; a tap before the first moves it), the days between drawn as a band and how many
 * there are. A new range sends PDA_EVT_CONTROL (value 1). It starts at today, one day long.
 * max_days (0: any) limits how long a range may be. */
int pda_ctl_set_date_range(uint16_t id, int first, int last, int max_days);
int pda_ctl_get_date_range(uint16_t id, int *first, int *last);
/* The picker by itself: in/out first and last; 1 if chosen, 0 if cancelled. */
int pda_prompt_date_range(const char *title, int *first, int *last, int max_days);
/* Day arithmetic on YYYYMMDD dates: the date `days` later (earlier if negative), and how many
 * days from a to b (b - a: 3 from the 12th to the 15th, so a trip of 3 nights, 4 days). A bad
 * date gives PDA_E_INVAL (a negative number). */
int pda_date_add(int date, int days);
int pda_days_between(int a, int b);

/* Keeps a scroll bar in step with a field or table (scrolling either moves the other). */
int pda_ctl_link_scroll(uint16_t id, uint16_t scroll_id);

/* Bitmap: w x h pixels, rows of (w + 7) / 8 bytes, most significant bit leftmost, 1 =
 * ink. The bits must stay valid while the control exists. Centred in the control. */
int pda_ctl_set_bitmap(uint16_t id, int w, int h, const uint8_t *bits);

/* Puts control `id` on tab `tab` (0-based) of the tab row `tabs_id`: it shows only while
 * that tab is chosen. tab -1 takes it off again. */
int pda_ctl_set_tab(uint16_t id, uint16_t tabs_id, int tab);

/* ---- Revision 8: styles ----
 * How a control looks: pda_ctl_set_style(id, style) after adding it (0, the default, is the
 * classic look). Each kind has its own styles; those marked "bits" combine with |. A style
 * for another kind is refused (PDA_E_INVAL). Draw the control (or the form) again after. */
enum {
    PDA_STYLE_DEFAULT = 0,
    /* Button */
    PDA_STYLE_BUTTON_DEFAULT = 1, /* thick frame: Return (the stroke or a keyboard) presses it */
    PDA_STYLE_BUTTON_SQUARE = 2,
    PDA_STYLE_BUTTON_SMALL = 3, /* small font, tighter corners */
    PDA_STYLE_BUTTON_ICON = 4,  /* pda_ctl_set_bitmap's picture; the text under or beside it */
    /* Push button */
    PDA_STYLE_PUSH_SEGMENT = 1, /* a joined bar: place a group's buttons edge to edge,
                                   overlapping by one pixel; the outer ends are rounded */
    /* Check box */
    PDA_STYLE_CHECK_RADIO = 1,  /* round; with pda_ctl_set_group, one of a group is on */
    PDA_STYLE_CHECK_SWITCH = 2, /* an on/off slide switch */
    /* Repeat button: a bare arrow, no frame (scroll and nudge buttons) */
    PDA_STYLE_REPEAT_UP = 1,
    PDA_STYLE_REPEAT_DOWN = 2,
    PDA_STYLE_REPEAT_LEFT = 3,
    PDA_STYLE_REPEAT_RIGHT = 4,
    /* Field (what it accepts: PDA_CTL_F_PASSWORD, PDA_CTL_F_NUMBER) */
    PDA_STYLE_FIELD_BOXED = 1, /* a frame instead of dotted lines */
    /* List (bits) */
    PDA_STYLE_LIST_COLUMNS = 0x01, /* items "left\tright": the part after a tab right-aligned */
    PDA_STYLE_LIST_CHECKS = 0x02,  /* a check box per row: pda_ctl_set_checked/get_checked */
    /* Label (bits) */
    PDA_STYLE_LABEL_WRAP = 0x01,     /* word-wrapped over the control's height */
    PDA_STYLE_LABEL_HEADING = 0x02,  /* bold (unless a font is set), a rule under it */
    PDA_STYLE_LABEL_REVERSED = 0x04, /* light text on a dark bar */
    /* Slider (bits) */
    PDA_STYLE_SLIDER_VERTICAL = 0x01, /* moves up and down; the minimum at the bottom */
    PDA_STYLE_SLIDER_TICKS = 0x02,    /* a mark at each step (up to 20 steps) or each tenth */
    PDA_STYLE_SLIDER_VALUE = 0x04,    /* the value shown beside it (below it, vertical) */
    /* Progress bar */
    PDA_STYLE_PROGRESS_SEGMENT = 1, /* blocks, like a battery gauge */
    PDA_STYLE_PROGRESS_CHOMP = 2,   /* [---C o  o  o]: a mouth eats the dots as it fills
                                       (give it the font's line plus 3: 19 pixels) */
    /* Revision 9. Label: a shape (one of these; the bits above still combine with align) */
    PDA_STYLE_LABEL_BADGE = 0x08,       /* the text in a dark rounded box; no text: a dot */
    PDA_STYLE_LABEL_RULE = 0x10,        /* a line across, the text (if any) in a gap */
    PDA_STYLE_LABEL_RULE_DOTTED = 0x18, /* the same, dotted */
    PDA_STYLE_LABEL_GROUP = 0x20,       /* a frame round the control's rectangle, the text as its
                                           caption; place the controls it groups inside it */
    PDA_STYLE_LABEL_DIGITS = 0x28,      /* seven-segment digits as tall as the control (0-9, '-',
                                           ':', '.' and space) */
    /* Field */
    PDA_STYLE_FIELD_SEARCH = 2, /* a magnifier, a frame, and a clear button once typed in */
    /* List (bit) */
    PDA_STYLE_LIST_DETAILS = 0x04, /* items "label\tvalue": the labels bold, in a column */
    /* Chart */
    PDA_STYLE_CHART_LINE = 0,
    PDA_STYLE_CHART_BAR = 1,
    PDA_STYLE_CHART_SPARK = 2, /* a thin line, no axes: small charts beside text */
    PDA_STYLE_CHART_DOTS = 3,
    /* Keypad */
    PDA_STYLE_KEYPAD_DIGITS = 0, /* 7 8 9 / 4 5 6 / 1 2 3 / . 0 delete */
    PDA_STYLE_KEYPAD_PHONE = 1,  /* 1 2 3 / 4 5 6 / 7 8 9 / * 0 # */
    PDA_STYLE_KEYPAD_HEX = 2,    /* 0-9 A-F and delete, six across */
    /* Revision 10. Button */
    PDA_STYLE_BUTTON_HOLD = 5, /* fires after being held a second, filling as it is held */
    /* Progress bar */
    PDA_STYLE_PROGRESS_GAUGE = 3, /* a dial with a needle (give it a wide, tall rectangle) */
    PDA_STYLE_PROGRESS_DOTS = 4,  /* page dots: one per value from min to max */
    /* Slider (bit) */
    PDA_STYLE_SLIDER_STARS = 0x08, /* max - min stars (up to 10): tap one to rate */
    /* List (bits; outline does not combine with checks) */
    PDA_STYLE_LIST_GRID = 0x08,    /* items "icon\tLabel" (PDA_ICON_* names) as a grid */
    PDA_STYLE_LIST_OUTLINE = 0x10, /* two leading spaces an indent level; a parent's arrow
                                      folds it (pda_ctl_set_checked(id, row, true) folds) */
    /* Field */
    PDA_STYLE_FIELD_COMBO = 3, /* an arrow at the end offers pda_ctl_set_items' choices */
    /* Tab row */
    PDA_STYLE_TABS_TOOLBAR = 1, /* items are icon names: a row of buttons; tap: value = which
                                   one (nothing stays chosen) */
    PDA_STYLE_TABS_SWATCH = 2,  /* eight colours 0-7 (PDA_BLACK..PDA_WHITE; in mono, patterns):
                                   value = the one chosen; no items */
    /* Ink pad */
    PDA_STYLE_SKETCH_SIGN = 1, /* a signature line along the bottom */
    /* Revision 11. Pane */
    PDA_STYLE_PANE_FRAME = 1, /* a frame around it */
    /* Revision 22. Styled text view */
    PDA_STYLE_TEXTVIEW_FRAME = 1, /* a frame around it */
    /* Revision 23. QR code: its error correction (the default, 0, is medium: ~15 % of the
     * code may be lost or covered) */
    PDA_STYLE_QR_LOW = 1,      /* ~7 %: the most text in the smallest code */
    PDA_STYLE_QR_QUARTILE = 2, /* ~25 % */
    PDA_STYLE_QR_HIGH = 3,     /* ~30 % */
    /* Revision 24. Image view (bits, combined) */
    PDA_STYLE_PICTURE_PLAIN = 1, /* no zoom buttons and no dragging (the app zooms) */
    PDA_STYLE_PICTURE_FRAME = 2, /* a frame around it */
    /* Revision 13. Label (a bit; a wrapped label that leaves text out now ends in "...") */
    PDA_STYLE_LABEL_MIDDLE = 0x40, /* one line too long: cut in the middle, "Start...end" */
    /* List (a bit; not with grid, outline or details) */
    PDA_STYLE_LIST_ICONS = 0x20, /* items "icon\tText" (PDA_ICON_* names): an icon a row */
    /* Revision 16. List (a bit; not with grid or outline) */
    PDA_STYLE_LIST_REORDER = 0x40, /* a grip at each row's right: dragging it moves the row
                                      (PDA_EVT_ROW_MOVED); a list longer than it shows
                                      scrolls when the row is carried to its edge */
    /* Revision 25. List (a bit; not with checks, grid, outline, details or reorder) */
    PDA_STYLE_LIST_MULTI = 0x80, /* several rows chosen at once: a tap marks or unmarks a
                                    row (PDA_EVT_CONTROL, value = the row); read and set
                                    the marks with pda_ctl_get/set_checked. Revision 25
                                    also allows PDA_STYLE_LIST_OUTLINE with
                                    PDA_STYLE_LIST_ICONS: a tree view, "icon\tText" items
                                    with dotted guide lines */
    /* Popup trigger */
    PDA_STYLE_POPUP_BUTTON = 1, /* a rounded button, its arrow at the right */
    /* Field */
    PDA_STYLE_FIELD_SUGGEST = 4, /* boxed; as you type, the rest of the first of
                                    pda_ctl_set_items' choices that starts with the text
                                    (any case) is shown chosen: Return or a tap takes it */
    PDA_STYLE_FIELD_VIEW = 5,    /* read-only wrapped text in a frame with its own scroll
                                    bar (sets PDA_CTL_F_MULTILINE and PDA_CTL_F_READONLY) */
    /* Stepper */
    PDA_STYLE_STEPPER_INLINE = 1, /* [-] value [+] */
    PDA_STYLE_STEPPER_WHEEL = 2,  /* the value between lines, the one before above and the
                                     one after below: tap them (give it ~3 lines' height) */
    PDA_STYLE_STEPPER_PAGES = 3,  /* < 2 of 5 >: value of max */
    /* Progress */
    PDA_STYLE_PROGRESS_METER = 5, /* a vertical bar filling upwards, quarter ticks beside it */
    PDA_STYLE_PROGRESS_BUSY = 6,  /* moving stripes: each new value moves them a step (no
                                     timer: the app sets value + 1 as it works) */
    /* Slider (with PDA_STYLE_SLIDER_STARS) */
    PDA_STYLE_SLIDER_HEARTS = 0x18, /* hearts instead of stars */
    PDA_STYLE_SLIDER_ROUND = 0x28,  /* dots instead of stars */
    /* Tab row */
    PDA_STYLE_TABS_SEGMENT = 3, /* a joined bar, the chosen one dark */
    PDA_STYLE_TABS_BOTTOM = 4,  /* folder tabs hanging under the page */
    PDA_STYLE_TABS_PATH = 5,    /* revision 25: a path bar, "Card > PDA > photos", the last
                                   in bold: a tap sends value = the part (0-based), nothing
                                   stays chosen; the first parts fold into "..." when it is
                                   too narrow (tapping "..." sends the one before those
                                   shown) */
    /* Scroll bar */
    PDA_STYLE_SCROLL_ARROWS = 1, /* only the up and down arrows, one over the other */
    /* Revision 26. Duration selector */
    PDA_STYLE_DURATION_SECONDS = 1, /* seconds too ("2 min 30 s"; the picker has a seconds
                                       wheel); otherwise whole minutes */
    /* Countdown (bits) */
    PDA_STYLE_COUNTDOWN_UP = 1,     /* counts up from its value, a stopwatch; no end */
    PDA_STYLE_COUNTDOWN_DIGITS = 2, /* seven-segment digits as tall as the control */
    /* Month calendar */
    /* Revision 27. Split */
    PDA_STYLE_SPLIT_ONE = 1,  /* always one side at a time */
    PDA_STYLE_SPLIT_BOTH = 2, /* always side by side */
    PDA_STYLE_MONTH_WEEK = 1, /* one week as a strip of days: < > move a week (value 0, its
                                 marks cleared); marks are by place in the week,
                                 pda_ctl_set_checked(id, 0..6, on), 0 = Sunday. A tap on a
                                 day in the next month chooses that month's day */
};
int pda_ctl_set_style(uint16_t id, int style);

/* A check list's marks (PDA_STYLE_LIST_CHECKS): row (0-based) on or off. A tap toggles a
 * row and sends PDA_EVT_CONTROL with value = the row. Marks are cleared when the items
 * change. get_checked returns 1, 0 or a negative PDA_E_*. Also the rows chosen in a
 * PDA_STYLE_LIST_MULTI list. Revision 25: row -1 sets every row (all or none), and
 * get_checked(id, -1) returns how many rows are marked. */
int pda_ctl_set_checked(uint16_t id, int row, bool on);
int pda_ctl_get_checked(uint16_t id, int row);

/* Revision 9. A chart's numbers (copied; at most 1024). */
int pda_ctl_set_data(uint16_t id, const int16_t *values, int count);

/* System icons for PDA_CTL_ICON (original art, assets/icons/system.txt). */
enum {
    PDA_ICON_ALARM = 0,
    PDA_ICON_BATTERY = 1,
    PDA_ICON_LOCK = 2,
    PDA_ICON_STAR = 3,
    PDA_ICON_MAIL = 4,
    PDA_ICON_WARNING = 5,
    PDA_ICON_SIGNAL = 6,
    PDA_ICON_WIFI = 7,
    PDA_ICON_INFO = 8,
    PDA_ICON_CHECK = 9,
    PDA_ICON_CROSS = 10,
    PDA_ICON_HEART = 11,
    PDA_ICON_HOME = 12,
    PDA_ICON_SEARCH = 13,
    PDA_ICON_GEAR = 14,
    PDA_ICON_CALENDAR = 15,
    PDA_ICON_CLOCK = 16,
    PDA_ICON_NOTE = 17,
    PDA_ICON_PERSON = 18,
    PDA_ICON_TRASH = 19,
    PDA_ICON_PLUS = 20,
    PDA_ICON_MINUS = 21,
    PDA_ICON_FOLDER = 22,
    PDA_ICON_FLAG = 23,
    /* Revision 67: things in a home. */
    PDA_ICON_BULB = 24,
    PDA_ICON_PLUG = 25,
    PDA_ICON_THERMOMETER = 26,
    PDA_ICON_BLINDS = 27,
    PDA_ICON_PLAY = 28,
    PDA_ICON_FAN = 29,
    PDA_ICON_DOOR = 30,
    PDA_ICON_POWER = 31,
    PDA_ICON_COUNT = 32, /* more may come in later revisions */
};

/* Revision 10. An ink pad's ink: rows of (w - 2 + 7) / 8 bytes for its w - 2 by h - 2
 * inside, MSB leftmost, 1 = ink. Copies it to out if cap is enough; returns the bytes it
 * needs (or a negative PDA_E_*). */
int pda_ctl_get_bitmap(uint16_t id, uint8_t *out, int cap);
/* Writes a 1-bit picture (rows of (w + 7) / 8 bytes) as a black-and-white PNG file `name`
 * in the app's folder (pda_file_*). */
int pda_bitmap_save_png(const char *name, int w, int h, const uint8_t *bits);

/* Revision 11. Puts control `id` in pane `pane` at x, y of the pane's content (0, 0 = its
 * top left, y may go past the pane's height; the content is as tall as the controls in
 * it). The control keeps its size; add it anywhere first (for instance at 0, 0, so its
 * height is not cut by the screen's). pane 0 takes it out of its pane, where it is.
 * Removing a pane removes the controls in it. A focused field in a pane is scrolled into
 * view. */
int pda_ctl_set_pane(uint16_t id, uint16_t pane, int x, int y);

/* Paints the background, title and controls (and redraws one control). */
void pda_form_draw(void);
void pda_ctl_draw(uint16_t id);

/* ---- Menus ----------------------------------------------------------------------------- */

#define PDA_MAX_MENUS      4
#define PDA_MAX_MENU_ITEMS 10 /* per menu */

/* Adds a command to menu `menu` (created on first use, in order). `shortcut` is a
 * letter for the command stroke, or 0. Strings are copied. The Menu button opens the
 * menu bar; a choice sends PDA_EVT_MENU with `id`. */
int pda_menu_add(const char *menu, uint16_t id, const char *label, char shortcut);
void pda_menu_clear(void);

/* ---- Dialogs --------------------------------------------------------------------------- */

typedef enum {
    PDA_ALERT_INFO = 0,
    PDA_ALERT_CONFIRM = 1,
    PDA_ALERT_WARNING = 2,
    PDA_ALERT_ERROR = 3,
} pda_alert_kind_t;

/* Modal alert; `buttons` like "OK" or "Delete|Cancel". Returns the button index (0 =
 * leftmost), or -1 if the app is being stopped. */
int pda_alert(pda_alert_kind_t kind, const char *title, const char *message, const char *buttons);

/* Revision 8. A one-line text question with OK and Cancel: `buf` (cap bytes, NUL included)
 * is shown and edited. flags: PDA_CTL_F_PASSWORD (shown as '*'s) or PDA_CTL_F_NUMBER.
 * Returns 1 for OK (or Return), 0 for Cancel, -1 if the app is being stopped. */
int pda_prompt(const char *title, const char *label, char *buf, int cap, unsigned flags);
/* A list to choose from, with OK and Cancel (8 rows show; more scroll). `sel` is chosen at
 * first (-1: none). Returns the item (0-based), or -1. */
int pda_choose(const char *title, const char *const *items, int count, int sel);
/* Revision 39. A long list with a search line above it: typing leaves the items that have
 * every word typed somewhere in them (case and accents ignored). A tap chooses; so does
 * Return when one is left or marked. Up to 100 rows show at a time (the user types more to
 * see others). hint: shown in the empty line ("Find" for NULL). other: a button for
 * something that isn't in the list, or NULL. typed (cap bytes, or NULL): what was typed, for
 * `other`. Returns the item (0-based), PDA_CHOSE_NONE or PDA_CHOSE_OTHER. */
#define PDA_CHOSE_NONE  (-1)
#define PDA_CHOSE_OTHER (-2)
int pda_choose_find(const char *title, const char *hint, const char *const *items, int count,
                    const char *other, char *typed, int cap);
/* Revision 13. A whole number from min to max, typed or tapped on a keypad (its '-'
 * changes the sign when min < 0). *value is shown first and set on OK; a number out of
 * range is not taken (the range is shown). Returns 1 for OK, 0 for Cancel. */
int pda_prompt_number(const char *title, const char *label, int32_t *value, int32_t min,
                      int32_t max);
/* A progress box for long work the app does itself: open it, then call set as the work
 * goes (percent 0..100; message NULL keeps the line). Both return 1 while it goes on and
 * 0 once the user has tapped Cancel (or the app is being stopped: stop working and
 * return). close takes it away. Only one at a time. The work may be done in one go or a
 * step at a time from a timer: while the box is open the pen is its own, and the app gets
 * no pen events. */
int pda_progress_open(const char *title, const char *message);
int pda_progress_set(int percent, const char *message);
void pda_progress_close(void);
/* A one-line message along the bottom of the app area for `ms` milliseconds (0: 2000,
 * at most 10000), then PDA_EVT_REDRAW so the app paints that part again. A new one
 * replaces it. NULL takes it away now. */
void pda_status(const char *message, int ms);

/* ---- Short messages (revision 54) -------------------------------------------------------
 * A dark bar just above the bottom of the app area, over the app, for `ms` milliseconds (0:
 * 4000 with an action, 2500 without; at most 10000), with an action word at its right such
 * as "Undo" (NULL or "": none). Returns its id (> 0). Then PDA_EVT_TOAST: id = that, value =
 * 1 if the action was tapped, 0 if it went unused (its time, a tap beside the action, a new
 * one, a dialog), and PDA_EVT_REDRAW to paint under it. Taps elsewhere reach the app as usual;
 * the bar goes with the app. The usual way to delete: do it at once, keep what an undo needs,
 * and offer "Undo"; let it go at value 0. Keep the message short: "Note deleted". */
int pda_toast(const char *message, const char *action, int ms);

/* ---- Clipboard (revision 14) ------------------------------------------------------------ */

/* The text shared by every app's Cut, Copy and Paste (kept while apps change, lost when
 * the device restarts). set copies `len` bytes of `text` (-1: up to its '\0'; at most
 * 16383, longer is cut). get copies it into buf (always ended with '\0', cut to size)
 * and returns its whole length, so get(NULL, 0) asks how big it is. Fields need none of
 * this: their Edit menu and shortcut letters work by themselves. */
void pda_clipboard_set(const char *text, int len);
int pda_clipboard_get(char *buf, int size);

/* ---- Time ------------------------------------------------------------------------------ */

typedef struct {
    int16_t year;
    int8_t month; /* 1..12 */
    int8_t day;   /* 1..31 */
    int8_t hour, min, sec;
    int8_t wday; /* 0 = Sunday */
} pda_datetime_t;

/* Local wall-clock time (the user's time zone) as seconds since 1970-01-01 00:00. */
int64_t pda_time(void);
/* Milliseconds since boot (wraps after 49 days). */
uint32_t pda_millis(void);
void pda_datetime(int64_t t, pda_datetime_t *out);

/* ---- Files ----------------------------------------------------------------------------- */

/*
 * Each app has a private folder; names are plain file names inside it (letters, digits,
 * '.', '-', '_', up to 31 bytes; no folders). Writes replace the whole file safely: a
 * power cut leaves the old or the new contents, never a mix. The folder is deleted with
 * the app.
 */
#define PDA_FILE_NAME_MAX 31

int pda_file_read(const char *name, void *buf, int cap); /* bytes read */
int pda_file_size(const char *name);
int pda_file_write(const char *name, const void *data, int len);
int pda_file_remove(const char *name);
/* The index-th file (0-based, unspecified order): 1 and its name, or 0 past the end. */
int pda_file_list(int index, char *name, int cap);

/* ---- Memory (revision 4) ---------------------------------------------------------------
 * Working memory for native apps (Lua apps have their own). Blocks are zeroed and 8-byte
 * aligned; NULL when there is no room (a few MB are shared with the app's code). Every
 * block is released when the app stops. pda_realloc(NULL, n) is pda_malloc(n); on
 * failure it returns NULL and leaves the block as it was. pda_free(NULL) does nothing. */
void *pda_malloc(size_t size);
void *pda_realloc(void *p, size_t size);
void pda_free(void *p);

/* ---- System ---------------------------------------------------------------------------- */

void pda_log(const char *msg); /* to the debug log (USB serial / simulator console) */
/* Battery charge 0..100, or -1 if unknown. */
int pda_battery_percent(void);
/* A tone on the piezo (no-op where there is none), at most 2 seconds; for games and tools.
 * Silent if the user has sounds off or the volume at 0, or in Do Not Disturb unless the user
 * lets the app sound in it. */
void pda_beep(int hz, int ms);

/* ---- Scanned codes (revision 5) --------------------------------------------------------
 * An app whose manifest lists KINDs in "qr" (["recipe"], or ["*"] for any) is offered
 * ALMANAC: codes with OPEN=<its id> and such a KIND; after the user agrees it is started
 * and reads the code with these until it stops (docs/qr.md).
 * pda_qr_body: the code's body into out (cap bytes, NUL added, cut to fit); returns the
 * body's whole length, or -1 if the app was not opened with a code. With cap 0 nothing
 * is written (out may be NULL): just the length.
 * pda_qr_field: a header field ("KIND", "TITLE", or the app's own "X-..." keys),
 * unescaped; returns its whole length, or -1 if it is absent or there is no code. */
int pda_qr_body(char *out, int cap);
int pda_qr_field(const char *key, char *out, int cap);

/* ---- Location (revision 6) -------------------------------------------------------------
 * Where the device is, from the GPS module (docs/gps.md). The first call turns the module
 * on for this app (until it stops); a receiver needs from a few seconds to a minute,
 * under open sky, to find its first fix. Call it from a timer, once a second is enough.
 * Returns 1 and fills `out` with a current fix; 0 while it is still searching (out is
 * zeroed, but `sats` counts the satellites heard); PDA_E_NOENT if no GPS module is
 * plugged in. Whole numbers only, so every language reads it alike. */
enum {
    PDA_LOC_3D = 0x01,     /* 3D fix (else 2D) */
    PDA_LOC_ALT = 0x02,    /* alt_cm is known */
    PDA_LOC_COURSE = 0x04, /* course_cdeg is known (not while standing still) */
};
typedef struct {
    int32_t lat_e7;       /* degrees x 10^7, + north */
    int32_t lon_e7;       /* degrees x 10^7, + east */
    int32_t alt_cm;       /* above mean sea level */
    uint16_t speed_cms;   /* over ground, cm/s */
    uint16_t course_cdeg; /* true course, hundredths of a degree (0..35999) */
    uint16_t accuracy_dm; /* rough horizontal accuracy, decimetres (0: unknown) */
    uint8_t sats;         /* satellites used (searching: heard) */
    uint8_t flags;        /* PDA_LOC_* */
    uint32_t reserved;    /* 0 */
    int64_t time;         /* the fix's time, UTC seconds since 1970 */
} pda_location_t;
int pda_location(pda_location_t *out);

/* ---- Expansion modules (revision 7) ----------------------------------------------------
 * The module plugged into the expansion connector (docs/expansion.md), for apps that come
 * with a module or drive one's chips themselves (the Maker module, docs/maker.md).
 * Every call works on whatever module is in; check its vendor and product first.
 *
 * pda_module_info: 1 and `out` filled while a module is in and identified; 0 (out zeroed)
 * with none, or with one whose ID could not be read.
 * pda_module_data: the module-specific bytes of its ID EEPROM (bytes 66..251, laid out
 * by the module's maker: calibration, chip addresses...) into out; returns how many
 * (PDA_MODULE_DATA_SIZE at most), or PDA_E_NOENT without a module.
 * UART: pda_module_uart_open sets the speed (0: the module's own, from its ID; the
 * system opens it at that speed anyway when the module asks for a UART); write queues
 * bytes and returns how many were taken (fewer when the queue is full); read returns the
 * bytes that arrived (0: none). PDA_EVT_MODULE with PDA_MODULE_DATA says bytes are
 * waiting; it comes again only after a read has taken them all. When the app stops, the
 * speed goes back to the module's own.
 * pda_module_i2c: one transaction with a chip on the module, on the I2C bus it shares
 * with the device's own chips: writes tx[0..ntx) if ntx > 0, then reads rx[0..nrx) if
 * nrx > 0. Returns 0, PDA_E_IO when the chip does not answer, PDA_E_INVAL for an address
 * the device keeps for itself (its own chips, on Rev 0 0x34, 0x48 and 0x51; and 0x50, the
 * module's ID EEPROM: another device has others) or above
 * 0x7F.
 * All of them: PDA_E_NOENT without a module; the UART calls PDA_E_BUSY when the system
 * drives the module itself (the Meshtastic radio, the GPS module, the keyboard sled, the
 * fingerprint reader). A module that is powered only while its own app runs is powered
 * for this app by the first UART or I2C call, until the app stops (PDA_MODULE_READY
 * follows once it is on).
 * No SPI: the bus is shared with the memory card. */
enum {
    PDA_MODULE_READY = 1,   /* a module was identified and is powered */
    PDA_MODULE_REMOVED = 2, /* it was taken out */
    PDA_MODULE_INT = 3,     /* it pulled its interrupt line (EXP_INT) */
    PDA_MODULE_DATA = 4,    /* bytes arrived on its UART */
};
enum { /* pda_module_t.flags: what its ID asks for (the EEPROM's flag bits) */
       PDA_MODULE_F_UART = 0x01,
       PDA_MODULE_F_SPI = 0x02,
       PDA_MODULE_F_INT = 0x04,
       PDA_MODULE_F_OPEN = 0x08,      /* its app opens when it is plugged in */
       PDA_MODULE_F_APP_POWER = 0x10, /* powered only while its app runs */
};
#define PDA_MODULE_DATA_SIZE 186
typedef struct {
    uint16_t vendor;  /* 0x0001 = Almanac's own modules; 0xFFFF = experiments */
    uint16_t product; /* per vendor */
    uint8_t revision; /* hardware revision */
    uint8_t flags;    /* PDA_MODULE_F_* */
    uint16_t max_ma;  /* most current it draws from the switched 3.3 V */
    uint32_t baud;    /* its UART speed (0: no UART) */
    char app[17];     /* the app it opens: a built-in app's name or an installed app's id */
    char name[33];    /* product name shown to the user */
    uint8_t powered;  /* 1 while it is powered */
    uint8_t reserved; /* 0 */
} pda_module_t;
int pda_module_info(pda_module_t *out);
int pda_module_data(void *out, int cap);
int pda_module_uart_open(uint32_t baud);
int pda_module_uart_write(const void *data, int len);
int pda_module_uart_read(void *buf, int cap);
int pda_module_i2c(uint8_t addr, const void *tx, int ntx, void *rx, int nrx);

/* ---- Summaries (revision 20) ----------------------------------------------------------- */

/* Read-only summaries of the built-in apps' data, for apps such as a "today" screen. An
 * app still never opens another app's files: these calls read them and hand over only
 * what is described here. Each call reads when it is made (from the card, so it can take
 * a moment with very large files) and keeps nothing. Private records are left out unless
 * Security is set to show them. Times are local, as pda_time(). The calls that fill a list
 * return how many items they stored (at most max), or PDA_E_NOENT without a memory card. */
#define PDA_SUMMARY_TEXT 64

typedef struct {
    int64_t start;   /* local time; an untimed event: midnight of the day */
    int32_t minutes; /* how long; -1 for an untimed (all-day) event */
    uint8_t alarm;   /* 1 if it has an alarm */
    uint8_t reserved[3];
    char title[PDA_SUMMARY_TEXT];
} pda_agenda_item_t;
/* Date Book: the events and contacts' birthdays (untimed, "Ada Okafor turns 36") on `days`
 * days (1..31) from the day of local time `from`, a day after another; within a day,
 * birthdays first, then untimed events, then by start time. A repeating
 * event comes once for each day it happens on. */
int pda_agenda(int64_t from, int days, pda_agenda_item_t *out, int max);

typedef struct {
    int64_t due;      /* local midnight of the day it is due, or -1 for no date */
    uint8_t priority; /* 1 (highest) .. 5 */
    uint8_t reserved[3];
    char text[PDA_SUMMARY_TEXT]; /* its first line */
} pda_todo_item_t;
/* To Do List: unfinished items due on or before the day of `by` (late ones too) and, if
 * `undated`, those with no due date; by due date (undated last), then priority. */
int pda_todos(int64_t by, bool undated, pda_todo_item_t *out, int max);

typedef struct {
    int16_t mail;          /* unread messages in Mail's inboxes */
    int16_t texts;         /* unread text messages (Messages) */
    int16_t mesh;          /* mesh messages since Mesh was last opened */
    int16_t notifications; /* entries in the notification list */
} pda_unread_t;
void pda_unread(pda_unread_t *out);

#define PDA_WX_NONE (-32768) /* a value the weather service did not give */
enum {                       /* weather conditions */
       PDA_WX_UNKNOWN = 0,
       PDA_WX_CLEAR = 1,
       PDA_WX_PARTLY = 2, /* partly cloudy */
       PDA_WX_CLOUDY = 3,
       PDA_WX_FOG = 4,
       PDA_WX_DRIZZLE = 5,
       PDA_WX_RAIN = 6,
       PDA_WX_HEAVY_RAIN = 7,
       PDA_WX_SHOWERS = 8,
       PDA_WX_SLEET = 9,
       PDA_WX_SNOW = 10,
       PDA_WX_THUNDER = 11,
       PDA_WX_WIND = 12,
};
typedef struct {
    int64_t date;   /* local midnight */
    int16_t hi, lo; /* tenths of a degree C, or PDA_WX_NONE */
    int16_t pop;    /* chance of rain or snow, %, or PDA_WX_NONE */
    uint8_t cond;   /* PDA_WX_* */
    uint8_t reserved;
} pda_wx_day_t;
typedef struct {
    int64_t fetched;  /* local time Weather fetched it */
    char place[40];   /* "Oslo" */
    char text[40];    /* the service's words for now, or "" */
    int16_t temp;     /* now: tenths of a degree C, or PDA_WX_NONE */
    int16_t humidity; /* %, or PDA_WX_NONE */
    uint8_t cond;     /* PDA_WX_* */
    uint8_t night;    /* 1 after dark */
    uint8_t fahrenheit; /* 1 if the user has Weather show degrees F */
    uint8_t ndays;
    pda_wx_day_t days[7]; /* today first */
    uint8_t nalerts;      /* weather alerts in force */
    uint8_t severity;     /* the first one's: 1 minor, 2 moderate, 3 severe, 4 extreme */
    uint8_t reserved[2];
    char alert[48];       /* the most severe one's name, or "" */
} pda_forecast_t;
/* Weather's last forecast, as it was fetched (nothing is fetched here). 1 if there is
 * one, 0 if not (out zeroed). */
int pda_forecast(pda_forecast_t *out);

enum { /* pda_power_event_t.kind */
       PDA_PWR_START = 1,      /* a cold start: battery in, reset, new firmware */
       PDA_PWR_ON = 2,         /* turned on */
       PDA_PWR_ALARM = 3,      /* woken by an alarm */
       PDA_PWR_BACKGROUND = 4, /* woken for background work (mail, weather alerts) */
       PDA_PWR_OFF = 5,        /* turned off */
       PDA_PWR_PLUG = 6,       /* outside power came: USB or a charging pad */
       PDA_PWR_UNPLUG = 7,     /* ... and went */
       PDA_PWR_SAMPLE = 8,     /* a battery reading while on (every 30 minutes) */
};
typedef struct {
    int64_t time;    /* local */
    uint8_t kind;    /* PDA_PWR_* */
    int8_t percent;  /* battery, or -1 if unknown */
    uint16_t mv;     /* battery millivolts, or 0 */
    uint32_t reserved;
} pda_power_event_t;
/* The power history, oldest first: the newest `max` events (the system keeps at least the
 * last 1,024). Works without a card. */
int pda_power_history(pda_power_event_t *out, int max);

enum { /* pda_power_source() */
       PDA_POWER_USB = 0x01,
       PDA_POWER_PAD = 0x02,      /* a wireless charging pad */
       PDA_POWER_CHARGING = 0x04,
       PDA_POWER_FULL = 0x08,     /* charged, still on outside power */
       PDA_POWER_FAULT = 0x10,    /* on outside power but not charging (too hot or cold) */
};
unsigned pda_power_source(void); /* 0: on battery */

typedef struct {
    int32_t lat, lon; /* 1e-4 degrees, north and east positive */
    char city[40];    /* "New York" */
    char zone[40];    /* "America/New_York" */
} pda_place_t;
/* The home city (Settings > Date & Time). 1, or 0 when it has no position (UTC). */
int pda_home_place(pda_place_t *out);

/* ---- Styled text and finding (revision 22) --------------------------------------------- */

#define PDA_LONG_TEXT_MAX 32767 /* bytes of a text view's text */
#define PDA_QR_MAX        2953  /* bytes a QR code holds at most (low correction; medium
                                   2331, quartile 1663, high 1273) */

/* A styled text view's text (PDA_CTL_TEXTVIEW), copied onto the app heap (up to
 * PDA_LONG_TEXT_MAX bytes; NULL clears it); it goes back to its top. Draw it again
 * after. PDA_E_NOMEM if the heap is full. Revision 23: a QR code's text (PDA_CTL_QR;
 * the code is made at once, ~4 KB on the app heap). */
int pda_ctl_set_long_text(uint16_t id, const char *text);
/* Link n's target (what is between the brackets after its text) into buf, NUL-ended
 * (cut to cap - 1 bytes). Returns its length, or PDA_E_INVAL if there is no link n. */
int pda_ctl_get_link(uint16_t id, int n, char *buf, int cap);
/* Finds text (case ignored, up to 63 bytes) in a text view or a field (any field: a
 * found field selects the text) and scrolls it into view, highlighted; draws it. dir 0:
 * the match already shown if it still matches, else the next one; 1: the next (round to
 * the first); -1: the one before. Returns its number (1..) and the number of matches in
 * *count (may be NULL); 0 if none (an empty text takes the highlight away);
 * PDA_E_INVAL if id is neither. */
int pda_ctl_find(uint16_t id, const char *text, int dir, int *count);
/* The system's find bar for a text view or field: a strip across the bottom of the app
 * area (a field, the matches' count, previous / next, Done), open until Done or a tap
 * above it; Return goes to the next match. It offers what was looked for last. Returns
 * the number of the match shown when it closed (0: none); PDA_E_INVAL for another
 * control. A text view's highlight goes with the bar; a field keeps the selection. */
int pda_find_bar(uint16_t id);

/* Revision 24. Pictures. `name` is a file in the app's folder (as pda_file_*), or "pkg:"
 * and a path in the app's own package ("pkg:images/map.png"). pda_ctl_set_picture loads
 * one into a picture view (PDA_CTL_PICTURE), fitted, about 400 KB of the app heap at most;
 * NULL or "" empties it; draw it again after. PDA_E_NOENT if it cannot be read,
 * PDA_E_FORMAT if it is not a PNG or baseline JPEG (or an interlaced PNG, or over 8192
 * pixels a side), PDA_E_NOMEM; the view then says why. pda_picture_size gives a picture's
 * size without loading it. */
int pda_ctl_set_picture(uint16_t id, const char *name);
int pda_picture_size(const char *name, int *w, int *h);

/* Revision 25. A field's hint: small text shown while the field is empty ("Search mail",
 * "Name"), never part of its text (copied, up to 63 bytes; NULL or "" takes it away). */
int pda_ctl_set_hint(uint16_t id, const char *hint);

/* Revision 34. Word suggestions and spelling correction in a field (Settings > Words): on
 * (true, the default) or off for this field. Turn them off where words are not words:
 * names, user and host names, addresses, codes. Password and number fields never have
 * them. */
int pda_ctl_set_words(uint16_t id, bool on);

/* Revision 26. A countdown (PDA_CTL_COUNTDOWN) started (true) or stopped where it is;
 * get_running returns 1 or 0 (or a negative PDA_E_*). */
int pda_ctl_set_running(uint16_t id, bool run);
int pda_ctl_get_running(uint16_t id);
/* Revision 26. The duration picker: hours, minutes and (with_seconds) seconds on wheels,
 * quick choices from 1 minute to 2 hours. *seconds is shown first and set on OK (0 ..
 * PDA_DURATION_MAX). Returns 1 for OK, 0 for Cancel. */
int pda_prompt_duration(const char *title, int32_t *seconds, bool with_seconds);

/* Revision 27. Puts a control on a side of a split (0 the list, 1 the details; -1 takes
 * it off) at x, y from the side's top-left corner. Its width and height as made, cut to
 * the side whenever the side is narrower or shorter, so design a side for the narrowest
 * it gets (the whole split one at a time, 120 pixels or more side by side: ask
 * pda_ctl_get_side). Shown only while its side is. No splits in splits. */
int pda_ctl_set_side(uint16_t id, uint16_t split, int side, int x, int y);
/* Revision 27. A side's size now (below the Back bar when one at a time). */
int pda_ctl_get_side(uint16_t split, int side, int *w, int *h);

/* Revision 28: keyboard focus. With a keyboard (Bluetooth or the keyboard sled), Tab and
 * Shift+Tab move a focus through the controls that take one, in the order they were
 * added: buttons, push buttons, check boxes, popups, selectors, fields that can be
 * typed in, lists, tables, tab rows (not toolbars or path bars), sliders, steppers and
 * month calendars; hidden and disabled ones are passed over. A dotted ring shows it once
 * a key was used, until the pen is. Enter or Space works the control as a tap (a list's
 * or table's chosen row is sent; a month's chosen day); Up and Down choose a list's or
 * table's row without sending it, Left and Right change a tab row's tab (sent), a
 * slider's or stepper's value (sent), and a month's day (Up and Down: a week). A field
 * reached takes the typing too. Tab is never sent to the app as a character (a field
 * cannot hold one). pda_ctl_focus(id) moves the focus there (a field also takes the
 * typing); pda_ctl_get_focus returns the control with the focus, or 0. */
int pda_ctl_get_focus(void);

/* Revision 23. The symbol picker: a grid of the characters that are hard to write (ASCII's
 * punctuation and symbols, ! to ~). Returns the one tapped, or 0 if cancelled; the app
 * types it where it likes. (Every field also has it in the system's Edit menu.) */
int pda_pick_symbol(void);

/* ---- Cryptography (revision 21) -------------------------------------------------------- */
/*
 * For apps that keep secrets: derive a key from a password with PBKDF2, then seal records
 * with AES-256-GCM, which both hides them and detects any change. The system's own code,
 * the same on the device and in the simulator, so a file sealed in one opens in the other.
 *
 * Typical use: keep a random 16-byte salt and the iteration count beside the data; key =
 * PBKDF2(password, salt, iterations, 32); for each save a fresh random 12-byte IV (never
 * reuse an IV with the same key), seal, and store IV + ciphertext + tag. Opening with the
 * wrong password gives PDA_E_AUTH, so no separate password check is needed.
 *
 * PBKDF2 runs on the CPU and blocks the app: each iteration is two SHA-256 blocks.
 * Measure on the device before choosing a count (and show pda_status() meanwhile).
 * Lengths are bytes: a hash or MAC is 32, a key 32, an IV 12 and a tag 16. In and out
 * of the GCM calls may be the same buffer.
 */
#define PDA_PBKDF2_MAX_ITERATIONS 2000000
#define PDA_RANDOM_MAX 4096

/* Random bytes for keys, salts and IVs (a DRBG reseeded from the hardware's random source
 * on every call). 0, or PDA_E_INVAL for len over PDA_RANDOM_MAX. */
int pda_random_bytes(void *out, size_t len);
/* Revision 64: 32 bytes that are the same each time this app asks on this device, and
 * different for every other app and device: a key for what should not be read off the card
 * (a token, a saved password), with nothing to type. Made from a secret in the device's
 * internal memory, which is never on the card or in its backups: on another device, or after
 * the internal memory was erased, what was sealed with it does not open (PDA_E_AUTH), so
 * keep only what can be had again. It does not keep out somebody who holds the device
 * itself: add a password of the user's (pda_pbkdf2_sha256) for that. An app is known by its
 * package's id. 0, PDA_E_INVAL (out NULL), PDA_E_DENIED (no app runs) or PDA_E_IO. */
int pda_app_key(uint8_t *out);
/* SHA-256 and HMAC-SHA-256: 0 (out gets 32 bytes) or PDA_E_INVAL. */
int pda_sha256(const void *data, size_t len, uint8_t *out);
int pda_hmac_sha256(const void *key, size_t klen, const void *data, size_t len,
                    uint8_t *out);
/* PBKDF2-HMAC-SHA-256 (RFC 8018): 1..PDA_PBKDF2_MAX_ITERATIONS iterations, 1..1024 bytes
 * out. 0 or PDA_E_INVAL. */
int pda_pbkdf2_sha256(const void *password, size_t plen, const void *salt, size_t slen,
                      uint32_t iterations, uint8_t *out, size_t outlen);
/* AES-256-GCM with a 12-byte IV and a 16-byte tag; aad (may be NULL) is checked but not
 * hidden. seal: 0 or PDA_E_INVAL. open: 0; PDA_E_AUTH (out cleared) when the tag does not
 * match; PDA_E_INVAL. */
int pda_aes_gcm_seal(const uint8_t *key, const uint8_t *iv, const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out, uint8_t *tag);
int pda_aes_gcm_open(const uint8_t *key, const uint8_t *iv, const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out,
                     const uint8_t *tag);
/* Clears memory in a way the compiler keeps (keys, passwords after use). */
void pda_wipe(void *p, size_t len);

/* ---- Network (revision 29) -------------------------------------------------------------
 * Web requests and connections for card apps, over Wi-Fi (docs/network.md, the guide's
 * "Network" chapter). An app may use them only if its manifest says "net": true, and the
 * first time it does, the user is asked whether it may; the answer is kept, and can be
 * changed later in the launcher (hold the icon, Info). Without either, the calls return
 * PDA_E_DENIED. Every call returns at once; what happens comes later as PDA_EVT_NET (Lua:
 * the `fetched` and `net` callbacks). When the app stops, everything it opened is closed.
 * At most PDA_NET_MAX requests and connections at once (PDA_E_LIMIT); the device has
 * fewer real connections than that, so some may wait their turn.
 *
 * Requests: pda_http_request starts one and returns its id (>= 1). PDA_EVT_NET with
 * PDA_NET_DONE and the same id follows: value = the HTTP status (200, 404...), or a
 * PDA_NET_E_* error. Then read the answer with pda_http_answer, pda_http_body,
 * pda_http_header and pda_http_url, and free it with pda_http_close (which also cancels
 * a request still running). Addresses are http:// or https://, with a port if needed;
 * https:// certificates must be from a trusted authority. The system sends its own
 * User-Agent, Accept: * / *, Accept-Encoding: gzip (and unpacks the answer unless
 * PDA_HTTP_F_RAW), Content-Length, Connection and Host; the app's headers replace the
 * first three. Redirects are followed (5 at most) unless PDA_HTTP_F_NO_REDIRECT; the
 * app's headers go only to the host first asked, and a 303, or a 301/302 after a POST,
 * becomes a GET without the body. Cookies: each app has its own; those with an expiry
 * are kept in its data folder (".cookies") between runs; PDA_HTTP_F_NO_COOKIES leaves
 * them out of one request, pda_http_clear_cookies forgets them all.
 *
 * Connections: pda_net_open connects to host:port, with TLS when PDA_NET_F_TLS. Then
 * PDA_EVT_NET with PDA_NET_OPEN (value 0 or a PDA_NET_E_* error), PDA_NET_DATA when
 * bytes arrive (pda_net_read them; it comes again only after a read has taken them all),
 * PDA_NET_SENT when a short pda_net_write may go on, and PDA_NET_CLOSED (value 0 or an
 * error) once the far end has closed; read what is left, then pda_net_close.
 * PDA_NET_F_TOFU (with TLS; Gemini and other services that sign their own certificates):
 * a certificate not from a trusted authority is accepted the first time and remembered
 * for host:port; a different one later fails with PDA_NET_E_CERT_CHANGED until
 * pda_net_forget_cert(host, port) (ask the user first: it can mean someone is in the
 * way). */
#define PDA_NET_MAX           4
#define PDA_URL_MAX           1024 /* addresses, with the terminating 0 */
#define PDA_HTTP_BODY_DEFAULT (256 * 1024)
#define PDA_HTTP_BODY_MAX     (1024 * 1024)
#define PDA_HTTP_SEND_MAX     (256 * 1024) /* a request's body */
#define PDA_HTTP_HEADERS_MAX  2048         /* a request's extra headers */

enum { /* PDA_EVT_NET's key */
       PDA_NET_DONE = 1,   /* a request finished */
       PDA_NET_OPEN = 2,   /* a connection is open (or failed) */
       PDA_NET_DATA = 3,   /* bytes arrived on it */
       PDA_NET_SENT = 4,   /* there is room to write again */
       PDA_NET_CLOSED = 5, /* the far end closed it, or it broke */
       PDA_NET_PROGRESS = 6, /* revision 53: a download moved on; value: its percent (0-100),
                                or -1 when the server gave no size (pda_http_progress) */
};
enum { /* PDA_EVT_NET's value when something failed */
       PDA_NET_E_OFFLINE = -100,   /* Wi-Fi is off or not connected */
       PDA_NET_E_DNS = -101,       /* the host name was not found */
       PDA_NET_E_CONNECT = -102,   /* refused or unreachable */
       PDA_NET_E_TIMEOUT = -103,   /* no answer for 30 seconds */
       PDA_NET_E_TLS = -104,       /* the secure connection failed */
       PDA_NET_E_CERT = -105,      /* the certificate is not from a trusted authority */
       PDA_NET_E_CERT_NAME = -106, /* ... is for another name */
       PDA_NET_E_CERT_DATE = -107, /* ... has expired or is not valid yet (or the clock is
                                      wrong) */
       PDA_NET_E_CERT_CHANGED = -108, /* PDA_NET_F_TOFU: not the certificate seen before */
       PDA_NET_E_CLOSED = -109,       /* the connection broke */
       PDA_NET_E_PROTOCOL = -110,     /* not an HTTP answer, or a damaged gzip body */
       PDA_NET_E_TOO_BIG = -111,      /* the body is over max_bytes */
       PDA_NET_E_REDIRECTS = -112,    /* more than 5 redirects */
       PDA_NET_E_NOMEM = -113,        /* no memory left for the answer */
};
enum { /* pda_http_request_t.flags */
       PDA_HTTP_F_NO_REDIRECT = 0x1, /* a 3xx is the answer (Location in its headers) */
       PDA_HTTP_F_NO_COOKIES = 0x2,  /* cookies neither sent nor kept */
       PDA_HTTP_F_RAW = 0x4,         /* a gzip body is left as it came */
};
enum { /* pda_net_open's flags */
       PDA_NET_F_TLS = 0x1,
       PDA_NET_F_TOFU = 0x2,
};

typedef struct {
    const char *url;     /* http:// or https:// */
    const char *method;  /* NULL: "GET"; "POST", "PUT", "PATCH", "DELETE", "HEAD",
                            "PROPFIND"...: capital letters, at most 15 */
    const char *headers; /* NULL, or "Name: value" lines, '\n' (or "\r\n") between; no
                            Host, Content-Length, Connection or Transfer-Encoding */
    const void *body;    /* sent with Content-Length (copied; up to PDA_HTTP_SEND_MAX) */
    int32_t body_len;
    int32_t max_bytes; /* the largest body taken: 0 = PDA_HTTP_BODY_DEFAULT; at most
                          PDA_HTTP_BODY_MAX */
    uint32_t flags;    /* PDA_HTTP_F_* */
} pda_http_request_t;

typedef struct {
    int16_t status;    /* 200, 404...; 0 if it failed */
    int16_t error;     /* 0 or a PDA_NET_E_* */
    int32_t length;    /* the body's bytes (after unpacking) */
    char type[64];     /* Content-Type, "" if none */
} pda_http_answer_t;

/* The id (>= 1), or PDA_E_INVAL (a bad address, method or header), PDA_E_LIMIT,
 * PDA_E_NOMEM, PDA_E_DENIED. */
int pda_http_request(const pda_http_request_t *req);
/* 0 and out filled once PDA_NET_DONE has come; PDA_E_BUSY before; PDA_E_INVAL for an id
 * that is not a request. */
int pda_http_answer(int id, pda_http_answer_t *out);
/* Copies body bytes from `offset` into buf; returns how many (0 past the end). */
int pda_http_body(int id, int32_t offset, void *buf, int cap);
/* A header of the answer (name in any case; several of one name joined with ", ") into
 * out; its length, or PDA_E_NOENT. */
int pda_http_header(int id, const char *name, char *out, int cap);
/* The address the answer came from, after redirects; its length. */
int pda_http_url(int id, char *out, int cap);
void pda_http_close(int id);
void pda_http_clear_cookies(void);

/* The id (>= 1), or PDA_E_INVAL, PDA_E_LIMIT, PDA_E_DENIED. */
int pda_net_open(const char *host, uint16_t port, uint32_t flags);
/* How many bytes were taken (fewer when the send buffer is full: wait for PDA_NET_SENT),
 * or PDA_E_INVAL / PDA_NET_E_CLOSED. */
int pda_net_write(int id, const void *data, int len);
/* Bytes that arrived (0: none yet), or PDA_NET_E_CLOSED once closed and empty. */
int pda_net_read(int id, void *buf, int cap);
void pda_net_close(int id);
/* Forgets the certificate kept for host:port (PDA_NET_F_TOFU). 0 or PDA_E_NOENT. */
int pda_net_forget_cert(const char *host, uint16_t port);

/* ---- Documents for other apps (revision 30) ---------------------------------------------
 * An app's files are its own (pda_file_*); this saves a copy where another app looks for
 * it. A new file only: nothing of the user's is ever replaced. */
typedef enum {
    PDA_DOC_BOOK = 1,  /* the card's PDA/books/, where Reader finds it (ext ".md" or ".txt") */
    PDA_DOC_MAP = 2,   /* PDA/maps/: map files made on a computer (revision 32; read only) */
    PDA_DOC_TRACK = 3, /* PDA/tracks/: the GPS app's GPX tracks (revision 32; read only) */
    PDA_DOC_MUSIC = 4, /* PDA/music/: the user's music (revision 53): ".mp3", ".opus", ".ogg",
                          ".wav"; names may have up to three folders ("Artist/Album/01.mp3") */
    PDA_DOC_PODCAST = 5, /* PDA/podcasts/ (revision 53): episodes, by show ("Show/ep1.mp3");
                            written by pda_http_download, removed by pda_doc_remove */
    PDA_DOC_AUDIOBOOK = 6, /* PDA/audiobooks/ (revision 74): a folder a book, its files the
                              chapters ("Book/01 Chapter.mp3"); read only. Places kept as for
                              podcasts (pda_media_saved_position) */
} pda_doc_kind_t;
#define PDA_DOC_MAX       (1024 * 1024) /* bytes of one document */
#define PDA_DOC_TITLE_MAX 63            /* bytes of the file name made from the title */
/* Saves `len` bytes as a new file of that kind, named from `title` (a page's title, say):
 * characters a file name cannot hold become '-', and it is cut to PDA_DOC_TITLE_MAX bytes;
 * if the name is taken, " 2", " 3"... is added. The file name used goes into `saved`
 * (may be NULL). Returns 0, or PDA_E_INVAL (kind, extension, size), PDA_E_NOENT (no card),
 * PDA_E_NOSPC, PDA_E_EXIST (99 taken), PDA_E_IO. */
int pda_save_document(int kind, const char *title, const char *ext, const void *data, int len,
                      char *saved, int cap);

/* ---- The built-in apps' records (revision 31) ---------------------------------------------
 * For apps that sync Date Book, Address and To Do with a server or another program (and, from
 * revision 63, budget apps that read Expenses): list,
 * read, write and delete whole records, found by their stable ID (the iCalendar or vCard
 * UID, the to-do's "id"). Each record is in its file's own format:
 *   PDA_REC_EVENT    an iCalendar object: BEGIN:VCALENDAR, the VTIMEZONE it uses, the
 *                    VEVENT and the moved dates of its series (RECURRENCE-ID, same UID)
 *   PDA_REC_CONTACT  one vCard (2.1, 3.0 or 4.0; new ones are written as 3.0)
 *   PDA_REC_TODO     one to-do as a JSON object, as in todo.json:
 *                    {"id": "...", "text": "...", "done": false, "priority": 1,
 *                     "due": "2026-12-24", "private": true, "changed": "...Z"}
 *   PDA_REC_EXPENSE  (revision 63) one expense as a line of expenses.csv, without its line
 *                    end, in the columns id,date,category,amount,payment,vendor,note:
 *                    3f9a0c21d4e8b765,2026-11-19,Meals,12.50,Card,Corner Cafe,Lunch
 *                    (CSV quoting; a negative amount is a refund). To add one, leave the ID
 *                    out (or the field empty): it gets one. Expenses have no change times
 *                    (`changed` 0) and are never private; a deleted one goes to no Trash.
 * The app's manifest needs "records": true, and the user is asked once ("Let ... read and
 * change your calendar, contacts, to-dos and expenses?"; the answer can be changed in the app's
 * Info); without it every call returns PDA_E_DENIED. Private records are listed, but
 * while private records are hidden or masked (Security) their contents can't be read,
 * changed or deleted (PDA_E_DENIED; PDA_REC_F_LOCKED in the list): a sync app should leave
 * them alone. Changes are saved at once; the apps see them when they next open. */
typedef enum {
    PDA_REC_EVENT = 1,
    PDA_REC_CONTACT = 2,
    PDA_REC_TODO = 3,
    PDA_REC_EXPENSE = 4, /* revision 63 */
} pda_rec_kind_t;
#define PDA_REC_ID_MAX   64           /* bytes of an ID with its terminator */
#define PDA_REC_TEXT_MAX (128 * 1024) /* records longer than this have no `sum` */
enum {
    PDA_REC_F_PRIVATE = 0x1, /* marked private */
    PDA_REC_F_LOCKED = 0x2,  /* private while private records are hidden: no access */
    PDA_REC_F_BIG = 0x4,     /* over PDA_REC_TEXT_MAX: `sum` is 0 */
};
typedef struct {
    char id[PDA_REC_ID_MAX];
    int64_t changed; /* when it was last changed (UTC seconds): vCard REV, iCalendar
                        LAST-MODIFIED, the to-do's "changed"; 0 = not known */
    uint32_t sum;    /* a checksum of its text (as pda_record_get gives it): it changes
                        when the record changes, wherever it was changed */
    uint32_t flags;  /* PDA_REC_F_* */
} pda_rec_info_t;
/* Every record of a kind, in the file's order: how many there are (only the first `max`
 * are filled; out may be NULL to count). Or PDA_E_INVAL, PDA_E_DENIED, PDA_E_NOENT (no
 * card), PDA_E_FORMAT (the file can't be read; the app shows it read-only too). */
int pda_records(int kind, pda_rec_info_t *out, int max);
/* The record with this ID: its length (out gets it with a terminator), or PDA_E_NOENT
 * (none), PDA_E_LIMIT (cap is too small: the length + 1 is needed), PDA_E_DENIED. */
int pda_record_get(int kind, const char *id, char *out, int cap);
/* Adds a record, or replaces the one with the same ID (taken from the text; a record
 * without one gets a new ID). The ID used goes into `id_out` (may be NULL; cap at least
 * PDA_REC_ID_MAX). 0, or PDA_E_INVAL (not one record of that kind), PDA_E_DENIED,
 * PDA_E_FORMAT, PDA_E_LIMIT (the list is full), PDA_E_NOENT, PDA_E_NOSPC, PDA_E_IO. */
int pda_record_put(int kind, const char *text, int len, char *id_out, int cap);
/* Deletes the record with this ID (an event with its moved dates). 0, or PDA_E_NOENT,
 * PDA_E_DENIED, PDA_E_FORMAT, PDA_E_IO. */
int pda_record_delete(int kind, const char *id);
/* Revision 63: the texts of the records from number `first` on, in pda_records' order, into
 * out, each ended by a '\0' (a locked one, or one too big for PDA_REC_TEXT_MAX, as an empty
 * text): how many were written, 0 past the end, or PDA_E_LIMIT if not even the first fits.
 * For reading many records at once (a budget reading every expense) without the file being
 * read again for each; call again from first + the number written. */
int pda_records_read(int kind, int first, char *out, int cap);

/* ---- Reading the card's documents, files in parts (revision 32) ---------------------------
 * Read only: the files of a kind's folder (not its subfolders or hidden files), for apps
 * that show what the user or another app keeps there, such as maps and GPS tracks. Tracks
 * are where the user has been: the manifest needs "tracks": true, and the user is asked
 * once (PDA_E_DENIED without it; the app's Info changes the answer). Big files are read
 * a part at a time. */
/* The index-th file of the kind (from 0): 1 with its name in `name`, 0 past the end (or
 * no folder), PDA_E_INVAL, PDA_E_NOENT (no card), PDA_E_DENIED, PDA_E_IO. */
int pda_doc_list(int kind, int index, char *name, int cap);
/* Its size in bytes, or PDA_E_NOENT, PDA_E_INVAL (kind, name), PDA_E_DENIED. */
int pda_doc_size(int kind, const char *name);
/* Up to `cap` bytes from `offset`: the bytes read (0 at or past the end), or as
 * pda_doc_size. */
int pda_doc_read(int kind, const char *name, uint32_t offset, void *buf, int cap);
/* The same for one of the app's own files (as pda_file_read). */
int pda_file_read_at(const char *name, uint32_t offset, void *buf, int cap);

/* ---- Languages (revision 33) --------------------------------------------------------------
 * All text is UTF-8. The user keeps up to four languages in order in Settings > Language,
 * as BCP 47 tags ("de-CH", "es-419"); an app lists the ones its own text comes in in its
 * manifest, its default first: "languages": ["en", "de"] (without the key: English only),
 * and may give its name in others: "names": {"de": "Bibel"}. The system picks the app's
 * language when the app starts: the user's first language the app has, also as a shorter
 * form ("de-CH" -> "de") or a regional one of the app's (a user's "pt" takes "pt-BR"),
 * else the app's default. The app's text can come from string files in its package,
 * lang/<tag>.txt, one per language listed (UTF-8, up to 32 KB):
 *     # comment
 *     greeting = Hello, {1}!
 *     items.one = {1} item
 *     items.other = {1} items
 * Spaces around '=' and at the end are dropped; \n \t \\ \{ are escapes. */
#define PDA_LANG_TAG_MAX 12 /* characters in a tag */
/* The user's i-th language (from 0) into buf: its length, or 0 past the end of the list
 * (there is always a first). */
int pda_language(int i, char *buf, int len);
/* The language this app shows (one of its manifest's "languages") into buf: its length. */
int pda_app_language(char *buf, int len);
/* key's text in the app's language from its string files, falling back to its default
 * language's file and then to key itself, into buf (NUL-ended, never cut inside a
 * character). {1}..{9} are replaced by args (NULL-ended; may be NULL). If args[0] is a
 * whole number, "key.one", "key.few"... is looked up first, as the language's plural rules
 * say (CLDR), then "key.other". Returns the length written. */
int pda_tr(const char *key, char *buf, int len, const char *const *args);

/* ---- Big files (revision 36) --------------------------------------------------------------
 * For files too big to hold in memory at once, such as a book converted on the device:
 * written a part at a time. These are not power-safe like pda_file_write: write to a
 * working name, then pda_file_rename it into place when it is complete. */
/* Adds data at the end of the file, making it if missing: 0, or PDA_E_INVAL, PDA_E_IO
 * (also when the card is full), PDA_E_NOENT (no card). */
int pda_file_append(const char *name, const void *data, int len);
/* Writes over the file from `offset` (at most its size: no gaps), growing it if the data
 * runs past its end: 0, or PDA_E_NOENT (no such file), PDA_E_INVAL, PDA_E_IO. */
int pda_file_write_at(const char *name, uint32_t offset, const void *data, int len);
/* Renames one of the app's files, replacing `to` if it is there: 0, or PDA_E_NOENT,
 * PDA_E_INVAL, PDA_E_IO. */
int pda_file_rename(const char *from, const char *to);

/* ---- What this device can do (revision 37) -------------------------------------------------
 * Devices differ: one has a GPS receiver built in, another gets it from an expansion module,
 * a third has none. An app asks for the feature, not for the module: the calls that use it
 * (pda_location...) work the same either way. With both there, the module is used unless the
 * user chose the built-in part in Settings.
 *
 * pda_feature: PDA_HERE_NO (0), PDA_HERE_BUILTIN or PDA_HERE_MODULE; 0 for a number this
 * system does not know. PDA_EVT_FEATURE comes when the answer changes.
 * An app that cannot work without one says so in its manifest, and may name those it only
 * makes use of: "uses": {"location": "needed", "camera": "optional"}. The system tells the
 * user what is missing when the app opens; the app runs all the same. */
enum {
    PDA_FEAT_WIFI = 1,         /* "wifi" */
    PDA_FEAT_BLUETOOTH = 2,    /* "bluetooth" */
    PDA_FEAT_NFC = 3,          /* "nfc" */
    PDA_FEAT_REMOTE = 4,       /* "remote": infrared remote control, learning and sending */
    PDA_FEAT_IRBEAM = 5,       /* "irbeam": beaming over infrared */
    PDA_FEAT_LOCATION = 6,     /* "location": GPS */
    PDA_FEAT_CAMERA = 7,       /* "camera" */
    PDA_FEAT_MICROPHONE = 8,   /* "microphone" */
    PDA_FEAT_SPEAKER = 9,      /* "speaker": plays recordings (not the beeper) */
    PDA_FEAT_MESH = 10,        /* "mesh": a Meshtastic radio */
    PDA_FEAT_CELLULAR = 11,    /* "cellular": text messages */
    PDA_FEAT_CLIMATE = 12,     /* "climate": temperature, humidity... */
    PDA_FEAT_THERMAL = 13,     /* "thermal": a thermal camera */
    PDA_FEAT_FINGERPRINT = 14, /* "fingerprint" */
    PDA_FEAT_KEYBOARD = 15,    /* "keyboard": keys to type on (not a Bluetooth keyboard) */
    PDA_FEAT_SERIAL = 16,      /* "serial": a serial port for the user's own things */
    PDA_FEAT_COLOR = 17,       /* "color": a screen that can show colors */
    PDA_FEAT_TOUCH = 18,       /* "touch" */
    PDA_FEAT_LIGHT = 19,       /* "light": a screen light */
    PDA_FEAT_CARD = 20,        /* "card": a memory card slot (a card may be out) */
    PDA_FEAT_MODULES = 21,     /* "modules": the expansion connector */
    PDA_FEAT_SOUND = 22,       /* "sound": alert sounds, a buzzer or the speaker (revision 38) */
    PDA_FEAT_VIBRATE = 23,     /* "vibrate": a vibration motor (revision 38) */
    PDA_FEAT_RADIO = 24,       /* "radio": an FM / AM radio receiver (revision 69) */
    PDA_FEAT_COUNT             /* grows with the list */
};
enum { PDA_HERE_NO = 0, PDA_HERE_BUILTIN = 1, PDA_HERE_MODULE = 2 };
int pda_feature(int feature);

/* ---- Sounds (revision 38) -----------------------------------------------------------------
 * The system's own sounds, so that a message means the same in every app. Each one is
 * heard, felt, both or neither, as the user chose in Settings > Sounds; the app need not ask.
 * In Do Not Disturb (the switch, or its schedule, once quiet hours) each app's sounds are
 * silent, vibration only or heard, as the user chose for the app; with the volume at 0 they
 * vibrate only. Keep PDA_SOUND_ALARM for what the user asked to be told of. It repeats for a
 * minute and a half, or until the user taps or presses anything, the app plays
 * PDA_SOUND_NONE, or the app stops.
 * Returns PDA_OK (also when the user's choice keeps it silent) or PDA_E_INVAL. */
enum {
    PDA_SOUND_NONE = 0, /* silence */
    PDA_SOUND_KEY = 1,  /* a tick, if the user wants ticks */
    PDA_SOUND_MESSAGE = 2,
    PDA_SOUND_ALARM = 3,
};
int pda_sound(int sound);

/* ---- Revision 39 (2026-12-13) --------------------------------------------------------------- */

/* While `on`, Auto-off leaves the device on: for an app the user watches or hears without
 * touching it, such as a metronome. It uses the battery up in a day or two instead of weeks,
 * so turn it off again as soon as the work is done. The power button still turns the device
 * off, and at 5 % of battery Auto-off no longer waits. It ends when the app stops. */
void pda_stay_awake(int on);

/* The microphone, built in or a module's (pda_feature(PDA_FEAT_MICROPHONE)). The app's
 * manifest needs "mic": true, and the user is asked the first time.
 *
 * pda_mic_open turns it on: PDA_OK, PDA_E_DENIED, PDA_E_NOENT (no microphone) or
 * PDA_E_NOMEM (it takes about 40 KB of the app's memory while open). PDA_EVT_MIC then comes
 * about 16 times a second with the number of samples waiting. pda_mic_read takes up to max
 * of them: signed, 16 bits, one channel, PDA_MIC_RATE a second; it returns how many, or
 * PDA_E_NOENT when it is not open. Only the last half second is kept, and a moment lost on
 * the way from a module is left out. PDA_EVT_MIC with a negative value: it stopped (the
 * module was taken out); it is closed then. It also closes when the app stops.
 * pda_mic_level: the loudest of the last moment, 0..100. */
#define PDA_MIC_RATE 16000
int pda_mic_open(void);
void pda_mic_close(void);
int pda_mic_read(int16_t *out, int max);
int pda_mic_level(void);

/* ---- Revision 40 (2026-12-13) --------------------------------------------------------------- */

/* Times and dates as the user likes them (Settings > Date and Time). pda_format_time writes
 * the local time t (as pda_time()) and returns the text's length, or PDA_E_INVAL for an
 * unknown `what` or a year outside 1 to 9999; PDA_FMT_MAX bytes hold any of them. For a time of day alone, t is its seconds
 * after midnight. A new `what` may be added, and so may a new order of dates. */
#define PDA_FMT_MAX 32
enum {
    PDA_FMT_TIME = 0,      /* "4:05 pm", "16:05" */
    PDA_FMT_TIME_TIGHT = 1, /* narrow columns: "4:05", "16:05" */
    PDA_FMT_HOUR = 2,      /* "4 pm", "16:00" */
    PDA_FMT_DATE = 3,      /* "12/13/26", "13/12/26", "13.12.26", "2026-12-13" */
    PDA_FMT_DATE_WDAY = 4, /* "Sun 12/13/26" */
    PDA_FMT_DATE_LONG = 5, /* "Dec 13, 2026", "13 Dec 2026" */
    PDA_FMT_MONTH_DAY = 6, /* "Dec 13", "13 Dec" */
};
int pda_format_time(char *buf, int len, int what, int64_t t);

/* The choices themselves, for an app that writes its own (full month names, a calendar).
 * PDA_E_INVAL for an unknown `which`. */
enum {
    PDA_TS_24H = 0,        /* 1: a 24-hour clock */
    PDA_TS_ORDER = 1,      /* PDA_ORDER_* */
    PDA_TS_WEEK_START = 2, /* the week's first day, 0 = Sunday */
};
enum {
    PDA_ORDER_MDY = 0, /* 12/13/26: the month first, also in words */
    PDA_ORDER_DMY = 1, /* 13/12/26; the day first in words, as in the two below */
    PDA_ORDER_DOTS = 2, /* 13.12.26 */
    PDA_ORDER_ISO = 3, /* 2026-12-13 */
};
int pda_time_style(int which);

/* ---- Revision 41 (2026-12-14) --------------------------------------------------------------- */

/* The Find button looks in the files the manifest names, "find": ["*.md", "log.csv"] (up to
 * four, '*' for any characters; text files in the app's own folder), without starting the app.
 * A line with the text is a match; a Markdown file (.md) is found once. When the user taps one,
 * the app starts and pda_find_target says which: call it in start(). Returns 1, or 0 when the app
 * was opened any other way. The same answer until the app stops. */
typedef struct {
    char file[32];   /* the app's file */
    char text[32];   /* what the user looked for */
    uint32_t offset; /* where it was found in the file, in bytes */
} pda_find_target_t;
int pda_find_target(pda_find_target_t *out);

/* ---- Revision 42 (2026-12-14) --------------------------------------------------------------- */

/* Icons in the launcher's title row, beside the system's (battery, Wi-Fi, Do Not Disturb ...). An
 * app offers up to four (id 0-3); the first time, the user is asked whether it may, and the
 * launcher's Options > Quick Buttons... chooses which show and on which side. Each side's icons
 * go into one folder when the row has no room for them. They stay when the app stops, and after
 * a restart, as last set: a tap starts the app, and pda_title_icon_tapped says which in start(). */
typedef struct {
    uint8_t bits[32]; /* 16 x 16, two bytes a row, the top bit leftmost; 1 is ink */
    char label[24];   /* its name, UTF-8: in the folder and in Quick Buttons */
    char text[8];     /* a few characters drawn beside it ("3", "12:05"), or "" */
    uint8_t on;       /* drawn dark, like a quick button that is on */
    uint8_t pad[3];
} pda_title_icon_t;

/* Sets icon `id`, or replaces it. 1 if it may show (the user said yes, perhaps just now), 0 if
 * not (refused; or asked while running in the background, when nobody is asked), PDA_E_INVAL. */
int pda_title_icon_set(int id, const pda_title_icon_t *icon);
/* Takes icon `id` away (1; 0 if there was none). */
int pda_title_icon_clear(int id);
/* In start(): the id of the icon whose tap started the app, or -1. The same until it stops. */
int pda_title_icon_tapped(void);

/* ---- Revision 44 (2026-12-16) --------------------------------------------------------------- */

/* Reminders: up to PDA_REMINDERS per app (PDA_REMINDERS_MAX since revision 72), each a time
 * (local, as pda_time()) and a short text. One rings like the Clock's alarms, with the app's
 * name on top, Snooze and Later..., also while the app is closed or the device is off.
 * Afterwards the app gets PDA_EVT_REMINDER (value: the slot): at once if it is open, else
 * just after its next start(). One nobody answered also goes into the notification list.
 * A reminder rings once: set it again for the next time.
 * pda_reminder_set: PDA_OK, PDA_E_INVAL (a slot out of range, or a time already past),
 * PDA_E_LIMIT (all the device's reminders in use), PDA_E_DENIED (not a card app). when <= 0
 * clears the slot.
 * pda_reminder_get: the time set, or -1 (none, or it has rung). */
#define PDA_REMINDERS         4
#define PDA_REMINDER_TEXT_MAX 40 /* bytes with the terminating 0; longer is cut */
int pda_reminder_set(int slot, int64_t when, const char *text);
int64_t pda_reminder_get(int slot);

/* Background runs: the app runs by itself every `minutes` (at least PDA_BACKGROUND_MIN) while
 * the device is off, to fetch news or tidy up. The manifest needs "background": true, and the
 * user is asked the first time (PDA_E_DENIED if they refuse; PDA_E_LIMIT: too many apps run
 * in the background already). Then start() runs with the screen
 * dark and pda_launch_reason() == PDA_LAUNCH_BACKGROUND: do the work (requests included, when
 * Wi-Fi is on), call pda_exit() when done; after PDA_BACKGROUND_MS the app is stopped anyway. Nothing
 * shows and no dialog opens (pda_prompt and the like return as cancelled); pda_notify and
 * reminders are the way to tell the user. A tap ends it, and the device wakes as usual.
 * minutes <= 0 stops the runs. */
#define PDA_BACKGROUND_MIN 15
#define PDA_BACKGROUND_MS  30000
int pda_background_every(int32_t minutes);

typedef enum {
    PDA_LAUNCH_NORMAL = 0,     /* the user opened it (or a tap on its notification or icon) */
    PDA_LAUNCH_BACKGROUND = 1, /* a background run: no screen */
    PDA_LAUNCH_OPEN = 2,       /* revision 45: to open a link or file (pda_launch_text) */
    PDA_LAUNCH_SHARE = 3,      /* revision 45: with text sent to it (pda_launch_text) */
} pda_launch_t;
/* Why the app was started; the same until it stops. */
int pda_launch_reason(void);

/* ---- Revision 45 (2026-12-16) --------------------------------------------------------------- */

/* Opening things in other apps. pda_open hands a link ("https://...", "mailto:ann@x.org",
 * "gemini://...") or a file (a full "/sd/..." path, or a name in the app's own folder) to the app
 * that opens such things: Mail for mailto:, Messages for sms:, Memo Pad, Reader and Photos for
 * their files, and card apps whose manifest lists the scheme or extension ("opens": ["https:",
 * ".ipuz"], up to 8). When several could, the user chooses (Open With). The app chosen starts
 * when this one stops (pda_exit is not needed). Returns 1 (an app was chosen), 0 (the user
 * cancelled), PDA_E_NOENT (no app opens it), PDA_E_INVAL (empty or longer than PDA_SHARE_MAX)
 * or PDA_E_DENIED (in a background run).
 *
 * pda_share offers text to the apps that take it (Send To): Memo Pad (a new memo), To Do (a new
 * item), Mail (a new message) and card apps whose manifest says "receives": ["text"]. Returns as
 * pda_open does.
 *
 * The app chosen: in start(), pda_launch_reason() is PDA_LAUNCH_OPEN or PDA_LAUNCH_SHARE, and
 * pda_launch_text writes the link, the file's path or the text (UTF-8, NUL-terminated): its
 * length, PDA_E_LIMIT if `cap` is too small, PDA_E_NOENT if the app was not started so. The same
 * until the app stops. */
#define PDA_SHARE_MAX 2048 /* bytes of a link, path or text, with the terminating 0 */
int pda_open(const char *what);
int pda_share(const char *text);
int pda_launch_text(char *out, int cap);

/* ---- Revision 46 (2026-12-16) --------------------------------------------------------------- */

/* The app's own memory, in bytes: for a Lua app its Lua heap, for a C or Rust app what
 * pda_malloc hands out (with the app heap it grows into). `used` counts what is allocated now
 * (in Lua, garbage too until it is collected), `peak` the most since the app started, `largest`
 * the biggest single block a request can get now. A big file or picture can be read in parts
 * when `largest` is small. Returns 0, or PDA_E_INVAL for NULL. */
typedef struct {
    uint32_t total;
    uint32_t used;
    uint32_t peak;
    uint32_t largest;
} pda_memory_t;
int pda_memory(pda_memory_t *out);

/* ---- Revision 47 (2026-12-16) --------------------------------------------------------------- */

/* Pictures for the app's own drawing. pda_picture_decode reads a PNG or JPEG (named as for
 * pda_ctl_set_picture: a file in the app's folder, "pkg:" and a path in its package, or the file
 * it was opened with) as shades of grey, 0 black to 255 white, shrunk to fit box_w x box_h with
 * its shape kept (never enlarged): rows of *w bytes, *w x *h in all. `gray` must hold box_w *
 * box_h bytes (`cap`). Returns 0, PDA_E_NOENT, PDA_E_FORMAT (not a picture, or a kind not read:
 * interlaced PNG, progressive JPEG), PDA_E_NOMEM, PDA_E_LIMIT (cap too small) or PDA_E_INVAL.
 * Its size first: pda_picture_size. Colour pictures are read by their brightness.
 *
 * pda_gray draws w x h shades of grey (rows of w bytes) with their top left at x, y, dithered
 * black on white as the picture control shows them (in mono and colour themes alike). */
int pda_picture_decode(const char *name, int box_w, int box_h, uint8_t *gray, int cap, int *w, int *h);
void pda_gray(int x, int y, int w, int h, const uint8_t *gray);

/* ---- Revision 48 (2026-12-16) --------------------------------------------------------------- */

/* Logs and crash reports. From revision 48 what a card app logs with pda_log is also kept on the
 * card, PDA/logs/<id>.log (written when the app stops). When the system stops an app because of
 * an error (a Lua error, with its traceback), it writes a crash report, PDA/logs/<id>.crash.txt:
 * the app and its version, the time, the system's revision, the reason and the last lines of the
 * log. Almanac Desktop and Studio read them. A runtime of the app's own (a Rust panic handler)
 * calls pda_crash_report with the reason before it gives up.
 *
 * pda_last_crash: the app's last crash report, once, at its next start (to offer sending it to
 * its maker): its length, PDA_E_NOENT if there is none (or it was read), PDA_E_LIMIT if `cap`
 * is too small (PDA_CRASH_MAX is always enough). UTF-8 text, NUL-terminated. */
#define PDA_CRASH_MAX 4096
void pda_crash_report(const char *reason);
int pda_last_crash(char *out, int cap);

/* ---- Revision 49 (2026-12-16) --------------------------------------------------------------- */

/* Playing sounds on the speaker, built in or a module's (pda_feature(PDA_FEAT_SPEAKER)). Not the
 * system's sounds: for an alert use pda_sound, which follows the user's choices. pda_play plays a
 * WAV file (IMA ADPCM or 16-bit PCM, one channel, 8,000 to 48,000 samples a second), named as for
 * pda_ctl_set_picture: a file in the app's folder, "pkg:" and a path in its package, or the file
 * it was opened with. `volume` 0 to 100, or -1 for the speaker's volume the user set. It returns
 * at once: PDA_OK, PDA_E_NOENT (no speaker, or no such file), PDA_E_FORMAT, PDA_E_BUSY (the
 * microphone is open), PDA_E_NOMEM, PDA_E_DENIED (while the device is off: playing needs the
 * user there) or PDA_E_INVAL. PDA_EVT_PLAYED comes when it ends. One sound at a time: playing
 * another stops the first. pda_play_stop stops it (no event); pda_play_position gives how far it
 * has played (ms), or -1 when nothing plays. It stops when the app stops. */
int pda_play(const char *name, int volume);
void pda_play_stop(void);
int pda_play_position(void);

/* ---- Revision 50 (2026-12-16): Bluetooth LE ------------------------------------------------- */

/* Devices near the Almanac that speak Bluetooth LE: heart-rate belts, thermometers, lamps,
 * scales, an app maker's own board (pda_feature(PDA_FEAT_BLUETOOTH)). The app's manifest needs
 * "bluetooth": true, and the user is asked the first time; with Bluetooth off the user is asked
 * to turn it on. Not while the device is off (PDA_E_DENIED). One device at a time, unpaired (a
 * device that insists on pairing answers PDA_E_DENIED); it all ends when the app stops.
 *
 * Everything answers later, in a PDA_EVT_BLE whose key says what:
 *   PDA_BLE_SCANNED    the scan ended: value = devices found (pda_ble_devices), or a PDA_E_*
 *   PDA_BLE_CONNECTED  value = PDA_OK, or PDA_E_NOENT (gone), PDA_E_IO
 *   PDA_BLE_DONE       the read, write or subscribe ended: value = bytes read (pda_ble_value),
 *                      PDA_OK, or PDA_E_NOENT (no such service or characteristic, or one that
 *                      can't be read, written or subscribed to), PDA_E_DENIED, PDA_E_IO
 *   PDA_BLE_VALUE      a subscribed characteristic sent a value: value = its bytes
 *   PDA_BLE_GONE       the device left (or Bluetooth went off)
 *
 * UUIDs are text: "180d" for one of Bluetooth's own (the 16-bit numbers on bluetooth.com),
 * or all of it, "6e400001-b5a3-f393-e0a9-e50e24dcca9e". Values are bytes, up to PDA_BLE_MAX.
 *
 * pda_ble_scan looks around for a few seconds for devices advertising `service` (NULL or "":
 * any). pda_ble_devices fills up to cap of what the last scan found, strongest first, and
 * returns how many it found. pda_ble_connect connects to one of them by its address.
 * pda_ble_read, pda_ble_write and pda_ble_subscribe start one operation at a time (PDA_E_BUSY
 * while one runs; PDA_E_NOENT when not connected). pda_ble_value takes the value read, else the
 * oldest notification waiting (up to 8 are kept): its length, PDA_E_NOENT if none, PDA_E_LIMIT
 * if cap is too small (cut); `characteristic` (PDA_BLE_UUID_MAX bytes, or NULL) gets whose. */
enum {
    PDA_BLE_SCANNED = 1,
    PDA_BLE_CONNECTED = 2,
    PDA_BLE_DONE = 3,
    PDA_BLE_VALUE = 4,
    PDA_BLE_GONE = 5,
};
#define PDA_BLE_MAX         244
#define PDA_BLE_UUID_MAX    37
#define PDA_BLE_NO_RESPONSE 1 /* pda_ble_write: write without response (faster, unconfirmed) */
typedef struct {
    char addr[18];     /* "C4:11:22:33:44:55" */
    char name[25];     /* "" when it gave none */
    uint8_t reserved;  /* 0 */
    int16_t rssi;      /* signal, dBm: -50 is near, -90 far */
} pda_ble_device_t;
int pda_ble_scan(const char *service);
int pda_ble_devices(pda_ble_device_t *out, int cap);
int pda_ble_connect(const char *addr);
void pda_ble_disconnect(void);
int pda_ble_read(const char *service, const char *characteristic);
int pda_ble_write(const char *service, const char *characteristic, const void *data, int len, int flags);
int pda_ble_subscribe(const char *service, const char *characteristic, int on);
int pda_ble_value(void *out, int cap, char *characteristic);

/* Glance cards (revision 51): an app's short summary ("Water the fern on Friday", "3 new
 * stories"), shown by the launcher above its icons and by apps such as Today, only when the
 * user has turned glance cards on in Settings (off by default). Each app has one card:
 * pda_glance_set gives its text, up to two lines ('\n' between) and PDA_GLANCE_MAX bytes
 * (PDA_E_LIMIT if longer); NULL or "" takes it away. Set it whenever it changes, also from a
 * background run (revision 44); it stays after the app stops, and tapping the card opens the
 * app. Setting the same text again changes nothing.
 * pda_glances fills up to cap of all apps' cards, the most recently changed first, and
 * returns how many there are, or PDA_E_DENIED when the user has turned glance cards off. */
#define PDA_GLANCE_MAX 80
typedef struct {
    char app[32];                  /* the app's id */
    char name[32];                 /* its name, as the launcher shows it */
    char text[PDA_GLANCE_MAX + 1]; /* its card */
    uint8_t reserved[7];
    int64_t changed; /* when it was set: local time, as pda_time() */
} pda_glance_t;
int pda_glance_set(const char *text);
int pda_glances(pda_glance_t *out, int cap);

/* UTC time (revision 52): seconds since 1970-01-01 00:00 UTC, from the device's clock, for
 * what must not follow the time zone (login codes, a server's timestamps). pda_time() is the
 * same moment in the user's time zone. Lua has it as os.time(). */
int64_t pda_time_utc(void);

/* ---- Revision 53 (2026-12-17): music and podcasts -------------------------------------------
 * The music player plays a queue of files (MP3, Opus in Ogg, WAV) on the built-in speaker,
 * headphones or Bluetooth headphones (pda_feature(PDA_FEAT_SPEAKER); not an audio module's
 * speaker). It goes on after the app stops and while the device is "off"; the headphones'
 * buttons, and the Now Playing screen (the note in the launcher's title row), work it. One
 * queue for the whole device: a new one replaces it; a voice memo or pda_play pauses it.
 * Files are the card's music (PDA_DOC_MUSIC), podcasts (PDA_DOC_PODCAST), or with kind 0 the
 * app's own files. No permission is needed; while the device is off: PDA_E_DENIED.
 *
 * pda_media_play starts names[index] at from_ms (the rest follow): PDA_OK, PDA_E_INVAL,
 * PDA_E_NOENT (no speaker, or none of the files is there), PDA_E_FORMAT (none can be
 * played), PDA_E_DENIED. Up to PDA_MEDIA_QUEUE_MAX names. The app that started it gets
 * PDA_EVT_MEDIA while it is open; anyone may read pda_media_status and work the player.
 * Podcasts remember where each was left and whether it was heard to the end
 * (pda_media_saved_position: ms, PDA_MEDIA_FINISHED, or PDA_E_NOENT if never played). */
#define PDA_MEDIA_QUEUE_MAX 1000
#define PDA_MEDIA_TEXT_MAX  96 /* bytes of a title, artist or album with its 0, UTF-8 */
#define PDA_MEDIA_FINISHED  0x7FFFFFFF /* heard to the end (not an error code) */
enum { /* pda_media_status_t.state */
       PDA_MEDIA_STOPPED = 0,
       PDA_MEDIA_PLAYING = 1,
       PDA_MEDIA_PAUSED = 2,
};
enum { /* PDA_EVT_MEDIA's key */
       PDA_MEDIA_EV_STATE = 1, /* value: the new PDA_MEDIA_* state */
       PDA_MEDIA_EV_TRACK = 2, /* value: the queue's index now playing */
       PDA_MEDIA_EV_ENDED = 3, /* the queue played to its end */
       PDA_MEDIA_EV_ERROR = 4, /* value: the index of a file that could not be played */
};
enum { /* pda_media_tags_t.format */
       PDA_MEDIA_FMT_NONE = 0,
       PDA_MEDIA_FMT_MP3 = 1,
       PDA_MEDIA_FMT_OPUS = 2,
       PDA_MEDIA_FMT_WAV = 3,
};
typedef struct {
    char title[PDA_MEDIA_TEXT_MAX];  /* the file's name (without its ending) if it has none */
    char artist[PDA_MEDIA_TEXT_MAX]; /* "" if not known */
    char album[PDA_MEDIA_TEXT_MAX];
    int32_t track;     /* its number on the album, 0 if not known */
    int32_t length_ms; /* 0 if not known */
    int32_t format;    /* PDA_MEDIA_FMT_* */
} pda_media_tags_t;
typedef struct {
    int32_t state; /* PDA_MEDIA_* */
    int32_t index; /* in the queue */
    int32_t count; /* the queue's length, 0 when stopped */
    int32_t position_ms;
    int32_t length_ms;
    int32_t kind;      /* as given to pda_media_play */
    char name[160];    /* the file playing, as given */
    char owner[32];    /* the id of the app that started it ("" for the system) */
    pda_media_tags_t tags;
} pda_media_status_t;
int pda_media_play(int kind, const char *const *names, int count, int index, int32_t from_ms);
void pda_media_pause(void);
int pda_media_resume(void); /* PDA_OK, or PDA_E_NOENT (nothing paused, or no speaker) */
void pda_media_stop(void);
int pda_media_skip(int delta);        /* +1 the next, -1 the one before (or this one's start) */
int pda_media_seek(int32_t ms);       /* in the file playing */
int pda_media_status(pda_media_status_t *out); /* PDA_OK */
/* A file's tags and length without playing it: PDA_OK, PDA_E_NOENT, PDA_E_FORMAT. */
int pda_media_tags(int kind, const char *name, pda_media_tags_t *out);
int pda_media_saved_position(int kind, const char *name);
/* Revision 74: the speed of the queue playing, in percent, the pitch kept: 50 to 200 sets it
 * (from where it is, at once); 0 only reads it. A new queue starts at 100. Returns the speed
 * now, or PDA_E_INVAL. */
int pda_media_speed(int percent);

/* ---- Revision 75 (2026-12-29): text read aloud ------------------------------------------------
 * The system's voices (SVOX Pico, as Reader's Read Aloud): English (US, UK), German, Spanish,
 * French and Italian, clear rather than lifelike, each two files in the card's PDA/voices. A
 * voice takes 2 to 2.5 MB of the app's memory (pda_malloc's) while open, so it opens only where
 * the app heap is big enough (the 16 MB boards). Only while the app is open: the voice closes
 * when the app stops. The sound goes to the speaker, headphones or Bluetooth headphones.
 *
 * pda_speech_voice lists the voices on the card ("en-US", "de-DE"; PDA_E_NOENT past the last).
 * pda_speech_open loads one: NULL or "" the user's own (Reader's choice, else the user's
 * language's), a language alone ("es") that language's, or a whole tag: PDA_OK, PDA_E_NOENT (not
 * on the card), PDA_E_NOMEM, PDA_E_FORMAT (the files are damaged), PDA_E_DENIED (in a background
 * run). Opening another closes the first; pda_speech_close gives its memory back.
 * pda_speech_say queues a part of the text (UTF-8, up to PDA_SPEECH_PART bytes, best a sentence
 * or a verse) with the app's tag (0 to 32767): PDA_OK, PDA_E_BUSY (a few parts are queued: say
 * more at the next PDA_SPEECH_EV_NOW), PDA_E_NOENT (no voice open). PDA_EVT_SPEECH tells when a
 * part starts being heard (PDA_SPEECH_EV_NOW, its tag), when everything queued has been heard
 * (PDA_SPEECH_EV_DONE) and when the sound stopped by itself (PDA_SPEECH_EV_STOPPED: the
 * headphones went, an alarm or a call). pda_speech_stop drops what is queued; the voice stays
 * open. pda_speech_speed: 50 to 200 % sets it, 0 only reads it (the user's setting at first). */
#define PDA_SPEECH_PART 480
enum {
    PDA_SPEECH_EV_NOW = 1,
    PDA_SPEECH_EV_DONE = 2,
    PDA_SPEECH_EV_STOPPED = 3,
};
int pda_speech_voice(int index, char *tag, int cap);
int pda_speech_open(const char *tag);
void pda_speech_close(void);
int pda_speech_say(const char *text, int len, int tag);
void pda_speech_stop(void);
int pda_speech_queued(void); /* parts queued and not yet heard, the one heard now included */
int pda_speech_speed(int percent);

/* Revision 76 (2026-12-29): the word heard. After pda_speech_words(1), PDA_EVT_SPEECH comes
 * with PDA_SPEECH_EV_WORD (value: the part's tag) each time the voice reaches a word (words
 * are what lies between spaces, without the punctuation around them); off when a voice is
 * opened. pda_speech_word gives the word heard now: its place and length in bytes in the
 * text given to pda_speech_say, and returns its part's tag, or PDA_E_NOENT between parts.
 * pda_ctl_find_nth highlights the nth match (1..) of text in a text view, as pda_ctl_find
 * does (scrolled into view, drawn): it returns nth, or 0 if there are fewer matches (the
 * highlight goes); PDA_E_INVAL for another control. Count matches as pda_ctl_find finds
 * them: in the text as shown, case and accents ignored, a match able to start inside the
 * one before. */
enum { PDA_SPEECH_EV_WORD = 4 };
void pda_speech_words(int on);
int pda_speech_word(int *at, int *len);
int pda_ctl_find_nth(uint16_t id, const char *text, int nth);

/* ---- Screen reader (revision 77, 2026-12-30) --------------------------------------------
 * The user may turn on a screen reader (Settings ▸ Comfort): it says aloud, in the reading
 * voice, what is tapped or reached with the keys. The system's controls (buttons, lists,
 * check boxes, menus, dialogs) say what they are by themselves; what an app draws itself (a
 * gadget, a canvas, a game's board, text drawn with pda_text) the system cannot read, so the
 * app tells it:
 *   - pda_say_mode: PDA_SAY_OFF, PDA_SAY_ON (taps work as ever; it says what they reach), or
 *     PDA_SAY_TOUCH ("touch to hear": a first tap only says what is there, a second tap on the
 *     same place acts). An app may skip building text when it is PDA_SAY_OFF.
 *   - pda_say: says text in place of what waits to be said (the newest wins); pda_say_more adds
 *     to it. Say it as the user's selection, the place the keys are on, or what a tap changed
 *     moves ("Bishop, e4", "Row 3: Milk, 2 litres"), and when a screen of the app's own opens.
 *     Nothing happens while the reader is off.
 *   - pda_say_describe(1): in touch to hear, a first tap on the app's own drawing comes as
 *     PDA_EVT_DESCRIBE (x, y) instead of nothing; answer with pda_say what is there. The second
 *     tap then comes as the ordinary pen events. Off at the app's start. */
enum { PDA_SAY_OFF = 0, PDA_SAY_ON = 1, PDA_SAY_TOUCH = 2 };
int pda_say_mode(void);
void pda_say(const char *text);
void pda_say_more(const char *text);
void pda_say_describe(int on);

/* Downloads into a file, for what is too big for pda_http_request (podcast episodes): the
 * body goes to `name` in kind's folder (kind 0: the app's own files; PDA_DOC_PODCAST,
 * PDA_DOC_MUSIC; folders in the name are made), while PDA_EVT_NET PDA_NET_PROGRESS events
 * say how far it is, then PDA_NET_DONE with the HTTP status. It is written as name + ".part"
 * and renamed when complete; with PDA_DOWNLOAD_F_RESUME a ".part" left by an earlier try is
 * continued where the server allows it (a Range request). req->max_bytes is ignored, gzip is
 * not asked for, and the answer has no body to read: pda_http_answer, pda_http_header and
 * pda_http_url work as for a request, then pda_http_close (which, before the end, stops it
 * and keeps the ".part"). Returns the id as pda_http_request does (also "net": true). */
enum { PDA_DOWNLOAD_F_RESUME = 0x1 };
int pda_http_download(const pda_http_request_t *req, int kind, const char *name, uint32_t flags);
/* Bytes written so far and in all (-1 if not known): PDA_OK or PDA_E_INVAL. */
int pda_http_progress(int id, int32_t *done, int32_t *total);
/* Removes a podcast episode (PDA_DOC_PODCAST only): PDA_OK, PDA_E_NOENT, PDA_E_INVAL. */
int pda_doc_remove(int kind, const char *name);

/* ---- Places for the keys (revision 65) ----------------------------------------------------
 * A device without a touch screen is worked with arrow keys and OK. The system moves between
 * controls by itself; what an app draws and the pen can tap (a board's squares, cards, a map) it
 * names here. The arrows then move a frame, drawn by the system over the app's drawing, from one
 * place to the next and on to the controls; OK on one gives PDA_EVT_PEN_DOWN and, when it is let
 * go, PDA_EVT_PEN_UP at its middle, so an app that takes the pen needs nothing more. Call it when
 * the screen is drawn and again whenever the places move: the list replaces the last one, and the
 * frame stays on the place and cell with the same numbers. pda_ctl_clear() takes them away.
 * On devices with a touch screen it does nothing. */
#define PDA_KEY_SPOTS_MAX 64
enum { /* pda_key_spot_t.flags: an arrow past this side of the place comes to the app
          (PDA_EVT_KEY_DOWN) rather than leaving it: there is more to scroll to. All four on a
          single place: the arrows are the app's (a map); Back goes on to the controls. */
       PDA_SPOT_F_UP = 1,
       PDA_SPOT_F_DOWN = 2,
       PDA_SPOT_F_LEFT = 4,
       PDA_SPOT_F_RIGHT = 8,
       PDA_SPOT_F_ARROWS = 15,
};
typedef struct {
    int16_t x, y, w, h;  /* app area; for a grid, the whole of it */
    uint16_t cols, rows; /* a grid of equal cells, numbered from 0 along the rows; 0 or 1: one */
    uint16_t flags;      /* PDA_SPOT_F_* */
} pda_key_spot_t;
/* 1 if this device is worked with keys (the frame shows), 0 if it has a touch screen; count 0
 * takes them away. PDA_E_INVAL for an empty rectangle, PDA_E_LIMIT past PDA_KEY_SPOTS_MAX. */
int pda_key_spots(const pda_key_spot_t *spots, int count);
/* The place the frame is on, its cell in *cell (may be NULL); -1: on a control, or no frame. */
int pda_key_spot_get(int *cell);
int pda_key_spot_go(int spot, int cell); /* PDA_OK, or PDA_E_INVAL: no such place (no event) */

/* ---- Games (revision 66) ------------------------------------------------------------------
 * docs/games.md; the SDK guide's "Making a game". Names are as for pda_picture_decode: a file in
 * the app's folder, or "pkg:" and a path in its package. Everything loaded comes from the app's
 * memory (pda_memory) and goes when the app stops; ids count from 1.
 *
 * Pictures: a PNG read once at its full size and drawn as often as needed. A colour screen shows
 * the panel's colours nearest to the picture's (an ordered dither); a black-and-white one, its
 * brightness dithered. Pixels less than half opaque are not drawn. */
#define PDA_IMAGES_MAX 32
int pda_image_load(const char *name); /* id, PDA_E_NOENT, PDA_E_FORMAT, PDA_E_NOMEM, PDA_E_LIMIT */
int pda_image_size(int image, int *w, int *h); /* PDA_OK or PDA_E_INVAL */
enum { /* how to draw a picture, a frame or a tile */
       PDA_DRAW_FLIP_X = 1, /* mirrored left to right */
       PDA_DRAW_FLIP_Y = 2, /* upside down */
       PDA_DRAW_TURN = 4,   /* Tiled's diagonal flip, before the other two: with FLIP_X a quarter
                               turn clockwise, with FLIP_Y anticlockwise */
};
/* The part sx, sy, w x h of the picture with its top left at x, y. */
void pda_image_draw(int image, int sx, int sy, int w, int h, int x, int y, uint32_t flags);
void pda_image_free(int image);

/* Sprite sheets: a picture cut into frames of the same size. A Tiled tileset (".tsj", as Tiled
 * or Almanac Studio saves it): its image, frame size, margin and spacing; its animations, each
 * named by the "name" property of the tile that has it; each frame's collision box (the first
 * rectangle drawn in Tiled's collision editor) and properties. Or a PNG and frame_w x frame_h
 * (ignored for a tileset). Frames count from 0 along the rows. */
#define PDA_SHEETS_MAX 32
typedef struct {
    int16_t frame_w, frame_h;
    uint16_t frames, cols; /* frames in all, and in a row */
    uint16_t anims;        /* animations */
    int16_t image;         /* its picture (pda_image_draw) */
} pda_sheet_info_t;
int pda_sheet_load(const char *name, int frame_w, int frame_h); /* id or PDA_E_* as pictures */
int pda_sheet_info(int sheet, pda_sheet_info_t *out);
void pda_sheet_draw(int sheet, int frame, int x, int y, uint32_t flags);
/* An animation by name: its number from 0, or PDA_E_NOENT. */
int pda_sheet_anim(int sheet, const char *name);
/* The frame of animation `anim` shown `ms` after it started (looping, or holding its last frame
 * when loop is false); its whole length in ms with pda_sheet_anim_ms. PDA_E_INVAL for no such. */
int pda_sheet_anim_frame(int sheet, int anim, uint32_t ms, bool loop);
int32_t pda_sheet_anim_ms(int sheet, int anim);
typedef struct {
    int32_t x, y;
    int32_t w, h;
} pda_box_t;
/* A frame's collision box, from its top left (the whole frame when it has none): PDA_OK. */
int pda_sheet_box(int sheet, int frame, pda_box_t *out);
/* A frame's property: a whole number or true/false as 1/0 (0 if not set); text's length into
 * out (cap bytes), or PDA_E_NOENT. Tiled's "class" (or "type") reads as the property "class". */
int32_t pda_sheet_int(int sheet, int frame, const char *key);
int pda_sheet_text(int sheet, int frame, const char *key, char *out, int cap);

/* Maps: Tiled maps (".tmj", orthogonal) with their tilesets (in the map or ".tsj" files beside
 * it) and pictures. Tile layers (as arrays, or base64, also zlib or gzip compressed), object
 * layers, image layers (with Tiled's parallax and repeat), each layer's visibility and offset,
 * Tiled's flips and properties. Infinite maps are refused (PDA_E_FORMAT). */
#define PDA_MAPS_MAX 8
typedef struct {
    int16_t cols, rows;     /* tiles */
    int16_t tile_w, tile_h; /* pixels */
    int32_t w, h;           /* pixels: cols * tile_w, rows * tile_h */
    uint16_t layers, objects;
} pda_map_info_t;
int pda_map_load(const char *name); /* id, PDA_E_NOENT, PDA_E_FORMAT, PDA_E_NOMEM, PDA_E_LIMIT */
int pda_map_info(int map, pda_map_info_t *out);
void pda_map_free(int map);
/* A layer by name: its index from 0 in Tiled's order (bottom first), or PDA_E_NOENT. */
int pda_map_layer(int map, const char *name);
int pda_map_layer_show(int map, int layer, bool visible); /* PDA_OK or PDA_E_INVAL */
enum {
    PDA_MAP_BELOW = -1, /* every visible layer without the property "above": under the sprites */
    PDA_MAP_ABOVE = -2, /* every visible layer with "above" true: over them (treetops, roofs) */
};
/* Draws a layer (or PDA_MAP_BELOW / ABOVE: tile, image and object layers in Tiled's order; an
 * object layer draws its visible tile objects) into the screen's rectangle x, y, w x h, with
 * the map's point cam_x, cam_y at its top left. */
void pda_map_draw(int map, int layer, int cam_x, int cam_y, int x, int y, int w, int h);
/* The tile at a column and row of a tile layer: 0 for none, else its global id (Tiled's) with
 * Tiled's flip bits (the top three); 0 outside the map. */
#define PDA_TILE_FLIPS 0xE0000000u /* 0x80000000 FLIP_X, 0x40000000 FLIP_Y, 0x20000000 TURN */
uint32_t pda_map_tile(int map, int layer, int col, int row);
int pda_map_set_tile(int map, int layer, int col, int row, uint32_t tile); /* PDA_OK, E_INVAL */
/* A tile's property, as pda_sheet_int / pda_sheet_text, by its global id (flips ignored). */
int32_t pda_map_tile_int(int map, uint32_t tile, const char *key);
int pda_map_tile_text(int map, uint32_t tile, const char *key, char *out, int cap);
/* The map's own properties (object -1) and an object's, as above. */
int32_t pda_map_int(int map, int object, const char *key);
int pda_map_text(int map, int object, const char *key, char *out, int cap);

/* Objects of the object layers, numbered from 0 in the file's order. x, y is the top left, also
 * for tile objects (Tiled keeps their bottom left); w, h 0 for a point. */
typedef struct {
    char name[32];
    char type[32]; /* Tiled's class (or type) */
    int32_t x, y;
    int32_t w, h;
    uint32_t tile; /* a tile object's global id with its flips, else 0 */
    uint16_t id;   /* Tiled's object id */
    uint8_t layer;
    uint8_t visible;
} pda_map_object_t;
int pda_map_object(int map, int object, pda_map_object_t *out); /* PDA_OK, PDA_E_INVAL */
/* The next object from `from` on whose name or class is `what`: its number, or PDA_E_NOENT. */
int pda_map_find(int map, const char *what, int from);
/* Moves an object, or hides it (a coin picked up): PDA_OK or PDA_E_INVAL. */
int pda_map_object_set(int map, int object, int32_t x, int32_t y, bool visible);

/* Collisions with the map. A tile is solid when it has the property "solid" true or lies on a
 * layer named "collision" (whatever its tile, unless "solid" is false there); one with
 * "platform" true is solid only to what falls onto it from above. Outside the map is open. */
bool pda_map_solid(int map, int32_t x, int32_t y); /* a pixel of the map */
enum { PDA_HIT_LEFT = 1, PDA_HIT_RIGHT = 2, PDA_HIT_TOP = 4, PDA_HIT_BOTTOM = 8 };
/* Moves the box dx across, then dy down (negative: left, up), stopping against solid tiles;
 * returns the sides of the box that met one. PDA_HIT_BOTTOM also when it ends resting on a solid
 * tile or a platform without moving down (dy 0): standing on the ground. */
int pda_map_move(int map, pda_box_t *box, int32_t dx, int32_t dy);
/* A way between two tiles through tiles that are not solid (A*): the tiles after `from` up to
 * `to`, as column and row pairs into steps (room for max pairs); returns how many, 0 when from is
 * to, PDA_E_NOENT when there is no way, PDA_E_LIMIT when it is longer than max. Diagonal steps
 * with PDA_PATH_DIAGONAL (never past a solid corner). */
enum { PDA_PATH_DIAGONAL = 1 };
int pda_map_path(int map, int from_col, int from_row, int to_col, int to_row, int16_t *steps,
                 int max, uint32_t flags);

/* The camera: where to put the map's top left so that the point x, y stays in the middle third
 * of a view of view_w x view_h, the view staying inside the map (centred on a smaller map).
 * *cam_x, *cam_y hold the camera before and get it after. map 0: no map, no limits. */
void pda_camera_follow(int map, int32_t x, int32_t y, int view_w, int view_h, int32_t *cam_x,
                       int32_t *cam_y);

/* Frames: PDA_EVT_FRAME fps times a second (1 to 60; 0 stops them). While they run the device
 * stays on, and the buttons that open apps, the number keys and Back (on a phone) are the game's
 * (pda_game_pad); the End key or Home still leave. Returns PDA_OK or PDA_E_INVAL. */
int pda_game_frames(int fps);
enum { /* pda_game_pad: buttons held now */
       PDA_PAD_UP = 1,
       PDA_PAD_DOWN = 2,
       PDA_PAD_LEFT = 4,
       PDA_PAD_RIGHT = 8,
       PDA_PAD_A = 16, /* OK, 5, a PDA's fourth app button, Enter, Space, Z */
       PDA_PAD_B = 32, /* Back, 0, the third app button, X */
       PDA_PAD_START = 64, /* # or *, Menu */
};
/* The arrows are also a phone's 2, 4, 6, 8 and a PDA's first two app buttons (left, right). */
uint32_t pda_game_pad(void);
/* Whether the pen is down, and where (the app area): true or false. */
bool pda_game_pen(int *x, int *y);

/* Borrowed buttons (revision 73). While it is open, an app may take buttons the system keeps for
 * itself, as Palm games took the front buttons: a PDA's four front buttons (which open apps), and a
 * phone's three shortcut keys, two soft keys and number keys (which open apps, the menu and
 * type). A borrowed button sends PDA_EVT_KEY_DOWN when pressed and PDA_EVT_KEY_UP when let go,
 * with its PDA_KEY_* code, and does nothing else; pda_keys_held says which are down. keys:
 * PDA_KEY_BIT()s or the PDA_KEYS_* groups; each call replaces the last, 0 gives them all back,
 * and they go back by themselves when the app closes. Returns the buttons lent: those of `keys`
 * this device has (0 where it has none of them). Power, Home, the volume keys and a phone's OK,
 * Back, Call and End are never lent. A borrowed soft key's name on the screen is the app's to
 * draw. With pda_game_frames running, pda_game_pad still reads the buttons as before. */
#define PDA_KEY_BIT(k) (1u << (k))
#define PDA_KEYS_APP                                                                            \
    (PDA_KEY_BIT(PDA_KEY_APP1) | PDA_KEY_BIT(PDA_KEY_APP2) | PDA_KEY_BIT(PDA_KEY_APP3) |         \
     PDA_KEY_BIT(PDA_KEY_APP4))
#define PDA_KEYS_SOFT    (PDA_KEY_BIT(PDA_KEY_SOFT1) | PDA_KEY_BIT(PDA_KEY_SOFT2))
#define PDA_KEYS_NUMBERS ((0x3FFu << PDA_KEY_0) | PDA_KEY_BIT(PDA_KEY_STAR) | PDA_KEY_BIT(PDA_KEY_HASH))
uint32_t pda_keys_borrow(uint32_t keys);
/* The buttons held now, as PDA_KEY_BIT()s: the arrows and the borrowed buttons. */
uint32_t pda_keys_held(void);

/* Tunes: music written as text and played while the app goes on: notes C D E F G A B with # or
 * + (sharp) and - (flat), a length after them (1 whole, 2, 4, 8, 16, 32; a dot adds half), R a
 * rest, O and a number the octave (1-7, 4 by default; < and > one down and up), L the length of
 * notes without one, T the tempo in quarter notes a minute (32-255, 120), V the loudness (0-15).
 * Spaces are ignored. Voice 0 is meant for music and 1-2 for effects; with a speaker the three
 * play together, on a buzzer one at a time (an effect stops the music, which goes on after it).
 * Silent when the user's sounds are off. PDA_OK, PDA_E_INVAL (a mistake in the notes, or the
 * voice), PDA_E_LIMIT (over 1,000 notes). */
#define PDA_TUNE_VOICES 3
int pda_tune_play(int voice, const char *notes, bool loop);
void pda_tune_stop(int voice); /* -1: all */
bool pda_tune_playing(int voice);

/* Saved games: up to 16 KB in each of slots 0-9, in the app's folder ("saves/<slot>.sav"),
 * written whole or not at all. pda_game_load: bytes read, PDA_E_NOENT, PDA_E_LIMIT (cap too
 * small); pda_game_saved: when it was saved (Unix time) or 0 for an empty slot; delete with
 * len 0. */
#define PDA_SAVE_MAX 16384
int pda_game_save(int slot, const void *data, int len);
int pda_game_load(int slot, void *out, int cap);
uint32_t pda_game_saved(int slot);

/* High scores: tables of the ten best by name (letters, digits, - and _), in the app's folder
 * ("scores/<table>.txt"). pda_scores_add: the new score's place 1-10, or 0 when it is not among
 * them; with PDA_SCORES_LOW smaller is better (times). pda_scores_get: how many. */
#define PDA_SCORES_MAX 10
enum { PDA_SCORES_LOW = 1 };
typedef struct {
    char name[16];
    int32_t score;
    uint32_t when; /* Unix time */
} pda_score_t;
int pda_scores_add(const char *table, const char *name, int32_t score, uint32_t flags);
int pda_scores_get(const char *table, pda_score_t *out, int max, uint32_t flags);

/* Particles: sparks, dust and smoke. pda_particles_emit throws count of them from x, y (map or
 * screen points, as the app draws) in the style given; pda_particles_step moves them on by ms;
 * pda_particles_draw draws them with cam_x, cam_y taken off (0, 0 for screen points). Up to
 * PDA_PARTICLES_MAX at once (the oldest go first). */
#define PDA_PARTICLES_MAX 256
typedef struct {
    int16_t speed;     /* pixels a second */
    int16_t angle;     /* degrees, 0 to the right, 90 up */
    int16_t spread;    /* degrees either side of it (180: all round) */
    int16_t gravity;   /* pixels a second each second, + down */
    int16_t life_ms;   /* how long each lasts (a random quarter less) */
    uint8_t size;      /* 1-4 pixels square */
    uint8_t color;     /* pda_color_t */
} pda_particle_style_t;
int pda_particles_emit(int32_t x, int32_t y, int count, const pda_particle_style_t *style);
void pda_particles_step(int ms);
void pda_particles_draw(int32_t cam_x, int32_t cam_y);
int pda_particles_count(void);
void pda_particles_clear(void);

/* ---- Revision 67 (2026-12-21) --------------------------------------------------------------- */

/* Tiles: a grid of things that are on or off at a glance (lights, switches, scenes,
 * favourites). Each tile has a name, a short state under it ("On", "21.5 °C", "Open") and a
 * system icon (PDA_ICON_*, -1 none); PDA_CTL_TILE_ON draws it dark, PDA_CTL_TILE_DIM marks one
 * that can't be used now (a tap does nothing). 1-4 columns; rows that don't fit scroll with a
 * drag.
 * A tap posts PDA_EVT_CONTROL with value = the tile and key 0; holding the pen on one posts it
 * with key 1 (for its details or a menu). On a phone each tile is a place the arrows stop at
 * and OK taps. The app changes a tile's look itself after a tap (as it learns the new state).
 * Also new: the system icons PDA_ICON_BULB ... PDA_ICON_POWER. */
#define PDA_CTL_TILES_MAX 64
#define PDA_CTL_TILE_HELD 1 /* the event's key for a hold */
enum { PDA_CTL_TILE_ON = 1, PDA_CTL_TILE_DIM = 2 };
typedef struct {
    char name[24];  /* UTF-8, cut short with "..." when too wide */
    char state[16];
    int8_t icon;    /* PDA_ICON_*, or -1 */
    uint8_t flags;  /* PDA_CTL_TILE_ON, PDA_CTL_TILE_DIM */
    uint8_t pad[2];
} pda_ctl_tile_t;
int pda_ctl_tiles(uint16_t id, int x, int y, int w, int h, int cols);
/* Sets tile `index`, or adds one when index is the count (PDA_E_LIMIT past PDA_CTL_TILES_MAX);
 * returns the index. */
int pda_tiles_set(uint16_t id, int index, const pda_ctl_tile_t *tile);
int pda_tiles_get(uint16_t id, int index, pda_ctl_tile_t *out);
/* Takes tile `index` out (those after it move down one), or all with -1. */
int pda_tiles_remove(uint16_t id, int index);
int pda_tiles_count(uint16_t id);

/* ---- Revision 68 (2026-12-21) --------------------------------------------------------------- */

/* Scanning one code with the camera (built in, or the camera module): a dialog with the
 * viewfinder until a code of the kinds asked for is read, or the user cancels. kinds:
 * PDA_SCAN_QR, PDA_SCAN_PRODUCT (product barcodes: EAN-13, UPC-A, EAN-8) or both; 0 for any.
 * Returns the code's kind with its text in out (cap bytes, NUL added, cut to fit): PDA_CODE_QR
 * (the code's bytes as they are), PDA_CODE_EAN13 (13 digits; a UPC-A is its 12 with a 0 in
 * front, as shops' systems keep it) or PDA_CODE_EAN8 (8 digits). 0 if the user cancelled (or
 * the camera was taken away); PDA_E_NOENT if there is no camera (pda_feature(PDA_FEAT_CAMERA)
 * says so first); PDA_E_NOMEM if the app heap can't hold the viewfinder (about 4 KB). The
 * camera is powered only while the dialog is open. */
enum { PDA_SCAN_QR = 1, PDA_SCAN_PRODUCT = 2 };
enum { PDA_CODE_QR = 1, PDA_CODE_EAN13 = 2, PDA_CODE_EAN8 = 4 };
int pda_scan_code(const char *title, int kinds, char *out, int cap);

/* ---- Revision 69 (2026-12-25): the radio ----------------------------------------------------
 * FM, AM (medium wave), shortwave and longwave from the radio receiver, built in or the Radio
 * module (pda_feature(PDA_FEAT_RADIO)). The receiver plays by itself, on the speaker or the
 * headphones, so it goes on after the app stops and while the device is "off", until an app
 * or the user stops it (the Radio app, or a sleep timer). One radio for the whole device: the
 * last call wins, and music and the radio take turns (one starting stops the other). No
 * permission is needed.
 *
 * Frequencies are in kHz in every band: 101.1 MHz FM is 101100, 810 kHz AM is 810. Each band's
 * limits and step follow the user's region (pda_radio_band). The volume is the device's (the
 * same as music's).
 *
 * pda_radio_play tunes `band` to `khz` (0: where that band was last) and plays: PDA_OK (it is
 * starting: PDA_EVT_RADIO follows), PDA_E_NOENT (no receiver), PDA_E_INVAL (no such band, or
 * the frequency is outside it). pda_radio_tune changes the frequency in the band playing (or
 * starts it); pda_radio_seek(+1 / -1) finds the next station up or down, going round the band's
 * end (it may take seconds on AM: PDA_RADIO_SEEKING until then; pda_radio_tune or another seek
 * stops it). pda_radio_step(+1 / -1) moves one step of the band.
 *
 * pda_radio_status fills `out`. On FM, stations that send RDS give their name, text and
 * programme type a few seconds after tuning; "" until then. PDA_EVT_RADIO's key says what
 * changed: the app draws those parts again.
 *
 * The presets are the user's list of stations (the Radio app's, kept in PDA/radio/presets.json
 * on the card): an app may read them and add to them. pda_radio_preset: PDA_OK, or
 * PDA_E_NOENT past the end. pda_radio_preset_add: its index (it renames one at the same band
 * and frequency), PDA_E_INVAL, PDA_E_NOMEM (the list is full: PDA_RADIO_PRESETS_MAX) or
 * PDA_E_IO (no card). */
#define PDA_RADIO_PRESETS_MAX 40
#define PDA_RADIO_NAME_MAX    24 /* a preset's name with its 0, UTF-8 */
enum { /* bands */
       PDA_RADIO_FM = 1,
       PDA_RADIO_AM = 2, /* medium wave */
       PDA_RADIO_SW = 3, /* shortwave, 2.3-23 MHz */
       PDA_RADIO_LW = 4, /* longwave, 153-279 kHz */
};
enum { /* pda_radio_status_t.state */
       PDA_RADIO_OFF = 0,
       PDA_RADIO_STARTING = 1, /* the receiver is powering up */
       PDA_RADIO_TUNING = 2,
       PDA_RADIO_SEEKING = 3,
       PDA_RADIO_PLAYING = 4,
};
enum { /* PDA_EVT_RADIO's key: bits */
       PDA_RADIO_EV_STATE = 0x01,  /* state (or muted, or the sleep timer) */
       PDA_RADIO_EV_TUNED = 0x02,  /* band or frequency */
       PDA_RADIO_EV_SIGNAL = 0x04, /* strength, stereo */
       PDA_RADIO_EV_NAME = 0x08,   /* the station's name or identity (RDS) */
       PDA_RADIO_EV_TEXT = 0x10,   /* its radio text or programme type (RDS) */
       PDA_RADIO_EV_ERROR = 0x20,  /* it stopped: the receiver went away or stopped answering */
};
typedef struct {
    int32_t state;     /* PDA_RADIO_* */
    int32_t band;      /* PDA_RADIO_FM ... (the last one when off) */
    uint32_t khz;      /* the frequency (the last one when off) */
    int32_t rssi;      /* signal strength in dBuV, 0 if not known */
    int32_t snr;       /* signal to noise in dB */
    int32_t valid;     /* 1: a station, by the receiver's measure */
    int32_t stereo;    /* 1: FM in stereo */
    int32_t muted;     /* 1: muted (it still plays) */
    int32_t sleep_s;   /* seconds until the sleep timer stops it, -1 if none */
    int32_t pty;       /* RDS programme type 0-31 (0: none); names differ by region */
    uint32_t pi;       /* RDS station identity, 0 if none */
    char name[16];     /* RDS station name (up to 8 characters), "" if none */
    char text[72];     /* RDS radio text (up to 64 characters), "" if none */
    char owner[32];    /* the id of the app that started it ("" for the system) */
} pda_radio_status_t;
typedef struct {
    int32_t band;
    uint32_t khz;
    char name[PDA_RADIO_NAME_MAX];
} pda_radio_preset_t;
int pda_radio_play(int band, uint32_t khz);
int pda_radio_tune(uint32_t khz);  /* PDA_OK, PDA_E_INVAL, PDA_E_NOENT */
int pda_radio_seek(int direction); /* PDA_OK, PDA_E_NOENT */
int pda_radio_step(int direction); /* PDA_OK, PDA_E_NOENT */
void pda_radio_stop(void);
int pda_radio_status(pda_radio_status_t *out); /* PDA_OK, PDA_E_INVAL */
/* The band's lowest and highest frequency and its step, in the user's region: PDA_OK or
 * PDA_E_INVAL. */
int pda_radio_band(int band, uint32_t *lo, uint32_t *hi, uint32_t *step);
int pda_radio_preset_count(void);
int pda_radio_preset(int index, pda_radio_preset_t *out);
int pda_radio_preset_add(int band, uint32_t khz, const char *name);

/* ---- Revision 70 (2026-12-25): QR codes of any bytes -------------------------------------
 * A QR code control's (PDA_CTL_QR) contents as len bytes of any value, zeros too (one byte-mode
 * segment), for codes that are not text, such as a Matrix verification code. The code is made
 * at once, like pda_ctl_set_long_text's (~4 KB on the app heap); draw it again after. data NULL
 * or len 0 clears it. PDA_E_INVAL if id is not a QR code or len is negative, PDA_E_NOMEM if the
 * heap is full; more than PDA_QR_MAX bytes shows "Too long". */
int pda_ctl_set_qr_bytes(uint16_t id, const void *data, int len);

/* ---- Revision 71 (2026-12-28): the app's own notification sounds -------------------------
 * An app lists its sounds in manifest.json, and names the one its notifications play:
 *     "sounds": {
 *         "ping": "T240 O7 E16 B8",
 *         "bell": {"file": "sounds/bell.wav", "tune": "O6 C8 G4", "title": "Bell"}
 *     },
 *     "notify_sound": "ping"
 * A sound is a tune in pda_tune_play's notation (at most 64 notes are played; octaves 6 and 7
 * are loudest on a buzzer), or a WAV file in the package (16-bit PCM or IMA ADPCM, mono or
 * stereo, up to 48 kHz) played on the speaker or headphones, its "tune" standing in where it
 * can't be (a device with only a buzzer). Names: up to 32 bytes, no / \ : or ". "notify_sound"
 * may also name a system sound ("chime", "ping", ... "none"; docs/alert-sounds.md).
 * The user may choose another sound for the app's notifications in Settings ▸ Notifications,
 * or put it back to the app's own; their choice wins. Since revision 71, pda_sound
 * (PDA_SOUND_MESSAGE) plays the app's notification sound too.
 *
 * pda_notify_sound posts a notification as pda_notify does and plays a sound with it: sound is
 * a name in "sounds" (or a system sound's), NULL or "" for the app's "notify_sound" (the
 * system's message sound without one), or "none" for silence. A name not there plays the
 * app's default. Sound follows the user's choices as pda_sound does (vibration, the volume at 0,
 * Do Not Disturb's choice for the app). Returns PDA_OK, or PDA_E_INVAL as pda_notify does. */
int pda_notify_sound(const char *title, const char *text, const char *sound);

/* ---- Revision 72 (2026-12-29): more reminders ------------------------------------------------
 * Since revision 72 an app has PDA_REMINDERS_MAX reminder slots (0 .. 63), not PDA_REMINDERS
 * (0 .. 3): check pda_api_revision() >= 72 before using a slot above 3 (an older system answers
 * PDA_E_INVAL). The device keeps up to 1000 for all apps together (PDA_E_LIMIT past that). */
#define PDA_REMINDERS_MAX 64

#ifdef __cplusplus
}
#endif

#endif /* PDA_H */
