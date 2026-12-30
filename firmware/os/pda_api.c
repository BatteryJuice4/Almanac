/*
 * pda_api.c — sdk/include/pda.h on top of the UI toolkit and the OS.
 *
 * One app runs at a time, so its controls, menus and title live in static storage here,
 * reset by pda_rt_begin(). Nothing is allocated.
 */
#include "os/aout.h"
#include "os/applog.h"
#include "os/game.h"
#include "os/keyborrow.h"
#include "os/open.h"
#include "os/appnet.h"
#include "os/pda_docread.h"
#include "os/pda_media.h"
#include "os/pda_records.h"
#include "os/pda_rt.h"
#include "os/remind.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/amalloc.h"
#include "os/battery.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/sounds.h"
#include "os/app_perm.h"
#include "os/pda_mic.h"
#include "os/pda_play.h"
#include "os/pda_ble.h"
#include "os/part.h"
#include "os/scan_dlg.h"
#include "os/pda_radio.h"
#include "os/pda_speech.h"
#include "os/cam_proto.h"
#include "os/fs.h"
#include "os/gps.h"
#include "os/png_write.h"
#include "os/os.h"
#include "os/qr_act.h"
#include "os/tz.h"
#include "ui/grid.h"
#include "ui/say.h"
#include "ui/keyspots.h"
#include "ui/tiles.h"
#include "ui/timeline.h"
#include "ui/tokens.h"
#include "ui/steps.h"
#include "ui/section.h"
#include "ui/fieldcheck.h"
#include "ui/fieldrich.h"
#include "ui/toast.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "ui/form_more.h"
#include "ui/pick.h"
#include "os/tr.h"
#include "os/appset.h"
#include "os/lang.h"
#include "os/pkg.h"
#include "os/qrenc.h"
#include "os/image.h"
#include "os/jpeg.h"
#include "os/png.h"
#include "os/notify.h"
#include "ui/rich.h"
#include "ui/theme.h"

#define TAG "app"

/* ---- Per-app state --------------------------------------------------------------------- */

typedef struct {
    char text[PDA_TEXT_MAX + 1];
    uint8_t kind;     /* pda_ctl_kind_t */
    bool hidden;      /* by the app (pda_ctl_show); a tab may hide it too */
    bool no_time;     /* time selector: offers No Time */
    uint16_t tabs_id; /* on a tab of this tab row (0 = none) */
    int16_t tab;
    uint16_t checks_cap; /* check list: bytes at list.checks (on the app heap) */
    uint16_t split_id;   /* revision 27: on a side of this split (0 = none) */
    int8_t side;         /* 0 the list, 1 the details */
    int16_t sx, sy, sw, sh; /* its place and size in the side */
    int16_t fold_dy;        /* revision 59: moved up this far by closed sections above it */
    union {              /* by kind */
        ui_field_t field;
        ui_list_t list; /* list, popup, tabs */
        struct {
            ui_range_t range; /* slider, progress, stepper */
        };
        ui_scroll_t scroll;
        struct {
            ui_table_t table;
            pda_cell_fn cell;
            ui_grid_t *grid; /* revision 55: a grid's cells, on the app heap */
        };
        struct {
            ui_gadget_t gadget;
            pda_gadget_fn gdraw;
        };
        ui_bitmap_t bitmap;
        ui_pane_t pane;
        struct {
            int16_t year;
            int8_t month, day;
        } date;
        struct {
            int32_t first, last; /* day numbers (dt_days_from_civil) */
            int16_t max;         /* the longest range, 0: any */
        } dates;                 /* revision 62: a date range selector */
        struct {
            ui_chart_t chart;   /* its values on the app heap */
            uint16_t chart_cap; /* values room there */
        };
        ui_month_t month;
        int16_t minutes; /* time selector, -1 = no time */
        ui_rich_t rich;  /* text view: its text on the app heap */
        ui_image_t img;  /* image view: its picture and work memory on the app heap */
        struct {         /* QR code: its text and modules on the app heap */
            ui_qr_t qr;
            char *qr_text;
            uint16_t qr_len;
        };
        struct { /* revision 26: a countdown; its text is the slot's */
            int32_t cd_secs;   /* stopped: the time shown; running: at cd_start */
            uint64_t cd_start; /* hal_time_ms() when started */
            bool cd_run, cd_up;
        };
        struct { /* revision 26: a duration selector */
            int32_t dur_secs;
            bool dur_seconds;
        };
        ui_split_t split; /* revision 27 */
        ui_timeline_t *tl; /* revision 56: a timeline and its items, on the app heap */
        ui_tokens_t *tok;  /* revision 57: a token field and its tokens, on the app heap */
        ui_steps_t *steps; /* revision 58: step-by-step pages, on the app heap */
        ui_section_t *sec; /* revision 59: a folding section, on the app heap */
        ui_tiles_t *tiles; /* revision 67: tiles, on the app heap */
    };
    void *ctx;                   /* table, gadget */
    const char *const *row_menu; /* revision 15: list or table, borrowed from the app */
    uint16_t nrow_menu;
} slot_t;

typedef struct {
    char title[16];
    ui_menu_item_t items[PDA_MAX_MENU_ITEMS];
    char labels[PDA_MAX_MENU_ITEMS][24];
} menu_store_t;

/* The controls' tables, in PSRAM (hal_ctl_area()); s_cap is 0 if it is missing. */
static ui_widget_t *s_w;
static slot_t *s_slot;
static int s_cap;
static int s_sections; /* revision 59: sections made (folding only matters with some) */
_Static_assert(PDA_MAX_CONTROLS * (sizeof(ui_widget_t) + sizeof(slot_t)) + 8 <= HAL_CTL_AREA_BYTES,
               "the controls do not fit hal_ctl_area()");
static ui_form_t s_form;
static char s_title[32];
static menu_store_t s_menu_store[PDA_MAX_MENUS];
static ui_menu_t s_menus[PDA_MAX_MENUS];
static ui_menubar_t s_menubar;
static bool s_timer;
static uint64_t s_timer_at;  /* when the app's timer is due */
static uint64_t s_status_at; /* pda_status: when its line goes (0: none shown) */
static char s_dir[HAL_FS_PATH_MAX];
static int s_clip_depth;
static int s_app_w = PDA_SCREEN_W, s_app_h = PDA_SCREEN_H; /* this app's area */
static ui_rect_t s_saved_clip;
static pda_event_t s_gadget_pen; /* a pen event a gadget took, for the app */
static bool s_gadget_pending;

static void dates_text(slot_t *s); /* revision 62 */
static void media_remind(void);

/* Revision 60: field checks, on the app heap from the first check. */
struct check_s {
    uint16_t id;     /* 0: free */
    uint8_t flags;   /* UI_CHECK_* */
    bool armed;      /* checked from now on: the cursor left it, or pda_form_check */
    bool shown;      /* a problem drawn (and its strip) */
    int32_t min, max;
    char own[UI_CHECK_MSG];  /* the app's message, "" for none */
    char msg[UI_CHECK_MSG];  /* the problem shown */
};
typedef struct check_s check_t;
static void check_after_hook(ui_form_t *f, ui_widget_t *w);
static check_t *s_checks;
static uint16_t s_check_focus; /* the field with the cursor at the last look */
#define CHECKS_MAX 64

static void reset_form(void)
{
    if (!s_w) {
        size_t size = 0;
        uint8_t *a = hal_ctl_area(&size);
        size_t ws = (PDA_MAX_CONTROLS * sizeof(ui_widget_t) + 7u) & ~(size_t)7u;
        s_w = (ui_widget_t *)a;
        s_slot = (slot_t *)(a + ws);
        s_cap = size >= ws + PDA_MAX_CONTROLS * sizeof(slot_t) ? PDA_MAX_CONTROLS : 0;
    }
    memset(s_w, 0, (size_t)s_cap * sizeof(ui_widget_t));
    memset(s_slot, 0, (size_t)s_cap * sizeof(slot_t));
    s_title[0] = '\0';
    s_form = (ui_form_t){.title = NULL, .widgets = s_w, .count = 0, .track = -1};
    if (s_checks) { /* the controls went: their checks too */
        memset(s_checks, 0, sizeof(*s_checks) * CHECKS_MAX);
        s_form.field_after = check_after_hook;
    }
    s_check_focus = 0;
    ui_spots_clear();
}

/* pda_malloc: chunks from the app heap, which goes when the app stops. */
static amalloc_t s_mem;

static void *mem_grow(size_t n)
{
    return os_app_alloc(n);
}

void pda_rt_malloc_info(size_t *in_use, size_t *peak, size_t *spare)
{
    *in_use = s_mem.in_use;
    *peak = s_mem.peak;
    *spare = amalloc_spare(&s_mem);
}

static void (*s_memory_hook)(pda_memory_t *out);

void pda_rt_set_memory_hook(void (*hook)(pda_memory_t *out))
{
    s_memory_hook = hook;
}

/* Revision 46. */
int pda_memory(pda_memory_t *out)
{
    if (!out) {
        return PDA_E_INVAL;
    }
    if (s_memory_hook) {
        s_memory_hook(out);
        return 0;
    }
    /* pda_malloc's blocks, and what is left of the app heap for it to grow into (less what
     * the app's code and the system took). */
    size_t left = os_app_heap_free(), largest = amalloc_largest(&s_mem);
    out->used = (uint32_t)s_mem.in_use;
    out->peak = (uint32_t)s_mem.peak;
    out->total = (uint32_t)(s_mem.in_use + amalloc_spare(&s_mem) + left);
    out->largest = (uint32_t)(largest > left ? largest : left > 16 ? left - 16 : 0);
    return 0;
}

static char s_id[PKG_ID_MAX + 1]; /* the running app's id (settings pages) */
static char s_pkg_dir[HAL_FS_PATH_MAX]; /* its package (pda_rt_set_package_dir) */
static bool s_gps;         /* this app asked for the location */
static bool s_module_hold; /* this app talks to the module (pda_module_*) */
static bool s_module_baud; /* ... and changed its UART speed */

/* The app's string files (pda_tr), read on first use: its language's and its default's. */
typedef struct {
    bool tried;
    char *text;
    int len;
} strings_t;
static strings_t s_str[2];

void pda_rt_begin(const char *id, bool any_screen)
{
    amalloc_reset(&s_mem, mem_grow, 64 * 1024);
    s_checks = NULL; /* the last app's heap is gone */
    s_app_w = any_screen ? ui_app_width() : PDA_SCREEN_W;
    s_app_h = any_screen ? ui_app_height() : PDA_SCREEN_H;
    reset_form();
    ui_spots_reset();
    game_reset();
    keyborrow_clear();
    pda_menu_clear();
    ui_say_app_at = NULL; /* revision 77: asked only once the app says so */
    s_timer = false;
    s_sections = 0;
    snprintf(s_dir, sizeof(s_dir), "%s/%s", FS_APPDATA_DIR, id);
    snprintf(s_id, sizeof(s_id), "%s", id);
    const pkg_t *pk = pkg_find(id);
    applog_begin(id, pk ? pk->info.version : "");
    s_pkg_dir[0] = '\0';
    memset(s_str, 0, sizeof(s_str));
    remind_app_started(id); /* reminders that rang while it was closed: after its start() */
}

const char *pda_rt_id(void)
{
    return s_id;
}

void pda_rt_set_package_dir(const char *dir)
{
    snprintf(s_pkg_dir, sizeof(s_pkg_dir), "%s", dir ? dir : "");
}

const char *pda_rt_package_dir(void)
{
    return s_pkg_dir;
}

void pda_rt_end(void)
{
    applog_end();
    game_reset(); /* frames, tunes, maps and pictures (revision 66) */
    keyborrow_clear(); /* the buttons back to the system (revision 73) */
    ui_say_app_at = NULL; /* the screen reader asks nobody (revision 77) */
    ui_spots_reset();
    if (s_gps) {
        s_gps = false;
        gps_want(false); /* the GPS module off again, unless a track records */
    }
    if (s_module_baud) {
        s_module_baud = false;
        const exp_module_t *m = exp_module();
        if (m && exp_powered()) { /* the module's own speed again */
            if (m->baud && (m->flags & EXP_FLAG_UART)) {
                hal_exp_uart_open(m->baud);
            } else {
                hal_exp_uart_close();
            }
        }
    }
    if (s_module_hold) {
        s_module_hold = false;
        exp_app_hold(false);
    }
    /* Its requests and connections closed, its cookies saved. */
    appnet_app_stopped();
    pda_mic_app_stopped();
    pda_play_app_stopped();
    pda_docread_app_stopped();
    pda_media_app_stopped();
    pda_radio_app_stopped();
    pda_speech_app_stopped(); /* the voice's memory is the app's: before it goes */
    pda_ble_app_stopped();
    app_perm_app_stopped();
    os_app_busy(false);
    snd_stop(); /* its alarm */
    memset(s_str, 0, sizeof(s_str));
    amalloc_reset(&s_mem, mem_grow, 64 * 1024); /* the app heap is released next */
    os_set_timeout(-1);
    s_timer = false;
    s_status_at = 0;
    ui_progress_close();
    reset_form();
    pda_menu_clear();
}

const char *pda_rt_data_dir(void)
{
    return s_dir;
}

void pda_rt_clip_begin(void)
{
    if (s_clip_depth++ == 0) {
        s_saved_clip = ui_fb_get_clip();
        ui_rect_t app = {0, 0, (int16_t)s_app_w, (int16_t)s_app_h};
        ui_fb_set_clip(&app);
    }
}

void pda_rt_clip_end(void)
{
    if (s_clip_depth > 0 && --s_clip_depth == 0) {
        ui_fb_set_clip(&s_saved_clip);
    }
}

int pda_rt_clip_level(void)
{
    return s_clip_depth;
}

void pda_rt_clip_unwind(int level)
{
    if (level < 0) {
        level = 0;
    }
    if (s_clip_depth > level) {
        s_clip_depth = level + 1;
        pda_rt_clip_end(); /* at 0, also undoes clips set inside (a table's cell) */
    }
}

/* ---- Version, colors ------------------------------------------------------------------- */

uint32_t pda_api_version(void)
{
    return PDA_API_VERSION;
}

uint32_t pda_api_revision(void)
{
    return PDA_API_REVISION;
}

bool pda_color_mode(void)
{
    return ui_theme_is_color();
}

void pda_screen(pda_screen_t *out)
{
    const hal_lcd_info_t *lcd = hal_lcd_info();
    *out = (pda_screen_t){(int16_t)s_app_w, (int16_t)s_app_h, lcd->pitch_um,
                          (uint8_t)(lcd->color ? PDA_SCREEN_COLOR : 0), 0};
}

static ui_color_t color(pda_color_t c)
{
    static const ui_role_t roles[] = {
        UI_ROLE_FORM_BG,   UI_ROLE_TEXT,        UI_ROLE_FRAME,      UI_ROLE_ACCENT,
        UI_ROLE_SELECT_BG, UI_ROLE_SELECT_TEXT, UI_ROLE_FIELD_LINE, UI_ROLE_INK,
        UI_ROLE_TITLE_BG,  UI_ROLE_TITLE_TEXT,
    };
    if (c >= PDA_ROLE_BG) {
        unsigned i = (unsigned)(c - PDA_ROLE_BG);
        return ui_role(i < sizeof(roles) / sizeof(roles[0]) ? roles[i] : UI_ROLE_TEXT);
    }
    return (ui_color_t)(c & 7u);
}

static const ui_font_t *font(pda_font_t f)
{
    switch (f) {
    case PDA_FONT_BOLD:
        return &ui_font_bold;
    case PDA_FONT_LARGE:
        return &ui_font_large;
    case PDA_FONT_SMALL:
        return &ui_font_small;
    default:
        return &ui_font_std;
    }
}

/* ---- Drawing (always clipped to the app area) ------------------------------------------ */

#define DRAW(stmt)                                                                                 \
    do {                                                                                           \
        pda_rt_clip_begin();                                                                       \
        stmt;                                                                                      \
        pda_rt_clip_end();                                                                         \
    } while (0)

/* Keeps huge sizes from overflowing the int16 rectangles. */
static int lim(int v)
{
    return v < -1000 ? -1000 : v > 1000 ? 1000 : v;
}

void pda_clear(pda_color_t c)
{
    DRAW(ui_fb_fill_rect(0, 0, s_app_w, s_app_h, color(c)));
}

void pda_pixel(int x, int y, pda_color_t c)
{
    DRAW(ui_fb_set_pixel(lim(x), lim(y), color(c)));
}

void pda_line(int x0, int y0, int x1, int y1, pda_color_t c)
{
    DRAW(ui_fb_line(lim(x0), lim(y0), lim(x1), lim(y1), color(c)));
}

void pda_rect(int x, int y, int w, int h, pda_color_t c)
{
    if (w > 0 && h > 0) {
        DRAW(ui_fb_rect(lim(x), lim(y), lim(w), lim(h), color(c)));
    }
}

void pda_fill_rect(int x, int y, int w, int h, pda_color_t c)
{
    if (w > 0 && h > 0) {
        DRAW(ui_fb_fill_rect(lim(x), lim(y), lim(w), lim(h), color(c)));
    }
}

void pda_round_rect(int x, int y, int w, int h, int radius, pda_color_t c)
{
    if (w > 0 && h > 0) {
        int r = radius < 0 ? 0 : radius > 8 ? 8 : radius;
        DRAW(ui_draw_round_rect(ui_rect(lim(x), lim(y), lim(w), lim(h)), r, color(c)));
    }
}

void pda_fill_round_rect(int x, int y, int w, int h, int radius, pda_color_t c)
{
    if (w > 0 && h > 0) {
        int r = radius < 0 ? 0 : radius > 8 ? 8 : radius;
        DRAW(ui_fill_round_rect(ui_rect(lim(x), lim(y), lim(w), lim(h)), r, color(c)));
    }
}

void pda_fill_circle(int cx, int cy, int r, pda_color_t c)
{
    if (r >= 0) {
        DRAW(ui_fill_circle(lim(cx), lim(cy), r > 300 ? 300 : r, color(c)));
    }
}

void pda_bitmap(int x, int y, int w, int h, const uint8_t *bits, pda_color_t c)
{
    if (bits && w > 0 && h > 0 && w <= 1000 && h <= 1000) {
        DRAW(ui_fb_bitmap(lim(x), lim(y), bits, w, h, (w + 7) / 8, color(c)));
    }
}

int pda_text(pda_font_t f, int x, int y, const char *s, pda_color_t c)
{
    int end = x;
    if (s) {
        DRAW(end = ui_text_draw(font(f), lim(x), lim(y), s, color(c)));
    }
    return end;
}

int pda_text_width(pda_font_t f, const char *s)
{
    return s ? ui_text_width(font(f), s) : 0;
}

int pda_font_height(pda_font_t f)
{
    return font(f)->line_height;
}

void pda_title(const char *title)
{
    snprintf(s_title, sizeof(s_title), "%s", title ? title : "");
    s_form.title = s_title[0] ? s_title : NULL;
    if (s_form.title) {
        DRAW(ui_draw_title(s_title));
    }
}

/* ---- Controls -------------------------------------------------------------------------- */

static int find(uint16_t id)
{
    for (int i = 0; i < s_form.count; i++) {
        if (s_w[i].id == id && id != 0) {
            return i;
        }
    }
    return -1;
}

static int new_slot(uint16_t id)
{
    if (id == 0) {
        return PDA_E_INVAL;
    }
    if (find(id) >= 0) {
        return PDA_E_EXIST;
    }
    for (int i = 0; i < s_form.count; i++) {
        if (s_w[i].id == 0) {
            return i; /* reuse a removed one */
        }
    }
    if (s_form.count >= s_cap) {
        return PDA_E_LIMIT;
    }
    return s_form.count++;
}

static ui_rect_t clamp_rect(int x, int y, int w, int h)
{
    x = x < 0 ? 0 : x > s_app_w - 1 ? s_app_w - 1 : x;
    y = y < 0 ? 0 : y > s_app_h - 1 ? s_app_h - 1 : y;
    w = w < 1 ? 1 : w > s_app_w - x ? s_app_w - x : w;
    h = h < 1 ? 1 : h > s_app_h - y ? s_app_h - y : h;
    return ui_rect(x, y, w, h);
}

/* A control's text kept: at most PDA_TEXT_MAX bytes, cut on a character's edge; a longer one
 * is news for the language check (ui_note_cut, width -1). */
static void put_text(char out[PDA_TEXT_MAX + 1], const char *text, int x, int y)
{
    text = text ? text : "";
    size_t n = strlen(text);
    if (n > PDA_TEXT_MAX) {
        ui_note_cut(text, -1, x, y, -1);
        n = PDA_TEXT_MAX;
        while (n > 0 && ((unsigned char)text[n] & 0xC0u) == 0x80u) {
            n--; /* not in the middle of a character */
        }
    }
    memcpy(out, text, n);
    out[n] = '\0';
}

