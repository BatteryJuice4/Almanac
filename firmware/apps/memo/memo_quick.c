/*
 * memo_quick.c — a quick note from anywhere: the pen held still in the writing area for a
 * second (ui/silk.c, EVT_QUICKNOTE) opens a small note over whatever is showing; Save keeps
 * it as a new memo in Memo Pad, and the app underneath carries on where it was.
 */
#include "apps/memo/memo.h"

#include <string.h>

#include "apps/memo/memo_db.h"
#include "hal.h"
#include "os/lock.h"
#include "os/os.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

#define QUICK_CAP 4096
#define TITLE_H   17
#define BTN_H     18

enum { QN_FIELD = 1, QN_SAVE, QN_CANCEL };

static bool s_open;

static void title(ui_rect_t r, const char *text)
{
    ui_fb_fill_rect(r.x + 2, r.y + 1, r.w - 4, TITLE_H - 2, ui_role(UI_ROLE_ALERT_FRAME));
    ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y, r.w, TITLE_H), tr(text),
                          ui_role(UI_ROLE_TITLE_TEXT));
}

void memo_quick_note(void)
{
    if (s_open || os_background() || lock_active()) {
        return; /* one at a time, and never over a dialog or the lock screen */
    }
    size_t mark = os_app_heap_mark();
    char *buf = os_app_alloc_raw(QUICK_CAP);
    if (!buf) {
        return;
    }
    s_open = true;
    buf[0] = '\0';
    int h = TITLE_H + 6 + 6 * 14 + 8 + BTN_H + 6;
    ui_rect_t r = {2, 18, (int16_t)(ui_fb_width() - 4), (int16_t)h};
    bool saved_rows = ui_fb_save_rows(r.y - 1, r.y + r.h);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(r, 3, ui_role(UI_ROLE_ALERT_FRAME));
    ui_fb_fill_rect(r.x + 2, r.y + TITLE_H, r.w - 4, r.h - TITLE_H - 2, ui_role(UI_ROLE_FORM_BG));
    title(r, "Quick Note");

    ui_field_t field = {.buf = buf, .cap = QUICK_CAP, .editable = true, .multiline = true};
    int by = r.y + r.h - 6 - BTN_H;
    ui_widget_t w[] = {
        {QN_FIELD, UI_FIELD, 0, {(int16_t)(r.x + 6), (int16_t)(r.y + TITLE_H + 6), (int16_t)(r.w - 12), 6 * 14},
         NULL, NULL, 0, &field},
        {QN_SAVE, UI_BUTTON, 0, {(int16_t)(r.x + 6), (int16_t)by, 46, BTN_H}, "Save", NULL, 0, NULL},
        {QN_CANCEL, UI_BUTTON, 0, {(int16_t)(r.x + 58), (int16_t)by, 56, BTN_H}, "Cancel", NULL, 0, NULL},
    };
    ui_form_t f = {.widgets = w, .count = 3, .track = -1};
    for (int i = 0; i < 3; i++) {
        ui_widget_draw(&f, &w[i], false);
    }
    ui_form_set_focus(&f, QN_FIELD);
    ui_text_draw_trunc(&ui_font_small, r.x + 122, by + 5, tr("Saved to Memo Pad"), r.w - 128,
                       ui_role(UI_ROLE_TEXT));

    bool save = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && (e.ctl.id == QN_SAVE || e.ctl.id == QN_CANCEL)) {
            save = e.ctl.id == QN_SAVE;
            break;
        }
    }
    ui_form_closed(&f);
    if (save && buf[strspn(buf, " \t\n")]) {
        bool ok = memo_db_add(buf) >= 0;
        title(r, ok ? "Saved" : "Not saved. Can't write to the SD card.");
        ui_fb_flush();
        bool got = ui_modal_get(&e, ok ? 600 : 2000); /* long enough to read */
        if (got && e.type != EVT_NIL && e.type != EVT_PEN_UP && e.type != EVT_PEN_MOVE) {
            evt_post(&e); /* a tap or a key meant for what comes next */
        }
    }
    if (saved_rows) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    if (save) {
        memo_quick_saved();
    }
    os_app_heap_release(mark);
    s_open = false;
}
