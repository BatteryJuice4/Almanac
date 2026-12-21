/*
 * launcher_panel — the quick buttons in the launcher's title row: Wi-Fi, Bluetooth, Do
 * Not Disturb (the bell), airplane mode, sounds, then the battery. A tap opens the thing's
 * settings, or switches it (airplane mode, Do Not Disturb, colors); holding a button offers the
 * rest. A dark button is on. Only what the device has is there, and of that what the user chose
 * (Options > Quick Buttons..., setting "launch.panel", LP_* bits). The battery's look is chosen
 * in Settings > Power ("launch.batt": BATT_*).
 *
 * Apps' icons (os/statusbar.h, pda.h revision 42) go on either side of the system's, as the user
 * chose; when the row has no room for them, each side's become one folder, which a tap opens.
 */
#include <stdio.h>
#include <string.h>

#include "../assets/gen/seticons.h"
#include "apps/bluetooth/bluetooth.h"
#include "apps/flashlight/flashlight.h"
#include "apps/launcher/launcher.h"
#include "apps/messages/messages.h"
#include "apps/settings/set_pages.h"
#include "apps/settings/settings.h"
#include "apps/sounds/sounds_app.h"
#include "apps/wifi/wifi.h"
#include "hal.h"
#include "os/aout.h"
#include "os/air.h"
#include "os/battery.h"
#include "os/bt.h"
#include "os/cell.h"
#include "os/cfg.h"
#include "os/net.h"
#include "os/part.h"
#include "os/sounds.h"
#include "os/statusbar.h"
#include "os/torch.h"
#include "os/pkg.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/form_more.h"
#include "ui/theme.h"

/* The bits of "launch.panel" (new ones go at the end: the user's choice is kept by them). */
enum { LP_WIFI, LP_BT, LP_DND, LP_AIR, LP_SOUND, LP_CELL, LP_COLOR, LP_BATTERY, LP_TORCH, LP_COUNT };

static const char *const k_name[LP_COUNT] = {
    "Wi-Fi", "Bluetooth", "Do Not Disturb", "Airplane Mode", "Sounds", "Cellular", "Colors", "Battery",
    "Flashlight"};

/* Their order in the row; the last ones go when there is no room. */
static const uint8_t k_order[LP_COUNT] = {LP_WIFI, LP_BT,    LP_DND,   LP_AIR,    LP_SOUND,
                                          LP_CELL, LP_TORCH, LP_COLOR, LP_BATTERY};

/* All but Colors, to keep the row short: the user can add it. The battery is always there
 * unless its look is "Hidden" (Settings > Power); its bit is not used any more. */
#define LP_DEFAULT (((1 << LP_COUNT) - 1) & ~(1 << LP_COLOR | 1 << LP_BATTERY))

int launcher_battery_style(void)
{
    int v = (int)cfg_get_int("launch.batt", BATT_BOTH);
    return v >= BATT_BOTH && v <= BATT_HIDDEN ? v : BATT_BOTH;
}

void launcher_set_battery_style(int style)
{
    cfg_set_int("launch.batt", style);
}

static bool here(int b)
{
    switch (b) {
    case LP_WIFI:
        return part_src(PDA_FEAT_WIFI) != 0;
    case LP_BT:
        return part_src(PDA_FEAT_BLUETOOTH) != 0;
    case LP_CELL:
        return cell_present();
    case LP_AIR:
        return here(LP_WIFI) || here(LP_BT) || here(LP_CELL) || part_src(PDA_FEAT_MESH) != 0;
    case LP_DND:
        return snd_have() != 0;
    case LP_SOUND:
        return snd_have() || aout_src() || part_src(PDA_FEAT_MICROPHONE);
    case LP_COLOR:
        return hal_lcd_info()->color;
    case LP_TORCH:
        return torch_present();
    default:
        return hal_battery_mv() > 0 && launcher_battery_style() != BATT_HIDDEN;
    }
}

