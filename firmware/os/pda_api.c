/*
 * pda_api.c — sdk/include/pda.h on top of the UI toolkit and the OS.
 *
 * One app runs at a time, so its controls, menus and title live in static storage here,
 * reset by pda_rt_begin(). Nothing is allocated.
 */
#include "os/pda_rt.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "ui/theme.h"

#define TAG "app"

/* ---- Per-app state --------------------------------------------------------------------- */

typedef struct {
    char text[PDA_TEXT_MAX + 1];
    ui_field_t field;
    ui_list_t list;
} slot_t;

typedef struct {
    char title[16];
    ui_menu_item_t items[PDA_MAX_MENU_ITEMS];
    char labels[PDA_MAX_MENU_ITEMS][24];
} menu_store_t;

static ui_widget_t s_w[PDA_MAX_CONTROLS];
static slot_t s_slot[PDA_MAX_CONTROLS];
static ui_form_t s_form;
static char s_title[32];
static menu_store_t s_menu_store[PDA_MAX_MENUS];
static ui_menu_t s_menus[PDA_MAX_MENUS];
static ui_menubar_t s_menubar;
static bool s_timer;
static char s_dir[HAL_FS_PATH_MAX];
static int s_clip_depth;
static int s_app_w = PDA_SCREEN_W, s_app_h = PDA_SCREEN_H; /* this app's area */
static ui_rect_t s_saved_clip;

static void reset_form(void)
{
    memset(s_w, 0, sizeof(s_w));
    memset(s_slot, 0, sizeof(s_slot));
    s_title[0] = '\0';
    s_form = (ui_form_t){.title = NULL, .widgets = s_w, .count = 0, .track = -1};
}

void pda_rt_begin(const char *id, bool any_screen)
{
    s_app_w = any_screen ? ui_app_width() : PDA_SCREEN_W;
    s_app_h = any_screen ? ui_app_height() : PDA_SCREEN_H;
    reset_form();
    pda_menu_clear();
    s_timer = false;
    snprintf(s_dir, sizeof(s_dir), "%s/%s", FS_APPDATA_DIR, id);
}