int pda_ctl_add(uint16_t id, pda_ctl_kind_t kind, int x, int y, int w, int h, const char *text,
                unsigned flags)
{
    static const uint8_t kinds[] = {UI_LABEL,   UI_BUTTON,   UI_PUSH,     UI_CHECK,  UI_FIELD,
                                    UI_LIST,    UI_POPUP,    UI_REPEAT,   UI_SCROLL, UI_TABLE,
                                    UI_GADGET,  UI_SELECTOR, UI_SELECTOR, UI_SLIDER, UI_PROGRESS,
                                    UI_STEPPER, UI_TABS,     UI_BITMAP,   UI_CHART,  UI_ICON,
                                    UI_MONTH,   UI_KEYPAD,   UI_SKETCH,   UI_PANE,
                                    UI_RICH,    UI_QR,       UI_IMAGE,    UI_SELECTOR,
                                    UI_LABEL,   UI_SPLIT,    UI_TABLE,    UI_GADGET,
                                    UI_GADGET,  UI_GADGET,  UI_GADGET,  UI_SELECTOR,
                                    UI_GADGET};
    if ((unsigned)kind >= sizeof(kinds) || kind == PDA_CTL_FIELD || kind == PDA_CTL_TABLE ||
        kind == PDA_CTL_GADGET || kind == PDA_CTL_GRID || kind == PDA_CTL_TIMELINE ||
        kind == PDA_CTL_TOKENS || kind == PDA_CTL_STEPS || kind == PDA_CTL_SECTION ||
        kind == PDA_CTL_TILES) {
        return PDA_E_INVAL; /* their own functions */
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    put_text(s->text, text, x, y);
    ui_widget_t *wd = &s_w[i];
    *wd =
        (ui_widget_t){.id = id, .kind = kinds[kind], .r = clamp_rect(x, y, w, h), .text = s->text};
    if (flags & PDA_CTL_F_CENTER) {
        wd->flags |= UI_F_CENTER;
    }
    if (flags & PDA_CTL_F_RIGHT) {
        wd->flags |= UI_F_RIGHT;
    }
    if (flags & PDA_CTL_F_NOFRAME) {
        wd->flags |= UI_F_NOFRAME;
    }
    s->kind = (uint8_t)kind;
    if (flags & PDA_CTL_F_NO_TIME) {
        s->no_time = true;
    }
    switch (kind) {
    case PDA_CTL_LIST:
    case PDA_CTL_POPUP:
    case PDA_CTL_TABS:
        s->list.sel = kind == PDA_CTL_LIST ? -1 : 0;
        wd->data = &s->list;
        if (kind == PDA_CTL_POPUP) {
            wd->text = s->text; /* shows the choice once items are set */
        }
        break;
    case PDA_CTL_SLIDER:
    case PDA_CTL_PROGRESS:
    case PDA_CTL_STEPPER:
        s->range = (ui_range_t){0, 0, 100, 1};
        wd->data = &s->range;
        break;
    case PDA_CTL_SCROLL:
        s->scroll = (ui_scroll_t){0, 0, 0, 1};
        wd->data = &s->scroll;
        break;
    case PDA_CTL_BITMAP:
        wd->data = &s->bitmap;
        break;
    case PDA_CTL_PANE:
        s->pane = (ui_pane_t){{0, 0, 0, 1}};
        wd->data = &s->pane;
        break;
    case PDA_CTL_TEXTVIEW:
        s->rich = (ui_rich_t){.height = -1, .bar = -1};
        wd->data = &s->rich;
        break;
    case PDA_CTL_QR:
        wd->data = &s->qr; /* no code until it has text */
        break;
    case PDA_CTL_PICTURE:
        s->img = (ui_image_t){0};
        wd->data = &s->img; /* no picture until one is set */
        break;
    case PDA_CTL_SKETCH: { /* its ink, on the app heap */
        int iw = wd->r.w - 2, ih = wd->r.h - 2;
        iw = iw < 1 ? 1 : iw;
        ih = ih < 1 ? 1 : ih;
        uint16_t stride = (uint16_t)((iw + 7) / 8);
        uint8_t *bits = amalloc(&s_mem, (size_t)stride * (size_t)ih);
        if (!bits) {
            pda_ctl_remove(id);
            return PDA_E_NOMEM;
        }
        memset(bits, 0, (size_t)stride * (size_t)ih);
        s->bitmap = (ui_bitmap_t){bits, (int16_t)iw, (int16_t)ih, stride};
        wd->data = &s->bitmap;
        break;
    }
    case PDA_CTL_CHART:
        wd->data = &s->chart; /* no values yet: the axes only */
        break;
    case PDA_CTL_ICON:
        s->range = (ui_range_t){0, 0, (int16_t)(ui_sysicon_count - 1), 1};
        wd->data = &s->range;
        break;
    case PDA_CTL_MONTH: {
        dt_t t;
        dt_from_secs(tz_now(), &t);
        s->month =
            (ui_month_t){.year = (int16_t)t.year, .month = (int8_t)t.month, .day = (int8_t)t.day};
        wd->data = &s->month;
        break;
    }
    case PDA_CTL_DATE: {
        dt_t t;
        dt_from_secs(tz_now(), &t);
        pda_ctl_set_date(id, t.year, t.month, t.day);
        break;
    }
    case PDA_CTL_DATE_RANGE: { /* revision 62: today, one day */
        int32_t today = dt_day_of(tz_now());
        s->dates.first = s->dates.last = today;
        dates_text(s);
        break;
    }
    case PDA_CTL_TIME:
        s->minutes = -1;
        pda_ctl_set_value(id, s->no_time ? -1 : 9 * 60);
        break;
    case PDA_CTL_DURATION:
    case PDA_CTL_COUNTDOWN:
        pda_ctl_set_value(id, 0); /* "0 min", "0:00" */
        break;
    case PDA_CTL_SPLIT:
        wd->data = &s->split; /* the list shown first */
        break;
    default:
        break;
    }
    return PDA_OK;
}

/* ---- Revision 26: durations and countdowns ---- */

static void split_layout(int si);

static slot_t *slot_of(uint16_t id, int kind);

static int32_t cd_now(const slot_t *s)
{
    if (!s->cd_run) {
        return s->cd_secs;
    }
    int32_t gone = (int32_t)((hal_time_ms() - s->cd_start) / 1000);
    int32_t v = s->cd_up ? s->cd_secs + gone : s->cd_secs - gone;
    return v < 0 ? 0 : v > PDA_DURATION_MAX ? PDA_DURATION_MAX : v;
}

/* Its text, "4:59" or "1:02:03"; true if that changed. */
static bool cd_text(slot_t *s)
{
    int32_t v = cd_now(s);
    char t[sizeof(s->text)];
    if (v >= 3600) {
        snprintf(t, sizeof(t), "%d:%02d:%02d", (int)(v / 3600), (int)(v / 60 % 60), (int)(v % 60));
    } else {
        snprintf(t, sizeof(t), "%d:%02d", (int)(v / 60), (int)(v % 60));
    }
    if (!strcmp(t, s->text)) {
        return false;
    }
    memcpy(s->text, t, sizeof(t));
    return true;
}

static void dur_text(slot_t *s)
{
    ui_duration_text(s->dur_secs, s->dur_seconds, s->text, (int)sizeof(s->text));
}

/* When the next running countdown's shown second ends (0: none runs). */
static uint64_t cd_due(void)
{
    uint64_t due = 0, now = hal_time_ms();
    for (int i = 0; i < s_form.count; i++) {
        slot_t *s = &s_slot[i];
        if (s->kind == PDA_CTL_COUNTDOWN && s->cd_run) {
            uint64_t next = s->cd_start + ((now - s->cd_start) / 1000 + 1) * 1000;
            due = !due || next < due ? next : due;
        }
    }
    return due;
}

/* Each running countdown shows its time now; one that reached 0 stops, and its id comes
 * back (0: none) for its event. */
static uint16_t cd_tick(void)
{
    uint16_t done = 0;
    for (int i = 0; i < s_form.count; i++) {
        slot_t *s = &s_slot[i];
        if (s->kind != PDA_CTL_COUNTDOWN || !s->cd_run) {
            continue;
        }
        if (cd_text(s)) {
            DRAW(ui_form_draw_widget(&s_form, s_w[i].id));
        }
        if (!s->cd_up && cd_now(s) == 0 && !done) {
            s->cd_run = false;
            s->cd_secs = 0;
            done = s_w[i].id;
        }
    }
    return done;
}

static void arm_timeout(void);

int pda_ctl_set_running(uint16_t id, bool run)
{
    slot_t *s = slot_of(id, PDA_CTL_COUNTDOWN);
    if (!s) {
        return PDA_E_INVAL;
    }
    if (run && !s->cd_run) {
        s->cd_start = hal_time_ms();
        s->cd_run = s->cd_up || s->cd_secs > 0; /* nothing left to count down */
    } else if (!run && s->cd_run) {
        s->cd_secs = cd_now(s);
        s->cd_run = false;
    }
    arm_timeout();
    return PDA_OK;
}

int pda_ctl_get_running(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_COUNTDOWN);
    return s ? (s->cd_run ? 1 : 0) : PDA_E_INVAL;
}

/* The OS's picker over the whole screen, like the date and time pickers. */
static bool pick_duration(const char *title, int32_t *secs, bool with_seconds)
{
    ui_rect_t clip = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    bool ok = ui_pick_duration(title, secs, with_seconds);
    ui_fb_set_clip(&clip);
    return ok;
}

int pda_prompt_duration(const char *title, int32_t *seconds, bool with_seconds)
{
    if (!seconds) {
        return PDA_E_INVAL;
    }
    int32_t v = *seconds < 0 ? 0 : *seconds > PDA_DURATION_MAX ? PDA_DURATION_MAX : *seconds;
    if (!pick_duration(title && *title ? title : "Choose a Length", &v, with_seconds)) {
        return 0;
    }
    *seconds = v;
    return 1;
}

/* ---- Revision 3 ---- */

static slot_t *slot_of(uint16_t id, int kind)
{
    int i = find(id);
    return i >= 0 && (kind < 0 || s_slot[i].kind == kind) ? &s_slot[i] : NULL;
}

/* A table or a grid (revision 55), which is a table the system fills. */
static slot_t *table_of(uint16_t id)
{
    slot_t *s = slot_of(id, -1);
    return s && (s->kind == PDA_CTL_TABLE || s->kind == PDA_CTL_GRID) ? s : NULL;
}

static slot_t *grid_of(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_GRID);
    return s && s->grid ? s : NULL;
}

/* The widget of slot s. */
static ui_widget_t *widget_of(const slot_t *s)
{
    return &s_w[s - s_slot];
}

static uint16_t s_grid_typing; /* the grid tapped last: what is written goes into it */
static int g_row, g_col; /* the cell a grid's news is about */

static bool grid_shown(uint16_t id)
{
    int i = find(id);
    return i >= 0 && !(s_w[i].flags & UI_F_HIDDEN);
}

/* What a grid did, for the app: PDA_EVT_CONTROL with value = row, x = column, key 1 when the
 * user changed the cell's text (0: the current cell moved). */
static bool grid_news(slot_t *g, int what, pda_event_t *out)
{
    uint16_t id = widget_of(g)->id;
    s_grid_typing = id;
    if (what == UI_GRID_NOTHING) {
        return false;
    }
    out->type = PDA_EVT_CONTROL;
    out->id = id;
    if (what == UI_GRID_CHANGED) {
        out->value = (int16_t)g_row;
        out->x = (int16_t)g_col;
        out->key = 1;
    } else {
        out->value = g->grid->cur_row;
        out->x = g->grid->cur_col;
        out->key = 0;
    }
    return true;
}

int pda_ctl_set_range(uint16_t id, int min, int max, int step)
{
    int i = find(id);
    if (i < 0 || min > max || step < 1 || min < -32768 || max > 32767 || step > 32767) {
        return PDA_E_INVAL;
    }
    slot_t *s = &s_slot[i];
    if (s->kind == PDA_CTL_SLIDER || s->kind == PDA_CTL_PROGRESS || s->kind == PDA_CTL_STEPPER) {
        s->range.min = (int16_t)min;
        s->range.max = (int16_t)max;
        s->range.step = (int16_t)step;
        s->range.value = (int16_t)(s->range.value < min   ? min
                                   : s->range.value > max ? max
                                                          : s->range.value);
        return PDA_OK;
    }
    if (s->kind == PDA_CTL_CHART) { /* min == max: from the values */
        s->chart.min = (int16_t)min;
        s->chart.max = (int16_t)max;
        return PDA_OK;
    }
    if (s->kind == PDA_CTL_SCROLL) {
        int v = s->scroll.value < min ? min : s->scroll.value > max ? max : s->scroll.value;
        s->scroll = (ui_scroll_t){(int16_t)v, (int16_t)min, (int16_t)max, (int16_t)step};
        return PDA_OK;
    }
    return PDA_E_INVAL;
}

static void date_text(slot_t *s)
{
    dt_format_date_short(s->date.year, s->date.month, s->date.day, s->text, sizeof(s->text));
}

/* ---- Revision 62: date ranges ---- */

/* YYYYMMDD to a day number; false if it is no date from 1970 to 2099. */
static bool ymd_days(int ymd, int32_t *days)
{
    int y = ymd / 10000, m = ymd / 100 % 100, d = ymd % 100;
    if (y < 1970 || y > 2099 || m < 1 || m > 12 || d < 1 || d > dt_days_in_month(y, m)) {
        return false;
    }
    *days = dt_days_from_civil(y, m, d);
    return true;
}

static int days_ymd(int32_t days)
{
    int y, m, d;
    dt_civil_from_days(days, &y, &m, &d);
    return y * 10000 + m * 100 + d;
}

static void dates_text(slot_t *s)
{
    int y, m, d;
    char a[16], b[16];
    dt_civil_from_days(s->dates.first, &y, &m, &d);
    dt_format_date_short(y, m, d, a, sizeof(a));
    if (s->dates.last == s->dates.first) {
        snprintf(s->text, sizeof(s->text), "%s", a);
        return;
    }
    dt_civil_from_days(s->dates.last, &y, &m, &d);
    dt_format_date_short(y, m, d, b, sizeof(b));
    snprintf(s->text, sizeof(s->text), "%s \xE2\x80\x93 %s", a, b); /* an en dash */
}