static int chosen(void)
{
    return (int)cfg_get_int("launch.panel", LP_DEFAULT);
}

/* What the row shows, left to right. */
enum { E_SYS, E_APP, E_FOLDER };
typedef struct {
    uint8_t kind;  /* E_* */
    int8_t what;   /* E_SYS: LP_*; E_APP: the statusbar.h item; E_FOLDER: SB_LEFT / SB_RIGHT */
    int16_t x, w;  /* from the row's left */
} entry_t;

#define ENTRIES (LP_COUNT + SB_MAX + 2)
static entry_t s_e[ENTRIES];
static int s_n;
static ui_rect_t s_row; /* where it was drawn last */
static bool s_small_batt; /* the battery as an icon only: no room for its percentage */

#define CELL_MAX 24 /* the bell, third of them, is in the middle of the row */
#define CELL_MIN 13 /* an icon's width: with a long category name beside them */
#define FOLDER_W 16
#define ICON_W   18 /* an app's icon without its text */

/* An app's icon shows: the user wants it, its app is there and may. */
static bool app_shows(int i)
{
    return sb_live(i);
}

static int app_w(int i)
{
    const sb_item_t *it = sb_get(i);
    return ICON_W + (it->icon.text[0] ? ui_text_width(&ui_font_small, it->icon.text) + 2 : 0);
}

static int batt_w(bool small)
{
    int st = launcher_battery_style();
    int tw = ui_text_width(&ui_font_small, "100%");
    if (st == BATT_PERCENT) {
        return tw + 4;
    }
    return st == BATT_ICON || small ? 19 : 16 + 3 + tw + 4;
}

int launcher_panel_fit(int w)
{
    int sys[LP_COUNT], ns = 0;
    bool batt = false;
    for (int o = 0; o < LP_COUNT; o++) {
        int b = k_order[o];
        if (b == LP_BATTERY) {
            batt = here(b);
        } else if ((chosen() & (1 << b)) && here(b)) {
            sys[ns++] = b;
        }
    }
    int side_w[2] = {0, 0}, side_n[2] = {0, 0};
    for (int i = 0; i < sb_count(); i++) {
        if (app_shows(i)) {
            int sd = sb_get(i)->side;
            side_w[sd] += app_w(i);
            side_n[sd]++;
        }
    }
    /* All the apps' icons, else folders; the battery small, then system buttons off the end. */
    s_small_batt = false;
    int bw = batt ? batt_w(false) : 0;
    bool folders = ns * CELL_MIN + bw + side_w[0] + side_w[1] > w;
    /* A folder of one is that icon without its text. */
    int fw = (side_n[0] ? side_n[0] == 1 ? ICON_W : FOLDER_W : 0) + (side_n[1] ? side_n[1] == 1 ? ICON_W : FOLDER_W : 0);
    int apps = folders ? fw : side_w[0] + side_w[1];
    if (batt && ns * CELL_MIN + bw + apps > w) {
        s_small_batt = true;
        bw = batt_w(true);
    }
    while (ns && ns * CELL_MIN + bw + apps > w) {
        ns--;
    }
    if (bw + apps > w) {
        apps = 0; /* not even the folders: only the battery */
        side_n[0] = side_n[1] = 0;
    }
    int cell = ns ? (w - bw - apps) / ns : 0;
    cell = cell > CELL_MAX ? CELL_MAX : cell;
    s_n = 0;
    int x = 0;
    for (int sd = SB_LEFT; sd <= SB_RIGHT; sd++) {
        if (sd == SB_RIGHT) { /* the system's in the middle */
            for (int k = 0; k < ns; k++) {
                s_e[s_n++] = (entry_t){E_SYS, (int8_t)sys[k], (int16_t)x, (int16_t)cell};
                x += cell;
            }
            if (batt) {
                s_e[s_n++] = (entry_t){E_SYS, LP_BATTERY, (int16_t)x, (int16_t)bw};
                x += bw;
            }
        }
        if (!side_n[sd]) {
            continue;
        }
        if (folders && side_n[sd] > 1) {
            s_e[s_n++] = (entry_t){E_FOLDER, (int8_t)sd, (int16_t)x, FOLDER_W};
            x += FOLDER_W;
            continue;
        }
        for (int i = 0; i < sb_count(); i++) {
            if (app_shows(i) && sb_get(i)->side == sd) {
                int aw = folders ? ICON_W : app_w(i);
                s_e[s_n++] = (entry_t){E_APP, (int8_t)i, (int16_t)x, (int16_t)aw};
                x += aw;
            }
        }
    }
    return x;
}

