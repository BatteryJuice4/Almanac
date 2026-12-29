/*
 * radio_app.c — Radio (radio_app.h). The OS keeps the radio (os/radio.h); this shows it and
 * works it, and redraws what radio_take_changes() says changed.
 */
#include "apps/radio/radio_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/part.h"
#include "os/radio.h"
#include "os/tr.h"
#include "pda.h"
#include "rds.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "ui/toast.h"

enum {
    ID_FM = 1,
    ID_AM,
    ID_SW,
    ID_LW,
    ID_PLAY,
    ID_DIAL,
    ID_SEEK_DN,
    ID_STEP_DN,
    ID_STEP_UP,
    ID_SEEK_UP,
    ID_PRE_L,
    ID_LIST,
    ID_SAVE,
    ID_VOL_L,
    ID_VOL,
};
enum {
    CMD_SAVE = 1,
    CMD_RENAME,
    CMD_DELETE,
    CMD_SCAN,
    CMD_SLEEP,
    CMD_MUTE,
    CMD_REGION,
};

#define ROWS_MAX RADIO_PRESETS_MAX

static void dial_draw(ui_widget_t *w);
static ui_gadget_t s_dial = {.draw = dial_draw};
static ui_range_t s_vol = {70, 0, 100, 10};
static char (*s_rows)[64]; /* ROWS_MAX rows, on the app heap while the app runs (SRAM) */
static const char *s_items[ROWS_MAX];
static ui_list_t s_list = {s_items, 0, -1, 0, NULL, NULL, NULL};

static ui_widget_t s_w[] = {
    {ID_FM, UI_PUSH, 0, {4, 20, 30, 16}, "FM", NULL, 1, NULL},
    {ID_AM, UI_PUSH, 0, {35, 20, 30, 16}, "AM", NULL, 1, NULL},
    {ID_SW, UI_PUSH, 0, {66, 20, 30, 16}, "SW", NULL, 1, NULL},
    {ID_LW, UI_PUSH, 0, {97, 20, 30, 16}, "LW", NULL, 1, NULL},
    {ID_PLAY, UI_BUTTON, 0, {176, 20, 60, 16}, "Play", NULL, 0, NULL, UI_A_RIGHT},
    {ID_DIAL, UI_GADGET, 0, {4, 40, 232, 64}, NULL, NULL, 0, &s_dial, UI_A_WIDE},
    {ID_SEEK_DN, UI_BUTTON, 0, {4, 108, 62, 18}, "<< Seek", NULL, 0, NULL, UI_A_HCENTER},
    {ID_STEP_DN, UI_REPEAT, 0, {72, 108, 44, 18}, "<", NULL, 0, NULL, UI_A_HCENTER},
    {ID_STEP_UP, UI_REPEAT, 0, {122, 108, 44, 18}, ">", NULL, 0, NULL, UI_A_HCENTER},
    {ID_SEEK_UP, UI_BUTTON, 0, {172, 108, 64, 18}, "Seek >>", NULL, 0, NULL, UI_A_HCENTER},
    {ID_PRE_L, UI_LABEL, 0, {4, 132, 120, 14}, "Presets", &ui_font_bold, 0, NULL},
    {ID_LIST,
     UI_LIST,
     UI_F_HOLD,
     {4, 146, 232, 70},
     NULL,
     NULL,
     0,
     &s_list,
     UI_A_FILL,
     UI_S_LIST_COLUMNS},
    {ID_SAVE, UI_BUTTON, 0, {4, 221, 44, 17}, "Save", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_VOL_L, UI_LABEL, UI_F_RIGHT, {52, 222, 62, 14}, "Volume:", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_VOL, UI_SLIDER, 0, {118, 223, 118, 12}, NULL, NULL, 0, &s_vol, UI_A_BOTTOM | UI_A_WIDE},
};
#define NW ((int)(sizeof(s_w) / sizeof(s_w[0])))