int pda_ctl_set_date_range(uint16_t id, int first, int last, int max_days)
{
    slot_t *s = slot_of(id, PDA_CTL_DATE_RANGE);
    int32_t a, b;
    if (!s || !ymd_days(first, &a) || !ymd_days(last, &b) || b < a || max_days < 0 ||
        max_days > 32767 || (max_days && b - a + 1 > max_days)) {
        return PDA_E_INVAL;
    }
    s->dates.first = a;
    s->dates.last = b;
    s->dates.max = (int16_t)max_days;
    dates_text(s);
    if (grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    return PDA_OK;
}

int pda_ctl_get_date_range(uint16_t id, int *first, int *last)
{
    slot_t *s = slot_of(id, PDA_CTL_DATE_RANGE);
    if (!s) {
        return PDA_E_INVAL;
    }
    if (first) {
        *first = days_ymd(s->dates.first);
    }
    if (last) {
        *last = days_ymd(s->dates.last);
    }
    return PDA_OK;
}

static bool pick_range(const char *title, int32_t *a, int32_t *b, int max)
{
    ui_rect_t clip = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    bool ok = ui_pick_date_range(title && *title ? title : tr("Dates"), a, b, max);
    ui_fb_set_clip(&clip);
    media_remind();
    return ok;
}

int pda_prompt_date_range(const char *title, int *first, int *last, int max_days)
{
    int32_t a, b;
    if (!first || !last || !ymd_days(*first, &a) || !ymd_days(*last, &b) || max_days < 0) {
        return PDA_E_INVAL;
    }
    if (!pick_range(title, &a, &b, max_days)) {
        return 0;
    }
    *first = days_ymd(a);
    *last = days_ymd(b);
    return 1;
}

int pda_date_add(int date, int days)
{
    int32_t a;
    if (!ymd_days(date, &a) || days < -100000 || days > 100000) {
        return PDA_E_INVAL;
    }
    int32_t n = a + days;
    if (n < dt_days_from_civil(1970, 1, 1) || n > dt_days_from_civil(2099, 12, 31)) {
        return PDA_E_INVAL;
    }
    return days_ymd(n);
}

int pda_days_between(int a, int b)
{
    int32_t x, y;
    if (!ymd_days(a, &x) || !ymd_days(b, &y)) {
        return PDA_E_INVAL;
    }
    return (int)(y - x);
}

static void time_text(slot_t *s)
{
    if (s->minutes < 0) {
        snprintf(s->text, sizeof(s->text), "No Time");
    } else {
        dt_format_time(s->minutes / 60, s->minutes % 60, s->text, sizeof(s->text));
    }
}

int pda_ctl_set_date(uint16_t id, int year, int month, int day)
{
    slot_t *s = slot_of(id, PDA_CTL_DATE);
    slot_t *m = s ? NULL : slot_of(id, PDA_CTL_MONTH);
    if ((!s && !m) || year < 1970 || year > 2099 || month < 1 || month > 12 || day < 1 ||
        day > dt_days_in_month(year, month)) {
        return PDA_E_INVAL;
    }
    if (m) { /* revision 9: a month calendar; another month has no marks */
        if (m->month.year != year || m->month.month != month) {
            m->month.marks = 0;
        }
        m->month.year = (int16_t)year;
        m->month.month = (int8_t)month;
        m->month.day = (int8_t)day;
        return PDA_OK;
    }
    s->date.year = (int16_t)year;
    s->date.month = (int8_t)month;
    s->date.day = (int8_t)day;
    date_text(s);
    return PDA_OK;
}

int pda_ctl_get_date(uint16_t id, int *year, int *month, int *day)
{
    slot_t *s = slot_of(id, PDA_CTL_DATE);
    slot_t *m = s ? NULL : slot_of(id, PDA_CTL_MONTH);
    if ((!s && !m) || !year || !month || !day) {
        return PDA_E_INVAL;
    }
    if (m) {
        *year = m->month.year;
        *month = m->month.month;
        *day = m->month.day;
        return PDA_OK;
    }
    *year = s->date.year;
    *month = s->date.month;
    *day = s->date.day;
    return PDA_OK;
}

static void gadget_draw(ui_widget_t *w)
{
    slot_t *s = &s_slot[w - s_w];
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (s->gdraw) {
        s->gdraw(w->id, w->r.x, w->r.y, w->r.w, w->r.h, s->ctx);
    }
}

/* The gadget's pen events go to the app as pen events carrying its id. */
static bool gadget_handle(ui_widget_t *w, const evt_t *e)
{
    s_gadget_pen = (pda_event_t){.x = e->pen.x, .y = e->pen.y, .id = w->id, .time_ms = e->time_ms};
    s_gadget_pen.type = e->type == EVT_PEN_DOWN   ? PDA_EVT_PEN_DOWN
                        : e->type == EVT_PEN_MOVE ? PDA_EVT_PEN_MOVE
                                                  : PDA_EVT_PEN_UP;
    s_gadget_pending = true;
    return true;
}

int pda_ctl_gadget(uint16_t id, int x, int y, int w, int h, pda_gadget_fn draw, void *ctx)
{
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_GADGET;
    s->gadget = (ui_gadget_t){gadget_draw, gadget_handle};
    s->gdraw = draw;
    s->ctx = ctx;
    s_w[i] =
        (ui_widget_t){.id = id, .kind = UI_GADGET, .r = clamp_rect(x, y, w, h), .data = &s->gadget};
    return PDA_OK;
}

static void table_cell(void *ctx, int row, int col, ui_rect_t r, bool selected)
{
    slot_t *s = ctx;
    if (s->cell) {
        s->cell(s_w[s - s_slot].id, row, col, r.x, r.y, r.w, r.h, selected, s->ctx);
    }
}

int pda_ctl_table(uint16_t id, int x, int y, int w, int h, int rows, int cols, int row_h,
                  const uint8_t *col_w, pda_cell_fn draw, void *ctx)
{
    if (rows < 0 || rows > 32767 || cols < 1 || cols > 32 || row_h < 6 || row_h > 120) {
        return PDA_E_INVAL;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_TABLE;
    s->table = (ui_table_t){.rows = (int16_t)rows,
                            .cols = (int16_t)cols,
                            .sel = -1,
                            .sort_col = -1,
                            .row_h = (uint8_t)row_h,
                            .col_w = col_w,
                            .draw_cell = table_cell,
                            .ctx = s};
    s->cell = draw;
    s->ctx = ctx;
    s_w[i] =
        (ui_widget_t){.id = id, .kind = UI_TABLE, .r = clamp_rect(x, y, w, h), .data = &s->table};
    return PDA_OK;
}

int pda_ctl_grid(uint16_t id, int x, int y, int w, int h, int rows, int cols, int max_rows,
                 const uint8_t *col_w)
{
    max_rows = max_rows > 0 ? max_rows : rows;
    if (cols < 1 || cols > PDA_GRID_MAX_COLS || rows < 0 || rows > max_rows ||
        max_rows * cols > PDA_GRID_MAX_CELLS) {
        return PDA_E_INVAL;
    }
    ui_grid_t *g = os_app_alloc_raw(sizeof(*g));
    char *cells = os_app_alloc_raw((size_t)ui_grid_bytes(max_rows, cols));
    if (!g || !cells) {
        return PDA_E_NOMEM;
    }
    ui_grid_init(g, cells, rows, cols, max_rows);
    int rc = pda_ctl_table(id, x, y, w, h, rows, cols, pda_font_height(PDA_FONT_STD) + 3, col_w,
                           NULL, NULL);
    if (rc < 0) {
        return rc;
    }
    slot_t *s = slot_of(id, PDA_CTL_TABLE);
    s->kind = PDA_CTL_GRID;
    s->grid = g;
    s->table.draw_cell = ui_grid_draw_cell;
    s->table.ctx = g;
    return PDA_OK;
}

int pda_grid_set(uint16_t id, int row, int col, const char *text)
{
    slot_t *s = grid_of(id);
    if (!s || !ui_grid_set(s->grid, row, col, text)) {
        return PDA_E_INVAL;
    }
    ui_rect_t r = ui_table_cell_rect(widget_of(s), row, col);
    if (r.w > 0 && grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    return PDA_OK;
}

int pda_grid_get(uint16_t id, int row, int col, char *out, int cap)
{
    slot_t *s = grid_of(id);
    if (!s || row < 0 || row >= s->grid->rows || col < 0 || col >= s->grid->cols || !out ||
        cap < 1) {
        return PDA_E_INVAL;
    }
    return snprintf(out, (size_t)cap, "%s", ui_grid_get(s->grid, row, col));
}

/* After the rows changed: the table follows, drawn again. */
static int grid_rows_changed(slot_t *s, bool ok)
{
    if (!ok) {
        return PDA_E_INVAL;
    }
    s->table.rows = s->grid->rows;
    if (s->table.top > 0 && s->table.top >= s->table.rows) {
        s->table.top = (int16_t)(s->table.rows > 0 ? s->table.rows - 1 : 0);
    }
    ui_form_sync_scrollbars(&s_form);
    if (grid_shown(widget_of(s)->id)) {
        DRAW(ui_form_draw_widget(&s_form, widget_of(s)->id));
    }
    return s->grid->rows;
}

int pda_grid_set_rows(uint16_t id, int rows)
{
    slot_t *s = grid_of(id);
    return s ? grid_rows_changed(s, ui_grid_set_rows(s->grid, rows)) : PDA_E_INVAL;
}

int pda_grid_rows(uint16_t id)
{
    slot_t *s = grid_of(id);
    return s ? s->grid->rows : PDA_E_INVAL;
}

int pda_grid_insert_row(uint16_t id, int row)
{
    slot_t *s = grid_of(id);
    return s ? grid_rows_changed(s, ui_grid_insert_row(s->grid, row)) : PDA_E_INVAL;
}

int pda_grid_delete_row(uint16_t id, int row)
{
    slot_t *s = grid_of(id);
    return s ? grid_rows_changed(s, ui_grid_delete_row(s->grid, row)) : PDA_E_INVAL;
}

int pda_grid_set_cursor(uint16_t id, int row, int col)
{
    slot_t *s = grid_of(id);
    if (!s || row < -1 || row >= s->grid->rows || col < -1 || col >= s->grid->cols) {
        return PDA_E_INVAL;
    }
    if (row < 0 || col < 0) {
        row = col = -1;
    }
    s->grid->cur_row = (int16_t)row;
    s->grid->cur_col = (int16_t)col;
    if (row >= 0) {
        ui_table_show_row(widget_of(s), row);
        s_grid_typing = id;
    }
    if (grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    return PDA_OK;
}

int pda_grid_get_cursor(uint16_t id, int *row, int *col)
{
    slot_t *s = grid_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    if (row) {
        *row = s->grid->cur_row;
    }
    if (col) {
        *col = s->grid->cur_col;
    }
    return PDA_OK;
}

int pda_grid_lock_column(uint16_t id, int col, bool locked)
{
    slot_t *s = grid_of(id);
    if (!s || col < 0 || col >= s->grid->cols) {
        return PDA_E_INVAL;
    }
    s->grid->locked = (uint16_t)(locked ? s->grid->locked | (1u << col)
                                        : s->grid->locked & ~(1u << col));
    return PDA_OK;
}

/* ---- Revision 56: day timelines ---- */

static slot_t *tl_of(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_TIMELINE);
    return s && s->tl ? s : NULL;
}

static void tl_redraw(slot_t *s)
{
    if (grid_shown(widget_of(s)->id)) {
        DRAW(ui_form_draw_widget(&s_form, widget_of(s)->id));
    }
}

/* The time now in minutes from midnight. */
static int tl_now_min(void)
{
    int64_t t = tz_now();
    int64_t d = t % 86400;
    return (int)((d < 0 ? d + 86400 : d) / 60);
}

int pda_ctl_timeline(uint16_t id, int x, int y, int w, int h, int first_hour, int last_hour,
                     int step, int flags)
{
    if (first_hour < 0 || last_hour > 24 || first_hour >= last_hour || step < 1 || step > 120 ||
        (flags & ~(PDA_TL_NOW | PDA_TL_MOVE))) {
        return PDA_E_INVAL;
    }
    ui_timeline_t *t = os_app_alloc_raw(sizeof(*t));
    ui_tl_item_t *items = os_app_alloc_raw(sizeof(ui_tl_item_t) * UI_TL_MAX);
    if (!t || !items) {
        return PDA_E_NOMEM;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_TIMELINE;
    ui_timeline_init(t, items, first_hour, last_hour, step, flags);
    if (flags & PDA_TL_NOW) {
        t->now_min = (int16_t)tl_now_min();
    }
    s->tl = t;
    s_w[i] = (ui_widget_t){.id = id, .kind = UI_GADGET, .r = clamp_rect(x, y, w, h),
                           .data = &t->gadget};
    arm_timeout();
    return PDA_OK;
}

static bool tl_item_ok(int start, int end, const char *title)
{
    return start >= 0 && end <= 1440 && start < end && (!title || strlen(title) <= PDA_TIMELINE_TITLE_MAX);
}

static void tl_put(ui_tl_item_t *it, int start, int end, const char *title, int flags)
{
    it->start = (int16_t)start;
    it->end = (int16_t)end;
    it->flags = (uint8_t)(flags & (UI_TL_MARK | UI_TL_FIXED));
    snprintf(it->title, sizeof(it->title), "%s", title ? title : "");
}

int pda_timeline_add(uint16_t id, int start, int end, const char *title, int flags)
{
    slot_t *s = tl_of(id);
    if (!s || !tl_item_ok(start, end, title)) {
        return PDA_E_INVAL;
    }
    ui_timeline_t *t = s->tl;
    if (t->n >= UI_TL_MAX) {
        return PDA_E_LIMIT;
    }
    tl_put(&t->items[t->n], start, end, title, flags);
    t->n++;
    tl_redraw(s);
    return t->n - 1;
}

int pda_timeline_set(uint16_t id, int item, int start, int end, const char *title, int flags)
{
    slot_t *s = tl_of(id);
    if (!s || item < 0 || item >= s->tl->n || !tl_item_ok(start, end, title)) {
        return PDA_E_INVAL;
    }
    tl_put(&s->tl->items[item], start, end, title, flags);
    tl_redraw(s);
    return PDA_OK;
}

int pda_timeline_get(uint16_t id, int item, int *start, int *end, char *title, int cap)
{
    slot_t *s = tl_of(id);
    if (!s || item < 0 || item >= s->tl->n) {
        return PDA_E_INVAL;
    }
    const ui_tl_item_t *it = &s->tl->items[item];
    if (start) {
        *start = it->start;
    }
    if (end) {
        *end = it->end;
    }
    if (title && cap > 0) {
        snprintf(title, (size_t)cap, "%s", it->title);
    }
    return it->flags;
}

int pda_timeline_remove(uint16_t id, int item)
{
    slot_t *s = tl_of(id);
    if (!s || item < 0 || item >= s->tl->n) {
        return PDA_E_INVAL;
    }
    ui_timeline_t *t = s->tl;
    memmove(&t->items[item], &t->items[item + 1], sizeof(t->items[0]) * (size_t)(t->n - item - 1));
    t->n--;
    t->chosen = (int16_t)(t->chosen == item ? -1 : t->chosen > item ? t->chosen - 1 : t->chosen);
    t->item = -1; /* a drag in progress is forgotten */
    tl_redraw(s);
    return PDA_OK;
}

int pda_timeline_clear(uint16_t id)
{
    slot_t *s = tl_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    s->tl->n = 0;
    s->tl->chosen = -1;
    s->tl->item = -1;
    tl_redraw(s);
    return PDA_OK;
}

int pda_timeline_count(uint16_t id)
{
    slot_t *s = tl_of(id);
    return s ? s->tl->n : PDA_E_INVAL;
}

int pda_timeline_choose(uint16_t id, int item)
{
    slot_t *s = tl_of(id);
    if (!s || item < -1 || item >= s->tl->n) {
        return PDA_E_INVAL;
    }
    s->tl->chosen = (int16_t)item;
    ui_timeline_reveal(s->tl, widget_of(s), item);
    tl_redraw(s);
    return PDA_OK;
}

int pda_timeline_chosen(uint16_t id)
{
    slot_t *s = tl_of(id);
    return s ? s->tl->chosen : PDA_E_INVAL;
}

/* ---- Revision 67: tiles ---- */

static slot_t *tiles_of(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_TILES);
    return s && s->tiles ? s : NULL;
}

int pda_ctl_tiles(uint16_t id, int x, int y, int w, int h, int cols)
{
    if (cols < 1 || cols > 4) {
        return PDA_E_INVAL;
    }
    ui_tiles_t *t = os_app_alloc_raw(sizeof(*t));
    ui_tile_t *tiles = os_app_alloc_raw(sizeof(ui_tile_t) * UI_TILES_MAX);
    if (!t || !tiles) {
        return PDA_E_NOMEM;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_TILES;
    ui_tiles_init(t, tiles, cols);
    s->tiles = t;
    s_w[i] = (ui_widget_t){.id = id, .kind = UI_GADGET, .r = clamp_rect(x, y, w, h),
                           .data = &t->gadget};
    return PDA_OK;
}

int pda_tiles_set(uint16_t id, int index, const pda_ctl_tile_t *tile)
{
    slot_t *s = tiles_of(id);
    if (!s || !tile || index < 0 || index > s->tiles->n || tile->icon < -1 ||
        tile->icon >= ui_sysicon_count || (tile->flags & ~(PDA_CTL_TILE_ON | PDA_CTL_TILE_DIM))) {
        return PDA_E_INVAL;
    }
    ui_tiles_t *t = s->tiles;
    if (index == t->n && t->n >= UI_TILES_MAX) {
        return PDA_E_LIMIT;
    }
    ui_tile_t *it = &t->tiles[index];
    snprintf(it->name, sizeof(it->name), "%.*s", (int)sizeof(tile->name), tile->name);
    snprintf(it->state, sizeof(it->state), "%.*s", (int)sizeof(tile->state), tile->state);
    it->icon = tile->icon;
    it->flags = tile->flags;
    if (index == t->n) {
        t->n++;
    }
    tl_redraw(s);
    return index;
}

int pda_tiles_get(uint16_t id, int index, pda_ctl_tile_t *out)
{
    slot_t *s = tiles_of(id);
    if (!s || !out || index < 0 || index >= s->tiles->n) {
        return PDA_E_INVAL;
    }
    const ui_tile_t *it = &s->tiles->tiles[index];
    memset(out, 0, sizeof(*out));
    snprintf(out->name, sizeof(out->name), "%s", it->name);
    snprintf(out->state, sizeof(out->state), "%s", it->state);
    out->icon = it->icon;
    out->flags = it->flags;
    return PDA_OK;
}

int pda_tiles_remove(uint16_t id, int index)
{
    slot_t *s = tiles_of(id);
    if (!s || index < -1 || index >= s->tiles->n) {
        return PDA_E_INVAL;
    }
    ui_tiles_t *t = s->tiles;
    if (index < 0) {
        t->n = 0;
    } else {
        memmove(&t->tiles[index], &t->tiles[index + 1],
                sizeof(t->tiles[0]) * (size_t)(t->n - index - 1));
        t->n--;
    }
    t->down = -1; /* a press in progress is forgotten */
    t->pressed = false;
    tl_redraw(s);
    return PDA_OK;
}

int pda_tiles_count(uint16_t id)
{
    slot_t *s = tiles_of(id);
    return s ? s->tiles->n : PDA_E_INVAL;
}

/* ---- Revision 68: scanning a code (os/scan_dlg.c) ---- */

int pda_scan_code(const char *title, int kinds, char *out, int cap)
{
    if (!out || cap <= 0 || kinds < 0 || kinds > (PDA_SCAN_QR | PDA_SCAN_PRODUCT)) {
        return PDA_E_INVAL;
    }
    out[0] = '\0';
    if (!scan_dlg_camera()) {
        return PDA_E_NOENT;
    }
    size_t need = scan_dlg_mem_size();
    void *mem = amalloc(&s_mem, need);
    if (!mem) {
        return PDA_E_NOMEM;
    }
    int got = scan_dlg_run(title, kinds, out, cap, mem, need);
    afree(&s_mem, mem);
    return got == CAM_SYM_QR ? PDA_CODE_QR : got == CAM_SYM_EAN13 ? PDA_CODE_EAN13 : got == CAM_SYM_EAN8 ? PDA_CODE_EAN8 : 0;
}

/* ---- Revision 57: token fields ---- */

static slot_t *tok_of(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_TOKENS);
    return s && s->tok ? s : NULL;
}

int pda_ctl_tokens(uint16_t id, int x, int y, int w, int h)
{
    ui_tokens_t *t = os_app_alloc_raw(sizeof(*t));
    char(*text)[UI_TOK_LEN] = os_app_alloc_raw((size_t)UI_TOK_MAX * UI_TOK_LEN);
    if (!t || !text) {
        return PDA_E_NOMEM;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_TOKENS;
    ui_tokens_init(t, text);
    s->tok = t;
    s_w[i] = (ui_widget_t){.id = id, .kind = UI_GADGET, .r = clamp_rect(x, y, w, h),
                           .data = &t->gadget};
    return PDA_OK;
}

static void tok_redraw(slot_t *s)
{
    ui_tokens_show(s->tok, widget_of(s));
    if (grid_shown(widget_of(s)->id)) {
        DRAW(ui_form_draw_widget(&s_form, widget_of(s)->id));
    }
}

int pda_tokens_add(uint16_t id, const char *text)
{
    slot_t *s = tok_of(id);
    if (!s || !text) {
        return PDA_E_INVAL;
    }
    const char *p = text;
    while (*p == ' ') {
        p++;
    }
    if (!*p || strlen(text) > 255) {
        return PDA_E_INVAL;
    }
    if (s->tok->n >= UI_TOK_MAX) {
        return PDA_E_LIMIT;
    }
    int i = ui_tokens_add(s->tok, text);
    if (i < 0) {
        return PDA_E_EXIST;
    }
    tok_redraw(s);
    return i;
}

int pda_tokens_get(uint16_t id, int i, char *out, int cap)
{
    slot_t *s = tok_of(id);
    if (!s || i < 0 || i >= s->tok->n || !out || cap < 1) {
        return PDA_E_INVAL;
    }
    return snprintf(out, (size_t)cap, "%s", s->tok->text[i]);
}

int pda_tokens_remove(uint16_t id, int i)
{
    slot_t *s = tok_of(id);
    if (!s || i < 0 || i >= s->tok->n) {
        return PDA_E_INVAL;
    }
    ui_tokens_remove(s->tok, i);
    tok_redraw(s);
    return PDA_OK;
}

int pda_tokens_clear(uint16_t id)
{
    slot_t *s = tok_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    s->tok->n = 0;
    s->tok->chosen = -1;
    s->tok->top = 0;
    tok_redraw(s);
    return PDA_OK;
}

int pda_tokens_count(uint16_t id)
{
    slot_t *s = tok_of(id);
    return s ? s->tok->n : PDA_E_INVAL;
}

/* What the user did in a token field, posted one event each: EVT_CTL_SELECT with col 1 and the
 * news packed into value (what << 8 | index + 1), turned into PDA_EVT_CONTROL by translate. */
static void tok_post(uint16_t id, const ui_tok_news_t *news, int n)
{
    for (int k = 0; k < n; k++) {
        evt_t e = {.type = EVT_CTL_SELECT};
        e.ctl.id = id;
        e.ctl.value = (int16_t)((news[k].what << 8) | (news[k].index + 1));
        e.ctl.col = 1;
        evt_post(&e);
    }
}

/* ---- Revision 58: step-by-step pages ---- */

static void apply_tabs(uint16_t tabs_id);

static slot_t *steps_of(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_STEPS);
    return s && s->steps ? s : NULL;
}

int pda_ctl_steps(uint16_t id, int x, int y, int w, int h, const char *const *titles, int count)
{
    if (count < 1 || count > PDA_STEPS_MAX || !titles) {
        return PDA_E_INVAL;
    }
    ui_steps_t *st = os_app_alloc_raw(sizeof(*st));
    if (!st) {
        return PDA_E_NOMEM;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_STEPS;
    ui_steps_init(st, titles, count);
    s->steps = st;
    s_w[i] = (ui_widget_t){.id = id, .kind = UI_GADGET, .r = clamp_rect(x, y, w, h),
                           .data = &st->gadget};
    return PDA_OK;
}

int pda_steps_go(uint16_t id, int step)
{
    slot_t *s = steps_of(id);
    if (!s || step < 0 || step >= s->steps->count) {
        return PDA_E_INVAL;
    }
    s->steps->cur = (int16_t)step;
    if (grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    apply_tabs(id);
    return PDA_OK;
}

int pda_steps_current(uint16_t id)
{
    slot_t *s = steps_of(id);
    return s ? s->steps->cur : PDA_E_INVAL;
}

int pda_steps_set_ready(uint16_t id, int step, bool ready)
{
    slot_t *s = steps_of(id);
    if (!s || step < 0 || step >= s->steps->count) {
        return PDA_E_INVAL;
    }
    uint32_t bit = 1u << step;
    uint32_t was = s->steps->not_ready;
    s->steps->not_ready = ready ? was & ~bit : was | bit;
    if (was != s->steps->not_ready && step == s->steps->cur && grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    return PDA_OK;
}

int pda_steps_body(uint16_t id, int *x, int *y, int *w, int *h)
{
    slot_t *s = steps_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    ui_rect_t r = ui_steps_body(widget_of(s));
    if (x) {
        *x = r.x;
    }
    if (y) {
        *y = r.y;
    }
    if (w) {
        *w = r.w;
    }
    if (h) {
        *h = r.h;
    }
    return PDA_OK;
}

/* ---- Revision 59: folding sections ---- */

static void apply_all(void);

static slot_t *sec_of(uint16_t id)
{
    slot_t *s = slot_of(id, PDA_CTL_SECTION);
    return s && s->sec ? s : NULL;
}

/* Every control moved to where the closed sections above it put it. Each control remembers how
 * far it was moved (fold_dy), so its place "as if all were open" is r.y - fold_dy, whatever
 * scrolled or moved it since. */
static void fold_relayout(void)
{
    if (!s_sections) {
        return;
    }
    for (int i = 0; i < s_form.count; i++) {
        if (!s_w[i].id) {
            continue;
        }
        int home = s_w[i].r.y - s_slot[i].fold_dy, dy = 0;
        for (int k = 0; k < s_form.count; k++) {
            slot_t *c = &s_slot[k];
            if (k == i || !s_w[k].id || c->kind != PDA_CTL_SECTION || !c->sec || c->sec->open ||
                s_w[k].pane != s_w[i].pane || s_slot[i].tabs_id == s_w[k].id) {
                continue;
            }
            int bottom = s_w[k].r.y - c->fold_dy + s_w[k].r.h + c->sec->body_h;
            if (home >= bottom) {
                dy -= c->sec->body_h;
            }
        }
        if (dy != s_slot[i].fold_dy) {
            s_w[i].r.y = (int16_t)(s_w[i].r.y + dy - s_slot[i].fold_dy);
            s_slot[i].fold_dy = (int16_t)dy;
        }
    }
}

int pda_section_head_height(void)
{
    return ui_section_head_h();
}

int pda_ctl_section(uint16_t id, int x, int y, int w, int h, const char *title, uint32_t flags)
{
    int hh = ui_section_head_h();
    if (h < hh || flags & ~(uint32_t)(PDA_SECTION_OPEN | PDA_SECTION_ALONE)) {
        return PDA_E_INVAL;
    }
    ui_section_t *sc = os_app_alloc_raw(sizeof(*sc));
    if (!sc) {
        return PDA_E_NOMEM;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_SECTION;
    ui_section_init(sc, title, h - hh, (flags & PDA_SECTION_OPEN) != 0);
    s->sec = sc;
    sc->alone = (flags & PDA_SECTION_ALONE) != 0;
    s_w[i] = (ui_widget_t){.id = id, .kind = UI_GADGET, .r = clamp_rect(x, y, w, hh),
                           .data = &sc->gadget};
    s_sections++;
    return PDA_OK;
}

/* Opens or closes section `i` (and with ALONE, closes the others); true if anything changed. */
static bool sec_set(int i, bool open)
{
    bool changed = false;
    if (open && s_slot[i].sec->alone) {
        for (int k = 0; k < s_form.count; k++) {
            if (k != i && s_w[k].id && s_slot[k].kind == PDA_CTL_SECTION && s_slot[k].sec &&
                s_slot[k].sec->alone && s_slot[k].sec->open) {
                s_slot[k].sec->open = false;
                changed = true;
            }
        }
    }
    if (s_slot[i].sec->open != open) {
        s_slot[i].sec->open = open;
        changed = true;
    }
    if (changed) {
        apply_all();
        fold_relayout();
        int f = s_form.focus ? find(s_form.focus) : -1;
        if (f >= 0 && (s_w[f].flags & UI_F_HIDDEN)) {
            ui_form_set_focus(&s_form, 0); /* folded away: no typing into it */
        }
        uint16_t pane = s_w[i].pane;
        if (pane && find(pane) >= 0) {
            DRAW(ui_form_draw_widget(&s_form, pane));
        } else {
            DRAW(ui_form_draw(&s_form));
        }
    }
    return changed;
}

int pda_section_open(uint16_t id, bool open)
{
    slot_t *s = sec_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    sec_set((int)(s - s_slot), open);
    return PDA_OK;
}

int pda_section_is_open(uint16_t id)
{
    slot_t *s = sec_of(id);
    return s ? s->sec->open : PDA_E_INVAL;
}

int pda_section_set_note(uint16_t id, const char *note)
{
    slot_t *s = sec_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    snprintf(s->sec->note, sizeof(s->sec->note), "%s", note ? note : "");
    if (grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    return PDA_OK;
}

/* ---- Revision 60: field checks ---- */


static check_t *check_find(uint16_t id, bool make)
{
    if (!s_checks) {
        if (!make) {
            return NULL;
        }
        s_checks = os_app_alloc_raw(sizeof(check_t) * CHECKS_MAX);
        if (!s_checks) {
            return NULL;
        }
        memset(s_checks, 0, sizeof(check_t) * CHECKS_MAX);
    }
    check_t *free_one = NULL;
    for (int k = 0; k < CHECKS_MAX; k++) {
        if (s_checks[k].id == id) {
            return &s_checks[k];
        }
        if (!s_checks[k].id && !free_one) {
            free_one = &s_checks[k];
        }
    }
    if (make && free_one) {
        memset(free_one, 0, sizeof(*free_one));
        free_one->id = id;
        return free_one;
    }
    return NULL;
}

static bool check_eval(const check_t *c, char *msg, int size)
{
    if (c->own[0]) {
        snprintf(msg, (size_t)size, "%s", c->own);
        return true;
    }
    int i = find(c->id);
    const ui_field_t *fd = i >= 0 && s_w[i].kind == UI_FIELD ? s_w[i].data : NULL;
    return ui_check_text(fd ? fd->buf : "", c->flags, c->min, c->max, msg, size);
}

/* The form's hook: a field drawn, its problem drawn over it. */
static void check_after_hook(ui_form_t *f, ui_widget_t *w)
{
    check_t *c = check_find(w->id, false);
    if (c && c->shown) {
        ui_check_draw(w, c->msg);
    }
}

/* A problem's strip under field `i` cleared, and whatever shows there drawn again. */
static void check_clear_strip(int i)
{
    ui_rect_t st = ui_check_strip(&s_w[i]);
    DRAW(ui_fb_fill_rect(st.x, st.y, st.w, st.h, ui_role(UI_ROLE_FORM_BG)));
    for (int k = 0; k < s_form.count; k++) {
        if (k != i && s_w[k].id && !(s_w[k].flags & UI_F_HIDDEN) &&
            ui_rect_intersect(s_w[k].r, st).w > 0 && ui_rect_intersect(s_w[k].r, st).h > 0) {
            DRAW(ui_form_draw_widget(&s_form, s_w[k].id));
        }
    }
}

/* Every armed check looked at again, drawn where it changed. */
static void checks_update(void)
{
    if (!s_checks) {
        return;
    }
    if (s_form.focus != s_check_focus) { /* the cursor left a field: it is checked from now */
        check_t *c = check_find(s_check_focus, false);
        if (c) {
            c->armed = true;
        }
        s_check_focus = s_form.focus;
    }
    for (int k = 0; k < CHECKS_MAX; k++) {
        check_t *c = &s_checks[k];
        int i = c->id ? find(c->id) : -1;
        if (i < 0) {
            c->id = 0;
            continue;
        }
        char msg[UI_CHECK_MSG] = "";
        bool hidden = (s_w[i].flags & UI_F_HIDDEN) != 0;
        bool bad = c->armed && !hidden && check_eval(c, msg, sizeof(msg));
        if (bad == c->shown && (!bad || !strcmp(msg, c->msg))) {
            continue;
        }
        bool was = c->shown;
        c->shown = bad;
        snprintf(c->msg, sizeof(c->msg), "%s", msg);
        if (was && !bad) {
            check_clear_strip(i);
        }
        if (!hidden) {
            DRAW(ui_form_draw_widget(&s_form, c->id));
        }
    }
}

int pda_ctl_set_check(uint16_t id, uint32_t flags, int32_t min, int32_t max)
{
    int i = find(id);
    uint32_t all = UI_CHECK_REQUIRED | UI_CHECK_NUMBER | UI_CHECK_LENGTH | UI_CHECK_EMAIL;
    if (i < 0 || s_w[i].kind != UI_FIELD || (flags & ~all) ||
        ((flags & UI_CHECK_NUMBER) && (flags & UI_CHECK_LENGTH)) ||
        ((flags & (UI_CHECK_NUMBER | UI_CHECK_LENGTH)) && min > max)) {
        return PDA_E_INVAL;
    }
    check_t *c = check_find(id, flags != 0);
    if (!c) {
        return flags ? PDA_E_LIMIT : PDA_OK;
    }
    c->flags = (uint8_t)flags;
    c->min = min;
    c->max = max;
    if (!flags && !c->own[0]) {
        c->armed = false; /* nothing to check: its problem goes */
    }
    s_form.field_after = check_after_hook;
    checks_update();
    return PDA_OK;
}

int pda_ctl_set_problem(uint16_t id, const char *message)
{
    int i = find(id);
    if (i < 0 || s_w[i].kind != UI_FIELD) {
        return PDA_E_INVAL;
    }
    check_t *c = check_find(id, message && message[0]);
    if (!c) {
        return message && message[0] ? PDA_E_LIMIT : PDA_OK;
    }
    snprintf(c->own, sizeof(c->own), "%s", message ? message : "");
    if (c->own[0]) {
        c->armed = true;
    }
    s_form.field_after = check_after_hook;
    checks_update();
    return PDA_OK;
}

int pda_ctl_get_problem(uint16_t id, char *buf, int size)
{
    int i = find(id);
    if (i < 0 || s_w[i].kind != UI_FIELD) {
        return PDA_E_INVAL;
    }
    check_t *c = check_find(id, false);
    char msg[UI_CHECK_MSG] = "";
    bool bad = c && check_eval(c, msg, sizeof(msg));
    if (buf && size > 0) {
        snprintf(buf, (size_t)size, "%s", msg);
    }
    return bad;
}

int pda_form_check(void)
{
    if (!s_checks) {
        return 0;
    }
    int n = 0;
    uint16_t first = 0;
    int first_y = 0x7fff, first_x = 0x7fff;
    for (int k = 0; k < CHECKS_MAX; k++) {
        check_t *c = &s_checks[k];
        int i = c->id ? find(c->id) : -1;
        if (i < 0 || (s_w[i].flags & UI_F_HIDDEN)) {
            continue;
        }
        c->armed = true;
        char msg[UI_CHECK_MSG];
        if (check_eval(c, msg, sizeof(msg))) {
            n++;
            int y = s_w[i].r.y - s_slot[i].fold_dy, x = s_w[i].r.x; /* the first on the page */
            if (y < first_y || (y == first_y && x < first_x)) {
                first = c->id;
                first_y = y;
                first_x = x;
            }
        }
    }
    if (first) {
        int i = find(first);
        if (s_w[i].pane) {
            ui_pane_reveal(&s_form, &s_w[i]);
            DRAW(ui_form_draw_widget(&s_form, s_w[i].pane));
        }
        DRAW(ui_form_set_focus(&s_form, first));
    }
    checks_update();
    s_check_focus = s_form.focus; /* putting the cursor there does not arm what it left */
    return n;
}

/* ---- Revision 61: rich-text fields ---- */

static ui_field_t *rich_field(uint16_t id)
{
    int i = find(id);
    return i >= 0 && s_w[i].kind == UI_FIELD && s_slot[i].field.rich ? &s_slot[i].field : NULL;
}

int pda_field_format(uint16_t id, uint32_t fmt)
{
    ui_field_t *fd = rich_field(id);
    if (!fd || !fmt || (fmt & (fmt - 1)) || fmt > PDA_FMT_QUOTE) {
        return PDA_E_INVAL;
    }
    if (!ui_rich_format(fd, fmt)) {
        return fd->editable ? PDA_E_NOMEM : PDA_E_INVAL;
    }
    ui_undo_break();
    if (s_form.focus != id && fd->editable) {
        DRAW(ui_form_set_focus(&s_form, id)); /* the selection shows where it went */
    }
    if (grid_shown(id)) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
    evt_post_ctl(EVT_FLD_CHANGED, id, 0);
    return PDA_OK;
}

int pda_field_formats(uint16_t id)
{
    ui_field_t *fd = rich_field(id);
    return fd ? (int)ui_rich_formats_at(fd->buf, fd->len, fd->cursor) : PDA_E_INVAL;
}

/* When the next timeline's "now" line moves (0: none shows one). */
static uint64_t tl_due(void)
{
    for (int i = 0; i < s_form.count; i++) {
        if (s_slot[i].kind == PDA_CTL_TIMELINE && s_slot[i].tl &&
            (s_slot[i].tl->flags & UI_TL_NOW)) {
            int64_t t = tz_now() % 60;
            return hal_time_ms() + (uint64_t)(60 - (t < 0 ? t + 60 : t)) * 1000;
        }
    }
    return 0;
}

/* Each timeline's "now" line where the time is now. */
static void tl_tick(void)
{
    for (int i = 0; i < s_form.count; i++) {
        slot_t *s = &s_slot[i];
        if (s->kind == PDA_CTL_TIMELINE && s->tl && (s->tl->flags & UI_TL_NOW)) {
            int m = tl_now_min();
            if (m != s->tl->now_min) {
                s->tl->now_min = (int16_t)m;
                tl_redraw(s);
            }
        }
    }
}

int pda_timeline_scroll(uint16_t id, int minute)
{
    slot_t *s = tl_of(id);
    if (!s || minute < 0 || minute > 1440) {
        return PDA_E_INVAL;
    }
    ui_timeline_scroll_to(s->tl, widget_of(s), minute);
    tl_redraw(s);
    return PDA_OK;
}

int pda_ctl_set_rows(uint16_t id, int rows)
{
    slot_t *s = slot_of(id, PDA_CTL_TABLE);
    if (!s || rows < 0 || rows > 32767) {
        return PDA_E_INVAL;
    }
    s->table.rows = (int16_t)rows;
    if (s->table.sel >= rows) {
        s->table.sel = -1;
    }
    if (s->table.top > 0 && s->table.top >= rows) {
        s->table.top = (int16_t)(rows > 0 ? rows - 1 : 0);
    }
    ui_form_sync_scrollbars(&s_form);
    return PDA_OK;
}

int pda_ctl_link_scroll(uint16_t id, uint16_t scroll_id)
{
    int i = find(id);
    slot_t *sb = slot_of(scroll_id, PDA_CTL_SCROLL);
    if (i < 0 || (!sb && scroll_id != 0)) {
        return PDA_E_INVAL;
    }
    if (s_w[i].kind == UI_FIELD) {
        s_slot[i].field.scroll_id = scroll_id;
    } else if (s_w[i].kind == UI_TABLE) {
        s_slot[i].table.scroll_id = scroll_id;
    } else {
        return PDA_E_INVAL;
    }
    ui_form_sync_scrollbars(&s_form);
    return PDA_OK;
}

int pda_ctl_set_bitmap(uint16_t id, int w, int h, const uint8_t *bits)
{
    slot_t *k = slot_of(id, PDA_CTL_SKETCH);
    if (k) { /* revision 10: an ink pad's ink, copied (bits NULL: clear) */
        ui_bitmap_t *b = &k->bitmap;
        uint8_t *dst = (uint8_t *)b->bits;
        memset(dst, 0, (size_t)b->stride * (size_t)b->h);
        if (bits && w > 0 && h > 0) {
            int sw = (w + 7) / 8, cw = sw < b->stride ? sw : b->stride;
            for (int r = 0; r < h && r < b->h; r++) {
                memcpy(dst + r * b->stride, bits + r * sw, (size_t)cw);
            }
        }
        return PDA_OK;
    }
    slot_t *s = slot_of(id, PDA_CTL_BITMAP);
    if (!s) {
        s = slot_of(id, PDA_CTL_BUTTON); /* revision 8: an icon button's picture */
    }
    if (!s || w < 0 || h < 0 || w > 1000 || h > 1000 || ((w > 0 && h > 0) && !bits)) {
        return PDA_E_INVAL;
    }
    s->bitmap = (ui_bitmap_t){bits, (int16_t)w, (int16_t)h, (uint16_t)((w + 7) / 8)};
    if (s->kind == PDA_CTL_BUTTON) {
        s_w[s - s_slot].data = &s->bitmap;
    }
    return PDA_OK;
}

/* ---- Revision 8 ---- */

/* The check list's marks, room for its items (cleared). */
static int checks_fit(slot_t *s)
{
    int need = (s->list.count + 7) / 8;
    need = need < 1 ? 1 : need;
    if (s->checks_cap < need) {
        if (s->list.checks) {
            afree(&s_mem, s->list.checks);
        }
        s->list.checks = amalloc(&s_mem, (size_t)need);
        s->checks_cap = s->list.checks ? (uint16_t)need : 0;
        if (!s->list.checks) {
            return PDA_E_NOMEM;
        }
    }
    memset(s->list.checks, 0, s->checks_cap);
    return PDA_OK;
}

static int qr_encode(slot_t *s, int style);

static void checks_free(slot_t *s)
{
    if (s->kind == PDA_CTL_LIST && s->list.checks) {
        afree(&s_mem, s->list.checks);
        s->list.checks = NULL;
        s->checks_cap = 0;
    }
    if (s->kind == PDA_CTL_SKETCH && s->bitmap.bits) { /* an ink pad's ink */
        afree(&s_mem, (void *)s->bitmap.bits);
        s->bitmap.bits = NULL;
    }
    if (s->kind == PDA_CTL_TEXTVIEW && s->rich.text) { /* a text view's text */
        afree(&s_mem, (void *)s->rich.text);
        s->rich.text = NULL;
        s->rich.len = 0;
    }
    if (s->kind == PDA_CTL_PICTURE) { /* a picture and its work memory */
        if (s->img.gray) {
            afree(&s_mem, (void *)s->img.gray);
        }
        if (s->img.work) {
            afree(&s_mem, s->img.work);
        }
        s->img = (ui_image_t){0};
    }
    if (s->kind == PDA_CTL_QR) { /* a QR code's text and modules */
        if (s->qr_text) {
            afree(&s_mem, s->qr_text);
        }
        if (s->qr.bits) {
            afree(&s_mem, (void *)s->qr.bits);
        }
        s->qr_text = NULL;
        s->qr_len = 0;
        s->qr = (ui_qr_t){NULL, 0};
    }
    if (s->kind == PDA_CTL_CHART && s->chart.v) { /* and a chart's values */
        afree(&s_mem, (void *)s->chart.v);
        s->chart.v = NULL;
        s->chart.n = 0;
        s->chart_cap = 0;
    }
}

int pda_ctl_set_data(uint16_t id, const int16_t *values, int count)
{
    slot_t *s = slot_of(id, PDA_CTL_CHART);
    if (!s || count < 0 || count > 1024 || (count > 0 && !values)) {
        return PDA_E_INVAL;
    }
    if (count > s->chart_cap) {
        int16_t *v = amalloc(&s_mem, sizeof(int16_t) * (size_t)count);
        if (!v) {
            return PDA_E_NOMEM;
        }
        checks_free(s);
        s->chart.v = v;
        s->chart_cap = (uint16_t)count;
    }
    if (count) {
        memcpy((void *)s->chart.v, values, sizeof(int16_t) * (size_t)count);
    }
    s->chart.n = (int16_t)count;
    return PDA_OK;
}

int pda_ctl_set_style(uint16_t id, int style)
{
    int i = find(id);
    if (i < 0 || style < 0) {
        return PDA_E_INVAL;
    }
    /* The largest style each kind takes (its bits all set, for the bit styles). */
    int most = 0;
    switch (s_slot[i].kind) {
    case PDA_CTL_LABEL: /* the three bits, one shape (revision 9), middle (revision 13) */
        if ((style & 0x38) > PDA_STYLE_LABEL_DIGITS) {
            return PDA_E_INVAL;
        }
        most = 0x7F;
        break;
    case PDA_CTL_POPUP:
        most = PDA_STYLE_POPUP_BUTTON;
        break;
    case PDA_CTL_STEPPER:
        most = PDA_STYLE_STEPPER_PAGES;
        break;
    case PDA_CTL_SCROLL:
        most = PDA_STYLE_SCROLL_ARROWS;
        break;
    case PDA_CTL_BUTTON:
        most = PDA_STYLE_BUTTON_HOLD;
        break;
    case PDA_CTL_TABS:
        most = PDA_STYLE_TABS_PATH;
        break;
    case PDA_CTL_SKETCH:
        most = PDA_STYLE_SKETCH_SIGN;
        break;
    case PDA_CTL_PANE:
        most = PDA_STYLE_PANE_FRAME;
        break;
    case PDA_CTL_TEXTVIEW:
        most = PDA_STYLE_TEXTVIEW_FRAME;
        break;
    case PDA_CTL_QR:
        most = PDA_STYLE_QR_HIGH;
        break;
    case PDA_CTL_DURATION:
        most = PDA_STYLE_DURATION_SECONDS;
        break;
    case PDA_CTL_COUNTDOWN:
        most = PDA_STYLE_COUNTDOWN_UP | PDA_STYLE_COUNTDOWN_DIGITS;
        break;
    case PDA_CTL_MONTH:
        most = PDA_STYLE_MONTH_WEEK;
        break;
    case PDA_CTL_SPLIT:
        most = PDA_STYLE_SPLIT_BOTH;
        break;
    case PDA_CTL_PICTURE:
        most = PDA_STYLE_PICTURE_PLAIN | PDA_STYLE_PICTURE_FRAME;
        break;
    case PDA_CTL_PUSH:
        most = PDA_STYLE_PUSH_SEGMENT;
        break;
    case PDA_CTL_CHECK:
        most = PDA_STYLE_CHECK_SWITCH;
        break;
    case PDA_CTL_REPEAT:
        most = PDA_STYLE_REPEAT_RIGHT;
        break;
    case PDA_CTL_FIELD:
        most = PDA_STYLE_FIELD_VIEW;
        break;
    case PDA_CTL_LIST:
        if ((style & PDA_STYLE_LIST_OUTLINE) && (style & PDA_STYLE_LIST_CHECKS)) {
            return PDA_E_INVAL; /* they share the marks */
        }
        if ((style & PDA_STYLE_LIST_ICONS) &&
            (style & (PDA_STYLE_LIST_GRID | PDA_STYLE_LIST_DETAILS))) {
            return PDA_E_INVAL; /* with an outline (revision 25): a tree view */
        }
        if ((style & PDA_STYLE_LIST_MULTI) &&
            (style & (PDA_STYLE_LIST_CHECKS | PDA_STYLE_LIST_GRID | PDA_STYLE_LIST_OUTLINE |
                      PDA_STYLE_LIST_DETAILS | PDA_STYLE_LIST_REORDER))) {
            return PDA_E_INVAL;
        }
        if ((style & PDA_STYLE_LIST_REORDER) &&
            (style & (PDA_STYLE_LIST_GRID | PDA_STYLE_LIST_OUTLINE))) {
            return PDA_E_INVAL; /* rows in a grid or a tree do not move */
        }
        most = 0xFF;
        break;
    case PDA_CTL_CHART:
        most = PDA_STYLE_CHART_DOTS;
        break;
    case PDA_CTL_KEYPAD:
        most = PDA_STYLE_KEYPAD_HEX;
        break;
    case PDA_CTL_SLIDER: /* bits; hearts or dots only with stars */
        if ((style & 0x30) && ((style & 0x30) == 0x30 || !(style & PDA_STYLE_SLIDER_STARS))) {
            return PDA_E_INVAL;
        }
        most = 0x2F;
        break;
    case PDA_CTL_PROGRESS:
        most = PDA_STYLE_PROGRESS_BUSY;
        break;
    default:
        break;
    }
    if (style > most) {
        return PDA_E_INVAL;
    }
    slot_t *s = &s_slot[i];
    if (s->kind == PDA_CTL_LIST && (style & PDA_STYLE_LIST_OUTLINE)) {
        int rc = checks_fit(s); /* its folds */
        if (rc < 0) {
            return rc;
        }
    } else if (s->kind == PDA_CTL_LIST &&
               (style & (PDA_STYLE_LIST_CHECKS | PDA_STYLE_LIST_MULTI))) {
        int rc = checks_fit(s);
        if (rc < 0) {
            return rc;
        }
        s->list.sel = -1; /* a check list highlights no row; several chosen: its marks */
    } else if (s->kind == PDA_CTL_LIST && (style & PDA_STYLE_LIST_DETAILS)) {
        checks_free(s);
        s->list.sel = -1; /* nor do details */
    } else if (s->kind == PDA_CTL_LIST) {
        checks_free(s);
    }
    if (s->kind == PDA_CTL_FIELD && style == PDA_STYLE_FIELD_VIEW) { /* read-only lines */
        s->field.multiline = true;
        s->field.editable = false;
        s->field.secret = false;
    }
    if (s->kind == PDA_CTL_TABS && style == PDA_STYLE_TABS_SWATCH &&
        (s->list.sel < 0 || s->list.sel > 7)) {
        s->list.sel = 0;
    }
    s_w[i].style = (uint8_t)style;
    if (s->kind == PDA_CTL_QR) {
        return qr_encode(s, style);
    }
    if (s->kind == PDA_CTL_COUNTDOWN) { /* a label underneath: digits are its shape */
        int32_t now = cd_now(s);
        s->cd_up = (style & PDA_STYLE_COUNTDOWN_UP) != 0;
        s->cd_secs = now;
        s->cd_start = hal_time_ms();
        s_w[i].style = (style & PDA_STYLE_COUNTDOWN_DIGITS) ? UI_S_LABEL_DIGITS : 0;
        cd_text(s);
    } else if (s->kind == PDA_CTL_DURATION) {
        s_w[i].style = 0;
        s->dur_seconds = style == PDA_STYLE_DURATION_SECONDS;
        if (!s->dur_seconds) {
            s->dur_secs = s->dur_secs / 60 * 60;
        }
        dur_text(s);
    } else if (s->kind == PDA_CTL_MONTH && style != s_w[i].style) {
        s->month.marks = 0;
    } else if (s->kind == PDA_CTL_SPLIT) {
        split_layout(i); /* side by side or not */
    }
    return PDA_OK;
}

int pda_ctl_set_checked(uint16_t id, int row, bool on)
{
    slot_t *m = slot_of(id, PDA_CTL_MONTH);
    if (m) { /* revision 9: a marked day (row = day - 1); a week: its place (revision 26) */
        int n = (s_w[find(id)].style & UI_S_MONTH_WEEK)
                    ? 7
                    : dt_days_in_month(m->month.year, m->month.month);
        if (row < 0 || row >= n) {
            return PDA_E_INVAL;
        }
        if (on) {
            m->month.marks |= 1u << row;
        } else {
            m->month.marks &= ~(1u << row);
        }
        return PDA_OK;
    }
    slot_t *s = slot_of(id, PDA_CTL_LIST);
    if (s && s->list.checks && row == -1) { /* revision 25: every row */
        memset(s->list.checks, 0, s->checks_cap);
        for (int r = 0; on && r < s->list.count; r++) {
            s->list.checks[r >> 3] |= (uint8_t)(1u << (r & 7));
        }
        return PDA_OK;
    }
    if (!s || !s->list.checks || row < 0 || row >= s->list.count) {
        return PDA_E_INVAL;
    }
    if (on) {
        s->list.checks[row >> 3] |= (uint8_t)(1u << (row & 7));
    } else {
        s->list.checks[row >> 3] &= (uint8_t)~(1u << (row & 7));
    }
    return PDA_OK;
}

int pda_ctl_get_checked(uint16_t id, int row)
{
    slot_t *m = slot_of(id, PDA_CTL_MONTH);
    if (m) {
        int n = (s_w[find(id)].style & UI_S_MONTH_WEEK)
                    ? 7
                    : dt_days_in_month(m->month.year, m->month.month);
        if (row < 0 || row >= n) {
            return PDA_E_INVAL;
        }
        return (int)((m->month.marks >> row) & 1u);
    }
    slot_t *s = slot_of(id, PDA_CTL_LIST);
    if (s && s->list.checks && row == -1) { /* revision 25: how many */
        int n = 0;
        for (int r = 0; r < s->list.count; r++) {
            n += (s->list.checks[r >> 3] >> (r & 7)) & 1;
        }
        return n;
    }
    if (!s || !s->list.checks || row < 0 || row >= s->list.count) {
        return PDA_E_INVAL;
    }
    return (s->list.checks[row >> 3] >> (row & 7)) & 1;
}

/* ---- Revision 25 ---- */

int pda_ctl_set_heads(uint16_t id, const char *const *heads)
{
    slot_t *s = table_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    s->table.heads = heads;
    if (!heads) {
        s->table.sort_col = -1;
    }
    ui_form_sync_scrollbars(&s_form); /* fewer rows show under a header */
    return PDA_OK;
}

int pda_ctl_set_sort(uint16_t id, int col, bool desc)
{
    slot_t *s = table_of(id);
    if (!s || col < -1 || col >= s->table.cols) {
        return PDA_E_INVAL;
    }
    s->table.sort_col = (int8_t)col;
    s->table.sort_desc = col >= 0 && desc;
    return PDA_OK;
}

int pda_ctl_get_sort(uint16_t id, bool *desc)
{
    slot_t *s = table_of(id);
    if (!s) {
        return PDA_E_INVAL;
    }
    if (desc) {
        *desc = s->table.sort_desc;
    }
    return s->table.sort_col;
}

int pda_ctl_set_hint(uint16_t id, const char *hint)
{
    slot_t *s = slot_of(id, PDA_CTL_TOKENS);
    if (s && s->tok) { /* revision 57: its slot's text holds the hint */
        snprintf(s->text, sizeof(s->text), "%s", hint ? hint : "");
        s->tok->hint = s->text[0] ? s->text : NULL;
        tok_redraw(s);
        return PDA_OK;
    }
    s = slot_of(id, PDA_CTL_FIELD);
    if (!s) {
        return PDA_E_INVAL;
    }
    /* A field's text lives in the app's buffer, so its slot's text holds the hint. */
    snprintf(s->text, sizeof(s->text), "%s", hint ? hint : "");
    s->field.hint = s->text[0] ? s->text : NULL;
    return PDA_OK;
}

int pda_ctl_set_words(uint16_t id, bool on)
{
    slot_t *s = slot_of(id, PDA_CTL_FIELD);
    if (!s) {
        return PDA_E_INVAL;
    }
    s->field.no_words = !on;
    return PDA_OK;
}

/* Shows or hides one control as the app and its tab say. Returns true if it changed. */
static bool apply_shown(int i)
{
    slot_t *s = &s_slot[i];
    bool show = !s->hidden;
    if (show && s->tabs_id) {
        slot_t *t = slot_of(s->tabs_id, PDA_CTL_TABS);
        slot_t *st = t ? NULL : slot_of(s->tabs_id, PDA_CTL_STEPS); /* revision 58 */
        int k = find(s->tabs_id); /* revision 27: a tab row hidden hides its tabs' controls */
        slot_t *sc = t || st ? NULL : slot_of(s->tabs_id, PDA_CTL_SECTION); /* revision 59 */
        show = ((t && t->list.sel == s->tab) || (st && st->steps && st->steps->cur == s->tab) ||
                (sc && sc->sec && sc->sec->open)) &&
               !(s_w[k].flags & UI_F_HIDDEN);
    }
    if (show && s->split_id) { /* revision 27: its side shown */
        int k = find(s->split_id);
        if (k >= 0 && s_slot[k].kind == PDA_CTL_SPLIT) {
            show = !(s_w[k].flags & UI_F_HIDDEN) &&
                   (ui_split_both(&s_w[k]) || s_slot[k].split.shown == s->side);
        }
    }
    bool was = !(s_w[i].flags & UI_F_HIDDEN);
    if (show) {
        s_w[i].flags &= (uint8_t)~UI_F_HIDDEN;
    } else {
        s_w[i].flags |= UI_F_HIDDEN;
    }
    return was != show;
}

/* A tab row changed: controls on it come and go (erased or drawn in place). */
static void apply_tabs(uint16_t tabs_id)
{
    for (int i = 0; i < s_form.count; i++) {
        if (s_w[i].id && s_slot[i].tabs_id == tabs_id && apply_shown(i)) {
            ui_widget_t *w = &s_w[i];
            if (w->flags & UI_F_HIDDEN) {
                DRAW(ui_form_erase(&s_form, w));
            }
        }
    }
    for (int i = 0; i < s_form.count; i++) {
        if (s_w[i].id && s_slot[i].tabs_id == tabs_id && !(s_w[i].flags & UI_F_HIDDEN)) {
            DRAW(ui_form_draw_widget(&s_form, s_w[i].id));
        }
    }
}

/* ---- Revision 27: two sides ---- */

/* Every control shown or hidden again: twice, so that a tab row's or a side's own change
 * reaches the controls in it (containers come in any order). */
static void apply_all(void)
{
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < s_form.count; i++) {
            if (s_w[i].id) {
                apply_shown(i);
            }
        }
    }
}

/* Moves a control to x, y (a pane takes the controls in it along). */
static void move_to(int i, int x, int y)
{
    int dx = x - s_w[i].r.x, dy = y - s_w[i].r.y;
    s_w[i].r.x = (int16_t)x;
    s_w[i].r.y = (int16_t)y;
    if (s_w[i].kind == UI_PANE && (dx || dy)) {
        for (int k = 0; k < s_form.count; k++) {
            if (s_w[k].id && s_w[k].pane == s_w[i].id) {
                s_w[k].r.x = (int16_t)(s_w[k].r.x + dx);
                s_w[k].r.y = (int16_t)(s_w[k].r.y + dy);
            }
        }
    }
}

/* Puts a split's controls in their sides: their places from the side's corner, cut to
 * the side's size. */
static void split_layout(int si)
{
    uint16_t id = s_w[si].id;
    for (int i = 0; i < s_form.count; i++) {
        slot_t *s = &s_slot[i];
        if (!s_w[i].id || s->split_id != id) {
            continue;
        }
        ui_rect_t r = ui_split_side(&s_w[si], s->side);
        int w = s->sw < r.w - s->sx ? s->sw : r.w - s->sx;
        int h = s->sh < r.h - s->sy ? s->sh : r.h - s->sy;
        s_w[i].r.w = (int16_t)(w < 8 ? 8 : w);
        s_w[i].r.h = (int16_t)(h < 8 ? 8 : h);
        move_to(i, r.x + s->sx, r.y + s->sy);
    }
    apply_all();
}

int pda_ctl_set_side(uint16_t id, uint16_t split, int side, int x, int y)
{
    int i = find(id);
    int si = find(split);
    if (i < 0 || id == split || s_w[i].kind == UI_SPLIT || side < -1 || side > 1) {
        return PDA_E_INVAL; /* no splits in splits */
    }
    slot_t *s = &s_slot[i];
    if (side < 0) {
        s->split_id = 0;
        apply_shown(i);
        return PDA_OK;
    }
    if (si < 0 || s_slot[si].kind != PDA_CTL_SPLIT || x < 0 || y < 0 || x > 1000 ||
        y > 1000) {
        return PDA_E_INVAL;
    }
    s->split_id = split;
    s->side = (int8_t)side;
    s->sx = (int16_t)x;
    s->sy = (int16_t)y;
    s->sw = s_w[i].r.w;
    s->sh = s_w[i].r.h;
    split_layout(si);
    return PDA_OK;
}

int pda_ctl_get_side(uint16_t split, int side, int *w, int *h)
{
    int si = find(split);
    if (si < 0 || s_slot[si].kind != PDA_CTL_SPLIT || side < 0 || side > 1) {
        return PDA_E_INVAL;
    }
    ui_rect_t r = ui_split_side(&s_w[si], side);
    if (w) {
        *w = r.w;
    }
    if (h) {
        *h = r.h;
    }
    return PDA_OK;
}

int pda_ctl_set_tab(uint16_t id, uint16_t tabs_id, int tab)
{
    int i = find(id);
    if (i < 0 || tab < -1 || tab > 255 ||
        (tab >= 0 && !slot_of(tabs_id, PDA_CTL_TABS) && !slot_of(tabs_id, PDA_CTL_STEPS) &&
         !slot_of(tabs_id, PDA_CTL_SECTION)) ||
        (tab >= 0 && slot_of(tabs_id, PDA_CTL_SECTION) && slot_of(id, PDA_CTL_SECTION)) ||
        id == tabs_id) {
        return PDA_E_INVAL;
    }
    s_slot[i].tabs_id = tab < 0 ? 0 : tabs_id;
    s_slot[i].tab = (int16_t)tab;
    apply_shown(i);
    if (s_w[i].kind == UI_TABS) {
        apply_all(); /* revision 27: a tab row on a tab or side */
    }
    return PDA_OK;
}

int pda_ctl_field(uint16_t id, int x, int y, int w, int h, char *buf, int cap, unsigned flags)
{
    if (!buf || cap < 1 || cap > 65535) {
        return PDA_E_INVAL;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    buf[cap - 1] = '\0';
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    s->kind = PDA_CTL_FIELD;
    s->field = (ui_field_t){.buf = buf,
                            .cap = (uint16_t)cap,
                            .len = (uint16_t)strlen(buf),
                            .multiline = (flags & PDA_CTL_F_MULTILINE) != 0,
                            .editable = !(flags & PDA_CTL_F_READONLY),
                            .secret = (flags & PDA_CTL_F_PASSWORD) != 0,
                            .numeric = (flags & PDA_CTL_F_NUMBER) != 0,
                            .rich = (flags & PDA_CTL_F_RICH) != 0};
    s->field.cursor = s->field.len;
    s_w[i] =
        (ui_widget_t){.id = id, .kind = UI_FIELD, .r = clamp_rect(x, y, w, h), .data = &s->field};
    if (s->field.editable && !s_form.focus) {
        s_form.focus = id;
    }
    return PDA_OK;
}

void pda_ctl_clear(void)
{
    for (int i = 0; i < s_form.count; i++) {
        checks_free(&s_slot[i]);
    }
    /* Controls only: the app's menus stay (an app that builds each screen afresh, as
     * Passwords does, kept no menu bar before 2026-12-09). */
    const ui_menubar_t *menu = s_form.menu;
    uint8_t last = s_form.last_menu;
    reset_form();
    s_form.menu = menu;
    s_form.last_menu = last;
}

int pda_ctl_remove(uint16_t id)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    if (s_form.focus == id) {
        s_form.focus = 0;
    }
    if (s_form.track == i) {
        s_form.track = -1;
    }
    checks_free(&s_slot[i]);
    bool pane = s_w[i].kind == UI_PANE;
    s_w[i] = (ui_widget_t){.id = 0, .kind = UI_LABEL, .flags = UI_F_HIDDEN};
    for (int k = 0; pane && k < s_form.count; k++) {
        if (s_w[k].id && s_w[k].pane == id) {
            pda_ctl_remove(s_w[k].id); /* the controls in it go with it */
        }
    }
    return PDA_OK;
}

int pda_ctl_set_pane(uint16_t id, uint16_t pane, int x, int y)
{
    int i = find(id);
    if (i < 0 || pane == id || s_w[i].kind == UI_PANE) {
        return PDA_E_INVAL; /* no panes in panes */
    }
    ui_widget_t *w = &s_w[i];
    if (!pane) {
        w->pane = 0;
        return PDA_OK;
    }
    int p = find(pane);
    if (p < 0 || s_w[p].kind != UI_PANE || x < 0 || y < 0 || x > 1000 || y > 30000) {
        return PDA_E_INVAL;
    }
    ui_rect_t v = ui_pane_view(&s_w[p]);
    w->pane = pane;
    w->r.x = (int16_t)(v.x + x);
    w->r.y = (int16_t)(v.y + y - ((ui_pane_t *)s_w[p].data)->sb.value);
    return PDA_OK;
}

int pda_ctl_set_text(uint16_t id, const char *text)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    if (s_w[i].kind == UI_FIELD) {
        ui_field_set_text(&s_form, id, text ? text : "");
        return PDA_OK;
    }
    put_text(s_slot[i].text, text, s_w[i].r.x, s_w[i].r.y);
    s_w[i].text = s_slot[i].text;
    return PDA_OK;
}

int pda_ctl_set_value(uint16_t id, int value)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    ui_widget_t *w = &s_w[i];
    switch (w->kind) {
    case UI_PUSH:
    case UI_CHECK:
        ui_form_set_on(&s_form, id, value != 0);
        return PDA_OK;
    case UI_LIST:
    case UI_POPUP:
    case UI_TABS: {
        ui_list_t *l = w->data;
        int n = (w->kind == UI_TABS && w->style == PDA_STYLE_TABS_SWATCH) ? 8 : l->count;
        if (value < -1 || value >= n || (w->kind == UI_TABS && value < 0)) {
            return PDA_E_INVAL;
        }
        if (w->kind == UI_LIST) {
            ui_list_set_sel(&s_form, id, value);
        } else if (w->kind == UI_TABS) {
            l->sel = (int16_t)value;
            for (int k = 0; k < s_form.count; k++) {
                if (s_slot[k].tabs_id == id) {
                    apply_shown(k); /* drawn with the next pda_form_draw() */
                }
            }
        } else {
            l->sel = (int16_t)value;
            w->text = value >= 0 ? l->items[value] : s_slot[i].text;
        }
        return PDA_OK;
    }
    case UI_SLIDER:
    case UI_PROGRESS:
    case UI_STEPPER: {
        ui_range_t *g = w->data;
        int v = value < g->min ? g->min : value > g->max ? g->max : value;
        g->value = (int16_t)v; /* snapped to the step when moved by the pen */
        return PDA_OK;
    }
    case UI_SCROLL: {
        ui_scroll_t *sc = w->data;
        sc->value = (int16_t)(value < sc->min ? sc->min : value > sc->max ? sc->max : value);
        return PDA_OK;
    }
    case UI_PANE:
        DRAW(ui_pane_scroll(&s_form, id, value));
        return PDA_OK;
    case UI_IMAGE:
        DRAW(ui_image_zoom(&s_form, id, value));
        return PDA_OK;
    case UI_RICH:
        DRAW(ui_rich_scroll(&s_form, id, value));
        return PDA_OK;
    case UI_ICON: {
        ui_range_t *g = w->data;
        if (value < 0 || value > g->max) {
            return PDA_E_INVAL;
        }
        g->value = (int16_t)value;
        return PDA_OK;
    }
    case UI_MONTH: {
        ui_month_t *m = w->data;
        if (value < 1 || value > dt_days_in_month(m->year, m->month)) {
            return PDA_E_INVAL;
        }
        m->day = (int8_t)value;
        return PDA_OK;
    }
    case UI_TABLE: {
        ui_table_t *t = w->data;
        if (value < -1 || value >= t->rows) {
            return PDA_E_INVAL;
        }
        t->sel = (int16_t)value;
        return PDA_OK;
    }
    case UI_SELECTOR:
        if (s_slot[i].kind == PDA_CTL_TIME) {
            if (value < -1 || value > 1439) {
                return PDA_E_INVAL;
            }
            s_slot[i].minutes = (int16_t)value;
            time_text(&s_slot[i]);
            return PDA_OK;
        }
        if (s_slot[i].kind == PDA_CTL_DURATION) { /* revision 26 */
            if (value < 0 || value > PDA_DURATION_MAX) {
                return PDA_E_INVAL;
            }
            s_slot[i].dur_secs = s_slot[i].dur_seconds ? value : value / 60 * 60;
            dur_text(&s_slot[i]);
            return PDA_OK;
        }
        return PDA_E_INVAL;
    case UI_SPLIT: /* revision 27: the side shown when one at a time */
        if (value < 0 || value > 1) {
            return PDA_E_INVAL;
        }
        s_slot[i].split.shown = (int8_t)value;
        apply_all(); /* drawn with the next pda_form_draw() */
        return PDA_OK;
    case UI_LABEL:
        if (s_slot[i].kind == PDA_CTL_COUNTDOWN) { /* revision 26 */
            if (value < 0 || value > PDA_DURATION_MAX) {
                return PDA_E_INVAL;
            }
            s_slot[i].cd_secs = value;
            s_slot[i].cd_start = hal_time_ms();
            if (!s_slot[i].cd_up && value == 0) {
                s_slot[i].cd_run = false;
            }
            cd_text(&s_slot[i]);
            arm_timeout();
            return PDA_OK;
        }
        return PDA_E_INVAL;
    default:
        return PDA_E_INVAL;
    }
}

int pda_ctl_get_value(uint16_t id)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    ui_widget_t *w = &s_w[i];
    switch (w->kind) {
    case UI_PUSH:
    case UI_CHECK:
        return (w->flags & UI_F_ON) ? 1 : 0;
    case UI_LIST:
    case UI_POPUP:
        return ((ui_list_t *)w->data)->sel;
    case UI_FIELD:
        return ((ui_field_t *)w->data)->len;
    case UI_TABS:
        return ((ui_list_t *)w->data)->sel;
    case UI_SLIDER:
    case UI_PROGRESS:
    case UI_STEPPER:
        return ((ui_range_t *)w->data)->value;
    case UI_SCROLL:
        return ((ui_scroll_t *)w->data)->value;
    case UI_PANE:
        return ((ui_pane_t *)w->data)->sb.value;
    case UI_RICH:
        return ((ui_rich_t *)w->data)->top;
    case UI_IMAGE: /* the zoom, 0 = fitted */
        return ((ui_image_t *)w->data)->zoom;
    case UI_QR: /* its size in modules, 0 if none */
        return ((ui_qr_t *)w->data)->size > 0 ? ((ui_qr_t *)w->data)->size : 0;
    case UI_ICON:
        return ((ui_range_t *)w->data)->value;
    case UI_MONTH:
        return ((ui_month_t *)w->data)->day;
    case UI_TABLE:
        return ((ui_table_t *)w->data)->sel;
    case UI_SELECTOR:
        if (s_slot[i].kind == PDA_CTL_DURATION) {
            return s_slot[i].dur_secs;
        }
        return s_slot[i].kind == PDA_CTL_TIME ? s_slot[i].minutes : 1;
    case UI_LABEL:
        return s_slot[i].kind == PDA_CTL_COUNTDOWN ? cd_now(&s_slot[i]) : 0;
    case UI_SPLIT:
        return ui_split_both(w) ? 2 : s_slot[i].split.shown;
    default:
        return 0;
    }
}

int pda_ctl_set_items(uint16_t id, const char *const *items, int count)
{
    int i = find(id);
    if (i < 0 ||
        (s_w[i].kind != UI_LIST && s_w[i].kind != UI_POPUP && s_w[i].kind != UI_TABS &&
         s_w[i].kind != UI_FIELD && s_slot[i].kind != PDA_CTL_TOKENS) ||
        count < 0 || (count > 0 && !items) || count > 32767) {
        return PDA_E_INVAL;
    }
    if (s_slot[i].kind == PDA_CTL_TOKENS) { /* revision 57: suggested while typing */
        s_slot[i].tok->choices = items;
        s_slot[i].tok->nchoices = (int16_t)count;
        return PDA_OK;
    }
    if (s_w[i].kind == UI_FIELD) { /* revision 10: a combo field's choices */
        s_slot[i].ctx = (void *)items;
        s_slot[i].checks_cap = (uint16_t)count;
        s_slot[i].field.choices = items; /* revision 13: what it suggests */
        s_slot[i].field.nchoices = (int16_t)count;
        return PDA_OK;
    }
    ui_list_t *l = s_w[i].data;
    l->items = items;
    l->count = (int16_t)count;
    l->top = 0;
    if (s_slot[i].kind == PDA_CTL_LIST &&
        (s_w[i].style & (PDA_STYLE_LIST_CHECKS | PDA_STYLE_LIST_OUTLINE | PDA_STYLE_LIST_MULTI))) {
        int rc = checks_fit(&s_slot[i]); /* new items: no marks (or folds) */
        if (rc < 0) {
            return rc;
        }
    }
    if (l->sel >= count) {
        l->sel = (int16_t)(count ? count - 1 : -1);
    }
    if (s_w[i].kind == UI_TABS) {
        l->sel = (int16_t)(l->sel < 0 && count ? 0 : l->sel);
        for (int k = 0; k < s_form.count; k++) {
            if (s_slot[k].tabs_id == id) {
                apply_shown(k);
            }
        }
    }
    if (s_w[i].kind == UI_POPUP) {
        if (l->sel < 0 && count) {
            l->sel = 0;
        }
        s_w[i].text = l->sel >= 0 ? items[l->sel] : s_slot[i].text;
    }
    return PDA_OK;
}

int pda_ctl_set_row_menu(uint16_t id, const char *const *items, int count)
{
    int i = find(id);
    if (i < 0 || (s_slot[i].kind != PDA_CTL_LIST && s_slot[i].kind != PDA_CTL_TABLE) || count < 0 ||
        count > 1000 || (count > 0 && !items)) {
        return PDA_E_INVAL;
    }
    s_slot[i].row_menu = count ? items : NULL;
    s_slot[i].nrow_menu = (uint16_t)count;
    s_w[i].flags = (uint8_t)(count ? s_w[i].flags | UI_F_HOLD : s_w[i].flags & ~UI_F_HOLD);
    return PDA_OK;
}

int pda_ctl_set_group(uint16_t id, int group)
{
    int i = find(id);
    if (i < 0 || group < 0 || group > 255) {
        return PDA_E_INVAL;
    }
    s_w[i].group = (uint8_t)group;
    return PDA_OK;
}

int pda_ctl_set_font(uint16_t id, pda_font_t f)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    s_w[i].font = font(f);
    return PDA_OK;
}

int pda_ctl_show(uint16_t id, bool show)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    s_slot[i].hidden = !show;
    apply_shown(i);
    if (s_w[i].kind == UI_TABS || s_w[i].kind == UI_SPLIT) {
        apply_all(); /* revision 27: the controls in it come and go with it */
    }
    return PDA_OK;
}

int pda_ctl_focus(uint16_t id)
{
    int i = find(id);
    if (i < 0) {
        return PDA_E_INVAL;
    }
    if (s_w[i].kind == UI_FIELD) {
        ui_form_keys_at(&s_form, id);
        DRAW(ui_form_set_focus(&s_form, id));
        return PDA_OK;
    }
    if (!ui_form_focusable(&s_w[i]) && !(s_w[i].flags & UI_F_HIDDEN)) {
        return PDA_E_INVAL; /* revision 28: a control the keyboard reaches (hidden: later) */
    }
    if (s_form.kring || ui_spots_on(&s_form)) { /* the keys are in use: the ring moves there */
        DRAW(ui_form_key_focus(&s_form, id));
    } else {
        ui_form_keys_at(&s_form, id);
    }
    return PDA_OK;
}

int pda_ctl_get_focus(void)
{
    uint16_t k = s_form.kring || !s_form.focus ? s_form.kfocus : s_form.focus;
    return find(k) >= 0 ? k : 0;
}

void pda_form_draw(void)
{
    if (s_sections) { /* revision 59: sections' controls hidden and moved before the first draw */
        apply_all();
        fold_relayout();
    }
    DRAW(ui_form_draw(&s_form));
}

void pda_ctl_draw(uint16_t id)
{
    if (find(id) >= 0) {
        DRAW(ui_form_draw_widget(&s_form, id));
    }
}

/* ---- Menus ----------------------------------------------------------------------------- */

int pda_menu_add(const char *menu, uint16_t id, const char *label, char shortcut)
{
    if (!menu || !label || id == 0) {
        return PDA_E_INVAL;
    }
    int m = 0;
    while (m < s_menubar.count && strcmp(s_menu_store[m].title, menu) != 0) {
        m++;
    }
    if (m == s_menubar.count) {
        if (m == PDA_MAX_MENUS) {
            return PDA_E_LIMIT;
        }
        snprintf(s_menu_store[m].title, sizeof(s_menu_store[m].title), "%s", menu);
        s_menus[m] = (ui_menu_t){s_menu_store[m].title, s_menu_store[m].items, 0};
        s_menubar.count++;
    }
    ui_menu_t *mn = &s_menus[m];
    if (mn->count == PDA_MAX_MENU_ITEMS) {
        return PDA_E_LIMIT;
    }
    char *dst = s_menu_store[m].labels[mn->count];
    snprintf(dst, sizeof(s_menu_store[m].labels[0]), "%s", label);
    char sc = shortcut;
    if (sc >= 'a' && sc <= 'z') {
        sc = (char)(sc - 'a' + 'A');
    }
    s_menu_store[m].items[mn->count] = (ui_menu_item_t){id, dst, (sc >= 'A' && sc <= 'Z') ? sc : 0};
    mn->count++;
    s_form.menu = &s_menubar;
    return PDA_OK;
}

void pda_menu_clear(void)
{
    memset(s_menu_store, 0, sizeof(s_menu_store));
    memset(s_menus, 0, sizeof(s_menus));
    s_menubar = (ui_menubar_t){s_menus, 0};
    s_form.menu = NULL;
}

/* ---- Events ---------------------------------------------------------------------------- */

/* The wait until the app's timer or the status line's end, whichever comes first. */
static void arm_timeout(void)
{
    uint64_t now = hal_time_ms(), due = 0;
    if (s_timer) {
        due = s_timer_at;
    }
    if (s_status_at && (!due || s_status_at < due)) {
        due = s_status_at;
    }
    uint64_t tick = cd_due(); /* revision 26: a countdown's next second */
    if (tick && (!due || tick < due)) {
        due = tick;
    }
    tick = tl_due(); /* revision 56: a timeline's "now" line */
    if (tick && (!due || tick < due)) {
        due = tick;
    }
    tick = game_frame_due(); /* revision 66: a game's next frame, a tune's next note */
    if (tick && (!due || tick < due)) {
        due = tick;
    }
    tick = game_tune_due();
    if (tick && (!due || tick < due)) {
        due = tick;
    }
    os_set_timeout(!due ? -1 : due <= now ? 0 : (int32_t)(due - now));
}

void pda_rt_arm(void)
{
    arm_timeout();
}

void pda_set_timer(int32_t ms)
{
    s_timer = ms >= 0;
    s_timer_at = hal_time_ms() + (uint64_t)(ms < 0 ? 0 : ms);
    if (s_status_at || cd_due() || tl_due() || game_frame_due() || game_tune_due()) {
        arm_timeout();
    } else {
        os_set_timeout(ms < 0 ? -1 : ms); /* as before revision 8 */
    }
}

void pda_exit(void)
{
    os_switch_app(os_home());
}

uint32_t pda_keys_borrow(uint32_t keys)
{
    return keyborrow_set(keys);
}

uint32_t pda_keys_held(void)
{
    return keyborrow_held();
}

static bool key_of(uint16_t code, uint16_t *out)
{
    if (keyborrow_has(code)) { /* revision 73 */
        *out = keyborrow_pda_key(code);
        return true;
    }
    switch (code) {
    case KEY_UP:
        *out = PDA_KEY_UP;
        return true;
    case KEY_DOWN:
        *out = PDA_KEY_DOWN;
        return true;
    case KEY_LEFT:
        *out = PDA_KEY_LEFT;
        return true;
    case KEY_RIGHT:
        *out = PDA_KEY_RIGHT;
        return true;
    case KEY_MENU:
        *out = PDA_KEY_MENU;
        return true;
    case KEY_FIND:
        *out = PDA_KEY_FIND;
        return true;
    default:
        return false;
    }
}

/* The OS pickers, over the whole screen (like pda_alert). */
static bool pick_date(int *y, int *m, int *d)
{
    ui_rect_t clip = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    bool ok = ui_pick_date("Choose a Date", y, m, d);
    ui_fb_set_clip(&clip);
    return ok;
}

static bool pick_time(int *t, bool allow_none)
{
    ui_rect_t clip = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    bool ok = ui_pick_time_one("Choose a Time", t, allow_none);
    ui_fb_set_clip(&clip);
    return ok;
}

/* News from the microphone or a sound playing waits: nudge the app's loop (after a dialog). */
static void media_remind(void)
{
    pda_mic_remind();
    pda_play_remind();
    pda_ble_remind();
    pda_media_remind();
    pda_radio_remind();
}

/* ---- Places for the keys (revision 65) ---- */

int pda_key_spots(const pda_key_spot_t *spots, int count)
{
    if (count < 0 || (count && !spots)) {
        return PDA_E_INVAL;
    }
    if (count > PDA_KEY_SPOTS_MAX) {
        return PDA_E_LIMIT;
    }
    for (int i = 0; i < count; i++) {
        const pda_key_spot_t *s = &spots[i];
        if (s->w <= 0 || s->h <= 0 || s->cols > s->w || s->rows > s->h) {
            return PDA_E_INVAL;
        }
    }
    if (hal_keypad() != HAL_KEYPAD_PHONE) {
        return 0;
    }
    _Static_assert(sizeof(pda_key_spot_t) == sizeof(ui_spot_t) && PDA_KEY_SPOTS_MAX == UI_SPOTS_MAX,
                   "the same places");
    DRAW(ui_spots_set(&s_form, (const ui_spot_t *)spots, count));
    return 1;
}

int pda_key_spot_get(int *cell)
{
    return ui_spots_at(cell);
}

int pda_key_spot_go(int spot, int cell)
{
    if (!ui_spots_go(spot, cell)) {
        return PDA_E_INVAL;
    }
    DRAW(ui_form_key_focus(&s_form, 0));
    if (s_form.focus) {
        DRAW(ui_form_set_focus(&s_form, 0)); /* typing goes to the app, not to a field */
    }
    return PDA_OK;
}

static bool spot_news(pda_event_t *out)
{
    int at, cell;
    if (!ui_spots_news(&at, &cell)) {
        return false;
    }
    out->type = PDA_EVT_SPOT;
    out->id = (uint16_t)(at < 0 ? 0 : at);
    out->value = (int16_t)(at < 0 ? -1 : cell);
    return true;
}

static bool translate(const evt_t *e, pda_event_t *out)
{
    memset(out, 0, sizeof(*out));
    out->time_ms = e->time_ms;
    if (e->type == EVT_APP_STOP) {
        return false;
    }
    if (e->type == EVT_REDRAW) {
        out->type = PDA_EVT_REDRAW;
        return true;
    }
    if (ui_progress_event(e)) {
        return false; /* the progress box is modal: the pen is its own */
    }
    if (e->type == EVT_NIL) {
        if (s_form.track >= 0) {
            pda_rt_clip_begin();
            ui_form_handle(&s_form, e); /* repeating controls */
            pda_rt_clip_end();
            /* the app's timer still comes while the pen is held on a control (a gadget's
               hold, timed by the app) */
            if (!s_timer || hal_time_ms() < s_timer_at) {
                return false;
            }
            s_timer = false;
            arm_timeout();
            out->type = PDA_EVT_TIMER;
            return true;
        }
        tl_tick(); /* revision 56 */
        game_tune_tick(); /* revision 66 */
        if (game_frame_event(out)) {
            arm_timeout();
            return true;
        }
        if (game_tune_due()) {
            arm_timeout();
        }
        uint16_t done = cd_tick(); /* revision 26: countdowns show the new second */
        if (done) {
            arm_timeout();
            out->type = PDA_EVT_CONTROL;
            out->id = done;
            out->value = 0;
            return true;
        }
        if (s_status_at) {
            uint64_t now = hal_time_ms();
            if (now >= s_status_at) {
                s_status_at = 0; /* the status line goes: the app paints over it */
                arm_timeout();
                out->type = PDA_EVT_REDRAW;
                return true;
            }
            if (!s_timer || now < s_timer_at) {
                arm_timeout();
                return false;
            }
        }
        if (!s_timer || hal_time_ms() < s_timer_at) {
            arm_timeout(); /* a countdown's second, or nothing */
            return false;
        }
        s_timer = false;
        arm_timeout();
        out->type = PDA_EVT_TIMER;
        return true;
    }
    pda_rt_clip_begin();
    if (e->type == EVT_PEN_DOWN) { /* revision 57: a tap elsewhere lets a chosen token go */
        for (int i = 0; i < s_form.count; i++) {
            slot_t *t = &s_slot[i];
            if (t->kind == PDA_CTL_TOKENS && t->tok && t->tok->chosen >= 0 &&
                !ui_rect_contains(&s_w[i].r, e->pen.x, e->pen.y)) {
                t->tok->chosen = -1;
                tok_redraw(t);
            }
        }
    }
    if ((e->type == EVT_KEY_DOWN || e->type == EVT_KEY_UP) && keyborrow_has(e->key.code)) {
        pda_rt_clip_end(); /* revision 73: a borrowed button is the app's alone, not the form's */
        out->key = keyborrow_pda_key(e->key.code);
        out->type = e->type == EVT_KEY_DOWN ? PDA_EVT_KEY_DOWN : PDA_EVT_KEY_UP;
        return true;
    }
    s_gadget_pending = false;
    bool used = ui_form_handle(&s_form, e);
    pda_rt_clip_end();
    if (s_gadget_pending) {
        s_gadget_pending = false;
        *out = s_gadget_pen;
        out->time_ms = e->time_ms; /* the form's copy of the event has no time */
        return true;
    }
    if (used) {
        return false;
    }
    switch (e->type) {
    case EVT_PEN_DOWN:
    case EVT_PEN_MOVE:
    case EVT_PEN_UP:
        if (e->type == EVT_PEN_DOWN && (e->pen.y >= s_app_h || e->pen.x >= s_app_w)) {
            return false;
        }
        game_pen(e->type, e->pen.x, e->pen.y); /* revision 66: pda_game_pen */
        out->type = e->type == EVT_PEN_DOWN   ? PDA_EVT_PEN_DOWN
                    : e->type == EVT_PEN_MOVE ? PDA_EVT_PEN_MOVE
                                              : PDA_EVT_PEN_UP;
        out->x = e->pen.x;
        out->y = e->pen.y;
        return true;
    case EVT_KEY_DOWN:
    case EVT_KEY_UP:
        if (!key_of(e->key.code, &out->key)) {
            return false;
        }
        out->type = e->type == EVT_KEY_DOWN ? PDA_EVT_KEY_DOWN : PDA_EVT_KEY_UP;
        return true;
    case EVT_CHAR: {
        for (int i = 0; i < s_form.count && !s_form.focus; i++) { /* revision 57 */
            slot_t *t = &s_slot[i];
            if (t->kind == PDA_CTL_TOKENS && t->tok && t->tok->chosen >= 0 &&
                !(s_w[i].flags & UI_F_HIDDEN)) { /* a token chosen: writing goes there */
                ui_tok_news_t news[UI_TOK_MAX + 2];
                int n = ui_tokens_char(&s_form, &s_w[i], t->tok, e->key.code, news);
                tok_post(s_w[i].id, news, n);
                ui_tokens_post_owed(t->tok);
                if (n > 0 || e->key.code >= ' ' || e->key.code == '\b') {
                    return false;
                }
            }
        }
        slot_t *g = s_grid_typing ? grid_of(s_grid_typing) : NULL;
        if (g && g->grid->cur_row >= 0 && grid_shown(s_grid_typing) &&
            !s_form.focus) { /* writing goes into the grid's cell */
            int what = ui_grid_char(&s_form, widget_of(g), g->grid, e->key.code, &g_row, &g_col);
            if (what != UI_GRID_NOTHING || e->key.code >= ' ' || e->key.code == '\b') {
                return grid_news(g, what, out);
            }
        }
    }
        out->type = PDA_EVT_CHAR;
        out->key = e->key.code;
        return true;
    case EVT_CTL_SELECT: {
        int i = find(e->ctl.id);
        if (i >= 0 && s_slot[i].kind == PDA_CTL_SECTION && s_slot[i].sec) { /* revision 59 */
            sec_set(i, !s_slot[i].sec->open);
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = s_slot[i].sec->open;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_STEPS && s_slot[i].steps) { /* revision 58 */
            ui_steps_t *st = s_slot[i].steps;
            int what;
            if (e->ctl.value == UI_STEPS_BACK && st->cur > 0) {
                pda_steps_go(e->ctl.id, st->cur - 1);
                what = PDA_STEP_BACK;
            } else if (e->ctl.value == UI_STEPS_NEXT && st->cur < st->count - 1) {
                pda_steps_go(e->ctl.id, st->cur + 1);
                what = PDA_STEP_NEXT;
            } else if (e->ctl.value == UI_STEPS_NEXT) {
                what = PDA_STEP_DONE;
            } else {
                return false;
            }
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = st->cur;
            out->x = st->cur;
            out->key = (uint16_t)what;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_TOKENS && s_slot[i].tok) { /* revision 57 */
            if (e->ctl.col == 1) { /* news (tok_post) */
                out->type = PDA_EVT_CONTROL;
                out->id = e->ctl.id;
                out->value = (int16_t)((e->ctl.value & 0xFF) - 1);
                out->x = out->value; /* the Lua runtime reads the token through it */
                out->key = (uint16_t)(e->ctl.value >> 8);
                return true;
            }
            if (s_form.focus) { /* what is written goes to the tokens now */
                DRAW(ui_form_set_focus(&s_form, 0));
            }
            ui_tok_news_t news[UI_TOK_MAX + 2];
            int n = ui_tokens_tap(&s_form, &s_w[i], s_slot[i].tok, e->ctl.value, news);
            tok_post(e->ctl.id, news, n);
            ui_tokens_post_owed(s_slot[i].tok);
            return false;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_TIMELINE && s_slot[i].tl) { /* revision 56 */
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = (int16_t)((e->ctl.value & 0xFF) - 1); /* timeline.c packs them */
            out->x = e->ctl.col;
            out->key = (uint16_t)(e->ctl.value >> 8);
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_TILES) { /* revision 67: the tile, a hold */
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = e->ctl.value;
            out->key = e->ctl.col ? PDA_CTL_TILE_HELD : 0;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_DATE_RANGE) { /* revision 62 */
            slot_t *s = &s_slot[i];
            int32_t a = s->dates.first, b = s->dates.last;
            if (!pick_range(NULL, &a, &b, s->dates.max)) {
                return false;
            }
            s->dates.first = a;
            s->dates.last = b;
            dates_text(s);
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = 1;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_DATE) {
            slot_t *s = &s_slot[i];
            int y = s->date.year, m = s->date.month, d = s->date.day;
            if (!pick_date(&y, &m, &d)) {
                return false;
            }
            pda_ctl_set_date(e->ctl.id, y, m, d);
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = 1;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_SPLIT) { /* revision 27: Back */
            s_slot[i].split.shown = 0;
            apply_all();
            DRAW(ui_form_draw(&s_form));
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = 0;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_DURATION) { /* revision 26 */
            slot_t *s = &s_slot[i];
            int32_t v = s->dur_secs;
            if (!pick_duration("Choose a Length", &v, s->dur_seconds)) {
                return false;
            }
            pda_ctl_set_value(e->ctl.id, (int)v);
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = 1;
            return true;
        }
        if (i >= 0 && s_slot[i].kind == PDA_CTL_TIME) {
            slot_t *s = &s_slot[i];
            int t = s->minutes;
            if (!pick_time(&t, s->no_time)) {
                return false;
            }
            pda_ctl_set_value(e->ctl.id, t);
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = (int16_t)t;
            return true;
        }
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    }
    case EVT_LST_SELECT: {
        int i = find(e->ctl.id);
        if (i >= 0 && s_slot[i].kind == PDA_CTL_TABS) {
            apply_tabs(e->ctl.id);
        }
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    }
    case EVT_POPUP_SELECT: {
        int i = find(e->ctl.id);
        if (i >= 0 && s_slot[i].kind == PDA_CTL_FIELD) { /* a combo field's arrow */
            slot_t *s = &s_slot[i];
            ui_widget_t *w = &s_w[i];
            if (!s->ctx || !s->checks_cap) {
                return false;
            }
            ui_list_t l = {
                .items = (const char *const *)s->ctx, .count = (int16_t)s->checks_cap, .sel = -1};
            const char *now = ((ui_field_t *)w->data)->buf;
            for (int k = 0; k < l.count; k++) {
                if (!strcmp(l.items[k], now)) {
                    l.sel = (int16_t)k;
                }
            }
            int choice = ui_popup_list(&l, ui_rect(w->r.x, w->r.y + w->r.h, w->r.w, 0), 8);
            if (choice < 0) {
                return false;
            }
            ui_field_set_text(&s_form, e->ctl.id, l.items[choice]);
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
            out->type = PDA_EVT_CONTROL;
            out->id = e->ctl.id;
            out->value = (int16_t)strlen(l.items[choice]);
            return true;
        }
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    }
    case EVT_ROW_HOLD: {
        int i = find(e->ctl.id);
        if (i < 0 || !s_slot[i].nrow_menu) {
            return false;
        }
        int16_t was = s_slot[i].table.sel;
        if (s_slot[i].kind == PDA_CTL_TABLE) { /* the held row, dark while its menu shows */
            s_slot[i].table.sel = e->ctl.value;
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
        }
        int item = ui_row_menu(s_slot[i].row_menu, s_slot[i].nrow_menu);
        if (s_slot[i].kind == PDA_CTL_TABLE) {
            s_slot[i].table.sel = was;
        }
        DRAW(ui_form_draw_widget(&s_form, e->ctl.id)); /* the held row, as it was */
        if (item < 0) {
            return false;
        }
        out->type = PDA_EVT_ROW_MENU;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        out->key = (uint16_t)item;
        out->x = e->ctl.col;
        return true;
    }
    case EVT_APPNET:
        if (!appnet_live(e->ctl.id)) {
            return false; /* a closed one's, or a stopped app's */
        }
        out->type = PDA_EVT_NET;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        out->key = (uint16_t)e->ctl.col;
        return true;
    case EVT_TBL_SORT: {
        slot_t *g = grid_of(e->ctl.id);
        if (g) { /* a grid sorts itself; the app hears of it */
            ui_grid_sort(g->grid, e->ctl.value, e->ctl.col != 0);
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
        }
    }
        out->type = PDA_EVT_SORT;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        out->key = (uint16_t)e->ctl.col;
        return true;
    case EVT_ROW_MOVED:
        out->type = PDA_EVT_ROW_MOVED;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        out->key = (uint16_t)e->ctl.col;
        return true;
    case EVT_CTL_REPEAT:
    case EVT_SCL_CHANGED:
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    case EVT_TBL_SELECT: {
        slot_t *g = grid_of(e->ctl.id);
        if (g) {
            return grid_news(g, ui_grid_tap(&s_form, widget_of(g), g->grid, e->ctl.value,
                                            e->ctl.col, &g_row, &g_col),
                             out);
        }
        slot_t *s = slot_of(e->ctl.id, PDA_CTL_TABLE);
        if (s) {
            s->table.sel = e->ctl.value;
            DRAW(ui_form_draw_widget(&s_form, e->ctl.id));
        }
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        out->x = e->ctl.col;
        return true;
    }
    case EVT_FLD_CHANGED: {
        /* Only the app's own fields: a dialog's field (pda_prompt) can leave a change
           queued whose id is one of the app's other controls. */
        int i = find(e->ctl.id);
        if (i < 0 || s_w[i].kind != UI_FIELD || !s_w[i].data) {
            return false;
        }
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = (int16_t)((ui_field_t *)s_w[i].data)->len;
        return true;
    }
    case EVT_MENU:
        out->type = PDA_EVT_MENU;
        out->id = e->ctl.id;
        return true;
    case EVT_EXP:
        if (pda_mic_owns(e) || pda_play_owns(e)) {
            return false;
        }
        out->type = PDA_EVT_MODULE;
        switch (e->ctl.id) {
        case EXP_EV_READY:
            out->id = PDA_MODULE_READY;
            return true;
        case EXP_EV_REMOVED:
            out->id = PDA_MODULE_REMOVED;
            return true;
        case HAL_EXP_EV_INT:
            out->id = PDA_MODULE_INT;
            return true;
        case HAL_EXP_EV_UART:
            out->id = PDA_MODULE_DATA;
            return true;
        default:
            return false;
        }
    case EVT_FEATURE:
        out->type = PDA_EVT_FEATURE;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    case EVT_REMINDER:
        out->type = PDA_EVT_REMINDER;
        out->value = (int16_t)e->ctl.id;
        return true;
    case EVT_SPEECH:
        return pda_speech_translate(e, out);
    case EVT_DESCRIBE:
        if (!ui_say_app_at) {
            return false;
        }
        out->type = PDA_EVT_DESCRIBE;
        out->x = e->pen.x;
        out->y = e->pen.y;
        return true;
    case EVT_TOAST:
        out->type = PDA_EVT_TOAST;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    default:
        return false;
    }
}

bool pda_rt_translate(const evt_t *e, pda_event_t *out)
{
    bool r = translate(e, out);
    checks_update(); /* revision 60: fields checked as the cursor leaves them and as they mend */
    if (r) {
        media_remind(); /* one event at a time */
        return true;
    }
    return spot_news(out) || pda_mic_news(out) || pda_play_news(out) || pda_ble_news(out) || pda_media_news(out) ||
           pda_radio_news(out);
}

/* ---- Dialogs, time --------------------------------------------------------------------- */

int pda_alert(pda_alert_kind_t kind, const char *title, const char *message, const char *buttons)
{
    static const ui_alert_kind_t kinds[] = {UI_ALERT_INFO, UI_ALERT_CONFIRM, UI_ALERT_WARNING,
                                            UI_ALERT_ERROR};
    ui_alert_kind_t k = (unsigned)kind < 4 ? kinds[kind] : UI_ALERT_INFO;
    ui_rect_t clip = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    int r = ui_alert(k, title ? title : "", message ? message : "",
                     buttons && buttons[0] ? buttons : "OK");
    ui_fb_set_clip(&clip);
    media_remind();
    return r;
}

/* Dialogs draw over the whole screen, not only the app's 240 x 240. */
#define WHOLE(stmt)                                                                                \
    do {                                                                                           \
        ui_rect_t clip_ = ui_fb_get_clip();                                                        \
        ui_fb_set_clip(NULL);                                                                      \
        stmt;                                                                                      \
        ui_fb_set_clip(&clip_);                                                                    \
        media_remind();                                                                          \
    } while (0)

int pda_prompt(const char *title, const char *label, char *buf, int cap, unsigned flags)
{
    if (!buf || cap < 1) {
        return PDA_E_INVAL;
    }
    buf[cap - 1] = '\0';
    bool ok;
    if (flags & PDA_CTL_F_PASSWORD) {
        WHOLE(ok = ui_prompt_password(title ? title : "", label, buf, cap));
    } else if (flags & PDA_CTL_F_NUMBER) {
        WHOLE(ok = ui_prompt_number(title ? title : "", label, buf, cap));
    } else {
        WHOLE(ok = ui_prompt(title ? title : "", label, buf, cap));
    }
    return ok ? 1 : 0;
}

/* ---- Revision 24: pictures ---- */

static bool valid_name(const char *name);
static bool file_path(const char *name, char *out, size_t cap);
static bool read_path(const char *name, char *out, size_t cap);

/* The most pixels a picture is kept at (bigger ones are shrunk when loaded; zooming in
 * past that enlarges its pixels): 384 KB of the app heap. */
#define IMAGE_PIXELS (512L * 768L)

/* A picture's name: a file in the app's folder (as pda_file_*), or "pkg:" and a path
 * inside the app's own package (folders by "/"; each part a file name). */
static bool image_path(const char *name, char *out, size_t cap)
{
    if (!name || strncmp(name, "pkg:", 4) != 0) {
        return read_path(name, out, cap); /* also the file it was opened with (revision 45) */
    }
    const char *rel = name + 4, *part = rel;
    for (const char *c = rel;; c++) {
        if (*c == '/' || !*c) {
            char seg[PDA_FILE_NAME_MAX + 1];
            size_t n = (size_t)(c - part);
            if (n == 0 || n > PDA_FILE_NAME_MAX) {
                return false;
            }
            memcpy(seg, part, n);
            seg[n] = '\0';
            if (!valid_name(seg)) {
                return false; /* also refuses "." and ".." (they start with a dot) */
            }
            if (!*c) {
                break;
            }
            part = c + 1;
        }
    }
    char dir[HAL_FS_PATH_MAX];
    pkg_dir(s_id, dir, sizeof(dir));
    return s_id[0] && (size_t)snprintf(out, cap, "%s/%s", dir, rel) < cap;
}

bool pda_rt_image_path(const char *name, char *out, size_t cap)
{
    return image_path(name, out, cap);
}

static int image_rc(int rc)
{
    switch (rc) {
    case JPEG_OK: return PDA_OK;
    case JPEG_EOPEN: return PDA_E_NOENT;
    case JPEG_EMEM: return PDA_E_NOMEM;
    default: return PDA_E_FORMAT;
    }
}

int pda_picture_size(const char *name, int *w, int *h)
{
    char p[HAL_FS_PATH_MAX];
    int iw = 0, ih = 0;
    if (!image_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    int rc = image_rc(image_size(p, &iw, &ih));
    if (w) {
        *w = iw;
    }
    if (h) {
        *h = ih;
    }
    return rc;
}

/* ---- Revision 47 ---- */

int pda_play(const char *name, int volume)
{
    char path[160];
    if (!name || !name[0] || volume > 100 || !image_path(name, path, sizeof(path))) {
        return PDA_E_INVAL;
    }
    return pda_play_path(path, volume);
}

int pda_picture_decode(const char *name, int box_w, int box_h, uint8_t *gray, int cap, int *w, int *h)
{
    char p[HAL_FS_PATH_MAX];
    int gw = 0, gh = 0;
    if (w) {
        *w = 0;
    }
    if (h) {
        *h = 0;
    }
    if (!gray || box_w < 1 || box_h < 1 || box_w > PNG_MAX_SIDE || box_h > PNG_MAX_SIDE ||
        !image_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    if (cap < 0 || (long)cap < (long)box_w * box_h) {
        return PDA_E_LIMIT;
    }
    int rc = image_rc(image_decode_fit(p, box_w, box_h, gray, &gw, &gh));
    if (rc == PDA_OK) {
        if (w) {
            *w = gw;
        }
        if (h) {
            *h = gh;
        }
    }
    return rc;
}

void pda_gray(int x, int y, int w, int h, const uint8_t *gray)
{
    if (!gray || w < 1 || h < 1 || w > 1000 || h > 1000) {
        return;
    }
    size_t mark = os_app_heap_mark();
    uint8_t *bits = os_app_alloc_raw((size_t)((w + 7) / 8) * (size_t)h);
    if (bits) {
        jpeg_dither(gray, w, h, bits);
        DRAW(ui_fb_fill_rect(lim(x), lim(y), w, h, UI_WHITE); ui_fb_bitmap(lim(x), lim(y), bits, w, h, (w + 7) / 8, UI_BLACK));
    }
    os_app_heap_release(mark);
}

int pda_ctl_set_picture(uint16_t id, const char *name)
{
    slot_t *s = slot_of(id, PDA_CTL_PICTURE);
    if (!s) {
        return PDA_E_INVAL;
    }
    checks_free(s); /* the picture before */
    if (!name || !*name) {
        return PDA_OK;
    }
    char p[HAL_FS_PATH_MAX];
    if (!image_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    ui_image_t *im = &s->img;
    int iw, ih, rc = image_size(p, &iw, &ih);
    uint8_t *gray = NULL;
    if (rc == JPEG_OK) {
        int bw = iw, bh = ih;
        if ((long)iw * ih > IMAGE_PIXELS) { /* shrink to IMAGE_PIXELS, shape kept */
            double k = sqrt((double)IMAGE_PIXELS / ((double)iw * ih));
            bw = (int)(iw * k);
            bh = (int)(ih * k);
            bw = bw < 1 ? 1 : bw;
            bh = bh < 1 ? 1 : bh;
        }
        gray = amalloc(&s_mem, (size_t)bw * bh);
        rc = gray ? JPEG_OK : JPEG_EMEM;
        int gw = 0, gh = 0;
        if (rc == JPEG_OK) {
            rc = image_decode_fit(p, bw, bh, gray, &gw, &gh);
        }
        if (rc == JPEG_OK) {
            ui_widget_t *wd = &s_w[find(id)];
            im->work = amalloc(&s_mem, UI_IMAGE_WORK(wd->r.w, wd->r.h));
            rc = im->work ? JPEG_OK : JPEG_EMEM;
            im->work_w = wd->r.w;
            im->work_h = wd->r.h;
        }
        if (rc == JPEG_OK) {
            im->gray = gray;
            im->gw = (int16_t)gw;
            im->gh = (int16_t)gh;
            im->iw = (int16_t)iw;
            im->ih = (int16_t)ih;
            return PDA_OK;
        }
    }
    if (gray) {
        afree(&s_mem, gray);
    }
    checks_free(s);
    im->message = image_error_text(rc); /* shown in its place */
    return image_rc(rc);
}

/* ---- Revision 22: styled text, finding ---- */

/* Revision 23: a QR code's modules from its text, at the style's level. */
static int qr_encode(slot_t *s, int style)
{
    static const uint8_t level[] = {QRENC_M, QRENC_L, QRENC_Q, QRENC_H}; /* by style */
    if (!s->qr_text) {
        s->qr.size = 0;
        return PDA_OK;
    }
    if (!s->qr.bits) {
        s->qr.bits = amalloc(&s_mem, QRENC_BITS_MAX);
        if (!s->qr.bits) {
            return PDA_E_NOMEM;
        }
    }
    uint8_t *work = amalloc(&s_mem, QRENC_WORK_BYTES);
    if (!work) {
        return PDA_E_NOMEM;
    }
    int size = qrenc_make((const uint8_t *)s->qr_text, s->qr_len, level[style & 3], 1,
                          (uint8_t *)s->qr.bits, work);
    afree(&s_mem, work);
    s->qr.size = (int16_t)(size > 0 ? size : -1); /* -1: too long for a code */
    return PDA_OK;
}

static int qr_set(slot_t *s, const char *text, size_t n, int style)
{
    if (!text) {
        n = 0;
    }
    if (n > PDA_QR_MAX) {
        n = PDA_QR_MAX + 1; /* kept as too long */
    }
    char *copy = NULL;
    if (n) {
        copy = amalloc(&s_mem, n);
        if (!copy) {
            return PDA_E_NOMEM;
        }
        memcpy(copy, text, n);
    }
    if (s->qr_text) {
        afree(&s_mem, s->qr_text);
    }
    s->qr_text = copy;
    s->qr_len = (uint16_t)n;
    return qr_encode(s, style);
}

int pda_ctl_set_long_text(uint16_t id, const char *text)
{
    slot_t *s = slot_of(id, -1);
    if (s && s->kind == PDA_CTL_QR) {
        return qr_set(s, text, text ? strlen(text) : 0, s_w[find(id)].style);
    }
    if (!s || s->kind != PDA_CTL_TEXTVIEW) {
        return PDA_E_INVAL;
    }
    size_t n = text ? strlen(text) : 0;
    if (n > PDA_LONG_TEXT_MAX) {
        n = PDA_LONG_TEXT_MAX;
    }
    char *copy = NULL;
    if (n) {
        copy = amalloc(&s_mem, n);
        if (!copy) {
            return PDA_E_NOMEM;
        }
        memcpy(copy, text, n);
    }
    checks_free(s);
    s->rich.text = copy;
    s->rich.len = (uint16_t)n;
    s->rich.top = 0;
    s->rich.hl_start = s->rich.hl_end = 0;
    s->rich.press = 0;
    ui_rich_changed(&s->rich);
    return PDA_OK;
}

/* Revision 70: the same, any bytes (the encoder works on bytes and a length already). */
int pda_ctl_set_qr_bytes(uint16_t id, const void *data, int len)
{
    slot_t *s = slot_of(id, PDA_CTL_QR);
    if (!s || len < 0) {
        return PDA_E_INVAL;
    }
    return qr_set(s, (const char *)data, (size_t)len, s_w[find(id)].style);
}

int pda_ctl_get_link(uint16_t id, int n, char *buf, int cap)
{
    slot_t *s = slot_of(id, PDA_CTL_TEXTVIEW);
    if (!s || !buf || cap < 1) {
        return PDA_E_INVAL;
    }
    int r = ui_rich_link_target(&s->rich, n, buf, cap);
    if (r < 0) {
        buf[0] = '\0';
        return PDA_E_INVAL;
    }
    return r;
}

int pda_ctl_find(uint16_t id, const char *text, int dir, int *count)
{
    int r;
    DRAW(r = ui_form_find(&s_form, id, text ? text : "", dir < 0 ? -1 : dir > 0 ? 1 : 0, count));
    return r < 0 ? PDA_E_INVAL : r;
}

/* ---- Screen reader (revision 77) -------------------------------------------------------- */

int pda_say_mode(void)
{
    return !ui_say_on() ? PDA_SAY_OFF : ui_say_touch ? PDA_SAY_TOUCH : PDA_SAY_ON;
}

void pda_say(const char *text)
{
    ui_say(text);
}

void pda_say_more(const char *text)
{
    ui_say_more(text);
}

/* Touch to hear on the app's own drawing: it is asked (EVT_DESCRIBE -> PDA_EVT_DESCRIBE). */
static bool describe_ask(int x, int y)
{
    evt_post_pen(EVT_DESCRIBE, x, y);
    return true;
}

void pda_say_describe(int on)
{
    ui_say_app_at = on ? describe_ask : NULL;
}

int pda_ctl_find_nth(uint16_t id, const char *text, int nth)
{
    int r;
    DRAW(r = ui_form_find_nth(&s_form, id, text ? text : "", nth));
    return r < 0 ? PDA_E_INVAL : r;
}

int pda_find_bar(uint16_t id)
{
    int r;
    DRAW(r = ui_find_bar(&s_form, id));
    return r < 0 ? PDA_E_INVAL : r;
}

int pda_pick_symbol(void)
{
    int r;
    WHOLE(r = ui_pick_symbol());
    return r;
}

int pda_choose(const char *title, const char *const *items, int count, int sel)
{
    if (!items || count <= 0 || count > 32767) {
        return -1;
    }
    int r;
    WHOLE(r = ui_choose(title ? title : "", items, count, sel));
    return r;
}

/* pda_choose_find's items, and which of them the rows on screen are. */
#define LOOK_ROWS 100
typedef struct {
    const char *const *items;
    int count;
    int row[LOOK_ROWS];
} look_t;

static int look_fill(void *ctx, const char *text, const char **rows, int max, bool *more)
{
    look_t *l = ctx;
    int n = 0;
    for (int i = 0; i < l->count; i++) {
        const char *s = l->items[i] ? l->items[i] : "";
        if (!ui_find_words(s, text)) {
            continue;
        }
        if (n == max) {
            *more = true;
            break;
        }
        l->row[n] = i;
        rows[n++] = s;
    }
    return n;
}

int pda_choose_find(const char *title, const char *hint, const char *const *items, int count,
                    const char *other, char *typed, int cap)
{
    if ((!items && count) || count < 0 || (typed && cap < 2)) {
        return PDA_CHOSE_NONE;
    }
    char own[64];
    const char *rows[LOOK_ROWS];
    look_t l = {.items = items, .count = count};
    int r;
    WHOLE(r = ui_choose_find(title ? title : "", hint ? hint : "Find", rows, LOOK_ROWS, look_fill,
                             &l, other && other[0] ? other : NULL, typed ? typed : own,
                             typed ? (cap > 256 ? 256 : cap) : (int)sizeof(own)));
    return r >= 0 ? l.row[r] : r == UI_FIND_OTHER ? PDA_CHOSE_OTHER : PDA_CHOSE_NONE;
}

int pda_prompt_number(const char *title, const char *label, int32_t *value, int32_t min,
                      int32_t max)
{
    if (!value) {
        return PDA_E_INVAL;
    }
    bool ok;
    WHOLE(ok = ui_prompt_range(title ? title : "", label, value, min, max));
    return ok ? 1 : 0;
}

int pda_progress_open(const char *title, const char *message)
{
    bool r;
    WHOLE(r = ui_progress_open(title ? title : "", message ? message : ""));
    return r ? 1 : 0;
}

int pda_progress_set(int percent, const char *message)
{
    bool r;
    WHOLE(r = ui_progress_set(percent, message));
    return r ? 1 : 0;
}

void pda_progress_close(void)
{
    WHOLE(ui_progress_close());
}

void pda_status(const char *message, int ms)
{
    if (!message) {
        if (s_status_at) {
            s_status_at = 0;
            arm_timeout();
            evt_post_simple(EVT_REDRAW);
        }
        return;
    }
    ms = ms <= 0 ? 2000 : ms > 10000 ? 10000 : ms;
    const ui_font_t *fn = &ui_font_std;
    int h = fn->line_height + 4;
    ui_rect_t r = ui_rect(0, s_app_h - h, s_app_w, h);
    DRAW(ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_TITLE_BG));
         ui_text_draw_trunc(fn, r.x + 4, ui_text_center_y(fn, r.y, r.h), message, r.w - 8,
                            ui_role(UI_ROLE_TITLE_TEXT)));
    s_status_at = hal_time_ms() + (uint64_t)ms;
    arm_timeout();
}

int pda_toast(const char *message, const char *action, int ms)
{
    if (os_background()) {
        return 0; /* nobody would see it */
    }
    return ui_toast(message ? message : "", action, ms);
}

int64_t pda_time(void)
{
    return tz_now();
}

int64_t pda_time_utc(void)
{
    return hal_rtc_get();
}

uint32_t pda_millis(void)
{
    return (uint32_t)hal_time_ms();
}

void pda_datetime(int64_t t, pda_datetime_t *out)
{
    dt_t d;
    dt_from_secs(t, &d);
    *out = (pda_datetime_t){d.year, d.month, d.day, d.hour, d.min, d.sec, d.wday};
}

/* ---- Files ----------------------------------------------------------------------------- */

static bool valid_name(const char *name)
{
    if (!name || !name[0] || strlen(name) > PDA_FILE_NAME_MAX || name[0] == '.') {
        return false;
    }
    for (const char *c = name; *c; c++) {
        bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                  (*c >= '0' && *c <= '9') || *c == '.' || *c == '-' || *c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static int map_fs(int rc)
{
    switch (rc) {
    case HAL_FS_ENOENT:
        return PDA_E_NOENT;
    case HAL_FS_EEXIST:
        return PDA_E_EXIST;
    case HAL_FS_ENOSPC:
        return PDA_E_NOSPC;
    case HAL_FS_EINVAL:
        return PDA_E_INVAL;
    case HAL_FS_EMFILE:
        return PDA_E_LIMIT;
    default:
        return rc < 0 ? PDA_E_IO : rc;
    }
}

static bool file_path(const char *name, char *out, size_t cap)
{
    return valid_name(name) && s_dir[0] && (size_t)snprintf(out, cap, "%s/%s", s_dir, name) < cap;
}

/* For reading: also the file the app was opened with, by its full path (revision 45). */
static bool read_path(const char *name, char *out, size_t cap)
{
    if (open_launch_file(name)) {
        return (size_t)snprintf(out, cap, "%s", name) < cap;
    }
    return file_path(name, out, cap);
}

/* ---- Revision 10 ---- */

int pda_ctl_get_bitmap(uint16_t id, uint8_t *out, int cap)
{
    slot_t *s = slot_of(id, PDA_CTL_SKETCH);
    if (!s || cap < 0) {
        return PDA_E_INVAL;
    }
    int need = s->bitmap.stride * s->bitmap.h;
    if (out && cap >= need) {
        memcpy(out, s->bitmap.bits, (size_t)need);
    }
    return need;
}

typedef struct {
    const uint8_t *bits;
    int stride;
} png_src_t;

static void png_bits_row(void *ctx, int y, uint8_t *row)
{
    const png_src_t *p = ctx;
    const uint8_t *src = p->bits + y * p->stride;
    for (int x = 0; x < p->stride * 8; x++) {
        row[x] = (uint8_t)((src[x / 8] >> (7 - x % 8)) & 1);
    }
}

int pda_bitmap_save_png(const char *name, int w, int h, const uint8_t *bits)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p)) || !bits || w < 1 || h < 1 || w > 2048 || h > 2048) {
        return PDA_E_INVAL;
    }
    png_src_t src = {bits, (w + 7) / 8};
    uint8_t *row = amalloc(&s_mem, (size_t)src.stride * 8); /* a whole row of bytes */
    if (!row) {
        return PDA_E_NOMEM;
    }
    static const uint8_t pal[6] = {255, 255, 255, 0, 0, 0}; /* paper, ink */
    fs_mkdirs(s_dir);
    int rc = png_write_indexed(p, w, h, pal, 2, NULL, 0, png_bits_row, &src, row);
    afree(&s_mem, row);
    return map_fs(rc);
}

