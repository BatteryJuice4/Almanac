/*
 * security — the password, how private records are shown (os/priv.h), the device lock
 * (os/lock.h) and the fingerprint reader's fingers (os/fprint.h).
 *
 * Password: set one (typed twice), or after typing the current one, change or remove it.
 * Private records: Show / Mask / Hide. Showing more than before asks for the password.
 * Lock: "At power-on" shows the lock screen every time the device turns on (needs a
 * password; turning it off asks for it). Fingerprints...: after the password, a list of
 * the reader's fingers: Add (two touches), Rename, Delete. The password always works.
 */
#include "apps/security/security.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/icons.h"
#include "apps/memo/memo_db.h"
#include "apps/todo/todo_db.h"
#include "hal.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/fprint.h"
#include "os/lock.h"
#include "os/os.h"
#include "os/priv.h"
#include "os/screenpic.h"
#include "os/seal.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "pda.h"

enum {
    ID_PW_L = 1,
    ID_PW,
    ID_PW_HINT,
    ID_REC_L,
    ID_SHOW,
    ID_MASK,
    ID_HIDE,
    ID_REC_HINT,
    ID_LOCK_L,
    ID_LOCK,
    ID_LOCK_HINT,
    ID_FP_L,
    ID_FP,
    ID_ENC_L,
    ID_ENC,
    /* the Fingerprints page */
    ID_F_LIST = 40,
    ID_F_INFO,
    ID_F_ADD,
    ID_F_RENAME,
    ID_F_DELETE,
    ID_F_CANCEL,
    ID_F_DONE,
};

static ui_widget_t s_w[] = {
    {ID_PW_L, UI_LABEL, UI_F_RIGHT, {4, 30, 80, 18}, "Password:", &ui_font_bold, 0, NULL},
    {ID_PW, UI_BUTTON, 0, {90, 30, 100, 18}, "", NULL, 0, NULL},
    {ID_PW_HINT, UI_LABEL, 0, {90, 52, 146, 11}, "", &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_REC_L, UI_LABEL, UI_F_RIGHT, {4, 74, 80, 18}, "Private:", &ui_font_bold, 0, NULL},
    {ID_SHOW, UI_PUSH, 0, {90, 74, 48, 18}, "Show", NULL, 1, NULL},
    {ID_MASK, UI_PUSH, 0, {137, 74, 48, 18}, "Mask", NULL, 1, NULL},
    {ID_HIDE, UI_PUSH, 0, {184, 74, 48, 18}, "Hide", NULL, 1, NULL},
    {ID_REC_HINT, UI_LABEL, 0, {90, 96, 146, 11}, "", &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_LOCK_L, UI_LABEL, UI_F_RIGHT, {4, 118, 80, 18}, "Lock:", &ui_font_bold, 0, NULL},
    {ID_LOCK, UI_CHECK, 0, {90, 118, 140, 18}, "At power-on", NULL, 0, NULL},
    {ID_LOCK_HINT, UI_LABEL, 0, {90, 140, 146, 11}, "", &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_FP_L, UI_LABEL, UI_F_RIGHT, {4, 162, 80, 18}, "Fingers:", &ui_font_bold, 0, NULL},
    {ID_FP, UI_BUTTON, 0, {90, 162, 100, 18}, "", NULL, 0, NULL},
    {ID_ENC_L, UI_LABEL, UI_F_RIGHT, {4, 186, 80, 18}, "Encrypt:", &ui_font_bold, 0, NULL},
    {ID_ENC, UI_CHECK, 0, {90, 186, 140, 18}, "Private records", NULL, 0, NULL},
};

static ui_form_t s_form = {
    .title = "Security",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
};

/* ---- The Fingerprints page ---- */

static const char *s_names[FPRINT_SLOTS];
static int8_t s_slot_of[FPRINT_SLOTS]; /* list row -> slot */
static ui_list_t s_list = {s_names, 0, -1, 0, NULL};
static char s_info[96];
static bool s_fp_page;
static bool s_sticky; /* s_info is an enrolment's outcome: kept until the next action */

