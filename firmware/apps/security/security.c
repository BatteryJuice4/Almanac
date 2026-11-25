/*
 * security — the password and how private records are shown (os/priv.h).
 *
 * Password: set one (typed twice), or after typing the current one, change or remove it.
 * Private records: Show / Mask / Hide. Showing more than before asks for the password.
 */
#include "apps/security/security.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "os/priv.h"
#include "ui/form.h"
#include "pda.h"

enum { ID_PW_L = 1, ID_PW, ID_PW_HINT, ID_REC_L, ID_SHOW, ID_MASK, ID_HIDE, ID_REC_HINT };

static ui_widget_t s_w[] = {
    {ID_PW_L, UI_LABEL, UI_F_RIGHT, {4, 30, 80, 18}, "Password:", &ui_font_bold, 0, NULL},
    {ID_PW, UI_BUTTON, 0, {90, 30, 100, 18}, "", NULL, 0, NULL},
    {ID_PW_HINT, UI_LABEL, 0, {90, 52, 146, 11}, "", &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_REC_L, UI_LABEL, UI_F_RIGHT, {4, 80, 80, 18}, "Private:", &ui_font_bold, 0, NULL},
    {ID_SHOW, UI_PUSH, 0, {90, 80, 48, 18}, "Show", NULL, 1, NULL},
    {ID_MASK, UI_PUSH, 0, {137, 80, 48, 18}, "Mask", NULL, 1, NULL},
    {ID_HIDE, UI_PUSH, 0, {184, 80, 48, 18}, "Hide", NULL, 1, NULL},
    {ID_REC_HINT, UI_LABEL, 0, {90, 102, 146, 11}, "", &ui_font_small, 0, NULL, UI_A_WIDE},
};

static ui_form_t s_form = {
    .title = "Security",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
};

static void sync(void)
{
    bool pw = priv_has_password();
    s_w[1].text = pw ? "-Assigned-" : "-Unassigned-";
    s_w[2].text = pw ? "Tap to change or remove it." : "Protects private records.";
    int m = priv_mode();
    s_w[4].flags = m == PRIV_SHOW ? UI_F_ON : 0;
    s_w[5].flags = m == PRIV_MASK ? UI_F_ON : 0;
    s_w[6].flags = m == PRIV_HIDE ? UI_F_ON : 0;
    s_w[7].text = m == PRIV_SHOW   ? "Private records are listed."
                  : m == PRIV_MASK ? "Shown as grey bars."
                                   : "Left out of lists and Find.";
}

static void draw_note(ui_form_t *f)
{
    (void)f;
    static const char *const lines[] = {
        "Mark a record private in its edit screen.",
        "Records are hidden on this device only:",
        "anyone with the memory card can read them.",
    };
    for (int i = 0; i < 3; i++) {
        ui_text_draw(&ui_font_small, 8, 160 + i * 13, lines[i], ui_role(UI_ROLE_TEXT));
    }
}

/* Asks for a new password twice. True if one was set. */
static bool new_password(void)
{
    char a[PRIV_PASSWORD_MAX] = "", b[PRIV_PASSWORD_MAX] = "";
    if (!ui_prompt_secret("New Password", "Password:", a, sizeof(a)) || !a[0]) {
        return false;
    }
    bool ok = ui_prompt_secret("New Password", "Again:", b, sizeof(b));
    if (ok && strcmp(a, b) != 0) {
        ui_alert(UI_ALERT_ERROR, "Password", "The two passwords were not the same.", "OK");
        ok = false;
    } else if (ok) {
        priv_set_password(a);
    }
    memset(a, 0, sizeof(a));
    memset(b, 0, sizeof(b));
    return ok;
}

static void password_tapped(void)
{
    if (!priv_has_password()) {
        new_password();
    } else if (priv_unlock()) {
        int c = ui_alert(UI_ALERT_CONFIRM, "Password",
                         "Change the password, or remove it? Without one, private records "
                         "are shown.",
                         "Change|Remove|Cancel");
        if (c == 0) {
            new_password();
        } else if (c == 1) {
            priv_set_password("");
        }
    }
    sync();
    ui_form_draw(&s_form);
}

static void mode_tapped(int mode)
{
    if (mode != PRIV_SHOW && !priv_has_password()) {
        ui_alert(UI_ALERT_INFO, "Security",
                 "Without a password anyone could show them again. Set a password first.", "OK");
    } else {
        priv_change_mode(mode);
    }
    sync();
    ui_form_draw(&s_form);
}

static void security_start(void)
{
    s_form.draw = draw_note;
    sync();
    ui_form_draw(&s_form);
}

static void security_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        sync();
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    if (e->ctl.id == ID_PW) {
        password_tapped();
    } else if (e->ctl.id == ID_SHOW || e->ctl.id == ID_MASK || e->ctl.id == ID_HIDE) {
        mode_tapped(e->ctl.id == ID_SHOW   ? PRIV_SHOW
                    : e->ctl.id == ID_MASK ? PRIV_MASK
                                           : PRIV_HIDE);
    }
}

const os_app_t security_app = {
    .name = "security",
    .title = "Security",
    .start = security_start,
    .handle = security_handle,
    .draw_icon = icon_security,
    .categories = PDA_CAT_SYSTEM,
};