static const ui_menu_item_t s_station_items[] = {
    {CMD_SAVE, "Save as Preset", 'S'},
    {CMD_RENAME, "Rename Preset...", 0},
    {CMD_DELETE, "Delete Preset", 0},
    {CMD_SCAN, "Scan for Stations", 0},
};
static const ui_menu_item_t s_opt_items[] = {
    {CMD_SLEEP, "Sleep Timer...", 0},
    {CMD_MUTE, "Mute", 'M'},
    {CMD_REGION, "Region...", 0},
};
static const ui_menu_t s_menus[] = {{"Station", s_station_items, 4}, {"Options", s_opt_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 2};

static ui_form_t s_form = {
    .title = "Radio",
    .widgets = s_w,
    .count = NW,
    .menu = &s_menubar,
};

static struct {
    bool scanning;
    uint32_t scan_last; /* the last station found: a seek landing below it went round the band */
    int scan_found;
    radio_preset_t undo; /* the preset deleted, while its Undo shows */
    int undo_at;
    uint16_t undo_toast;
} s;

/* A 16 x 16 antenna with waves, for the app list's title row. */
const uint8_t radio_title_icon[32] = {
    0x00, 0x00, 0x24, 0x24, 0x48, 0x12, 0x52, 0x4a, 0x55, 0xaa, 0x52, 0x4a, 0x48, 0x12, 0x25, 0xa4,
    0x01, 0x80, 0x01, 0x80, 0x02, 0x40, 0x02, 0x40, 0x04, 0x20, 0x04, 0x20, 0x08, 0x10, 0x00, 0x00,
};

/* ---- Showing ---- */

static void preset_row(int i, const radio_preset_t *p)
{
    char f[32];
    radio_freq_text(p->band, p->khz, f, sizeof(f));
    if (p->band != RADIO_FM) { /* MHz says FM; kHz could be AM, SW or LW */
        char g[48];
        snprintf(g, sizeof(g), "%s %s", tr(radio_band_name(p->band)), f);
        snprintf(f, sizeof(f), "%.31s", g);
    }
    if (p->name[0]) {
        snprintf(s_rows[i], sizeof(s_rows[i]), "%s\t%s", p->name, f);
    } else {
        snprintf(s_rows[i], sizeof(s_rows[i]), "%s\t", f);
    }
}

static void fill_list(void)
{
    int n = radio_preset_count();
    radio_status_t st;
    radio_status(&st);
    s_list.sel = -1;
    if (!s_rows) {
        n = 0; /* the app heap is full: no list */
    }
    for (int i = 0; i < n && i < ROWS_MAX; i++) {
        radio_preset_t p;
        radio_preset_get(i, &p);
        preset_row(i, &p);
        s_items[i] = s_rows[i];
        if (p.band == st.band && p.khz == st.khz) {
            s_list.sel = (int16_t)i;
        }
    }
    s_list.count = (int16_t)(n < ROWS_MAX ? n : ROWS_MAX);
    if (!s_rows) {
        s_list.count = 0;
    }
}

static void sync(void)
{
    radio_status_t st;
    radio_status(&st);
    for (int b = RADIO_FM; b <= RADIO_LW; b++) {
        ui_widget_t *w = &s_w[ID_FM + b - RADIO_FM - 1];
        w->flags = (uint8_t)((w->flags & ~UI_F_ON) | (st.band == b ? UI_F_ON : 0));
    }
    s_w[ID_PLAY - 1].text = st.state == RADIO_OFF ? "Play" : "Stop";
    s_vol.value = (int16_t)cfg_get_int("voice.volume", 70);
    bool there = radio_there();
    for (int i = ID_FM; i <= NW; i++) {
        if (i == ID_DIAL || i == ID_PRE_L || i == ID_LIST || i == ID_VOL_L || i == ID_VOL) {
            continue;
        }
        ui_widget_t *w = &s_w[i - 1];
        w->flags = (uint8_t)((w->flags & ~UI_F_HIDDEN) |
                             (there ? 0 : UI_F_HIDDEN)); /* not grayed: "<" fades away */
    }
    fill_list();
}

/* Signal bars: up to five, from the strength in dBuV. */
static void bars(int x, int y, int rssi, ui_color_t c)
{
    int n = rssi >= 50 ? 5 : rssi >= 40 ? 4 : rssi >= 30 ? 3 : rssi >= 20 ? 2 : rssi >= 10 ? 1 : 0;
    for (int i = 0; i < 5; i++) {
        int h = 3 + i * 2;
        if (i < n) {
            ui_fb_fill_rect(x + i * 4, y + 11 - h, 3, h, c);
        } else {
            ui_fb_hline(x + i * 4, y + 10, 3, c);
        }
    }
}

static void dial_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t ink = ui_role(UI_ROLE_TEXT), frame = ui_role(UI_ROLE_FRAME);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_rect(r.x, r.y, r.w, r.h, frame);
    int x = r.x + 6, wmax = r.w - 12;
    if (!radio_there()) {
        ui_text_draw_trunc(&ui_font_bold, x, r.y + 12, tr("No radio receiver."), wmax, ink);
        const char *hint = part_module_hint(PDA_FEAT_RADIO);
        char b[64];
        snprintf(b, sizeof(b), tr("Plug in %s."), hint ? tr(hint) : "");
        ui_text_draw_trunc(&ui_font_std, x, r.y + 30, b, wmax, ink);
        return;
    }
    radio_status_t st;
    radio_status(&st);
    char f[24];
    radio_freq_text(st.band, st.khz, f, sizeof(f));
    int fw = ui_text_width(&ui_font_large, f);
    ui_text_draw(&ui_font_large, r.x + (r.w - fw) / 2, r.y + 3, f, ink);

    /* The station: RDS name, else a preset's, else what it is doing. */
    const char *line = NULL;
    char pre[RADIO_NAME_MAX] = "";
    int pi = radio_preset_find(st.band, st.khz);
    if (pi >= 0) {
        radio_preset_t p;
        radio_preset_get(pi, &p);
        snprintf(pre, sizeof(pre), "%s", p.name);
    }
    switch (st.state) {
    case RADIO_OFF:
        line = s.scanning ? "Scanning" : "Off";
        break;
    case RADIO_STARTING:
        line = "Turning on...";
        break;
    case RADIO_TUNING:
        line = "Tuning...";
        break;
    case RADIO_SEEKING:
        line = s.scanning ? "Scanning..." : "Seeking...";
        break;
    default:
        line = st.name[0] ? st.name : pre[0] ? pre : st.valid ? "" : "No station here";
        break;
    }
    int y2 = r.y + 27;
    const ui_font_t *lf =
        st.state == RADIO_PLAYING && (st.name[0] || pre[0]) ? &ui_font_bold : &ui_font_std;
    const char *shown = (line == st.name || line == pre) ? line : tr(line);
    int right = r.x + r.w - 6;
    if (st.state == RADIO_PLAYING) {
        bars(right - 19, y2, st.rssi, ink);
        right -= 24;
        if (st.stereo) {
            const char *stx = tr("Stereo");
            int sw = ui_text_width(&ui_font_small, stx);
            ui_text_draw(&ui_font_small, right - sw, y2 + 1, stx, ink);
            right -= sw + 6;
        }
        if (radio_muted()) {
            const char *m = tr("Muted");
            int mw = ui_text_width(&ui_font_small, m);
            ui_text_draw(&ui_font_small, right - mw, y2 + 1, m, ink);
            right -= mw + 6;
        }
    }
    ui_text_draw_trunc(lf, x, y2, shown, right - x, ink);

    /* RDS text in two lines; the programme type or the sleep timer under it otherwise. */
    int y3 = r.y + 42;
    if (st.state == RADIO_PLAYING && st.text[0]) {
        const char *t = st.text;
        int fit = ui_text_fit(&ui_font_small, t, wmax);
        int cut = (int)strlen(t) > fit ? ui_text_break(t, fit) : fit;
        ui_text_draw_n(&ui_font_small, x, y3, t, cut, ink);
        t += cut;
        while (*t == ' ') {
            t++;
        }
        if (*t) {
            ui_text_draw_trunc(&ui_font_small, x, y3 + 10, t, wmax, ink);
        }
    } else if (st.state == RADIO_PLAYING && st.pty) {
        bool rbds = radio_region() == RADIO_REGION_AMERICAS;
        ui_text_draw_trunc(&ui_font_small, x, y3, tr(rds_pty_name((uint8_t)st.pty, rbds)), wmax,
                           ink);
    }
    int32_t left = radio_sleep_left_s();
    if (left >= 0 && st.state != RADIO_OFF) {
        char b[32];
        snprintf(b, sizeof(b), tr("Off in %d min"), (int)((left + 59) / 60));
        int bw = ui_text_width(&ui_font_small, b);
        ui_text_draw(&ui_font_small, r.x + r.w - 6 - bw, r.y + r.h - 11, b, ink);
    }
}

