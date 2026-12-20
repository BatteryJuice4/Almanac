/*
 * ir — IR Remote: learns the buttons of a TV-style remote and sends them back.
 *
 * Main screen: the chosen remote's buttons in a 3-column grid (tap = send); the popup in
 * the title row picks the remote or makes a new one. Learn opens the learn screen: the
 * receiver is powered while it is open, each code it hears is shown (as NEC if it is
 * one), and Save stores it under the typed name. Remotes are JSON files on the card
 * (ir_db.h); the last remote used is remembered in the settings.
 */
#include "apps/ir/ir.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/ir/ir_code.h"
#include "apps/ir/ir_db.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

#define TAG "ir"

#define COLS   3
#define BTN_W  72
#define BTN_H  20
#define BTN_X0 6
#define BTN_DX 78
#define BTN_Y0 22
#define BTN_DY 23

enum {
    ID_REMOTE = 1,
    ID_LEARN,
    ID_NEW,
    ID_STATUS,
    ID_BTN0, /* ID_BTN0 + i: grid buttons */
};

enum { CMD_NEW_REMOTE = 1, CMD_DELETE_REMOTE, CMD_LEARN, CMD_DELETE_BUTTON };

/* ---- State ----------------------------------------------------------------------------- */

static char s_names[IR_REMOTES_MAX][IR_NAME_MAX + 1];
static const char *s_items[IR_REMOTES_MAX + 1];
static int s_nremotes;
static int s_cur = -1; /* index into s_names */
static ir_remote_t s_remote;
static bool s_remote_ok; /* s_remote holds s_names[s_cur] */
static hal_ir_code_t s_code;
static char s_status[48];
static bool s_learning; /* learn screen open */

/* ---- Main form ------------------------------------------------------------------------- */

static ui_list_t s_remote_list;
static ui_widget_t s_w[4 + IR_BUTTONS_MAX];

static const ui_menu_item_t s_remote_items[] = {
    {CMD_NEW_REMOTE, "New Remote...", 'N'},
    {CMD_DELETE_REMOTE, "Delete Remote...", 0},
};
static const ui_menu_item_t s_button_items[] = {
    {CMD_LEARN, "Learn Button...", 'L'},
    {CMD_DELETE_BUTTON, "Delete Button...", 'D'},
};
static const ui_menu_t s_menus[] = {{"Remote", s_remote_items, 2}, {"Button", s_button_items, 2}};
static const ui_menubar_t s_menubar = {s_menus, 2};

static void main_draw_extra(ui_form_t *f);
static ui_form_t s_form = {.title = "IR Remote",
                           .widgets = s_w,
                           .count = 4 + IR_BUTTONS_MAX,
                           .menu = &s_menubar,
                           .draw = main_draw_extra};

static void build_widgets(void)
{
    s_w[0] = (ui_widget_t){ID_REMOTE, UI_POPUP, 0, {128, 0, 110, 16}, "", NULL, 0, &s_remote_list, UI_A_RIGHT};
    s_w[1] = (ui_widget_t){ID_LEARN, UI_BUTTON, 0, {6, 216, 50, 16}, "Learn", NULL, 0, NULL, UI_A_BOTTOM};
    s_w[2] = (ui_widget_t){ID_NEW, UI_BUTTON, 0, {6, 216, 90, 16}, "New Remote", NULL, 0, NULL, UI_A_BOTTOM};
    s_w[3] = (ui_widget_t){ID_STATUS, UI_LABEL, UI_F_RIGHT, {100, 218, 134, 14},
                           s_status,  NULL,     0,          NULL, UI_A_BOTTOM};
    for (int i = 0; i < IR_BUTTONS_MAX; i++) {
        int x = BTN_X0 + (i % COLS) * BTN_DX, y = BTN_Y0 + (i / COLS) * BTN_DY;
        s_w[4 + i] = (ui_widget_t){(uint16_t)(ID_BTN0 + i),
                                   UI_BUTTON,
                                   UI_F_HIDDEN,
                                   {(int16_t)x, (int16_t)y, BTN_W, BTN_H},
                                   "",
                                   NULL,
                                   0,
                                   NULL};
    }
}

