/*
 * modal.c — popup lists, the menu bar, and alerts. Each runs a nested event loop (the
 * app's handler is blocked meanwhile, as on the classic devices), saves the screen rows
 * it covers, and puts them back when it closes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/keypad.h"
#include "os/tr.h"
#include "os/os.h"
#include "os/screenpic.h"
#include "os/screenrd.h"
#include "ui/say.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"
#include "ui/form.h"
#include "ui/toast.h"
#include "pda.h" /* PDA_NET_PROGRESS */

static void close_saved(bool saved)
{
    if (saved) {
        ui_fb_restore_rows();
    } else {
        /* The save slot was busy (nested modal): let the app repaint. */
        evt_post_simple(EVT_REDRAW);
    }
}

static bool s_open;

bool ui_modal_open(void)
{
    return s_open;
}

void ui_modal_over(void)
{
    s_open = false;
}

/* News an app hears (the radios, power, the notification list, a module's features) that came
 * while a dialog had the events: the app loop posts them again once it is back. */
static const uint16_t k_news[] = {EVT_NOTIFY, EVT_WIFI, EVT_BT, EVT_POWER, EVT_FEATURE};
static unsigned s_missed;

/* An app's network news (EVT_APPNET: a request done, a connection's data) is for one request
 * each, so each is kept, in order: an app waiting for an answer while it shows a dialog would
 * otherwise wait for ever. A request's progress is dropped first when there is no room. */
#define MISSED_NET_MAX 12
static evt_t s_missed_net[MISSED_NET_MAX];
static unsigned s_missed_nets;

static void keep_net(const evt_t *e)
{
    if (s_missed_nets == MISSED_NET_MAX) {
        unsigned k = 0;
        while (k < s_missed_nets && s_missed_net[k].ctl.col != PDA_NET_PROGRESS) {
            k++;
        }
        if (k == s_missed_nets) {
            k = 0; /* only answers: the oldest goes (twelve at once is far past four requests) */
        }
        memmove(&s_missed_net[k], &s_missed_net[k + 1], (s_missed_nets - k - 1) * sizeof(evt_t));
        s_missed_nets--;
    }
    if (e->ctl.col == PDA_NET_PROGRESS) {
        for (unsigned k = 0; k < s_missed_nets; k++) {
            if (s_missed_net[k].ctl.id == e->ctl.id && s_missed_net[k].ctl.col == PDA_NET_PROGRESS) {
                s_missed_net[k] = *e; /* only the latest of a request's progress */
                return;
            }
        }
    }
    s_missed_net[s_missed_nets++] = *e;
}

void ui_modal_post_missed(void)
{
    ui_toast_post_owed(); /* a short message a dialog closed */
    for (unsigned i = 0; i < sizeof(k_news) / sizeof(k_news[0]); i++) {
        if (s_missed & (1u << i)) {
            evt_post_simple((evt_type_t)k_news[i]);
        }
    }
    s_missed = 0;
    for (unsigned k = 0; k < s_missed_nets; k++) {
        evt_post(&s_missed_net[k]); /* a closed request's is dropped when the app reads it */
    }
    s_missed_nets = 0;
}

bool ui_modal_get(evt_t *e, int32_t timeout_ms)
{
    if (os_background()) {
        return false; /* nobody is looking: the dialog closes as if cancelled */
    }
    uint64_t start = hal_time_ms();
    s_open = s_open || hal_keypad() == HAL_KEYPAD_PHONE; /* the soft keys' names ask */
    os_touch_raw_pause(); /* dialogs work in pixels, even over the Digitizer */
    for (;;) {
        ui_fb_flush_soon(evt_pending() > 0); /* catch up with the pen first */
        /* Wake for auto-off too: an open dialog does not keep the device on. */
        int32_t wait = timeout_ms;
        if (timeout_ms >= 0) {
            uint64_t gone = hal_time_ms() - start;
            wait = gone >= (uint64_t)timeout_ms ? 0 : (int32_t)(timeout_ms - (int32_t)gone);
        }
        int32_t off = os_auto_off_wait();
        bool off_first = off >= 0 && (wait < 0 || off < wait);
        screenrd_check(); /* what the screen reader has to say about the dialog */
        int32_t svc = os_modal_wait_ms(); /* the radio starting under an alarm's alert */
        bool svc_first = svc >= 0 && (off_first ? svc < off : (wait < 0 || svc < wait));
        evt_get(e, svc_first ? svc : off_first ? off : wait);
        if (ui_say_pen(e)) { /* touch to hear: a first tap only says what is there */
            os_activity();
            continue;
        }
        ui_say_event(e); /* the screen reader: a dialog's control tapped */
        if (e->type == EVT_NIL && svc_first) {
            os_sys_handle(e); /* its tick; nothing for the dialog */
            continue;
        }
        if (e->type == EVT_NIL && off_first && os_auto_off_wait() <= 0) {
            os_auto_off_due(); /* if it turns off, EVT_APP_STOP comes next */
            continue;
        }
        if (e->type == EVT_APP_STOP) {
            evt_post(e); /* leave it for the app loop */
            return false;
        }
        if (os_sys_handle(e)) {
            continue;
        }
        for (unsigned i = 0; i < sizeof(k_news) / sizeof(k_news[0]); i++) {
            s_missed |= e->type == k_news[i] ? 1u << i : 0;
        }
        if (e->type == EVT_APPNET) {
            keep_net(e);
        }
        s_open = true;
        return true;
    }
}

/* ---- Popup list ------------------------------------------------------------------------ */

int ui_row_menu(const char *const *items, int count)
{
    if (count <= 0 || !items) {
        return -1;
    }
    const ui_font_t *fn = &ui_font_std;
    int w = 40;
    for (int i = 0; i < count; i++) {
        int tw = ui_text_width(fn, items[i]) + 12;
        w = tw > w ? tw : w;
    }
    w = w > ui_app_width() - 4 ? ui_app_width() - 4 : w;
    int x, y;
    ui_form_hold_point(&x, &y);
    x -= 8; /* under the pen, a little to its left, the row it was held on still in sight */
    x = x + w > ui_app_width() - 3 ? ui_app_width() - 3 - w : x;
    x = x < 1 ? 1 : x;
    ui_list_t l = {.items = items, .count = (int16_t)count, .sel = -1};
    return ui_popup_list(&l, ui_rect(x, y + 10, w, 0), 10);
}

int ui_table_row_menu(ui_form_t *f, uint16_t id, int row, const char *const *items, int count)
{
    ui_widget_t *w = ui_form_get(f, id);
    ui_table_t *t = w && w->kind == UI_TABLE ? w->data : NULL;
    int16_t was = t ? t->sel : -1;
    if (t) {
        t->sel = (int16_t)row;
        ui_form_draw_widget(f, id);
    }
    int r = ui_row_menu(items, count);
    if (t) {
        t->sel = was;
        ui_form_draw_widget(f, id);
    }
    return r;
}

static ui_widget_t *s_pop_w; /* the popup list open, or NULL */

bool ui_popup_point(int row, int *x, int *y)
{
    ui_widget_t *w = s_pop_w;
    if (!w) {
        return false;
    }
    ui_list_t *l = w->data;
    if (row < 0 || row >= l->count) {
        return false;
    }
    int vis = ui_list_visible_rows(w);
    if (row < l->top || row >= l->top + vis) {
        l->top = (int16_t)(row - vis / 2 < 0 ? 0 : row - vis / 2);
        if (l->top > l->count - vis) {
            l->top = (int16_t)(l->count - vis < 0 ? 0 : l->count - vis);
        }
        ui_widget_draw(NULL, w, false);
    }
    for (int yy = w->r.y + 1; yy < w->r.y + w->r.h - 1; yy++) {
        if (ui_list_row_at(w, w->r.x + 4, yy) == row) {
            *x = w->r.x + 4;
            *y = yy + 2;
            return true;
        }
    }
    return false;
}

/* The screen reader: a pop-up list's row the pen or keys are on. */
static void say_row(const ui_list_t *list, int row)
{
    if (ui_say_on() && list->items && row >= 0 && row < list->count) {
        ui_say(tr(list->items[row]));
    }
}

/* Touch to hear in a pop-up list: the row there. */
static bool popup_at(int x, int y)
{
    if (s_pop_w && s_pop_w->data) {
        const ui_list_t *l = s_pop_w->data;
        int row = ui_list_row_at(s_pop_w, x, y);
        if (row >= 0 && row < l->count && l->items) {
            ui_say(l->items[row]);
        }
    }
    return true;
}