static void redraw(void)
{
    sync();
    ui_form_draw(&s_form);
    if (radio_sleep_left_s() >= 0) {
        os_set_timeout(15000); /* the sleep timer's minutes (never -1: a held row's timer) */
    }
}

/* ---- Doing ---- */

static void play_band(int band)
{
    if (!radio_play(band, 0, "")) {
        ui_alert(UI_ALERT_INFO, "Radio", "The radio could not start.", "OK");
    }
}

static int current_preset(void)
{
    radio_status_t st;
    radio_status(&st);
    return radio_preset_find(st.band, st.khz);
}

static void save_preset(void)
{
    radio_status_t st;
    radio_status(&st);
    char name[RADIO_NAME_MAX];
    snprintf(name, sizeof(name), "%s", st.name);
    int i = radio_preset_find(st.band, st.khz);
    if (i >= 0) {
        ui_toast("It is a preset already.", NULL, 0);
        return;
    }
    if (radio_preset_add(st.band, st.khz, name) < 0) {
        ui_alert(UI_ALERT_ERROR, "Radio",
                 radio_preset_count() >= RADIO_PRESETS_MAX
                     ? "The list of presets is full."
                     : "The presets could not be saved on the card.",
                 "OK");
        return;
    }
    ui_toast("Saved as a preset.", NULL, 0);
}

