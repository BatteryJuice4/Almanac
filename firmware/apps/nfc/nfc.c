/*
 * nfc — NFC: reads tags and cards, shows what is on them, saves them on the card, writes
 * links, text or a saved tag's data onto tags, and acts as a saved tag for other readers.
 *
 * Main screen: the saved tags (tap one to see it); Read waits for a tag held to the
 * back of the device, Write puts a new link or text on one. A tag's screen shows its
 * type, ID, memory and data in plain words, with Save, Act as Tag (the device answers
 * readers as this tag, read-only), Copy (writes its data onto another tag) and Done.
 *
 * While waiting for a tag the app looks a few times a second (os_set_timeout); NFC is
 * off the rest of the time. Saved tags: os/nfc_file.h. The tag being shown lives on the
 * app heap (it is 8.5 KB).
 */
#include "apps/nfc/nfc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/ndef.h"
#include "os/nfc_emu.h"
#include "os/nfc_file.h"
#include "os/nfc_read.h"
#include "os/mifare.h"
#include "os/nfcbeam.h"
#include "pda.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "ui/textcmp.h"

#define TAG "nfc"

#define TAGS_MAX 256
#define POLL_MS  250
#define MSG_MAX  1024 /* a link or text written onto a tag */
#define TEXT_MAX 255

typedef enum { M_MAIN, M_READ, M_TAG, M_EMULATE, M_WRITE } mode_t_;

enum { ID_LIST = 1, ID_READ, ID_WRITE, ID_STATUS };
enum { ID_T_INFO = 1, ID_T_SAVE, ID_T_ACT, ID_T_COPY, ID_T_DONE };
enum { ID_W_ART = 1, ID_W_CANCEL, ID_W_STATUS };
enum { CMD_READ = 1, CMD_LINK, CMD_TEXT, CMD_SAVE_AS, CMD_DELETE };

/* ---- State (big parts on the app heap) ------------------------------------------------- */

typedef struct {
    nfc_tag_t tag;    /* the tag being shown */
    nfc_emu_t emu;    /* acting as it */
    uint8_t out[MSG_MAX]; /* what Write puts on a tag */
    char names[TAGS_MAX][NFC_NAME_MAX];
    const char *items[TAGS_MAX];
} nfc_state_t;

static nfc_state_t *s;
static int s_ntags;
static mode_t_ s_mode;
static bool s_shown;      /* s->tag holds something to show */
static char s_stem[NFC_NAME_MAX]; /* the shown tag's saved stem, "" if not saved */
static uint32_t s_out_len;
static bool s_copy;       /* Write puts s->tag's data, not s->out */
static int s_reads;       /* times a reader read us while acting */
static char s_status[64];
static char s_wstatus[64];

static void redraw(void);

/* ---- Main screen ----------------------------------------------------------------------- */

static ui_list_t s_list;
static void main_extra(ui_form_t *f);

static ui_widget_t s_mw[] = {
    {ID_LIST, UI_LIST, 0, {0, 20, 240, 190}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_READ, UI_BUTTON, 0, {6, 216, 44, 16}, "Read", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_WRITE, UI_BUTTON, 0, {56, 216, 44, 16}, "Write", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STATUS, UI_LABEL, UI_F_RIGHT, {106, 218, 128, 14}, s_status, NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE},
};

static const ui_menu_item_t s_tag_items[] = {
    {CMD_READ, "Read Tag", 'R'},
    {CMD_LINK, "Write Link...", 'L'},
    {CMD_TEXT, "Write Text...", 'T'},
};
static const ui_menu_t s_main_menus[] = {{"Tag", s_tag_items, 3}};
static const ui_menubar_t s_main_bar = {s_main_menus, 1};
static ui_form_t s_main = {.title = "NFC", .widgets = s_mw, .count = 4, .menu = &s_main_bar, .draw = main_extra};

static int name_cmp(const void *a, const void *b)
{
    return ui_str_collate((const char *)a, (const char *)b);
}

static void add_name(void *ctx, const char *stem)
{
    (void)ctx;
    if (s_ntags < TAGS_MAX) {
        snprintf(s->names[s_ntags++], NFC_NAME_MAX, "%s", stem);
    }
}