static bool is_on(int b)
{
    switch (b) {
    case LP_WIFI:
        return hal_wifi_state() != HAL_WIFI_OFF;
    case LP_BT:
        return hal_bt_state() != HAL_BT_OFF;
    case LP_CELL:
        return cell_on();
    case LP_AIR:
        return air_on();
    case LP_DND:
        return snd_dnd();
    case LP_COLOR:
        return ui_theme_is_color();
    case LP_TORCH:
        return torch_on();
    default:
        return false; /* not a switch */
    }
}

static ui_rect_t cell(ui_rect_t r, int i)
{
    return ui_rect(r.x + s_e[i].x, r.y, s_e[i].w, r.h);
}

/* Shows how full it is, and beside it the percentage, as the user chose. */
static void draw_battery(ui_rect_t c, ui_color_t ink)
{
    int pct = battery_percent(), st = launcher_battery_style();
    char t[12] = "";
    if (pct >= 0 && st != BATT_ICON && (!s_small_batt || st == BATT_PERCENT)) {
        snprintf(t, sizeof(t), "%d%%", pct);
    }
    int tw = t[0] ? ui_text_width(&ui_font_small, t) : 0;
    int ty = ui_text_center_y(&ui_font_small, c.y, c.h);
    if (st == BATT_PERCENT) { /* as narrow as the icon: never smaller */
        ui_text_draw(&ui_font_small, c.x + (c.w - tw) / 2, ty, t[0] ? t : "--", ink);
        return;
    }
    int x = c.x + (c.w - 16 - (tw ? tw + 3 : 0)) / 2, y = c.y + (c.h - 9) / 2;
    ui_fb_rect(x, y, 14, 9, ink);
    ui_fb_fill_rect(x + 14, y + 3, 2, 3, ink);
    ui_fb_fill_rect(x + 2, y + 2, pct > 0 ? (pct * 10 + 99) / 100 : 0, 5, ink);
    if (tw) {
        ui_text_draw(&ui_font_small, x + 19, ty, t, ink);
    }
}

/* A folder: dark when one of its icons is on. */
static void draw_folder(ui_rect_t c, ui_color_t ink, ui_color_t bg)
{
    int x = c.x + (c.w - 13) / 2, y = c.y + (c.h - 10) / 2;
    ui_fb_fill_rect(x, y, 5, 2, ink); /* its tab */
    ui_fb_rect(x, y + 1, 13, 9, ink);
    ui_fb_fill_rect(x + 2, y + 4, 9, 1, ink);
    ui_fb_fill_rect(x + 2, y + 6, 9, 1, ink);
    (void)bg;
}

static void draw_app_icon(int i, ui_rect_t c, ui_color_t ink)
{
    const sb_item_t *it = sb_get(i);
    int y = c.y + (c.h - 16) / 2;
    ui_fb_bitmap(c.x + 1, y, it->icon.bits, 16, 16, 2, ink);
    if (it->icon.text[0] && c.w > ICON_W) { /* no room for it: only the icon */
        ui_text_draw(&ui_font_small, c.x + 18, ui_text_center_y(&ui_font_small, c.y, c.h), it->icon.text, ink);
    }
}

static bool folder_on(int side)
{
    for (int i = 0; i < sb_count(); i++) {
        if (app_shows(i) && sb_get(i)->side == side && sb_get(i)->icon.on) {
            return true;
        }
    }
    return false;
}

