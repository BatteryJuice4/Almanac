/*
 * phonesync — the Phone Sync screen, open while a phone or a Web Bluetooth page syncs
 * (docs/link.md).
 *
 * os/link.c switches here on a "sync-start" request, after the running app has stopped
 * and saved. While open, this screen answers list/get/put/delete for memos, contacts,
 * events and to-dos, with the same storage code the apps use. One kind's data is loaded
 * at a time into the app heap; asking for another kind releases it and loads that one.
 * The screen leaves on "sync-end", when the phone disconnects, or on Cancel (Home and the
 * app buttons count as Cancel); the app that was open before comes back.
 */
#include "apps/phonesync/phonesync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/memo/memo_db.h"
#include "apps/todo/todo_db.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/dt.h"
#include "os/crc32.h"
#include "os/late.h"
#include "os/link.h"
#include "os/linknet.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

#define TAG "psync"

enum { ID_ART = 1, ID_CANCEL };
enum { K_MEMO, K_CONTACT, K_EVENT, K_TODO, K_COUNT };
static const char *const s_kinds[K_COUNT] = {"memo", "contact", "event", "todo"};
static const char *const s_files[K_COUNT] = {MEMO_DIR, ADDR_FILE, DBK_FILE, TODO_FILE};

#define BODY_AT 256 /* items are written here, then moved after the headers */

static int s_kind = -1; /* kind loaded in the app heap */
static size_t s_mark;   /* heap mark before it */
static uint32_t s_rev;  /* its revision */
static int s_sent, s_received, s_deleted;
static char s_status[48];
static bool s_lost;

static void art_draw(ui_widget_t *w);
static ui_gadget_t s_art = {art_draw, NULL};
static ui_widget_t s_w[] = {
    {ID_ART, UI_GADGET, 0, {0, 18, 240, 190}, NULL, NULL, 0, &s_art, UI_A_HCENTER | UI_A_VCENTER},
    {ID_CANCEL, UI_BUTTON, 0, {90, 216, 60, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM | UI_A_HCENTER},
};
static ui_form_t s_form = {.title = "Phone Sync", .widgets = s_w, .count = 2};

/* ---- Screen ---------------------------------------------------------------------------- */

/* A phone and the device with radio waves between them. */
static void art_draw(ui_widget_t *w)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), ink = ui_role(UI_ROLE_TEXT);
    ui_color_t accent = ui_role(UI_ROLE_ACCENT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    /* Drawn for the widget at (0, 18); it may have moved. */
    int ox = w->r.x, oy = w->r.y - 18;

    if (link_sync_computer()) { /* a laptop: screen and keyboard */
        ui_fb_rect(ox + 36, oy + 34, 50, 34, ink);
        ui_fb_rect(ox + 40, oy + 38, 42, 26, ink);
        ui_fb_hline(ox + 30, oy + 70, 62, ink);
        ui_fb_hline(ox + 28, oy + 74, 66, ink);
        ui_fb_vline(ox + 28, oy + 70, 5, ink);
        ui_fb_vline(ox + 93, oy + 70, 5, ink);
        ui_fb_hline(ox + 52, oy + 72, 18, ink);
    } else { /* a phone */
        ui_draw_round_rect(ui_rect(ox + 52, oy + 28, 30, 56), 4, ink);
        ui_fb_rect(ox + 56, oy + 34, 22, 38, ink);
        ui_fill_circle(ox + 67, oy + 78, 2, ink);
    }
    /* Device */
    ui_draw_round_rect(ui_rect(ox + 160, oy + 26, 34, 58), 4, ink);
    ui_fb_rect(ox + 165, oy + 31, 24, 24, ink);
    ui_fb_hline(ox + 165, oy + 62, 24, ink);
    for (int i = 0; i < 4; i++) {
        ui_fill_circle(ox + 167 + i * 7, oy + 72, 2, ink);
    }
    /* Waves: arcs drawn as short steps, three each way */
    for (int k = 0; k < 3; k++) {
        int r = 6 + k * 7;
        for (int dy = -r; dy <= r; dy++) {
            int dx = 0;
            while ((dx + 1) * (dx + 1) + dy * dy <= r * r) {
                dx++;
            }
            if (dy * 3 > -2 * r && dy * 3 < 2 * r) {
                ui_fb_set_pixel(ox + 96 + dx, oy + 55 + dy, accent);
                ui_fb_set_pixel(ox + 146 - dx, oy + 55 + dy, accent);
            }
        }
    }

    char line[64];
    snprintf(line, sizeof(line), "Syncing with %.28s", link_sync_client());
    ui_text_draw_trunc(&ui_font_bold, ox + 12, oy + 104, line, 216, ink);
    snprintf(line, sizeof(line), "Sent %d, received %d, deleted %d", s_sent, s_received, s_deleted);
    ui_text_draw(&ui_font_std, ox + 12, oy + 126, line, ink);
    ui_text_draw(&ui_font_std, ox + 12, oy + 142, s_status, ink);
    ui_text_draw_trunc(&ui_font_small, ox + 12, oy + 170,
                       link_sync_computer() ? tr("Keep the Almanac on until it is done.")
                                            : tr("Keep the phone nearby until it is done."),
                       216, ink);
}

