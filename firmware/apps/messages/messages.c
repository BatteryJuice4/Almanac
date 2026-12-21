/*
 * messages — text messages (SMS) over the cellular module (os/cell.h, docs/cellular.md).
 *
 * Two views. The list: one row per conversation (a phone number, or a sender's name such
 * as "Bank"), the newest first, with a mark on those with unread texts. The conversation:
 * the texts to and from that number, newest at the bottom as in Mesh, with a field and
 * Send. Options turns Cellular on and off, gives the SIM's PIN, and turns new-text alerts
 * on and off. Everything comes from the card's log (CELL_LOG), so the texts can be read
 * without the module too.
 *
 * Opening a conversation marks its texts read: the log is rewritten without their
 * "unread" (fs_writer_t, so a power cut leaves the old log or the new one).
 *
 * Names come from Address Book: a number that matches one of a contact's phones (written
 * either way, sms_number_same) shows the contact's name. Address Book is read once for the
 * numbers not seen yet, and the answers are kept until it changes. New offers the
 * contacts' phones, or a number typed in. Private contacts are never used, as in Mail.
 */
#include "apps/messages/messages.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/address/addr_pick.h"
#include "apps/icons.h"
#include "apps/messages/msg_log.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/open.h"
#include "os/air.h"
#include "os/part.h"
#include "os/call.h"
#include "os/cell.h"
#include "os/dbindex.h"
#include "os/dt.h"
#include "os/find.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "os/tr.h"
#include "ui/textcmp.h"
#include "ui/theme.h"
#include "ui/toast.h"
#include "pda.h"

#define CONV_MAX 64 /* conversations listed */
#define SHOWN    30 /* texts kept from the end of one conversation */
#define TEXT_MAX 2048
#define PREV_MAX 64
#define LINE_W   220
#define MSG_TOP  34
#define MSG_H    162
#define LOG_LINE MSG_LOG_LINE
#define BLOCK    (8 * 1024)
#define NAME_MAX 32
#define NAMES    (CONV_MAX * 2) /* numbers whose name (or none) is known */

typedef struct {
    char num[SMS_NUM_MAX];
    int64_t time;
    uint32_t last;  /* where its last line starts in the log: newer wins a tie in time */
    uint32_t count; /* its texts */
    uint32_t first_unread; /* where the first of them not read starts */
    bool unread;
    char name[NAME_MAX]; /* from Address Book, "" if none */
    char prev[PREV_MAX]; /* the last text, cut */
} conv_t;

typedef struct {
    int64_t time;
    uint32_t at; /* where its line starts in the log */
    bool out, failed;
    char text[TEXT_MAX];
} msg_t;

typedef msg_line_t line_t;

typedef struct {
    char num[SMS_NUM_MAX];
    char name[NAME_MAX]; /* "" if no contact has it */
} name_t;

/* ---- Forms ----------------------------------------------------------------------------- */

enum { ID_STATUS = 1, ID_LIST, ID_NEW, ID_ONOFF };
enum { ID_TO = 20, ID_MSGS, ID_SCROLL, ID_TEXT, ID_SEND, ID_DONE, ID_COUNT };
enum { CMD_ONOFF = 1, CMD_PIN, CMD_ALERTS };
enum { W_ONOFF = 3 };
enum { WC_SEND = 4 };

static conv_t *s_conv;  /* CONV_MAX, in the app heap */
static msg_t *s_msgs;   /* SHOWN: a ring, s_msg_0 the oldest */
static int s_msg_0;
static char *s_block;   /* BLOCK: the log is read in these */
static char *s_line;    /* LOG_LINE */
static char *s_tmp;     /* TEXT_MAX: one text read from the log */
static name_t *s_names; /* NAMES */
static int s_names_n;
static char s_name[NAME_MAX]; /* the open conversation's contact */
static int s_conv_n, s_msg_n, s_skip;
static const char *s_items[CONV_MAX];
static char s_status[64], s_to_text[64], s_num[SMS_NUM_MAX];
static char *s_text; /* what is being written: CELL_LONG_MAX + 1 bytes on the app heap */
static bool s_chat;
static char s_onoff_label[24], s_alerts_label[24], s_count[40];
static uint16_t s_undo_toast;               /* "... deleted" with Undo */
static char s_undo_path[HAL_FS_PATH_MAX];   /* the trash's file of it */
static bool s_undo_all;                     /* a conversation, not one text */