int ui_popup_list(ui_list_t *list, ui_rect_t r, int max_rows)
{
    const ui_font_t *fn = &ui_font_std;
    int rows = list->count < max_rows ? list->count : max_rows;
    if (rows <= 0) {
        return -1;
    }
    r.h = (int16_t)(rows * fn->line_height + 2);
    if (r.y + r.h > ui_app_height() - 2) {
        r.y = (int16_t)(ui_app_height() - 2 - r.h);
    }
    if (r.y < 0) {
        r.y = 0;
    }
    /* Show the current choice. */
    if (list->sel >= 0) {
        if (list->sel < list->top || list->sel >= list->top + rows) {
            list->top = (int16_t)(list->sel - rows / 2);
        }
    }
    if (list->top > list->count - rows) {
        list->top = (int16_t)(list->count - rows);
    }
    if (list->top < 0) {
        list->top = 0;
    }

    /* A popup list is a menu: it keeps the standard font with Large text. */
    ui_widget_t w = {.id = 0, .kind = UI_LIST, .r = r, .font = &ui_font_std, .data = list};
    bool saved = ui_fb_save_rows(r.y, r.y + r.h);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_MENU_BG));
    ui_widget_draw(NULL, &w, false);
    ui_draw_shadow(r, ui_role(UI_ROLE_MENU_FRAME));

    int result = -1, hilite = -1, grab = -1; /* grab: the scroll bar's thumb is held */
    bool down_inside = false;
    evt_t e;
    const ui_rec_hooks_t *rec = ui_rec_hooks();
    if (rec && rec->modal) {
        rec->modal(UI_REC_POPUP, true);
    }
    s_pop_w = &w; /* ui_popup_point() while it is open */
    say_row(list, list->sel >= 0 ? list->sel : -1);
    ui_say_push_at(popup_at);
    static const ui_soft_t k_pop = {"", "Select", "Cancel"};
    const ui_soft_t *soft = ui_soft();
    ui_soft_set(&k_pop);
    if (hal_keypad() == HAL_KEYPAD_PHONE) { /* the keys start on the current choice */
        hilite = list->sel >= 0 && list->sel < list->count ? list->sel : list->top;
        ui_list_draw_rows(&w, hilite);
    }
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_PEN_DOWN || e.type == EVT_PEN_MOVE) {
            bool inside = ui_rect_contains(&r, e.pen.x, e.pen.y);
            if (e.type == EVT_PEN_DOWN) {
                down_inside = inside;
                if (!inside) {
                    break; /* tap outside: cancel */
                }
            }
            if (e.type == EVT_PEN_MOVE && grab >= 0) { /* the scroll bar's thumb */
                if (ui_list_bar_drag(&w, e.pen.y, grab)) {
                    ui_list_draw_rows(&w, hilite);
                }
                continue;
            }
            int row = inside ? ui_list_row_at(&w, e.pen.x, e.pen.y) : -1;
            if (e.type == EVT_PEN_DOWN && (row == UI_LIST_ARROW_UP || row == UI_LIST_ARROW_DOWN)) {
                ui_list_scroll(&w, row == UI_LIST_ARROW_UP ? -1 : 1);
                down_inside = false;
                continue;
            }
            if (e.type == EVT_PEN_DOWN && row == UI_LIST_BAR) {
                grab = ui_list_bar_press(&w, e.pen.y);
                down_inside = false;
                continue;
            }
            if (row < 0) {
                row = -1;
            }
            if (row != hilite && down_inside) {
                hilite = row;
                ui_list_draw_rows(&w, hilite);
                say_row(list, hilite);
            }
        } else if (e.type == EVT_PEN_UP && grab >= 0) {
            grab = -1;
        } else if (e.type == EVT_PEN_UP && down_inside) {
            if (hilite >= 0 && ui_rect_contains(&r, e.pen.x, e.pen.y)) {
                result = hilite;
                break;
            }
            down_inside = false;
        } else if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN)) {
            int dir = e.key.code == KEY_UP ? -1 : 1;
            hilite = hilite < 0 ? (list->sel >= 0 ? list->sel : 0) : hilite + dir;
            hilite = hilite < 0 ? 0 : (hilite >= list->count ? list->count - 1 : hilite);
            if (hilite < list->top) {
                list->top = (int16_t)hilite;
            } else if (hilite >= list->top + rows) {
                list->top = (int16_t)(hilite - rows + 1);
            }
            ui_list_draw_rows(&w, hilite);
            say_row(list, hilite);
        } else if (e.type == EVT_CHAR && e.key.code == '\n' && hilite >= 0) {
            result = hilite;
            break;
        } else if (e.type == EVT_KEY_DOWN && e.key.code == KEY_BACK) {
            break;
        }
    }
    ui_say_pop_at();
    ui_soft_set(soft);
    s_pop_w = NULL;
    if (rec && rec->modal) {
        rec->modal(UI_REC_POPUP, false);
    }
    if (rec && rec->popup) {
        rec->popup(result);
    }
    close_saved(saved);
    return result;
}

/* ---- Menu bar -------------------------------------------------------------------------- */

#define MENU_BAR_H 18
#define MENU_ROW_H 16
#define MENU_SEP_H 7
#define MENU_PAD   8

static int menu_title_x(const ui_menubar_t *mb, int index)
{
    int x = 2;
    for (int i = 0; i < index; i++) {
        x += ui_text_width(&ui_font_bold, mb->menus[i].title) + 2 * MENU_PAD;
    }
    return x;
}

static int menu_shortcut_w(void)
{
    return ui_text_width(&ui_font_std, "/W");
}

static ui_rect_t menu_pull_rect(const ui_menubar_t *mb, int index)
{
    const ui_menu_t *m = &mb->menus[index];
    int w = 0, h = 2;
    for (int i = 0; i < m->count; i++) {
        const ui_menu_item_t *it = &m->items[i];
        if (it->id == 0) {
            h += MENU_SEP_H;
            continue;
        }
        int iw =
            ui_text_width(&ui_font_std, it->label) + (it->shortcut ? 12 + menu_shortcut_w() : 0);
        w = iw > w ? iw : w;
        h += MENU_ROW_H;
    }
    w += 2 * MENU_PAD;
    int x = menu_title_x(mb, index) - 2;
    if (x + w > ui_fb_width() - 2) {
        x = ui_fb_width() - 2 - w;
    }
    return ui_rect(x < 0 ? 0 : x, MENU_BAR_H - 1, w, h);
}

static int menu_item_y(const ui_menu_t *m, int item, ui_rect_t pr)
{
    int y = pr.y + 1;
    for (int i = 0; i < item; i++) {
        y += m->items[i].id ? MENU_ROW_H : MENU_SEP_H;
    }
    return y;
}

static void menu_draw_item(const ui_menu_t *m, int i, ui_rect_t pr, bool hilite)
{
    const ui_menu_item_t *it = &m->items[i];
    int y = menu_item_y(m, i, pr);
    if (it->id == 0) {
        ui_draw_dotted_hline(pr.x + 2, y + MENU_SEP_H / 2, pr.w - 4, ui_role(UI_ROLE_MENU_FRAME));
        return;
    }
    ui_rect_t row = {pr.x + 1, y, pr.w - 2, MENU_ROW_H};
    ui_fb_fill_rect(row.x, row.y, row.w, row.h,
                    ui_role(hilite ? UI_ROLE_SELECT_BG : UI_ROLE_MENU_BG));
    ui_color_t fg = ui_role(hilite ? UI_ROLE_SELECT_TEXT : UI_ROLE_MENU_TEXT);
    int ty = ui_text_center_y(&ui_font_std, row.y, row.h);
    ui_text_draw(&ui_font_std, row.x + MENU_PAD - 1, ty, it->label, fg);
    if (it->shortcut) {
        char sc[3] = {'/', it->shortcut, 0};
        ui_text_draw(&ui_font_std, row.x + row.w - MENU_PAD - menu_shortcut_w(), ty, sc, fg);
    }
}