int pda_file_read(const char *name, void *buf, int cap)
{
    char p[HAL_FS_PATH_MAX];
    if (!read_path(name, p, sizeof(p)) || !buf || cap < 0) {
        return PDA_E_INVAL;
    }
    int fd = hal_fs_open(p, HAL_FS_READ);
    if (fd < 0) {
        return map_fs(fd);
    }
    int n = hal_fs_read(fd, buf, cap);
    hal_fs_close(fd);
    return map_fs(n);
}

int pda_file_read_at(const char *name, uint32_t offset, void *buf, int cap)
{
    char p[HAL_FS_PATH_MAX];
    if (!read_path(name, p, sizeof(p)) || !buf || cap < 0) {
        return PDA_E_INVAL;
    }
    int fd = hal_fs_open(p, HAL_FS_READ);
    if (fd < 0) {
        return map_fs(fd);
    }
    int32_t at = offset > 0 ? hal_fs_seek(fd, offset) : 0;
    int n = at < 0 ? at : (uint32_t)at != offset ? 0 : hal_fs_read(fd, buf, cap);
    hal_fs_close(fd);
    return map_fs(n);
}

int pda_file_size(const char *name)
{
    char p[HAL_FS_PATH_MAX];
    if (!read_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    hal_fs_entry_t e;
    int rc = hal_fs_stat(p, &e);
    if (rc < 0) {
        return map_fs(rc);
    }
    return e.is_dir ? PDA_E_NOENT : (int)e.size;
}

int pda_file_write(const char *name, const void *data, int len)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p)) || len < 0 || (len > 0 && !data)) {
        return PDA_E_INVAL;
    }
    fs_mkdirs(s_dir);
    return map_fs(fs_write_file(p, data, len));
}