static void info_draw(ui_widget_t *w);
static ui_gadget_t s_info_g = {info_draw, NULL};

static ui_widget_t s_fw[] = {
    {ID_F_LIST, UI_LIST, 0, {6, 24, 228, 114}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_F_INFO, UI_GADGET, 0, {6, 142, 228, 52}, NULL, NULL, 0, &s_info_g, UI_A_BOTTOM | UI_A_WIDE},
    {ID_F_ADD, UI_BUTTON, 0, {4, 200, 40, 16}, "Add", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_F_RENAME, UI_BUTTON, 0, {50, 200, 56, 16}, "Rename", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_F_DELETE, UI_BUTTON, 0, {112, 200, 52, 16}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_F_CANCEL, UI_BUTTON, UI_F_HIDDEN, {4, 200, 56, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_F_DONE, UI_BUTTON, 0, {190, 200, 46, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static ui_form_t s_fform = {
    .title = "Fingerprints",
    .widgets = s_fw,
    .count = (int)(sizeof(s_fw) / sizeof(s_fw[0])),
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
    s_w[9].flags = lock_enabled() ? UI_F_ON : 0;
    s_w[10].text = lock_enabled() ? "Asks every time it turns on." : "Opens without asking.";
    static char fp[24];
    int n = fprint_count();
    if (!fprint_present() && n == 0) {
        snprintf(fp, sizeof(fp), "%s", tr("-No reader-"));
    } else if (n == 0) {
        snprintf(fp, sizeof(fp), "%s", tr("-None-"));
    } else {
        snprintf(fp, sizeof(fp), n == 1 ? tr("%d finger") : tr("%d fingers"), n);
    }
    s_w[12].text = fp;
    s_w[14].flags = seal_enabled() ? UI_F_ON : 0;
}

static void draw_note(ui_form_t *f)
{
    (void)f;
    static const char *const open_lines[] = {
        "Records are hidden on this device only:",
        "anyone with the memory card can read them.",
    };
    static const char *const sealed_lines[] = {
        "Private records are encrypted on the card:",
        "the password or recovery code opens them.",
    };
    const char *const *lines = seal_enabled() ? sealed_lines : open_lines;
    for (int i = 0; i < 2; i++) {
        ui_text_draw(&ui_font_small, 8, 212 + i * 13, tr(lines[i]), ui_role(UI_ROLE_TEXT));
    }
}

static void fill_list(void)
{
    uint16_t used = fprint_slots();
    int n = 0;
    for (int i = 0; i < FPRINT_SLOTS; i++) {
        if (used & (1u << i)) {
            s_slot_of[n] = (int8_t)i;
            s_names[n++] = fprint_name(i);
        }
    }
    s_list.count = (int16_t)n;
    if (s_list.sel >= n) {
        s_list.sel = (int16_t)(n - 1);
    }
}

static void idle_info(void)
{
    if (!fprint_present()) {
        snprintf(s_info, sizeof(s_info), "%s", tr("Plug in the Fingerprint Reader to add fingers."));
    } else if (!fprint_ready()) {
        snprintf(s_info, sizeof(s_info), "Starting the reader...");
    } else if (s_list.count && fprint_other()) {
        snprintf(s_info, sizeof(s_info),
                 "These fingers are in another reader. This one can't unlock anything.");
    } else if (s_list.count == 0) {
        snprintf(s_info, sizeof(s_info),
                 "Tap Add to save a finger. The password always works too.");
    } else {
        snprintf(s_info, sizeof(s_info),
                 "A saved finger unlocks the device and private records. "
                 "The password always works too.");
    }
}

static void info_line(void *ctx, const char *start, int len)
{
    int *y = ctx;
    ui_text_draw_n(&ui_font_std, 10, *y, start, len, ui_role(UI_ROLE_TEXT));
    *y += 14;
}

static void info_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FRAME));
    int y = r.y + 4;
    if (fprint_enrolling()) {
        ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y + 4, r.w, 16), s_info,
                              ui_role(UI_ROLE_TEXT));
        return;
    }
    ui_text_wrap(&ui_font_std, s_info, r.w - 8, info_line, &y);
}