static void redraw(void)
{
    ui_form_draw(&s_form);
}

/* ---- Data ------------------------------------------------------------------------------ */

static uint32_t file_crc(const char *path)
{
    uint32_t crc = crc32_update(0, NULL, 0);
    int fd = late_open(path); /* with what is not in the file yet */
    if (fd < 0) {
        return crc;
    }
    uint8_t chunk[256];
    int n;
    while ((n = late_read(fd, chunk, sizeof(chunk))) > 0) {
        crc = crc32_update(crc, chunk, n);
    }
    late_close(fd);
    return crc;
}

static uint32_t memo_rev(void)
{
    uint32_t crc = crc32_update(0, NULL, 0);
    for (int i = 0; i < memo_db_count(); i++) {
        char path[HAL_FS_PATH_MAX];
        hal_fs_entry_t st = {0};
        snprintf(path, sizeof(path), "%s/%s", MEMO_DIR, memo_db_name(i));
        hal_fs_stat(path, &st);
        crc = crc32_update(crc, memo_db_name(i), (int)strlen(memo_db_name(i)) + 1);
        crc = crc32_update(crc, &st.size, sizeof(st.size));
    }
    return crc;
}

/* Loads kind k (reloads it if `fresh`). False if there is no memory for it. */
static bool use_kind(int k, bool fresh)
{
    if (k == s_kind && !fresh) {
        return true;
    }
    if (s_kind >= 0) {
        os_app_heap_release(s_mark);
        s_kind = -1;
    }
    s_mark = os_app_heap_mark();
    bool ok = false;
    switch (k) {
    case K_MEMO:
        ok = memo_db_init() && memo_db_load() >= 0;
        break;
    case K_CONTACT:
        ok = addr_db_init() && addr_db_load() >= 0;
        break;
    case K_EVENT:
        ok = dbk_db_init() && dbk_db_load() >= 0;
        break;
    case K_TODO:
        ok = todo_db_init() && todo_db_load() >= 0;
        break;
    default:
        break;
    }
    if (!ok) {
        os_app_heap_release(s_mark);
        return false;
    }
    s_kind = k;
    s_rev = k == K_MEMO ? memo_rev() : file_crc(s_files[k]);
    return true;
}

static int count_of(int k)
{
    switch (k) {
    case K_MEMO:
        return memo_db_count();
    case K_CONTACT:
        return addr_db_count();
    case K_EVENT:
        return dbk_db_count();
    default:
        return todo_db_count();
    }
}

static bool writable(int k)
{
    return k == K_MEMO || (k == K_CONTACT && addr_db_writable()) ||
           (k == K_EVENT && dbk_db_writable()) || (k == K_TODO && todo_db_writable());
}

/* One line of a list: tabs and newlines in the title become spaces. */
static void item_title(int k, int i, char *out, int cap)
{
    switch (k) {
    case K_MEMO:
        snprintf(out, (size_t)cap, "%s", memo_db_title(i));
        break;
    case K_CONTACT:
        addr_db_name(i, out, cap);
        break;
    case K_EVENT: {
        const dbk_event_t *e = dbk_db_get(i);
        int y, m, d;
        dt_civil_from_days(e->day, &y, &m, &d);
        snprintf(out, (size_t)cap, "%04d-%02d-%02d %s", y, m, d, dbk_db_text(i, DBK_T_SUMMARY));
        break;
    }
    default: {
        const todo_t *t = todo_db_get(i);
        snprintf(out, (size_t)cap, "%.68s%s", t->text, t->done ? " (done)" : "");
        break;
    }
    }
    for (char *c = out; *c; c++) {
        *c = (*c == '\t' || *c == '\n' || *c == '\r') ? ' ' : *c;
    }
}