static bool entry_on(int i)
{
    switch (s_e[i].kind) {
    case E_APP:
        return sb_get(s_e[i].what)->icon.on;
    case E_FOLDER:
        return folder_on(s_e[i].what);
    default:
        return is_on(s_e[i].what);
    }
}

void launcher_panel_draw(ui_rect_t r, int pressed)
{
    s_row = r;
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    for (int i = 0; i < s_n; i++) {
        ui_rect_t c = cell(r, i);
        int b = s_e[i].what;
        bool dark = entry_on(i) != (i == pressed);
        ui_color_t ink = ui_role(dark ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        if (dark) {
            ui_fill_round_rect(ui_rect(c.x, c.y + 1, c.w - 1, c.h - 2), 2, ui_role(UI_ROLE_SELECT_BG));
        }
        if (s_e[i].kind == E_APP) {
            draw_app_icon(b, c, ink);
            continue;
        }
        if (s_e[i].kind == E_FOLDER) {
            draw_folder(c, ink, ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
            continue;
        }
        int x = c.x + (c.w - 16) / 2, y = c.y + (c.h - 16) / 2;
        switch (b) {
        case LP_WIFI:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_WIFI], 16, 16, 2, ink);
            break;
        case LP_BT:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_LINK], 16, 16, 2, ink);
            break;
        case LP_CELL:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_SIGNAL], 16, 16, 2, ink);
            break;
        case LP_AIR:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_PLANE], 16, 16, 2, ink);
            break;
        case LP_DND:
            ui_draw_bell(x + 4, y + 4, is_on(b), ink, ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
            break;
        case LP_SOUND:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_SPEAKER], 16, 16, 2, ink);
            break;
        case LP_COLOR:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_SUN], 16, 16, 2, ink);
            break;
        case LP_TORCH:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_TORCH], 16, 16, 2, ink);
            break;
        default:
            draw_battery(c, ink);
            break;
        }
    }
}

int launcher_panel_at(ui_rect_t r, int x, int y)
{
    for (int i = 0; i < s_n; i++) {
        ui_rect_t c = cell(r, i);
        if (ui_rect_contains(&c, x, y)) {
            return i;
        }
    }
    return -1;
}

/* ---- A folder's icons ---- */

static int s_fold[SB_MAX], s_nfold;

