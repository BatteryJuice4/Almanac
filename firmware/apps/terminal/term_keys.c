/*
 * term_keys.c — the Terminal's SSH keys (docs/terminal.md "SSH keys"): Connection ▸ SSH
 * Keys... lists them; New makes one on the Almanac, Import copies one from the card,
 * Delete removes one.
 *
 * Keys live in internal flash, /flash/ssh/keys/<name> (the private key, PEM or OpenSSH's
 * format) and <name>.pub (OpenSSH's one-line public key; needed for ECDSA keys). A new key
 * is ECDSA P-256, made on the Almanac: its private half never leaves it, and its public
 * half is also written to the card, PDA/ssh/<name>.pub, to add to the server's
 * ~/.ssh/authorized_keys. Imported keys come from the card's PDA/ssh/ folder, which the
 * Almanac then offers to clear.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/terminal/term_int.h"
#include "hal.h"
#include "os/fs.h"
#include "os/os.h"
#include "ui/theme.h"

#define KEY_DIR "/flash/ssh/keys"
#define CARD_DIR "/sd/PDA/ssh"
#define PRIV_MAX 8192

static bool is_pub(const char *name)
{
    size_t l = strlen(name);
    return l > 4 && !strcmp(name + l - 4, ".pub");
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

int tkeys_list(char names[][24], int max)
{
    int n = 0, dh = hal_fs_dir_open(KEY_DIR);
    if (dh < 0)
        return 0;
    hal_fs_entry_t e;
    while (n < max && hal_fs_dir_read(dh, &e) == 1)
        if (!e.is_dir && !is_pub(e.name) && strlen(e.name) < 24)
            snprintf(names[n++], 24, "%.23s", e.name);
    hal_fs_dir_close(dh);
    qsort(names, (size_t)n, 24, cmp_names);
    return n;
}

/* The first bytes of a file (fs_read_file wants the whole file to fit). */
static int read_head(const char *path, char *buf, int cap)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0)
        return fd;
    int n = hal_fs_read(fd, buf, cap - 1);
    hal_fs_close(fd);
    buf[n > 0 ? n : 0] = 0;
    return n;
}

/* A key's kind, from its public line or its PEM header. */
static const char *key_kind(const char *name)
{
    char path[96], head[48];
    snprintf(path, sizeof(path), KEY_DIR "/%s.pub", name);
    int n = read_head(path, head, sizeof(head));
    if (n > 0) {
        if (!strncmp(head, "ecdsa", 5))
            return "ECDSA";
        if (!strncmp(head, "ssh-rsa", 7))
            return "RSA";
        if (!strncmp(head, "ssh-ed25519", 11))
            return "Ed25519 (no)";
    }
    snprintf(path, sizeof(path), KEY_DIR "/%s", name);
    n = read_head(path, head, sizeof(head));
    if (n <= 0)
        return "?";
    if (strstr(head, "RSA"))
        return "RSA";
    if (strstr(head, " EC "))
        return "ECDSA";
    return "?";
}

/* ---- The form ---------------------------------------------------------------------- */

enum { ID_K_LIST = 1, ID_K_NEW, ID_K_IMPORT, ID_K_DELETE, ID_K_DONE };
static char s_names[TK_MAX][24];
static const char *s_items[TK_MAX];
static ui_list_t s_list = {s_items, 0, -1, 0, NULL};
static bool s_showing;

static void item_draw(int i, ui_rect_t r, bool sel)
{
    ui_color_t c = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const char *k = key_kind(s_names[i]);
    int kw = ui_text_width(&ui_font_small, k);
    ui_text_draw_trunc(&ui_font_std, r.x + 2, r.y, s_names[i], r.w - kw - 8, c);
    ui_text_draw(&ui_font_small, r.x + r.w - kw - 2, r.y + 3, k, c);
}