/* The index an id names, or -1. Memos by file name, the others by position. */
static int find(int k, const link_req_t *req)
{
    if (k == K_MEMO) {
        for (int i = 0; i < memo_db_count(); i++) {
            if (!strcmp(memo_db_name(i), req->id)) {
                return i;
            }
        }
        return -1;
    }
    char *end;
    long i = strtol(req->id, &end, 10);
    return (end != req->id && *end == '\0' && i >= 0 && i < count_of(k)) ? (int)i : -1;
}

static void rev_text(char *out, uint32_t rev)
{
    snprintf(out, 12, "%08lx", (unsigned long)rev);
}

static int ok_reply(uint8_t *buf, int cap, const char *id)
{
    link_out_t o;
    char rev[12];
    rev_text(rev, s_rev);
    link_reply_begin(&o, buf, cap, true);
    if (id) {
        link_reply_header(&o, "id", id);
    }
    link_reply_header(&o, "rev", rev);
    return link_reply_end(&o, NULL, 0);
}

static int do_list(int k, const link_req_t *req, uint8_t *buf, int cap)
{
    char *body = (char *)buf + BODY_AT;
    int room = cap - BODY_AT - 16, n = 0, count = count_of(k), i = req->from < 0 ? 0 : req->from;
    for (; i < count; i++) {
        char id[MEMO_NAME_MAX + 1], title[80];
        if (k == K_MEMO) {
            snprintf(id, sizeof(id), "%s", memo_db_name(i));
        } else {
            snprintf(id, sizeof(id), "%d", i);
        }
        item_title(k, i, title, sizeof(title));
        int need = (int)strlen(id) + 1 + (int)strlen(title) + 1;
        if (n + need > room) {
            break;
        }
        n += snprintf(body + n, (size_t)(room - n + 1), "%s\t%s\n", id, title);
    }
    link_out_t o;
    char rev[12];
    rev_text(rev, s_rev);
    link_reply_begin(&o, buf, cap, true);
    link_reply_header(&o, "rev", rev);
    link_reply_int(&o, "count", count);
    if (i < count) {
        link_reply_int(&o, "more", i);
    }
    return link_reply_end(&o, body, n);
}

static int do_get(int k, int i, uint8_t *buf, int cap)
{
    char *out = (char *)buf + BODY_AT;
    int room = cap - BODY_AT, n;
    /* Encrypted and not unlocked (os/seal.h): not sent, rather than sent empty. */
    bool shut = (k == K_MEMO && memo_db_shut(i)) || (k == K_CONTACT && (addr_db_get(i)->flags & ADDR_F_SHUT)) ||
                (k == K_EVENT && dbk_db_get(i)->shut) || (k == K_TODO && todo_db_get(i)->shut);
    if (shut) {
        return link_reply_error(buf, cap, "locked", NULL);
    }
    switch (k) {
    case K_MEMO: {
        /* As in the file: a private memo starts with its mark line (memo_db.h). */
        static const char mark[] = MEMO_PRIVATE_MARK "\n";
        const int ml = (int)sizeof(mark) - 1;
        n = memo_db_read(i, out + ml, room - ml);
        if (n >= 0 && memo_db_private(i)) {
            memcpy(out, mark, (size_t)ml);
            n += ml;
        } else if (n >= 0) {
            memmove(out, out + ml, (size_t)n);
        }
        break;
    }
    case K_CONTACT:
        n = addr_db_export(i, out, room);
        break;
    case K_EVENT:
        n = dbk_db_export(i, out, room);
        break;
    default:
        n = todo_db_format(todo_db_get(i), out, room);
        break;
    }
    if (n < 0) {
        return link_reply_error(buf, cap, "too-big", NULL);
    }
    s_sent++;
    link_out_t o;
    link_reply_begin(&o, buf, cap, true);
    return link_reply_end(&o, out, n);
}