static void menu_draw(const ui_menubar_t *mb, int open, int hilite)
{
    /* Bar. */
    ui_rect_t bar = {0, 0, ui_fb_width(), MENU_BAR_H};
    ui_fb_fill_rect(bar.x, bar.y, bar.w, bar.h, ui_role(UI_ROLE_MENU_BG));
    ui_fb_rect(bar.x, bar.y, bar.w, bar.h, ui_role(UI_ROLE_MENU_FRAME));
    for (int i = 0; i < mb->count; i++) {
        int x = menu_title_x(mb, i);
        int tw = ui_text_width(&ui_font_bold, mb->menus[i].title);
        bool sel = i == open;
        if (sel) {
            ui_fb_fill_rect(x, 2, tw + 2 * MENU_PAD - 2, MENU_BAR_H - 4,
                            ui_role(UI_ROLE_SELECT_BG));
        }
        ui_text_draw(&ui_font_bold, x + MENU_PAD - 1,
                     ui_text_center_y(&ui_font_bold, 0, MENU_BAR_H), mb->menus[i].title,
                     ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_MENU_TEXT));
    }
    /* Pull-down. */
    const ui_menu_t *m = &mb->menus[open];
    ui_rect_t pr = menu_pull_rect(mb, open);
    ui_fb_fill_rect(pr.x, pr.y, pr.w, pr.h, ui_role(UI_ROLE_MENU_BG));
    ui_fb_rect(pr.x, pr.y, pr.w, pr.h, ui_role(UI_ROLE_MENU_FRAME));
    ui_draw_shadow(pr, ui_role(UI_ROLE_MENU_FRAME));
    for (int i = 0; i < m->count; i++) {
        menu_draw_item(m, i, pr, i == hilite);
    }
}

static int menu_title_at(const ui_menubar_t *mb, int x, int y)
{
    if (y < 0 || y >= MENU_BAR_H) {
        return -1;
    }
    for (int i = 0; i < mb->count; i++) {
        int x0 = menu_title_x(mb, i);
        int w = ui_text_width(&ui_font_bold, mb->menus[i].title) + 2 * MENU_PAD;
        if (x >= x0 - 2 && x < x0 + w - 2) {
            return i;
        }
    }
    return -1;
}

static int menu_item_at(const ui_menu_t *m, ui_rect_t pr, int x, int y)
{
    if (!ui_rect_contains(&pr, x, y)) {
        return -1;
    }
    for (int i = 0; i < m->count; i++) {
        int iy = menu_item_y(m, i, pr);
        int h = m->items[i].id ? MENU_ROW_H : MENU_SEP_H;
        if (y >= iy && y < iy + h) {
            return m->items[i].id ? i : -1;
        }
    }
    return -1;
}

/* The next item that can be chosen from `from` on, dir 1 or -1; `from` itself if none. */
static int menu_next(const ui_menu_t *m, int from, int dir)
{
    int i = from;
    do {
        i += dir;
    } while (i >= 0 && i < m->count && !m->items[i].id);
    return i >= 0 && i < m->count ? i : from;
}

/* The screen reader: a menu opened (row -1: its title, "Edit menu") or its item reached. */
static void say_menu(const ui_menu_t *m, int row)
{
    if (!ui_say_on()) {
        return;
    }
    if (row >= 0 && row < m->count && m->items[row].id) {
        ui_say(tr(m->items[row].label));
    } else if (row < 0 && m->title) {
        char buf[64];
        snprintf(buf, sizeof(buf), tr("%s menu"), tr(m->title));
        ui_say(buf);
    }
}

/* Touch to hear in a menu: the menu's name on the bar, or its item there. */
static const ui_menubar_t *s_mn_bar;
static int s_mn_open;

static bool menu_at(int x, int y)
{
    const ui_menubar_t *mb = s_mn_bar;
    int t = menu_title_at(mb, x, y);
    if (t >= 0) {
        say_menu(&mb->menus[t], -1);
        return true;
    }
    const ui_menu_t *m = &mb->menus[s_mn_open];
    int item = menu_item_at(m, menu_pull_rect(mb, s_mn_open), x, y);
    if (item >= 0) {
        say_menu(m, item);
    }
    return true;
}

uint16_t ui_menu_run(const ui_menubar_t *mb, uint8_t *first)
{
    if (!mb || mb->count == 0) {
        return 0;
    }
    int open = (first && *first < mb->count) ? *first : 0;
    int max_h = MENU_BAR_H;
    for (int i = 0; i < mb->count; i++) {
        ui_rect_t pr = menu_pull_rect(mb, i);
        if (pr.y + pr.h + 1 > max_h) {
            max_h = pr.y + pr.h + 1;
        }
    }
    bool saved = ui_fb_save_rows(0, max_h);
    static const ui_soft_t k_menu = {"", "Select", "Cancel"};
    const ui_soft_t *soft = ui_soft();
    ui_soft_set(&k_menu);
    int hilite = hal_keypad() == HAL_KEYPAD_PHONE ? menu_next(&mb->menus[open], -1, 1) : -1;
    menu_draw(mb, open, hilite);
    say_menu(&mb->menus[open], hilite);
    s_mn_bar = mb;
    s_mn_open = open;
    ui_say_push_at(menu_at);

    uint16_t result = 0;
    bool tracking = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_KEY_DOWN &&
            (e.key.code == KEY_MENU || e.key.code == KEY_SOFT1 || e.key.code == KEY_BACK)) {
            break;
        }
        if (e.type == EVT_CHAR && e.key.code == '\n' && hilite >= 0) {
            result = mb->menus[open].items[hilite].id;
            break;
        }
        if (e.type == EVT_KEY_DOWN && e.key.code >= KEY_UP && e.key.code <= KEY_RIGHT) {
            /* Arrows: down the menu and along the bar, round. */
            int k = e.key.code;
            if (k == KEY_LEFT || k == KEY_RIGHT) {
                open = (open + (k == KEY_RIGHT ? 1 : mb->count - 1)) % mb->count;
                hilite = -1;
                if (saved) {
                    ui_fb_peek_rows();
                }
            }
            hilite = menu_next(&mb->menus[open], hilite, k == KEY_UP && hilite >= 0 ? -1 : 1);
            menu_draw(mb, open, hilite);
            say_menu(&mb->menus[open], hilite);
            s_mn_open = open;
            continue;
        }
        if (e.type != EVT_PEN_DOWN && e.type != EVT_PEN_MOVE && e.type != EVT_PEN_UP) {
            continue;
        }
        int x = e.pen.x, y = e.pen.y;
        const ui_menu_t *m = &mb->menus[open];
        ui_rect_t pr = menu_pull_rect(mb, open);
        int t = menu_title_at(mb, x, y);
        int item = menu_item_at(m, pr, x, y);
        if (e.type == EVT_PEN_DOWN) {
            if (t < 0 && !ui_rect_contains(&pr, x, y)) {
                break; /* tap outside closes the menu */
            }
            tracking = true;
        }
        if (!tracking) {
            continue;
        }
        if (t >= 0 && t != open) {
            open = t;
            hilite = -1;
            if (saved) {
                ui_fb_peek_rows();
            }
            menu_draw(mb, open, hilite);
            say_menu(&mb->menus[open], -1);
            s_mn_open = open;
            continue;
        }
        if (e.type == EVT_PEN_UP) {
            tracking = false;
            if (item >= 0) {
                result = m->items[item].id;
                break;
            }
        } else if (item != hilite) {
            if (hilite >= 0) {
                menu_draw_item(m, hilite, pr, false);
            }
            hilite = item;
            if (hilite >= 0) {
                menu_draw_item(m, hilite, pr, true);
            }
            say_menu(m, hilite);
        }
    }
    ui_say_pop_at();
    ui_soft_set(soft);
    if (first) {
        *first = (uint8_t)open;
    }
    close_saved(saved);
    return result;
}

/* ---- Alerts ---------------------------------------------------------------------------- */

#define ALERT_MARGIN  2
#define ALERT_TITLE_H 17
#define ALERT_ICON    24
#define ALERT_BTN_H   18
#define ALERT_MAX_BTN 4

static void draw_alert_icon(ui_alert_kind_t kind, int x, int y)
{
    int c = ALERT_ICON / 2;
    ui_color_t ink = ui_role(kind >= UI_ALERT_WARNING ? UI_ROLE_ALERT_ICON : UI_ROLE_FRAME);
    ui_color_t paper = ui_role(UI_ROLE_FORM_BG);
    const char *glyph = "i";
    switch (kind) {
    case UI_ALERT_INFO:
        ui_fill_circle(x + c, y + c, c - 1, ink);
        break;
    case UI_ALERT_CONFIRM:
        ui_fill_circle(x + c, y + c, c - 1, ink);
        glyph = "?";
        break;
    case UI_ALERT_WARNING:
        /* Triangle. */
        for (int i = 0; i < ALERT_ICON - 2; i++) {
            int half = i / 2 + 1;
            ui_fb_hline(x + c - half, y + 1 + i, 2 * half, ink);
        }
        glyph = "!";
        break;
    case UI_ALERT_ERROR: {
        /* Octagon. */
        int cut = 7;
        for (int i = 0; i < ALERT_ICON; i++) {
            int inset =
                i < cut ? cut - i : (i >= ALERT_ICON - cut ? i - (ALERT_ICON - cut - 1) : 0);
            ui_fb_hline(x + inset, y + i, ALERT_ICON - 2 * inset, ink);
        }
        glyph = "!";
        break;
    }
    }
    const ui_font_t *f = &ui_font_bold;
    int gy = kind == UI_ALERT_WARNING ? y + 5 : y + (ALERT_ICON - f->cap_height) / 2 - 1;
    ui_text_draw(f, x + c - ui_text_width(f, glyph) / 2, gy, glyph, paper);
}