/* Revision 36: big files written in parts. */
int pda_file_append(const char *name, const void *data, int len)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p)) || len < 0 || (len > 0 && !data)) {
        return PDA_E_INVAL;
    }
    fs_mkdirs(s_dir);
    int fd = hal_fs_open(p, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        return map_fs(fd);
    }
    int n = len ? hal_fs_write(fd, data, len) : 0;
    int rc = hal_fs_close(fd);
    if (n >= 0 && n != len) {
        n = HAL_FS_EIO; /* the card is full */
    }
    return map_fs(n < 0 ? n : rc < 0 ? rc : 0);
}

int pda_file_write_at(const char *name, uint32_t offset, const void *data, int len)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p)) || len < 0 || (len > 0 && !data)) {
        return PDA_E_INVAL;
    }
    hal_fs_entry_t e;
    int rc = hal_fs_stat(p, &e);
    if (rc < 0 || e.is_dir) {
        return rc < 0 ? map_fs(rc) : PDA_E_NOENT;
    }
    if (offset > e.size) {
        return PDA_E_INVAL; /* no gaps */
    }
    int fd = hal_fs_open(p, HAL_FS_WRITE | HAL_FS_UPDATE);
    if (fd < 0) {
        return map_fs(fd);
    }
    int32_t at = hal_fs_seek(fd, offset);
    int n = at;
    if (at >= 0) {
        n = (uint32_t)at != offset ? HAL_FS_EIO : len ? hal_fs_write(fd, data, len) : 0;
    }
    rc = hal_fs_close(fd);
    if (n >= 0 && n != len) {
        n = HAL_FS_EIO;
    }
    return map_fs(n < 0 ? n : rc < 0 ? rc : 0);
}

