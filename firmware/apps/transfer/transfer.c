/*
 * transfer.c — File Transfer: files between a computer and the memory card over SFTP, in the
 * way of a desktop file-transfer program (docs/transfer.md; user, 2026-12-21).
 *
 * The site popup and Connect at the top; three tabs: Card (the card's folders), Computer (the
 * computer's, once connected) and Queue (what is being sent and what waits). A folder opens
 * with a tap; the path popup goes back up. Upload sends the card's chosen file or folder into
 * the computer's folder shown; Download brings the computer's chosen one into the card's
 * folder shown. Folders go with everything in them. Transfers run one after the other while
 * the screen still answers; the Queue tab shows each one's progress, and Cancel stops one.
 * A name already there is asked about (Replace, Replace All, Skip). Holding a row gives its
 * other commands: Rename, Delete, New Folder on the computer.
 *
 * Sites (computers) are kept in /flash/transfer.json (xfer_sites.c), without passwords; the
 * computer needs an SSH server with SFTP (Linux and macOS have one; Windows: OpenSSH Server).
 * Untested on hardware.
 */
#include "apps/transfer/transfer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "apps/transfer/xfer.h"
#include "hal.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/toast.h"

#define ROOT       "/sd"
#define ENTS_MAX   1000
#define QUEUE_MAX  256
#define CRUMBS     12

enum { TAB_CARD, TAB_PC, TAB_QUEUE };
enum { Q_GET, Q_PUT, Q_GETDIR, Q_PUTDIR };
enum { QS_WAIT, QS_RUN, QS_DONE, QS_FAIL, QS_SKIP, QS_CANCEL };
/* What the session does for the screens (beside the queue), one at a time */
enum { UJ_NONE, UJ_HOME, UJ_LIST, UJ_MKDIR, UJ_RENAME, UJ_DELETE };

typedef struct {
    uint8_t kind, state;
    char remote[XF_PATH_MAX];
    char local[HAL_FS_PATH_MAX];
    uint64_t size;
    char why[40];
} xq_t;

typedef struct {
    xf_site_t sites[XF_SITES_MAX];
    int nsites;
    int site; /* chosen, -1 none */
    const char *site_items[XF_SITES_MAX + 1];
    xf_ent_t *card, *pc, *tmp; /* ENTS_MAX each */
    int ncard, npc, ntmp;
    const char **card_names, **pc_names; /* for the list's find-as-you-type */
    xq_t *q;
    int nq, qrun; /* qrun: the item running, -1 none */
    char pc_cwd[XF_PATH_MAX];
    bool pc_listed, pc_stale;
    /* the screen job waiting or running */
    int uj, uj_run;
    char uj_a[XF_PATH_MAX], uj_b[XF_PATH_MAX];
    bool replace_all;
    char crumb_txt[CRUMBS][HAL_FS_NAME_MAX];
    const char *crumbs[CRUMBS];
    int ncrumbs;
    char status[48];
    char send_label[16];
    uint64_t last_status_ms;
    /* the site editor */
    char e_name[24], e_host[HAL_NET_HOST_MAX], e_port[6], e_user[32], e_folder[96];
    char key_names[16][24];
    const char *key_items[17];
    int edit_i;
    char e_title[64];
} xf_t;

static xf_t *s;
static char s_card_cwd[HAL_FS_PATH_MAX] = ROOT; /* kept across visits */
static int s_tab;
static int s_last_site = -1;

enum {
    ID_SITE = 1,
    ID_CONNECT,
    ID_TAB_CARD,
    ID_TAB_PC,
    ID_TAB_QUEUE,
    ID_PATH,
    ID_LIST,
    ID_UP,
    ID_SEND,
    ID_STATUS,
    ID_HINT,
};
enum {
    CMD_CONNECT = 1,
    CMD_DISCONNECT,
    CMD_NEW_SITE,
    CMD_EDIT_SITE,
    CMD_SEND,
    CMD_NEWDIR,
    CMD_RENAME,
    CMD_DELETE,
    CMD_REFRESH,
    CMD_CANCEL_ALL,
    CMD_CLEAR,
};