static void conv_draw(int i, ui_rect_t r, bool sel);
static ui_list_t s_list = {s_items, 0, -1, 0, conv_draw};
static ui_widget_t s_lw[] = {
    {ID_STATUS, UI_LABEL, 0, {6, 18, 228, 12}, s_status, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_LIST, UI_LIST, UI_F_HOLD, {6, 32, 228, 182}, NULL, NULL, 0, &s_list, UI_A_FILL},
    {ID_NEW, UI_BUTTON, 0, {6, 220, 40, 16}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_ONOFF, UI_BUTTON, 0, {52, 220, 60, 16}, "Turn On", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_menu_item_t s_opt_items[] = {
    {CMD_ONOFF, s_onoff_label, 'O'},
    {CMD_PIN, "SIM PIN...", 0},
    {CMD_ALERTS, s_alerts_label, 'A'},
};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 1};
static ui_form_t s_list_form = {
    .title = "Messages", .widgets = s_lw, .count = 4, .menu = &s_menubar};

static void msgs_draw(ui_widget_t *w);
static ui_gadget_t s_msgs_g = {msgs_draw, NULL};
static ui_field_t s_field = {.editable = true}; /* .buf: s_text, from app_start */
static ui_scroll_t s_scroll = {0, 0, 0, 1};
static ui_widget_t s_cw[] = {
    {ID_TO, UI_LABEL, 0, {6, 18, 228, 14}, s_to_text, &ui_font_bold, 0, NULL, UI_A_WIDE},
    {ID_MSGS, UI_GADGET, UI_F_HOLD, {0, MSG_TOP, 228, MSG_H}, NULL, NULL, 0, &s_msgs_g, UI_A_FILL},
    {ID_SCROLL,
     UI_SCROLL,
     0,
     {230, MSG_TOP, 8, MSG_H},
     NULL,
     NULL,
     0,
     &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_TEXT, UI_FIELD, 0, {6, 201, 182, 14}, NULL, NULL, 0, &s_field, UI_A_BOTTOM | UI_A_WIDE},
    {ID_SEND, UI_BUTTON, 0, {194, 200, 40, 16}, "Send", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_DONE, UI_BUTTON, 0, {6, 220, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_COUNT, UI_LABEL, UI_F_HIDDEN, {52, 222, 182, 12}, s_count, &ui_font_small, 0, NULL,
     UI_A_BOTTOM | UI_A_WIDE},
};
static ui_form_t s_chat_form = {
    .title = "Messages", .widgets = s_cw, .count = 7, .menu = &s_menubar};

/* ---- The log --------------------------------------------------------------------------- */

/* One log line: {"num":..,"time":..,["unread":true,]["out":true,]["failed":true,]"text":..} */
static bool parse(const char *l, int len, line_t *o)
{
    return msg_log_parse(l, len, o);
}

static void preview(const char *text, char *out, int cap)
{
    int n = 0;
    for (const char *p = text; *p && n < cap - 1; p++) {
        out[n++] = *p == '\n' ? ' ' : *p;
    }
    /* never cut a UTF-8 character in two */
    while (n > 0 && ((unsigned char)out[n - 1] & 0xC0) == 0x80) {
        n--;
    }
    if (n > 0 && ((unsigned char)out[n - 1] & 0xC0) == 0xC0) {
        n--;
    }
    out[n] = '\0';
}

/* ---- Address Book -------------------------------------------------------------------- */

static const int PHONES[] = {ADDR_MOBILE, ADDR_WORK, ADDR_HOME, ADDR_OTHER};
static const name_t *known(const char *num)
{
    for (int i = 0; i < s_names_n; i++) {
        if (!strcmp(s_names[i].num, num)) {
            return &s_names[i];
        }
    }
    return NULL;
}

/* ---- Whose numbers are these? ---- */

/* What a card's own text must hold to have one of the numbers looked for: the digits that
 * sms_number_same() compares (the last 9, or all of a short one), or a sender's name.
 * Other characters between digits don't count. */
#define TAIL 9
typedef struct {
    int first;             /* s_names[first..] are looked for */
    uint32_t tail[NAMES];  /* their digits as a number */
    uint8_t len[NAMES];    /* how many (0: a name) */
    int32_t place[NAMES];  /* the place in name order of the contact found, or -1 */
    uint16_t lens;         /* bit k: some are k digits long */
    uint32_t maybe[8];     /* bit (tail % 256): one ends like this */
} wanted_t;

static const uint32_t TEN[TAIL + 1] = {1,      10,      100,      1000,      10000,
                                       100000, 1000000, 10000000, 100000000, 1000000000};

static void want(wanted_t *w, int first)
{
    w->first = first;
    for (int i = first; i < s_names_n; i++) {
        char num[SMS_NUM_MAX];
        sms_number_clean(s_names[i].num, num, sizeof(num));
        uint32_t v = 0;
        int n = 0, len = (int)strlen(num);
        for (int k = len > TAIL ? len - TAIL : 0; k < len; k++) {
            if (num[k] >= '0' && num[k] <= '9') {
                v = v * 10 + (uint32_t)(num[k] - '0');
                n++;
            }
        }
        w->tail[i] = v;
        w->len[i] = (uint8_t)n;
        w->place[i] = -1;
        w->lens |= (uint16_t)(1u << n);
        w->maybe[v % 256 / 32] |= 1u << (v % 32);
    }
}

static bool may_have(const wanted_t *w, const char *p, int n)
{
    if (!p) {
        return true;
    }
    if (w->lens & 1) {
        for (int i = w->first; i < s_names_n; i++) {
            if (!w->len[i] && (strpbrk(s_names[i].num, ",;\\") ||
                               ui_str_find_n(p, n, s_names[i].num, NULL, NULL))) {
                return true;
            }
        }
    }
    uint32_t v = 0; /* the last 9 digits */
    for (int i = 0; i < n; i++) {
        unsigned d = (unsigned)(p[i] - '0');
        if (d > 9) {
            continue;
        }
        v = v % TEN[TAIL - 1] * 10 + d;
        for (int k = 1; k <= TAIL; k++) {
            if (!(w->lens & (1u << k))) {
                continue;
            }
            uint32_t t = k == TAIL ? v : v % TEN[k];
            if (!(w->maybe[t % 256 / 32] & (1u << (t % 32)))) {
                continue;
            }
            for (int j = w->first; j < s_names_n; j++) {
                if (w->len[j] == k && w->tail[j] == t) {
                    return true;
                }
            }
        }
    }
    return false;
}

/* Names for s_names[first..]: one pass through Address Book's file, reading only the cards
 * that may have one of the numbers. Of several contacts, the first in name order. */
static void look_up(int first)
{
    size_t mark = os_app_heap_mark(); /* (before the database, which takes all there is) */
    wanted_t *w = os_app_alloc(sizeof(*w));
    char *buf = os_app_alloc_raw(FIND_SCAN_BUF);
    if (w && addr_db_init() && addr_db_load() >= 0) {
        want(w, first);
        find_scan_t look;
        find_scan_start(&look, ADDR_FILE, buf, FIND_SCAN_BUF);
        for (int rec = 0; rec < addr_db_count(); rec++) {
            const addr_rec_t *a = addr_db_get(rec);
            int n = 0;
            if (addr_db_private(rec)) {
                continue;
            }
            const char *text = find_scan_text(&look, a->raw_off, a->raw_len, &n);
            if (!may_have(w, text, n)) {
                continue;
            }
            for (int k = 0; k < 4; k++) {
                char ph[SMS_NUM_MAX];
                const char *f = addr_db_field(rec, PHONES[k]);
                snprintf(ph, sizeof(ph), "%s", f ? f : ""); /* addr_db_field's may move */
                for (int i = first; ph[0] && i < s_names_n; i++) {
                    if (!sms_number_same(s_names[i].num, ph)) {
                        continue;
                    }
                    int at = addr_db_pos(rec);
                    if (w->place[i] < 0 || at < w->place[i]) {
                        w->place[i] = at;
                        addr_db_name(rec, s_names[i].name, sizeof(s_names[i].name));
                    }
                }
            }
        }
        find_scan_close(&look);
        addr_db_close();
    }
    os_app_heap_release(mark);
}

/* The names found are kept until Address Book changes (os/dbindex.h). */
#define NAMES_IDX "textnames"
#define NAMES_TAG DBX_TAG(1, sizeof(name_t))

static void names_load(void)
{
    dbx_stamp_t st;
    dbx_reader_t r;
    s_names_n = 0;
    if (!s_names || dbx_stamp(ADDR_FILE, &st) < 0 ||
        dbx_open(&r, NAMES_IDX, NAMES_TAG, &st) < 0) {
        return;
    }
    uint32_t len = r.n == 1 ? r.lens[0] : 0;
    bool ok = len && len % sizeof(name_t) == 0 && len <= NAMES * sizeof(name_t) &&
              !r.grown_from && dbx_read(&r, s_names, len) == 0;
    ok = dbx_close(&r) && ok;
    s_names_n = ok ? (int)(len / sizeof(name_t)) : 0;
}

static void names_save(void)
{
    dbx_stamp_t st;
    if (dbx_stamp(ADDR_FILE, &st) == 0) {
        dbx_part_t part = {s_names, (uint32_t)s_names_n * sizeof(name_t)};
        dbx_save_later(NAMES_IDX, NAMES_TAG, &st, &part, 1);
    }
}

static void to_look_up(const char *num, int *first)
{
    if (known(num)) {
        return;
    }
    if (s_names_n == NAMES) { /* full: start again */
        s_names_n = *first = 0;
    }
    name_t *n = &s_names[s_names_n++];
    snprintf(n->num, sizeof(n->num), "%s", num);
    n->name[0] = '\0';
}

/* The names of the conversations' numbers, and of `extra` (NULL: none): Address Book is
 * read only if some are new. */
static void find_names(const char *extra)
{
    if (!s_names) {
        return;
    }
    int first = s_names_n;
    for (int i = 0; i < s_conv_n; i++) {
        to_look_up(s_conv[i].num, &first);
    }
    if (extra) {
        to_look_up(extra, &first);
    }
    if (s_names_n > first) {
        look_up(first);
        names_save();
    }
    for (int i = 0; i < s_conv_n; i++) {
        const name_t *n = known(s_conv[i].num);
        snprintf(s_conv[i].name, sizeof(s_conv[i].name), "%s", n ? n->name : "");
    }
}

static int conv_cmp_newest(const void *a, const void *b);

/* The log, opened at `from`. */
static bool log_open(fs_reader_t *r, uint32_t from)
{
    if (!s_line || !s_tmp || fs_reader_open(r, CELL_LOG) < 0) {
        return false;
    }
    fs_reader_use(r, s_block, BLOCK);
    if (from && !fs_reader_seek(r, from)) {
        fs_reader_close(r);
        return false;
    }
    return true;
}

static conv_t *conv_of(const char *num)
{
    for (int i = 0; i < s_conv_n; i++) { /* mostly written the same way: quicker */
        if (!strcmp(s_conv[i].num, num)) {
            return &s_conv[i];
        }
    }
    for (int i = 0; i < s_conv_n; i++) {
        if (sms_number_same(s_conv[i].num, num)) {
            return &s_conv[i];
        }
    }
    return NULL;
}

/* A text of the log, whose line starts at `at`. */
static void conv_add(const line_t *l, uint32_t at)
{
    conv_t *c = conv_of(l->num);
    if (!c) {
        if (s_conv_n == CONV_MAX) { /* the oldest goes */
            int old = 0;
            for (int i = 1; i < s_conv_n; i++) {
                old = s_conv[i].time < s_conv[old].time ? i : old;
            }
            s_conv[old] = s_conv[--s_conv_n];
        }
        c = &s_conv[s_conv_n++];
        memset(c, 0, sizeof(*c));
        snprintf(c->num, sizeof(c->num), "%s", l->num);
    }
    c->time = l->time; /* the log is in order: the last one is the newest */
    c->last = at;
    c->count++;
    if (l->unread && !c->unread) {
        c->unread = true;
        c->first_unread = at;
    }
    preview(l->text, c->prev, sizeof(c->prev));
}

/* The index: the conversations as they were after the log's first `size` bytes. The names are
 * Address Book's and are filled in again. */
static void convs_save(const dbx_stamp_t *st)
{
    uint32_t size = sizeof(conv_t);
    dbx_part_t parts[] = {{&size, sizeof(size)}, {s_conv, (uint32_t)s_conv_n * sizeof(conv_t)}};
    dbx_save_later(CELL_LOG_IDX, CELL_LOG_TAG, st, parts, 2);
}

/* How far the index goes; 0: there is none. */
static uint32_t convs_from_index(const dbx_stamp_t *st)
{
    dbx_reader_t x;
    uint32_t size = 0;
    if (dbx_open(&x, CELL_LOG_IDX, CELL_LOG_TAG, st) < 0) {
        return 0;
    }
    bool ok = x.n == 2 && x.lens[0] == sizeof(size) && dbx_read(&x, &size, sizeof(size)) == 0 &&
              size == sizeof(conv_t) && x.lens[1] % size == 0 && x.lens[1] <= CONV_MAX * size &&
              dbx_read(&x, s_conv, x.lens[1]) == 0;
    uint32_t covers = x.grown_from ? x.grown_from : st->size;
    s_conv_n = ok ? (int)(x.lens[1] / sizeof(conv_t)) : 0;
    if (!dbx_close(&x) || !ok) {
        s_conv_n = 0;
        return 0;
    }
    return covers;
}

static void load_convs(void)
{
    s_conv_n = 0;
    fs_reader_t r;
    dbx_stamp_t st;
    if (s_conv && dbx_stamp(CELL_LOG, &st) == 0) {
        uint32_t from = convs_from_index(&st);
        if (from < st.size && log_open(&r, from)) {
            line_t l = {.text = s_tmp, .cap = TEXT_MAX};
            int n;
            uint32_t at = from;
            while ((n = fs_reader_line(&r, s_line, LOG_LINE)) >= 0) {
                if (parse(s_line, n, &l)) {
                    conv_add(&l, at);
                }
                at = fs_reader_tell(&r);
            }
            fs_reader_close(&r);
            convs_save(&st);
        }
    }
    /* newest first (insertion sort: a few dozen) */
    for (int i = 1; i < s_conv_n; i++) {
        conv_t t = s_conv[i];
        int k = i;
        while (k > 0 && conv_cmp_newest(&t, &s_conv[k - 1]) < 0) {
            s_conv[k] = s_conv[k - 1];
            k--;
        }
        s_conv[k] = t;
    }
    find_names(NULL);
    for (int i = 0; i < s_conv_n; i++) {
        s_items[i] = s_conv[i].name[0] ? s_conv[i].name : s_conv[i].num;
    }
    s_list.count = (int16_t)s_conv_n;
}

static int conv_cmp_newest(const void *a, const void *b)
{
    const conv_t *x = a, *y = b;
    if (x->time != y->time) {
        return x->time > y->time ? -1 : 1;
    }
    return x->last > y->last ? -1 : x->last < y->last ? 1 : 0;
}

/* Text i of the conversation, 0 the oldest kept. */
static msg_t *msg_at(int i)
{
    return &s_msgs[(s_msg_0 + i) % SHOWN];
}

/* The conversation's last texts: the log is read back from its last one until there are
 * enough. Call load_convs() first. */
static void load_msgs(void)
{
    s_msg_n = s_msg_0 = 0;
    const conv_t *c = conv_of(s_num);
    if (!c && s_conv_n < CONV_MAX) {
        return; /* a new conversation */
    }
    uint32_t last = c ? c->last : UINT32_MAX; /* (one so old that it is off the list) */
    uint32_t want = c && c->count < SHOWN ? c->count : SHOWN;
    fs_reader_t r;
    if (!s_msgs || !log_open(&r, 0)) {
        return;
    }
    for (uint32_t back = BLOCK;; back *= 4) {
        uint32_t from = c && last > back ? last - back : 0;
        fs_reader_seek(&r, from);
        if (from) {
            fs_reader_line(&r, s_line, LOG_LINE); /* the rest of a line */
        }
        s_msg_n = s_msg_0 = 0;
        int n;
        for (uint32_t at = fs_reader_tell(&r);
             at <= last && (n = fs_reader_line(&r, s_line, LOG_LINE)) >= 0;
             at = fs_reader_tell(&r)) {
            line_t l = {0}; /* whose is it? */
            if (!parse(s_line, n, &l) || !sms_number_same(l.num, s_num)) {
                continue;
            }
            if (s_msg_n == SHOWN) {
                s_msg_0 = (s_msg_0 + 1) % SHOWN;
                s_msg_n--;
            }
            msg_t *m = msg_at(s_msg_n++);
            l.text = m->text;
            l.cap = sizeof(m->text);
            parse(s_line, n, &l);
            m->time = l.time;
            m->at = at;
            m->out = l.out;
            m->failed = l.failed;
        }
        if (s_msg_n >= (int)want || !from) {
            break;
        }
    }
    fs_reader_close(&r);
}

/* Spaces over `len` (at most 32) bytes of the log, at each of these places. */
static bool blank_out(const uint32_t *at, int n, int len)
{
    char blank[32];
    memset(blank, ' ', sizeof(blank));
    int fd = hal_fs_open(CELL_LOG, HAL_FS_WRITE | HAL_FS_UPDATE);
    bool ok = fd >= 0;
    for (int i = 0; ok && i < n; i++) {
        ok = hal_fs_seek(fd, at[i]) == (int32_t)at[i] && hal_fs_write(fd, blank, len) == len;
    }
    return (fd < 0 || hal_fs_close(fd) == 0) && ok;
}

/* Takes "unread" off this conversation's texts, by spaces in its place: the rest of the log
 * stays as it is, however long. Call load_convs() first. */
static void mark_read(const char *num)
{
    static const char UNREAD[] = "\"unread\":true,";
    conv_t *c = conv_of(num);
    if ((c && !c->unread) || (!c && s_conv_n < CONV_MAX)) {
        return;
    }
    /* Where they are, then the writing: a card's file is not open twice. */
    uint32_t at = c ? c->first_unread : 0, to[32];
    bool ok = true, more = true;
    while (ok && more) {
        fs_reader_t r;
        if (!log_open(&r, at)) {
            return;
        }
        int n, found = 0;
        more = false;
        while ((n = fs_reader_line(&r, s_line, LOG_LINE)) >= 0) {
            line_t l = {0};
            const char *u = strstr(s_line, UNREAD);
            if (u && parse(s_line, n, &l) && l.unread && sms_number_same(l.num, num)) {
                to[found++] = at + (uint32_t)(u - s_line);
            }
            at = fs_reader_tell(&r);
            if (found == (int)(sizeof(to) / sizeof(to[0]))) {
                more = true;
                break;
            }
        }
        fs_reader_close(&r);
        ok = !found || blank_out(to, found, sizeof(UNREAD) - 1);
    }
    dbx_stamp_t st;
    if (ok && c) {
        c->unread = false;
        if (dbx_stamp(CELL_LOG, &st) == 0) {
            convs_save(&st);
        }
    }
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void when_text(int64_t t, char *out, int cap)
{
    dt_t d, now;
    dt_from_secs(tz_local(t), &d);
    dt_from_secs(tz_local(hal_rtc_get()), &now);
    if (d.year == now.year && d.month == now.month && d.day == now.day) {
        dt_format_time(d.hour, d.min, out, cap);
    } else {
        dt_format_date_short(d.year, d.month, d.day, out, cap);
    }
}

static void conv_draw(int i, ui_rect_t r, bool sel)
{
    if (i < 0 || i >= s_conv_n) {
        return;
    }
    const conv_t *c = &s_conv[i];
    ui_color_t ink = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    char when[16];
    when_text(c->time, when, sizeof(when));
    int ww = ui_text_width(&ui_font_small, when);
    ui_text_draw(&ui_font_small, r.x + r.w - ww - 2, ui_text_center_y(&ui_font_small, r.y, r.h),
                 when, ink);
    int x = r.x + 2;
    if (c->unread) { /* a dot, as a new-mail mark */
        ui_fill_circle(x + 3, r.y + r.h / 2, 2, ink);
    }
    x += 9;
    /* unread in bold, as Mail does */
    int nw = ui_text_draw_trunc(c->unread ? &ui_font_bold : &ui_font_std, x, ty,
                                c->name[0] ? c->name : c->num, 116, ink);
    x += nw + 6;
    ui_text_draw_trunc(&ui_font_small, x, ui_text_center_y(&ui_font_small, r.y, r.h), c->prev,
                       r.x + r.w - ww - 8 - x, ink);
}

static void count_line(void *ctx, const char *s, int n)
{
    (void)ctx;
    (void)s;
    (void)n;
}

typedef struct {
    int x, y;
    ui_color_t c;
} draw_ctx_t;

static void draw_line(void *ctx, const char *s, int n)
{
    draw_ctx_t *d = ctx;
    char buf[256];
    n = n < (int)sizeof(buf) - 1 ? n : (int)sizeof(buf) - 1;
    memcpy(buf, s, (size_t)n);
    buf[n] = '\0';
    ui_text_draw(&ui_font_std, d->x, d->y, buf, d->c);
    d->y += ui_font_std.line_height;
}

static int msg_height(const msg_t *m)
{
    int lines = ui_text_wrap(&ui_font_std, m->text, LINE_W - 24, count_line, NULL);
    return ui_font_small.line_height + lines * ui_font_std.line_height + 3;
}

static void draw_msg(const msg_t *m, int y, ui_color_t ink, ui_color_t accent)
{
    char when[16], head[48];
    when_text(m->time, when, sizeof(when));
    if (m->out) {
        snprintf(head, sizeof(head), "Me  %s%s", when, m->failed ? ", not sent" : "");
    } else {
        snprintf(head, sizeof(head), "%.24s  %s", s_name[0] ? s_name : s_num, when);
    }
    /* Mine indented to the right, theirs to the left, as on a phone. */
    int x = m->out ? 26 : 8;
    ui_text_draw_trunc(&ui_font_small, x, y + 1, head, LINE_W - 20, m->out ? ink : accent);
    draw_ctx_t d = {x + 2, y + 1 + ui_font_small.line_height, ink};
    ui_text_wrap(&ui_font_std, m->text, LINE_W - 24, draw_line, &d);
}

static int max_skip(void)
{
    int sum = 0;
    for (int i = 0; i < s_msg_n; i++) {
        sum += msg_height(msg_at(i));
    }
    int skip = 0;
    while (skip < s_msg_n - 1 && sum > s_cw[1].r.h - 2) {
        sum -= msg_height(msg_at(s_msg_n - 1 - skip));
        skip++;
    }
    return skip;
}

static void msgs_draw(ui_widget_t *w)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), ink = ui_role(UI_ROLE_TEXT);
    ui_color_t accent = ui_theme_is_color() ? ui_role(UI_ROLE_ACCENT) : ink;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_fb_rect(w->r.x + 4, w->r.y, w->r.w - 4, w->r.h, ink);
    if (s_msg_n == 0) {
        ui_text_draw(&ui_font_std, 12, w->r.y + 6, "No texts yet.", ink);
        return;
    }
    ui_fb_set_clip(&(ui_rect_t){w->r.x + 5, w->r.y + 1, w->r.w - 6, w->r.h - 2});
    if (s_skip > 0 && s_skip == max_skip()) { /* all the way back: the oldest at the top */
        int y = w->r.y + 1;
        for (int i = 0; i < s_msg_n && y < w->r.y + w->r.h; i++) {
            draw_msg(msg_at(i), y, ink, accent);
            y += msg_height(msg_at(i));
        }
    } else {
        int bottom = w->r.y + w->r.h - 2;
        for (int i = s_msg_n - 1 - s_skip; i >= 0 && bottom > w->r.y; i--) {
            bottom -= msg_height(msg_at(i));
            draw_msg(msg_at(i), bottom, ink, accent);
        }
    }
    ui_fb_set_clip(NULL);
}

/* The text drawn at screen row y, or NULL. */
static msg_t *msg_at_y(const ui_widget_t *w, int y)
{
    if (s_skip > 0 && s_skip == max_skip()) {
        int top = w->r.y + 1;
        for (int i = 0; i < s_msg_n; i++) {
            int h = msg_height(msg_at(i));
            if (y >= top && y < top + h) {
                return msg_at(i);
            }
            top += h;
        }
        return NULL;
    }
    int bottom = w->r.y + w->r.h - 2;
    for (int i = s_msg_n - 1 - s_skip; i >= 0 && bottom > w->r.y; i--) {
        int h = msg_height(msg_at(i));
        if (y >= bottom - h && y < bottom) {
            return msg_at(i);
        }
        bottom -= h;
    }
    return NULL;
}

static void delete_texts(const char *num, uint32_t at);
static void send_again(const msg_t *m);

/* A text held: copy it, its code, or choose some of it; delete it; send a failed one again. */
static void msg_hold(void)
{
    int x, y;
    ui_form_hold_point(&x, &y);
    msg_t *m = msg_at_y(ui_form_get(&s_chat_form, ID_MSGS), y);
    if (!m) {
        return;
    }
    const char *more[2] = {"Delete Text", "Send Again"};
    int k = ui_text_hold_menu_more(m->text, more, m->out && m->failed ? 2 : 1);
    if (k == 0) {
        delete_texts(s_num, m->at);
    } else if (k == 1) {
        send_again(m);
    }
}

/* A conversation held in the list. */
static void conv_hold(int i)
{
    if (i < 0 || i >= s_conv_n) {
        return;
    }
    static const char *const items[] = {"Delete Conversation"};
    if (ui_row_menu(items, 1) == 0) {
        char num[SMS_NUM_MAX];
        snprintf(num, sizeof(num), "%s", s_conv[i].num);
        delete_texts(num, MSG_LOG_ALL);
    }
}

/* ---- State ----------------------------------------------------------------------------- */

/* A sender's name ("Bank") is not a number: no reply goes to it. */
static bool can_reply(void)
{
    char clean[SMS_NUM_MAX];
    sms_number_clean(s_num, clean, sizeof(clean));
    return clean[0] && strcmp(clean, "+") && strlen(clean) * 2 >= strlen(s_num);
}

static void sync_status(void)
{
    cell_state_t st = cell_state();
    if (st == CELL_READY) {
        static const char *const bars[] = {"no signal", "1 bar", "2 bars", "3 bars", "4 bars"};
        int b = cell_bars();
        snprintf(s_status, sizeof(s_status), "%.24s%s%s%s",
                 cell_operator()[0] ? cell_operator() : "Network",
                 cell_roaming() ? " (roaming)" : "", b >= 0 ? ", " : "", b >= 0 ? bars[b] : "");
    } else {
        snprintf(s_status, sizeof(s_status), "%s", cell_state_text());
    }
    bool on = cell_on();
    snprintf(s_onoff_label, sizeof(s_onoff_label), "Turn Cellular %s", on ? "Off" : "On");
    snprintf(s_alerts_label, sizeof(s_alerts_label), "Turn Alerts %s",
             cell_alerts() ? "Off" : "On");
    s_lw[W_ONOFF].text = on ? "Turn Off" : "Turn On";
    s_lw[W_ONOFF].flags = cell_present() ? 0 : UI_F_HIDDEN;
    s_cw[WC_SEND].flags = st == CELL_READY && !cell_sending() && can_reply() ? 0 : UI_F_DISABLED;
}

/* How many texts what is written makes, and the characters left in the last. */
static void sync_count(void)
{
    ui_widget_t *w = ui_form_get(&s_chat_form, ID_COUNT);
    int left = 0, parts = s_text[0] && can_reply() ? sms_parts(s_text, NULL, &left) : -1;
    if (parts < 0) {
        w->flags |= UI_F_HIDDEN;
        return;
    }
    w->flags &= (uint16_t)~UI_F_HIDDEN;
    int texts = parts == 0 ? cell_texts_needed(s_text) : 1;
    if (texts > 1) {
        snprintf(s_count, sizeof(s_count), tr("%d numbered texts"), texts);
    } else if (parts == 0) {
        snprintf(s_count, sizeof(s_count), "%s", tr("Too long to send"));
    } else if (parts == 1) {
        snprintf(s_count, sizeof(s_count), tr("%d left"), left);
    } else {
        snprintf(s_count, sizeof(s_count), tr("%d texts, %d left"), parts, left);
    }
}

static void sync_chat(void)
{
    sync_count();
    if (s_name[0]) {
        snprintf(s_to_text, sizeof(s_to_text), "To: %.22s  %.20s", s_name, s_num);
    } else {
        snprintf(s_to_text, sizeof(s_to_text),
                 can_reply() ? "To: %.24s" : "From: %.24s (no replies)", s_num);
    }
    int max = max_skip();
    if (s_skip > max) {
        s_skip = max;
    }
    s_scroll.min = 0;
    s_scroll.max = (int16_t)max;
    s_scroll.page = 3;
    s_scroll.value = (int16_t)(max - s_skip);
}

static void refresh(void)
{
    sync_status();
    if (s_chat) {
        sync_chat();
        ui_form_draw(&s_chat_form);
    } else {
        ui_form_draw(&s_list_form);
    }
}

static void show_list(void)
{
    s_chat = false;
    load_convs();
    s_list.sel = -1;
    s_list_form.track = -1;
    refresh();
}

static void open_chat(const char *num)
{
    snprintf(s_num, sizeof(s_num), "%s", num);
    find_names(s_num);
    const name_t *n = known(s_num);
    snprintf(s_name, sizeof(s_name), "%s", n ? n->name : "");
    mark_read(num);
    cell_clear_unread();
    s_chat = true;
    s_skip = 0;
    s_text[0] = '\0';
    s_field.len = s_field.cursor = 0;
    load_msgs();
    s_chat_form.track = -1;
    ui_form_set_focus(&s_chat_form, ID_TEXT);
    refresh();
}

static void ask_pin(void)
{
    if (cell_state() != CELL_PIN) {
        ui_alert(UI_ALERT_INFO, "SIM PIN",
                 cell_state() == CELL_PUK
                     ? "The SIM is blocked. Unblock it with its PUK in a phone."
                     : "The SIM is not asking for its PIN.",
                 "OK");
        return;
    }
    char pin[12] = "";
    if (ui_prompt_secret("SIM PIN", "PIN:", pin, sizeof(pin)) && !cell_enter_pin(pin)) {
        ui_alert(UI_ALERT_ERROR, "SIM PIN", "A PIN is 4 to 8 digits.", "OK");
    }
}

static void new_text(void)
{
    /* A contact's phone, or a number typed in. */
    char name[NAME_MAX], phone[64] = "";
    int r = addr_pick("New Text", ADDR_PICK_PHONE, "Number...", name, sizeof(name), phone,
                      sizeof(phone));
    if (r == ADDR_PICK_CANCEL) {
        return;
    }
    if (r == 0) {
        char to[SMS_NUM_MAX];
        sms_number_clean(phone, to, sizeof(to));
        open_chat(to);
        return;
    }
    char num[SMS_NUM_MAX] = "";
    if (r == ADDR_PICK_OTHER && phone[0] && strspn(phone, "+0123456789 ()-.") == strlen(phone)) {
        snprintf(num, sizeof(num), "%.*s", (int)sizeof(num) - 1, phone); /* typed already */
    }
    if (!ui_prompt_tel("New Text", "To (number):", num, sizeof(num))) {
        return;
    }
    char clean[SMS_NUM_MAX];
    sms_number_clean(num, clean, sizeof(clean));
    if (!clean[0] || (clean[0] == '+' && !clean[1])) {
        ui_alert(UI_ALERT_ERROR, "New Text", "Write a phone number.", "OK");
        return;
    }
    open_chat(clean);
}

static void send(void)
{
    if (!s_text[0]) {
        return;
    }
    int texts = cell_texts_needed(s_text);
    if (texts == 0) {
        ui_alert(UI_ALERT_ERROR, "Messages", "That text is too long to send.", "OK");
        return;
    }
    if (texts > 1) {
        char q[240];
        snprintf(q, sizeof(q), tr("It is too long for one text. Send it as %d texts, numbered (1/%d), (2/%d) and so on?"),
                 texts, texts, texts);
        if (ui_alert(UI_ALERT_CONFIRM, "Messages", q, "Send|Cancel") != 0) {
            ui_form_draw(&s_chat_form);
            return;
        }
        ui_form_draw(&s_chat_form);
    }
    if (!(texts > 1 ? cell_send_long(s_num, s_text) : cell_send(s_num, s_text))) {
        ui_alert(UI_ALERT_ERROR, "Messages",
                 cell_sending() ? "Another text is being sent. Try again in a moment."
                                : "No network. The text was not sent.",
                 "OK");
        return;
    }
    ui_field_set_text(&s_chat_form, ID_TEXT, "");
    refresh();
}

/* Into the trash, with Undo for a while (apps/trash). */
static void delete_texts(const char *num, uint32_t at)
{
    trash_undo_begin();
    int n = msg_log_remove(num, at, true, s_line);
    if (n <= 0) {
        if (n < 0) {
            ui_alert(UI_ALERT_ERROR, "Messages", "The texts could not be deleted.", "OK");
        }
        return;
    }
    snprintf(s_undo_path, sizeof(s_undo_path), "%s", trash_last_path());
    s_undo_all = at == MSG_LOG_ALL;
    s_undo_toast = ui_toast(s_undo_all ? "Conversation deleted" : "Text deleted", "Undo", 0);
    if (s_chat && !s_undo_all) {
        load_convs();
        load_msgs();
        refresh();
    } else {
        show_list();
    }
}

static void undo_delete(void)
{
    size_t mark = os_app_heap_mark();
    char *b = os_app_alloc_raw(LOG_LINE);
    int rc = b ? msg_log_merge(s_undo_path, s_line, b) : HAL_FS_ENOSPC;
    os_app_heap_release(mark);
    if (rc < 0) {
        ui_alert(UI_ALERT_ERROR, "Messages", "The texts are in the Trash: put them back from there.",
                 "OK");
        return;
    }
    trash_undo(); /* they are in the log again */
    load_convs();
    if (s_chat) {
        load_msgs();
        refresh();
    } else {
        show_list();
    }
}

/* A failed text sent again; the failed copy goes (the new one takes its place at the end). */
static void send_again(const msg_t *m)
{
    char text[TEXT_MAX];
    snprintf(text, sizeof(text), "%s", m->text);
    uint32_t at = m->at;
    if (!cell_send(s_num, text)) {
        ui_alert(UI_ALERT_ERROR, "Messages",
                 cell_sending() ? "Another text is being sent. Try again in a moment."
                                : "No network. The text was not sent.",
                 "OK");
        return;
    }
    msg_log_remove(s_num, at, false, s_line);
    load_convs();
    load_msgs();
    refresh();
}

static void command(uint16_t id)
{
    switch (id) {
    case CMD_ONOFF:
        if (!cell_present()) {
            ui_alert(UI_ALERT_INFO, "Messages", "Plug in the cellular module first.", "OK");
            break;
        }
        if (cell_on() || !air_refuses()) {
            cell_set_on(!cell_on());
        }
        break;
    case CMD_PIN:
        ask_pin();
        break;
    case CMD_ALERTS:
        cell_set_alerts(!cell_alerts());
        break;
    default:
        break;
    }
    refresh();
}

/* ---- App ------------------------------------------------------------------------------- */

static char s_open_to[SMS_NUM_MAX];

void messages_open_to(const char *phone)
{
    sms_number_clean(phone, s_open_to, sizeof(s_open_to));
    os_switch_app(&messages_app);
}

/* The Call key (os/call.h): the other side of this conversation, or of the one chosen. */
static bool call_here(char *num, int cap)
{
    const char *n = s_chat ? s_num : s_list.sel >= 0 && s_list.sel < s_conv_n ? s_conv[s_list.sel].num : "";
    if (!n[0] || n[strspn(n, "+0123456789")]) {
        return false; /* none, or a sender's name */
    }
    snprintf(num, (size_t)cap, "%s", n);
    return true;
}

static void app_start(void)
{
    s_conv = os_app_alloc(CONV_MAX * sizeof(conv_t));
    s_msgs = os_app_alloc(SHOWN * sizeof(msg_t));
    s_line = os_app_alloc(LOG_LINE);
    s_tmp = os_app_alloc(TEXT_MAX);
    s_block = os_app_alloc_raw(BLOCK);
    s_names = os_app_alloc(NAMES * sizeof(name_t));
    s_text = os_app_alloc(CELL_LONG_MAX + 1);
    s_text[0] = '\0';
    s_field.buf = s_text;
    s_field.cap = CELL_LONG_MAX + 1;
    names_load();
    s_conv_n = s_msg_n = s_skip = 0;
    cell_watch(true);
    call_set_here(call_here);
    cell_clear_unread();
    show_list();
    open_kind_t kind;
    const char *link = open_take(&messages_app, &kind); /* an sms: link */
    if (link && kind == OPEN_URL) {
        char num[40];
        open_url_target(link, num, sizeof(num));
        sms_number_clean(num, s_open_to, sizeof(s_open_to));
    }
    if (s_open_to[0]) {
        open_chat(s_open_to);
        s_open_to[0] = '\0';
    }
    if (cell_state() == CELL_PIN) {
        ask_pin();
    }
}

static void app_stop(void)
{
    cell_watch(false);
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        refresh();
        return;
    }
    if (e->type == EVT_TOAST && e->ctl.id == s_undo_toast) {
        s_undo_toast = 0;
        if (e->ctl.value) {
            undo_delete();
        }
        return;
    }
    if (part_news(e)) {
        if (e->ctl.id == CELL_EV_SENT && e->ctl.value == 0) {
            ui_alert(UI_ALERT_ERROR, "Messages", "The text could not be sent.", "OK");
        } else if (e->ctl.id == CELL_EV_PIN && e->ctl.value == 0) {
            ui_alert(UI_ALERT_ERROR, "SIM PIN", "Wrong PIN. After 3 wrong ones the SIM is blocked.",
                     "OK");
        }
        if (e->ctl.id == CELL_EV_TEXT || e->ctl.id == CELL_EV_SENT) {
            if (s_chat) {
                load_convs();
                mark_read(s_num); /* read as it arrives */
                load_msgs();
                s_skip = 0;
            } else {
                load_convs();
            }
            cell_clear_unread();
        }
        refresh(); /* also: the state, the signal, the module in or out */
        if ((e->ctl.id == CELL_EV_STATUS || (e->ctl.id == CELL_EV_PIN && e->ctl.value == 0)) &&
            cell_state() == CELL_PIN) { /* asked for, or asked again after a wrong one */
            ask_pin();
        }
        return;
    }
    ui_form_t *f = s_chat ? &s_chat_form : &s_list_form;
    if (ui_form_handle(f, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        command(e->ctl.id);
        return;
    }
    if (!s_chat) {
        if (e->type == EVT_LST_SELECT && e->ctl.value >= 0 && e->ctl.value < s_conv_n) {
            open_chat(s_conv[e->ctl.value].num);
        } else if (e->type == EVT_ROW_HOLD && e->ctl.id == ID_LIST) {
            conv_hold(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            new_text();
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_ONOFF) {
            command(CMD_ONOFF);
        }
        return;
    }
    switch (e->type) {
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_SEND) {
            send();
        } else if (e->ctl.id == ID_DONE) {
            show_list();
        }
        break;
    case EVT_ROW_HOLD:
        if (e->ctl.id == ID_MSGS) {
            msg_hold();
        }
        break;
    case EVT_FLD_CHANGED:
        if (e->ctl.id == ID_TEXT) {
            ui_widget_t *w = ui_form_get(&s_chat_form, ID_COUNT);
            bool was = !(w->flags & UI_F_HIDDEN);
            sync_count();
            if (was && (w->flags & UI_F_HIDDEN)) {
                ui_form_draw(&s_chat_form); /* the label's place cleared */
            } else if (!(w->flags & UI_F_HIDDEN)) {
                ui_form_draw_widget(&s_chat_form, ID_COUNT);
            }
        }
        break;
    case EVT_SCL_CHANGED:
        s_skip = s_scroll.max - e->ctl.value;
        ui_form_draw_widget(&s_chat_form, ID_MSGS);
        break;
    case EVT_CHAR:
        if (e->key.code == '\n') {
            send();
        }
        break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP && s_skip < max_skip()) {
            s_skip++;
            refresh();
        } else if (e->key.code == KEY_DOWN && s_skip > 0) {
            s_skip--;
            refresh();
        }
        break;
    default:
        break;
    }
}

/* The modem kept on for texts while the PDA is off. */
static const char *msg_bg_label(void)
{
    return cell_present() && cell_on() ? "Turn Off Cellular" : NULL;
}

static void msg_bg_stop(void)
{
    cell_set_on(false);
}

const os_app_t messages_app = {
    .name = "messages",
    .title = "Messages",
    .start = app_start,
    .stop = app_stop,
    .handle = app_handle,
    .draw_icon = icon_messages,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_COMMUNICATION,
    .opens = "sms:",
    .bg_label = msg_bg_label,
    .bg_stop = msg_bg_stop,
};