static void show_fp_buttons(void)
{
    static const uint16_t idle[] = {ID_F_ADD, ID_F_RENAME, ID_F_DELETE, ID_F_DONE};
    bool e = fprint_enrolling();
    /* Hide first, then show: Cancel sits over Add and Rename, and hiding clears its place */
    for (int i = 0; i < 4; i++) {
        if (e) {
            ui_form_show(&s_fform, idle[i], false);
        }
    }
    if (!e) {
        ui_form_show(&s_fform, ID_F_CANCEL, false);
    }
    for (int i = 0; i < 4; i++) {
        if (!e) {
            ui_form_show(&s_fform, idle[i], true);
        }
    }
    if (e) {
        ui_form_show(&s_fform, ID_F_CANCEL, true);
    }
}

static void fp_redraw(void)
{
    fill_list();
    if (!fprint_enrolling() && !s_sticky) {
        idle_info();
    }
    ui_form_draw(&s_fform);
    show_fp_buttons();
}

static void set_info(const char *s)
{
    snprintf(s_info, sizeof(s_info), "%s", s);
    ui_form_draw_widget(&s_fform, ID_F_INFO);
}

/* The password only (never a finger) before fingers are added or deleted. */
static bool password_only(void)
{
    char pw[PRIV_PASSWORD_MAX] = "";
    if (!ui_prompt_secret("Password", "Password:", pw, sizeof(pw))) {
        return false;
    }
    bool ok = priv_password_ok(pw);
    memset(pw, 0, sizeof(pw));
    if (!ok) {
        ui_alert(UI_ALERT_ERROR, "Password", "That is not the password.", "OK");
    } else {
        fprint_password_ok();
    }
    return ok;
}

static void open_fp_page(void)
{
    if (!priv_has_password()) {
        ui_alert(UI_ALERT_INFO, "Fingerprints",
                 "Set a password first. It always unlocks, even when a finger is not "
                 "recognised or the reader is not plugged in.",
                 "OK");
        ui_form_draw(&s_form);
        return;
    }
    if (!password_only()) {
        ui_form_draw(&s_form);
        return;
    }
    s_fp_page = true;
    s_sticky = false;
    s_list.sel = -1;
    s_list.top = 0;
    fp_redraw();
}

static void close_fp_page(void)
{
    fprint_cancel();
    s_fp_page = false;
    sync();
    ui_form_draw(&s_form);
}

static void add_finger(void)
{
    if (!fprint_present()) {
        ui_alert(UI_ALERT_INFO, "Fingerprints", "Plug in the Fingerprint Reader first.", "OK");
        fp_redraw();
        return;
    }
    if (fprint_count() && !fprint_ready()) {
        ui_alert(UI_ALERT_INFO, "Fingerprints", "The reader is still starting.", "OK");
        fp_redraw();
        return;
    }
    bool other = fprint_count() && fprint_other();
    if (other && ui_alert(UI_ALERT_WARNING, "Another Reader",
                          "Your saved fingers are in another reader. Adding one to this reader "
                          "makes this device forget them.",
                          "Go On|Cancel") != 0) {
        fp_redraw();
        return;
    }
    int slot = other ? 0 : fprint_free_slot();
    if (slot < 0) {
        ui_alert(UI_ALERT_INFO, "Fingerprints", "Ten fingers are saved: delete one first.", "OK");
        fp_redraw();
        return;
    }
    char name[FPRINT_NAME_MAX];
    snprintf(name, sizeof(name), "Finger %d", slot + 1);
    if (!ui_prompt("Add Finger", "Name:", name, sizeof(name)) || !name[0]) {
        fp_redraw();
        return;
    }
    if (other) {
        fprint_forget();
    }
    fprint_set_name(slot, name);
    fprint_enroll(slot);
    snprintf(s_info, sizeof(s_info), "Place a finger on the reader.");
    fp_redraw();
}