static void draw_row(int i, ui_rect_t r, bool sel);
static ui_list_t s_list = {NULL, 0, -1, 0, draw_row};
static ui_list_t s_site_list = {NULL, 0, 0, 0, NULL};
static ui_list_t s_crumb_list = {NULL, 0, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_SITE, UI_POPUP, 0, {2, 18, 150, 16}, "New Site...", NULL, 0, &s_site_list, UI_A_WIDE},
    {ID_CONNECT, UI_BUTTON, 0, {156, 18, 82, 16}, "Connect", NULL, 0, NULL, UI_A_RIGHT},
    {ID_TAB_CARD, UI_PUSH, 0, {2, 37, 78, 15}, "Card", NULL, 1, NULL, 0, UI_S_PUSH_SEGMENT},
    {ID_TAB_PC, UI_PUSH, 0, {79, 37, 82, 15}, "Computer", NULL, 1, NULL, 0, UI_S_PUSH_SEGMENT},
    {ID_TAB_QUEUE, UI_PUSH, 0, {160, 37, 78, 15}, "Queue", NULL, 1, NULL, 0, UI_S_PUSH_SEGMENT},
    {ID_PATH, UI_POPUP, 0, {2, 55, 236, 16}, "Card", NULL, 0, &s_crumb_list, UI_A_WIDE},
    {ID_LIST, UI_LIST, UI_F_HOLD, {0, 73, 240, 145}, NULL, NULL, 0, &s_list, UI_A_FILL},
    {ID_HINT, UI_LABEL, UI_F_HIDDEN, {8, 80, 224, 130}, "", NULL, 0, NULL, UI_A_FILL, UI_S_LABEL_WRAP},
    {ID_UP, UI_BUTTON, 0, {2, 222, 28, 16}, "Up", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SEND, UI_BUTTON, 0, {34, 222, 70, 16}, "Upload", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STATUS, UI_LABEL, UI_F_RIGHT, {108, 225, 128, 11}, "", &ui_font_small, 0, NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_site_items[] = {
    {CMD_CONNECT, "Connect", 'C'},
    {CMD_DISCONNECT, "Disconnect", 'D'},
    {0, NULL, 0},
    {CMD_NEW_SITE, "New Site...", 'N'},
    {CMD_EDIT_SITE, "Edit Site...", 'E'},
};
static const ui_menu_item_t s_file_items[] = {
    {CMD_SEND, "Upload / Download", 'U'},
    {CMD_NEWDIR, "New Folder...", 'F'},
    {CMD_RENAME, "Rename...", 'R'},
    {CMD_DELETE, "Delete...", 0},
    {0, NULL, 0},
    {CMD_REFRESH, "Refresh", 'L'},
};
static const ui_menu_item_t s_queue_items[] = {
    {CMD_CANCEL_ALL, "Cancel All", 0},
    {CMD_CLEAR, "Clear Finished", 0},
};
static const ui_menu_t s_menus[] = {
    {"Site", s_site_items, 5}, {"File", s_file_items, 6}, {"Queue", s_queue_items, 2}};
static const ui_menubar_t s_menubar = {s_menus, 3};

static ui_form_t s_form = {
    .title = "SFTP",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

/* ---- Helpers ---------------------------------------------------------------------------- */

static void size_text(uint64_t b, char *out, int cap)
{
    if (b < 1024) {
        snprintf(out, (size_t)cap, "%lu B", (unsigned long)b);
    } else if (b < 1024u * 1024u) {
        snprintf(out, (size_t)cap, "%lu KB", (unsigned long)((b + 1023) / 1024));
    } else {
        unsigned long t = (unsigned long)((b * 10 + 1024 * 1024 / 2) / (1024 * 1024));
        snprintf(out, (size_t)cap, "%lu.%lu MB", t / 10, t % 10);
    }
}

static bool connected(void)
{
    return xs_state() == XS_READY;
}

static const char *base_name(const char *p)
{
    const char *b = strrchr(p, '/');
    return b ? b + 1 : p;
}

/* dir + "/" + name into out; false if too long. */
static bool join(char *out, size_t cap, const char *dir, const char *name)
{
    size_t dl = strlen(dir);
    int n = snprintf(out, cap, "%s%s%s", dir, dl && dir[dl - 1] == '/' ? "" : "/", name);
    return n > 0 && (size_t)n < cap;
}

static int cmp_ent(const void *a, const void *b)
{
    const xf_ent_t *x = a, *y = b;
    if (x->dir != y->dir)
        return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static bool name_ok(const char *n)
{
    if (!n[0] || !strcmp(n, ".") || !strcmp(n, ".."))
        return false;
    for (const char *p = n; *p; p++)
        if (*p == '/' || *p == '\\' || *p == ':' || *p == '*' || *p == '?' || *p == '"' ||
            *p == '<' || *p == '>' || *p == '|')
            return false;
    return true;
}

static xf_ent_t *chosen(void)
{
    if (s_list.sel < 0)
        return NULL;
    if (s_tab == TAB_CARD && s_list.sel < s->ncard)
        return &s->card[s_list.sel];
    if (s_tab == TAB_PC && s_list.sel < s->npc)
        return &s->pc[s_list.sel];
    return NULL;
}

/* ---- The status line -------------------------------------------------------------------- */

static int waiting(void)
{
    int n = 0;
    for (int i = 0; i < s->nq; i++)
        n += s->q[i].state == QS_WAIT || s->q[i].state == QS_RUN;
    return n;
}

static void status_text(char *out, int cap)
{
    int st = xs_state();
    if (st == XS_CONNECTING) {
        snprintf(out, (size_t)cap, "%s", tr("Connecting..."));
        return;
    }
    if (st == XS_LOGIN) {
        snprintf(out, (size_t)cap, "%s", tr("Logging in..."));
        return;
    }
    if (s->qrun >= 0) {
        uint64_t done, total;
        xs_progress(&done, &total);
        if (!total)
            total = s->q[s->qrun].size;
        int left = waiting();
        char sz[16];
        if (total)
            snprintf(sz, sizeof(sz), "%d%%", (int)(done * 100 / (total ? total : 1)));
        else
            size_text(done, sz, sizeof(sz));
        snprintf(out, (size_t)cap, left > 1 ? tr("%s, %d to go") : "%s", sz, left);
        return;
    }
    if (s_tab == TAB_PC && !connected()) {
        out[0] = 0;
        return;
    }
    int n = s_tab == TAB_CARD ? s->ncard : s_tab == TAB_PC ? s->npc : s->nq;
    snprintf(out, (size_t)cap, n == 1 ? tr("1 item") : tr("%d items"), n);
}

static void set_status(bool draw)
{
    status_text(s->status, sizeof(s->status));
    ui_form_get(&s_form, ID_STATUS)->text = s->status;
    if (draw)
        ui_form_draw_widget(&s_form, ID_STATUS);
    s->last_status_ms = hal_time_ms();
}

/* ---- The lists -------------------------------------------------------------------------- */

static void set_crumbs(void)
{
    s->ncrumbs = 0;
    if (s_tab == TAB_CARD) {
        snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%s", tr("Card"));
        const char *p = s_card_cwd + strlen(ROOT);
        while (*p == '/' && s->ncrumbs < CRUMBS) {
            const char *e = strchr(p + 1, '/');
            int n = e ? (int)(e - p - 1) : (int)strlen(p + 1);
            snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%.*s", n, p + 1);
            p = e ? e : p + strlen(p);
        }
    } else if (s_tab == TAB_PC) {
        snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%s",
                 connected() && s->pc_cwd[0] ? "/" : tr("Not connected"));
        const char *p = s->pc_cwd;
        while (*p == '/' && p[1] && s->ncrumbs < CRUMBS) {
            const char *e = strchr(p + 1, '/');
            int n = e ? (int)(e - p - 1) : (int)strlen(p + 1);
            snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%.*s", n, p + 1);
            p = e ? e : p + strlen(p);
        }
    } else {
        snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%s", tr("Transfers"));
    }
    /* the popup lists the folders above, deepest first; it shows the current one */
    for (int i = 0; i < s->ncrumbs; i++)
        s->crumbs[i] = s->crumb_txt[s->ncrumbs - 1 - i];
    s_crumb_list.items = s->crumbs;
    s_crumb_list.count = (int16_t)s->ncrumbs;
    s_crumb_list.sel = 0;
    ui_form_get(&s_form, ID_PATH)->text = s->crumbs[0];
}

static void load_card(void)
{
    s->ncard = 0;
    int dh = hal_fs_dir_open(s_card_cwd);
    if (dh < 0 && strcmp(s_card_cwd, ROOT)) {
        snprintf(s_card_cwd, sizeof(s_card_cwd), "%s", ROOT);
        dh = hal_fs_dir_open(s_card_cwd);
    }
    if (dh >= 0) {
        hal_fs_entry_t e;
        while (s->ncard < ENTS_MAX && hal_fs_dir_read(dh, &e) == 1) {
            if (e.name[0] == '.')
                continue;
            xf_ent_t *f = &s->card[s->ncard++];
            snprintf(f->name, sizeof(f->name), "%s", e.name);
            f->size = e.size;
            f->mtime = e.mtime;
            f->dir = e.is_dir;
        }
        hal_fs_dir_close(dh);
    }
    qsort(s->card, (size_t)s->ncard, sizeof(xf_ent_t), cmp_ent);
    for (int i = 0; i < s->ncard; i++)
        s->card_names[i] = s->card[i].name;
}

static void fill(const char *keep)
{
    bool queue = s_tab == TAB_QUEUE;
    int n = s_tab == TAB_CARD ? s->ncard : s_tab == TAB_PC ? s->npc : s->nq;
    s_list.items = s_tab == TAB_CARD ? s->card_names : s_tab == TAB_PC ? s->pc_names : NULL;
    s_list.count = (int16_t)n;
    s_list.sel = -1;
    if (keep && !queue) {
        const xf_ent_t *e = s_tab == TAB_CARD ? s->card : s->pc;
        for (int i = 0; i < n; i++)
            if (!strcmp(e[i].name, keep))
                s_list.sel = (int16_t)i;
    }
    if (s_list.top >= n)
        s_list.top = 0;
    /* the hint where there is nothing to list */
    const char *hint = NULL;
    if (s_tab == TAB_PC && !connected())
        hint = s->nsites ? tr("Choose a computer above and Connect. It needs an SSH server with SFTP "
                              "(Linux and macOS have one; on Windows, OpenSSH Server).")
                         : tr("Add a computer with New Site... in the popup above. It needs an SSH "
                              "server with SFTP (Linux and macOS have one; on Windows, OpenSSH Server).");
    else if (queue && !n)
        hint = tr("Nothing is being sent. Upload and Download put files here.");
    ui_widget_t *hw = ui_form_get(&s_form, ID_HINT);
    hw->text = hint ? hint : "";
    ui_form_show(&s_form, ID_HINT, hint != NULL);
    ui_form_show(&s_form, ID_LIST, hint == NULL);
    set_crumbs();
    /* the bottom button for the tab */
    snprintf(s->send_label, sizeof(s->send_label), "%s",
             s_tab == TAB_CARD ? "Upload" : s_tab == TAB_PC ? "Download" : "Cancel");
    ui_form_get(&s_form, ID_SEND)->text = s->send_label;
    ui_form_show(&s_form, ID_SEND, s_tab == TAB_CARD || (s_tab == TAB_PC && connected()) ||
                                       (s_tab == TAB_QUEUE && waiting()));
    ui_form_show(&s_form, ID_UP, s_tab == TAB_CARD || (s_tab == TAB_PC && connected()));
    ui_form_get(&s_form, ID_CONNECT)->text = xs_state() == XS_OFF ? "Connect" : "Disconnect";
    ui_form_set_on(&s_form, (uint16_t)(ID_TAB_CARD + s_tab), true);
    set_status(false);
}

static void show(const char *keep)
{
    if (s_tab == TAB_CARD)
        load_card();
    fill(keep);
    ui_form_draw(&s_form);
}

static void draw_icon(int x, int y, bool dir, ui_color_t fg)
{
    if (dir) { /* a folder: a tab and a body */
        ui_fb_rect(x, y + 2, 11, 7, fg);
        ui_fb_hline(x, y + 1, 5, fg);
        ui_fb_vline(x + 5, y + 1, 1, fg);
    } else { /* a page with a folded corner */
        ui_fb_rect(x + 2, y, 8, 9, fg);
        ui_fb_hline(x + 7, y + 2, 3, fg);
        ui_fb_vline(x + 7, y, 3, fg);
    }
}

/* An arrow down (into the card) or up (to the computer). */
static void draw_arrow(int x, int y, bool down, ui_color_t fg)
{
    ui_fb_vline(x + 4, y, 9, fg);
    for (int i = 1; i <= 3; i++) {
        int yy = down ? y + 8 - i : y + i;
        ui_fb_hline(x + 4 - i, yy, 2 * i + 1, fg);
    }
}

static void draw_row(int i, ui_rect_t r, bool sel)
{
    ui_color_t bg = ui_role(sel ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    int y = r.y + (r.h - 9) / 2, x = r.x + 4;
    int ty = r.y + (r.h - ui_font_std.height) / 2;
    char right[24];
    const char *name;
    if (s_tab == TAB_QUEUE) {
        const xq_t *q = &s->q[i];
        bool down = q->kind == Q_GET || q->kind == Q_GETDIR;
        draw_arrow(x + 1, y, down, fg);
        name = base_name(down ? q->remote : q->local);
        switch (q->state) {
        case QS_WAIT: snprintf(right, sizeof(right), "%s", tr("Waiting")); break;
        case QS_RUN: {
            uint64_t done, total;
            xs_progress(&done, &total);
            if (!total)
                total = q->size;
            if (q->kind == Q_GETDIR || q->kind == Q_PUTDIR || !total)
                snprintf(right, sizeof(right), "%s", tr("Sending"));
            else
                snprintf(right, sizeof(right), "%d%%", (int)(done * 100 / total));
            break;
        }
        case QS_DONE: snprintf(right, sizeof(right), "%s", tr("Done")); break;
        case QS_FAIL: snprintf(right, sizeof(right), "%s", tr("Failed")); break;
        case QS_SKIP: snprintf(right, sizeof(right), "%s", tr("Skipped")); break;
        default: snprintf(right, sizeof(right), "%s", tr("Cancelled")); break;
        }
    } else {
        const xf_ent_t *f = s_tab == TAB_CARD ? &s->card[i] : &s->pc[i];
        draw_icon(x, y, f->dir, fg);
        name = f->name;
        if (f->dir)
            snprintf(right, sizeof(right), ">");
        else
            size_text(f->size, right, sizeof(right));
    }
    int rw = ui_text_width(&ui_font_small, right);
    ui_text_draw_trunc(&ui_font_std, x + 16, ty, name, r.w - 26 - rw - 6, fg);
    ui_text_draw(&ui_font_small, r.x + r.w - rw - 4, r.y + (r.h - ui_font_small.height) / 2, right, fg);
}

/* ---- Jobs: the screens' and the queue's, one at a time ------------------------------------ */

static void run_next(void);

/* A job for the screens: run now, or after the transfer that is running. */
static void screen_job(int uj, const char *a, const char *b)
{
    s->uj = uj;
    snprintf(s->uj_a, sizeof(s->uj_a), "%s", a ? a : "");
    snprintf(s->uj_b, sizeof(s->uj_b), "%s", b ? b : "");
    run_next();
}

static void list_pc(void)
{
    if (connected())
        screen_job(UJ_LIST, s->pc_cwd, NULL);
}

static bool start_screen_job(void)
{
    LOG_I("xfer", "job %d: %s", s->uj, s->uj_a);
    static const int kinds[] = {XJ_NONE, XJ_HOME, XJ_LIST, XJ_MKDIR, XJ_RENAME, XJ_UNLINK};
    int k = s->uj == UJ_DELETE && !strcmp(s->uj_b, "dir") ? XJ_RMDIR : kinds[s->uj];
    if (!xs_job(k, s->uj_a, s->uj == UJ_RENAME ? s->uj_b : NULL, s->tmp, ENTS_MAX))
        return false;
    s->uj_run = s->uj;
    s->uj = UJ_NONE;
    return true;
}

/* Puts entries after queue item `at`. */
static bool insert_items(int at, const xq_t *items, int n)
{
    if (s->nq + n > QUEUE_MAX)
        return false;
    memmove(&s->q[at + 1 + n], &s->q[at + 1], sizeof(xq_t) * (size_t)(s->nq - at - 1));
    memcpy(&s->q[at + 1], items, sizeof(xq_t) * (size_t)n);
    s->nq += n;
    return true;
}

static void queue_redraw(void)
{
    if (s_tab == TAB_QUEUE) {
        s_list.count = (int16_t)s->nq;
        ui_form_draw_widget(&s_form, ID_LIST);
    }
    set_status(true);
}

/* Whether the card's file may be written: asked when it is there. */
static bool may_replace_local(const char *path)
{
    hal_fs_entry_t st;
    if (s->replace_all || hal_fs_stat(path, &st) < 0)
        return true;
    char msg[160];
    snprintf(msg, sizeof(msg), tr("%s is already on the card. Replace it?"), base_name(path));
    int b = ui_alert(UI_ALERT_CONFIRM, tr("Download"), msg, tr("Replace|All|Skip"));
    ui_form_draw(&s_form);
    if (b == 1)
        s->replace_all = true;
    return b == 0 || b == 1;
}

static bool start_queue_item(int i)
{
    xq_t *q = &s->q[i];
    int k;
    switch (q->kind) {
    case Q_GET:
        if (!may_replace_local(q->local)) {
            q->state = QS_SKIP;
            return false;
        }
        k = XJ_GET;
        break;
    case Q_PUT: k = XJ_PUT; break;
    case Q_GETDIR: k = XJ_LIST; break;
    default: k = XJ_MKDIR; break;
    }
    if (!xs_job(k, q->remote, q->kind == Q_PUT || q->kind == Q_GET ? q->local : NULL, s->tmp, ENTS_MAX))
        return false;
    q->state = QS_RUN;
    s->qrun = i;
    return true;
}

static void run_next(void)
{
    if (!s || xs_busy() || !connected())
        return;
    if (s->uj != UJ_NONE) {
        start_screen_job();
        return;
    }
    for (int i = 0; i < s->nq; i++) {
        if (s->q[i].state != QS_WAIT)
            continue;
        if (start_queue_item(i)) {
            queue_redraw();
            return;
        }
        if (s->q[i].state == QS_WAIT) /* not started: the session is busy or gone */
            return;
    }
    /* all sent: the computer's folder again if it changed */
    s->replace_all = false;
    if (s_tab == TAB_QUEUE && !(ui_form_get(&s_form, ID_SEND)->flags & UI_F_HIDDEN)) {
        fill(NULL); /* nothing left to cancel: Cancel goes (once) */
        ui_form_draw(&s_form);
    }
    if (s->pc_stale && connected()) {
        s->pc_stale = false;
        screen_job(UJ_LIST, s->pc_cwd, NULL);
    }
    set_status(true);
}

static void problem(const char *title, const char *msg)
{
    ui_alert(UI_ALERT_ERROR, tr(title), tr(msg), "OK");
    ui_form_draw(&s_form);
}

/* A queue item's job ended. */
static void queue_done(int rc, const char *msg, int count)
{
    s->ntmp = count;
    int i = s->qrun;
    s->qrun = -1;
    if (i < 0 || i >= s->nq)
        return;
    xq_t *q = &s->q[i];
    if (q->state == QS_CANCEL) {
        if (q->kind == Q_PUT) /* half a file on the computer */
            screen_job(UJ_DELETE, q->remote, "file");
        return;
    }
    bool ok = rc == 0 || (q->kind == Q_PUTDIR && xs_rc_is_exists(rc));
    if (!ok) {
        q->state = QS_FAIL;
        snprintf(q->why, sizeof(q->why), "%.*s", (int)sizeof(q->why) - 1, msg);
        return;
    }
    q->state = QS_DONE;
    char dir[HAL_FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", q->local);
    char *slash = strrchr(dir, '/');
    if (slash)
        *slash = 0;
    if (q->kind == Q_GETDIR) { /* the folder's contents into the card's new folder */
        int r = hal_fs_mkdir(q->local);
        if (r < 0 && r != HAL_FS_EEXIST) {
            q->state = QS_FAIL;
            snprintf(q->why, sizeof(q->why), "%s", tr("The card could not be written."));
            return;
        }
        xq_t *items = os_app_alloc_raw(sizeof(xq_t) * 32);
        int n = 0;
        for (int k = 0; k < s->ntmp && items; k++) {
            xq_t it = {.kind = s->tmp[k].dir ? Q_GETDIR : Q_GET, .state = QS_WAIT, .size = s->tmp[k].size};
            if (!join(it.remote, sizeof(it.remote), q->remote, s->tmp[k].name) ||
                !join(it.local, sizeof(it.local), q->local, s->tmp[k].name))
                continue;
            items[n++] = it;
            if (n == 32 || k == s->ntmp - 1) {
                if (!insert_items(i, items, n)) {
                    q->state = QS_FAIL;
                    snprintf(q->why, sizeof(q->why), "%s", tr("Too many files at once."));
                    break;
                }
                i += n;
                n = 0;
            }
        }
        if (items && n && !insert_items(i, items, n)) {
            q->state = QS_FAIL;
            snprintf(q->why, sizeof(q->why), "%s", tr("Too many files at once."));
        }
    } else if (q->kind == Q_PUTDIR) { /* the card's folder's contents to the new one */
        int dh = hal_fs_dir_open(q->local);
        hal_fs_entry_t e;
        int at = i;
        while (dh >= 0 && hal_fs_dir_read(dh, &e) == 1) {
            if (e.name[0] == '.')
                continue;
            xq_t it = {.kind = e.is_dir ? Q_PUTDIR : Q_PUT, .state = QS_WAIT, .size = e.size};
            if (!join(it.remote, sizeof(it.remote), q->remote, e.name) ||
                !join(it.local, sizeof(it.local), q->local, e.name))
                continue;
            if (!insert_items(at, &it, 1)) {
                q->state = QS_FAIL;
                snprintf(q->why, sizeof(q->why), "%s", tr("Too many files at once."));
                break;
            }
            at++;
        }
        if (dh >= 0)
            hal_fs_dir_close(dh);
    }
    /* what was sent into a folder on show is listed again */
    if ((q->kind == Q_GET || q->kind == Q_GETDIR) && !strcmp(dir, s_card_cwd) && s_tab == TAB_CARD) {
        const xf_ent_t *c = chosen();
        char keep[HAL_FS_NAME_MAX];
        snprintf(keep, sizeof(keep), "%s", c ? c->name : "");
        load_card();
        fill(keep);
        ui_form_draw_widget(&s_form, ID_LIST);
    }
    if (q->kind == Q_PUT || q->kind == Q_PUTDIR) {
        char rdir[XF_PATH_MAX];
        snprintf(rdir, sizeof(rdir), "%s", q->remote);
        char *sl = strrchr(rdir, '/');
        if (sl)
            *(sl == rdir ? sl + 1 : sl) = 0;
        if (!strcmp(rdir, s->pc_cwd))
            s->pc_stale = true;
    }
}

static void pc_go(const char *path);

/* A screen job ended. */
static void screen_done(int kind, int rc, const char *msg, int count)
{
    int uj = s->uj_run;
    s->uj_run = UJ_NONE;
    LOG_I("xfer", "job %d (%d) ended: %d, %d entries", uj, kind, rc, count);
    switch (uj) {
    case UJ_HOME:
        if (rc == 0) {
            snprintf(s->pc_cwd, sizeof(s->pc_cwd), "%s", msg);
            s_tab = TAB_PC;
            screen_job(UJ_LIST, s->pc_cwd, NULL);
        }
        break;
    case UJ_LIST:
        if (rc != 0) {
            if (strcmp(s->pc_cwd, "/")) { /* gone or not allowed: back up one */
                problem(tr("Computer"), msg);
                char *sl = strrchr(s->pc_cwd, '/');
                if (sl)
                    *(sl == s->pc_cwd ? sl + 1 : sl) = 0;
                screen_job(UJ_LIST, s->pc_cwd, NULL);
            }
            break;
        }
        s->npc = count;
        memcpy(s->pc, s->tmp, sizeof(xf_ent_t) * (size_t)count);
        qsort(s->pc, (size_t)s->npc, sizeof(xf_ent_t), cmp_ent);
        for (int i = 0; i < s->npc; i++)
            s->pc_names[i] = s->pc[i].name;
        s->pc_listed = true;
        if (s_tab == TAB_PC) {
            fill(NULL);
            ui_form_draw(&s_form);
        }
        break;
    case UJ_MKDIR:
    case UJ_RENAME:
    case UJ_DELETE:
        if (rc != 0 && !(uj == UJ_DELETE && xs_rc_is_missing(rc))) {
            char t[160];
            snprintf(t, sizeof(t), "%.*s", (int)sizeof(t) - 1, msg);
            problem(uj == UJ_MKDIR ? tr("New Folder") : uj == UJ_RENAME ? tr("Rename") : tr("Delete"), t);
        }
        screen_job(UJ_LIST, s->pc_cwd, NULL);
        break;
    default: break;
    }
}

/* ---- The session's news ----------------------------------------------------------------- */

static void ask_questions(void)
{
    const char *text;
    int q;
    while (s && (q = xs_question(&text)) != XQ_NONE) {
        char buf[64] = "";
        char label[100];
        bool ok;
        switch (q) {
        case XQ_TRUST:
        case XQ_CHANGED:
            ok = ui_alert(q == XQ_CHANGED ? UI_ALERT_WARNING : UI_ALERT_CONFIRM, tr("Computer's Key"), text,
                          tr("Trust|Cancel")) == 0;
            xs_answer(ok ? "yes" : NULL);
            break;
        case XQ_USER:
            snprintf(label, sizeof(label), tr("User name on %s:"), text);
            ok = ui_prompt(tr("Log In"), label, buf, 32);
            xs_answer(ok ? buf : NULL);
            break;
        case XQ_PASS:
            snprintf(label, sizeof(label), tr("Password for %s:"), text);
            ok = ui_prompt_password(tr("Log In"), label, buf, sizeof(buf));
            xs_answer(ok ? buf : NULL);
            break;
        default:
            snprintf(label, sizeof(label), tr("Passphrase for the key %s:"), text);
            ok = ui_prompt_password(tr("Log In"), label, buf, sizeof(buf));
            xs_answer(ok ? buf : NULL);
            break;
        }
        memset(buf, 0, sizeof(buf));
        ui_form_draw(&s_form);
    }
}

static int s_was_state = XS_OFF;

static void after_session(void)
{
    if (!s)
        return;
    ask_questions();
    int rc, count;
    char msg[XF_PATH_MAX];
    int k;
    while ((k = xs_take_done(&rc, msg, sizeof(msg), &count)) != XJ_NONE) {
        if (s->qrun >= 0)
            queue_done(rc, msg, count);
        else
            screen_done(k, rc, msg, count);
        if (s_tab == TAB_QUEUE)
            ui_form_draw_widget(&s_form, ID_LIST);
    }
    int st = xs_state();
    if (st != s_was_state) {
        if (st == XS_READY && s_was_state != XS_READY) {
            s->pc_listed = false;
            screen_job(UJ_HOME, s->site >= 0 ? s->sites[s->site].folder : "", NULL);
        }
        if (st == XS_OFF) {
            /* what was going stays to be sent again; the running one waits again */
            for (int i = 0; i < s->nq; i++)
                if (s->q[i].state == QS_RUN)
                    s->q[i].state = QS_WAIT;
            s->qrun = -1;
            s->uj = s->uj_run = UJ_NONE;
            s->npc = 0;
            s->pc_listed = false;
            const char *why = xs_ended();
            fill(NULL);
            ui_form_draw(&s_form);
            if (why[0])
                problem("SFTP", why);
        } else {
            fill(NULL);
            ui_form_draw(&s_form);
        }
        s_was_state = st;
    }
    run_next();
    if (s->qrun >= 0 && hal_time_ms() - s->last_status_ms >= 500) {
        set_status(true);
        if (s_tab == TAB_QUEUE)
            ui_form_draw_widget(&s_form, ID_LIST);
    }
}

/* ---- Commands --------------------------------------------------------------------------- */

static void connect(void)
{
    if (!xs_available()) {
        problem("SFTP", tr("SSH is not in this build."));
        return;
    }
    if (s->site < 0) {
        problem("SFTP", tr("Add a computer first: New Site..."));
        return;
    }
    char why[120];
    if (!xs_connect(&s->sites[s->site], why, sizeof(why))) {
        problem("SFTP", why);
        return;
    }
    s_last_site = s->site;
    s_was_state = XS_OFF;
    after_session();
    fill(NULL);
    ui_form_draw(&s_form);
}

static void disconnect(void)
{
    if (waiting()) {
        if (ui_alert(UI_ALERT_CONFIRM, tr("Disconnect"), tr("Files are still being sent. Disconnect?"),
                     tr("Disconnect|Cancel")) != 0) {
            ui_form_draw(&s_form);
            return;
        }
    }
    xs_close();
    after_session();
    fill(NULL);
    ui_form_draw(&s_form);
}

/* Queues the chosen entry: up from the card, or down from the computer. */
static void send_chosen(void)
{
    const xf_ent_t *c = chosen();
    if (!c) {
        problem("SFTP", tr("Choose a file or folder first."));
        return;
    }
    if (!connected()) {
        problem("SFTP", tr("Connect to a computer first."));
        return;
    }
    if (!s->pc_listed) {
        problem("SFTP", tr("The computer's folder is still being read."));
        return;
    }
    xq_t it = {.state = QS_WAIT, .size = c->size};
    if (s_tab == TAB_CARD) {
        it.kind = c->dir ? Q_PUTDIR : Q_PUT;
        if (!join(it.local, sizeof(it.local), s_card_cwd, c->name) ||
            !join(it.remote, sizeof(it.remote), s->pc_cwd, c->name)) {
            problem(tr("Upload"), tr("The name is too long."));
            return;
        }
        for (int i = 0; i < s->npc && !c->dir; i++) {
            if (!strcmp(s->pc[i].name, c->name)) {
                char msg[160];
                snprintf(msg, sizeof(msg), tr("%s is already on the computer. Replace it?"), c->name);
                int b = ui_alert(UI_ALERT_CONFIRM, tr("Upload"), msg, tr("Replace|Cancel"));
                ui_form_draw(&s_form);
                if (b != 0)
                    return;
            }
        }
    } else {
        it.kind = c->dir ? Q_GETDIR : Q_GET;
        if (!join(it.remote, sizeof(it.remote), s->pc_cwd, c->name) ||
            !join(it.local, sizeof(it.local), s_card_cwd, c->name)) {
            problem(tr("Download"), tr("The name is too long."));
            return;
        }
    }
    if (s->nq >= QUEUE_MAX) { /* make room: finished ones go */
        int k = 0;
        for (int i = 0; i < s->nq; i++)
            if (s->q[i].state == QS_WAIT || s->q[i].state == QS_RUN) {
                if (s->qrun == i)
                    s->qrun = k;
                s->q[k++] = s->q[i];
            }
        s->nq = k;
    }
    if (s->nq >= QUEUE_MAX) {
        problem("SFTP", tr("Too many files at once."));
        return;
    }
    s->q[s->nq++] = it;
    char t[80];
    snprintf(t, sizeof(t), tr(s_tab == TAB_CARD ? "Sending %s to the computer." : "Bringing %s to the card."),
             c->name);
    ui_toast(t, NULL, 1500);
    run_next();
    set_status(true);
}

static void cancel_item(int i)
{
    if (i < 0 || i >= s->nq)
        return;
    xq_t *q = &s->q[i];
    if (q->state == QS_WAIT) {
        q->state = QS_CANCEL;
    } else if (q->state == QS_RUN) {
        /* the session is the simplest way to stop a transfer in the middle: it starts again */
        q->state = QS_CANCEL;
        int site = s->site;
        xs_close();
        s->qrun = -1;
        if (q->kind == Q_GET) {
            char part[HAL_FS_PATH_MAX + 8];
            snprintf(part, sizeof(part), "%s.part", q->local);
            hal_fs_remove(part);
        }
        char why[120];
        s_was_state = XS_OFF;
        if (site >= 0)
            xs_connect(&s->sites[site], why, sizeof(why));
    }
    queue_redraw();
}

static void new_folder(void)
{
    char name[HAL_FS_NAME_MAX] = "";
    if (!ui_prompt(tr("New Folder"), tr("Name:"), name, sizeof(name))) {
        ui_form_draw(&s_form);
        return;
    }
    if (!name_ok(name)) {
        problem(tr("New Folder"), tr("That name cannot be used."));
        return;
    }
    if (s_tab == TAB_CARD) {
        char p[HAL_FS_PATH_MAX];
        if (!join(p, sizeof(p), s_card_cwd, name) || hal_fs_mkdir(p) < 0) {
            problem(tr("New Folder"), tr("The folder could not be made."));
            return;
        }
        show(name);
    } else if (connected()) {
        char p[XF_PATH_MAX];
        if (join(p, sizeof(p), s->pc_cwd, name))
            screen_job(UJ_MKDIR, p, NULL);
        ui_form_draw(&s_form);
    }
}

static void rename_chosen(void)
{
    const xf_ent_t *c = chosen();
    if (!c || s_tab != TAB_PC) {
        problem(tr("Rename"), tr("Rename works on the computer's files; the card's are renamed in Files."));
        return;
    }
    char name[HAL_FS_NAME_MAX];
    snprintf(name, sizeof(name), "%s", c->name);
    if (!ui_prompt(tr("Rename"), tr("Name:"), name, sizeof(name)) || !strcmp(name, c->name)) {
        ui_form_draw(&s_form);
        return;
    }
    if (!name_ok(name)) {
        problem(tr("Rename"), tr("That name cannot be used."));
        return;
    }
    char from[XF_PATH_MAX], to[XF_PATH_MAX];
    if (join(from, sizeof(from), s->pc_cwd, c->name) && join(to, sizeof(to), s->pc_cwd, name))
        screen_job(UJ_RENAME, from, to);
    ui_form_draw(&s_form);
}

static void delete_chosen(void)
{
    const xf_ent_t *c = chosen();
    if (!c || s_tab != TAB_PC) {
        problem(tr("Delete"), tr("Delete works on the computer's files; the card's are deleted in Files."));
        return;
    }
    char msg[160];
    snprintf(msg, sizeof(msg),
             c->dir ? tr("Delete the folder %s from the computer? Only an empty folder can be deleted.")
                    : tr("Delete %s from the computer? It cannot be undone."),
             c->name);
    if (ui_alert(UI_ALERT_WARNING, tr("Delete"), msg, tr("Delete|Cancel")) == 0) {
        char p[XF_PATH_MAX];
        if (join(p, sizeof(p), s->pc_cwd, c->name))
            screen_job(UJ_DELETE, p, c->dir ? "dir" : "file");
    }
    ui_form_draw(&s_form);
}

static void pc_go(const char *path)
{
    snprintf(s->pc_cwd, sizeof(s->pc_cwd), "%s", path);
    s->npc = 0;
    s->pc_listed = false;
    s_list.top = 0;
    fill(NULL);
    ui_form_draw(&s_form);
    list_pc();
}

static void open_chosen(void)
{
    const xf_ent_t *c = chosen();
    if (!c || !c->dir)
        return;
    if (s_tab == TAB_CARD) {
        char p[HAL_FS_PATH_MAX];
        if (join(p, sizeof(p), s_card_cwd, c->name)) {
            snprintf(s_card_cwd, sizeof(s_card_cwd), "%s", p);
            s_list.top = 0;
            show(NULL);
        }
    } else if (connected()) {
        char p[XF_PATH_MAX];
        if (join(p, sizeof(p), s->pc_cwd, c->name))
            pc_go(p);
    }
}

static void up(void)
{
    if (s_tab == TAB_CARD) {
        char *b = strrchr(s_card_cwd, '/');
        if (!strcmp(s_card_cwd, ROOT) || !b)
            return;
        char was[HAL_FS_NAME_MAX];
        snprintf(was, sizeof(was), "%s", b + 1);
        *b = 0;
        s_list.top = 0;
        show(was);
    } else if (s_tab == TAB_PC && connected() && strcmp(s->pc_cwd, "/")) {
        char p[XF_PATH_MAX];
        snprintf(p, sizeof(p), "%s", s->pc_cwd);
        char *b = strrchr(p, '/');
        if (b)
            *(b == p ? b + 1 : b) = 0;
        pc_go(p);
    }
}

static void crumb_go(int k)
{
    /* k: how many folders up from the one shown */
    for (int i = 0; i < k; i++) {
        if (s_tab == TAB_CARD) {
            char *b = strrchr(s_card_cwd, '/');
            if (b && strcmp(s_card_cwd, ROOT))
                *b = 0;
        } else {
            char *b = strrchr(s->pc_cwd, '/');
            if (b)
                *(b == s->pc_cwd ? b + 1 : b) = 0;
        }
    }
    if (s_tab == TAB_CARD)
        show(NULL);
    else if (s_tab == TAB_PC && connected())
        pc_go(s->pc_cwd);
}

static void set_tab(int t)
{
    s_tab = t;
    s_list.top = 0;
    show(NULL);
}

static void row_menu(void)
{
    static const char *const card_items[] = {"Upload", "New Folder..."};
    static const char *const pc_items[] = {"Download", "Rename...", "Delete...", "New Folder..."};
    static const char *const q_items[] = {"Cancel"};
    int k;
    if (s_tab == TAB_CARD) {
        k = ui_row_menu(card_items, 2);
        if (k == 0)
            send_chosen();
        else if (k == 1)
            new_folder();
    } else if (s_tab == TAB_PC) {
        k = ui_row_menu(pc_items, 4);
        if (k == 0)
            send_chosen();
        else if (k == 1)
            rename_chosen();
        else if (k == 2)
            delete_chosen();
        else if (k == 3)
            new_folder();
    } else {
        k = ui_row_menu(q_items, 1);
        if (k == 0)
            cancel_item(s_list.sel);
    }
}

/* ---- The site editor -------------------------------------------------------------------- */

enum { ID_E_NAME = 40, ID_E_HOST, ID_E_PORT, ID_E_USER, ID_E_KEY, ID_E_FOLDER, ID_E_OK, ID_E_CANCEL, ID_E_DELETE,
       ID_E_LABELS };
static ui_field_t e_name_f, e_host_f, e_port_f, e_user_f, e_folder_f;
static ui_list_t s_key_list = {NULL, 1, 0, 0, NULL};

#define ER(i) (20 + (i) * 21)
#define EL(i, t)                                                                                   \
    {(uint16_t)(ID_E_LABELS + (i)), UI_LABEL, UI_F_RIGHT, {2, ER(i) + 2, 66, 12}, t, &ui_font_bold, 0, NULL}

static ui_widget_t s_edit_w[] = {
    EL(0, "Name:"),
    {ID_E_NAME, UI_FIELD, 0, {72, ER(0), 164, 16}, NULL, NULL, 0, &e_name_f, UI_A_WIDE},
    EL(1, "Host:"),
    {ID_E_HOST, UI_FIELD, 0, {72, ER(1), 164, 16}, NULL, NULL, 0, &e_host_f, UI_A_WIDE},
    EL(2, "Port:"),
    {ID_E_PORT, UI_FIELD, 0, {72, ER(2), 50, 16}, NULL, NULL, 0, &e_port_f},
    EL(3, "User:"),
    {ID_E_USER, UI_FIELD, 0, {72, ER(3), 164, 16}, NULL, NULL, 0, &e_user_f, UI_A_WIDE},
    EL(4, "Key:"),
    {ID_E_KEY, UI_POPUP, 0, {72, ER(4) - 1, 140, 16}, "None (password)", NULL, 0, &s_key_list},
    EL(5, "Folder:"),
    {ID_E_FOLDER, UI_FIELD, 0, {72, ER(5), 164, 16}, NULL, NULL, 0, &e_folder_f, UI_A_WIDE},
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
    s_note_y = ER(6) + 6;
    ui_text_wrap(&ui_font_small,
                 tr("The computer's SSH server, usually port 22. Without a key the password is "
                    "asked each time and never saved. Keys: Terminal > SSH Keys. Folder: where "
                    "to start (empty: your home folder)."),
                 ui_fb_width() - 8, note_line, &c);
}

static ui_form_t s_edit_form = {
    .widgets = s_edit_w,
    .count = (int)(sizeof(s_edit_w) / sizeof(s_edit_w[0])),
    .draw = edit_draw,
};
static bool s_editing;

static void field_set(ui_field_t *f, char *buf, int cap, const char *text)
{
    f->buf = buf;
    f->cap = (uint16_t)cap;
    f->editable = true;
    f->no_words = true;
    snprintf(buf, (size_t)cap, "%s", text);
    f->len = (uint16_t)strlen(buf);
    f->cursor = f->len;
    f->top = 0;
}

static void set_key(int k)
{
    s_key_list.sel = (int16_t)k;
    ui_form_get(&s_edit_form, ID_E_KEY)->text = s->key_items[k];
}

static void edit_open(int i)
{
    xf_site_t blank = {.port = 22};
    const xf_site_t *h = i >= 0 ? &s->sites[i] : &blank;
    s->edit_i = i;
    snprintf(s->e_title, sizeof(s->e_title), "%s", i < 0 ? tr("New Site") : tr("Edit Site"));
    s_edit_form.title = s->e_title;
    field_set(&e_name_f, s->e_name, sizeof(s->e_name), h->name);
    field_set(&e_host_f, s->e_host, sizeof(s->e_host), h->host);
    char port[6];
    snprintf(port, sizeof(port), "%u", h->port);
    field_set(&e_port_f, s->e_port, sizeof(s->e_port), port);
    e_port_f.numeric = true;
    field_set(&e_user_f, s->e_user, sizeof(s->e_user), h->user);
    field_set(&e_folder_f, s->e_folder, sizeof(s->e_folder), h->folder);
    s->key_items[0] = "None (password)";
    int nk = xsites_keys(s->key_names, 16), k = 0;
    for (int j = 0; j < nk; j++) {
        s->key_items[j + 1] = s->key_names[j];
        if (!strcmp(s->key_names[j], h->key))
            k = j + 1;
    }
    s_key_list.items = s->key_items;
    s_key_list.count = (int16_t)(nk + 1);
    set_key(k);
    ui_form_show(&s_edit_form, ID_E_DELETE, i >= 0);
    s_edit_form.focus = 0;
    ui_form_set_focus(&s_edit_form, i < 0 ? ID_E_NAME : 0);
    s_editing = true;
    ui_form_draw(&s_edit_form);
}

static void set_sites(void)
{
    for (int i = 0; i < s->nsites; i++)
        s->site_items[i] = s->sites[i].name;
    s->site_items[s->nsites] = "New Site...";
    s_site_list.items = s->site_items;
    s_site_list.count = (int16_t)(s->nsites + 1);
    if (s->site >= s->nsites)
        s->site = s->nsites - 1;
    s_site_list.sel = (int16_t)(s->site >= 0 ? s->site : s->nsites);
    ui_form_get(&s_form, ID_SITE)->text = s->site_items[s_site_list.sel];
}

static void edit_close(void)
{
    s_editing = false;
    ui_form_closed(&s_edit_form);
    set_sites();
    show(NULL);
}

static void edit_ok(void)
{
    const char *host = s->e_host;
    while (*host == ' ')
        host++;
    bool ok = *host != 0;
    for (const char *p = host; *p && ok; p++)
        ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' ||
             *p == '-' || *p == ':' || *p == '_';
    long port = strtol(s->e_port, NULL, 10);
    if (!ok || port < 1 || port > 65535) {
        ui_alert(UI_ALERT_INFO, tr("Site"),
                 !ok ? tr("Enter the computer's name (like desk.local) or its address.")
                     : tr("The port is a number from 1 to 65535."),
                 "OK");
        ui_form_draw(&s_edit_form);
        return;
    }
    xf_site_t h = {0};
    snprintf(h.host, sizeof(h.host), "%s", host);
    snprintf(h.name, sizeof(h.name), "%.23s", s->e_name[0] ? s->e_name : host);
    snprintf(h.user, sizeof(h.user), "%s", s->e_user);
    snprintf(h.folder, sizeof(h.folder), "%s", s->e_folder);
    h.port = (uint16_t)port;
    snprintf(h.key, sizeof(h.key), "%s", s_key_list.sel > 0 ? s->key_items[s_key_list.sel] : "");
    int at = s->edit_i;
    if (at < 0) {
        if (s->nsites >= XF_SITES_MAX) {
            ui_alert(UI_ALERT_INFO, tr("Site"), tr("There are as many sites as there can be."), "OK");
            ui_form_draw(&s_edit_form);
            return;
        }
        at = s->nsites++;
    }
    s->sites[at] = h;
    s->site = at;
    if (xsites_save(s->sites, s->nsites) < 0)
        ui_alert(UI_ALERT_ERROR, tr("Site"), tr("The site could not be saved."), "OK");
    edit_close();
}

static void edit_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_edit_form);
        return;
    }
    if (ui_form_handle(&s_edit_form, e))
        return;
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_E_KEY) {
        if (e->ctl.value >= 0)
            set_key(e->ctl.value);
        ui_form_draw(&s_edit_form);
        return;
    }
    if (e->type == EVT_KEY_DOWN && e->key.code == KEY_BACK) {
        edit_close();
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    if (e->ctl.id == ID_E_OK) {
        edit_ok();
    } else if (e->ctl.id == ID_E_CANCEL) {
        edit_close();
    } else if (e->ctl.id == ID_E_DELETE && s->edit_i >= 0) {
        char msg[80];
        snprintf(msg, sizeof(msg), tr("Delete the site %s?"), s->sites[s->edit_i].name);
        if (ui_alert(UI_ALERT_WARNING, tr("Delete Site"), msg, tr("Delete|Cancel")) == 0) {
            memmove(&s->sites[s->edit_i], &s->sites[s->edit_i + 1],
                    sizeof(xf_site_t) * (size_t)(s->nsites - s->edit_i - 1));
            s->nsites--;
            if (s->site >= s->nsites)
                s->site = s->nsites - 1;
            xsites_save(s->sites, s->nsites);
            edit_close();
        } else {
            ui_form_draw(&s_edit_form);
        }
    }
}

/* ---- Commands from the menu and the buttons --------------------------------------------- */

static void command(int id)
{
    switch (id) {
    case CMD_CONNECT:
        if (xs_state() == XS_OFF)
            connect();
        break;
    case CMD_DISCONNECT:
        if (xs_state() != XS_OFF)
            disconnect();
        break;
    case CMD_NEW_SITE: edit_open(-1); break;
    case CMD_EDIT_SITE:
        if (s->site >= 0 && xs_state() == XS_OFF)
            edit_open(s->site);
        else if (s->site >= 0)
            problem(tr("Edit Site"), tr("Disconnect first."));
        break;
    case CMD_SEND:
        if (s_tab == TAB_QUEUE)
            cancel_item(s_list.sel);
        else
            send_chosen();
        break;
    case CMD_NEWDIR: new_folder(); break;
    case CMD_RENAME: rename_chosen(); break;
    case CMD_DELETE: delete_chosen(); break;
    case CMD_REFRESH:
        if (s_tab == TAB_PC)
            list_pc();
        else
            show(NULL);
        break;
    case CMD_CANCEL_ALL:
        for (int i = s->nq - 1; i >= 0; i--)
            if (s->q[i].state == QS_WAIT || s->q[i].state == QS_RUN)
                cancel_item(i);
        break;
    case CMD_CLEAR: {
        int k = 0;
        for (int i = 0; i < s->nq; i++)
            if (s->q[i].state == QS_WAIT || s->q[i].state == QS_RUN) {
                if (s->qrun == i)
                    s->qrun = k;
                s->q[k++] = s->q[i];
            }
        s->nq = k;
        show(NULL);
        break;
    }
    default: break;
    }
}

/* ---- The app ---------------------------------------------------------------------------- */

static void transfer_start(void)
{
    s = os_app_alloc(sizeof(*s));
    if (s) {
        s->card = os_app_alloc_raw(sizeof(xf_ent_t) * ENTS_MAX);
        s->pc = os_app_alloc_raw(sizeof(xf_ent_t) * ENTS_MAX);
        s->tmp = os_app_alloc_raw(sizeof(xf_ent_t) * ENTS_MAX);
        s->card_names = os_app_alloc(sizeof(char *) * ENTS_MAX);
        s->pc_names = os_app_alloc(sizeof(char *) * ENTS_MAX);
        s->q = os_app_alloc_raw(sizeof(xq_t) * QUEUE_MAX);
    }
    if (!s || !s->card || !s->pc || !s->tmp || !s->card_names || !s->pc_names || !s->q || !xs_start()) {
        ui_alert(UI_ALERT_ERROR, "SFTP", tr("Not enough memory."), "OK");
        os_switch_app(os_home());
        s = NULL;
        return;
    }
    s->qrun = -1;
    s_was_state = XS_OFF;
    xsites_load(s->sites, &s->nsites);
    s->site = s_last_site >= 0 && s_last_site < s->nsites ? s_last_site : (s->nsites ? 0 : -1);
    set_sites();
    s_editing = false;
    if (s_tab == TAB_PC || s_tab == TAB_QUEUE)
        s_tab = TAB_CARD; /* a new visit: not connected yet */
    show(NULL);
}

static void transfer_stop(void)
{
    if (s)
        xs_close();
    os_app_busy(false);
    s = NULL;
}

static void transfer_handle(const evt_t *e)
{
    if (!s)
        return;
    if (e->type == EVT_NET) {
        xs_event(e);
        after_session();
        return;
    }
    if (e->type == EVT_NIL) {
        xs_tick(); /* and on to the form: a held row's timer comes this way too */
        after_session();
    }
    if (s_editing) {
        edit_handle(e);
        return;
    }
    if (e->type == EVT_REDRAW) {
        const xf_ent_t *c = chosen();
        char keep[HAL_FS_NAME_MAX];
        snprintf(keep, sizeof(keep), "%s", c ? c->name : "");
        show(keep);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        after_session();
        return;
    }
    switch (e->type) {
    case EVT_LST_SELECT:
        if (e->ctl.id == ID_LIST)
            open_chosen();
        break;
    case EVT_ROW_HOLD:
        if (e->ctl.id == ID_LIST && e->ctl.value >= 0 && e->ctl.value < s_list.count) {
            s_list.sel = (int16_t)e->ctl.value;
            ui_form_draw_widget(&s_form, ID_LIST);
            row_menu();
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_SITE && e->ctl.value >= 0) {
            if (e->ctl.value == s->nsites) {
                set_sites(); /* the popup shows the chosen site again */
                edit_open(-1);
            } else {
                if (xs_state() != XS_OFF && e->ctl.value != s->site)
                    disconnect();
                if (xs_state() == XS_OFF)
                    s->site = e->ctl.value;
                set_sites();
                ui_form_draw(&s_form);
            }
        } else if (e->ctl.id == ID_PATH && e->ctl.value > 0) {
            crumb_go(e->ctl.value);
        } else {
            ui_form_draw(&s_form);
        }
        break;
    case EVT_CTL_SELECT:
        switch (e->ctl.id) {
        case ID_CONNECT:
            if (xs_state() == XS_OFF)
                connect();
            else
                disconnect();
            break;
        case ID_TAB_CARD:
        case ID_TAB_PC:
        case ID_TAB_QUEUE: set_tab(e->ctl.id - ID_TAB_CARD); break;
        case ID_UP: up(); break;
        case ID_SEND: command(CMD_SEND); break;
        default: break;
        }
        break;
    case EVT_MENU: command(e->ctl.id); break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP || e->key.code == KEY_DOWN) {
            int sel = s_list.sel + (e->key.code == KEY_UP ? -1 : 1);
            if (sel >= 0 && sel < s_list.count) {
                s_list.sel = (int16_t)sel;
                ui_form_draw_widget(&s_form, ID_LIST);
            }
        } else if (e->key.code == KEY_LEFT && s_tab > 0) {
            set_tab(s_tab - 1);
        } else if (e->key.code == KEY_RIGHT && s_tab < 2) {
            set_tab(s_tab + 1);
        }
        break;
    default: break;
    }
    after_session();
}

const os_app_t transfer_app = {
    .name = "transfer",
    .title = "SFTP",
    .start = transfer_start,
    .handle = transfer_handle,
    .stop = transfer_stop,
    .draw_icon = icon_transfer,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_UTILITIES,
};