static ui_widget_t s_w[] = {
    {ID_K_LIST, UI_LIST, 0, {4, 20, 232, 116}, NULL, NULL, 0, &s_list, UI_A_FILL},
    {ID_K_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_K_IMPORT, UI_BUTTON, 0, {50, 220, 50, 18}, "Import", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_K_DELETE, UI_BUTTON, 0, {106, 220, 50, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_K_DONE, UI_BUTTON, 0, {162, 220, 44, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};

static void form_draw(ui_form_t *f);
static ui_form_t s_form = {
    .title = "SSH Keys",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .draw = form_draw,
};

static int s_help_y;
static void help_line(void *ctx, const char *start, int len)
{
    char t[80];
    snprintf(t, sizeof(t), "%.*s", len < 79 ? len : 79, start);
    ui_text_draw(&ui_font_small, 4, s_help_y, t, *(ui_color_t *)ctx);
    s_help_y += 12;
}

static void form_draw(ui_form_t *f)
{
    (void)f;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    const ui_widget_t *l = ui_form_get(&s_form, ID_K_LIST);
    s_help_y = l->r.y + l->r.h + 4;
    ui_text_wrap(&ui_font_small,
                 "New makes a key here and puts its public half on the card as "
                 "PDA/ssh/NAME.pub: add it to the server's ~/.ssh/authorized_keys. Import "
                 "takes a key from the card's PDA/ssh (ECDSA with its .pub, or RSA as PEM). "
                 "Ed25519 keys are not supported.",
                 l->r.w, help_line, &c);
}

static void refresh(void)
{
    int n = tkeys_list(s_names, TK_MAX);
    for (int i = 0; i < n; i++)
        s_items[i] = s_names[i];
    s_list.count = (int16_t)n;
    s_list.draw_item = item_draw;
    if (s_list.sel >= n)
        s_list.sel = (int16_t)(n - 1);
    if (s_list.sel < 0 && n)
        s_list.sel = 0;
    /* the buttons in a row, without gaps for the hidden ones */
    static const uint16_t ids[] = {ID_K_NEW, ID_K_IMPORT, ID_K_DELETE, ID_K_DONE};
    bool vis[] = {n < TK_MAX, n < TK_MAX, n > 0, true};
    int x = 4;
    for (int i = 0; i < 4; i++) {
        ui_widget_t *w = ui_form_get(&s_form, ids[i]);
        ui_form_show(&s_form, ids[i], vis[i]);
        if (vis[i]) {
            w->r.x = (int16_t)x;
            x += w->r.w + 6;
        }
    }
}

void tkeys_start(void)
{
    s_showing = false;
    s_list.sel = -1;
}

void tkeys_open(void)
{
    refresh();
    s_showing = true;
    term_show(&s_form);
}

bool tkeys_showing(void)
{
    return s_showing;
}

static void redraw(void)
{
    refresh();
    ui_form_draw(&s_form);
}

static bool good_name(const char *s)
{
    if (!*s || strlen(s) > 20 || *s == '.')
        return false;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ||
              *s == '-' || *s == '_' || *s == '.'))
            return false;
    return !is_pub(s);
}

static bool exists(const char *name)
{
    char path[96];
    hal_fs_entry_t e;
    snprintf(path, sizeof(path), KEY_DIR "/%s", name);
    return hal_fs_stat(path, &e) == 0;
}

/* ---- New --------------------------------------------------------------------------- */

static void new_key(void)
{
    char name[24] = "almanac";
    for (;;) {
        if (!ui_prompt("New Key", "Name:", name, 21)) {
            redraw();
            return;
        }
        if (!good_name(name))
            ui_alert(UI_ALERT_INFO, "New Key", "Use letters, digits, '-' and '_' (up to 20).",
                     "OK");
        else if (exists(name))
            ui_alert(UI_ALERT_INFO, "New Key", "There is a key with that name already.", "OK");
        else
            break;
    }
    size_t mark = os_app_heap_mark();
    char *priv = os_app_alloc(1024), *pub = os_app_alloc(256);
    char comment[48], path[96];
    snprintf(comment, sizeof(comment), "%s@almanac", name);
    int rc = priv && pub ? tssh_keygen(comment, priv, 1024, pub, 256) : -1;
    if (rc == 0) {
        fs_mkdirs(KEY_DIR);
        snprintf(path, sizeof(path), KEY_DIR "/%s", name);
        rc = fs_write_file(path, priv, (int)strlen(priv));
        snprintf(path, sizeof(path), KEY_DIR "/%s.pub", name);
        if (rc >= 0)
            rc = fs_write_file(path, pub, (int)strlen(pub));
        memset(priv, 0, 1024);
    }
    bool card = false;
    if (rc >= 0) {
        fs_mkdirs(CARD_DIR);
        snprintf(path, sizeof(path), CARD_DIR "/%s.pub", name);
        card = fs_write_file(path, pub, (int)strlen(pub)) >= 0;
    }
    os_app_heap_release(mark);
    char msg[200];
    if (rc < 0)
        snprintf(msg, sizeof(msg), "The key could not be made.");
    else if (card)
        snprintf(msg, sizeof(msg),
                 "Made %s. Its public half is on the card as PDA/ssh/%s.pub: add that line to "
                 "~/.ssh/authorized_keys on each server, then choose the key for the host.",
                 name, name);
    else
        snprintf(msg, sizeof(msg),
                 "Made %s, but its public half could not be written to the card (is one in?).",
                 name);
    ui_alert(rc < 0 ? UI_ALERT_ERROR : UI_ALERT_INFO, "New Key", msg, "OK");
    redraw();
}

/* ---- Import ------------------------------------------------------------------------ */

/* Private keys in the card's PDA/ssh: files starting "-----BEGIN". */
static int card_keys(char names[][24], int max)
{
    int n = 0, dh = hal_fs_dir_open(CARD_DIR);
    if (dh < 0)
        return 0;
    hal_fs_entry_t e;
    while (n < max && hal_fs_dir_read(dh, &e) == 1) {
        if (e.is_dir || is_pub(e.name) || !good_name(e.name) || e.size > PRIV_MAX)
            continue;
        char path[96], head[12];
        snprintf(path, sizeof(path), CARD_DIR "/%s", e.name);
        int k = read_head(path, head, sizeof(head));
        if (k >= 10 && !strncmp(head, "-----BEGIN", 10))
            snprintf(names[n++], 24, "%.23s", e.name);
    }
    hal_fs_dir_close(dh);
    qsort(names, (size_t)n, 24, cmp_names);
    return n;
}

static int copy(const char *from, const char *to, char *buf, int cap)
{
    int n = fs_read_file(from, buf, cap);
    if (n < 0)
        return n;
    int rc = fs_write_file(to, buf, n);
    memset(buf, 0, (size_t)n);
    return rc;
}

static void import_key(void)
{
    static char found[TK_MAX][24];
    static const char *items[TK_MAX];
    int n = card_keys(found, TK_MAX);
    if (!n) {
        ui_alert(UI_ALERT_INFO, "Import Key",
                 "No keys on the card. Put the private key (and for ECDSA its .pub) in the "
                 "card's PDA/ssh folder.",
                 "OK");
        redraw();
        return;
    }
    for (int i = 0; i < n; i++)
        items[i] = found[i];
    ui_list_t l = {items, (int16_t)n, 0, 0, NULL};
    ui_rect_t r = ui_form_get(&s_form, ID_K_IMPORT)->r;
    r.y = (int16_t)(r.y - 4 - 14 * (n < 6 ? n : 6));
    r.w = 120;
    int i = ui_popup_list(&l, r, 6);
    if (i < 0) {
        redraw();
        return;
    }
    const char *name = found[i];
    if (exists(name)) {
        ui_alert(UI_ALERT_INFO, "Import Key", "There is a key with that name already.", "OK");
        redraw();
        return;
    }
    size_t mark = os_app_heap_mark();
    char *buf = os_app_alloc(PRIV_MAX);
    char from[96], to[96];
    fs_mkdirs(KEY_DIR);
    snprintf(from, sizeof(from), CARD_DIR "/%s", name);
    snprintf(to, sizeof(to), KEY_DIR "/%s", name);
    int rc = buf ? copy(from, to, buf, PRIV_MAX) : -1;
    hal_fs_entry_t e;
    bool has_pub = false;
    snprintf(from, sizeof(from), CARD_DIR "/%s.pub", name);
    if (rc >= 0 && hal_fs_stat(from, &e) == 0) {
        snprintf(to, sizeof(to), KEY_DIR "/%s.pub", name);
        has_pub = copy(from, to, buf, 1024) >= 0;
    }
    os_app_heap_release(mark);
    if (rc < 0) {
        ui_alert(UI_ALERT_ERROR, "Import Key", "The key could not be copied.", "OK");
        redraw();
        return;
    }
    char msg[200];
    snprintf(msg, sizeof(msg),
             "%s copied%s. Delete the private key from the card? Anyone with the card could "
             "use it.",
             name, has_pub ? " with its .pub" : "");
    if (ui_alert(UI_ALERT_WARNING, "Import Key", msg, "Delete|Keep") == 0) {
        snprintf(from, sizeof(from), CARD_DIR "/%s", name);
        hal_fs_remove(from);
    }
    redraw();
}

/* ---- Events ------------------------------------------------------------------------ */

void tkeys_handle(const evt_t *e)
{
    if (ui_form_handle(&s_form, e))
        return;
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_K_LIST) {
        s_list.sel = (int16_t)e->ctl.value;
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    switch (e->ctl.id) {
    case ID_K_NEW: new_key(); break;
    case ID_K_IMPORT: import_key(); break;
    case ID_K_DELETE:
        if (s_list.sel >= 0 && s_list.sel < s_list.count) {
            char msg[120], path[64];
            const char *name = s_names[s_list.sel];
            snprintf(msg, sizeof(msg), "Delete the key %s? Hosts using it will ask for a "
                                       "password instead.", name);
            if (ui_alert(UI_ALERT_WARNING, "Delete Key", msg, "Delete|Cancel") == 0) {
                snprintf(path, sizeof(path), KEY_DIR "/%s", name);
                hal_fs_remove(path);
                snprintf(path, sizeof(path), KEY_DIR "/%s.pub", name);
                hal_fs_remove(path);
            }
            redraw();
        }
        break;
    case ID_K_DONE:
        s_showing = false;
        term_show_main();
        break;
    default: break;
    }
}