typedef struct {
    int x, y;
} alert_wrap_t;

static void alert_line(void *ctx, const char *start, int len)
{
    alert_wrap_t *a = ctx;
    ui_text_draw_n(&ui_font_std, a->x, a->y, start, len, ui_role(UI_ROLE_TEXT));
    a->y += ui_font_std.line_height;
}

/* Touch to hear in an alert: its button there, else its text. */
static const ui_widget_t *s_al_btn;
static int s_al_nb;
static const char *s_al_title, *s_al_msg;

static bool alert_at(int x, int y)
{
    for (int i = 0; i < s_al_nb; i++) {
        if (ui_rect_contains(&s_al_btn[i].r, x, y)) {
            ui_say_widget(NULL, &s_al_btn[i]);
            return true;
        }
    }
    ui_say(s_al_title);
    ui_say_more(s_al_msg);
    return true;
}

int ui_alert(ui_alert_kind_t kind, const char *title, const char *message, const char *buttons)
{
    if (os_background()) {
        return -1; /* nobody is looking: the notification list has the news */
    }
    os_activity(); /* an alarm or a beam popping up gets the full auto-off time */
    /* Split "OK|Cancel" into labels. */
    char labels[ALERT_MAX_BTN][32];
    int nb = 0;
    const char *p = buttons ? buttons : "OK";
    while (*p && nb < ALERT_MAX_BTN) {
        size_t n = strcspn(p, "|");
        size_t m = n < sizeof(labels[0]) - 1 ? n : sizeof(labels[0]) - 1;
        memcpy(labels[nb], p, m);
        labels[nb][m] = '\0';
        if (tr_log) {
            tr_log(labels[nb], true);
        }
        const char *in_lang = tr(labels[nb]);
        if (in_lang != labels[nb]) {
            snprintf(labels[nb], sizeof(labels[nb]), "%s", in_lang);
        }
        nb++;
        p += n;
        if (*p == '|') {
            p++;
        }
    }

    int w = ui_fb_width() - 2 * ALERT_MARGIN;
    int text_x = ALERT_MARGIN + 10 + ALERT_ICON + 10;
    int text_w = ALERT_MARGIN + w - 8 - text_x;
    int lines = ui_text_wrap(&ui_font_std, message ? message : "", text_w, NULL, NULL);
    int body = lines * ui_font_std.line_height;
    if (body < ALERT_ICON + 2) {
        body = ALERT_ICON + 2;
    }
    int h = ALERT_TITLE_H + 8 + body + 10 + ALERT_BTN_H + 8;
    ui_rect_t r = {ALERT_MARGIN, ui_app_height() - ALERT_MARGIN - h, w, h};

    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), title ? title : "",
                          ui_role(UI_ROLE_TITLE_TEXT));
    int by = r.y + ALERT_TITLE_H + 8;
    draw_alert_icon(kind, ALERT_MARGIN + 10, by);
    alert_wrap_t wc = {text_x, by};
    ui_text_wrap(&ui_font_std, message ? message : "", text_w, alert_line, &wc);
    ui_say(title);
    ui_say_more(message);

    ui_widget_t btn[ALERT_MAX_BTN];
    int bx = r.x + 8, pad = 20, sum = 0;
    for (int i = 0; i < nb; i++) {
        sum += ui_text_width(&ui_font_std, labels[i]) + 6;
    }
    if (sum + nb * pad > r.w - 10) { /* longer words in another language */
        pad = (r.w - 10 - sum) / nb;
        pad = pad < 6 ? 6 : pad;
    }
    int bty = r.y + r.h - 8 - ALERT_BTN_H;
    for (int i = 0; i < nb; i++) {
        int bw = ui_text_width(&ui_font_std, labels[i]) + pad;
        if (bw < 46 && pad == 20) {
            bw = 46;
        }
        btn[i] = (ui_widget_t){.id = (uint16_t)(i + 1),
                               .kind = UI_BUTTON,
                               .r = ui_rect(bx, bty, bw, ALERT_BTN_H),
                               .text = labels[i]};
        ui_widget_draw(NULL, &btn[i], false);
        bx += bw + 6;
    }

    int result = -1, track = -1;
    bool inside = false;
    /* With keys: the soft keys are the first and the last button; with more between them the
     * arrows choose one for OK. */
    ui_soft_t names = {labels[0], nb > 2 ? "Select" : "", nb > 1 ? labels[nb - 1] : ""};
    const ui_soft_t *soft = ui_soft();
    ui_soft_set(&names);
    int lit = 0;
    if (hal_keypad() == HAL_KEYPAD_PHONE) {
        ui_widget_draw(NULL, &btn[lit], true);
    }
    evt_t e;
    const ui_rec_hooks_t *rec = ui_rec_hooks();
    if (rec && rec->modal) {
        rec->modal(UI_REC_ALERT, true); /* its buttons are kept as taps */
    }
    const ui_widget_t *old_btn = s_al_btn; /* (an alert over an alert) */
    int old_nb = s_al_nb;
    const char *old_title = s_al_title, *old_msg = s_al_msg;
    s_al_btn = btn;
    s_al_nb = nb;
    s_al_title = title;
    s_al_msg = message;
    ui_say_push_at(alert_at);
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_PEN_DOWN) {
            for (int i = 0; i < nb; i++) {
                if (ui_rect_contains(&btn[i].r, e.pen.x, e.pen.y)) {
                    track = i;
                    inside = true;
                    ui_widget_draw(NULL, &btn[i], true);
                }
            }
        } else if (e.type == EVT_PEN_MOVE && track >= 0) {
            bool in = ui_rect_contains(&btn[track].r, e.pen.x, e.pen.y);
            if (in != inside) {
                inside = in;
                ui_widget_draw(NULL, &btn[track], in);
            }
        } else if (e.type == EVT_PEN_UP && track >= 0) {
            ui_widget_draw(NULL, &btn[track], false);
            if (ui_rect_contains(&btn[track].r, e.pen.x, e.pen.y)) {
                result = track;
                break;
            }
            track = -1;
        } else if (e.type == EVT_CHAR && e.key.code == '\n') {
            result = lit; /* return chooses the default (first) button */
            break;
        } else if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_SOFT1 || e.key.code == KEY_BACK)) {
            result = e.key.code == KEY_SOFT1 ? 0 : nb - 1;
            break;
        } else if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_LEFT || e.key.code == KEY_RIGHT) &&
                   hal_keypad() == HAL_KEYPAD_PHONE) {
            ui_widget_draw(NULL, &btn[lit], false);
            lit = (lit + (e.key.code == KEY_RIGHT ? 1 : nb - 1)) % nb;
            ui_widget_draw(NULL, &btn[lit], true);
        }
    }
    ui_say_pop_at();
    s_al_btn = old_btn;
    s_al_nb = old_nb;
    s_al_title = old_title;
    s_al_msg = old_msg;
    ui_soft_set(soft);
    if (rec && rec->modal) {
        rec->modal(UI_REC_ALERT, false);
    }
    close_saved(saved);
    return result;
}

/* ---- Text prompt ----------------------------------------------------------------------- */

enum { PROMPT_FIELD = 1, PROMPT_OK, PROMPT_CANCEL };

/* secret: the field shows one '*' per character; buf gets what was typed. */
static bool s_prompt_numeric; /* the next prompt's field takes numbers only */
static bool s_prompt_tel;     /* or a phone number */
static bool s_prompt_spelled; /* no words on number keys */
static bool s_prompt_word;    /* or a password that is seldom only digits */