static void reload(void)
{
    s_ntags = 0;
    nfc_file_list(add_name, NULL);
    qsort(s->names, (size_t)s_ntags, NFC_NAME_MAX, name_cmp);
    for (int i = 0; i < s_ntags; i++) {
        s->items[i] = s->names[i];
    }
    s_list = (ui_list_t){.items = s->items, .count = (int16_t)s_ntags, .sel = -1};
    ui_form_show(&s_main, ID_LIST, s_ntags > 0);
}

/* Word-wrapped text at (x, y), at most `max_lines`; returns the y below it. */
typedef struct {
    int x, y;
    const ui_font_t *f;
    ui_color_t c;
    int left;
} wrap_t;

static void wrap_line(void *ctx, const char *p, int n)
{
    wrap_t *w = ctx;
    if (w->left-- > 0) {
        ui_text_draw_n(w->f, w->x, w->y, p, n, w->c);
        w->y += w->f->line_height;
    }
}

static int draw_wrapped(const ui_font_t *f, int x, int y, int max_w, const char *text, int max_lines)
{
    wrap_t w = {x, y, f, ui_role(UI_ROLE_TEXT), max_lines};
    ui_text_wrap(f, text, max_w, wrap_line, &w);
    return w.y;
}

static void main_extra(ui_form_t *f)
{
    (void)f;
    if (s_ntags > 0) {
        return;
    }
    const char *hint = hal_nfc_present()
                           ? "No saved tags yet. Tap Read and hold a tag or card to the back of the "
                             "device. Tags you save are listed here."
                           : "This device has no NFC.";
    draw_wrapped(&ui_font_std, 10, 40, ui_app_width() - 20, hint, 8);
}

/* ---- Waiting screens (Read, Write, Act as Tag) ----------------------------------------- */

static void wait_art(ui_widget_t *w);
static ui_gadget_t s_art = {wait_art, NULL};
static ui_widget_t s_ww[] = {
    {ID_W_ART, UI_GADGET, 0, {0, 18, 240, 194}, NULL, NULL, 0, &s_art, UI_A_WIDE | UI_A_TALL},
    {ID_W_CANCEL, UI_BUTTON, 0, {6, 216, 56, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_W_STATUS, UI_LABEL, UI_F_RIGHT, {68, 218, 166, 14}, s_wstatus, NULL, 0, NULL, UI_A_BOTTOM | UI_A_WIDE},
};
static ui_form_t s_wait = {.widgets = s_ww, .count = 3};

/* The device's back with a tag (or a reader) near it, and the field between them. */
static void wait_art(ui_widget_t *w)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), ink = ui_role(UI_ROLE_TEXT);
    ui_color_t accent = ui_role(UI_ROLE_ACCENT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    int cx = w->r.x + w->r.w / 2, y0 = w->r.y + 10;
    /* Device */
    ui_draw_round_rect(ui_rect(cx - 70, y0, 44, 74), 4, ink);
    ui_fb_rect(cx - 64, y0 + 8, 32, 32, ink);
    for (int i = 0; i < 4; i++) {
        ui_fill_circle(cx - 61 + i * 9, y0 + 58, 2, ink);
    }
    /* The other side: a tag with its antenna coil, or a reader */
    int tx = cx + 22;
    if (s_mode == M_EMULATE) {
        ui_draw_round_rect(ui_rect(tx, y0 + 6, 48, 62), 3, ink);
        ui_fb_rect(tx + 8, y0 + 14, 32, 18, ink);
        ui_fill_circle(tx + 24, y0 + 50, 6, accent);
    } else {
        ui_draw_round_rect(ui_rect(tx, y0 + 10, 48, 54), 6, ink);
        for (int k = 0; k < 3; k++) {
            ui_draw_round_rect(ui_rect(tx + 6 + k * 5, y0 + 16 + k * 5, 36 - k * 10, 42 - k * 10), 3,
                               k == 0 ? accent : ink);
        }
    }
    /* The field */
    for (int k = 0; k < 3; k++) {
        int x = cx - 18 + k * 12;
        ui_fb_line(x, y0 + 22, x + 4, y0 + 37, accent);
        ui_fb_line(x + 4, y0 + 37, x, y0 + 52, accent);
    }

    const char *head, *body;
    char buf[160];
    if (s_mode == M_READ) {
        head = "Waiting for a tag...";
        body = "Hold a tag or card flat against the back of the device and keep it still.";
    } else if (s_mode == M_WRITE) {
        head = "Ready to write...";
        body = "Hold the tag to write flat against the back of the device. What is on it now "
               "is replaced.";
    } else {
        head = s_reads ? "Read by a reader." : "Acting as the tag...";
        snprintf(buf, sizeof(buf), "Hold the back of the device to a reader or phone. It reads %s.",
                 s->tag.name[0] ? s->tag.name : "this tag");
        body = buf;
    }
    int y = y0 + 90;
    ui_text_draw(&ui_font_bold, 10, y, head, ink);
    draw_wrapped(&ui_font_std, 10, y + 18, w->r.w - 20, body, 4);
}