static void rename_preset(int i)
{
    radio_preset_t p;
    if (!radio_preset_get(i, &p)) {
        return;
    }
    char name[RADIO_NAME_MAX];
    snprintf(name, sizeof(name), "%s", p.name);
    if (ui_prompt("Rename Preset", "Name:", name, sizeof(name))) {
        radio_preset_rename(i, name);
    }
}

static void delete_preset(int i)
{
    if (!radio_preset_get(i, &s.undo)) {
        return;
    }
    if (radio_preset_remove(i)) {
        s.undo_at = i;
        s.undo_toast = ui_toast("Preset deleted", "Undo", 0);
    }
}

static void sleep_timer(void)
{
    static const char *const items[] = {"Off",        "15 minutes", "30 minutes",
                                        "45 minutes", "60 minutes", "90 minutes"};
    static const int mins[] = {0, 15, 30, 45, 60, 90};
    const char *tr_items[6];
    for (int i = 0; i < 6; i++) {
        tr_items[i] = tr(items[i]);
    }
    int c = ui_choose("Sleep Timer", tr_items, 6, 0);
    if (c >= 0) {
        if (c > 0 && !radio_playing()) {
            ui_alert(UI_ALERT_INFO, "Sleep Timer", "The radio is not playing.", "OK");
            return;
        }
        radio_sleep_after(mins[c]);
    }
}

/* Options ▸ Region..., and its page in Settings ▸ App Settings. */
static bool choose_region(void)
{
    static const char *const items[] = {"Automatic (from the time zone)", "The Americas",
                                        "Europe, Africa, Asia, Oceania", "Japan"};
    const char *tr_items[4];
    for (int i = 0; i < 4; i++) {
        tr_items[i] = tr(items[i]);
    }
    int now = cfg_get_int("radio.region", RADIO_REGION_AUTO);
    int c = ui_choose("Radio Region", tr_items, 4, now >= 0 && now <= 3 ? now : 0);
    if (c < 0 || c == now) {
        return false;
    }
    cfg_set_int("radio.region", c);
    if (radio_playing()) { /* the bands' limits and steps change: start again in the new ones */
        radio_status_t st;
        radio_status(&st);
        radio_stop();
        radio_play(st.band, 0, radio_owner());
    }
    return true;
}

