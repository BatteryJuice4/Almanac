/*
 * term_hosts.c — the Terminal's saved hosts (docs/terminal.md): /flash/term.json, the
 * Hosts list and the host editor.
 *
 *   {"hosts":[{"name":"Home BBS","type":"telnet","host":"bbs.example","port":23,
 *              "user":"","key":""}],
 *    "telnet_warned":true}
 *
 * In internal flash, like the Wi-Fi and mail settings, so it is not on the card a PC sees.
 * Passwords are never saved (SSH asks each time); SSH keys are imported into flash
 * separately.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/terminal/term_int.h"
#include "hal.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"
#include "ui/draw.h"
#include "ui/theme.h"

#define TERM_FILE "/flash/term.json"

static term_host_t *s_hosts; /* TH_MAX, on the app heap (thosts_start) */
static int s_count;
static bool s_warned;
static ui_form_t *s_open; /* the form showing (list or editor), NULL: neither */

/* ---- The file -------------------------------------------------------------------------- */

static void read_host(json_t *j, term_host_t *h)
{
    memset(h, 0, sizeof(*h));
    h->port = 23;
    if (!json_obj_begin(j))
        return;
    char key[16], v[16];
    int32_t n;
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "name"))
            json_get_str(j, h->name, sizeof(h->name));
        else if (!strcmp(key, "host"))
            json_get_str(j, h->host, sizeof(h->host));
        else if (!strcmp(key, "user"))
            json_get_str(j, h->user, sizeof(h->user));
        else if (!strcmp(key, "key"))
            json_get_str(j, h->key, sizeof(h->key));
        else if (!strcmp(key, "port") && json_get_int(j, &n))
            h->port = n > 0 && n < 65536 ? (uint16_t)n : 23;
        else if (!strcmp(key, "type") && json_get_str(j, v, sizeof(v)))
            h->type = !strcmp(v, "ssh") ? TH_SSH : TH_TELNET;
        else
            json_skip(j);
    }
}

void thosts_start(void)
{
    s_hosts = os_app_alloc(sizeof(term_host_t) * TH_MAX);
    s_count = 0;
    s_open = NULL;
}

void thosts_load(void)
{
    s_count = 0;
    s_warned = false;
    if (!s_hosts)
        return;
    enum { TEXT_MAX = 4096 };
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc(TEXT_MAX);
    int len = text ? fs_read_file(TERM_FILE, text, TEXT_MAX) : -1;
    if (len <= 0) {
        os_app_heap_release(mark);
        return;
    }
    json_t j;
    json_init(&j, text, (size_t)len);
    if (!json_obj_begin(&j))
        return;
    char key[24];
    bool b;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "hosts") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                if (s_count >= TH_MAX) {
                    json_skip(&j);
                    continue;
                }
                read_host(&j, &s_hosts[s_count]);
                if (s_hosts[s_count].host[0])
                    s_count++;
            }
        } else if (!strcmp(key, "telnet_warned") && json_get_bool(&j, &b)) {
            s_warned = b;
        } else {
            json_skip(&j);
        }
    }
    if (j.err)
        s_count = 0;
    os_app_heap_release(mark);
}

int thosts_save(void)
{
    fs_writer_t w;
    int rc = fs_writer_open(&w, TERM_FILE);
    if (rc < 0)
        return rc;
    fs_writer_puts(&w, "{\"hosts\":[");
    for (int i = 0; i < s_count; i++) {
        const term_host_t *h = &s_hosts[i];
        fs_writer_puts(&w, i ? ",\n {\"name\":" : "\n {\"name\":");
        json_write_str(&w, h->name);
        fs_writer_printf(&w, ",\"type\":\"%s\",\"host\":", h->type == TH_SSH ? "ssh" : "telnet");
        json_write_str(&w, h->host);
        fs_writer_printf(&w, ",\"port\":%u,\"user\":", h->port);
        json_write_str(&w, h->user);
        fs_writer_puts(&w, ",\"key\":");
        json_write_str(&w, h->key);
        fs_writer_puts(&w, "}");
    }
    fs_writer_printf(&w, "],\n\"telnet_warned\":%s}\n", s_warned ? "true" : "false");
    return fs_writer_commit(&w);
}

int thosts_count(void)
{
    return s_count;
}

term_host_t *thosts_get(int i)
{
    return i >= 0 && i < s_count ? &s_hosts[i] : NULL;
}

bool thosts_flag(const char *name)
{
    return !strcmp(name, "telnet_warned") && s_warned;
}

void thosts_set_flag(const char *name, bool on)
{
    if (!strcmp(name, "telnet_warned")) {
        s_warned = on;
        thosts_save();
    }
}

/* ---- The Hosts list -------------------------------------------------------------------- */