static void wait_open(mode_t_ m, const char *title)
{
    s_mode = m;
    s_wait.title = title;
    s_wait.track = -1;
    s_wstatus[0] = '\0';
    s_ww[1].text = m == M_EMULATE ? "Done" : "Cancel";
    if (m != M_EMULATE) {
        os_set_timeout(0); /* look at once */
    }
    redraw();
}

/* ---- A tag's screen -------------------------------------------------------------------- */

static void tag_info(ui_widget_t *w);
static ui_gadget_t s_info = {tag_info, NULL};
static ui_widget_t s_tw[] = {
    {ID_T_INFO, UI_GADGET, 0, {0, 18, 240, 194}, NULL, NULL, 0, &s_info, UI_A_WIDE | UI_A_TALL},
    {ID_T_SAVE, UI_BUTTON, 0, {6, 216, 40, 16}, "Save", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_ACT, UI_BUTTON, 0, {52, 216, 74, 16}, "Act as Tag", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_COPY, UI_BUTTON, 0, {132, 216, 44, 16}, "Copy", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_T_DONE, UI_BUTTON, 0, {182, 216, 44, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};
static const ui_menu_item_t s_rec_items[] = {
    {CMD_SAVE_AS, "Save As...", 'S'},
    {CMD_DELETE, "Delete Tag...", 'D'},
};
static const ui_menu_t s_tag_menus[] = {{"Tag", s_rec_items, 2}};
static const ui_menubar_t s_tag_bar = {s_tag_menus, 1};
static ui_form_t s_tagf = {.widgets = s_tw, .count = 5, .menu = &s_tag_bar};

static bool can_copy(const nfc_tag_t *t)
{
    const uint8_t *m;
    uint32_t n;
    return t->kind == NFC_K_T2 || nfc_tag_ndef(t, &m, &n);
}

/* One "Label: value" row, the value wrapped; returns the next y. */
static int info_row(int y, const char *label, const char *value, int w)
{
    ui_text_draw(&ui_font_bold, 6, y, label, ui_role(UI_ROLE_TEXT));
    return draw_wrapped(&ui_font_std, 66, y, w - 72, value, 4);
}

static void tag_info(ui_widget_t *w)
{
    const nfc_tag_t *t = &s->tag;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    char v[160];
    int y = w->r.y + 4, bottom = w->r.y + w->r.h - ui_font_std.line_height;
    y = info_row(y, "Type:", t->model[0] ? t->model : nfc_kind_name(t->kind), w->r.w);
    nfc_tag_uid_text(t, v, sizeof(v));
    y = info_row(y, "ID:", v[0] ? v : "(none)", w->r.w);
    if (t->size) {
        if (t->unit > 1) {
            snprintf(v, sizeof(v), "%lu bytes (%u %s)%s", (unsigned long)t->size, t->units,
                     t->kind == NFC_K_CLASSIC ? "blocks" : "pages", t->partial ? ", partly read" : "");
        } else {
            snprintf(v, sizeof(v), "%lu bytes%s", (unsigned long)t->size, t->partial ? ", partly read" : "");
        }
        y = info_row(y, "Memory:", v, w->r.w);
    }
    if (t->has_sig) {
        y = info_row(y, "Signed:", "Yes (by its maker)", w->r.w);
    }
    y += 4;
    const uint8_t *m;
    uint32_t n;
    if (t->kind == NFC_K_SECURE) {
        y = info_row(y, "Data:", "This card keeps its data locked. Only what it is can be read, "
                                 "so it cannot be copied or acted as.", w->r.w);
    } else if (t->kind == NFC_K_CLASSIC) {
        int known = 0;
        for (int b = 0; b < t->units; b++) {
            known += nfc_tag_known(t, b) ? 1 : 0;
        }
        if (known == 0) {
            y = info_row(y, "Data:", "None of its sectors could be read: this card does not use "
                                     "known keys. Add its keys to PDA/nfc/keys.txt.", w->r.w);
        } else {
            snprintf(v, sizeof(v), "%d of %d blocks read with known keys.%s", known, t->units,
                     known < t->units ? " The rest use keys this device does not have." : "");
            y = info_row(y, "Data:", v, w->r.w);
        }
    } else if (t->kind == NFC_K_F || t->kind == NFC_K_V || t->kind == NFC_K_UNKNOWN) {
        y = info_row(y, "Data:", "Only what it is can be read for now.", w->r.w);
    } else if (!nfc_tag_ndef(t, &m, &n) || n == 0) {
        y = info_row(y, "Data:", "None (blank)", w->r.w);
    } else {
        ndef_iter_t it;
        ndef_rec_t r;
        ndef_iter_init(&it, m, n);
        const char *label = "Data:";
        while (y < bottom && ndef_next(&it, &r)) {
            ndef_describe(&r, v, sizeof(v));
            y = info_row(y, label, v, w->r.w);
            label = "";
        }
        if (it.err) {
            info_row(y, label, "(the rest is damaged)", w->r.w);
        }
    }
}

static void tag_sync(void)
{
    const nfc_tag_t *t = &s->tag;
    s_tagf.title = s_stem[0] ? t->name : "Tag Read";
    ui_form_show(&s_tagf, ID_T_SAVE, !s_stem[0]);
    ui_form_show(&s_tagf, ID_T_ACT, nfc_tag_can_emulate(t));
    ui_form_show(&s_tagf, ID_T_COPY, can_copy(t));
    /* Buttons left to right without gaps. */
    int x = 6;
    for (int i = 1; i < 5; i++) {
        if (!(s_tw[i].flags & UI_F_HIDDEN)) {
            s_tw[i].r.x = (int16_t)x;
            x += s_tw[i].r.w + 6;
        }
    }
}

static void tag_open(void)
{
    s_mode = M_TAG;
    s_tagf.track = -1;
    tag_sync();
    redraw();
}

/* ---- Actions --------------------------------------------------------------------------- */

static void open_saved(int i)
{
    if (i < 0 || i >= s_ntags) {
        return;
    }
    int rc = nfc_file_load(&s->tag, s->names[i]);
    if (rc < 0) {
        ui_alert(UI_ALERT_ERROR, "NFC", "This saved tag could not be read from the memory card.", "OK");
        return;
    }
    snprintf(s_stem, sizeof(s_stem), "%s", s->names[i]);
    s_shown = true;
    tag_open();
}

static void save_as(void)
{
    char name[NFC_NAME_MAX];
    snprintf(name, sizeof(name), "%s", s_stem[0] ? s->tag.name : s->tag.model);
    while (ui_prompt("Save Tag", "Name:", name, sizeof(name))) {
        char stem[NFC_NAME_MAX];
        if (!nfc_file_stem(name, stem, sizeof(stem))) {
            ui_alert(UI_ALERT_INFO, "Save Tag", "Use letters, digits, spaces, - or _.", "OK");
            continue;
        }
        if (strcmp(stem, s_stem) && nfc_file_exists(name)) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Replace the saved tag %s?", stem);
            if (ui_alert(UI_ALERT_CONFIRM, "Save Tag", msg, "Replace|Cancel") != 0) {
                continue;
            }
        }
        if (nfc_file_save(&s->tag, name) < 0) {
            ui_alert(UI_ALERT_ERROR, "Save Tag", "The tag could not be saved on the memory card.", "OK");
            return;
        }
        snprintf(s_stem, sizeof(s_stem), "%s", stem);
        reload();
        snprintf(s_status, sizeof(s_status), "Saved %s", stem);
        tag_sync();
        redraw();
        return;
    }
}

static void delete_tag(void)
{
    if (!s_stem[0]) {
        return;
    }
    char msg[80];
    snprintf(msg, sizeof(msg), "Delete the saved tag %s?", s_stem);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Tag", msg, "Delete|Cancel") != 0) {
        return;
    }
    if (nfc_file_remove(s_stem) < 0) {
        ui_alert(UI_ALERT_ERROR, "Delete Tag", "The tag could not be deleted.", "OK");
        return;
    }
    snprintf(s_status, sizeof(s_status), "Deleted %s", s_stem);
    s_stem[0] = '\0';
    reload();
    s_mode = M_MAIN;
    redraw();
}