/* Scan for Stations: seek up from the band's bottom, each station found a preset (named when
 * its RDS name comes), until a seek goes round the band's end. */
static void scan_step(void)
{
    radio_status_t st;
    radio_status(&st);
    if (st.state == RADIO_OFF) {
        s.scanning = false;
        return;
    }
    if (st.state != RADIO_PLAYING) {
        return; /* still starting, tuning or seeking */
    }
    if (s.scan_found > 0 && st.khz <= s.scan_last) {
        s.scanning = false; /* round the end: done */
    } else {
        if (st.valid && radio_preset_find(st.band, st.khz) < 0 &&
            radio_preset_add(st.band, st.khz, "") >= 0) {
            s.scan_found++;
        }
        s.scan_last = st.khz > s.scan_last ? st.khz : s.scan_last;
        if (!radio_seek(1)) {
            s.scanning = false;
        }
    }
    if (!s.scanning) {
        char b[64];
        snprintf(b, sizeof(b), tr("Stations found: %d"), s.scan_found);
        ui_toast(b, NULL, 0);
    }
}

static void start_scan(void)
{
    radio_status_t st;
    radio_status(&st);
    uint32_t lo;
    radio_band(st.band, &lo, NULL, NULL);
    s.scanning = radio_play(st.band, lo, "");
    s.scan_found = 0;
    s.scan_last = 0;
}

/* A preset's empty name fills in with the station's own once it comes (RDS). */
static void name_from_rds(void)
{
    radio_status_t st;
    radio_status(&st);
    int i = radio_preset_find(st.band, st.khz);
    radio_preset_t p;
    if (st.name[0] && i >= 0 && radio_preset_get(i, &p) && !p.name[0]) {
        radio_preset_rename(i, st.name);
    }
}

/* ---- The app ---- */

static void rd_start(void)
{
    s_rows = os_app_alloc(sizeof(*s_rows) * ROWS_MAX); /* released when the app stops */
    s_list.count = 0;
    s.scanning = false;
    s_form.track = -1;
    radio_take_changes();
    radio_presets_reload(); /* the file may have changed on a computer */
    redraw();
}

static void news(void)
{
    unsigned c = radio_take_changes();
    if (!c) {
        return;
    }
    if (s.scanning && (c & (RADIO_CH_TUNED | RADIO_CH_STATE))) {
        scan_step();
    }
    if (c & RADIO_CH_NAME) {
        name_from_rds();
    }
    if (c & RADIO_CH_ERROR) {
        s.scanning = false;
        ui_toast("The radio stopped.", NULL, 0);
    }
    sync();
    if (c & (RADIO_CH_STATE | RADIO_CH_TUNED | RADIO_CH_NAME)) {
        ui_form_draw(&s_form); /* buttons and presets follow */
    } else {
        ui_form_draw_widget(&s_form, ID_DIAL);
    }
}