static void fold_row(int index, ui_rect_t r, bool selected)
{
    const sb_item_t *it = sb_get(s_fold[index]);
    bool dark = selected != (it->icon.on != 0);
    ui_color_t ink = ui_role(dark ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    ui_fb_bitmap(r.x + 2, r.y + (r.h - 16) / 2, it->icon.bits, 16, 16, 2, ink);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    int tw = it->icon.text[0] ? ui_text_width(&ui_font_small, it->icon.text) : 0;
    ui_text_draw(&ui_font_std, r.x + 21, ty, sb_label(it), ink);
    if (tw) {
        ui_text_draw(&ui_font_small, r.x + r.w - tw - 3, ui_text_center_y(&ui_font_small, r.y, r.h),
                     it->icon.text, ink);
    }
}

/* Opens a folder under it: a tap on one of its icons starts that app. */
static void open_folder(int i)
{
    int side = s_e[i].what, wide = 90;
    s_nfold = 0;
    const char *items[SB_MAX];
    for (int k = 0; k < sb_count(); k++) {
        if (app_shows(k) && sb_get(k)->side == side) {
            const sb_item_t *it = sb_get(k);
            items[s_nfold] = sb_label(it);
            s_fold[s_nfold++] = k;
            int tw = 21 + ui_text_width(&ui_font_std, sb_label(it)) + 8 +
                     (it->icon.text[0] ? ui_text_width(&ui_font_small, it->icon.text) + 3 : 0);
            wide = tw > wide ? tw : wide;
        }
    }
    if (!s_nfold) {
        return;
    }
    ui_rect_t c = cell(s_row, i);
    wide = wide > ui_app_width() - 4 ? ui_app_width() - 4 : wide;
    int x = side == SB_LEFT ? c.x : c.x + c.w - wide;
    x = x < 2 ? 2 : x + wide > ui_app_width() - 2 ? ui_app_width() - 2 - wide : x;
    ui_list_t l = {.items = items, .count = (int16_t)s_nfold, .sel = -1, .draw_item = fold_row};
    int k = ui_popup_list(&l, ui_rect(x, c.y + c.h + 1, wide, 0), 8);
    if (k >= 0) {
        sb_tap(s_fold[k]);
    }
}

static void open_page(int b)
{
    switch (b) {
    case LP_WIFI:
        settings_open_direct(&wifi_app);
        break;
    case LP_BT:
        settings_open_direct(&bluetooth_app);
        break;
    case LP_CELL:
        os_switch_app(&messages_app);
        break;
    case LP_BATTERY:
        settings_open_direct(&power_app);
        break;
    case LP_COLOR:
        settings_open_direct(&display_app);
        break;
    case LP_TORCH:
        os_switch_app(&flashlight_app);
        break;
    default:
        settings_open_direct(&sounds_app);
        break;
    }
}

static const char *flip(int b)
{
    bool on = !is_on(b);
    switch (b) {
    case LP_WIFI:
        net_set_enabled(on);
        break;
    case LP_BT:
        bt_set_enabled(on);
        break;
    case LP_CELL:
        if (!on || !air_refuses()) {
            cell_set_on(on);
        }
        break;
    case LP_AIR:
        air_set(on);
        return on ? "Airplane mode: the radios are off." : "Airplane mode is off.";
    case LP_DND:
        snd_set_dnd(on);
        return on ? "Do Not Disturb: alarms are silent too." : NULL;
    case LP_TORCH:
        torch_set(on);
        break;
    default:
        cfg_set_bool("display.color", on);
        ui_theme_set_color(on); /* posts EVT_REDRAW */
        break;
    }
    return NULL;
}

const char *launcher_panel_tap(int i)
{
    if (s_e[i].kind == E_APP) {
        sb_tap(s_e[i].what);
        return NULL;
    }
    if (s_e[i].kind == E_FOLDER) {
        open_folder(i);
        return NULL;
    }
    int b = s_e[i].what;
    if (b == LP_AIR || b == LP_DND || b == LP_COLOR || b == LP_TORCH) {
        return flip(b);
    }
    open_page(b);
    return NULL;
}

/* Holding an app's icon or a folder. */
static void app_hold(int i)
{
    enum { M_OPEN, M_HIDE, M_CHOOSE };
    const char *items[3];
    int what[3], n = 0;
    char open[48];
    const sb_item_t *it = s_e[i].kind == E_APP ? sb_get(s_e[i].what) : NULL;
    const char *name = it ? sb_app_name(it) : NULL;
    if (name) {
        snprintf(open, sizeof(open), tr("Open %s"), name);
        items[n] = open;
        what[n++] = M_OPEN;
        items[n] = tr("Hide This Icon");
        what[n++] = M_HIDE;
    }
    items[n] = tr("Choose Buttons...");
    what[n++] = M_CHOOSE;
    int k = ui_row_menu(items, n);
    if (k < 0) {
        return;
    }
    if (what[k] == M_OPEN) {
        sb_tap(s_e[i].what);
    } else if (what[k] == M_HIDE) {
        sb_choose(s_e[i].what, false, it->side);
        evt_post_simple(EVT_REDRAW);
    } else {
        launcher_panel_choose();
    }
}

const char *launcher_panel_hold(int i)
{
    enum { M_FLIP, M_OPEN, M_CHOOSE, M_OUTPUT };
    if (s_e[i].kind != E_SYS) {
        app_hold(i);
        return NULL;
    }
    int b = s_e[i].what, n = 0, what[4];
    const char *items[4];
    char turn[40], open[40], out[48];
    int outs[AOUT_KINDS];
    if (b == LP_SOUND && aout_list(outs, AOUT_KINDS) > 1) { /* where sound plays (os/aout.h) */
        snprintf(out, sizeof(out), tr("Sound to %s..."), aout_name(aout_current()));
        items[n] = out;
        what[n++] = M_OUTPUT;
    }
    if (b != LP_SOUND && b != LP_BATTERY) {
        snprintf(turn, sizeof(turn), is_on(b) ? tr("Turn %s Off") : tr("Turn %s On"), tr(k_name[b]));
        items[n] = turn;
        what[n++] = M_FLIP;
    }
    if (b != LP_AIR) {
        snprintf(open, sizeof(open), "%s...",
                 b == LP_CELL ? "Messages" : b == LP_DND ? "Sounds" : b == LP_COLOR ? "Display"
                 : b == LP_BATTERY                       ? "Power"
                                                         : k_name[b]);
        items[n] = open;
        what[n++] = M_OPEN;
    }
    items[n] = "Choose Buttons...";
    what[n++] = M_CHOOSE;
    int k = ui_row_menu(items, n);
    if (k < 0) {
        return NULL;
    }
    if (what[k] == M_FLIP) {
        return flip(b);
    }
    if (what[k] == M_OPEN) {
        open_page(b);
    } else if (what[k] == M_OUTPUT) {
        sounds_choose_output();
    } else {
        launcher_panel_choose();
    }
    return NULL;
}

/* The apps' icons in Quick Buttons: a box (shows), "Label (App)", and its side. */
static char s_ilabel[SB_MAX][64];
static const char *s_ilist[SB_MAX];
static int s_iref[SB_MAX];
static bool s_ishown[SB_MAX];
static uint8_t s_iside[SB_MAX];
#define SIDE_W 40 /* the side's part of a row, at its right */

static void icon_row(int index, ui_rect_t r, bool selected)
{
    (void)selected;
    ui_color_t ink = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    int by = r.y + (r.h - 10) / 2;
    ui_fb_rect(r.x + 2, by, 10, 10, ink);
    if (s_ishown[index]) { /* a tick */
        static const int8_t ty[7] = {4, 5, 6, 5, 4, 3, 2};
        for (int k = 0; k < 7; k++) {
            ui_fb_fill_rect(r.x + 4 + k, by + ty[k], 1, 2, ink);
        }
    }
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    ui_rect_t old = ui_fb_get_clip(), t = ui_rect(r.x, r.y, r.w - SIDE_W - 2, r.h);
    ui_fb_set_clip(&t);
    ui_text_draw(&ui_font_std, r.x + 16, ty, s_ilist[index], ink);
    ui_fb_set_clip(&old);
    const char *side = s_iside[index] == SB_LEFT ? tr("← Left") : tr("Right →");
    ui_draw_round_rect(ui_rect(r.x + r.w - SIDE_W, r.y + 1, SIDE_W - 1, r.h - 2), 2, ink);
    ui_text_draw(&ui_font_small, r.x + r.w - SIDE_W + (SIDE_W - ui_text_width(&ui_font_small, side)) / 2,
                 ui_text_center_y(&ui_font_small, r.y, r.h), side, ink);
}

void launcher_panel_choose(void)
{
    enum { P_HINT = 1, P_OK, P_CANCEL, P_APPS_L, P_APPS, P_FIRST };
    ui_widget_t w[6 + LP_COUNT];
    ui_list_t apps = {.items = s_ilist, .sel = -1, .draw_item = icon_row};
    int napps = 0;
    for (int i = 0; i < sb_count() && napps < SB_MAX; i++) {
        const sb_item_t *it = sb_get(i);
        const char *name = sb_app_name(it);
        if (!name || (!sb_is_system(it) && sb_perm(it->app) != 1)) {
            continue;
        }
        snprintf(s_ilabel[napps], sizeof(s_ilabel[0]), "%s (%s)", sb_label(it), name);
        s_ilist[napps] = s_ilabel[napps];
        s_iref[napps] = i;
        s_ishown[napps] = it->shown;
        s_iside[napps] = it->side;
        napps++;
    }
    apps.count = (int16_t)napps;
    int n = 0, y = 40, set = chosen();
    w[n++] = (ui_widget_t){P_HINT, UI_LABEL, 0, {6, 18, 228, 22},
                           "The buttons beside the time; the battery's look is in Settings > Power.",
                           &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP};
    w[n++] = (ui_widget_t){P_OK, UI_BUTTON, 0, {4, 221, 40, 17}, "OK", NULL, 0, NULL, UI_A_BOTTOM};
    w[n++] = (ui_widget_t){P_CANCEL, UI_BUTTON, 0, {50, 221, 54, 17}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM};
    int col = 0;
    for (int b = 0; b < LP_COUNT; b++) { /* two columns, to leave room for the apps */
        if (here(b) && b != LP_BATTERY) {
            w[n] = (ui_widget_t){.id = (uint16_t)(P_FIRST + b),
                                 .kind = UI_CHECK,
                                 .flags = (set & (1 << b)) ? UI_F_ON : 0,
                                 .r = ui_rect(col ? 122 : 8, y, 112, 15),
                                 .text = k_name[b]};
            n++;
            y += col ? 17 : 0;
            col = !col;
        }
    }
    y += col ? 17 : 0;
    if (napps) {
        w[n++] = (ui_widget_t){P_APPS_L, UI_LABEL, 0, {6, (int16_t)(y + 2), 228, 13},
                               "Apps' icons, in a folder when the row is full:", &ui_font_small, 0, NULL,
                               UI_A_WIDE};
        int lh = 216 - (y + 16);
        lh = lh < 32 ? 32 : lh;
        w[n++] = (ui_widget_t){P_APPS, UI_LIST, 0, {4, (int16_t)(y + 16), 232, (int16_t)lh}, NULL, NULL,
                               0, &apps, UI_A_WIDE};
    }
    ui_form_t f = {.title = "Quick Buttons", .widgets = w, .count = n};
    f.track = -1;
    ui_form_draw(&f);
    evt_t e;
    int pen_x = 0;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (e.type == EVT_PEN_DOWN) {
            pen_x = e.pen.x; /* which part of an app's row */
        }
        if (ui_form_handle(&f, &e) || (e.type != EVT_CTL_SELECT && e.type != EVT_LST_SELECT)) {
            continue;
        }
        if (e.type == EVT_LST_SELECT && e.ctl.id == P_APPS && e.ctl.value >= 0 && e.ctl.value < napps) {
            ui_widget_t *l = ui_form_get(&f, P_APPS);
            int k = e.ctl.value;
            if (pen_x >= l->r.x + l->r.w - SIDE_W - (l->r.w > 200 ? 8 : 0)) { /* its side */
                s_iside[k] = s_iside[k] == SB_LEFT ? SB_RIGHT : SB_LEFT;
            } else {
                s_ishown[k] = !s_ishown[k];
            }
            apps.sel = -1;
            ui_form_draw_widget(&f, P_APPS);
            continue;
        }
        if (e.type != EVT_CTL_SELECT) {
            continue;
        }
        if (e.ctl.id >= P_FIRST) {
            int bit = 1 << (e.ctl.id - P_FIRST);
            set = e.ctl.value ? set | bit : set & ~bit;
        } else if (e.ctl.id == P_OK || e.ctl.id == P_CANCEL) {
            if (e.ctl.id == P_OK) { /* what isn't here now keeps its choice */
                cfg_set_int("launch.panel", set);
                for (int k = 0; k < napps; k++) {
                    sb_choose(s_iref[k], s_ishown[k], s_iside[k]);
                }
            }
            break;
        }
    }
    ui_form_closed(&f);
    evt_post_simple(EVT_REDRAW);
}