static bool need_nfc(void)
{
    if (hal_nfc_present()) {
        return true;
    }
    ui_alert(UI_ALERT_INFO, "NFC", nfc_error_text(HAL_NFC_E_NOCHIP), "OK");
    return false;
}

static void write_new(bool link)
{
    if (!need_nfc()) {
        return;
    }
    char text[TEXT_MAX + 1];
    snprintf(text, sizeof(text), "%s", link ? "https://" : "");
    if (!ui_prompt(link ? "Write Link" : "Write Text", link ? "Link:" : "Text:", text, sizeof(text)) ||
        !text[0]) {
        return;
    }
    ndef_writer_t w;
    ndef_w_init(&w, s->out, sizeof(s->out));
    if (link) {
        ndef_w_uri(&w, text);
    } else {
        ndef_w_text(&w, "en", text);
    }
    int n = ndef_w_finish(&w);
    if (n <= 0) {
        return;
    }
    s_out_len = (uint32_t)n;
    s_copy = false;
    wait_open(M_WRITE, link ? "Write Link" : "Write Text");
}

static void act_as_tag(void)
{
    if (!need_nfc()) {
        return;
    }
    hal_nfc_target_t as;
    nfc_emu_init(&s->emu, &s->tag, true);
    nfc_emu_target(&s->tag, &as);
    if (!hal_nfc_listen(&as, nfc_emu_respond, &s->emu)) {
        ui_alert(UI_ALERT_ERROR, "Act as Tag", "The device could not act as this tag.", "OK");
        return;
    }
    s_reads = 0;
    wait_open(M_EMULATE, "Act as Tag");
}