static void rd_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        redraw();
        return;
    }
    if (e->type == EVT_NIL) {
        if (ui_form_handle(&s_form, e)) {
            return; /* a row held */
        }
        ui_form_draw_widget(&s_form, ID_DIAL); /* the sleep timer's minutes */
        if (radio_sleep_left_s() >= 0) {
            os_set_timeout(15000);
        }
        return;
    }
    if (e->type == EVT_RADIO || e->type == EVT_EXP || e->type == EVT_PART ||
        e->type == EVT_FEATURE) {
        if (e->type == EVT_FEATURE && e->ctl.id == PDA_FEAT_RADIO) {
            redraw();
        }
        news();
        return;
    }
    if (e->type == EVT_TOAST && e->ctl.id == s.undo_toast) {
        if (e->ctl.value == 1 && s.undo.band) {
            int i = radio_preset_add(s.undo.band, s.undo.khz, s.undo.name);
            if (i >= 0 && i != s.undo_at) {
                radio_preset_move(i, s.undo_at < radio_preset_count() ? s.undo_at : i);
            }
        }
        s.undo.band = 0;
        s.undo_toast = 0;
        redraw();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_VOL) {
        cfg_set_int("voice.volume", s_vol.value); /* music's and Settings ▸ Sounds' too */
        radio_volume_changed();
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_LIST) {
        radio_preset_t p;
        if (radio_preset_get(e->ctl.value, &p) && !radio_play(p.band, p.khz, "")) {
            ui_alert(UI_ALERT_INFO, "Radio", "This preset is outside the region's band.", "OK");
        }
        redraw();
        return;
    }
    if (e->type == EVT_ROW_HOLD && e->ctl.id == ID_LIST) {
        static const char *const items[] = {"Rename...", "Delete", "Move Up", "Move Down"};
        const char *tr_items[4];
        for (int i = 0; i < 4; i++) {
            tr_items[i] = tr(items[i]);
        }
        int row = e->ctl.value;
        int c = ui_row_menu(tr_items, 4);
        if (c == 0) {
            rename_preset(row);
        } else if (c == 1) {
            delete_preset(row);
        } else if (c == 2 && row > 0) {
            radio_preset_move(row, row - 1);
        } else if (c == 3 && row + 1 < radio_preset_count()) {
            radio_preset_move(row, row + 1);
        }
        redraw();
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_SAVE:
            save_preset();
            break;
        case CMD_RENAME:
        case CMD_DELETE: {
            int i = current_preset();
            if (i < 0) {
                ui_alert(UI_ALERT_INFO, "Radio", "This station is not a preset.", "OK");
            } else if (e->ctl.id == CMD_RENAME) {
                rename_preset(i);
            } else {
                delete_preset(i);
            }
            break;
        }
        case CMD_SCAN:
            if (radio_there()) {
                start_scan();
            }
            break;
        case CMD_SLEEP:
            sleep_timer();
            break;
        case CMD_MUTE:
            radio_mute(!radio_muted());
            break;
        case CMD_REGION:
            choose_region();
            break;
        default:
            return;
        }
        redraw();
        return;
    }
    if (e->type == EVT_CTL_REPEAT && (e->ctl.id == ID_STEP_DN || e->ctl.id == ID_STEP_UP)) {
        radio_step(e->ctl.id == ID_STEP_UP ? 1 : -1);
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    radio_status_t st;
    radio_status(&st);
    switch (e->ctl.id) {
    case ID_FM:
    case ID_AM:
    case ID_SW:
    case ID_LW:
        s.scanning = false;
        play_band(RADIO_FM + (e->ctl.id - ID_FM));
        break;
    case ID_PLAY:
        s.scanning = false;
        if (st.state == RADIO_OFF) {
            play_band(st.band);
        } else {
            radio_stop();
        }
        break;
    case ID_SEEK_DN:
    case ID_SEEK_UP:
        s.scanning = false;
        radio_seek(e->ctl.id == ID_SEEK_UP ? 1 : -1);
        break;
    case ID_STEP_DN:
    case ID_STEP_UP:
        radio_step(e->ctl.id == ID_STEP_UP ? 1 : -1);
        break;
    case ID_SAVE:
        save_preset();
        break;
    default:
        return;
    }
    redraw();
}

static void rd_stop(void)
{
    s_rows = NULL; /* the app heap goes with the app */
    s_list.count = 0;
    s.scanning = false;
    cfg_save();
}

static const char *rd_bg_label(void)
{
    return radio_playing() ? "Stop Radio" : NULL;
}

static void rd_bg_stop(void)
{
    radio_stop();
}

const os_app_t radio_app = {
    .name = "radio",
    .title = "Radio",
    .start = rd_start,
    .handle = rd_handle,
    .stop = rd_stop,
    .draw_icon = icon_radio,
    .categories = PDA_CAT_UTILITIES,
    .settings = choose_region,
    .bg_label = rd_bg_label,
    .bg_stop = rd_bg_stop,
};