static int selected_slot(void)
{
    return s_list.sel >= 0 && s_list.sel < s_list.count ? s_slot_of[s_list.sel] : -1;
}

static void rename_finger(void)
{
    int slot = selected_slot();
    if (slot < 0) {
        return;
    }
    char name[FPRINT_NAME_MAX];
    snprintf(name, sizeof(name), "%s", fprint_name(slot));
    if (ui_prompt("Rename Finger", "Name:", name, sizeof(name)) && name[0]) {
        fprint_set_name(slot, name);
    }
    fp_redraw();
}

static void delete_finger(void)
{
    int slot = selected_slot();
    if (slot < 0) {
        return;
    }
    if (!fprint_present() || fprint_other()) {
        ui_alert(UI_ALERT_INFO, "Fingerprints",
                 "Plug in the Fingerprint Reader it was added to: the finger is stored in it.",
                 "OK");
    } else {
        char q[80];
        snprintf(q, sizeof(q), "Delete \"%s\" from the reader?", fprint_name(slot));
        if (ui_alert(UI_ALERT_CONFIRM, "Delete Finger", q, "Delete|Cancel") == 0) {
            fprint_delete(slot);
            s_list.sel = -1;
        }
    }
    fp_redraw();
}

static void enroll_step(int step)
{
    switch (step) {
    case FPRINT_STEP_PLACE:
        set_info("Place a finger on the reader.");
        break;
    case FPRINT_STEP_LIFT:
        set_info("Lift your finger.");
        break;
    case FPRINT_STEP_AGAIN:
        set_info("Place the same finger again.");
        break;
    case FPRINT_STEP_RETRY:
        set_info("Not clear. Lift it and try again.");
        break;
    case FPRINT_STEP_DONE:
        s_sticky = true;
        snprintf(s_info, sizeof(s_info), "Saved. That finger now unlocks the device.");
        fp_redraw();
        break;
    case FPRINT_STEP_FAILED:
        s_sticky = true;
        snprintf(s_info, sizeof(s_info),
                 "The two touches were not the same finger. Tap Add to try again.");
        fp_redraw();
        break;
    default:
        break;
    }
}

static void fp_handle(const evt_t *e)
{
    if (part_news(e)) {
        if (e->ctl.id == FPRINT_EV_ENROLL) {
            enroll_step(e->ctl.value);
        } else if (e->ctl.id == FPRINT_EV_CHANGED || e->ctl.id == EXP_EV_READY ||
                   e->ctl.id == EXP_EV_REMOVED) {
            if (!fprint_enrolling() && !s_sticky) {
                idle_info();
            }
            fill_list();
            ui_form_draw(&s_fform);
            show_fp_buttons();
        }
        return;
    }
    if (ui_form_handle(&s_fform, e)) {
        return;
    }
    if (e->type == EVT_KEY_DOWN && e->key.code == KEY_HOME) {
        return;
    }
    if (e->type != EVT_CTL_SELECT && e->type != EVT_LST_SELECT) {
        return;
    }
    s_sticky = false;
    if (e->type == EVT_LST_SELECT) {
        idle_info();
        ui_form_draw_widget(&s_fform, ID_F_INFO);
        return;
    }
    switch (e->ctl.id) {
    case ID_F_ADD:
        add_finger();
        break;
    case ID_F_RENAME:
        rename_finger();
        break;
    case ID_F_DELETE:
        delete_finger();
        break;
    case ID_F_CANCEL:
        fprint_cancel();
        idle_info();
        fp_redraw();
        break;
    case ID_F_DONE:
        close_fp_page();
        break;
    default:
        break;
    }
}

/* ---- The main page ---- */

bool security_new_password(void)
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

/* A forgotten password, with encryption on: the recovery code opens the key, then a new
 * password is set (the records stay as they are). */