static bool prompt_ask(const char *title, const char *label, char *buf, int cap, bool secret,
                       const char *hint, ui_prompt_hook_t hook, void *ctx, bool *by_hook)
{
    bool numeric = s_prompt_numeric, tel = s_prompt_tel || (secret && !s_prompt_word);
    bool spelled = s_prompt_spelled;
    s_prompt_numeric = s_prompt_tel = s_prompt_word = s_prompt_spelled = false;
    if (by_hook) {
        *by_hook = false;
    }
    char stars[64];
    char *shown = buf;
    if (secret) {
        if (cap > (int)sizeof(stars)) {
            cap = (int)sizeof(stars);
        }
        int n = (int)strlen(buf);
        memset(stars, '*', (size_t)n);
        stars[n] = '\0';
        shown = stars;
    }
    int h = ALERT_TITLE_H + 8 + 14 + 10 + ALERT_BTN_H + 8 + (hint ? 14 : 0);
    ui_rect_t r = {ALERT_MARGIN, ui_app_height() - ALERT_MARGIN - h,
                   ui_fb_width() - 2 * ALERT_MARGIN, h};
    ui_rect_t hint_r = {(int16_t)(r.x + 8), (int16_t)(r.y + ALERT_TITLE_H + 8 + 14 + 4),
                        (int16_t)(r.w - 16), 12};
    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), title ? title : "",
                          ui_role(UI_ROLE_TITLE_TEXT));

    int fy = r.y + ALERT_TITLE_H + 8;
    int lw = label ? ui_text_width(&ui_font_bold, label) + 6 : 0;
    ui_field_t field = {.buf = shown, .cap = (uint16_t)cap, .editable = true, .numeric = numeric,
                        .tel = tel, .no_words = spelled};
    field.len = (uint16_t)strlen(shown);
    field.cursor = field.len;
    int by = r.y + r.h - 8 - ALERT_BTN_H;
    ui_widget_t w[] = {
        {PROMPT_FIELD,
         UI_FIELD,
         0,
         {(int16_t)(r.x + 8 + lw), (int16_t)fy, (int16_t)(r.w - 16 - lw), 14},
         NULL,
         NULL,
         0,
         &field},
        {PROMPT_OK,
         UI_BUTTON,
         0,
         {(int16_t)(r.x + 8), (int16_t)by, 46, ALERT_BTN_H},
         "OK",
         NULL,
         0,
         NULL},
        {PROMPT_CANCEL,
         UI_BUTTON,
         0,
         {(int16_t)(r.x + 60), (int16_t)by, 56, ALERT_BTN_H},
         "Cancel",
         NULL,
         0,
         NULL},
    };
    ui_form_t f = {.widgets = w, .count = 3, .track = -1};
    if (label) {
        ui_text_draw(&ui_font_bold, r.x + 8, ui_text_center_y(&ui_font_bold, fy, 14), label,
                     ui_role(UI_ROLE_TEXT));
    }
    for (int i = 0; i < 3; i++) {
        ui_widget_draw(&f, &w[i], false);
    }
    ui_form_set_focus(&f, PROMPT_FIELD);
    if (hint) {
        ui_text_draw_trunc(&ui_font_small, hint_r.x, hint_r.y, hint, hint_r.w,
                           ui_role(UI_ROLE_TEXT));
    }

    bool ok = false;
    evt_t e;
    while (ui_modal_get(&e, hook ? 250 : -1)) {
        if (hook) {
            const char *new_hint = NULL;
            int r_hook = hook(ctx, &e, &new_hint);
            if (new_hint && hint) {
                ui_fb_fill_rect(hint_r.x, hint_r.y, hint_r.w, hint_r.h, ui_role(UI_ROLE_FORM_BG));
                ui_text_draw_trunc(&ui_font_small, hint_r.x, hint_r.y, new_hint, hint_r.w,
                                   ui_role(UI_ROLE_TEXT));
            }
            if (r_hook > 0) {
                ok = true;
                if (by_hook) {
                    *by_hook = true;
                }
                break;
            }
            if (e.type == EVT_NIL && !secret) {
                continue;
            }
        }
        if (e.type == EVT_CHAR && e.key.code == '\n' &&
            !(f.kring && f.kfocus == PROMPT_CANCEL)) {
            ok = true;
            break;
        }
        if (secret && ((e.type == EVT_CHAR && e.key.code != '\n') || e.type == EVT_NIL)) {
            int n = (int)strlen(buf);
            char u[4];
            int k = utf8_encode(e.key.code, u);
            if (e.type == EVT_NIL) {
                /* the last letter has been chosen: a star now */
            } else if (e.key.code == '\b' && n > 0) {
                n = utf8_prev(buf, n); /* a whole character */
                buf[n] = '\0';
            } else if (e.key.code >= ' ' && e.key.code != 0x7f &&
                       !(e.key.code >= 0x80 && e.key.code < 0xA0) && n + k < cap) {
                memcpy(buf + n, u, (size_t)k);
                n += k;
                buf[n] = '\0';
            }
            int chars = utf8_count(buf, n); /* one star per character */
            memset(stars, '*', (size_t)chars);
            stars[chars] = '\0';
            if (chars > 0 && keypad_tapping()) { /* a phone's: the letter being chosen shows */
                int at = utf8_prev(buf, n);
                memcpy(stars + chars - 1, buf + at, (size_t)(n - at) + 1);
            }
            ui_field_set_text(&f, PROMPT_FIELD, stars);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && (e.ctl.id == PROMPT_OK || e.ctl.id == PROMPT_CANCEL)) {
            ok = e.ctl.id == PROMPT_OK;
            break;
        }
    }
    ui_form_closed(&f);
    close_saved(saved);
    return ok;
}

static bool prompt_run(const char *title, const char *label, char *buf, int cap, bool secret,
                       const char *hint, ui_prompt_hook_t hook, void *ctx, bool *by_hook)
{
    screenpic_prompt(secret); /* no picture of the screen meanwhile */
    bool ok = prompt_ask(title, label, buf, cap, secret, hint, hook, ctx, by_hook);
    screenpic_prompt(-(int)secret);
    return ok;
}

bool ui_prompt(const char *title, const char *label, char *buf, int cap)
{
    return prompt_run(title, label, buf, cap, false, NULL, NULL, NULL, NULL);
}

bool ui_prompt_spelled(const char *title, const char *label, char *buf, int cap)
{
    s_prompt_spelled = true;
    return ui_prompt(title, label, buf, cap);
}

bool ui_prompt_tel(const char *title, const char *label, char *buf, int cap)
{
    s_prompt_tel = true;
    return ui_prompt(title, label, buf, cap);
}

bool ui_prompt_secret(const char *title, const char *label, char *buf, int cap)
{
    return prompt_run(title, label, buf, cap, true, NULL, NULL, NULL, NULL);
}

bool ui_prompt_password(const char *title, const char *label, char *buf, int cap)
{
    s_prompt_word = true;
    return ui_prompt_secret(title, label, buf, cap);
}

bool ui_prompt_secret_hook(const char *title, const char *label, const char *hint, char *buf,
                           int cap, ui_prompt_hook_t hook, void *ctx, bool *by_hook)
{
    return prompt_run(title, label, buf, cap, true, hint, hook, ctx, by_hook);
}

bool ui_prompt_number(const char *title, const char *label, char *buf, int cap)
{
    s_prompt_numeric = true;
    return prompt_run(title, label, buf, cap, false, NULL, NULL, NULL, NULL);
}

/* ---- A number in a range ---------------------------------------------------------------- */

enum { RANGE_FIELD = 1, RANGE_KEYS, RANGE_OK, RANGE_CANCEL };

static void range_hint(ui_rect_t r, const char *s, bool bad)
{
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(bad ? UI_ROLE_TITLE_BG : UI_ROLE_FORM_BG));
    ui_draw_text_centered(bad ? &ui_font_bold : &ui_font_small, r, s,
                          ui_role(bad ? UI_ROLE_TITLE_TEXT : UI_ROLE_TEXT));
}