enum {
    ID_H_LIST = 1,
    ID_H_CONNECT,
    ID_H_NEW,
    ID_H_EDIT,
    ID_H_DONE,
    ID_H_HINT,
};
static const char *s_items[TH_MAX];
static ui_list_t s_list = {s_items, 0, -1, 0, NULL};
static void item_draw(int i, ui_rect_t r, bool sel);

static ui_widget_t s_list_w[] = {
    {ID_H_LIST, UI_LIST, 0, {4, 20, 232, 176}, NULL, NULL, 0, &s_list, UI_A_FILL},
    {ID_H_HINT, UI_LABEL, 0, {4, 200, 232, 12}, "", &ui_font_small, 0, NULL, UI_A_BOTTOM},
    {ID_H_CONNECT, UI_BUTTON, 0, {4, 220, 56, 18}, "Connect", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_H_NEW, UI_BUTTON, 0, {66, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_H_EDIT, UI_BUTTON, 0, {112, 220, 36, 18}, "Edit", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_H_DONE, UI_BUTTON, 0, {154, 220, 52, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_list_form = {
    .title = "Hosts",
    .widgets = s_list_w,
    .count = (int)(sizeof(s_list_w) / sizeof(s_list_w[0])),
};

/* Two parts: the name, and "Telnet host:port" on the right. */
static void item_draw(int i, ui_rect_t r, bool sel)
{
    const term_host_t *h = &s_hosts[i];
    ui_color_t c = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    char right[96];
    snprintf(right, sizeof(right), "%s %s", h->type == TH_SSH ? "SSH" : "Telnet", h->host);
    int rw = ui_text_width(&ui_font_small, right);
    if (rw > r.w / 2)
        rw = r.w / 2;
    ui_text_draw_trunc(&ui_font_std, r.x + 2, r.y, h->name[0] ? h->name : h->host,
                       r.w - rw - 8, c);
    ui_text_draw_trunc(&ui_font_small, r.x + r.w - rw - 2, r.y + 3, right, rw, c);
}


static void list_refresh(void)
{
    for (int i = 0; i < s_count; i++)
        s_items[i] = s_hosts[i].name;
    s_list.count = (int16_t)s_count;
    s_list.draw_item = item_draw;
    if (s_list.sel >= s_count)
        s_list.sel = s_count - 1;
    if (s_list.sel < 0 && s_count)
        s_list.sel = 0;
    ui_form_get(&s_list_form, ID_H_HINT)->text =
        s_count ? "Choose a host, then Connect." : "No hosts yet. Tap New to add one.";
    /* the buttons in a row, without gaps for the hidden ones */
    static const uint16_t ids[] = {ID_H_CONNECT, ID_H_NEW, ID_H_EDIT, ID_H_DONE};
    bool vis[] = {s_count > 0, s_count < TH_MAX, s_count > 0, true};
    int x = 4;
    for (int i = 0; i < 4; i++) {
        ui_widget_t *w = ui_form_get(&s_list_form, ids[i]);
        ui_form_show(&s_list_form, ids[i], vis[i]);
        if (vis[i]) {
            w->r.x = (int16_t)x;
            x += w->r.w + 6;
        }
    }
}

void thosts_open(void)
{
    thosts_load();
    list_refresh();
    s_open = &s_list_form;
    term_show(&s_list_form);
}

bool thosts_showing(void)
{
    return s_open != NULL;
}

/* ---- The editor ------------------------------------------------------------------------ */

enum {
    ID_E_NAME = 1,
    ID_E_TYPE,
    ID_E_HOST,
    ID_E_PORT,
    ID_E_USER,
    ID_E_KEY,
    ID_E_OK,
    ID_E_CANCEL,
    ID_E_DELETE,
    ID_E_LABELS, /* +i */
};
static char e_name[24], e_host[64], e_port[6], e_user[32];
static ui_field_t e_name_f = {e_name, sizeof(e_name), 0, 0, 0, false, true, 0};
static ui_field_t e_host_f = {
    .buf = e_host, .cap = sizeof(e_host), .editable = true, .no_words = true};
static ui_field_t e_port_f = {
    .buf = e_port, .cap = sizeof(e_port), .editable = true, .no_words = true};
static ui_field_t e_user_f = {
    .buf = e_user, .cap = sizeof(e_user), .editable = true, .no_words = true};
static const char *const s_type_items[] = {"Telnet", "SSH"};
static ui_list_t s_type_list = {s_type_items, 2, 0, 0, NULL};
static char s_key_names[TK_MAX][24];
static const char *s_key_items[TK_MAX + 1] = {"None (password)"};
static ui_list_t s_key_list = {s_key_items, 1, 0, 0, NULL};
static int s_edit_i; /* -1: new */
static char e_title[16];

#define ER(i) (22 + (i) * 20)
#define EL(i, t)                                                                                   \
    {(uint16_t)(ID_E_LABELS + (i)), UI_LABEL, UI_F_RIGHT, {2, ER(i) + 1, 66, 12}, t,           \
     &ui_font_bold, 0, NULL}

static ui_widget_t s_edit_w[] = {
    EL(0, "Name:"),
    {ID_E_NAME, UI_FIELD, 0, {72, ER(0), 164, 14}, NULL, NULL, 0, &e_name_f, UI_A_WIDE},
    EL(1, "Type:"),
    {ID_E_TYPE, UI_POPUP, 0, {72, ER(1) - 1, 80, 16}, "Telnet", NULL, 0, &s_type_list},
    EL(2, "Host:"),
    {ID_E_HOST, UI_FIELD, 0, {72, ER(2), 164, 14}, NULL, NULL, 0, &e_host_f, UI_A_WIDE},
    EL(3, "Port:"),
    {ID_E_PORT, UI_FIELD, 0, {72, ER(3), 50, 14}, NULL, NULL, 0, &e_port_f},
    EL(4, "User:"),
    {ID_E_USER, UI_FIELD, 0, {72, ER(4), 164, 14}, NULL, NULL, 0, &e_user_f, UI_A_WIDE},
    EL(5, "Key:"),
    {ID_E_KEY, UI_POPUP, 0, {72, ER(5) - 1, 140, 16}, "None (password)", NULL, 0, &s_key_list},
    {ID_E_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_CANCEL, UI_BUTTON, 0, {46, 220, 46, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_DELETE, UI_BUTTON, 0, {98, 220, 50, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

static int s_note_y;
static void note_line(void *ctx, const char *start, int len)
{
    char t[80];
    snprintf(t, sizeof(t), "%.*s", len < 79 ? len : 79, start);
    ui_text_draw(&ui_font_small, 4, s_note_y, t, *(ui_color_t *)ctx);
    s_note_y += 12;
}

static void edit_draw(ui_form_t *f)
{
    (void)f;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    bool ssh = s_type_list.sel == TH_SSH;
    s_note_y = (ssh ? ER(6) : ER(5)) + 6;
    ui_text_wrap(&ui_font_small,
                 ssh ? "SSH is encrypted. Without a key the password is asked each time and "
                       "never saved; leave User empty to be asked for it too. Keys: "
                       "Connection > SSH Keys."
                     : "Telnet is not encrypted: anything you type, passwords too, can be read "
                       "on the way. User and Key are for SSH.",
                 ui_fb_width() - 8, note_line, &c);
}

static ui_form_t s_edit_form = {
    .title = e_title,
    .widgets = s_edit_w,
    .count = (int)(sizeof(s_edit_w) / sizeof(s_edit_w[0])),
    .draw = edit_draw,
};

static void field_load(ui_field_t *f, const char *text)
{
    if (text != f->buf)
        snprintf(f->buf, f->cap, "%s", text);
    f->len = (uint16_t)strlen(f->buf);
    f->cursor = f->len;
    f->top = 0;
}

static void set_key(int k)
{
    s_key_list.sel = (int16_t)k;
    ui_form_get(&s_edit_form, ID_E_KEY)->text = s_key_items[k];
}

static void set_type(int t)
{
    s_type_list.sel = (int16_t)t;
    ui_form_get(&s_edit_form, ID_E_TYPE)->text = s_type_items[t];
    ui_form_show(&s_edit_form, ID_E_KEY, t == TH_SSH);
    ui_form_show(&s_edit_form, ID_E_LABELS + 5, t == TH_SSH);
}

static void edit_open(int i)
{
    term_host_t blank = {.port = 23};
    const term_host_t *h = i >= 0 ? &s_hosts[i] : &blank;
    s_edit_i = i;
    snprintf(e_title, sizeof(e_title), "%s", i < 0 ? "New Host" : "Edit Host");
    field_load(&e_name_f, h->name);
    field_load(&e_host_f, h->host);
    snprintf(e_port, sizeof(e_port), "%u", h->port);
    field_load(&e_port_f, e_port);
    field_load(&e_user_f, h->user);
    int nk = tkeys_list(s_key_names, TK_MAX), k = 0;
    for (int j = 0; j < nk; j++) {
        s_key_items[j + 1] = s_key_names[j];
        if (!strcmp(s_key_names[j], h->key))
            k = j + 1;
    }
    s_key_list.count = (int16_t)(nk + 1);
    set_key(k);
    set_type(h->type);
    ui_form_show(&s_edit_form, ID_E_DELETE, i >= 0);
    s_edit_form.focus = 0;
    ui_form_set_focus(&s_edit_form, i < 0 ? ID_E_NAME : 0);
    s_open = &s_edit_form;
    term_show(&s_edit_form);
}

static void back_to_list(void)
{
    list_refresh();
    s_open = &s_list_form;
    term_show(&s_list_form);
}

static void edit_ok(void)
{
    /* host names: letters, digits, '.', '-' (and ':' for an IPv6 address) */
    const char *host = e_host;
    while (*host == ' ')
        host++;
    bool ok = *host != 0;
    for (const char *p = host; *p && ok; p++)
        ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
             *p == '.' || *p == '-' || *p == ':' || *p == '_';
    long port = strtol(e_port, NULL, 10);
    if (!ok) {
        ui_alert(UI_ALERT_INFO, "Host", "Enter a host name (like bbs.example.org) or an address.",
                 "OK");
        ui_form_draw(&s_edit_form);
        return;
    }
    if (port < 1 || port > 65535) {
        ui_alert(UI_ALERT_INFO, "Host", "The port is a number from 1 to 65535.", "OK");
        ui_form_draw(&s_edit_form);
        return;
    }
    term_host_t h = {0};
    if (s_edit_i >= 0)
        h = s_hosts[s_edit_i];
    snprintf(h.host, sizeof(h.host), "%s", host);
    snprintf(h.name, sizeof(h.name), "%.23s", e_name[0] ? e_name : host);
    snprintf(h.user, sizeof(h.user), "%s", e_user);
    h.port = (uint16_t)port;
    h.type = (uint8_t)s_type_list.sel;
    snprintf(h.key, sizeof(h.key), "%s",
             h.type == TH_SSH && s_key_list.sel > 0 ? s_key_items[s_key_list.sel] : "");
    int at = s_edit_i;
    if (!s_hosts)
        return;
    if (at < 0) {
        if (s_count >= TH_MAX)
            return;
        at = s_count++;
    }
    s_hosts[at] = h;
    s_list.sel = (int16_t)at;
    if (thosts_save() < 0)
        ui_alert(UI_ALERT_ERROR, "Host", "The host could not be saved.", "OK");
    back_to_list();
}

/* ---- Events ---------------------------------------------------------------------------- */

static void connect(int i)
{
    const term_host_t *h = thosts_get(i);
    if (!h)
        return;
    if (h->type == TH_TELNET && !s_warned) {
        int b = ui_alert(UI_ALERT_WARNING, "Telnet",
                         "Telnet is not encrypted: what you type, passwords too, can be read "
                         "on the way. Connect anyway?",
                         "Connect|Cancel");
        if (b != 0) {
            ui_form_draw(&s_list_form);
            return;
        }
        thosts_set_flag("telnet_warned", true);
    }
    term_host_t copy = *h;
    s_open = NULL;
    term_show_main();
    tnet_connect(&copy);
}

static void list_handle(const evt_t *e)
{
    if (ui_form_handle(&s_list_form, e))
        return;
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_H_LIST) {
        s_list.sel = (int16_t)e->ctl.value;
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    switch (e->ctl.id) {
    case ID_H_CONNECT: connect(s_list.sel); break;
    case ID_H_NEW: edit_open(-1); break;
    case ID_H_EDIT:
        if (s_list.sel >= 0)
            edit_open(s_list.sel);
        break;
    case ID_H_DONE:
        s_open = NULL;
        term_show_main();
        break;
    default: break;
    }
}

static void edit_handle(const evt_t *e)
{
    if (ui_form_handle(&s_edit_form, e))
        return;
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_E_KEY) {
        if (e->ctl.value >= 0)
            set_key(e->ctl.value);
        ui_form_draw(&s_edit_form);
        return;
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_E_TYPE && e->ctl.value >= 0) {
        int t = e->ctl.value;
        /* the usual port for the type, unless one was chosen */
        long port = strtol(e_port, NULL, 10);
        if (port == 23 || port == 22 || port == 0) {
            snprintf(e_port, sizeof(e_port), "%d", t == TH_SSH ? 22 : 23);
            field_load(&e_port_f, e_port);
        }
        set_type(t);
        ui_form_draw(&s_edit_form);
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    if (e->ctl.id == ID_E_OK) {
        edit_ok();
    } else if (e->ctl.id == ID_E_CANCEL) {
        back_to_list();
    } else if (e->ctl.id == ID_E_DELETE && s_edit_i >= 0) {
        char msg[80];
        snprintf(msg, sizeof(msg), "Delete %s?", s_hosts[s_edit_i].name);
        if (ui_alert(UI_ALERT_WARNING, "Delete Host", msg, "Delete|Cancel") == 0) {
            memmove(&s_hosts[s_edit_i], &s_hosts[s_edit_i + 1],
                    sizeof(s_hosts[0]) * (size_t)(s_count - s_edit_i - 1));
            s_count--;
            thosts_save();
            back_to_list();
        } else {
            ui_form_draw(&s_edit_form);
        }
    }
}

void thosts_handle(const evt_t *e)
{
    if (s_open == &s_list_form)
        list_handle(e);
    else if (s_open == &s_edit_form)
        edit_handle(e);
}