int pda_file_rename(const char *from, const char *to)
{
    char a[HAL_FS_PATH_MAX], b[HAL_FS_PATH_MAX];
    if (!file_path(from, a, sizeof(a)) || !file_path(to, b, sizeof(b))) {
        return PDA_E_INVAL;
    }
    hal_fs_entry_t e;
    int rc = hal_fs_stat(a, &e);
    if (rc < 0 || e.is_dir) {
        return rc < 0 ? map_fs(rc) : PDA_E_NOENT;
    }
    if (strcmp(a, b) == 0) {
        return PDA_OK;
    }
    return map_fs(hal_fs_rename(a, b));
}

int pda_file_remove(const char *name)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    return map_fs(hal_fs_remove(p));
}

int pda_file_list(int index, char *name, int cap)
{
    if (!name || cap < 1 || index < 0) {
        return PDA_E_INVAL;
    }
    int dh = hal_fs_dir_open(s_dir);
    if (dh == HAL_FS_ENOENT) {
        return 0; /* nothing written yet */
    }
    if (dh < 0) {
        return map_fs(dh);
    }
    hal_fs_entry_t e;
    int rc, found = 0;
    while ((rc = hal_fs_dir_read(dh, &e)) == 1) {
        if (e.is_dir || !valid_name(e.name)) {
            continue; /* e.g. a half-written "name~" */
        }
        if (index-- == 0) {
            snprintf(name, (size_t)cap, "%s", e.name);
            found = 1;
            break;
        }
    }
    hal_fs_dir_close(dh);
    return rc < 0 ? map_fs(rc) : found;
}