bool ui_prompt_range(const char *title, const char *label, int32_t *value, int32_t min, int32_t max)
{
    if (min > max) {
        int32_t t = min;
        min = max;
        max = t;
    }
    char buf[16], hint[48];
    snprintf(buf, sizeof(buf), "%ld", (long)*value);
    snprintf(hint, sizeof(hint), "From %ld to %ld", (long)min, (long)max);
    const int kh = 4 * 22, kw = 3 * 40;
    int h = ALERT_TITLE_H + 6 + 16 + 3 + 12 + 4 + kh + 8 + ALERT_BTN_H + 6;
    ui_rect_t r = {ALERT_MARGIN, ui_app_height() - ALERT_MARGIN - h,
                   ui_fb_width() - 2 * ALERT_MARGIN, h};
    if (r.y < 0) {
        r.y = 0;
    }
    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), title ? title : "",
                          ui_role(UI_ROLE_TITLE_TEXT));
    int fy = r.y + ALERT_TITLE_H + 6;
    int lw = label ? ui_text_width(&ui_font_bold, label) + 6 : 0;
    ui_field_t field = {.buf = buf, .cap = sizeof(buf), .editable = true, .numeric = true};
    field.len = field.cursor = (uint16_t)strlen(buf);
    ui_rect_t hint_r = ui_rect(r.x + 8, fy + 16 + 3, r.w - 16, 12);
    int ky = hint_r.y + hint_r.h + 4, by = r.y + r.h - 6 - ALERT_BTN_H;
    ui_widget_t w[] = {
        {.id = RANGE_FIELD,
         .kind = UI_FIELD,
         .style = UI_S_FIELD_BOXED,
         .r = ui_rect(r.x + 8 + lw, fy, r.w - 16 - lw, 16),
         .data = &field},
        {.id = RANGE_KEYS,
         .kind = UI_KEYPAD,
         .style = UI_S_KEYPAD_SIGNED,
         .r = ui_rect(r.x + (r.w - kw) / 2, ky, kw, kh)},
        {.id = RANGE_OK,
         .kind = UI_BUTTON,
         .style = UI_S_BUTTON_DEFAULT,
         .r = ui_rect(r.x + 8, by, 46, ALERT_BTN_H),
         .text = "OK"},
        {.id = RANGE_CANCEL,
         .kind = UI_BUTTON,
         .r = ui_rect(r.x + 60, by, 56, ALERT_BTN_H),
         .text = "Cancel"},
    };
    ui_form_t f = {.widgets = w, .count = 4, .track = -1};
    if (label) {
        ui_text_draw(&ui_font_bold, r.x + 8, ui_text_center_y(&ui_font_bold, fy, 16), label,
                     ui_role(UI_ROLE_TEXT));
    }
    for (int i = 0; i < 4; i++) {
        ui_widget_draw(&f, &w[i], false);
    }
    ui_form_set_focus(&f, RANGE_FIELD);
    range_hint(hint_r, hint, false);

    bool ok = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_CHAR && (e.key.code == '.' || e.key.code == ',')) {
            continue; /* whole numbers */
        }
        if (e.type == EVT_CHAR && e.key.code == '-') { /* the sign, wherever the cursor is */
            if (min >= 0 && buf[0] != '-') {
                continue;
            }
            size_t n = strlen(buf);
            if (buf[0] == '-') {
                memmove(buf, buf + 1, n);
            } else if (n + 1 < sizeof(buf)) {
                memmove(buf + 1, buf, n + 1);
                buf[0] = '-';
            }
            field.len = field.cursor = (uint16_t)strlen(buf);
            ui_form_draw_widget(&f, RANGE_FIELD);
            continue;
        }
        bool done = false;
        if (e.type == EVT_CHAR && e.key.code == '\n') {
            done = true;
        } else if (ui_form_handle(&f, &e)) {
            continue;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == RANGE_CANCEL) {
            break;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == RANGE_OK) {
            done = true;
        }
        if (done) {
            char *end;
            long v = strtol(buf, &end, 10);
            if (buf[0] && *end == '\0' && end != buf && v >= min && v <= max) {
                *value = (int32_t)v;
                ok = true;
                break;
            }
            range_hint(hint_r, hint, true); /* not taken: the range, in dark */
        }
    }
    ui_form_closed(&f);
    close_saved(saved);
    return ok;
}

/* ---- Choose from a list ------------------------------------------------------------------ */

enum { CHOOSE_LIST = 1, CHOOSE_OK, CHOOSE_CANCEL };

int ui_choose(const char *title, const char *const *items, int count, int sel)
{
    return ui_choose_marked(title, items, count, sel, NULL, NULL);
}

int ui_choose_marked(const char *title, const char *const *items, int count, int sel,
                     void (*marked)(void *ctx, int row), void *ctx)
{
    if (count <= 0 || !items) {
        return -1;
    }
    const ui_font_t *fn = &ui_font_std;
    int rows = count < 8 ? count : 8;
    int list_h = rows * fn->line_height + 2;
    int h = ALERT_TITLE_H + 6 + list_h + 8 + ALERT_BTN_H + 8;
    ui_rect_t r = {ALERT_MARGIN, (int16_t)(ui_app_height() - ALERT_MARGIN - h),
                   (int16_t)(ui_fb_width() - 2 * ALERT_MARGIN), (int16_t)h};
    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), title ? title : "",
                          ui_role(UI_ROLE_TITLE_TEXT));
    ui_list_t list = {.items = items,
                      .count = (int16_t)count,
                      .sel = (int16_t)(sel >= 0 && sel < count ? sel : -1)};
    if (list.sel >= rows) {
        list.top = (int16_t)(list.sel - rows + 1);
    }
    int by = r.y + r.h - 8 - ALERT_BTN_H;
    ui_widget_t w[3] = {
        {.id = CHOOSE_LIST,
         .kind = UI_LIST,
         .r = ui_rect(r.x + 8, r.y + ALERT_TITLE_H + 6, r.w - 16, list_h),
         .font = &ui_font_std, /* sized for 8 rows of it */
         .data = &list},
        {.id = CHOOSE_OK,
         .kind = UI_BUTTON,
         .r = ui_rect(r.x + 8, by, 46, ALERT_BTN_H),
         .text = "OK",
         .style = UI_S_BUTTON_DEFAULT},
        {.id = CHOOSE_CANCEL,
         .kind = UI_BUTTON,
         .r = ui_rect(r.x + 60, by, 56, ALERT_BTN_H),
         .text = "Cancel"},
    };
    ui_form_t f = {.widgets = w, .count = 3, .track = -1};
    for (int i = 0; i < 3; i++) {
        ui_widget_draw(&f, &w[i], false);
    }
    int result = -1, was = list.sel;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN)) {
            int s = list.sel < 0 ? 0 : list.sel + (e.key.code == KEY_UP ? -1 : 1);
            ui_list_set_sel(&f, CHOOSE_LIST, s < 0 ? 0 : s >= count ? count - 1 : s);
        } else if (ui_form_handle(&f, &e)) {
            /* below: a tap may have marked another row */
        } else if (e.type == EVT_CTL_SELECT) {
            result = e.ctl.id == CHOOSE_OK ? list.sel : -1;
            break;
        } else {
            continue;
        }
        if (list.sel != was) {
            was = list.sel;
            if (marked && was >= 0) {
                marked(ctx, was);
            }
        }
    }
    ui_form_closed(&f);
    close_saved(saved);
    return result;
}

/* ---- A list with a search line ---------------------------------------------------------- */

enum { LOOK_FIELD = 1, LOOK_LIST, LOOK_OTHER, LOOK_CANCEL };
#define FIND_PAUSE_MS 250 /* after the last letter before looking (the list may be slow) */

bool ui_find_words(const char *s, const char *text)
{
    char word[32];
    while (*text) {
        while (*text == ' ') {
            text++;
        }
        int n = 0;
        while (*text && *text != ' ') {
            if (n < (int)sizeof(word) - 1) {
                word[n++] = *text;
            }
            text++;
        }
        word[n] = '\0';
        if (n && !ui_str_find(s, word, NULL, NULL)) {
            return false;
        }
    }
    return true;
}