/* Hint text under an empty grid. */
static void main_draw_extra(ui_form_t *f)
{
    (void)f;
    const char *hint = NULL;
    if (s_nremotes == 0) {
        hint = "No remotes yet. Tap New Remote, give it a name (like TV), then teach it the "
               "buttons of your remote with Learn.";
    } else if (s_remote_ok && s_remote.count == 0) {
        hint = "This remote has no buttons yet. Tap Learn, then point your remote at the top "
               "of the device and press a button.";
    } else if (!s_remote_ok) {
        hint = "This remote's file could not be read.";
    }
    if (!hint) {
        return;
    }
    int y = 40;
    const ui_font_t *font = &ui_font_std;
    const char *p = tr(hint);
    while (*p) {
        int n = ui_text_fit(font, p, ui_app_width() - 20);
        if (p[n] != '\0') { /* break at a space */
            int k = n;
            while (k > 0 && p[k] != ' ') {
                k--;
            }
            if (k > 0) {
                n = k;
            }
        }
        ui_text_draw_n(font, 10, y, p, n, ui_role(UI_ROLE_TEXT));
        y += font->line_height;
        p += n;
        while (*p == ' ') {
            p++;
        }
    }
}

static void set_status(const char *fmt, const char *arg)
{
    snprintf(s_status, sizeof(s_status), fmt, arg);
}

static void sync_widgets(void)
{
    bool have = s_nremotes > 0;
    ui_form_show(&s_form, ID_REMOTE, have);
    ui_form_show(&s_form, ID_LEARN, have && s_remote_ok);
    ui_form_show(&s_form, ID_NEW, !have);
    s_w[0].text = have && s_cur >= 0 ? s_names[s_cur] : "";
    /* Right-aligned in the title row, like a category picker. */
    int w = ui_text_width(&ui_font_std, s_w[0].text) + 16;
    s_w[0].r.x = (int16_t)(ui_app_width() - 2 - w);
    s_w[0].r.w = (int16_t)w;
    for (int i = 0; i < IR_BUTTONS_MAX; i++) {
        bool shown = have && s_remote_ok && i < s_remote.count;
        s_w[4 + i].text = shown ? s_remote.buttons[i].label : "";
        s_w[4 + i].flags = shown ? 0 : UI_F_HIDDEN;
    }
}

static void load_current(void)
{
    s_remote_ok = false;
    if (s_cur >= 0 && s_cur < s_nremotes) {
        s_remote_ok = ir_db_load(s_names[s_cur], &s_remote) == 0;
        cfg_set_str("ir.remote", s_names[s_cur]);
    }
}

/* Re-reads the list of remotes and selects `want` (or the remembered one, or the first). */
static void reload(const char *want)
{
    int n = ir_db_list(s_names, IR_REMOTES_MAX);
    s_nremotes = n < 0 ? 0 : n;
    for (int i = 0; i < s_nremotes; i++) {
        s_items[i] = s_names[i];
    }
    s_items[s_nremotes] = "New Remote...";
    s_remote_list = (ui_list_t){.items = s_items, .count = (int16_t)(s_nremotes + 1), .sel = -1};
    if (!want) {
        want = cfg_get_str("ir.remote", "");
    }
    s_cur = s_nremotes ? 0 : -1;
    for (int i = 0; i < s_nremotes; i++) {
        if (!strcmp(s_names[i], want)) {
            s_cur = i;
        }
    }
    s_remote_list.sel = (int16_t)s_cur;
    load_current();
    sync_widgets();
}

static void redraw(void)
{
    ui_form_draw(&s_form);
}

/* ---- Small modal dialogs --------------------------------------------------------------- */

enum { ID_D_LABEL = 1, ID_D_FIELD, ID_D_OK, ID_D_CANCEL, ID_D_LIST };

static char s_dlg_buf[IR_LABEL_MAX + IR_NAME_MAX + 2];
static ui_field_t s_dlg_field = {.buf = s_dlg_buf, .cap = sizeof(s_dlg_buf), .editable = true};
static ui_list_t s_dlg_list;