/* ---- Documents for other apps (revision 30) ---------------------------------------------- */

#define DOC_BOOK_DIR "/sd/PDA/books"

/* Length of the UTF-8 sequence at s if it is a whole, valid one; 0 if not. */
static int utf8_len(const unsigned char *s)
{
    int n = s[0] < 0x80             ? 1
            : (s[0] & 0xE0) == 0xC0 ? 2
            : (s[0] & 0xF0) == 0xE0 ? 3
            : (s[0] & 0xF8) == 0xF0 ? 4
                                    : 0;
    if (n == 0 || (n == 2 && s[0] < 0xC2)) {
        return 0;
    }
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            return 0;
        }
    }
    return n;
}

bool pda_doc_file_name(const char *title, int n, const char *ext, char *out, int cap)
{
    char base[PDA_DOC_TITLE_MAX + 1];
    int len = 0;
    bool space = false; /* runs of spaces and tabs become one space */
    const unsigned char *s = (const unsigned char *)(title ? title : "");
    while (*s) {
        if (*s == ' ' || *s == '\t') {
            s++;
            if (len > 0 && !space && len < PDA_DOC_TITLE_MAX) {
                base[len++] = ' ';
            }
            space = true;
            continue;
        }
        space = false;
        int k = utf8_len(s);
        if (k == 0 || *s < 0x20 || *s == 0x7F || strchr("/\\:*?\"<>|", *s)) {
            s += k ? k : 1;
            k = 1; /* one '-' in its place */
            if (len + k > PDA_DOC_TITLE_MAX) {
                break;
            }
            base[len++] = '-';
            continue;
        }
        if (len + k > PDA_DOC_TITLE_MAX) {
            break;
        }
        memcpy(base + len, s, (size_t)k);
        len += k;
        s += k;
    }
    while (len > 0 && (base[len - 1] == ' ' || base[len - 1] == '-' || base[len - 1] == '.')) {
        len--;
    }
    int start = 0;
    while (start < len && base[start] == '.') { /* no hidden files */
        start++;
    }
    base[len] = 0;
    const char *b = start < len ? base + start : "Untitled";
    int w = n > 1 ? snprintf(out, (size_t)cap, "%s %d%s", b, n, ext)
                  : snprintf(out, (size_t)cap, "%s%s", b, ext);
    return w > 0 && w < cap;
}