int ui_choose_find(const char *title, const char *hint, const char **items, int max,
                   ui_find_fill_t fill, void *ctx, const char *other, char *typed, int cap)
{
    const ui_font_t *fn = &ui_font_std;
    ui_rect_t r = ui_rect(ALERT_MARGIN, ALERT_MARGIN, ui_fb_width() - 2 * ALERT_MARGIN,
                          ui_app_height() - 2 * ALERT_MARGIN);
    int fy = r.y + ALERT_TITLE_H + 6, ly = fy + 18 + 4, by = r.y + r.h - 6 - ALERT_BTN_H;
    int rows = (by - 16 - ly - 2) / fn->line_height;
    ui_rect_t note = ui_rect(r.x + 8, by - 14, r.w - 16, 12);

    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), title ? title : "",
                          ui_role(UI_ROLE_TITLE_TEXT));

    typed[0] = '\0';
    ui_field_t field = {
        .buf = typed, .cap = (uint16_t)cap, .editable = true, .hint = hint, .no_words = true};
    ui_list_t list = {.items = items, .sel = -1};
    int ow = other ? ui_text_width(&ui_font_bold, other) + 14 : 0;
    ui_widget_t w[4] = {
        {.id = LOOK_FIELD,
         .kind = UI_FIELD,
         .r = ui_rect(r.x + 8, fy, r.w - 16, 18),
         .data = &field,
         .style = UI_S_FIELD_SEARCH},
        {.id = LOOK_LIST,
         .kind = UI_LIST,
         .r = ui_rect(r.x + 8, ly, r.w - 16, rows * fn->line_height + 2),
         .font = fn,
         .data = &list},
        {.id = LOOK_CANCEL,
         .kind = UI_BUTTON,
         .r = ui_rect(r.x + 8, by, 56, ALERT_BTN_H),
         .text = "Cancel"},
        {.id = LOOK_OTHER,
         .kind = UI_BUTTON,
         .r = ui_rect(r.x + 70, by, ow, ALERT_BTN_H),
         .text = other},
    };
    ui_form_t f = {.widgets = w, .count = other ? 4 : 3, .track = -1};
    for (int i = 0; i < f.count; i++) {
        ui_widget_draw(&f, &w[i], false);
    }
    ui_form_set_focus(&f, LOOK_FIELD);

    int result = -1;
    bool look = true; /* the list does not match the text yet */
    evt_t e = {.type = EVT_NIL};
    do {
        if (look && e.type == EVT_NIL) {
            look = false;
            bool more = false;
            int n = fill(ctx, typed, items, max, &more);
            list.count = (int16_t)(n < 0 ? 0 : n > max ? max : n);
            list.top = 0;
            list.sel = list.count == 1 ? 0 : -1;
            ui_widget_draw(&f, &w[1], false);
            ui_fb_fill_rect(note.x, note.y, note.w, note.h, ui_role(UI_ROLE_FORM_BG));
            ui_text_draw_trunc(&ui_font_small, note.x, note.y,
                               more             ? "More items available. Type part of the name."
                               : !list.count ? "Nothing found."
                                                : "",
                               note.w, ui_role(UI_ROLE_TEXT));
            continue;
        }
        if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN) &&
            list.count) {
            int s = list.sel < 0 ? 0 : list.sel + (e.key.code == KEY_UP ? -1 : 1);
            ui_list_set_sel(&f, LOOK_LIST, s < 0 ? 0 : s >= list.count ? list.count - 1 : s);
            continue;
        }
        if (e.type == EVT_CHAR && e.key.code == '\n') {
            if (!look && list.sel >= 0) {
                result = list.sel;
                break;
            }
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_FLD_CHANGED) {
            look = true;
        } else if (e.type == EVT_LST_SELECT && e.ctl.id == LOOK_LIST) {
            result = list.sel;
            break;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id >= LOOK_OTHER) {
            result = e.ctl.id == LOOK_OTHER ? UI_FIND_OTHER : -1;
            break;
        }
    } while (ui_modal_get(&e, look ? FIND_PAUSE_MS : -1));
    ui_form_closed(&f);
    close_saved(saved);
    return result;
}

/* ---- Progress dialog ----------------------------------------------------------------------- */

static struct {
    bool open, saved, cancelled, cancel_down;
    ui_rect_t r, bar, msg, cancel;
    ui_range_t range;
} s_prog;

static void progress_draw_cancel(bool pressed)
{
    ui_widget_t b = {.kind = UI_BUTTON, .r = s_prog.cancel, .text = "Cancel"};
    ui_widget_draw(NULL, &b, pressed);
}

bool ui_progress_open(const char *title, const char *message)
{
    if (s_prog.open) {
        ui_progress_close();
    }
    int h = ALERT_TITLE_H + 6 + 14 + 4 + 12 + 8 + ALERT_BTN_H + 8;
    ui_rect_t r = {ALERT_MARGIN, (int16_t)(ui_app_height() - ALERT_MARGIN - h),
                   (int16_t)(ui_fb_width() - 2 * ALERT_MARGIN), (int16_t)h};
    s_prog.open = true;
    s_prog.cancelled = s_prog.cancel_down = false;
    s_prog.r = r;
    s_prog.msg = ui_rect(r.x + 8, r.y + ALERT_TITLE_H + 6, r.w - 16, 14);
    s_prog.bar = ui_rect(r.x + 8, s_prog.msg.y + 18, r.w - 16, 12);
    s_prog.cancel = ui_rect(r.x + (r.w - 56) / 2, r.y + r.h - 8 - ALERT_BTN_H, 56, ALERT_BTN_H);
    s_prog.range = (ui_range_t){0, 0, 100, 1};
    s_prog.saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), title ? title : "",
                          ui_role(UI_ROLE_TITLE_TEXT));
    progress_draw_cancel(false);
    return ui_progress_set(0, message);
}

bool ui_progress_event(const evt_t *e)
{
    if (!s_prog.open ||
        (e->type != EVT_PEN_DOWN && e->type != EVT_PEN_MOVE && e->type != EVT_PEN_UP)) {
        return false;
    }
    bool on = ui_rect_contains(&s_prog.cancel, e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_DOWN) {
        s_prog.cancel_down = on;
        progress_draw_cancel(on);
    } else if (e->type == EVT_PEN_UP && s_prog.cancel_down) {
        s_prog.cancel_down = false;
        progress_draw_cancel(false);
        s_prog.cancelled = s_prog.cancelled || on;
    }
    return true;
}

void ui_progress_draw(int percent, const char *message)
{
    if (!s_prog.open) {
        return;
    }
    if (message) {
        ui_fb_fill_rect(s_prog.msg.x, s_prog.msg.y, s_prog.msg.w, s_prog.msg.h,
                        ui_role(UI_ROLE_FORM_BG));
        ui_text_draw_trunc(&ui_font_std, s_prog.msg.x,
                           ui_text_center_y(&ui_font_std, s_prog.msg.y, s_prog.msg.h), message,
                           s_prog.msg.w, ui_role(UI_ROLE_TEXT));
    }
    s_prog.range.value = (int16_t)(percent < 0 ? 0 : percent > 100 ? 100 : percent);
    ui_widget_t bar = {.kind = UI_PROGRESS, .r = s_prog.bar, .data = &s_prog.range};
    ui_widget_draw(NULL, &bar, false);
}

bool ui_progress_cancelled(void)
{
    return !s_prog.open || s_prog.cancelled;
}

bool ui_progress_set(int percent, const char *message)
{
    if (!s_prog.open) {
        return false;
    }
    ui_progress_draw(percent, message);
    /* The app is busy: look at what is waiting without blocking, for a tap on Cancel. */
    evt_t e;
    for (;;) {
        ui_fb_flush();
        evt_get(&e, 0);
        if (e.type == EVT_NIL) {
            break;
        }
        if (e.type == EVT_APP_STOP) {
            evt_post(&e); /* leave it for the app loop */
            s_prog.cancelled = true;
            break;
        }
        if (os_sys_handle(&e)) {
            continue;
        }
        ui_progress_event(&e);
    }
    os_activity(); /* a long job keeps the device on */
    return !s_prog.cancelled;
}

void ui_progress_close(void)
{
    if (!s_prog.open) {
        return;
    }
    s_prog.open = false;
    close_saved(s_prog.saved);
}

/* ---- The find bar ------------------------------------------------------------------------ */

enum { FIND_FIELD = 1, FIND_PREV, FIND_NEXT, FIND_DONE };

#define FIND_BAR_H 24

static char s_find_text[64]; /* what was looked for last, offered again */

static void find_count(ui_rect_t r, int idx, int count, bool any)
{
    char s[24] = "";
    if (any) {
        if (count == 0) {
            snprintf(s, sizeof(s), "None");
        } else {
            snprintf(s, sizeof(s), "%d of %d", idx, count);
        }
    }
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_small, r, s, ui_role(UI_ROLE_TEXT));
}