static void wait_close(void)
{
    os_set_timeout(-1);
    hal_nfc_off();
    s_mode = s_shown ? M_TAG : M_MAIN;
    if (s_mode == M_TAG) {
        tag_sync();
    }
    redraw();
}

/* A look for a tag while waiting (EVT_NIL). */
static void wait_tick(void)
{
    if (s_mode == M_READ) {
        int rc = nfc_read(&s->tag);
        if (rc == 1) {
            if (s->tag.kind == NFC_K_CLASSIC) {
                mifare_keys_t mk = {0};
                mifare_keys_default(&mk);
                mifare_keys_load(&mk); /* the user's saved keys too (PDA/nfc/keys.txt) */
                mifare_read(&s->tag, &mk); /* recover what its keys allow */
            }
            hal_nfc_off();
            s_stem[0] = '\0';
            s_shown = true;
            tag_open();
            return;
        }
        if (rc != NFC_E_NONE) {
            snprintf(s_wstatus, sizeof(s_wstatus), "%s", "Hold it still...");
            ui_form_draw_widget(&s_wait, ID_W_STATUS);
        }
    } else if (s_mode == M_WRITE) {
        int rc = s_copy ? nfc_write_copy(&s->tag) : nfc_write_ndef(s->out, s_out_len);
        if (rc == 1) {
            hal_nfc_off();
            snprintf(s_status, sizeof(s_status), "%s", "Tag written");
            wait_close();
            ui_alert(UI_ALERT_INFO, s_wait.title, "The tag was written.", "OK");
            return;
        }
        if (rc == NFC_E_FULL || rc == NFC_E_LOCKED || rc == NFC_E_TYPE || rc == HAL_NFC_E_NOCHIP) {
            hal_nfc_off();
            const char *title = s_wait.title;
            wait_close();
            ui_alert(UI_ALERT_ERROR, title, nfc_error_text(rc), "OK");
            return;
        }
        if (rc != NFC_E_NONE) {
            snprintf(s_wstatus, sizeof(s_wstatus), "%s", "Hold it still...");
            ui_form_draw_widget(&s_wait, ID_W_STATUS);
        }
    } else {
        return;
    }
    hal_nfc_off(); /* the field off between looks */
    os_set_timeout(POLL_MS);
}