static ui_widget_t s_name_w[] = {
    {ID_D_LABEL, UI_LABEL, 0, {6, 30, 50, 14}, "Name:", NULL, 0, NULL},
    {ID_D_FIELD, UI_FIELD, 0, {56, 30, 176, 14}, NULL, NULL, 0, &s_dlg_field, UI_A_WIDE},
    {ID_D_OK, UI_BUTTON, 0, {6, 216, 50, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_D_CANCEL, UI_BUTTON, 0, {64, 216, 60, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_name_form = {.widgets = s_name_w, .count = 4};

static ui_widget_t s_pick_w[] = {
    {ID_D_LIST, UI_LIST, 0, {6, 24, 228, 182}, NULL, NULL, 0, &s_dlg_list, UI_A_WIDE | UI_A_TALL},
    {ID_D_OK, UI_BUTTON, 0, {6, 216, 60, 16}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_D_CANCEL, UI_BUTTON, 0, {74, 216, 60, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_pick_form = {.widgets = s_pick_w, .count = 3};

/* Runs a dialog form until OK or Cancel. True for OK. */
static bool run_dialog(ui_form_t *f)
{
    f->track = -1;
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    ui_form_draw(f);
    evt_t e;
    bool ok = false, done = false;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(f);
            continue;
        }
        if (e.type == EVT_CHAR && e.key.code == '\n') {
            ok = done = true;
            continue;
        }
        if (ui_form_handle(f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT) {
            ok = e.ctl.id == ID_D_OK;
            done = ok || e.ctl.id == ID_D_CANCEL;
        }
    }
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    return ok;
}

static void new_remote(void)
{
    s_name_form.title = "New Remote";
    s_name_form.focus = ID_D_FIELD;
    /* Emptied without drawing (ui_field_set_text() would draw it on the screen below
     * before run_dialog() saves it). */
    s_dlg_buf[0] = '\0';
    s_dlg_field.len = s_dlg_field.cursor = s_dlg_field.top = 0;
    while (run_dialog(&s_name_form)) {
        const char *name = s_dlg_buf;
        int rc = ir_db_valid_name(name) ? ir_db_create(name) : HAL_FS_EINVAL;
        if (rc == 0) {
            reload(name);
            set_status("New remote %s", name);
            redraw();
            return;
        }
        ui_alert(UI_ALERT_ERROR, "New Remote",
                 rc == HAL_FS_EEXIST   ? "There is already a remote with that name."
                 : rc == HAL_FS_EINVAL ? "Use up to 15 letters, digits, spaces, - or _."
                                       : "The remote could not be saved on the memory card.",
                 "OK");
    }
}

static void delete_remote(void)
{
    if (s_cur < 0) {
        return;
    }
    char msg[80];
    snprintf(msg, sizeof(msg), "Delete the remote %s and all its buttons?", s_names[s_cur]);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Remote", msg, "Delete|Cancel") != 0) {
        return;
    }
    char name[IR_NAME_MAX + 1];
    snprintf(name, sizeof(name), "%s", s_names[s_cur]);
    if (ir_db_delete(name) < 0) {
        ui_alert(UI_ALERT_ERROR, "Delete Remote", "The remote could not be deleted.", "OK");
        return;
    }
    cfg_set_str("ir.remote", "");
    reload(NULL);
    set_status("Deleted %s", name);
    redraw();
}

static void delete_button(void)
{
    if (!s_remote_ok || s_remote.count == 0) {
        ui_alert(UI_ALERT_INFO, "Delete Button", "This remote has no buttons.", "OK");
        return;
    }
    static const char *items[IR_BUTTONS_MAX];
    for (int i = 0; i < s_remote.count; i++) {
        items[i] = s_remote.buttons[i].label;
    }
    s_dlg_list = (ui_list_t){.items = items, .count = (int16_t)s_remote.count, .sel = 0};
    s_pick_form.title = "Delete Button";
    if (!run_dialog(&s_pick_form) || s_dlg_list.sel < 0) {
        return;
    }
    char label[IR_LABEL_MAX + 1];
    snprintf(label, sizeof(label), "%s", s_remote.buttons[s_dlg_list.sel].label);
    if (ir_db_remove_button(s_names[s_cur], s_dlg_list.sel) < 0) {
        ui_alert(UI_ALERT_ERROR, "Delete Button", "The remote could not be saved.", "OK");
    } else {
        set_status("Deleted %s", label);
    }
    load_current();
    sync_widgets();
    redraw();
}

/* ---- Sending --------------------------------------------------------------------------- */

static void send_button(int i)
{
    if (i >= s_remote.count || hal_ir_busy()) {
        return;
    }
    if (ir_db_code(s_names[s_cur], i, &s_code) != 0 || !hal_ir_send(&s_code)) {
        set_status("Could not send %s", s_remote.buttons[i].label);
    } else {
        set_status("Sent %s", s_remote.buttons[i].label);
    }
    ui_form_draw_widget(&s_form, ID_STATUS);
}

/* ---- Learn screen ---------------------------------------------------------------------- */

enum { ID_L_LABEL = 1, ID_L_NAME, ID_L_ART, ID_L_SAVE, ID_L_TEST, ID_L_CANCEL };

static char s_label[IR_LABEL_MAX + 1];
static ui_field_t s_label_field = {.buf = s_label, .cap = sizeof(s_label), .editable = true};
static hal_ir_code_t s_learned;
static bool s_have; /* s_learned holds a code */
static uint32_t s_nec;
static bool s_is_nec;

static void learn_art(ui_widget_t *w);
static ui_gadget_t s_learn_art = {learn_art, NULL};

static ui_widget_t s_lw[] = {
    {ID_L_LABEL, UI_LABEL, 0, {6, 24, 50, 14}, "Button:", NULL, 0, NULL},
    {ID_L_NAME, UI_FIELD, 0, {56, 24, 120, 14}, NULL, NULL, 0, &s_label_field},
    {ID_L_ART, UI_GADGET, 0, {0, 42, 240, 168}, NULL, NULL, 0, &s_learn_art, UI_A_WIDE | UI_A_TALL},
    {ID_L_SAVE, UI_BUTTON, UI_F_DISABLED, {6, 216, 50, 16}, "Save", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_L_TEST, UI_BUTTON, UI_F_DISABLED, {62, 216, 50, 16}, "Test", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_L_CANCEL, UI_BUTTON, 0, {118, 216, 56, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_learn_form = {.title = "Learn Button", .widgets = s_lw, .count = 6};

/* A remote pointing at the device, then what was heard. */
static void learn_art(ui_widget_t *w)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), ink = ui_role(UI_ROLE_TEXT);
    ui_color_t accent = ui_role(UI_ROLE_ACCENT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    int y0 = w->r.y + 8;

    /* Remote: a tall rounded body with a few buttons, tip pointing right. */
    ui_draw_round_rect(ui_rect(40, y0 + 4, 26, 64), 4, ink);
    ui_fill_circle(53, y0 + 14, 3, accent);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 2; c++) {
            ui_fb_fill_rect(46 + c * 10, y0 + 26 + r * 10, 5, 5, ink);
        }
    }
    /* Beam: three arcs spreading from the remote's tip toward the device. */
    ui_color_t beam = s_have ? accent : ink;
    int cx = 58, cy = y0 + 14;
    for (int k = 0; k < 3; k++) {
        int rad = 22 + k * 16;
        for (int dy = -rad * 6 / 10; dy <= rad * 6 / 10; dy++) {
            int dx = 0;
            while ((dx + 1) * (dx + 1) + dy * dy <= rad * rad) {
                dx++;
            }
            ui_fb_fill_rect(cx + dx, cy + dy, 2, 1, beam);
        }
    }
    /* Device */
    ui_draw_round_rect(ui_rect(140, y0, 40, 70), 4, ink);
    ui_fb_rect(146, y0 + 8, 28, 28, ink);
    ui_fill_circle(160, y0 + 3, 1, accent); /* receiver window on top */
    for (int i = 0; i < 4; i++) {
        ui_fill_circle(148 + i * 8, y0 + 56, 2, ink);
    }

    int y = y0 + 84;
    const ui_font_t *f = &ui_font_std;
    if (!s_have) {
        ui_text_draw(&ui_font_bold, 10, y, "Waiting for a button...", ink);
        ui_text_draw(f, 10, y + 18, "Point your remote at the top of the", ink);
        ui_text_draw(f, 10, y + 18 + f->line_height, "device, a hand's width away, and", ink);
        ui_text_draw(f, 10, y + 18 + 2 * f->line_height, "press the button once.", ink);
        return;
    }
    char line[48];
    ui_text_draw(&ui_font_bold, 10, y, "Got it.", ink);
    if (s_is_nec) {
        snprintf(line, sizeof(line), "NEC code 0x%08lX", (unsigned long)s_nec);
    } else {
        snprintf(line, sizeof(line), "%u timings (not NEC)", s_learned.count);
    }
    ui_text_draw(f, 10, y + 18, line, ink);
    ui_text_draw(f, 10, y + 18 + f->line_height, "Name it and tap Save, or press", ink);
    ui_text_draw(f, 10, y + 18 + 2 * f->line_height, "the button again to re-learn.", ink);
}

static void learn_open(void)
{
    if (!s_remote_ok) {
        return;
    }
    if (s_remote.count >= IR_BUTTONS_MAX) {
        ui_alert(UI_ALERT_INFO, "Learn Button",
                 "This remote is full. Delete a button first, or make a new remote.", "OK");
        return;
    }
    s_have = false;
    char label[24];
    snprintf(label, sizeof(label), "Button %d", s_remote.count + 1); /* fits: count < 24 */
    ui_field_set_text(&s_learn_form, ID_L_NAME, label);
    s_learn_form.focus = ID_L_NAME;
    s_learn_form.track = -1;
    s_lw[3].flags = UI_F_DISABLED;
    s_lw[4].flags = UI_F_DISABLED;
    s_learning = true;
    hal_ir_learn(true);
    ui_form_draw(&s_learn_form);
}

static void learn_close(void)
{
    hal_ir_learn(false);
    s_learning = false;
    sync_widgets();
    redraw();
}

static void learn_heard(void)
{
    if (hal_ir_learned(&s_learned) == 0 || ir_code_clean(&s_learned) < 5) {
        return; /* noise */
    }
    s_have = true;
    s_is_nec = ir_nec_decode(&s_learned, &s_nec);
    s_lw[3].flags = 0;
    s_lw[4].flags = 0;
    ui_form_draw(&s_learn_form);
}

static void learn_save(void)
{
    if (!s_have) {
        return;
    }
    if (!s_label[0]) {
        ui_alert(UI_ALERT_INFO, "Learn Button", "Give the button a name.", "OK");
        return;
    }
    for (int i = 0; i < s_remote.count; i++) {
        if (!strcmp(s_remote.buttons[i].label, s_label)) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Replace the button %s?", s_label);
            if (ui_alert(UI_ALERT_CONFIRM, "Learn Button", msg, "Replace|Cancel") != 0) {
                return;
            }
            break;
        }
    }
    int rc = ir_db_put(s_names[s_cur], s_label, &s_learned);
    if (rc < 0) {
        ui_alert(UI_ALERT_ERROR, "Learn Button",
                 rc == IR_E_FULL ? "This remote is full." : "The remote could not be saved.", "OK");
        return;
    }
    set_status("Learned %s", s_label);
    load_current();
    learn_close();
}

static void learn_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_learn_form);
        return;
    }
    if (e->type == EVT_IR) {
        learn_heard();
        return;
    }
    if (e->type == EVT_CHAR && e->key.code == '\n') {
        learn_save();
        return;
    }
    if (ui_form_handle(&s_learn_form, e)) {
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    if (e->ctl.id == ID_L_SAVE) {
        learn_save();
    } else if (e->ctl.id == ID_L_TEST && s_have) {
        hal_ir_learn(false); /* do not hear ourselves */
        hal_ir_send(&s_learned);
        hal_ir_learn(true);
    } else if (e->ctl.id == ID_L_CANCEL) {
        learn_close();
    }
}

/* ---- App ------------------------------------------------------------------------------- */

static void ir_start(void)
{
    build_widgets();
    s_status[0] = '\0';
    s_learning = false;
    s_form.track = -1;
    reload(NULL);
    redraw();
}

static void ir_handle(const evt_t *e)
{
    if (s_learning) {
        learn_handle(e);
        return;
    }
    if (e->type == EVT_REDRAW) {
        redraw();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_CTL_SELECT:
        if (e->ctl.id >= ID_BTN0 && e->ctl.id < ID_BTN0 + IR_BUTTONS_MAX) {
            send_button(e->ctl.id - ID_BTN0);
        } else if (e->ctl.id == ID_LEARN) {
            learn_open();
        } else if (e->ctl.id == ID_NEW) {
            new_remote();
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.value == s_nremotes) {
            new_remote(); /* "New Remote..." */
        } else if (e->ctl.value >= 0 && e->ctl.value != s_cur) {
            s_cur = e->ctl.value;
            s_status[0] = '\0';
            load_current();
            sync_widgets();
            redraw();
        }
        s_remote_list.sel = (int16_t)s_cur;
        break;
    case EVT_MENU:
        if (e->ctl.id == CMD_NEW_REMOTE) {
            new_remote();
        } else if (e->ctl.id == CMD_DELETE_REMOTE) {
            delete_remote();
        } else if (e->ctl.id == CMD_LEARN) {
            if (s_nremotes == 0) {
                new_remote();
            } else {
                learn_open();
            }
        } else if (e->ctl.id == CMD_DELETE_BUTTON) {
            delete_button();
        }
        break;
    default:
        break;
    }
}

static void ir_stop(void)
{
    hal_ir_learn(false);
    s_learning = false;
}

const os_app_t ir_app = {
    .name = "ir",
    .title = "IR Remote",
    .start = ir_start,
    .handle = ir_handle,
    .stop = ir_stop,
    .draw_icon = icon_ir,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_UTILITIES,
};