int ui_find_bar(ui_form_t *f, uint16_t id)
{
    ui_widget_t *target = ui_form_get(f, id);
    if (!target || (target->kind != UI_RICH && target->kind != UI_FIELD)) {
        return -1;
    }
    int W = ui_fb_width(), y = ui_app_height() - FIND_BAR_H;
    ui_rect_t above = ui_rect(0, 0, W, y); /* where the target may draw meanwhile */
    bool saved = ui_fb_save_rows(y, y + FIND_BAR_H);
    ui_fb_fill_rect(0, y, W, FIND_BAR_H, ui_role(UI_ROLE_FORM_BG));
    ui_fb_hline(0, y, W, ui_role(UI_ROLE_FRAME));
    char buf[sizeof(s_find_text)];
    snprintf(buf, sizeof(buf), "%s", s_find_text);
    ui_field_t field = {.buf = buf, .cap = sizeof(buf), .editable = true};
    field.len = (uint16_t)strlen(buf);
    field.cursor = field.len;
    field.sel_start = 0;
    field.sel_end = field.len; /* typing replaces what was looked for before */
    int fy = y + 4, bw = 18;
    int done_w = ui_text_width(&ui_font_small, "Done") + 12;
    int done_x = W - 3 - done_w, next_x = done_x - 4 - bw, prev_x = next_x - 2 - bw;
    ui_rect_t count_r = ui_rect(prev_x - 44, fy + 2, 42, 12);
    ui_widget_t w[] = {
        {.id = FIND_FIELD,
         .kind = UI_FIELD,
         .r = ui_rect(3, fy, count_r.x - 5, 17),
         .data = &field,
         .style = UI_S_FIELD_SEARCH},
        {.id = FIND_PREV, .kind = UI_REPEAT, .r = ui_rect(prev_x, fy, bw, 17), .text = "",
         .style = UI_S_REPEAT_UP},
        {.id = FIND_NEXT, .kind = UI_REPEAT, .r = ui_rect(next_x, fy, bw, 17), .text = "",
         .style = UI_S_REPEAT_DOWN},
        {.id = FIND_DONE, .kind = UI_BUTTON, .r = ui_rect(done_x, fy + 1, done_w, 15),
         .text = "Done", .style = UI_S_BUTTON_SMALL},
    };
    ui_form_t bar = {.widgets = w, .count = 4, .track = -1};
    for (int i = 0; i < 4; i++) {
        ui_widget_draw(&bar, &w[i], false);
    }
    ui_form_set_focus(&bar, FIND_FIELD);

    int idx = 0, count = 0;
    ui_rect_t old = ui_fb_get_clip();
    if (buf[0]) { /* the last search, at once */
        ui_fb_set_clip(&above);
        idx = ui_form_find(f, id, buf, 0, &count);
        ui_fb_set_clip(&old);
    }
    find_count(count_r, idx, count, buf[0] != '\0');
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        int dir = 2; /* 2: nothing to find */
        if (e.type == EVT_PEN_DOWN && e.pen.y < y) {
            break; /* a tap on the page closes the bar */
        }
        if (e.type == EVT_CHAR && e.key.code == '\n') {
            dir = 1;
        } else if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN)) {
            dir = e.key.code == KEY_UP ? -1 : 1;
        } else if (ui_form_handle(&bar, &e)) { /* typing: EVT_FLD_CHANGED follows */
            continue;
        } else if (e.type == EVT_CTL_REPEAT && (e.ctl.id == FIND_PREV || e.ctl.id == FIND_NEXT)) {
            dir = e.ctl.id == FIND_PREV ? -1 : 1;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == FIND_DONE) {
            break;
        } else if (e.type == EVT_FLD_CHANGED) {
            dir = 0; /* typed into, or cleared */
        }
        if (dir == 2) {
            continue;
        }
        ui_fb_set_clip(&above);
        idx = ui_form_find(f, id, buf, dir, &count);
        ui_fb_set_clip(&old);
        find_count(count_r, idx, count, buf[0] != '\0');
    }
    snprintf(s_find_text, sizeof(s_find_text), "%s", buf);
    ui_form_closed(&bar);
    close_saved(saved);
    if (target->kind == UI_RICH) { /* the highlight goes with the bar */
        ui_rich_t *rt = target->data;
        rt->hl_start = rt->hl_end = 0;
    }
    ui_widget_draw(f, target, false);
    return idx;
}

/* ---- The symbol picker ------------------------------------------------------------------ */

static const char k_symbols[] = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
#define SYM_COLS 8
#define SYM_H    22

static void sym_cell(ui_rect_t g, int i, bool lit)
{
    int cw = g.w / SYM_COLS;
    ui_rect_t c = ui_rect(g.x + (i % SYM_COLS) * cw, g.y + (i / SYM_COLS) * SYM_H, cw, SYM_H);
    ui_fb_fill_rect(c.x + 1, c.y + 1, c.w - 1, c.h - 1,
                    ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    char s[2] = {k_symbols[i], 0};
    ui_draw_text_centered(&ui_font_large, c, s,
                          ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
}

static int sym_at(ui_rect_t g, int x, int y)
{
    int n = (int)sizeof(k_symbols) - 1, cw = g.w / SYM_COLS;
    if (x < g.x || y < g.y || x >= g.x + cw * SYM_COLS) {
        return -1;
    }
    int i = (y - g.y) / SYM_H * SYM_COLS + (x - g.x) / cw;
    return (y - g.y) / SYM_H < (n + SYM_COLS - 1) / SYM_COLS && i < n ? i : -1;
}

int ui_pick_symbol(void)
{
    int n = (int)sizeof(k_symbols) - 1, rows = (n + SYM_COLS - 1) / SYM_COLS;
    int h = ALERT_TITLE_H + 6 + rows * SYM_H + 1 + 8 + ALERT_BTN_H + 8;
    ui_rect_t r = {ALERT_MARGIN, (int16_t)(ui_app_height() - ALERT_MARGIN - h),
                   (int16_t)(ui_fb_width() - 2 * ALERT_MARGIN), (int16_t)h};
    bool saved = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + ALERT_TITLE_H, r.w - 4, r.h - ALERT_TITLE_H - 2,
                    ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, ALERT_TITLE_H), "Symbols",
                          ui_role(UI_ROLE_TITLE_TEXT));
    int gw = (r.w - 16) / SYM_COLS * SYM_COLS;
    ui_rect_t g = ui_rect(r.x + (r.w - gw) / 2, r.y + ALERT_TITLE_H + 6, gw, rows * SYM_H);
    for (int i = 0; i <= SYM_COLS; i++) { /* the grid's lines */
        ui_fb_fill_rect(g.x + i * (gw / SYM_COLS), g.y, 1, rows * SYM_H + 1,
                        ui_role(UI_ROLE_FRAME));
    }
    for (int i = 0; i <= rows; i++) {
        ui_fb_hline(g.x, g.y + i * SYM_H, gw + 1, ui_role(UI_ROLE_FRAME));
    }
    for (int i = 0; i < n; i++) {
        sym_cell(g, i, false);
    }
    int by = r.y + r.h - 8 - ALERT_BTN_H;
    ui_widget_t cancel = {.id = 1, .kind = UI_BUTTON, .r = ui_rect(r.x + 8, by, 56, ALERT_BTN_H),
                          .text = "Cancel"};
    ui_form_t f = {.widgets = &cancel, .count = 1, .track = -1};
    ui_widget_draw(&f, &cancel, false);
    int result = 0, held = -1, key = -1; /* key: the one the arrows are on */
    static const ui_soft_t k_sym = {"", "Select", "Cancel"};
    const ui_soft_t *soft = ui_soft();
    ui_soft_set(&k_sym);
    if (hal_keypad() == HAL_KEYPAD_PHONE) {
        sym_cell(g, key = 0, true);
    }
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_KEY_DOWN && e.key.code >= KEY_UP && e.key.code <= KEY_RIGHT) {
            int k = e.key.code, d = k == KEY_UP ? -SYM_COLS : k == KEY_DOWN ? SYM_COLS : k == KEY_LEFT ? -1 : 1;
            int to = key < 0 ? 0 : key + d;
            if (to >= 0 && to < n) {
                if (key >= 0) {
                    sym_cell(g, key, false);
                }
                sym_cell(g, key = to, true);
            }
            continue;
        }
        if (e.type == EVT_CHAR && e.key.code == '\n' && key >= 0) {
            result = (unsigned char)k_symbols[key];
            break;
        }
        if (e.type == EVT_PEN_DOWN || (e.type == EVT_PEN_MOVE && held != -2)) {
            int i = sym_at(g, e.pen.x, e.pen.y);
            if (e.type == EVT_PEN_DOWN && i < 0) {
                held = -2; /* not on the grid: the button may want it */
            } else if (i != held) {
                if (held >= 0) {
                    sym_cell(g, held, false);
                }
                held = i;
                if (held >= 0) {
                    sym_cell(g, held, true);
                }
                continue;
            } else {
                continue;
            }
        }
        if (e.type == EVT_PEN_UP && held >= 0) {
            result = (unsigned char)k_symbols[held];
            break;
        }
        if (e.type == EVT_PEN_UP) {
            held = -1;
        }
        if (e.type == EVT_CHAR && e.key.code >= 0x21 && e.key.code < 0x7F &&
            strchr(k_symbols, (int)e.key.code)) {
            result = (int)e.key.code; /* a keyboard may type one too */
            break;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT) {
            break; /* Cancel */
        }
    }
    ui_soft_set(soft);
    ui_form_closed(&f);
    close_saved(saved);
    return result;
}

void ui_modal_wait_up(const evt_t *down, evt_t *up)
{
    evt_t e;
    *up = (evt_t){.type = EVT_PEN_UP};
    up->pen = down->pen;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_PEN_UP) {
            *up = e;
            break;
        }
    }
}

void ui_modal_pass_tap(const evt_t *down)
{
    evt_t up;
    ui_modal_wait_up(down, &up);
    evt_post(down);
    evt_post(&up);
}