/* Saves a received item (replacing item `at` if >= 0). Returns its new index, or -1. */
static int do_store(int k, int at, const char *body, int len)
{
    switch (k) {
    case K_MEMO: {
        char *text = os_app_alloc((size_t)len + 1);
        if (!text) {
            return -1;
        }
        memcpy(text, body, (size_t)len);
        text[len] = '\0';
        /* Private if it starts with the mark line, as in the file (memo_db.h). */
        size_t ml = strlen(MEMO_PRIVATE_MARK);
        char *t = text;
        bool priv = false;
        if (!strncmp(t, MEMO_PRIVATE_MARK, ml)) {
            char *q = t + ml;
            while (*q == ' ' || *q == '\t' || *q == '\r') {
                q++;
            }
            if (*q == '\n' || !*q) {
                priv = true;
                t = *q ? q + 1 : q;
            }
        }
        return memo_db_save_ex(at, t, priv);
    }
    case K_CONTACT:
        if (at >= 0) {
            addr_db_remove(at);
            if (addr_db_save() < 0) {
                return -1;
            }
        }
        if (addr_db_import(body, len) < 0 || !use_kind(k, true)) {
            return -1;
        }
        return addr_db_count() - 1;
    case K_EVENT: {
        char uid[80];
        if (at >= 0) {
            dbk_db_remove(at);
            if (dbk_db_save() < 0) {
                return -1;
            }
        }
        if (dbk_db_import(body, len, uid, sizeof(uid)) < 0 || !use_kind(k, true)) {
            return -1;
        }
        dbk_arm_alarm();
        return dbk_db_count() - 1; /* imported events go before END:VCALENDAR: the last */
    }
    default: {
        todo_t t;
        if (!todo_db_parse(body, len, &t)) {
            return -1;
        }
        int i;
        if (at >= 0) {
            *todo_db_get(at) = t;
            i = todo_db_resort(at);
        } else {
            i = todo_db_add(&t);
        }
        return i >= 0 && todo_db_save() >= 0 ? i : -1;
    }
    }
}

static bool do_delete(int k, int i)
{
    switch (k) {
    case K_MEMO:
        trash_memo(i); /* deleted on the phone: kept here all the same */
        return memo_db_delete(i) >= 0;
    case K_CONTACT:
        trash_contact(i);
        addr_db_remove(i);
        return addr_db_save() >= 0;
    case K_EVENT:
        trash_event(i);
        dbk_db_remove(i);
        if (dbk_db_save() < 0) {
            return false;
        }
        dbk_arm_alarm();
        return true;
    default:
        trash_todo(i);
        todo_db_remove(i);
        return todo_db_save() >= 0;
    }
}

static int handle_request(const link_req_t *req, uint8_t *buf, int cap)
{
    int k = 0;
    while (k < K_COUNT && strcmp(req->kind, s_kinds[k]) != 0) {
        k++;
    }
    if (k == K_COUNT) {
        return link_reply_error(buf, cap, "bad-request", "unknown kind");
    }
    if (!hal_fs_mounted("/sd")) {
        return link_reply_error(buf, cap, "no-card", NULL);
    }
    if (!use_kind(k, false)) {
        return link_reply_error(buf, cap, "too-big", "not enough memory for this data");
    }
    snprintf(s_status, sizeof(s_status), "%s %ss...",
             !strcmp(req->op, "list")  ? "Listing"
             : !strcmp(req->op, "get") ? "Sending"
             : !strcmp(req->op, "put") ? "Receiving"
                                       : "Deleting",
             s_kinds[k]);
    if (!strcmp(req->op, "list")) {
        int n = do_list(k, req, buf, cap);
        redraw();
        return n;
    }

    /* The others name an item (put: only to replace one). */
    int i = -1;
    if (req->has_id || strcmp(req->op, "put") != 0) {
        char rev[12];
        rev_text(rev, s_rev);
        if (k != K_MEMO && strcmp(req->rev, rev) != 0) {
            return link_reply_error(buf, cap, "changed", "list again");
        }
        i = find(k, req);
        if (i < 0) {
            return link_reply_error(buf, cap, "not-found", NULL);
        }
    }
    if (!strcmp(req->op, "get")) {
        int n = do_get(k, i, buf, cap);
        redraw();
        return n;
    }
    if (!writable(k)) {
        return link_reply_error(buf, cap, "refused", "the file is read-only on the PDA");
    }
    char id[MEMO_NAME_MAX + 1] = "";
    if (!strcmp(req->op, "put")) {
        if (!req->body || req->len <= 0) {
            return link_reply_error(buf, cap, "bad-request", "no item");
        }
        /* The apps' limits */
        if (k == K_MEMO && req->len > MEMO_TEXT_MAX - 1) {
            return link_reply_error(buf, cap, "too-big", "memos hold up to 4095 bytes");
        }
        if (i < 0 && ((k == K_MEMO && memo_db_count() >= MEMO_MAX) ||
                      (k == K_TODO && todo_db_count() >= TODO_MAX))) {
            return link_reply_error(buf, cap, "full",
                                    k == K_MEMO ? "the Memo Pad holds 128 memos"
                                                : "the To Do List holds 100 items");
        }
        int at = do_store(k, i, req->body, req->len);
        if (at < 0) {
            s_kind = -1; /* reload: a failed write may have left the data half done */
            os_app_heap_release(s_mark);
            return link_reply_error(buf, cap, "refused", "it could not be saved");
        }
        if (k == K_MEMO) {
            snprintf(id, sizeof(id), "%s", memo_db_name(at));
        } else {
            snprintf(id, sizeof(id), "%d", at);
        }
        s_received++;
    } else if (!strcmp(req->op, "delete")) {
        if (!do_delete(k, i)) {
            return link_reply_error(buf, cap, "refused", "it could not be deleted");
        }
        s_deleted++;
    } else {
        return link_reply_error(buf, cap, "bad-request", "unknown op");
    }
    use_kind(k, true); /* new revision and positions */
    LOG_I(TAG, "%s %s -> %s", req->op, s_kinds[k], id);
    redraw();
    return ok_reply(buf, cap, id[0] ? id : NULL);
}