/* ---- App ------------------------------------------------------------------------------- */

static ui_form_t *cur_form(void)
{
    switch (s_mode) {
    case M_TAG:
        return &s_tagf;
    case M_READ:
    case M_WRITE:
    case M_EMULATE:
        return &s_wait;
    default:
        return &s_main;
    }
}

static void redraw(void)
{
    ui_form_draw(cur_form());
}

static void nfc_start(void)
{
    s = os_app_alloc(sizeof(*s));
    if (!s) {
        return;
    }
    nfcbeam_pause(); /* the app has NFC to itself: no beam inbox while it runs */
    s_mode = M_MAIN;
    s_shown = false;
    s_stem[0] = '\0';
    s_status[0] = '\0';
    s_main.track = -1;
    reload();
    redraw();
}

static void main_handle(const evt_t *e)
{
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_LIST) {
        open_saved(e->ctl.value);
    } else if ((e->type == EVT_CTL_SELECT && e->ctl.id == ID_READ) ||
               (e->type == EVT_MENU && e->ctl.id == CMD_READ)) {
        if (need_nfc()) {
            s_shown = false;
            wait_open(M_READ, "Read Tag");
        }
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_WRITE) {
        int c = ui_alert(UI_ALERT_CONFIRM, "Write", "What should go on the tag?", "Link|Text|Cancel");
        if (c == 0 || c == 1) {
            write_new(c == 0);
        }
    } else if (e->type == EVT_MENU && (e->ctl.id == CMD_LINK || e->ctl.id == CMD_TEXT)) {
        write_new(e->ctl.id == CMD_LINK);
    }
}

static void tag_handle(const evt_t *e)
{
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_T_SAVE:
            save_as();
            break;
        case ID_T_ACT:
            act_as_tag();
            break;
        case ID_T_COPY:
            if (need_nfc()) {
                s_copy = true;
                wait_open(M_WRITE, "Copy Tag");
            }
            break;
        case ID_T_DONE:
            s_shown = false;
            s_mode = M_MAIN;
            redraw();
            break;
        default:
            break;
        }
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_SAVE_AS) {
        save_as();
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_DELETE) {
        if (s_stem[0]) {
            delete_tag();
        } else {
            ui_alert(UI_ALERT_INFO, "Delete Tag", "This tag is not saved.", "OK");
        }
    }
}

static void nfc_handle(const evt_t *e)
{
    if (!s) {
        return;
    }
    if (e->type == EVT_REDRAW) {
        redraw();
        return;
    }
    if (e->type == EVT_NIL) {
        wait_tick();
        return;
    }
    if (e->type == EVT_NFC) {
        if (s_mode == M_EMULATE && e->ctl.id == HAL_NFC_EV_SELECTED) {
            s_reads++;
            snprintf(s_wstatus, sizeof(s_wstatus), "Read %d time%s", s_reads, s_reads == 1 ? "" : "s");
            ui_form_draw_widget(&s_wait, ID_W_ART);
            ui_form_draw_widget(&s_wait, ID_W_STATUS);
        }
        return;
    }
    if (ui_form_handle(cur_form(), e)) {
        return;
    }
    switch (s_mode) {
    case M_MAIN:
        main_handle(e);
        break;
    case M_TAG:
        tag_handle(e);
        break;
    default:
        if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_W_CANCEL) {
            wait_close();
        }
        break;
    }
}

static void nfc_stop(void)
{
    os_set_timeout(-1);
    hal_nfc_off();
    if (s) {
        nfcbeam_resume();
    }
    s = NULL;
}

const os_app_t nfc_app = {
    .name = "nfc",
    .title = "NFC",
    .start = nfc_start,
    .handle = nfc_handle,
    .stop = nfc_stop,
    .draw_icon = icon_nfc,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_UTILITIES,
};