static void use_recovery_code(void)
{
    char code[40] = "";
    if (!ui_prompt("Recovery Code", "Recovery code:", code, sizeof(code))) {
        return;
    }
    bool ok = seal_unlock_code(code);
    memset(code, 0, sizeof(code));
    if (!ok) {
        ui_alert(UI_ALERT_ERROR, "Recovery Code", "That is not the recovery code.", "OK");
    } else if (ui_alert(UI_ALERT_INFO, "Recovery Code",
                        "Your private records are open. Choose a new password now.", "OK") >= 0) {
        security_new_password();
    }
}

static void password_tapped(void)
{
    if (!priv_has_password()) {
        security_new_password();
    } else if (priv_unlock()) {
        int c = ui_alert(UI_ALERT_CONFIRM, "Password",
                         "Change the password, or remove it? Without one, private records "
                         "are shown and the device does not lock.",
                         "Change|Remove|Cancel");
        if (c == 0) {
            security_new_password();
        } else if (c == 1 && seal_enabled()) {
            ui_alert(UI_ALERT_INFO, "Password",
                     "Private records are encrypted with the password. Turn encryption off first.", "OK");
        } else if (c == 1) {
            priv_set_password("");
        }
    } else if (seal_enabled() &&
               ui_alert(UI_ALERT_CONFIRM, "Password",
                        "Forgot the password? Your recovery code opens your private records and lets "
                        "you choose a new one.",
                        "Use Code|Cancel") == 0) {
        use_recovery_code();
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

static void lock_tapped(void)
{
    if (!lock_enabled()) {
        if (!priv_has_password()) {
            ui_alert(UI_ALERT_INFO, "Security",
                     "The lock asks for the password. Set a password first.", "OK");
        } else {
            lock_set_enabled(true);
        }
    } else if (priv_unlock()) {
        lock_set_enabled(false);
    }
    sync();
    ui_form_draw(&s_form);
}

/* Every private record written again, sealed or open as seal_enabled() says now. The
 * number written, or -1 if some could not be opened (those are left as they were). */
static int reseal_all(void)
{
    int total = 0;
    bool shut = false;
    for (int k = 0; k < 4; k++) {
        size_t mark = os_app_heap_mark();
        int n = -1;
        switch (k) {
        case 0:
            if (addr_db_init() && addr_db_load() >= 0 && (n = addr_db_reseal()) > 0 && addr_db_save() < 0) {
                n = -1;
            }
            addr_db_close();
            break;
        case 1:
            if (dbk_db_init() && dbk_db_load() >= 0 && (n = dbk_db_reseal()) > 0 && dbk_db_save() < 0) {
                n = -1;
            }
            dbk_db_close();
            break;
        case 2:
            if (todo_db_init() && todo_db_load() >= 0 && (n = todo_db_reseal()) == 0 && todo_db_save() < 0) {
                n = -1;
            }
            break;
        default:
            n = memo_db_init() && memo_db_load() >= 0 ? memo_db_reseal() : -1;
            break;
        }
        os_app_heap_release(mark);
        if (n < 0) {
            shut = true;
        } else {
            total += n;
        }
    }
    return shut ? -1 : total;
}

/* Asks for the password; true (and it in pw) if it is right. */
static bool ask_password(char *pw, int cap)
{
    if (!ui_prompt_secret("Password", "Password:", pw, cap)) {
        return false;
    }
    if (!priv_password_ok(pw)) {
        ui_alert(UI_ALERT_ERROR, "Password", "That is not the password.", "OK");
        memset(pw, 0, (size_t)cap);
        return false;
    }
    return true;
}

static void show_code(const char *code)
{
    char shown[40], msg[240];
    seal_format_code(code, shown, sizeof(shown));
    shown[14] = '\n'; /* three groups a line */
    snprintf(msg, sizeof(msg), "%s\n\n%s",
             tr("Write down this recovery code and keep it somewhere safe. It opens your private "
                "records if you forget the password. It is not shown again."),
             shown);
    screenpic_secret();
    ui_alert(UI_ALERT_INFO, "Recovery Code", msg, "OK");
    memset(msg, 0, sizeof(msg));
    memset(shown, 0, sizeof(shown));
}

static void encrypt_on(void)
{
    char pw[PRIV_PASSWORD_MAX] = "", code[SEAL_CODE_LEN + 1];
    if (!priv_has_password()) {
        ui_alert(UI_ALERT_INFO, "Security", "Encryption uses the password. Set a password first.", "OK");
        return;
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Encrypt",
                 "Encrypt private records on the memory card? They open with the password, a finger, "
                 "or a recovery code shown next.",
                 "Encrypt|Cancel") != 0 ||
        !ask_password(pw, sizeof(pw))) {
        return;
    }
    bool ok = seal_enable(pw, code);
    memset(pw, 0, sizeof(pw));
    if (!ok) {
        ui_alert(UI_ALERT_ERROR, "Encrypt", "The key could not be saved on the card.", "OK");
        return;
    }
    fprint_wrap_key();
    int n = reseal_all();
    LOG_I("security", "encryption on: %d private record(s) sealed", n);
    if (n < 0) {
        ui_alert(UI_ALERT_INFO, "Encrypt",
                 "Some private records were encrypted with another key and are left as they are.", "OK");
    }
    show_code(code);
    memset(code, 0, sizeof(code));
}

static void encrypt_off(void)
{
    int c = ui_alert(UI_ALERT_CONFIRM, "Encrypt",
                     "Turn encryption off, writing private records open again? Or make a new "
                     "recovery code (the old one stops working)?",
                     "Turn Off|New Code|Cancel");
    char pw[PRIV_PASSWORD_MAX] = "";
    if (c == 2 || c < 0 || !ask_password(pw, sizeof(pw))) {
        return;
    }
    bool open = seal_ready() || seal_unlock_password(pw);
    memset(pw, 0, sizeof(pw));
    if (!open) {
        ui_alert(UI_ALERT_ERROR, "Encrypt", "The key on this card does not open with the password.", "OK");
        return;
    }
    if (c == 1) {
        char code[SEAL_CODE_LEN + 1];
        if (seal_new_code(code)) {
            show_code(code);
        }
        memset(code, 0, sizeof(code));
        return;
    }
    seal_begin_off();
    int n = reseal_all();
    if (n < 0) {
        seal_cancel_off();
        ui_alert(UI_ALERT_INFO, "Encrypt",
                 "Some private records could not be opened, so encryption stays on.", "OK");
        return;
    }
    seal_disable();
    LOG_I("security", "encryption off: %d private record(s) written open", n);
}

static void encrypt_tapped(void)
{
    if (seal_enabled()) {
        encrypt_off();
    } else {
        encrypt_on();
    }
    sync();
    ui_form_draw(&s_form);
}

static void security_start(void)
{
    s_form.draw = draw_note;
    s_fp_page = false;
    sync();
    ui_form_draw(&s_form);
}

static void security_handle(const evt_t *e)
{
    if (s_fp_page) {
        if (e->type == EVT_REDRAW) {
            fp_redraw();
        } else {
            fp_handle(e);
        }
        return;
    }
    if (e->type == EVT_REDRAW ||
        (part_news(e) && (e->ctl.id == FPRINT_EV_CHANGED || e->ctl.id == EXP_EV_REMOVED ||
                                e->ctl.id == EXP_EV_READY))) {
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
    } else if (e->ctl.id == ID_LOCK) {
        lock_tapped();
    } else if (e->ctl.id == ID_FP) {
        open_fp_page();
    } else if (e->ctl.id == ID_ENC) {
        encrypt_tapped();
    }
}

static void security_stop(void)
{
    fprint_cancel();
}

const os_app_t security_app = {
    .name = "security",
    .title = "Security",
    .start = security_start,
    .handle = security_handle,
    .stop = security_stop,
    .draw_icon = icon_security,
    .categories = PDA_CAT_SYSTEM,
};