/* ---- App ------------------------------------------------------------------------------- */

static void leave(void)
{
    link_sync_close_by_user();
}

static void psync_start(void)
{
    s_kind = -1;
    s_sent = s_received = s_deleted = 0;
    s_lost = false;
    snprintf(s_status, sizeof(s_status), "Waiting for the phone...");
    s_form.track = -1;
    s_form.title = link_sync_computer() ? "Desktop Sync" : "Phone Sync";
    if (!hal_fs_mounted("/sd") || !link_sync_connected()) {
        link_sync_open(NULL); /* answers the waiting sync-start with an error */
        leave();
        return;
    }
    link_sync_open(handle_request);
    snprintf(s_status, sizeof(s_status), "Ready.");
    redraw();
}

static void psync_stop(void)
{
    link_sync_open(NULL);
    if (s_kind >= 0) {
        os_app_heap_release(s_mark);
        s_kind = -1;
    }
}

static void psync_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        redraw();
        return;
    }
    bool phone_gone = e->type == EVT_BT && e->ctl.id == HAL_BT_EV_PHONE &&
                      e->ctl.value != HAL_BT_PHONE_CONNECTED && !link_sync_computer();
    bool pc_gone = e->type == EVT_LINKNET && e->ctl.id == LINKNET_EV_GONE && link_sync_computer();
    if ((phone_gone || pc_gone) && !s_lost) {
        s_lost = true;
        bool pc = link_sync_computer();
        link_sync_open(NULL);
        ui_alert(UI_ALERT_WARNING, pc ? "Desktop Sync" : "Phone Sync",
                 pc ? "The computer went away before the sync was done. What was already sent "
                      "is saved."
                    : "The phone went away before the sync was done. What was already sent "
                      "is saved.",
                 "OK");
        leave();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if ((e->type == EVT_CTL_SELECT && e->ctl.id == ID_CANCEL) ||
        (e->type == EVT_KEY_DOWN &&
         (e->key.code == KEY_HOME || e->key.code == KEY_APP1 || e->key.code == KEY_APP2 ||
          e->key.code == KEY_APP3 || e->key.code == KEY_APP4 || e->key.code == KEY_CALC))) {
        link_sync_open(NULL); /* later requests get "no-sync" */
        leave();
    }
}

const os_app_t phonesync_app = {
    .name = "phonesync",
    .title = "Phone Sync",
    .start = psync_start,
    .handle = psync_handle,
    .stop = psync_stop,
    .flags = OS_APP_HIDDEN | OS_APP_LOCKED | OS_APP_STAY_AWAKE, /* link.c checks the card */
    .categories = PDA_CAT_COMMUNICATION,
};