void pda_rt_end(void)
{
    os_set_timeout(-1);
    s_timer = false;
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
    if (s_form.count == PDA_MAX_CONTROLS) {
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

int pda_ctl_add(uint16_t id, pda_ctl_kind_t kind, int x, int y, int w, int h, const char *text,
                unsigned flags)
{
    static const uint8_t kinds[] = {UI_LABEL, UI_BUTTON, UI_PUSH, UI_CHECK,
                                    UI_FIELD, UI_LIST,   UI_POPUP};
    if ((unsigned)kind >= sizeof(kinds) || kind == PDA_CTL_FIELD) {
        return PDA_E_INVAL;
    }
    int i = new_slot(id);
    if (i < 0) {
        return i;
    }
    slot_t *s = &s_slot[i];
    memset(s, 0, sizeof(*s));
    snprintf(s->text, sizeof(s->text), "%s", text ? text : "");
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
    if (kind == PDA_CTL_LIST || kind == PDA_CTL_POPUP) {
        s->list.sel = kind == PDA_CTL_LIST ? -1 : 0;
        wd->data = &s->list;
        if (kind == PDA_CTL_POPUP) {
            wd->text = s->text; /* shows the choice once items are set */
        }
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
    s->field = (ui_field_t){.buf = buf,
                            .cap = (uint16_t)cap,
                            .len = (uint16_t)strlen(buf),
                            .multiline = (flags & PDA_CTL_F_MULTILINE) != 0,
                            .editable = !(flags & PDA_CTL_F_READONLY)};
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
    reset_form();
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
    s_w[i] = (ui_widget_t){.id = 0, .kind = UI_LABEL, .flags = UI_F_HIDDEN};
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
    snprintf(s_slot[i].text, sizeof(s_slot[i].text), "%s", text ? text : "");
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
    case UI_POPUP: {
        ui_list_t *l = w->data;
        if (value < -1 || value >= l->count) {
            return PDA_E_INVAL;
        }
        if (w->kind == UI_LIST) {
            ui_list_set_sel(&s_form, id, value);
        } else {
            l->sel = (int16_t)value;
            w->text = value >= 0 ? l->items[value] : s_slot[i].text;
        }
        return PDA_OK;
    }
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
    default:
        return 0;
    }
}

int pda_ctl_set_items(uint16_t id, const char *const *items, int count)
{
    int i = find(id);
    if (i < 0 || (s_w[i].kind != UI_LIST && s_w[i].kind != UI_POPUP) || count < 0 ||
        (count > 0 && !items) || count > 32767) {
        return PDA_E_INVAL;
    }
    ui_list_t *l = s_w[i].data;
    l->items = items;
    l->count = (int16_t)count;
    l->top = 0;
    if (l->sel >= count) {
        l->sel = (int16_t)(count ? count - 1 : -1);
    }
    if (s_w[i].kind == UI_POPUP) {
        if (l->sel < 0 && count) {
            l->sel = 0;
        }
        s_w[i].text = l->sel >= 0 ? items[l->sel] : s_slot[i].text;
    }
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
    if (show) {
        s_w[i].flags &= (uint8_t)~UI_F_HIDDEN;
    } else {
        s_w[i].flags |= UI_F_HIDDEN;
    }
    return PDA_OK;
}

int pda_ctl_focus(uint16_t id)
{
    int i = find(id);
    if (i < 0 || s_w[i].kind != UI_FIELD) {
        return PDA_E_INVAL;
    }
    DRAW(ui_form_set_focus(&s_form, id));
    return PDA_OK;
}

void pda_form_draw(void)
{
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

void pda_set_timer(int32_t ms)
{
    s_timer = ms >= 0;
    os_set_timeout(ms < 0 ? -1 : ms);
}

void pda_exit(void)
{
    os_switch_app(os_home());
}

static bool key_of(uint16_t code, uint16_t *out)
{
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

bool pda_rt_translate(const evt_t *e, pda_event_t *out)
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
    if (e->type == EVT_NIL) {
        if (s_form.track >= 0) {
            pda_rt_clip_begin();
            ui_form_handle(&s_form, e); /* repeating controls */
            pda_rt_clip_end();
            return false;
        }
        if (!s_timer) {
            return false;
        }
        s_timer = false;
        out->type = PDA_EVT_TIMER;
        return true;
    }
    pda_rt_clip_begin();
    bool used = ui_form_handle(&s_form, e);
    pda_rt_clip_end();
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
    case EVT_CHAR:
        out->type = PDA_EVT_CHAR;
        out->key = e->key.code;
        return true;
    case EVT_CTL_SELECT:
    case EVT_LST_SELECT:
    case EVT_POPUP_SELECT:
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = e->ctl.value;
        return true;
    case EVT_FLD_CHANGED: {
        int i = find(e->ctl.id);
        out->type = PDA_EVT_CONTROL;
        out->id = e->ctl.id;
        out->value = i >= 0 ? (int16_t)((ui_field_t *)s_w[i].data)->len : 0;
        return true;
    }
    case EVT_MENU:
        out->type = PDA_EVT_MENU;
        out->id = e->ctl.id;
        return true;
    default:
        return false;
    }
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
    return r;
}

int64_t pda_time(void)
{
    return tz_now();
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

int pda_file_read(const char *name, void *buf, int cap)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p)) || !buf || cap < 0) {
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

int pda_file_size(const char *name)
{
    char p[HAL_FS_PATH_MAX];
    if (!file_path(name, p, sizeof(p))) {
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

/* ---- System ---------------------------------------------------------------------------- */

void pda_log(const char *msg)
{
    const os_app_t *a = os_current_app();
    LOG_I(TAG, "%s: %s", a ? a->name : "?", msg ? msg : "");
}

int pda_battery_percent(void)
{
    return -1; /* no battery gauge driver yet (Phase 1) */
}

void pda_beep(int hz, int ms)
{
    LOG_D(TAG, "beep %d Hz %d ms (no buzzer driver yet)", hz, ms);
}