int pda_save_document(int kind, const char *title, const char *ext, const void *data, int len,
                      char *saved, int cap)
{
    if (saved && cap > 0) {
        saved[0] = 0;
    }
    if (kind != PDA_DOC_BOOK || !ext || (strcmp(ext, ".md") && strcmp(ext, ".txt")) || len < 0 ||
        len > PDA_DOC_MAX || (len > 0 && !data)) {
        return PDA_E_INVAL;
    }
    if (!hal_fs_mounted("/sd")) {
        return PDA_E_NOENT;
    }
    int rc = fs_mkdirs(DOC_BOOK_DIR);
    if (rc < 0 && rc != HAL_FS_EEXIST) {
        return map_fs(rc);
    }
    char name[PDA_DOC_TITLE_MAX + 16], path[HAL_FS_PATH_MAX];
    for (int n = 1; n <= 99; n++) {
        if (!pda_doc_file_name(title, n, ext, name, sizeof(name)) ||
            snprintf(path, sizeof(path), DOC_BOOK_DIR "/%s", name) >= (int)sizeof(path)) {
            return PDA_E_INVAL;
        }
        if (fs_exists(path)) {
            continue;
        }
        rc = fs_write_file(path, (const char *)data, len);
        if (rc < 0) {
            return map_fs(rc);
        }
        if (saved && cap > 0) {
            snprintf(saved, (size_t)cap, "%s", name);
        }
        LOG_I(TAG, "saved %d bytes as %s", len, path);
        return 0;
    }
    return PDA_E_EXIST;
}

/* ---- System ---------------------------------------------------------------------------- */

void pda_log(const char *msg)
{
    const os_app_t *a = os_current_app();
    LOG_I(TAG, "%s: %s", a ? a->name : "?", msg ? msg : "");
    applog_line(msg); /* revision 48: kept on the card */
}

/* ---- Memory (revision 4) ----------------------------------------------------------------- */

void *pda_malloc(size_t size)
{
    return amalloc(&s_mem, size);
}

void *pda_realloc(void *p, size_t size)
{
    return arealloc(&s_mem, p, size);
}

void pda_free(void *p)
{
    if (!afree(&s_mem, p)) {
        LOG_W(TAG, "pda_free: %p is not a block from pda_malloc", p);
    }
}

int pda_battery_percent(void)
{
    return battery_percent();
}

void pda_beep(int hz, int ms)
{
    const os_app_t *app = os_current_app();
    snd_beep(app ? app->name : "", hz, ms);
}

void pda_stay_awake(int on)
{
    os_app_busy(on != 0);
}

int pda_format_time(char *buf, int len, int what, int64_t t)
{
    if (!buf || len <= 0) {
        return PDA_E_INVAL;
    }
    buf[0] = '\0';
    if (t < -62135596800LL || t > 253402300799LL) { /* the years 1 to 9999 */
        return PDA_E_INVAL;
    }
    dt_t d;
    dt_from_secs(t, &d);
    switch (what) {
    case PDA_FMT_TIME: dt_format_time(d.hour, d.min, buf, len); break;
    case PDA_FMT_TIME_TIGHT: dt_format_time_tight(d.hour, d.min, buf, len); break;
    case PDA_FMT_HOUR: dt_format_hour(d.hour, buf, len); break;
    case PDA_FMT_DATE: dt_format_date_short(d.year, d.month, d.day, buf, len); break;
    case PDA_FMT_DATE_WDAY: dt_format_date_wday(d.year, d.month, d.day, buf, len); break;
    case PDA_FMT_DATE_LONG: dt_format_date_long(d.year, d.month, d.day, buf, len); break;
    case PDA_FMT_MONTH_DAY: dt_format_month_day(d.month, d.day, buf, len); break;
    default: return PDA_E_INVAL;
    }
    return (int)strlen(buf);
}

int pda_time_style(int which)
{
    switch (which) {
    case PDA_TS_24H: return dt_h24() ? 1 : 0;
    case PDA_TS_ORDER: return dt_order();
    case PDA_TS_WEEK_START: return dt_week_start();
    default: return PDA_E_INVAL;
    }
}

int pda_sound(int sound)
{
    if (sound < PDA_SOUND_NONE || sound > PDA_SOUND_ALARM) {
        return PDA_E_INVAL;
    }
    const os_app_t *app = os_current_app();
    if (sound == PDA_SOUND_KEY) {
        snd_key();
    } else if (sound == PDA_SOUND_MESSAGE && app) {
        snd_notify(app->name, NULL); /* the app's notification sound (revision 71) */
    } else {
        snd_play_app(app ? app->name : "", sound);
    }
    return PDA_OK;
}

int pda_qr_body(char *out, int cap)
{
    return qr_act_app_body(out, out ? cap : 0);
}

int pda_qr_field(const char *key, char *out, int cap)
{
    return qr_act_app_field(key, out, cap);
}

int pda_location(pda_location_t *out)
{
    if (!out) {
        return PDA_E_INVAL;
    }
    memset(out, 0, sizeof(*out));
    if (!gps_present()) {
        return PDA_E_NOENT;
    }
    if (!s_gps || !gps_on()) {
        s_gps = true; /* the module on for this app, until it stops (again if replugged) */
        gps_want(true);
    }
    int n;
    const nmea_sat_t *sats = gps_sats(&n);
    if (!gps_fix_current()) {
        int heard = 0;
        for (int i = 0; i < n; i++) {
            heard += sats[i].snr >= 0;
        }
        out->sats = (uint8_t)(heard > 255 ? 255 : heard);
        return 0;
    }
    const nmea_fix_t *f = gps_fix();
    out->lat_e7 = (int32_t)lround(f->lat * 1e7);
    out->lon_e7 = (int32_t)lround(f->lon * 1e7);
    if (f->has_alt) {
        out->alt_cm = (int32_t)lroundf(f->alt_m * 100.0f);
        out->flags |= PDA_LOC_ALT;
    }
    float cms = f->speed_mps * 100.0f;
    out->speed_cms = (uint16_t)(cms > 65535.0f ? 65535 : lroundf(cms));
    if (f->has_course) {
        out->course_cdeg = (uint16_t)(lroundf(f->course_deg * 100.0f) % 36000);
        out->flags |= PDA_LOC_COURSE;
    }
    if (f->hdop > 0) { /* about 2.5 m for each unit of HDOP */
        float dm = f->hdop * 25.0f;
        out->accuracy_dm = (uint16_t)(dm > 65535.0f ? 65535 : lroundf(dm));
    }
    out->sats = (uint8_t)(f->sats_used > 255 ? 255 : f->sats_used);
    if (f->fix == 3) {
        out->flags |= PDA_LOC_3D;
    }
    out->time = f->utc;
    return 1;
}

/* ---- What this device can do (revision 37) ---- */

int pda_feature(int feature)
{
    return aout_feature_src(feature); /* the speaker: any sound output (os/aout.h) */
}

/* ---- Expansion modules (revision 7) ---------------------------------------------------- */

/* Modules whose UART an OS service reads itself (os.c passes their events to it). */
static bool system_driven(const exp_module_t *m)
{
    return m->vendor == EXP_VENDOR_PICO_PDA &&
           (m->product == EXP_PRODUCT_MESH || m->product == EXP_PRODUCT_GPS ||
            m->product == EXP_PRODUCT_KEYBOARD || m->product == EXP_PRODUCT_FINGERPRINT ||
            m->product == EXP_PRODUCT_CELLULAR);
}

/* The module, powered for this app; NULL without one. */
static const exp_module_t *module_on(void)
{
    const exp_module_t *m = exp_module();
    if (m && !s_module_hold) {
        s_module_hold = true; /* until the app stops (again if it is replugged) */
        exp_app_hold(true);
    }
    return m;
}

int pda_module_info(pda_module_t *out)
{
    if (!out) {
        return PDA_E_INVAL;
    }
    memset(out, 0, sizeof(*out));
    const exp_module_t *m = exp_module();
    if (!m) {
        return 0;
    }
    out->vendor = m->vendor;
    out->product = m->product;
    out->revision = m->revision;
    out->flags = m->flags;
    out->max_ma = m->max_ma;
    out->baud = m->baud;
    snprintf(out->app, sizeof(out->app), "%s", m->app);
    snprintf(out->name, sizeof(out->name), "%s", m->name);
    out->powered = exp_powered() ? 1 : 0;
    return 1;
}

int pda_module_data(void *out, int cap)
{
    const uint8_t *d = exp_id_data();
    if (!d) {
        return PDA_E_NOENT;
    }
    if (!out || cap < 0) {
        return PDA_E_INVAL;
    }
    int n = cap < EXP_ID_DATA_SIZE ? cap : EXP_ID_DATA_SIZE;
    memcpy(out, d, (size_t)n);
    return n;
}

int pda_module_uart_open(uint32_t baud)
{
    const exp_module_t *m = module_on();
    if (!m) {
        return PDA_E_NOENT;
    }
    if (system_driven(m)) {
        return PDA_E_BUSY;
    }
    if (baud == 0) {
        baud = m->baud ? m->baud : 115200;
    }
    if (baud < 300 || baud > 4000000) {
        return PDA_E_INVAL;
    }
    if (!exp_powered() || !hal_exp_uart_open(baud)) {
        return PDA_E_IO;
    }
    s_module_baud = baud != m->baud || !(m->flags & EXP_FLAG_UART);
    return PDA_OK;
}

int pda_module_uart_write(const void *data, int len)
{
    const exp_module_t *m = module_on();
    if (!m) {
        return PDA_E_NOENT;
    }
    if (system_driven(m)) {
        return PDA_E_BUSY;
    }
    if (len < 0 || (len > 0 && !data)) {
        return PDA_E_INVAL;
    }
    if (!exp_powered()) {
        return PDA_E_IO;
    }
    int n = len ? hal_exp_uart_write(data, len) : 0;
    return n < 0 ? PDA_E_IO : n;
}

int pda_module_uart_read(void *buf, int cap)
{
    const exp_module_t *m = module_on();
    if (!m) {
        return PDA_E_NOENT;
    }
    if (system_driven(m)) {
        return PDA_E_BUSY;
    }
    if (cap < 0 || (cap > 0 && !buf)) {
        return PDA_E_INVAL;
    }
    if (!exp_powered() || cap == 0) {
        return 0;
    }
    int n = hal_exp_uart_read(buf, cap);
    return n < 0 ? PDA_E_IO : n;
}

int pda_module_i2c(uint8_t addr, const void *tx, int ntx, void *rx, int nrx)
{
    const exp_module_t *m = module_on();
    if (!m) {
        return PDA_E_NOENT;
    }
    if (addr > 0x7F || exp_i2c_reserved(addr) || ntx < 0 || nrx < 0 || (ntx && !tx) ||
        (nrx && !rx) || (!ntx && !nrx)) {
        return PDA_E_INVAL;
    }
    return exp_i2c(addr, tx, ntx, rx, nrx) == 0 ? PDA_OK : PDA_E_IO;
}

/* ---- Clipboard (revision 14) ---------------------------------------------------------- */

void pda_clipboard_set(const char *text, int len)
{
    if (!text) {
        text = "";
        len = 0;
    }
    ui_clip_set(text, len < 0 ? (int)strlen(text) : len);
}

int pda_clipboard_get(char *buf, int size)
{
    const char *t = ui_clip_text();
    int n = (int)strlen(t);
    if (buf && size > 0) {
        int k = n < size - 1 ? n : size - 1;
        memcpy(buf, t, (size_t)k);
        buf[k] = '\0';
    }
    return n;
}

/* ---- Large text (revision 17) ---------------------------------------------------------- */

pda_font_t pda_body_font(void)
{
    return ui_text_large() ? PDA_FONT_LARGE : PDA_FONT_STD;
}

/* ---- Notifications (revision 18) ------------------------------------------------------- */

int pda_notify(const char *title, const char *text)
{
    const os_app_t *app = os_current_app();
    if (!title || !title[0]) {
        return PDA_E_INVAL;
    }
    notify_post(app ? app->name : "", title, text ? text : "");
    return PDA_OK;
}

int pda_notify_sound(const char *title, const char *text, const char *sound)
{
    int r = pda_notify(title, text);
    const os_app_t *app = os_current_app();
    if (r == PDA_OK) {
        snd_notify(app ? app->name : "", sound); /* revision 71: os/alertsnd.h */
    }
    return r;
}

/* ---- Settings pages (revision 19) ------------------------------------------------------ */

int32_t pda_setting_int(const char *key)
{
    const appset_item_t *it = appset_find(s_id, key);
    return it && it->kind != APPSET_TEXT ? it->value : 0;
}

int pda_setting_text(const char *key, char *out, int cap)
{
    const appset_item_t *it = appset_find(s_id, key);
    if (!it || !out || cap <= 0 || (it->kind != APPSET_TEXT && it->kind != APPSET_CHOICE)) {
        return PDA_E_INVAL;
    }
    const char *t = it->kind == APPSET_TEXT ? it->text : it->items[it->value];
    snprintf(out, (size_t)cap, "%s", t);
    return (int)strlen(out);
}

int pda_setting_set_int(const char *key, int32_t value)
{
    return appset_set_int(s_id, key, value);
}

int pda_setting_set_text(const char *key, const char *text)
{
    return appset_set_text(s_id, key, text);
}

bool pda_settings_open(void)
{
    const pkg_t *p = pkg_find(s_id);
    return p && appset_dialog(s_id, p->app.title);
}

/* ---- Languages (revision 33) -------------------------------------------------------------- */

#define STRINGS_MAX (32 * 1024)

int pda_language(int i, char *buf, int len)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    if (!buf || len < 1) {
        return 0;
    }
    buf[0] = '\0';
    if (i < 0 || i >= n) {
        return 0;
    }
    return snprintf(buf, (size_t)len, "%s", tags[i]) < len ? (int)strlen(buf) : 0;
}

/* The running app's language (which = 0) or its default (1). */
static const char *app_lang(int which)
{
    const pkg_t *p = pkg_find(s_id);
    if (!p) {
        return "en";
    }
    return which ? p->info.lang_default : p->info.lang;
}

int pda_app_language(char *buf, int len)
{
    if (!buf || len < 1) {
        return 0;
    }
    int n = snprintf(buf, (size_t)len, "%s", app_lang(0));
    return n < len ? n : 0;
}

/* String file `which` (0: the app's language, 1: its default), read the first time. */
static const strings_t *strings(int which)
{
    strings_t *f = &s_str[which];
    if (f->tried) {
        return f;
    }
    f->tried = true;
    if (which == 1 && !strcmp(app_lang(0), app_lang(1))) {
        return f; /* the same file as the first */
    }
    char dir[HAL_FS_PATH_MAX], path[HAL_FS_PATH_MAX];
    pkg_dir(s_id, dir, sizeof(dir));
    if (!s_id[0] || (size_t)snprintf(path, sizeof(path), "%s/lang/%s.txt", dir,
                                     app_lang(which)) >= sizeof(path)) {
        return f;
    }
    char *buf = amalloc(&s_mem, STRINGS_MAX);
    if (!buf) {
        return f;
    }
    int n = fs_read_file(path, buf, STRINGS_MAX);
    if (n <= 0) {
        afree(&s_mem, buf);
        return f;
    }
    f->text = arealloc(&s_mem, buf, (size_t)n);
    f->text = f->text ? f->text : buf;
    f->len = n;
    return f;
}

/* key's raw text in the app's files: its language's, then its default's. */
static const char *tr_find(const char *key, int *n)
{
    for (int k = 0; k < 2; k++) {
        const strings_t *f = strings(k);
        const char *v = f->text ? lang_find(f->text, f->len, key, n) : NULL;
        if (v) {
            return v;
        }
    }
    return NULL;
}

int pda_tr(const char *key, char *buf, int len, const char *const *args)
{
    if (!buf || len < 1) {
        return 0;
    }
    buf[0] = '\0';
    if (!key) {
        return 0;
    }
    int n = 0;
    const char *v = NULL;
    if (args && args[0]) { /* a count: the plural form first */
        char *end;
        long num = strtol(args[0], &end, 10);
        if (end != args[0] && !*end) {
            char k[96];
            const char *cat = lang_plural(app_lang(0), num);
            if ((size_t)snprintf(k, sizeof(k), "%s.%s", key, cat) < sizeof(k)) {
                v = tr_find(k, &n);
            }
            if (!v && (size_t)snprintf(k, sizeof(k), "%s.other", key) < sizeof(k)) {
                v = tr_find(k, &n);
            }
        }
    }
    if (!v) {
        v = tr_find(key, &n);
    }
    if (!v) { /* not translated: the key itself, with its arguments */
        v = key;
        n = (int)strlen(key);
    }
    return lang_format(v, n, args, buf, len);
}
